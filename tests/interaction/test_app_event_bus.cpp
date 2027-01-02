/// @file test_app_event_bus.cpp
/// @brief 领域事件总线 AppEventBus 与扩展事件订阅生命周期的单元测试
///
/// 覆盖：4 种事件的订阅/发布/字段传递/退订、回调重入安全（退订自身、退订后续、
/// 新增订阅）、IExtensionContext 订阅并在 ExtensionManager::Shutdown() 后自动退订、
/// 宿主无总线时的安全降级，以及 TextExtension / BlockExtension 迁移到事件总线后的
/// 端到端行为（含 ext.block.insert 经声明式 ExclusiveInterrupt::EndAll 触发否决）。

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <QCoreApplication>

#include "AppEventBus.h"
#include "BlockEditTool.h"
#include "BlockExtension.h"
#include "BlockInsertCommand.h"
#include "CommandDispatcher.h"
#include "CommandRegistry.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmChangeSet.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "DmMText.h"
#include "EntityTable.h"
#include "ExtensionManager.h"
#include "IEditMode.h"
#include "IExtension.h"
#include "IExtensionContext.h"
#include "LineData.h"
#include "ModifyMTextCommand.h"
#include "MTextData.h"
#include "TextExtension.h"
#include "Transaction.h"
#include "support/CommandTestFixture.h"
#include "support/FakeExtensionHost.h"

using namespace yicad_test;

namespace
{
/// @brief 测试用最小扩展：在 OnRegister 里执行自定义回调
class EventTestExtension : public IExtension
{
public:
    EventTestExtension(std::string id, std::function<void(IExtensionContext&)> onRegister)
        : m_id(std::move(id)), m_onRegister(std::move(onRegister))
    {
    }

    void OnRegister(IExtensionContext& ctx) override
    {
        if (m_onRegister)
        {
            m_onRegister(ctx);
        }
    }

    std::string_view Id() const override { return m_id; }

private:
    std::string m_id;
    std::function<void(IExtensionContext&)> m_onRegister;
};

/// @brief 测试用编辑模式：按 allowEnd 控制 onEndRequested 返回值
class StubEditMode : public IEditMode
{
public:
    bool allowEnd = true;
    int endRequests = 0;
    bool exited = false;
    int* endRequestsOut = nullptr;
    bool* exitedOut = nullptr;

    bool onEndRequested(CommandEndReason) override
    {
        ++endRequests;
        if (endRequestsOut)
        {
            *endRequestsOut = endRequests;
        }
        return allowEnd;
    }

    void onExit() override
    {
        exited = true;
        if (exitedOut)
        {
            *exitedOut = true;
        }
    }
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

/// @brief 在文档块表里加一个空块
DmBlock* addEmptyBlock(DmDocument& doc, const QString& name)
{
    DmBlockData data;
    data.name = name;
    auto* block = new DmBlock(&doc, data);
    doc.getBlockTable()->add_direct(block);
    return block;
}

/// @brief 启动文字扩展与块扩展的命令夹具
struct AppEventExtensionFixture : CommandFixture
{
    FakeExtensionHost extensionHost;

    AppEventExtensionFixture()
    {
        ExtensionManager::instance().Register(std::make_unique<TextExtension>());
        ExtensionManager::instance().Register(std::make_unique<BlockExtension>());
        ExtensionManager::instance().BootAll(extensionHost);
    }

