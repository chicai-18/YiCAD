/// @file test_command_lifecycle_events.cpp
/// @brief 命令生命周期（ExclusiveCommandBus / CommandDispatcher / UIView / MDIWindow）
///        与草图环境事件（DraftingSettings）及 UICommandBinder RAII 订阅的单元测试

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <QAction>
#include <QCoreApplication>
#include <QMdiArea>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include "AppEventBus.h"
#include "BaseExclusiveCommand.h"
#include "CommandDispatcher.h"
#include "CommandRegistry.h"
#include "CoreCommands.h"
#include "DmDocument.h"
#include "DmLine.h"
#include "DocumentLifecycleCoordinator.h"
#include "DraftingSettings.h"
#include "EditTool.h"
#include "EntityTable.h"
#include "ExclusiveCommandBus.h"
#include "ExtensionManager.h"
#include "GuiDocumentView.h"
#include "HostUiService.h"
#include "HostUiServiceAdapter.h"
#include "IEditMode.h"
#include "IExtension.h"
#include "IExtensionContext.h"
#include "LineData.h"
#include "MDIWindow.h"
#include "PanZoomTool.h"
#include "Preview.h"
#include "SelectTool.h"
#include "SelectionSet.h"
#include "Snapper.h"
#include "Transaction.h"
#include "UICommandBinder.h"
#include "UITabDrawWidget.h"
#include "UIView.h"
#include "ViewToolControl.h"
#include "support/FakeDocumentManager.h"
#include "support/FakeDocumentView.h"
#include "support/FakeExtensionHost.h"
#include "support/TestCommandHost.h"

using namespace yicad_test;

namespace
{
/// @brief 记录命令起止与草图设置事件的统一日志项
struct EventRecord
{
    enum class Type
    {
        Starting,
        Ended,
        DraftingChanged,
    };

    Type type = Type::Starting;
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    QString commandId;
    CommandKind kind = CommandKind::None;
    CommandFinishOutcome outcome = CommandFinishOutcome::Completed;
    SnapMode snapMode;
};

/// @brief 收集命令起止与草图环境事件的辅助观察者
struct LifecycleEventRecorder
{
    std::vector<EventRecord> records;
    std::vector<ScopedEventSubscription> subs;

    explicit LifecycleEventRecorder(AppEventBus& bus)
    {
        subs.push_back(bus.subscribe<CommandStartingEvent>(
            [this](const CommandStartingEvent& e)
            {
                records.push_back(EventRecord{
                    .type = EventRecord::Type::Starting,
                    .document = e.document,
                    .view = e.view,
                    .commandId = e.commandId,
                    .kind = e.kind,
                });
            }));
        subs.push_back(bus.subscribe<CommandEndedEvent>(
            [this](const CommandEndedEvent& e)
            {
                records.push_back(EventRecord{
                    .type = EventRecord::Type::Ended,
                    .document = e.document,
                    .view = e.view,
                    .commandId = e.commandId,
                    .kind = e.kind,
                    .outcome = e.outcome,
                });
            }));
        subs.push_back(bus.subscribe<DraftingSettingsChangedEvent>(
            [this](const DraftingSettingsChangedEvent& e)
            {
                records.push_back(EventRecord{
                    .type = EventRecord::Type::DraftingChanged,
                    .snapMode = e.snapMode,
                });
            }));
    }

    void clear() { records.clear(); }

    std::vector<EventRecord> commandEvents() const
    {
        std::vector<EventRecord> out;
        for (const auto& rec : records)
        {
            if (rec.type != EventRecord::Type::DraftingChanged)
            {
                out.push_back(rec);
            }
        }
        return out;
    }

    std::vector<EventRecord> draftingEvents() const
    {
        std::vector<EventRecord> out;
        for (const auto& rec : records)
        {
            if (rec.type == EventRecord::Type::DraftingChanged)
            {
                out.push_back(rec);
            }
        }
        return out;
    }
};

/// @brief 静默宿主界面服务替身，避免无显示测试中 HOSTUISERVICE 为空
class SilentCommandUi : public HostUiServiceAdapter
{
};

/// @brief 可控制激活、否决、自结束与回调重入行为的探针交互命令
class LifecycleProbeCommand final : public BaseExclusiveCommand
{
public:
    bool allowEnd = true;
    bool uninterruptible = false;
    bool activateResult = true;
    bool finishOnActivate = false;
    bool selfFinishOnEndRequest = false;
    bool deactivateOnActivateReturnTrue = false;
    int deactivatedCount = 0;
    std::function<void()> duringEndRequest;

    bool isUninterruptible() const override { return uninterruptible; }

