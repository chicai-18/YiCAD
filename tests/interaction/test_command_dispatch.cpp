/// @file test_command_dispatch.cpp
/// @brief CommandDispatcher 与 CommandLineController 的单元测试（零 shell/ 头文件依赖）
///
/// 覆盖：全部 7 种 DispatchStatus、参数与触发源透传、targetHost 与 IDocumentManager 回退、
/// canExecute/isChecked 查询、commandDispatched/commandStatesChanged 信号、lastCommandId 规则、
/// ext.edit.undo/redo 与 ext.file.* 声明式元数据，以及 CommandLineController 的完整解析流水线
/// （活动命令优先、透明命令前缀、escape、keyconfig.xml 优先于注册表别名、认领未注册静默、
/// snap.free 与 edit.kill_all 命令行执行、空输入策略）。

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <QObject>
#include <QString>
#include <QStringList>

#include "AppDocument.h"
#include "AppEventBus.h"
#include "BaseExclusiveCommand.h"
#include "CommandDispatcher.h"
#include "CommandLineController.h"
#include "CommandRegistry.h"
#include "Commands.h"
#include "CoreCommands.h"
#include "DmColor.h"
#include "DmDocument.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "DmLineTypeTable.h"
#include "DmMText.h"
#include "DmPen.h"
#include "DocumentLifecycleCoordinator.h"
#include "DraftingSettings.h"
#include "EditExtension.h"
#include "EntityTable.h"
#include "ExtensionManager.h"
#include "FileExtension.h"
#include "IEditMode.h"
#include "LineData.h"
#include "MTextData.h"
#include "SelectFirstCommand.h"
#include "SelectionSet.h"
#include "TextExtension.h"
#include "Transaction.h"
#include "support/CommandTestFixture.h"
#include "support/FakeDocumentManager.h"
#include "support/FakeExtensionHost.h"

using namespace yicad_test;

namespace
{
/// @brief RAII 命令注销守卫，避免测试命令污染全局 CommandRegistry 单例
class ScopedCommandRegistration
{
public:
    ~ScopedCommandRegistration()
    {
        for (const QString& id : m_ids)
        {
            CommandRegistry::instance().unregisterCommand(id);
        }
    }

    bool registerInstant(const QString& id, InstantCommand action, CommandInfo info = {})
    {
        if (CommandRegistry::instance().registerInstantCommand(id, std::move(action), std::move(info)))
        {
            m_ids.append(id);
            return true;
        }
        return false;
    }

    bool registerExclusive(const QString& id, ExclusiveCommandFactory factory, CommandInfo info = {})
    {
        if (CommandRegistry::instance().registerExclusiveCommand(id, std::move(factory), std::move(info)))
        {
            m_ids.append(id);
            return true;
        }
        return false;
    }

private:
    QStringList m_ids;
};

/// @brief 最小的测试交互命令，支持控制激活结果与是否否决结束
class DispatchTestCommand : public BaseExclusiveCommand
{
public:
    bool activateOk = true;
    bool allowEnd = true;
    bool uninterruptible = false;
    int endRequests = 0;

    bool isUninterruptible() const override { return uninterruptible; }

protected:
    bool onActivate() override { return activateOk; }
    bool onEndRequested(CommandEndReason) override
    {
        ++endRequests;
        return allowEnd;
    }
    void onDeactivate() override {}
};

/// @brief 接受自定义命令文本并记录右键回退的测试交互命令
class AcceptingTextCommand : public BaseExclusiveCommand
{
public:
    QStringList acceptedTexts;
    QStringList receivedTexts;
    int backCount = 0;

protected:
    bool onActivate() override
    {
        viewToolControl()->activate(&m_tool);
        return true;
    }
    void onDeactivate() override
    {
        viewToolControl()->deactivate(&m_tool);
    }

private:
    class TextTool final : public IViewTool
    {
    public:
        explicit TextTool(AcceptingTextCommand& owner) : m_owner(owner) {}

        ViewToolResult commandEvent(GuiCommandEvent* e) override
        {
            m_owner.receivedTexts.append(e->getCommand());
            if (m_owner.acceptedTexts.contains(e->getCommand()))
            {
                e->accept();
                return ViewToolResult::Handled;
            }
            return ViewToolResult::NotHandled;
        }