    ~AppEventExtensionFixture() override { ExtensionManager::instance().Shutdown(); }
};
}  // namespace

TEST(AppEventBusTest, 四种事件订阅发布字段传递与退订)
{
    AppEventBus bus;
    DmDocument doc;
    SelectionSet selection(doc);

    std::vector<std::string> log;
    ActiveDocumentChangedEvent lastActive;
    SelectionChangedEvent lastSelection;
    DocumentHistoryChangedEvent lastHistory;
    DocumentClosingEvent lastClosing;

    // 空回调必须安全忽略并返回无效句柄
    EXPECT_FALSE(bus.subscribe<ActiveDocumentChangedEvent>({}).isActive());
    EXPECT_FALSE(bus.subscribe<SelectionChangedEvent>({}).isActive());
    EXPECT_FALSE(bus.subscribe<DocumentHistoryChangedEvent>({}).isActive());
    EXPECT_FALSE(bus.subscribe<DocumentClosingEvent>({}).isActive());

    ScopedEventSubscription subActive1 = bus.subscribe<ActiveDocumentChangedEvent>(
        [&](const ActiveDocumentChangedEvent& e)
        {
            lastActive = e;
            log.push_back("active1");
        });
    ScopedEventSubscription subActive2 = bus.subscribe<ActiveDocumentChangedEvent>(
        [&](const ActiveDocumentChangedEvent&) { log.push_back("active2"); });
    ScopedEventSubscription subSelection = bus.subscribe<SelectionChangedEvent>(
        [&](const SelectionChangedEvent& e)
        {
            lastSelection = e;
            log.push_back("selection");
        });
    ScopedEventSubscription subHistory = bus.subscribe<DocumentHistoryChangedEvent>(
        [&](const DocumentHistoryChangedEvent& e)
        {
            lastHistory = e;
            log.push_back("history");
        });
    ScopedEventSubscription subClosing = bus.subscribe<DocumentClosingEvent>(
        [&](const DocumentClosingEvent& e)
        {
            lastClosing = e;
            log.push_back("closing");
        });

    DmDocument prevDoc;
    auto* fakeView = reinterpret_cast<IDocumentView*>(0x10);
    auto* fakeHost = reinterpret_cast<ICommandHost*>(0x20);
    bus.publish(ActiveDocumentChangedEvent{
        .previousDocument = &prevDoc,
        .document = &doc,
        .activeView = fakeView,
        .activeHost = fakeHost,
        .selection = &selection,
    });
    bus.publish(SelectionChangedEvent{
        .document = &doc,
        .selection = &selection,
        .reason = SelectionChangeReason::UserIdle,
        .sourceView = fakeView,
        .sourceHost = fakeHost,
    });
    bus.publish(DocumentHistoryChangedEvent{.document = &doc});
    bus.publish(DocumentClosingEvent{.document = &doc});

    EXPECT_EQ(log, (std::vector<std::string>{"active1", "active2", "selection", "history", "closing"}));
    EXPECT_EQ(lastActive.previousDocument, &prevDoc);
    EXPECT_EQ(lastActive.document, &doc);
    EXPECT_EQ(lastActive.activeView, fakeView);
    EXPECT_EQ(lastActive.activeHost, fakeHost);
    EXPECT_EQ(lastActive.selection, &selection);
    EXPECT_EQ(lastSelection.document, &doc);
    EXPECT_EQ(lastSelection.selection, &selection);
    EXPECT_EQ(lastSelection.reason, SelectionChangeReason::UserIdle);
    EXPECT_EQ(lastSelection.sourceView, fakeView);
    EXPECT_EQ(lastSelection.sourceHost, fakeHost);
    EXPECT_EQ(lastHistory.document, &doc);
    EXPECT_EQ(lastClosing.document, &doc);

    subActive1.reset();
    subActive1.reset();  // 重复退订安全
    subSelection.reset();
    subHistory.reset();
    subClosing.reset();
    log.clear();

    bus.publish(ActiveDocumentChangedEvent{
        .previousDocument = &prevDoc,
        .document = &doc,
        .activeView = fakeView,
        .activeHost = fakeHost,
        .selection = &selection,
    });
    bus.publish(SelectionChangedEvent{
        .document = &doc,
        .selection = &selection,
        .reason = SelectionChangeReason::UserIdle,
        .sourceView = fakeView,
        .sourceHost = fakeHost,
    });
    bus.publish(DocumentHistoryChangedEvent{.document = &doc});
    bus.publish(DocumentClosingEvent{.document = &doc});
    EXPECT_EQ(log, (std::vector<std::string>{"active2"}));

    subActive2.reset();
}

TEST(AppEventBusTest, 回调内退订自身后续或新增订阅保持安全)
{
    AppEventBus bus;
    std::vector<std::string> log;
    ScopedEventSubscription selfSub;
    ScopedEventSubscription nextSub;
    ScopedEventSubscription addedSub;

    selfSub = bus.subscribe<DocumentClosingEvent>(
        [&](const DocumentClosingEvent&)
        {
            log.push_back("first");
            selfSub.reset();
            nextSub.reset();
            addedSub = bus.subscribe<DocumentClosingEvent>([&](const DocumentClosingEvent&) { log.push_back("added"); });
        });
    nextSub = bus.subscribe<DocumentClosingEvent>([&](const DocumentClosingEvent&) { log.push_back("second"); });
    ScopedEventSubscription thirdSub =
        bus.subscribe<DocumentClosingEvent>([&](const DocumentClosingEvent&) { log.push_back("third"); });

    bus.publish(DocumentClosingEvent{nullptr});
    EXPECT_EQ(log, (std::vector<std::string>{"first", "third"}));
    EXPECT_TRUE(addedSub.isActive());

    log.clear();
    bus.publish(DocumentClosingEvent{nullptr});
    EXPECT_EQ(log, (std::vector<std::string>{"third", "added"}));
}

TEST(AppEventBusTest, 扩展关闭后自动退订全部领域事件)
{
    FakeExtensionHost host;
    int activeHits = 0;
    int selectionHits = 0;
    int historyHits = 0;
    int closingHits = 0;

    auto& manager = ExtensionManager::instance();
    ASSERT_TRUE(manager.Register(std::make_unique<EventTestExtension>(
        "ext.evtest",
        [&](IExtensionContext& ctx)
        {
            EXPECT_NE(ctx.onActiveDocumentChanged([&](const ActiveDocumentChangedEvent&) { ++activeHits; }),
                      kInvalidEventSubscriptionId);
            EXPECT_NE(ctx.onSelectionChanged([&](const SelectionChangedEvent&) { ++selectionHits; }),
                      kInvalidEventSubscriptionId);
            EXPECT_NE(ctx.onDocumentHistoryChanged([&](const DocumentHistoryChangedEvent&) { ++historyHits; }),
                      kInvalidEventSubscriptionId);
            EXPECT_NE(ctx.onDocumentClosing([&](const DocumentClosingEvent&) { ++closingHits; }),
                      kInvalidEventSubscriptionId);
        })));
    manager.BootAll(host);

    host.events.publish(ActiveDocumentChangedEvent{});
    host.events.publish(SelectionChangedEvent{});
    host.events.publish(DocumentHistoryChangedEvent{});
    host.events.publish(DocumentClosingEvent{});
    EXPECT_EQ(activeHits, 1);
    EXPECT_EQ(selectionHits, 1);
    EXPECT_EQ(historyHits, 1);
    EXPECT_EQ(closingHits, 1);

    manager.Shutdown();

    host.events.publish(ActiveDocumentChangedEvent{});
    host.events.publish(SelectionChangedEvent{});
    host.events.publish(DocumentHistoryChangedEvent{});
    host.events.publish(DocumentClosingEvent{});
    EXPECT_EQ(activeHits, 1);
    EXPECT_EQ(selectionHits, 1);
    EXPECT_EQ(historyHits, 1);
    EXPECT_EQ(closingHits, 1);
}

TEST(AppEventBusTest, 宿主无事件总线时订阅返回无效句柄且关闭安全)
{
    FakeExtensionHost host;
    host.eventBusOverride = nullptr;
    auto& manager = ExtensionManager::instance();
    ASSERT_TRUE(manager.Register(std::make_unique<EventTestExtension>(
        "ext.nobus",
        [](IExtensionContext& ctx)
        {
            EXPECT_EQ(ctx.onActiveDocumentChanged([](const ActiveDocumentChangedEvent&) {}),
                      kInvalidEventSubscriptionId);
            EXPECT_EQ(ctx.onSelectionChanged([](const SelectionChangedEvent&) {}),
                      kInvalidEventSubscriptionId);
            EXPECT_EQ(ctx.onDocumentHistoryChanged([](const DocumentHistoryChangedEvent&) {}),
                      kInvalidEventSubscriptionId);
            EXPECT_EQ(ctx.onDocumentClosing([](const DocumentClosingEvent&) {}),
                      kInvalidEventSubscriptionId);
        })));
    manager.BootAll(host);
    manager.Shutdown();
}

TEST_F(AppEventExtensionFixture, 文字扩展经事件总线响应选区变化)
{
    EXPECT_FALSE(CommandRegistry::instance().hasCommand(QStringLiteral("ext.text.selection_changed")));

    auto* mtext = new DmMText(nullptr, MTextData());
    ASSERT_TRUE(doc.activeSpace()->add_direct(mtext));
    selection.add(mtext);

    // 非 UserIdle 原因一律忽略，不启动属性面板
    for (SelectionChangeReason ignoredReason : {SelectionChangeReason::SelectionPhase,
                                                SelectionChangeReason::CommandAction,
                                                SelectionChangeReason::Programmatic,
                                                SelectionChangeReason::DocumentSync,
                                                SelectionChangeReason::SpaceChanged})
    {
        extensionHost.events.publish(SelectionChangedEvent{
            .document = &doc,
            .selection = &selection,
            .reason = ignoredReason,
            .sourceView = &view,
            .sourceHost = &host,
        });
        EXPECT_FALSE(bus.hasActiveCommand());
    }

    // 空闲态单选多行文字：自动启动属性面板命令
    extensionHost.events.publish(SelectionChangedEvent{
        .document = &doc,
        .selection = &selection,
        .reason = SelectionChangeReason::UserIdle,
        .sourceView = &view,
        .sourceHost = &host,
    });
    EXPECT_EQ(bus.activeCommandId(), QStringLiteral("ext.text.modify_mtext"));

    // 已有活动命令时再次触发不打断
    IExclusiveCommand* activeBefore = bus.activeCommand();
    extensionHost.events.publish(SelectionChangedEvent{
        .document = &doc,
        .selection = &selection,
        .reason = SelectionChangeReason::UserIdle,
        .sourceView = &view,
        .sourceHost = &host,
    });
    EXPECT_EQ(bus.activeCommand(), activeBefore);
    endCommand();

    // 即使仍有另一处多行文字留在选区，ModifyMTextCommand::deselectAndFinish() 经 CommandAction 移除后也不自触发重入
    auto* secondMText = new DmMText(nullptr, MTextData());
    ASSERT_TRUE(doc.activeSpace()->add_direct(secondMText));
    selection.add(secondMText);
    const QMetaObject::Connection bridgeConn = QObject::connect(
        &selection, &SelectionSet::changed,
        [&](SelectionChangeReason reason)
        {
            extensionHost.events.publish(SelectionChangedEvent{
                .document = &doc,
                .selection = &selection,
                .reason = reason,
                .sourceView = &view,
                .sourceHost = &host,
            });
        });
    std::unique_ptr<IExclusiveCommand> modifyCmd = CommandRegistry::instance().createCommand(
        QStringLiteral("ext.text.modify_mtext"), CommandContext{&doc, &view, &selection, mtext});
    ASSERT_NE(modifyCmd, nullptr);
    ASSERT_TRUE(bus.start(std::move(modifyCmd)));
    auto* rawModify = dynamic_cast<ModifyMTextCommand*>(bus.activeCommand());
    ASSERT_NE(rawModify, nullptr);
    rawModify->deselectAndFinish();
    for (int i = 0; i < 5 && bus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_FALSE(selection.contains(mtext));
    EXPECT_TRUE(selection.contains(secondMText));
    QObject::disconnect(bridgeConn);
    selection.remove(secondMText);
    selection.add(mtext);

    // 跨图层多选：不启动属性面板
    auto* otherLayer = new DmLayer(QStringLiteral("other_layer"));
    ASSERT_TRUE(doc.getLayerTable()->add_direct(otherLayer));
    auto* line = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
    line->setLayer(otherLayer);
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
    selection.add(line);
    extensionHost.events.publish(SelectionChangedEvent{
        .document = &doc,
        .selection = &selection,
        .reason = SelectionChangeReason::UserIdle,
        .sourceView = &view,
        .sourceHost = &host,
    });
    EXPECT_FALSE(bus.hasActiveCommand());

    // Shutdown 后自动退订，不再启动属性面板
    selection.remove(line);
    ExtensionManager::instance().Shutdown();
    extensionHost.events.publish(SelectionChangedEvent{
        .document = &doc,
        .selection = &selection,
        .reason = SelectionChangeReason::UserIdle,
        .sourceView = &view,
        .sourceHost = &host,
    });
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(AppEventExtensionFixture, 块编辑撤销不穿越作用域且退出后原子撤销停留在模型空间)
{
    EXPECT_FALSE(CommandRegistry::instance().hasCommand(QStringLiteral("ext.block.reenter_edit")));

    DmBlock* block = addEmptyBlock(doc, QStringLiteral("DoorBlock"));
    ASSERT_NE(block, nullptr);
    auto* ref = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("DoorBlock"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                             GeVector3d(0.0, 0.0, 0.0)));
    ref->setDocument(&doc);
    ASSERT_TRUE(doc.modelSpace()->add_direct(ref));

    selection.add(ref);
    ASSERT_TRUE(start("ext.block.edit"));
    auto* mode = dynamic_cast<BlockEditTool*>(bus.editMode());
    ASSERT_NE(mode, nullptr);
    EXPECT_EQ(mode->blockName(), QStringLiteral("DoorBlock"));
    EXPECT_EQ(doc.activeEditBlock(), block);
    EXPECT_EQ(doc.editSessionDepth(), 1u);

    // 块内加线：撤销抵达会话边界后不得撤出块编辑或改动模型空间
    {
        Transaction tx("Add line in block", &doc);
        tx.start();
        auto* line = new DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
        line->setDocument(&doc);
        doc.activeSpace()->add(line);
        tx.commit();
    }
    ASSERT_EQ(block->getEntityTable().count(), 1u);
    ASSERT_TRUE(doc.canUndo());
    doc.undo();
    EXPECT_EQ(block->getEntityTable().count(), 0u);
    EXPECT_FALSE(doc.canUndo());
    EXPECT_EQ(doc.activeEditBlock(), block);
    EXPECT_EQ(bus.editMode(), mode);
    EXPECT_EQ(doc.modelSpace()->count(), 1u);

    doc.redo();
    EXPECT_EQ(block->getEntityTable().count(), 1u);

    // 保存退出：主栈仅增 1 条原子事务，发布历史变化事件也不得自动重入块编辑
    mode->completeEditing(true);
    for (int i = 0; i < 5 && bus.editMode(); ++i)
    {
        QCoreApplication::processEvents();
    }
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(doc.activeEditBlock(), nullptr);
    EXPECT_EQ(doc.editSessionDepth(), 0u);
    extensionHost.events.publish(DocumentHistoryChangedEvent{&doc});
    EXPECT_EQ(bus.editMode(), nullptr);

    // 模型空间一步原子撤销整次块编辑并停留在模型空间
    ASSERT_TRUE(doc.canUndo());
    doc.undo();
    EXPECT_EQ(block->getEntityTable().count(), 0u);
    EXPECT_EQ(doc.activeEditBlock(), nullptr);
    EXPECT_EQ(bus.editMode(), nullptr);
    extensionHost.events.publish(DocumentHistoryChangedEvent{&doc});
    EXPECT_EQ(bus.editMode(), nullptr);

    // 模型空间一步恢复
    ASSERT_TRUE(doc.canRedo());
    doc.redo();
    EXPECT_EQ(block->getEntityTable().count(), 1u);
    EXPECT_EQ(doc.activeEditBlock(), nullptr);
}

TEST_F(AppEventExtensionFixture, 插入块经声明式EndAll触发否决检查)
{
    EXPECT_EQ(CommandRegistry::instance().exclusiveInterrupt(QStringLiteral("ext.block.insert")),
              ExclusiveInterrupt::EndAll);

    int endRequests = 0;
    bool exited = false;
    auto mode = std::make_unique<StubEditMode>();
    StubEditMode* rawMode = mode.get();
    rawMode->endRequestsOut = &endRequests;
    rawMode->exitedOut = &exited;
    rawMode->allowEnd = false;
    bus.enterEditMode(std::move(mode));
    ASSERT_EQ(bus.editMode(), rawMode);

    CommandDispatcher dispatcher;
    CommandRequest request;
    request.commandId = QStringLiteral("ext.block.insert");
    request.targetHost = &host;

    // 否决时：返回 BlockedByInterrupt，编辑模式保留且未启动插入块命令
    EXPECT_EQ(dispatcher.dispatch(request), DispatchStatus::BlockedByInterrupt);
    EXPECT_EQ(endRequests, 1);
    EXPECT_EQ(bus.editMode(), rawMode);
    EXPECT_FALSE(exited);
    EXPECT_FALSE(bus.hasActiveCommand());

    // 同意时：退出编辑模式并启动 BlockInsertCommand（此后 rawMode 已销毁，改用栈变量断言）
    rawMode->allowEnd = true;
    EXPECT_EQ(dispatcher.dispatch(request), DispatchStatus::Started);
    EXPECT_EQ(endRequests, 2);
    EXPECT_TRUE(exited);
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(bus.activeCommandId(), QStringLiteral("ext.block.insert"));
    EXPECT_NE(dynamic_cast<BlockInsertCommand*>(bus.activeCommand()), nullptr);
}

TEST(AppEventBusTest, 泛型订阅覆盖全部新增领域事件与自定义事件)
{
    struct CustomEvent
    {
        int value = 0;
        QString tag;
    };

    AppEventBus bus;
    DmDocument doc;
    DmDocument prevDoc;
    SelectionSet selection(doc);
    DmChangeSet changes;
    changes.layersChanged = true;
    DmBlock* fakeBlock = reinterpret_cast<DmBlock*>(0x30);
    auto* fakeView = reinterpret_cast<IDocumentView*>(0x40);
    auto* fakeHost = reinterpret_cast<ICommandHost*>(0x50);
    const void* fakeKey = reinterpret_cast<const void*>(0x60);

    // 空回调返回无效 ScopedEventSubscription
    EXPECT_FALSE(bus.subscribe<CustomEvent>({}).isActive());
    EXPECT_FALSE(static_cast<bool>(bus.subscribeVetoable<DocumentSavingEvent>({})));

    CustomEvent lastCustom;
    DocumentCreatedEvent lastCreated;
    DocumentOpenedEvent lastOpened;
    ActiveDocumentChangedEvent lastActive;
    DocumentSavingEvent lastSaving;
    DocumentSavedEvent lastSaved;
    DocumentClosingEvent lastClosing;
    DocumentClosedEvent lastClosed;
    DocumentChangedEvent lastChanged;
    DocumentHistoryChangedEvent lastHistory;
    ActiveSpaceChangedEvent lastSpace;
    SelectionChangedEvent lastSelection;
    CommandStartingEvent lastCmdStart;
    CommandEndedEvent lastCmdEnd;
    DraftingSettingsChangedEvent lastDrafting;

    auto sCustom = bus.subscribe<CustomEvent>([&](const CustomEvent& e) { lastCustom = e; });
    auto sCreated = bus.subscribe<DocumentCreatedEvent>([&](const DocumentCreatedEvent& e) { lastCreated = e; });
    auto sOpened = bus.subscribe<DocumentOpenedEvent>([&](const DocumentOpenedEvent& e) { lastOpened = e; });
    auto sActive =
        bus.subscribe<ActiveDocumentChangedEvent>([&](const ActiveDocumentChangedEvent& e) { lastActive = e; });
    auto sSaving = bus.subscribe<DocumentSavingEvent>([&](const DocumentSavingEvent& e) { lastSaving = e; });
    auto sSaved = bus.subscribe<DocumentSavedEvent>([&](const DocumentSavedEvent& e) { lastSaved = e; });
    auto sClosing = bus.subscribe<DocumentClosingEvent>([&](const DocumentClosingEvent& e) { lastClosing = e; });
    auto sClosed = bus.subscribe<DocumentClosedEvent>([&](const DocumentClosedEvent& e) { lastClosed = e; });
    auto sChanged = bus.subscribe<DocumentChangedEvent>([&](const DocumentChangedEvent& e) { lastChanged = e; });
    auto sHistory =
        bus.subscribe<DocumentHistoryChangedEvent>([&](const DocumentHistoryChangedEvent& e) { lastHistory = e; });
    auto sSpace = bus.subscribe<ActiveSpaceChangedEvent>([&](const ActiveSpaceChangedEvent& e) { lastSpace = e; });
    auto sSelection = bus.subscribe<SelectionChangedEvent>([&](const SelectionChangedEvent& e) { lastSelection = e; });
    auto sCmdStart = bus.subscribe<CommandStartingEvent>([&](const CommandStartingEvent& e) { lastCmdStart = e; });
    auto sCmdEnd = bus.subscribe<CommandEndedEvent>([&](const CommandEndedEvent& e) { lastCmdEnd = e; });
    auto sDrafting =
        bus.subscribe<DraftingSettingsChangedEvent>([&](const DraftingSettingsChangedEvent& e) { lastDrafting = e; });

    EXPECT_TRUE(sCustom.isActive());
    EXPECT_TRUE(static_cast<bool>(sCreated));

    SnapMode mode;
    mode.snapEndpoint = true;
    mode.snapMiddle = true;

    bus.publish(CustomEvent{42, QStringLiteral("custom")});
    bus.publish(DocumentCreatedEvent{&doc});
    bus.publish(DocumentOpenedEvent{&doc, QStringLiteral("a.ycd")});
    bus.publish(ActiveDocumentChangedEvent{
        .previousDocument = &prevDoc,
        .document = &doc,
        .activeView = fakeView,
        .activeHost = fakeHost,
        .selection = &selection,
    });
    bus.publish(DocumentSavingEvent{&doc, QStringLiteral("b.ycd"), true, false});
    bus.publish(DocumentSavedEvent{&doc, QStringLiteral("b.ycd"), true});
    bus.publish(DocumentClosingEvent{&doc});
    bus.publish(DocumentClosedEvent{fakeKey});
    bus.publish(DocumentChangedEvent{&doc, &changes});
    bus.publish(DocumentHistoryChangedEvent{&doc});
    bus.publish(ActiveSpaceChangedEvent{&doc, fakeBlock});
    bus.publish(SelectionChangedEvent{
        .document = &doc,
        .selection = &selection,
        .reason = SelectionChangeReason::UserIdle,
        .sourceView = fakeView,
        .sourceHost = fakeHost,
    });
    bus.publish(CommandStartingEvent{&doc, fakeView, QStringLiteral("ext.draw.line"), CommandKind::Exclusive});
    bus.publish(CommandEndedEvent{&doc, fakeView, QStringLiteral("ext.draw.line"), CommandKind::Exclusive,
                                  CommandFinishOutcome::Cancelled});
    bus.publish(DraftingSettingsChangedEvent{mode});

    EXPECT_EQ(lastCustom.value, 42);
    EXPECT_EQ(lastCustom.tag, QStringLiteral("custom"));
    EXPECT_EQ(lastCreated.document, &doc);
    EXPECT_EQ(lastOpened.document, &doc);
    EXPECT_EQ(lastOpened.filePath, QStringLiteral("a.ycd"));
    EXPECT_EQ(lastActive.document, &doc);
    EXPECT_EQ(lastActive.previousDocument, &prevDoc);
    EXPECT_EQ(lastActive.activeView, fakeView);
    EXPECT_EQ(lastActive.activeHost, fakeHost);
    EXPECT_EQ(lastSaving.document, &doc);
    EXPECT_EQ(lastSaving.targetPath, QStringLiteral("b.ycd"));
    EXPECT_TRUE(lastSaving.isAutoSave);
    EXPECT_FALSE(lastSaving.cancelled);
    EXPECT_EQ(lastSaved.document, &doc);
    EXPECT_EQ(lastSaved.filePath, QStringLiteral("b.ycd"));
    EXPECT_TRUE(lastSaved.isAutoSave);
    EXPECT_EQ(lastClosing.document, &doc);
    EXPECT_EQ(lastClosed.documentKey, fakeKey);
    EXPECT_EQ(lastChanged.document, &doc);
    EXPECT_EQ(lastChanged.changes, &changes);
    EXPECT_EQ(lastHistory.document, &doc);
    EXPECT_EQ(lastSpace.document, &doc);
    EXPECT_EQ(lastSpace.editingBlock, fakeBlock);
    EXPECT_EQ(lastSelection.reason, SelectionChangeReason::UserIdle);
    EXPECT_EQ(lastSelection.sourceView, fakeView);
    EXPECT_EQ(lastSelection.sourceHost, fakeHost);
    EXPECT_EQ(lastCmdStart.document, &doc);
    EXPECT_EQ(lastCmdStart.view, fakeView);
    EXPECT_EQ(lastCmdStart.commandId, QStringLiteral("ext.draw.line"));
    EXPECT_EQ(lastCmdStart.kind, CommandKind::Exclusive);
    EXPECT_EQ(lastCmdEnd.outcome, CommandFinishOutcome::Cancelled);
    EXPECT_TRUE(lastDrafting.snapMode.snapEndpoint);
    EXPECT_TRUE(lastDrafting.snapMode.snapMiddle);
}

TEST(AppEventBusTest, ScopedEventSubscription生命周期与移动语义)
{
    AppEventBus bus;
    int hitsA = 0;
    int hitsB = 0;

    // 离开作用域自动退订
    {
        auto scoped = bus.subscribe<DocumentCreatedEvent>([&](const DocumentCreatedEvent&) { ++hitsA; });
        EXPECT_TRUE(scoped.isActive());
        bus.publish(DocumentCreatedEvent{});
        EXPECT_EQ(hitsA, 1);
    }
    bus.publish(DocumentCreatedEvent{});
    EXPECT_EQ(hitsA, 1);

    // 移动构造转移所有权，原句柄失效
    auto subA = bus.subscribe<DocumentCreatedEvent>([&](const DocumentCreatedEvent&) { ++hitsA; });
    ScopedEventSubscription moved(std::move(subA));
    EXPECT_FALSE(subA.isActive());
    EXPECT_TRUE(moved.isActive());
    bus.publish(DocumentCreatedEvent{});
    EXPECT_EQ(hitsA, 2);

    // 移动赋值立即退订左侧旧订阅
    auto subB = bus.subscribe<DocumentCreatedEvent>([&](const DocumentCreatedEvent&) { ++hitsB; });
    subB = std::move(moved);
    EXPECT_FALSE(moved.isActive());
    EXPECT_TRUE(subB.isActive());
    bus.publish(DocumentCreatedEvent{});
    EXPECT_EQ(hitsA, 3);
    EXPECT_EQ(hitsB, 0);

    // 自移动安全（经指针引用避免编译期 -Wself-move 告警）
    ScopedEventSubscription* selfAlias = &subB;
    subB = std::move(*selfAlias);
    EXPECT_TRUE(subB.isActive());
    bus.publish(DocumentCreatedEvent{});
    EXPECT_EQ(hitsA, 4);

    // reset() 幂等
    subB.reset();
    subB.reset();
    EXPECT_FALSE(subB.isActive());
    bus.publish(DocumentCreatedEvent{});
    EXPECT_EQ(hitsA, 4);
}

TEST(AppEventBusTest, 总线先销毁及回调重入均保持安全)
{
    ScopedEventSubscription outerNormal;
    ScopedEventSubscription outerVeto;
    int hits = 0;

    {
        auto bus = std::make_unique<AppEventBus>();
        outerNormal = bus->subscribe<DocumentCreatedEvent>([&](const DocumentCreatedEvent&) { ++hits; });
        outerVeto = bus->subscribeVetoable<DocumentSavingEvent>([](DocumentSavingEvent&) { return true; });
        EXPECT_TRUE(outerNormal.isActive());
        EXPECT_TRUE(outerVeto.isActive());
        bus->publish(DocumentCreatedEvent{});
        EXPECT_EQ(hits, 1);

        // 回调自身持有 ScopedEventSubscription，总线销毁时析构该 lambda 不应产生重入写
        auto selfHeld = std::make_shared<ScopedEventSubscription>();
        *selfHeld = bus->subscribe<DocumentOpenedEvent>([selfHeld](const DocumentOpenedEvent&) {});
        EXPECT_TRUE(selfHeld->isActive());
    }

    // 总线销毁后，外层句柄自动失效，reset() 与析构均无崩溃
    EXPECT_FALSE(outerNormal.isActive());
    EXPECT_FALSE(outerVeto.isActive());
    outerNormal.reset();
    outerVeto.reset();

    // 回调内通过 ScopedEventSubscription::reset() 退订自身与后续订阅
    {
        AppEventBus bus;
        std::vector<std::string> log;
        ScopedEventSubscription subSelf;
        ScopedEventSubscription subNext;
        subSelf = bus.subscribe<DocumentClosingEvent>(
            [&](const DocumentClosingEvent&)
            {
                log.push_back("self");
                subSelf.reset();
                subNext.reset();
            });
        subNext = bus.subscribe<DocumentClosingEvent>([&](const DocumentClosingEvent&) { log.push_back("next"); });
        auto subThird = bus.subscribe<DocumentClosingEvent>([&](const DocumentClosingEvent&) { log.push_back("third"); });
        bus.publish(DocumentClosingEvent{});
        EXPECT_EQ(log, (std::vector<std::string>{"self", "third"}));
        EXPECT_FALSE(subSelf.isActive());
        EXPECT_FALSE(subNext.isActive());
        EXPECT_TRUE(subThird.isActive());
    }

    // 回调内销毁总线：后续订阅者不得再被调用，无崩溃
    {
        auto bus = std::make_unique<AppEventBus>();
        std::vector<std::string> log;
        auto sub1 = bus->subscribe<DocumentCreatedEvent>(
            [&](const DocumentCreatedEvent&)
            {
                log.push_back("destroyer");
                bus.reset();
            });
        auto sub2 = bus->subscribe<DocumentCreatedEvent>([&](const DocumentCreatedEvent&) { log.push_back("after"); });
        bus->publish(DocumentCreatedEvent{});
        EXPECT_EQ(log, (std::vector<std::string>{"destroyer"}));
        EXPECT_FALSE(sub1.isActive());
        EXPECT_FALSE(sub2.isActive());
    }
}

TEST(AppEventBusTest, publishVetoable支持短路否决重入与频道隔离)
{
    struct PlainVetoEvent
    {
        int step = 0;
    };

    AppEventBus bus;

    // 无订阅者默认放行
    DocumentSavingEvent noSubEvent;
    EXPECT_TRUE(bus.publishVetoable(noSubEvent));
    EXPECT_FALSE(noSubEvent.cancelled);

    // 预设 cancelled = true 直接返回 false
    DocumentSavingEvent preCancelled;
    preCancelled.cancelled = true;
    int preHits = 0;
    auto sPre = bus.subscribeVetoable<DocumentSavingEvent>(
        [&](DocumentSavingEvent&)
        {
            ++preHits;
            return true;
        });
    EXPECT_FALSE(bus.publishVetoable(preCancelled));
    EXPECT_EQ(preHits, 0);
    sPre.reset();

    // 同类型普通频道与可否决频道互不干扰
    int normalSavingHits = 0;
    auto sNormal = bus.subscribe<DocumentSavingEvent>([&](const DocumentSavingEvent&) { ++normalSavingHits; });

    // 中间订阅者返回 false 时立即短路并置 cancelled = true
    std::vector<std::string> order;
    auto v1 = bus.subscribeVetoable<DocumentSavingEvent>(
        [&](DocumentSavingEvent&)
        {
            order.push_back("v1");
            return true;
        });
    auto v2 = bus.subscribeVetoable<DocumentSavingEvent>(
        [&](DocumentSavingEvent&)
        {
            order.push_back("v2_veto");
            return false;
        });
    auto v3 = bus.subscribeVetoable<DocumentSavingEvent>(
        [&](DocumentSavingEvent&)
        {
            order.push_back("v3");
            return true;
        });

    DocumentSavingEvent savingEvent;
    EXPECT_FALSE(bus.publishVetoable(savingEvent));
    EXPECT_TRUE(savingEvent.cancelled);
    EXPECT_EQ(order, (std::vector<std::string>{"v1", "v2_veto"}));
    EXPECT_EQ(normalSavingHits, 0);

    // 订阅者直接置 cancelled = true 也会中止后续派发
    v2.reset();
    v3.reset();
    order.clear();
    auto v2Flag = bus.subscribeVetoable<DocumentSavingEvent>(
        [&](DocumentSavingEvent& e)
        {
            order.push_back("v2_flag");
            e.cancelled = true;
            return true;
        });
    v3 = bus.subscribeVetoable<DocumentSavingEvent>(
        [&](DocumentSavingEvent&)
        {
            order.push_back("v3");
            return true;
        });
    DocumentSavingEvent savingByFlag;
    EXPECT_FALSE(bus.publishVetoable(savingByFlag));
    EXPECT_TRUE(savingByFlag.cancelled);
    EXPECT_EQ(order, (std::vector<std::string>{"v1", "v2_flag"}));

    // 全部允许返回 true
    v2Flag.reset();
    order.clear();
    DocumentSavingEvent savingAllow;
    EXPECT_TRUE(bus.publishVetoable(savingAllow));
    EXPECT_FALSE(savingAllow.cancelled);
    EXPECT_EQ(order, (std::vector<std::string>{"v1", "v3"}));

    // 普通 publish 只触发普通频道，不触发可否决频道
    order.clear();
    bus.publish(DocumentSavingEvent{});
    EXPECT_EQ(normalSavingHits, 1);
    EXPECT_TRUE(order.empty());

    // 无 cancelled 字段的自定义可否决事件短路
    int plainHits = 0;
    auto p1 = bus.subscribeVetoable<PlainVetoEvent>(
        [&](PlainVetoEvent& e)
        {
            ++plainHits;
            e.step = 1;
            return false;
        });
    auto p2 = bus.subscribeVetoable<PlainVetoEvent>(
        [&](PlainVetoEvent& e)
        {
            ++plainHits;
            e.step = 2;
            return true;
        });
    PlainVetoEvent plainEvent;
    EXPECT_FALSE(bus.publishVetoable(plainEvent));
    EXPECT_EQ(plainHits, 1);
    EXPECT_EQ(plainEvent.step, 1);
    p1.reset();
    p2.reset();

    // 回调中退订后续否决者后应返回 true
    ScopedEventSubscription vetoLater;
    auto vetoRemover = bus.subscribeVetoable<DocumentSavingEvent>(
        [&](DocumentSavingEvent&)
        {
            vetoLater.reset();
            return true;
        });
    vetoLater = bus.subscribeVetoable<DocumentSavingEvent>([&](DocumentSavingEvent&) { return false; });
    v1.reset();
    v3.reset();
    DocumentSavingEvent savingReentry;
    EXPECT_TRUE(bus.publishVetoable(savingReentry));
    EXPECT_FALSE(savingReentry.cancelled);
}

TEST(AppEventBusTest, 扩展新增订阅入口自动退订与无总线及总线先销毁安全)
{
    // 1. 8 个新增入口均正常到达并在 Shutdown() 后自动退订
    {
        FakeExtensionHost host;
        int created = 0, opened = 0, saved = 0, closed = 0;
        int changed = 0, space = 0, cmdStart = 0, cmdEnd = 0;

        auto& manager = ExtensionManager::instance();
        ASSERT_TRUE(manager.Register(std::make_unique<EventTestExtension>(
            "ext.evtest.new",
            [&](IExtensionContext& ctx)
            {
                EXPECT_NE(ctx.onDocumentCreated([&](const DocumentCreatedEvent&) { ++created; }),
                          kInvalidEventSubscriptionId);
                EXPECT_NE(ctx.onDocumentOpened([&](const DocumentOpenedEvent&) { ++opened; }),
                          kInvalidEventSubscriptionId);
                EXPECT_NE(ctx.onDocumentSaved([&](const DocumentSavedEvent&) { ++saved; }),
                          kInvalidEventSubscriptionId);
                EXPECT_NE(ctx.onDocumentClosed([&](const DocumentClosedEvent&) { ++closed; }),
                          kInvalidEventSubscriptionId);
                EXPECT_NE(ctx.onDocumentChanged([&](const DocumentChangedEvent&) { ++changed; }),
                          kInvalidEventSubscriptionId);
                EXPECT_NE(ctx.onActiveSpaceChanged([&](const ActiveSpaceChangedEvent&) { ++space; }),
                          kInvalidEventSubscriptionId);
                EXPECT_NE(ctx.onCommandStarting([&](const CommandStartingEvent&) { ++cmdStart; }),
                          kInvalidEventSubscriptionId);
                EXPECT_NE(ctx.onCommandEnded([&](const CommandEndedEvent&) { ++cmdEnd; }),
                          kInvalidEventSubscriptionId);
                // 空回调返回无效句柄
                EXPECT_EQ(ctx.onDocumentCreated({}), kInvalidEventSubscriptionId);
                EXPECT_EQ(ctx.onCommandEnded({}), kInvalidEventSubscriptionId);
            })));
        manager.BootAll(host);

        host.events.publish(DocumentCreatedEvent{});
        host.events.publish(DocumentOpenedEvent{});
        host.events.publish(DocumentSavedEvent{});
        host.events.publish(DocumentClosedEvent{});
        host.events.publish(DocumentChangedEvent{});
        host.events.publish(ActiveSpaceChangedEvent{});
        host.events.publish(CommandStartingEvent{});
        host.events.publish(CommandEndedEvent{});
        EXPECT_EQ(created, 1);
        EXPECT_EQ(opened, 1);
        EXPECT_EQ(saved, 1);
        EXPECT_EQ(closed, 1);
        EXPECT_EQ(changed, 1);
        EXPECT_EQ(space, 1);
        EXPECT_EQ(cmdStart, 1);
        EXPECT_EQ(cmdEnd, 1);

        manager.Shutdown();

        host.events.publish(DocumentCreatedEvent{});
        host.events.publish(DocumentOpenedEvent{});
        host.events.publish(DocumentSavedEvent{});
        host.events.publish(DocumentClosedEvent{});
        host.events.publish(DocumentChangedEvent{});
        host.events.publish(ActiveSpaceChangedEvent{});
        host.events.publish(CommandStartingEvent{});
        host.events.publish(CommandEndedEvent{});
        EXPECT_EQ(created, 1);
        EXPECT_EQ(opened, 1);
        EXPECT_EQ(saved, 1);
        EXPECT_EQ(closed, 1);
        EXPECT_EQ(changed, 1);
        EXPECT_EQ(space, 1);
        EXPECT_EQ(cmdStart, 1);
        EXPECT_EQ(cmdEnd, 1);
    }

    // 2. 宿主无事件总线时 8 个新增入口均返回无效句柄且 Shutdown 安全
    {
        FakeExtensionHost host;
        host.eventBusOverride = nullptr;
        auto& manager = ExtensionManager::instance();
        ASSERT_TRUE(manager.Register(std::make_unique<EventTestExtension>(
            "ext.nobus.new",
            [](IExtensionContext& ctx)
            {
                EXPECT_EQ(ctx.onDocumentCreated([](const DocumentCreatedEvent&) {}), kInvalidEventSubscriptionId);
                EXPECT_EQ(ctx.onDocumentOpened([](const DocumentOpenedEvent&) {}), kInvalidEventSubscriptionId);
                EXPECT_EQ(ctx.onDocumentSaved([](const DocumentSavedEvent&) {}), kInvalidEventSubscriptionId);
                EXPECT_EQ(ctx.onDocumentClosed([](const DocumentClosedEvent&) {}), kInvalidEventSubscriptionId);
                EXPECT_EQ(ctx.onDocumentChanged([](const DocumentChangedEvent&) {}), kInvalidEventSubscriptionId);
                EXPECT_EQ(ctx.onActiveSpaceChanged([](const ActiveSpaceChangedEvent&) {}),
                          kInvalidEventSubscriptionId);
                EXPECT_EQ(ctx.onCommandStarting([](const CommandStartingEvent&) {}), kInvalidEventSubscriptionId);
                EXPECT_EQ(ctx.onCommandEnded([](const CommandEndedEvent&) {}), kInvalidEventSubscriptionId);
            })));
        manager.BootAll(host);
        manager.Shutdown();
    }

    // 3. 总线先于 ExtensionManager::Shutdown() 销毁时退订不崩溃
    {
        FakeExtensionHost host;
        auto dynamicBus = std::make_unique<AppEventBus>();
        host.eventBusOverride = dynamicBus.get();
        auto& manager = ExtensionManager::instance();
        ASSERT_TRUE(manager.Register(std::make_unique<EventTestExtension>(
            "ext.busgone",
            [](IExtensionContext& ctx)
            {
                EXPECT_NE(ctx.onDocumentCreated([](const DocumentCreatedEvent&) {}), kInvalidEventSubscriptionId);
                EXPECT_NE(ctx.onCommandEnded([](const CommandEndedEvent&) {}), kInvalidEventSubscriptionId);
            })));
        manager.BootAll(host);
        host.eventBusOverride = nullptr;
        dynamicBus.reset();
        manager.Shutdown();
    }
}