    bool onEndRequested(CommandEndReason) override
    {
        if (duringEndRequest)
        {
            duringEndRequest();
        }
        if (selfFinishOnEndRequest)
        {
            finish();
        }
        return allowEnd;
    }

protected:
    bool onActivate() override
    {
        if (finishOnActivate)
        {
            finish();
        }
        return activateResult;
    }

    void onDeactivate() override { ++deactivatedCount; }

    bool activate(ICommandHost& host) override
    {
        if (deactivateOnActivateReturnTrue)
        {
            // 模拟返回 true 但 isActive() 已为 false 的异常激活失败路径
            return true;
        }
        return BaseExclusiveCommand::activate(host);
    }
};

/// @brief 仅记录恢复/退出与支持否决的编辑模式替身
class LifecycleProbeMode final : public IEditMode
{
public:
    bool allowEnd = true;
    int resumed = 0;
    int exited = 0;

    bool onEndRequested(CommandEndReason) override { return allowEnd; }
    void onExit() override { ++exited; }
    void suspendMode() override {}
    void resumeMode() override { ++resumed; }
};

/// @brief RAII 注册与注销测试命令
class ScopedCommandReg
{
public:
    ~ScopedCommandReg()
    {
        for (const QString& id : m_ids)
        {
            CommandRegistry::instance().unregisterCommand(id);
        }
    }

    bool addInstant(const QString& id, InstantCommand action, CommandInfo info = {})
    {
        if (CommandRegistry::instance().registerInstantCommand(id, std::move(action), std::move(info)))
        {
            m_ids.push_back(id);
            return true;
        }
        return false;
    }

    bool addExclusive(const QString& id, ExclusiveCommandFactory factory, CommandInfo info = {})
    {
        if (CommandRegistry::instance().registerExclusiveCommand(id, std::move(factory), std::move(info)))
        {
            m_ids.push_back(id);
            return true;
        }
        return false;
    }

private:
    std::vector<QString> m_ids;
};

/// @brief 测试扩展：经 IExtensionContext 订阅命令起止事件，验证 Shutdown 自动退订
class CommandEventProbeExtension final : public IExtension
{
public:
    int startingCount = 0;
    int endedCount = 0;
    QString lastEndedId;
    CommandFinishOutcome lastOutcome = CommandFinishOutcome::Completed;

    std::string_view Id() const override { return "ext.test.cmd_lifecycle"; }

    void OnRegister(IExtensionContext& ctx) override
    {
        ctx.onCommandStarting([this](const CommandStartingEvent&) { ++startingCount; });
        ctx.onCommandEnded(
            [this](const CommandEndedEvent& e)
            {
                ++endedCount;
                lastEndedId = e.commandId;
                lastOutcome = e.outcome;
            });
    }

    void OnShutdown() override {}
};

/// @brief 绑定了 AppEventBus 的命令总线测试夹具
struct CommandLifecycleFixture : ::testing::Test
{
    SilentCommandUi ui;
    AppEventBus eventBus;
    LifecycleEventRecorder recorder{eventBus};
    DmDocument doc;
    SelectionSet selection{doc};
    FakeDocumentView view;
    Preview preview{&selection, &view};
    Snapper snapper{&doc, &view};
    PanZoomTool panTool{&view};
    SelectTool selectTool{&doc, &selection, &view, &snapper, &preview, &panTool};
    EditTool editTool{&doc, &selection, &view, &snapper, &preview, &panTool};
    ViewToolControl control{&view};
    TestCommandHost host{doc, selection, view, control, selectTool, &editTool};
    ExclusiveCommandBus bus{host, &eventBus};

    CommandLifecycleFixture()
    {
        HostUiService::instance()->setService(&ui);
        control.setNavigationTool(&panTool);
        control.setSelectionTool(&selectTool);
        host.attach(bus);
        editTool.setEnabledQuery([this]() { return selectTool.getStatus() == SelectTool::Neutral; });
    }

    ~CommandLifecycleFixture() override
    {
        HostUiService::instance()->setService(nullptr);
    }

    std::unique_ptr<LifecycleProbeCommand> makeCommand(const char* id)
    {
        auto cmd = std::make_unique<LifecycleProbeCommand>();
        cmd->setCommandId(QString::fromLatin1(id));
        return cmd;
    }
};
}  // namespace