        ViewToolResult mouseReleaseEvent(QMouseEvent* e) override
        {
            if (e->button() == Qt::RightButton)
            {
                ++m_owner.backCount;
                return ViewToolResult::Handled;
            }
            return ViewToolResult::NotHandled;
        }

    private:
        AcceptingTextCommand& m_owner;
    };

    TextTool m_tool{*this};
};

/// @brief 可否决结束请求的测试编辑模式
class DispatchTestEditMode : public IEditMode
{
public:
    bool allowEnd = true;
    int endRequests = 0;

    bool onEndRequested(CommandEndReason) override
    {
        ++endRequests;
        return allowEnd;
    }
    void onExit() override {}
    void suspendMode() override {}
    void resumeMode() override {}
    ViewToolResult mousePressEvent(QMouseEvent*) override { return ViewToolResult::NotHandled; }
    ViewToolResult mouseReleaseEvent(QMouseEvent*) override { return ViewToolResult::NotHandled; }
    ViewToolResult mouseMoveEvent(QMouseEvent*) override { return ViewToolResult::NotHandled; }
    ViewToolResult mouseDoubleClickEvent(QMouseEvent*) override { return ViewToolResult::NotHandled; }
    ViewToolResult keyPressEvent(QKeyEvent*) override { return ViewToolResult::NotHandled; }
    ViewToolResult keyReleaseEvent(QKeyEvent*) override { return ViewToolResult::NotHandled; }
    ViewToolResult coordinateEvent(const GePoint3d&) override { return ViewToolResult::NotHandled; }
};
}  // namespace

TEST(CommandDispatcherTest, 覆盖全部即时派发状态参数透传信号与历史记录)
{
    ScopedCommandRegistration reg;
    int runs = 0;
    int noHistRuns = 0;
    QString receivedLayer;
    bool customAllowed = false;
    std::optional<bool> checked = false;

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.disp.instant"),
        [&](const CommandContext& ctx)
        {
            ++runs;
            receivedLayer = ctx.args.string(QStringLiteral("layerName"));
        },
        {
            .isChecked = [&](const CommandQueryContext&) { return checked; },
        }));

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.disp.nohist"),
        [&](const CommandContext&) { ++noHistRuns; },
        {.recordInHistory = false}));

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.disp.guarded"),
        [](const CommandContext&) {},
        {
            .scope = CommandScope::Document,
            .canExecute = [&](const CommandQueryContext&) { return customAllowed; },
        }));

    CommandDispatcher dispatcher;
    std::vector<std::pair<QString, DispatchStatus>> dispatched;
    int stateChanges = 0;
    QObject::connect(&dispatcher, &CommandDispatcher::commandDispatched,
                     [&](const QString& id, DispatchStatus status) { dispatched.emplace_back(id, status); });
    QObject::connect(&dispatcher, &CommandDispatcher::commandStatesChanged, [&]() { ++stateChanges; });

    // 1. NotFound
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.missing")), DispatchStatus::NotFound);
    EXPECT_TRUE(dispatcher.lastCommandId().isEmpty());
    EXPECT_TRUE(dispatched.empty());
    EXPECT_EQ(stateChanges, 0);

    // 2. Disabled（缺少 Document）
    EXPECT_FALSE(dispatcher.canExecute(QStringLiteral("test.disp.guarded")));
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.guarded")), DispatchStatus::Disabled);
    EXPECT_EQ(stateChanges, 0);

    // 3. Executed + 参数 + 信号 + lastCommandId
    CommandArgs args{{QStringLiteral("layerName"), QStringLiteral("Walls")}};
    EXPECT_TRUE(dispatcher.canExecute(QStringLiteral("test.disp.instant")));
    EXPECT_EQ(dispatcher.isChecked(QStringLiteral("test.disp.instant")), std::optional<bool>(false));
    checked = true;
    EXPECT_EQ(dispatcher.isChecked(QStringLiteral("test.disp.instant")), std::optional<bool>(true));

    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.instant"), args), DispatchStatus::Executed);
    EXPECT_EQ(runs, 1);
    EXPECT_EQ(receivedLayer, QStringLiteral("Walls"));
    EXPECT_EQ(dispatcher.lastCommandId(), QStringLiteral("test.disp.instant"));
    ASSERT_EQ(dispatched.size(), 1u);
    EXPECT_EQ(dispatched[0].first, QStringLiteral("test.disp.instant"));
    EXPECT_EQ(dispatched[0].second, DispatchStatus::Executed);
    EXPECT_EQ(stateChanges, 1);

    // 4. recordInHistory == false 不覆盖 lastCommandId
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.nohist")), DispatchStatus::Executed);
    EXPECT_EQ(noHistRuns, 1);
    EXPECT_EQ(dispatcher.lastCommandId(), QStringLiteral("test.disp.instant"));
    EXPECT_EQ(stateChanges, 2);

    // 5. notifyStatesChanged 显式触发
    dispatcher.notifyStatesChanged();
    EXPECT_EQ(stateChanges, 3);
    EXPECT_FALSE(customAllowed);
}

