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
    ViewToolResult coordinateEvent(const DmVector&) override { return ViewToolResult::NotHandled; }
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

    // 空回调与无效/重复退订必须安全忽略
    EXPECT_EQ(bus.subscribeActiveDocumentChanged({}), kInvalidEventSubscriptionId);
    EXPECT_EQ(bus.subscribeSelectionChanged({}), kInvalidEventSubscriptionId);
    EXPECT_EQ(bus.subscribeDocumentHistoryChanged({}), kInvalidEventSubscriptionId);
    EXPECT_EQ(bus.subscribeDocumentClosing({}), kInvalidEventSubscriptionId);
    bus.unsubscribe(kInvalidEventSubscriptionId);
    bus.unsubscribe(999999);

    const EventSubscriptionId subActive1 = bus.subscribeActiveDocumentChanged(
        [&](const ActiveDocumentChangedEvent& e)
        {
            lastActive = e;
            log.push_back("active1");
        });
    const EventSubscriptionId subActive2 = bus.subscribeActiveDocumentChanged(
        [&](const ActiveDocumentChangedEvent&) { log.push_back("active2"); });
    const EventSubscriptionId subSelection = bus.subscribeSelectionChanged(
        [&](const SelectionChangedEvent& e)
        {
            lastSelection = e;
            log.push_back("selection");
        });
    const EventSubscriptionId subHistory = bus.subscribeDocumentHistoryChanged(
        [&](const DocumentHistoryChangedEvent& e)
        {
            lastHistory = e;
            log.push_back("history");
        });
    const EventSubscriptionId subClosing = bus.subscribeDocumentClosing(
        [&](const DocumentClosingEvent& e)
        {
            lastClosing = e;
            log.push_back("closing");
        });

    auto* fakeView = reinterpret_cast<IDocumentView*>(0x10);
    auto* fakeHost = reinterpret_cast<ICommandHost*>(0x20);
    bus.publish(ActiveDocumentChangedEvent{&doc, fakeView, &selection, fakeHost});
    bus.publish(SelectionChangedEvent{&doc, fakeView, &selection, fakeHost});
    bus.publish(DocumentHistoryChangedEvent{&doc, fakeView, &selection, fakeHost});
    bus.publish(DocumentClosingEvent{&doc});

    EXPECT_EQ(log, (std::vector<std::string>{"active1", "active2", "selection", "history", "closing"}));
    EXPECT_EQ(lastActive.document, &doc);
    EXPECT_EQ(lastActive.view, fakeView);
    EXPECT_EQ(lastActive.selection, &selection);
    EXPECT_EQ(lastActive.host, fakeHost);
    EXPECT_EQ(lastSelection.document, &doc);
    EXPECT_EQ(lastSelection.host, fakeHost);
    EXPECT_EQ(lastHistory.document, &doc);
    EXPECT_EQ(lastHistory.selection, &selection);
    EXPECT_EQ(lastClosing.document, &doc);

    bus.unsubscribe(subActive1);
    bus.unsubscribe(subActive1);  // 重复退订安全
    bus.unsubscribe(subSelection);
    bus.unsubscribe(subHistory);
    bus.unsubscribe(subClosing);
    log.clear();

    bus.publish(ActiveDocumentChangedEvent{&doc, fakeView, &selection, fakeHost});
    bus.publish(SelectionChangedEvent{&doc, fakeView, &selection, fakeHost});
    bus.publish(DocumentHistoryChangedEvent{&doc, fakeView, &selection, fakeHost});
    bus.publish(DocumentClosingEvent{&doc});
    EXPECT_EQ(log, (std::vector<std::string>{"active2"}));

    bus.unsubscribe(subActive2);
}

TEST(AppEventBusTest, 回调内退订自身后续或新增订阅保持安全)
{
    AppEventBus bus;
    std::vector<std::string> log;
    EventSubscriptionId selfId = kInvalidEventSubscriptionId;
    EventSubscriptionId nextId = kInvalidEventSubscriptionId;
    EventSubscriptionId addedId = kInvalidEventSubscriptionId;

    selfId = bus.subscribeDocumentClosing(
        [&](const DocumentClosingEvent&)
        {
            log.push_back("first");
            bus.unsubscribe(selfId);
            bus.unsubscribe(nextId);
            addedId = bus.subscribeDocumentClosing([&](const DocumentClosingEvent&) { log.push_back("added"); });
        });
    nextId = bus.subscribeDocumentClosing([&](const DocumentClosingEvent&) { log.push_back("second"); });
    bus.subscribeDocumentClosing([&](const DocumentClosingEvent&) { log.push_back("third"); });

    bus.publish(DocumentClosingEvent{nullptr});
    EXPECT_EQ(log, (std::vector<std::string>{"first", "third"}));
    EXPECT_NE(addedId, kInvalidEventSubscriptionId);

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
    ASSERT_TRUE(doc.getEntityTable()->add_direct(mtext));
    selection.add(mtext);

    // 单选多行文字：自动启动属性面板命令
    extensionHost.events.publish(SelectionChangedEvent{&doc, &view, &selection, &host});
    EXPECT_EQ(bus.activeCommandId(), QStringLiteral("ext.text.modify_mtext"));

    // 已有活动命令时再次触发不打断
    IExclusiveCommand* activeBefore = bus.activeCommand();
    extensionHost.events.publish(SelectionChangedEvent{&doc, &view, &selection, &host});
    EXPECT_EQ(bus.activeCommand(), activeBefore);
    endCommand();

    // 跨图层多选：不启动属性面板
    auto* otherLayer = new DmLayer(QStringLiteral("other_layer"));
    ASSERT_TRUE(doc.getLayerTable()->add_direct(otherLayer));
    auto* line = new DmLine(nullptr, LineData(DmVector(0, 0), DmVector(10, 0)));
    line->setLayer(otherLayer);
    ASSERT_TRUE(doc.getEntityTable()->add_direct(line));
    selection.add(line);
    extensionHost.events.publish(SelectionChangedEvent{&doc, &view, &selection, &host});
    EXPECT_FALSE(bus.hasActiveCommand());

    // Shutdown 后自动退订，不再启动属性面板
    selection.remove(line);
    ExtensionManager::instance().Shutdown();
    extensionHost.events.publish(SelectionChangedEvent{&doc, &view, &selection, &host});
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(AppEventExtensionFixture, 块编辑撤销不穿越作用域且退出后原子撤销停留在模型空间)
{
    EXPECT_FALSE(CommandRegistry::instance().hasCommand(QStringLiteral("ext.block.reenter_edit")));

    DmBlock* block = addEmptyBlock(doc, QStringLiteral("DoorBlock"));
    ASSERT_NE(block, nullptr);
    auto* ref = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("DoorBlock"), DmVector(0.0, 0.0), DmVector(1.0, 1.0), 0.0, 1, 1,
                             DmVector(0.0, 0.0)));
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
        auto* line = new DmLine(nullptr, LineData(DmVector(0.0, 0.0), DmVector(10.0, 0.0)));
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
    extensionHost.events.publish(DocumentHistoryChangedEvent{&doc, &view, &selection, &host});
    EXPECT_EQ(bus.editMode(), nullptr);

    // 模型空间一步原子撤销整次块编辑并停留在模型空间
    ASSERT_TRUE(doc.canUndo());
    doc.undo();
    EXPECT_EQ(block->getEntityTable().count(), 0u);
    EXPECT_EQ(doc.activeEditBlock(), nullptr);
    EXPECT_EQ(bus.editMode(), nullptr);
    extensionHost.events.publish(DocumentHistoryChangedEvent{&doc, &view, &selection, &host});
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