TEST_F(CommandLifecycleFixture, 交互命令覆盖全部五种结束结果与严格配对)
{
    // 1. Completed：DispatchScope 内 finish()
    {
        recorder.clear();
        auto cmd = makeCommand("test.cmd.scope_finish");
        auto* raw = cmd.get();
        ASSERT_TRUE(bus.start(std::move(cmd)));
        {
            ExclusiveCommandBus::DispatchScope scope(&bus);
            raw->finish();
            EXPECT_EQ(recorder.commandEvents().size(), 1u);
        }
        const auto events = recorder.commandEvents();
        ASSERT_EQ(events.size(), 2u);
        EXPECT_EQ(events[0].type, EventRecord::Type::Starting);
        EXPECT_EQ(events[0].document, &doc);
        EXPECT_EQ(events[0].view, &view);
        EXPECT_EQ(events[0].commandId, QStringLiteral("test.cmd.scope_finish"));
        EXPECT_EQ(events[0].kind, CommandKind::Exclusive);
        EXPECT_EQ(events[1].type, EventRecord::Type::Ended);
        EXPECT_EQ(events[1].document, &doc);
        EXPECT_EQ(events[1].view, &view);
        EXPECT_EQ(events[1].commandId, QStringLiteral("test.cmd.scope_finish"));
        EXPECT_EQ(events[1].kind, CommandKind::Exclusive);
        EXPECT_EQ(events[1].outcome, CommandFinishOutcome::Completed);
    }

    // 2. Completed：分发范围外 0ms 定时器 finish()
    {
        recorder.clear();
        auto cmd = makeCommand("test.cmd.async_finish");
        auto* raw = cmd.get();
        ASSERT_TRUE(bus.start(std::move(cmd)));
        raw->finish();
        for (int i = 0; i < 5 && bus.hasActiveCommand(); ++i)
        {
            QCoreApplication::processEvents();
        }
        EXPECT_FALSE(bus.hasActiveCommand());
        const auto events = recorder.commandEvents();
        ASSERT_EQ(events.size(), 2u);
        EXPECT_EQ(events[1].type, EventRecord::Type::Ended);
        EXPECT_EQ(events[1].outcome, CommandFinishOutcome::Completed);
    }

    // 3. Completed：activate() 内直接 finishOnActivate
    {
        recorder.clear();
        auto cmd = makeCommand("test.cmd.immediate_finish");
        cmd->finishOnActivate = true;
        ASSERT_TRUE(bus.start(std::move(cmd)));
        EXPECT_FALSE(bus.hasActiveCommand());
        const auto events = recorder.commandEvents();
        ASSERT_EQ(events.size(), 2u);
        EXPECT_EQ(events[0].type, EventRecord::Type::Starting);
        EXPECT_EQ(events[1].type, EventRecord::Type::Ended);
        EXPECT_EQ(events[1].outcome, CommandFinishOutcome::Completed);
    }

    // 4. Cancelled：endCommand(Cancelled) 与 host.killAllActions()
    {
        recorder.clear();
        ASSERT_TRUE(bus.start(makeCommand("test.cmd.cancel_direct")));
        ASSERT_TRUE(bus.endCommand(CommandEndReason::Cancelled));
        ASSERT_EQ(recorder.commandEvents().size(), 2u);
        EXPECT_EQ(recorder.commandEvents()[1].outcome, CommandFinishOutcome::Cancelled);

        recorder.clear();
        ASSERT_TRUE(bus.start(makeCommand("test.cmd.cancel_killall")));
        ASSERT_TRUE(host.killAllActions());
        ASSERT_EQ(recorder.commandEvents().size(), 2u);
        EXPECT_EQ(recorder.commandEvents()[1].outcome, CommandFinishOutcome::Cancelled);
    }

    // 5. Cancelled：onEndRequested(Cancelled) 内自调 finish()（类似 DrawMTextCommand）
    //    仅发一次 Ended(Cancelled)，不误报 Completed 也不双发
    {
        recorder.clear();
        auto cmd = makeCommand("test.cmd.self_finish_on_end");
        cmd->selfFinishOnEndRequest = true;
        ASSERT_TRUE(bus.start(std::move(cmd)));
        ASSERT_TRUE(bus.endCommand(CommandEndReason::Cancelled));
        const auto events = recorder.commandEvents();
        ASSERT_EQ(events.size(), 2u);
        EXPECT_EQ(events[0].type, EventRecord::Type::Starting);
        EXPECT_EQ(events[1].type, EventRecord::Type::Ended);
        EXPECT_EQ(events[1].outcome, CommandFinishOutcome::Cancelled);
    }

    // 6. Replaced：启动新命令替换旧命令、以及 endAll(Replaced)
    {
        recorder.clear();
        ASSERT_TRUE(bus.start(makeCommand("test.cmd.first")));
        ASSERT_TRUE(bus.start(makeCommand("test.cmd.second")));
        ASSERT_TRUE(bus.endAll(CommandEndReason::Replaced));
        const auto events = recorder.commandEvents();
        ASSERT_EQ(events.size(), 4u);
        EXPECT_EQ(events[0].type, EventRecord::Type::Starting);
        EXPECT_EQ(events[0].commandId, QStringLiteral("test.cmd.first"));
        EXPECT_EQ(events[1].type, EventRecord::Type::Ended);
        EXPECT_EQ(events[1].commandId, QStringLiteral("test.cmd.first"));
        EXPECT_EQ(events[1].outcome, CommandFinishOutcome::Replaced);
        EXPECT_EQ(events[2].type, EventRecord::Type::Starting);
        EXPECT_EQ(events[2].commandId, QStringLiteral("test.cmd.second"));
        EXPECT_EQ(events[3].type, EventRecord::Type::Ended);
        EXPECT_EQ(events[3].commandId, QStringLiteral("test.cmd.second"));
        EXPECT_EQ(events[3].outcome, CommandFinishOutcome::Replaced);
    }

    // 7. ViewClosed：endAll(ViewClosing) 忽略否决，以及 ~ExclusiveCommandBus() 析构残留命令
    {
        recorder.clear();
        auto cmd = makeCommand("test.cmd.view_close");
        cmd->allowEnd = false;
        ASSERT_TRUE(bus.start(std::move(cmd)));
        ASSERT_TRUE(bus.endAll(CommandEndReason::ViewClosing));
        ASSERT_EQ(recorder.commandEvents().size(), 2u);
        EXPECT_EQ(recorder.commandEvents()[1].outcome, CommandFinishOutcome::ViewClosed);

        recorder.clear();
        {
            TestCommandHost localHost{doc, selection, view, control, selectTool};
            ExclusiveCommandBus localBus{localHost, &eventBus};
            localHost.attach(localBus);
            ASSERT_TRUE(localBus.start(makeCommand("test.cmd.dtor_close")));
        }
        const auto events = recorder.commandEvents();
        ASSERT_EQ(events.size(), 2u);
        EXPECT_EQ(events[0].type, EventRecord::Type::Starting);
        EXPECT_EQ(events[1].type, EventRecord::Type::Ended);
        EXPECT_EQ(events[1].commandId, QStringLiteral("test.cmd.dtor_close"));
        EXPECT_EQ(events[1].outcome, CommandFinishOutcome::ViewClosed);
    }

    // 8. Failed：activate() 返回 false，以及返回 true 但 isActive() 为 false
    {
        recorder.clear();
        auto failFalse = makeCommand("test.cmd.fail_false");
        failFalse->activateResult = false;
        EXPECT_FALSE(bus.start(std::move(failFalse)));
        EXPECT_FALSE(bus.hasActiveCommand());
        ASSERT_EQ(recorder.commandEvents().size(), 2u);
        EXPECT_EQ(recorder.commandEvents()[0].type, EventRecord::Type::Starting);
        EXPECT_EQ(recorder.commandEvents()[1].type, EventRecord::Type::Ended);
        EXPECT_EQ(recorder.commandEvents()[1].outcome, CommandFinishOutcome::Failed);

        recorder.clear();
        auto failInactive = makeCommand("test.cmd.fail_inactive");
        failInactive->deactivateOnActivateReturnTrue = true;
        EXPECT_FALSE(bus.start(std::move(failInactive)));
        EXPECT_FALSE(bus.hasActiveCommand());
        ASSERT_EQ(recorder.commandEvents().size(), 2u);
        EXPECT_EQ(recorder.commandEvents()[0].type, EventRecord::Type::Starting);
        EXPECT_EQ(recorder.commandEvents()[1].type, EventRecord::Type::Ended);
        EXPECT_EQ(recorder.commandEvents()[1].outcome, CommandFinishOutcome::Failed);
    }
}