TEST_F(CommandFixture, CommandDispatcher覆盖交互状态回退上下文与打断否决)
{
    ScopedCommandRegistration reg;
    int factoryCalls = 0;
    bool returnNull = true;
    bool activateOk = true;
    IDocumentView* seenView = nullptr;

    ASSERT_TRUE(reg.registerExclusive(
        QStringLiteral("test.disp.excl_app"),
        [&](const CommandContext&) -> std::unique_ptr<IExclusiveCommand>
        {
            ++factoryCalls;
            return nullptr;
        },
        {.scope = CommandScope::Application}));

    ASSERT_TRUE(reg.registerExclusive(
        QStringLiteral("test.disp.excl_factory"),
        [&](const CommandContext& ctx) -> std::unique_ptr<IExclusiveCommand>
        {
            ++factoryCalls;
            seenView = ctx.view;
            if (returnNull)
            {
                return nullptr;
            }
            auto cmd = std::make_unique<DispatchTestCommand>();
            cmd->activateOk = activateOk;
            return cmd;
        }));

    ASSERT_TRUE(reg.registerExclusive(
        QStringLiteral("test.disp.excl_endall"),
        [](const CommandContext&) -> std::unique_ptr<IExclusiveCommand>
        {
            return std::make_unique<DispatchTestCommand>();
        },
        {.exclusiveInterrupt = ExclusiveInterrupt::EndAll}));

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.disp.inst_endall"),
        [](const CommandContext&) {},
        {.instantInterrupt = InstantInterrupt::EndAll}));

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.disp.inst_unint"),
        [](const CommandContext&) {},
        {.instantInterrupt = InstantInterrupt::EndUninterruptible}));

    FakeDocumentManager docs;
    CommandDispatcher dispatcher(&docs);

    // 1. 显式 Application 作用域的交互命令在无宿主时返回 NoTargetView
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.excl_app")), DispatchStatus::NoTargetView);
    EXPECT_EQ(factoryCalls, 0);

    // 2. 通过 FakeDocumentManager 仅提供 currentHost 时，buildQueryContext 自动回退补齐 document/view/selection
    docs.currentHost = &host;
    returnNull = true;
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.excl_factory")), DispatchStatus::RejectedByFactory);
    EXPECT_EQ(factoryCalls, 1);
    EXPECT_EQ(seenView, &view);

    // 3. 激活失败返回 BlockedByInterrupt 且不记入历史
    returnNull = false;
    activateOk = false;
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.excl_factory")), DispatchStatus::BlockedByInterrupt);
    EXPECT_TRUE(dispatcher.lastCommandId().isEmpty());

    // 4. 正常启动返回 Started 并记入历史
    activateOk = true;
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.excl_factory")), DispatchStatus::Started);
    EXPECT_EQ(bus.activeCommandId(), QStringLiteral("test.disp.excl_factory"));
    EXPECT_EQ(dispatcher.lastCommandId(), QStringLiteral("test.disp.excl_factory"));

    // 5. 即时命令 EndUninterruptible 被不可打断命令否决
    auto unintCmd = std::make_unique<DispatchTestCommand>();
    DispatchTestCommand* rawUnint = unintCmd.get();
    rawUnint->uninterruptible = true;
    rawUnint->allowEnd = false;
    ASSERT_TRUE(bus.start(std::move(unintCmd)));
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.inst_unint")), DispatchStatus::BlockedByInterrupt);
    EXPECT_EQ(rawUnint->endRequests, 1);

    // 6. 即时命令 EndAll 与交互命令 ExclusiveInterrupt::EndAll 被编辑模式否决
    rawUnint->allowEnd = true;
    auto editMode = std::make_unique<DispatchTestEditMode>();
    DispatchTestEditMode* rawMode = editMode.get();
    rawMode->allowEnd = false;
    bus.enterEditMode(std::move(editMode));

    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.inst_endall")), DispatchStatus::BlockedByInterrupt);
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.excl_endall")), DispatchStatus::BlockedByInterrupt);
    EXPECT_EQ(bus.editMode(), rawMode);

    // 7. 放行后 EndAll 交互命令成功启动并退出编辑模式
    rawMode->allowEnd = true;
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.disp.excl_endall")), DispatchStatus::Started);
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(bus.activeCommandId(), QStringLiteral("test.disp.excl_endall"));
    EXPECT_EQ(dispatcher.lastCommandId(), QStringLiteral("test.disp.excl_endall"));
}