TEST_F(CommandLifecycleFixture, 否决时不误发Ended且回调顺序与重入安全)
{
    auto mode = std::make_unique<LifecycleProbeMode>();
    auto* rawMode = mode.get();
    bus.enterEditMode(std::move(mode));
    ASSERT_EQ(rawMode->resumed, 1);

    auto cmd = makeCommand("test.cmd.veto");
    auto* rawCmd = cmd.get();
    rawCmd->allowEnd = false;

    bool hasActiveAtEnded = true;
    int resumedAtEnded = -1;
    ScopedEventSubscription orderSub = eventBus.subscribe<CommandEndedEvent>(
        [&](const CommandEndedEvent&)
        {
            hasActiveAtEnded = bus.hasActiveCommand();
            resumedAtEnded = rawMode->resumed;
        });

    ASSERT_TRUE(bus.start(std::move(cmd)));
    recorder.clear();

    // 命令否决 endCommand(Cancelled) 与替换启动：无 Ended、无被拒命令 Starting
    EXPECT_FALSE(bus.endCommand(CommandEndReason::Cancelled));
    EXPECT_FALSE(bus.start(makeCommand("test.cmd.rejected")));
    EXPECT_TRUE(recorder.commandEvents().empty());

    // 命令同意但编辑模式否决 endAll(Cancelled)：仍无 Ended
    rawCmd->allowEnd = true;
    rawMode->allowEnd = false;
    EXPECT_FALSE(bus.endAll(CommandEndReason::Cancelled));
    EXPECT_TRUE(recorder.commandEvents().empty());

    // 命令随后自行 finish()：正常发出 Completed（未被此前被否决的 Cancelled 污染）
    {
        ExclusiveCommandBus::DispatchScope scope(&bus);
        rawCmd->finish();
    }
    ASSERT_EQ(recorder.commandEvents().size(), 1u);
    EXPECT_EQ(recorder.commandEvents()[0].outcome, CommandFinishOutcome::Completed);
    // Ended 发布时机须晚于停用与编辑模式恢复
    EXPECT_FALSE(hasActiveAtEnded);
    EXPECT_EQ(resumedAtEnded, 2);

    // onEndRequested 回调期间重入 start/endCommand 被忽略，无多余事件
    rawMode->allowEnd = true;
    auto reentry = makeCommand("test.cmd.reentry");
    reentry->duringEndRequest = [&]()
    {
        EXPECT_FALSE(bus.start(makeCommand("test.cmd.intruder")));
        EXPECT_FALSE(bus.endCommand(CommandEndReason::Cancelled));
    };
    recorder.clear();
    ASSERT_TRUE(bus.start(std::move(reentry)));
    ASSERT_TRUE(bus.endCommand(CommandEndReason::Cancelled));
    ASSERT_EQ(recorder.commandEvents().size(), 2u);
    EXPECT_EQ(recorder.commandEvents()[0].commandId, QStringLiteral("test.cmd.reentry"));
    EXPECT_EQ(recorder.commandEvents()[1].commandId, QStringLiteral("test.cmd.reentry"));
    EXPECT_EQ(recorder.commandEvents()[1].outcome, CommandFinishOutcome::Cancelled);
}

TEST_F(CommandLifecycleFixture, CommandDispatcher即时命令配对起止且交互命令不双发)
{
    ScopedCommandReg reg;
    DraftingSettings draftingSettings(false, &eventBus);
    CoreCommandsScope coreCommands(draftingSettings);

    bool returnNull = true;
    bool activateOk = true;
    ASSERT_TRUE(reg.addExclusive(
        QStringLiteral("test.disp_lc.excl"),
        [&](const CommandContext&) -> std::unique_ptr<IExclusiveCommand>
        {
            if (returnNull)
            {
                return nullptr;
            }
            auto cmd = makeCommand("test.disp_lc.excl");
            cmd->activateResult = activateOk;
            return cmd;
        }));
    ASSERT_TRUE(reg.addExclusive(
        QStringLiteral("test.disp_lc.unint"),
        [&](const CommandContext&) -> std::unique_ptr<IExclusiveCommand>
        {
            auto cmd = makeCommand("test.disp_lc.unint");
            cmd->uninterruptible = true;
            cmd->allowEnd = false;
            return cmd;
        }));
    ASSERT_TRUE(reg.addInstant(
        QStringLiteral("test.disp_lc.app_inst"),
        [](const CommandContext&) {},
        {.scope = CommandScope::Application}));
    ASSERT_TRUE(reg.addInstant(
        QStringLiteral("test.disp_lc.end_unint"),
        [](const CommandContext&) {},
        {.instantInterrupt = InstantInterrupt::EndUninterruptible}));
    ASSERT_TRUE(reg.addInstant(
        QStringLiteral("test.disp_lc.doc_only"),
        [](const CommandContext&) {},
        {.scope = CommandScope::Document}));

    FakeDocumentManager docs;
    CommandDispatcher dispatcher(&docs, &eventBus);

    // 1. 无文档时：NotFound / Disabled 零事件，Application 即时命令精确 1 对 Starting/Ended
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.missing")), DispatchStatus::NotFound);
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.doc_only")), DispatchStatus::Disabled);
    EXPECT_TRUE(recorder.commandEvents().empty());

    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.app_inst")), DispatchStatus::Executed);
    ASSERT_EQ(recorder.commandEvents().size(), 2u);
    EXPECT_EQ(recorder.commandEvents()[0].type, EventRecord::Type::Starting);
    EXPECT_EQ(recorder.commandEvents()[0].kind, CommandKind::Instant);
    EXPECT_EQ(recorder.commandEvents()[0].document, nullptr);
    EXPECT_EQ(recorder.commandEvents()[1].type, EventRecord::Type::Ended);
    EXPECT_EQ(recorder.commandEvents()[1].kind, CommandKind::Instant);
    EXPECT_EQ(recorder.commandEvents()[1].outcome, CommandFinishOutcome::Completed);

    // 2. 绑定宿主：工厂返回空零事件；激活失败精确 1 对；正常启动仅 1 条 Starting（不双发）
    docs.currentHost = &host;
    recorder.clear();
    returnNull = true;
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.excl")), DispatchStatus::RejectedByFactory);
    EXPECT_TRUE(recorder.commandEvents().empty());

    returnNull = false;
    activateOk = false;
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.excl")), DispatchStatus::BlockedByInterrupt);
    ASSERT_EQ(recorder.commandEvents().size(), 2u);
    EXPECT_EQ(recorder.commandEvents()[0].type, EventRecord::Type::Starting);
    EXPECT_EQ(recorder.commandEvents()[1].type, EventRecord::Type::Ended);
    EXPECT_EQ(recorder.commandEvents()[1].outcome, CommandFinishOutcome::Failed);

    recorder.clear();
    activateOk = true;
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.excl")), DispatchStatus::Started);
    ASSERT_EQ(recorder.commandEvents().size(), 1u);
    EXPECT_EQ(recorder.commandEvents()[0].type, EventRecord::Type::Starting);
    EXPECT_EQ(recorder.commandEvents()[0].kind, CommandKind::Exclusive);

    // 3. edit.kill_all 顺序：Starting(edit.kill_all) -> Ended(excl, Cancelled) -> Ended(edit.kill_all, Completed)
    recorder.clear();
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("edit.kill_all")), DispatchStatus::Executed);
    ASSERT_EQ(recorder.commandEvents().size(), 3u);
    EXPECT_EQ(recorder.commandEvents()[0].type, EventRecord::Type::Starting);
    EXPECT_EQ(recorder.commandEvents()[0].commandId, QStringLiteral("edit.kill_all"));
    EXPECT_EQ(recorder.commandEvents()[0].kind, CommandKind::Instant);
    EXPECT_EQ(recorder.commandEvents()[1].type, EventRecord::Type::Ended);
    EXPECT_EQ(recorder.commandEvents()[1].commandId, QStringLiteral("test.disp_lc.excl"));
    EXPECT_EQ(recorder.commandEvents()[1].outcome, CommandFinishOutcome::Cancelled);
    EXPECT_EQ(recorder.commandEvents()[2].type, EventRecord::Type::Ended);
    EXPECT_EQ(recorder.commandEvents()[2].commandId, QStringLiteral("edit.kill_all"));
    EXPECT_EQ(recorder.commandEvents()[2].outcome, CommandFinishOutcome::Completed);

    // 4. EndUninterruptible 被否决零事件；放行后先 Ended(prev, Replaced) 再 Starting/Ended(inst)
    ASSERT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.unint")), DispatchStatus::Started);
    auto* unintCmd = static_cast<LifecycleProbeCommand*>(bus.activeCommand());
    recorder.clear();
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.end_unint")), DispatchStatus::BlockedByInterrupt);
    EXPECT_TRUE(recorder.commandEvents().empty());

    unintCmd->allowEnd = true;
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.end_unint")), DispatchStatus::Executed);
    ASSERT_EQ(recorder.commandEvents().size(), 3u);
    EXPECT_EQ(recorder.commandEvents()[0].type, EventRecord::Type::Ended);
    EXPECT_EQ(recorder.commandEvents()[0].commandId, QStringLiteral("test.disp_lc.unint"));
    EXPECT_EQ(recorder.commandEvents()[0].outcome, CommandFinishOutcome::Replaced);
    EXPECT_EQ(recorder.commandEvents()[1].type, EventRecord::Type::Starting);
    EXPECT_EQ(recorder.commandEvents()[1].commandId, QStringLiteral("test.disp_lc.end_unint"));
    EXPECT_EQ(recorder.commandEvents()[2].type, EventRecord::Type::Ended);
    EXPECT_EQ(recorder.commandEvents()[2].commandId, QStringLiteral("test.disp_lc.end_unint"));
    EXPECT_EQ(recorder.commandEvents()[2].outcome, CommandFinishOutcome::Completed);

    // 5. 扩展侧经 IExtensionContext::onCommandStarting/onCommandEnded 接收并在 Shutdown 后自动退订
    FakeExtensionHost extHost;
    extHost.eventBusOverride = &eventBus;
    extHost.documents = &docs;
    auto ext = std::make_unique<CommandEventProbeExtension>();
    auto* rawExt = ext.get();
    auto& manager = ExtensionManager::instance();
    ASSERT_TRUE(manager.Register(std::move(ext)));
    manager.BootAll(extHost);

    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.app_inst")), DispatchStatus::Executed);
    EXPECT_EQ(rawExt->startingCount, 1);
    EXPECT_EQ(rawExt->endedCount, 1);
    EXPECT_EQ(rawExt->lastEndedId, QStringLiteral("test.disp_lc.app_inst"));
    EXPECT_EQ(rawExt->lastOutcome, CommandFinishOutcome::Completed);

    manager.Shutdown();
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp_lc.app_inst")), DispatchStatus::Executed);
    EXPECT_EQ(rawExt->startingCount, 1);
    EXPECT_EQ(rawExt->endedCount, 1);
}