TEST(CommandDispatcherTest, 撤销重做与文件命令声明式元数据)
{
    FakeExtensionHost extHost;
    FakeDocumentManager docs;
    extHost.documents = &docs;

    auto& manager = ExtensionManager::instance();
    ASSERT_TRUE(manager.Register(std::make_unique<EditExtension>()));
    ASSERT_TRUE(manager.Register(std::make_unique<FileExtension>()));
    manager.BootAll(extHost);

    CommandDispatcher dispatcher(&docs);
    const CommandRegistry& registry = CommandRegistry::instance();

    // 文件命令作用域与历史标记
    for (const char* id : {"ext.file.new", "ext.file.open", "ext.file.export_image"})
    {
        EXPECT_EQ(registry.scope(QString::fromLatin1(id)), CommandScope::Application) << id;
        EXPECT_FALSE(registry.recordInHistory(QString::fromLatin1(id))) << id;
        EXPECT_TRUE(dispatcher.canExecute(QString::fromLatin1(id))) << id;
    }
    for (const char* id : {"ext.file.save", "ext.file.save_as"})
    {
        EXPECT_EQ(registry.scope(QString::fromLatin1(id)), CommandScope::Document) << id;
        EXPECT_FALSE(registry.recordInHistory(QString::fromLatin1(id))) << id;
        EXPECT_FALSE(dispatcher.canExecute(QString::fromLatin1(id))) << id;
    }

    // 撤销/重做：无文档时禁用
    EXPECT_EQ(registry.scope(QStringLiteral("ext.edit.undo")), CommandScope::Document);
    EXPECT_EQ(registry.scope(QStringLiteral("ext.edit.redo")), CommandScope::Document);
    EXPECT_FALSE(registry.recordInHistory(QStringLiteral("ext.edit.undo")));
    EXPECT_FALSE(registry.recordInHistory(QStringLiteral("ext.edit.redo")));
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.edit.undo")), DispatchStatus::Disabled);
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.edit.redo")), DispatchStatus::Disabled);

    // 有文档但双栈为空时仍禁用
    DmDocument doc;
    docs.current = &doc;
    EXPECT_TRUE(dispatcher.canExecute(QStringLiteral("ext.file.save")));
    EXPECT_TRUE(dispatcher.canExecute(QStringLiteral("ext.file.save_as")));
    EXPECT_FALSE(dispatcher.canExecute(QStringLiteral("ext.edit.undo")));
    EXPECT_FALSE(dispatcher.canExecute(QStringLiteral("ext.edit.redo")));

    // 通过事务提交一条直线：undo 可用、redo 不可用
    auto* line = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
    {
        Transaction tx("AddLine", &doc);
        tx.start();
        doc.activeSpace()->add(line);
        tx.commit();
    }
    EXPECT_TRUE(dispatcher.canExecute(QStringLiteral("ext.edit.undo")));
    EXPECT_FALSE(dispatcher.canExecute(QStringLiteral("ext.edit.redo")));

    // 执行 undo：redo 变为可用，且不覆盖 lastCommandId
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.edit.undo")), DispatchStatus::Executed);
    EXPECT_FALSE(dispatcher.canExecute(QStringLiteral("ext.edit.undo")));
    EXPECT_TRUE(dispatcher.canExecute(QStringLiteral("ext.edit.redo")));
    EXPECT_TRUE(dispatcher.lastCommandId().isEmpty());

    // 执行 redo：undo 恢复可用
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.edit.redo")), DispatchStatus::Executed);
    EXPECT_TRUE(dispatcher.canExecute(QStringLiteral("ext.edit.undo")));
    EXPECT_FALSE(dispatcher.canExecute(QStringLiteral("ext.edit.redo")));

    manager.Shutdown();
}