TEST(CommandLifecycleViewTest, MDIWindow与UITabDrawWidget透传AppEventBus且空总线安全)
{
    SilentCommandUi ui;
    HostUiService::instance()->setService(&ui);

    FakeDocumentManager docs;
    AppEventBus eventBus;
    LifecycleEventRecorder recorder(eventBus);
    DocumentLifecycleCoordinator coordinator(eventBus);
    DraftingSettings draftingSettings(false, &eventBus);

    QWidget container;
    QMdiArea mdiArea(&container);

    // 1. 直接构造带 eventBus 的 MDIWindow
    {
        auto mdi = std::make_unique<MDIWindow>(docs, &mdiArea, Qt::WindowType::Widget, &eventBus);
        GuiDocumentView* view = mdi->getDocumentView();
        auto* uiView = qobject_cast<UIView*>(view);
        ASSERT_NE(uiView, nullptr);

        auto cmd = std::make_unique<LifecycleProbeCommand>();
        cmd->setCommandId(QStringLiteral("test.mdi.cmd"));
        ASSERT_TRUE(uiView->startCommand(std::move(cmd)));
        ASSERT_TRUE(uiView->killAllActions());

        const auto events = recorder.commandEvents();
        ASSERT_EQ(events.size(), 2u);
        EXPECT_EQ(events[0].type, EventRecord::Type::Starting);
        EXPECT_EQ(events[0].document, mdi->getDocument());
        EXPECT_EQ(events[0].view, view);
        EXPECT_EQ(events[0].commandId, QStringLiteral("test.mdi.cmd"));
        EXPECT_EQ(events[1].type, EventRecord::Type::Ended);
        EXPECT_EQ(events[1].document, mdi->getDocument());
        EXPECT_EQ(events[1].view, view);
        EXPECT_EQ(events[1].outcome, CommandFinishOutcome::Cancelled);
    }

    // 2. eventBus == nullptr 时安全无崩溃
    {
        auto mdiNoBus = std::make_unique<MDIWindow>(docs, &mdiArea, Qt::WindowType::Widget, nullptr);
        auto* uiView = qobject_cast<UIView*>(mdiNoBus->getDocumentView());
        ASSERT_NE(uiView, nullptr);
        auto cmd = std::make_unique<LifecycleProbeCommand>();
        cmd->setCommandId(QStringLiteral("test.mdi.nobus"));
        EXPECT_TRUE(uiView->startCommand(std::move(cmd)));
        EXPECT_TRUE(uiView->killAllActions());
    }

    // 3. UITabDrawWidget::createMdiWindow() 自动透传 DocumentLifecycleCoordinator::eventBus()
    {
        UITabDrawWidget tabs(&container, docs, coordinator, draftingSettings);
        tabs.createTabDrawWidget(&mdiArea, nullptr, nullptr);
        MDIWindow* w = tabs.getCurrentMdiWindow();
        ASSERT_NE(w, nullptr);
        auto* uiView = qobject_cast<UIView*>(w->getDocumentView());
        ASSERT_NE(uiView, nullptr);
        recorder.clear();

        auto cmd = std::make_unique<LifecycleProbeCommand>();
        cmd->setCommandId(QStringLiteral("test.tab.cmd"));
        ASSERT_TRUE(uiView->startCommand(std::move(cmd)));
        ASSERT_TRUE(uiView->killAllActions());

        const auto events = recorder.commandEvents();
        ASSERT_EQ(events.size(), 2u);
        EXPECT_EQ(events[0].commandId, QStringLiteral("test.tab.cmd"));
        EXPECT_EQ(events[0].document, w->getDocument());
        EXPECT_EQ(events[1].outcome, CommandFinishOutcome::Cancelled);
    }

    HostUiService::instance()->setService(nullptr);
}

TEST(DraftingSettingsEventTest, 草图设置变更同步发布并支持与即时命令嵌套有序)
{
    SilentCommandUi ui;
    HostUiService::instance()->setService(&ui);

    AppEventBus eventBus;
    LifecycleEventRecorder recorder(eventBus);
    DraftingSettings settings(false, &eventBus);
    CoreCommandsScope coreCommands(settings);
    CommandDispatcher dispatcher(nullptr, &eventBus);

    // 同值设置不发布事件
    settings.setSnapMode(settings.snapMode());
    EXPECT_TRUE(recorder.draftingEvents().empty());

    // 直接切换捕捉模式发布事件
    settings.toggleSnapEndpoint();
    ASSERT_EQ(recorder.draftingEvents().size(), 1u);
    EXPECT_TRUE(recorder.draftingEvents()[0].snapMode.snapEndpoint);

    // 经 CommandDispatcher 派发正交切换：Starting -> DraftingChanged -> Ended
    recorder.clear();
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("restrict.toggle_orthogonal")), DispatchStatus::Executed);
    ASSERT_EQ(recorder.records.size(), 3u);
    EXPECT_EQ(recorder.records[0].type, EventRecord::Type::Starting);
    EXPECT_EQ(recorder.records[0].commandId, QStringLiteral("restrict.toggle_orthogonal"));
    EXPECT_EQ(recorder.records[1].type, EventRecord::Type::DraftingChanged);
    EXPECT_EQ(recorder.records[1].snapMode.restriction, DM::RestrictOrthogonal);
    EXPECT_EQ(recorder.records[2].type, EventRecord::Type::Ended);
    EXPECT_EQ(recorder.records[2].outcome, CommandFinishOutcome::Completed);

    // 解除绑定后不再发布事件
    recorder.clear();
    settings.setEventBus(nullptr);
    settings.toggleSnapGrid();
    EXPECT_TRUE(recorder.draftingEvents().empty());

    HostUiService::instance()->setService(nullptr);
}