TEST_F(CommandFixture, EditExtension全选命令元数据与事件语义)
{
    FakeExtensionHost extHost;
    FakeDocumentManager docs;
    extHost.documents = &docs;

    AppEventBus& eventBus = extHost.events;
    DocumentLifecycleCoordinator coordinator(eventBus);
    auto& manager = ExtensionManager::instance();
    ASSERT_TRUE(manager.Register(std::make_unique<EditExtension>()));
    ASSERT_TRUE(manager.Register(std::make_unique<TextExtension>()));
    manager.BootAll(extHost);

    CommandDispatcher dispatcher(&docs, &eventBus);
    const CommandRegistry& registry = CommandRegistry::instance();
    const QString selectAllId = QStringLiteral("ext.edit.select_all");

    EXPECT_EQ(registry.kind(selectAllId), CommandKind::Instant);
    EXPECT_EQ(registry.scope(selectAllId), CommandScope::Document);
    EXPECT_EQ(registry.instantInterrupt(selectAllId), InstantInterrupt::EndUninterruptible);
    EXPECT_FALSE(registry.recordInHistory(selectAllId));

    // 1. 无文档或无选择集时禁用
    EXPECT_FALSE(dispatcher.canExecute(selectAllId));
    EXPECT_EQ(dispatcher.dispatch(selectAllId), DispatchStatus::Disabled);

    AppDocument appDoc(docs);
    DmDocument& targetDoc = appDoc.document();
    SelectionSet& targetSel = appDoc.selection();
    docs.current = &targetDoc;
    EXPECT_FALSE(dispatcher.canExecute(selectAllId));
    EXPECT_EQ(dispatcher.dispatch(selectAllId), DispatchStatus::Disabled);

    // 接入选择集与生命周期协调器（模拟真实视图/宿主链）
    FakeDocumentView targetView;
    Preview targetPreview(&targetSel, &targetView);
    Snapper targetSnapper(&targetDoc, &targetView);
    PanZoomTool targetPanTool(&targetView);
    SelectTool targetSelectTool(&targetDoc, &targetSel, &targetView, &targetSnapper, &targetPreview, &targetPanTool);
    EditTool targetEditTool(&targetDoc, &targetSel, &targetView, &targetSnapper, &targetPreview, &targetPanTool);
    ViewToolControl targetControl(&targetView);
    targetControl.setNavigationTool(&targetPanTool);
    targetControl.setSelectionTool(&targetSelectTool);
    TestCommandHost targetHost(targetDoc, targetSel, targetView, targetControl, targetSelectTool, &targetEditTool);
    ExclusiveCommandBus targetBus(targetHost, &eventBus);
    targetHost.attach(targetBus);

    docs.currentView = nullptr;
    docs.currentHost = &targetHost;
    docs.selections[&targetDoc] = &targetSel;
    coordinator.registerDocument(appDoc, &targetView, &targetHost);

    // 2. 记录一条 history 命令，确保全选不覆盖 lastCommandId
    ScopedCommandRegistration reg;
    ASSERT_TRUE(reg.registerInstant(QStringLiteral("test.sa.prev"), [](const CommandContext&) {},
                                    {.recordInHistory = true}));
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("test.sa.prev")), DispatchStatus::Executed);
    EXPECT_EQ(dispatcher.lastCommandId(), QStringLiteral("test.sa.prev"));

    // 3. 仅有 1 个 DmMText 时全选：以 Programmatic 原因触发且不误弹 TextExtension 属性面板
    std::vector<SelectionChangeReason> reasons;
    auto selSub = eventBus.subscribe<SelectionChangedEvent>(
        [&](const SelectionChangedEvent& event)
        {
            if (event.document == &targetDoc)
            {
                reasons.push_back(event.reason);
            }
        });

    auto* mtext = new DmMText(nullptr, MTextData());
    targetDoc.activeSpace()->add_direct(mtext);
    EXPECT_TRUE(dispatcher.canExecute(selectAllId));
    EXPECT_EQ(dispatcher.dispatch(selectAllId), DispatchStatus::Executed);
    EXPECT_EQ(targetSel.count(), 1);
    EXPECT_TRUE(targetSel.contains(mtext));
    ASSERT_EQ(reasons.size(), 1u);
    EXPECT_EQ(reasons[0], SelectionChangeReason::Programmatic);
    EXPECT_FALSE(targetBus.hasActiveCommand());
    EXPECT_EQ(dispatcher.lastCommandId(), QStringLiteral("test.sa.prev"));

    // 4. 跳过隐藏与锁定实体，仅选中可见未锁定实体
    targetSel.clear();
    reasons.clear();
    auto* lockedLayer = new DmLayer();
    lockedLayer->setDocument(&targetDoc);
    lockedLayer->setData(
        DmLayerData(QStringLiteral("LockedLayer"),
                    DmPen(DmColor(255, 0, 0), DM::Width05, targetDoc.getLineTypeTable()->continuousId()), false, true));
    targetDoc.getLayerTable()->add_direct(lockedLayer);

    auto* visibleLine = new DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    auto* hiddenLine = new DmLine(nullptr, LineData(GePoint3d(0.0, 5.0, 0.0), GePoint3d(10.0, 5.0, 0.0)));
    hiddenLine->setVisible(false);
    auto* lockedLine = new DmLine(nullptr, LineData(GePoint3d(0.0, 10.0, 0.0), GePoint3d(10.0, 10.0, 0.0)));
    lockedLine->setLayer(lockedLayer);
    lockedLayer->lock(true);
    targetDoc.activeSpace()->add_direct(visibleLine);
    targetDoc.activeSpace()->add_direct(hiddenLine);
    targetDoc.activeSpace()->add_direct(lockedLine);

    EXPECT_EQ(dispatcher.dispatch(selectAllId), DispatchStatus::Executed);
    EXPECT_EQ(targetSel.count(), 2);
    EXPECT_TRUE(targetSel.contains(mtext));
    EXPECT_TRUE(targetSel.contains(visibleLine));
    EXPECT_FALSE(targetSel.contains(hiddenLine));
    EXPECT_FALSE(targetSel.contains(lockedLine));
    ASSERT_EQ(reasons.size(), 1u);
    EXPECT_EQ(reasons[0], SelectionChangeReason::Programmatic);

    // 5. 不打断可打断命令（如 SelectFirstCommand 选择阶段）
    class DummySelectFirstCommand final : public SelectFirstCommand
    {
    public:
        DummySelectFirstCommand()
            : SelectFirstCommand(SelectionEntry::Always)
        {
        }
        bool onSelectionReady() override { return true; }
    };
    targetSel.clear();
    ASSERT_TRUE(targetHost.startCommand(std::make_unique<DummySelectFirstCommand>()));
    EXPECT_TRUE(targetBus.hasActiveCommand());
    EXPECT_EQ(dispatcher.dispatch(selectAllId), DispatchStatus::Executed);
    EXPECT_TRUE(targetBus.hasActiveCommand());
    EXPECT_EQ(targetSel.count(), 2);
    EXPECT_TRUE(targetHost.killAllActions());

    // 6. 会结束不可打断命令（isUninterruptible() == true）
    class UninterruptibleCommand final : public BaseExclusiveCommand
    {
    public:
        bool isUninterruptible() const override { return true; }
    protected:
        bool onActivate() override { return true; }
        bool onEndRequested(CommandEndReason) override { return true; }
        void onDeactivate() override {}
    };
    ASSERT_TRUE(targetHost.startCommand(std::make_unique<UninterruptibleCommand>()));
    EXPECT_TRUE(targetBus.hasActiveCommand());
    EXPECT_EQ(dispatcher.dispatch(selectAllId), DispatchStatus::Executed);
    EXPECT_FALSE(targetBus.hasActiveCommand());

    coordinator.unregisterDocument(&targetDoc);
    manager.Shutdown();
}

TEST_F(CommandFixture, CommandLineController完整解析流水线)
{
    ScopedCommandRegistration reg;
    DraftingSettings draftingSettings(false);
    CoreCommandsScope coreCommands(draftingSettings);

    int configuredRuns = 0;
    int shadowedRuns = 0;
    int aliasRuns = 0;
    int keepAllRuns = 0;
    int nonKeepAllRuns = 0;
    AcceptingTextCommand* rawActive = nullptr;

    ASSERT_TRUE(reg.registerExclusive(
        QStringLiteral("test.cli.active"),
        [&](const CommandContext&) -> std::unique_ptr<IExclusiveCommand>
        {
            auto cmd = std::make_unique<AcceptingTextCommand>();
            cmd->acceptedTexts << QStringLiteral("accept_me");
            rawActive = cmd.get();
            return cmd;
        },
        {.aliases = {QStringLiteral("cliact")}}));

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.cli.configured"),
        [&](const CommandContext&) { ++configuredRuns; },
        {.recordInHistory = false}));

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.cli.shadowed"),
        [&](const CommandContext&) { ++shadowedRuns; },
        {.aliases = {QStringLiteral("cliconf")}}));

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.cli.alias"),
        [&](const CommandContext&) { ++aliasRuns; },
        {.aliases = {QStringLiteral("clialias")}}));

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.cli.keepall"),
        [&](const CommandContext&) { ++keepAllRuns; },
        {.aliases = {QStringLiteral("clikeep")},
         .instantInterrupt = InstantInterrupt::KeepAll,
         .recordInHistory = false}));

    ASSERT_TRUE(reg.registerInstant(
        QStringLiteral("test.cli.nonkeep"),
        [&](const CommandContext&) { ++nonKeepAllRuns; },
        {.aliases = {QStringLiteral("clinonkeep")},
         .instantInterrupt = InstantInterrupt::EndUninterruptible,
         .recordInHistory = false}));

    COMMANDS->loadFromData(
        {
            CommandKeys{QStringLiteral("test.cli.configured"), QStringLiteral("Configured"), {QStringLiteral("cliconf")}},
            CommandKeys{QStringLiteral("test.cli.unregistered"), QString(), {QStringLiteral("cliunreg")}},
            CommandKeys{QStringLiteral("snap.free"), QString(), {QStringLiteral("clisfree")}},
            CommandKeys{QStringLiteral("edit.kill_all"), QString(), {QStringLiteral("clikill")}},
        },
        false);

    FakeDocumentManager docs;
    docs.currentHost = &host;
    CommandDispatcher dispatcher(&docs);
    CommandLineController cli(dispatcher, &docs, COMMANDS);
    cli.setToggleFreeSnapOnSpaceOverride(true);

    // 1. keyconfig.xml 优先于注册表别名，认领未注册保持静默，注册表别名大小写不敏感，未知返回 Unknown
    EXPECT_EQ(cli.submit(QStringLiteral("cliconf")), CommandLineOutcome::Dispatched);
    EXPECT_EQ(configuredRuns, 1);
    EXPECT_EQ(shadowedRuns, 0);
    EXPECT_EQ(cli.submit(QStringLiteral("cliunreg")), CommandLineOutcome::ClaimedUnregistered);
    EXPECT_EQ(cli.submit(QStringLiteral("CLIALIAS")), CommandLineOutcome::Dispatched);
    EXPECT_EQ(aliasRuns, 1);
    EXPECT_EQ(cli.submit(QStringLiteral("cli_definitely_unknown")), CommandLineOutcome::Unknown);

    // 2. snap.free 经命令行正常切换（修复历史缺陷）
    EXPECT_TRUE(draftingSettings.snapMode().snapFree);
    EXPECT_EQ(cli.submit(QStringLiteral("clisfree")), CommandLineOutcome::Dispatched);
    EXPECT_FALSE(draftingSettings.snapMode().snapFree);

    // 3. 空输入：ToggleFreeSnapOnSpace=true 时切换自由捕捉
    EXPECT_EQ(cli.submit(QString()), CommandLineOutcome::EmptyHandled);
    EXPECT_TRUE(draftingSettings.snapMode().snapFree);

    // 4. 启动活动命令：测试普通文本消费、escape 回退、透明命令 (') 与非透明前缀拦截
    EXPECT_EQ(cli.submit(QStringLiteral("cliact")), CommandLineOutcome::Dispatched);
    ASSERT_NE(rawActive, nullptr);
    EXPECT_EQ(dispatcher.lastCommandId(), QStringLiteral("test.cli.active"));

    EXPECT_EQ(cli.submit(QStringLiteral("accept_me")), CommandLineOutcome::HandledByActiveCommand);
    EXPECT_TRUE(rawActive->receivedTexts.contains(QStringLiteral("accept_me")));

    EXPECT_EQ(cli.submit(QStringLiteral("escape")), CommandLineOutcome::HandledByActiveCommand);
    EXPECT_EQ(rawActive->backCount, 1);

    // 透明命令 'clikeep（Instant + KeepAll）跳过活动命令消费且不打断当前命令
    const int receivedBeforeTransparent = rawActive->receivedTexts.size();
    EXPECT_EQ(cli.submit(QStringLiteral("'clikeep")), CommandLineOutcome::Dispatched);
    EXPECT_EQ(keepAllRuns, 1);
    EXPECT_EQ(rawActive->receivedTexts.size(), receivedBeforeTransparent);
    EXPECT_EQ(bus.activeCommandId(), QStringLiteral("test.cli.active"));

    // 非 KeepAll 的 'clinonkeep 与交互命令 'cliact 不走透明通道
    EXPECT_EQ(cli.submit(QStringLiteral("'clinonkeep")), CommandLineOutcome::Unknown);
    EXPECT_EQ(nonKeepAllRuns, 0);
    EXPECT_EQ(cli.submit(QStringLiteral("'cliact")), CommandLineOutcome::Unknown);
    EXPECT_EQ(bus.activeCommandId(), QStringLiteral("test.cli.active"));

    // 空输入：ToggleFreeSnapOnSpace=false 但存在活动命令时，不重复启动命令
    cli.setToggleFreeSnapOnSpaceOverride(false);
    EXPECT_EQ(cli.submit(QString()), CommandLineOutcome::EmptyHandled);
    EXPECT_EQ(bus.activeCommand(), rawActive);

    // 5. edit.kill_all 经命令行结束活动命令并清空选择集
    auto* line = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
    selection.add(line);
    EXPECT_EQ(cli.submit(QStringLiteral("clikill")), CommandLineOutcome::Dispatched);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(selection.count(), 0);

    // 6. 无活动命令且 ToggleFreeSnapOnSpace=false 时，空输入重复上一条可记录命令
    EXPECT_EQ(cli.submit(QString()), CommandLineOutcome::Dispatched);
    EXPECT_EQ(bus.activeCommandId(), QStringLiteral("test.cli.active"));
    endCommand();

    // 7. 无宿主时 escape 与 snap.free 仍安全工作，空输入不触发重复
    docs.currentHost = nullptr;
    EXPECT_EQ(cli.submit(QStringLiteral("escape")), CommandLineOutcome::HandledByActiveCommand);
    EXPECT_EQ(cli.submit(QString()), CommandLineOutcome::EmptyHandled);
    cli.setToggleFreeSnapOnSpaceOverride(true);
    EXPECT_EQ(cli.submit(QString()), CommandLineOutcome::EmptyHandled);
    EXPECT_FALSE(draftingSettings.snapMode().snapFree);
}