TEST(CommandBinderLifecycleTest, RAII订阅覆盖四类事件无重复刷新且析构安全)
{
    AppEventBus eventBus;
    DraftingSettings settings(false, &eventBus);
    CoreCommandsScope coreCommands(settings);
    FakeDocumentManager docs;
    CommandDispatcher dispatcher(&docs, &eventBus);

    ScopedCommandReg reg;
    bool commandAllowed = false;
    ASSERT_TRUE(reg.addInstant(
        QStringLiteral("test.binder_lc.guarded"),
        [](const CommandContext&) {},
        {.canExecute = [&](const CommandQueryContext&) { return commandAllowed; }}));

    // 1. 仅注入 eventBus（不传 draftingSettings）时，4 类事件全部触发刷新
    {
        UICommandBinder binder(dispatcher, nullptr, &eventBus);
        QToolButton orthoBtn;
        QAction guardedAction;
        binder.bindButton(&orthoBtn, QStringLiteral("restrict.toggle_orthogonal"));
        binder.bindAction(&guardedAction, QStringLiteral("test.binder_lc.guarded"));
        EXPECT_FALSE(orthoBtn.isChecked());
        EXPECT_FALSE(guardedAction.isEnabled());

        int refreshed = 0;
        QObject::connect(&binder, &UICommandBinder::refreshed, [&]() { ++refreshed; });

        eventBus.publish(ActiveDocumentChangedEvent{});
        eventBus.publish(DocumentHistoryChangedEvent{});

        commandAllowed = true;
        eventBus.publish(CommandEndedEvent{
            .commandId = QStringLiteral("test.binder_lc.other"),
            .kind = CommandKind::Exclusive,
            .outcome = CommandFinishOutcome::Completed,
        });
        EXPECT_TRUE(guardedAction.isEnabled());

        settings.setRestriction(DM::RestrictOrthogonal);
        EXPECT_TRUE(orthoBtn.isChecked());
        EXPECT_EQ(refreshed, 4);
    }

    // 2. binder 已析构：发布四类事件不再触发任何回调（无悬空）
    eventBus.publish(ActiveDocumentChangedEvent{});
    eventBus.publish(DocumentHistoryChangedEvent{});
    eventBus.publish(CommandEndedEvent{});
    eventBus.publish(DraftingSettingsChangedEvent{});

    // 3. 传入绑定到同一 eventBus 的 draftingSettings 时不重复刷新
    {
        UICommandBinder binder(dispatcher, &settings, &eventBus);
        int refreshed = 0;
        QObject::connect(&binder, &UICommandBinder::refreshed, [&]() { ++refreshed; });
        settings.setRestriction(DM::RestrictNothing);
        EXPECT_EQ(refreshed, 1);
    }

    // 4. AppEventBus 先于 UICommandBinder 销毁时，后者析构安全无崩溃
    {
        auto shortLivedBus = std::make_unique<AppEventBus>();
        CommandDispatcher localDispatcher(&docs, shortLivedBus.get());
        auto binder = std::make_unique<UICommandBinder>(localDispatcher, nullptr, shortLivedBus.get());
        shortLivedBus.reset();
        binder.reset();
    }
}
