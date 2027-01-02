/// @file test_ui_refresh_scheduler.cpp
/// @brief 帧末合并刷新调度器 UiRefreshScheduler、UICommandBinder 合并集成与载荷净化的单元测试
///
/// 覆盖：同一轮多次标脏合并为一次回调、不同脏位互不覆盖与固定顺序、
/// flushNow() 同步清空且不重复触发、回调重入标脏/注销/销毁调度器安全、
/// UICommandBinder 绑定调度器合并多事件刷新与解除/析构安全、
/// 多域事件聚合下不缓存 DmChangeSet 指针以及净化后事件载荷的编译期约束。

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include <QAction>
#include <QCoreApplication>
#include <QString>
#include <QToolButton>

#include "AppDocument.h"
#include "AppEventBus.h"
#include "CommandDispatcher.h"
#include "CommandRegistry.h"
#include "CoreCommands.h"
#include "DmChangeSet.h"
#include "DmColor.h"
#include "DmDocument.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "DmLineTypeTable.h"
#include "DmPen.h"
#include "DocumentLifecycleCoordinator.h"
#include "DraftingSettings.h"
#include "EntityTable.h"
#include "LineData.h"
#include "SelectionSet.h"
#include "Transaction.h"
#include "UICommandBinder.h"
#include "UiRefreshScheduler.h"
#include "support/FakeDocumentManager.h"

using yicad_test::FakeDocumentManager;

namespace
{
// 编译期验证净化后的事件载荷不含冗余单视图/宿主字段
static_assert(sizeof(DocumentHistoryChangedEvent) == sizeof(DmDocument*),
              "DocumentHistoryChangedEvent must only contain DmDocument*");

template <typename T, typename = void>
struct HasViewMember : std::false_type
{
};
template <typename T>
struct HasViewMember<T, std::void_t<decltype(std::declval<T>().view)>> : std::true_type
{
};

template <typename T, typename = void>
struct HasHostMember : std::false_type
{
};
template <typename T>
struct HasHostMember<T, std::void_t<decltype(std::declval<T>().host)>> : std::true_type
{
};

template <typename T, typename = void>
struct HasSelectionMember : std::false_type
{
};
template <typename T>
struct HasSelectionMember<T, std::void_t<decltype(std::declval<T>().selection)>> : std::true_type
{
};

static_assert(!HasViewMember<ActiveDocumentChangedEvent>::value);
static_assert(!HasHostMember<ActiveDocumentChangedEvent>::value);
static_assert(!HasViewMember<DocumentHistoryChangedEvent>::value);
static_assert(!HasHostMember<DocumentHistoryChangedEvent>::value);
static_assert(!HasSelectionMember<DocumentHistoryChangedEvent>::value);
static_assert(!HasViewMember<SelectionChangedEvent>::value);
static_assert(!HasHostMember<SelectionChangedEvent>::value);

constexpr std::uint32_t kBitA = 1u << 0;
constexpr std::uint32_t kBitB = 1u << 1;
constexpr std::uint32_t kBitC = 1u << 2;

/// @brief RAII 注册与注销单个测试即时命令
class ScopedInstantCmd
{
public:
    ScopedInstantCmd(const QString& id, InstantCommand action, CommandInfo info = {})
        : m_id(id)
    {
        EXPECT_TRUE(CommandRegistry::instance().registerInstantCommand(m_id, std::move(action), std::move(info)));
    }
    ~ScopedInstantCmd() { CommandRegistry::instance().unregisterCommand(m_id); }

private:
    QString m_id;
};
}  // namespace

TEST(UiRefreshSchedulerTest, 同一轮多次标脏合并且不同脏位互不覆盖)
{
    UiRefreshScheduler scheduler;
    std::vector<std::string> log;
    int hitsA = 0;
    int hitsB = 0;
    int hitsC = 0;

    scheduler.registerTarget(kBitA, [&]() { ++hitsA; log.push_back("A"); });
    scheduler.registerTarget(kBitB, [&]() { ++hitsB; log.push_back("B"); });
    scheduler.registerTarget(kBitC, [&]() { ++hitsC; log.push_back("C"); });

    // bit == 0、未注册位均安全忽略
    scheduler.registerTarget(0, [&]() { log.push_back("ZERO"); });
    scheduler.markDirty(0);
    EXPECT_FALSE(scheduler.hasPending());

    // 同一事件循环内重复标记 A、交叉标记 C 与 A|B
    scheduler.markDirty(kBitA);
    scheduler.markDirty(kBitA);
    scheduler.markDirty(kBitC);
    scheduler.markDirty(kBitA | kBitB);
    EXPECT_TRUE(scheduler.hasPending());
    EXPECT_EQ(scheduler.pendingBits(), kBitA | kBitB | kBitC);
    EXPECT_EQ(hitsA, 0);
    EXPECT_EQ(hitsB, 0);
    EXPECT_EQ(hitsC, 0);

    // clearPending 仅清除指定位，不影响其余位
    scheduler.clearPending(kBitC);
    EXPECT_EQ(scheduler.pendingBits(), kBitA | kBitB);

    QCoreApplication::processEvents();
    EXPECT_FALSE(scheduler.hasPending());
    EXPECT_EQ(hitsA, 1);
    EXPECT_EQ(hitsB, 1);
    EXPECT_EQ(hitsC, 0);
    EXPECT_EQ(log, (std::vector<std::string>{"A", "B"}));

    // 替换回调保持原有注册顺序；传空回调等效注销
    log.clear();
    scheduler.registerTarget(kBitA, [&]() { log.push_back("A2"); });
    scheduler.registerTarget(kBitC, {});
    scheduler.markDirty(kBitA | kBitB | kBitC);
    QCoreApplication::processEvents();
    EXPECT_EQ(log, (std::vector<std::string>{"A2", "B"}));
}

TEST(UiRefreshSchedulerTest, flushNow同步清空且事件循环不重复触发)
{
    UiRefreshScheduler scheduler;
    int hitsA = 0;
    int hitsB = 0;
    scheduler.registerTarget(kBitA, [&]() { ++hitsA; });
    scheduler.registerTarget(kBitB, [&]() { ++hitsB; });

    scheduler.markDirty(kBitA | kBitB);
    EXPECT_TRUE(scheduler.hasPending());

    scheduler.flushNow();
    EXPECT_FALSE(scheduler.hasPending());
    EXPECT_EQ(hitsA, 1);
    EXPECT_EQ(hitsB, 1);

    // flushNow 之后已排期的 singleShot(0) 到来时不得重复执行
    QCoreApplication::processEvents();
    EXPECT_EQ(hitsA, 1);
    EXPECT_EQ(hitsB, 1);

    // 同轮内 flushNow(A) 后再标脏 B：B 应被事件循环冲刷一次
    scheduler.markDirty(kBitA);
    scheduler.flushNow();
    scheduler.markDirty(kBitB);
    EXPECT_TRUE(scheduler.hasPending());
    EXPECT_EQ(hitsA, 2);
    EXPECT_EQ(hitsB, 1);

    QCoreApplication::processEvents();
    EXPECT_FALSE(scheduler.hasPending());
    EXPECT_EQ(hitsA, 2);
    EXPECT_EQ(hitsB, 2);
}

TEST(UiRefreshSchedulerTest, 回调重入标脏注销及销毁调度器均安全)
{
    // 1. 回调内 markDirty 不触发同步递归，留到下一轮事件循环执行
    {
        UiRefreshScheduler scheduler;
        std::vector<std::string> log;
        bool triggerB = true;
        scheduler.registerTarget(kBitA, [&]()
        {
            log.push_back("A");
            if (triggerB)
            {
                triggerB = false;
                scheduler.markDirty(kBitB);
                scheduler.flushNow();  // 冲刷期间重入 flushNow 应被忽略
            }
        });
        scheduler.registerTarget(kBitB, [&]() { log.push_back("B"); });

        scheduler.markDirty(kBitA);
        scheduler.flushNow();
        EXPECT_EQ(log, (std::vector<std::string>{"A"}));
        EXPECT_TRUE(scheduler.hasPending());

        QCoreApplication::processEvents();
        EXPECT_EQ(log, (std::vector<std::string>{"A", "B"}));
        EXPECT_FALSE(scheduler.hasPending());
    }

    // 2. 回调内注销后续目标 B 时跳过 B
    {
        UiRefreshScheduler scheduler;
        std::vector<std::string> log;
        scheduler.registerTarget(kBitA, [&]()
        {
            log.push_back("A");
            scheduler.unregisterTarget(kBitB);
        });
        scheduler.registerTarget(kBitB, [&]() { log.push_back("B"); });

        scheduler.markDirty(kBitA | kBitB);
        scheduler.flushNow();
        EXPECT_EQ(log, (std::vector<std::string>{"A"}));
    }

    // 3. 回调内销毁调度器本身：安全退出且不继续调用后续目标
    {
        auto scheduler = std::make_unique<UiRefreshScheduler>();
        std::vector<std::string> log;
        scheduler->registerTarget(kBitA, [&]()
        {
            log.push_back("destroyer");
            scheduler.reset();
        });
        scheduler->registerTarget(kBitB, [&]() { log.push_back("after"); });

        scheduler->markDirty(kBitA | kBitB);
        scheduler->flushNow();
        EXPECT_EQ(log, (std::vector<std::string>{"destroyer"}));
    }

    // 4. 存在未冲刷 singleShot(0) 时销毁调度器：processEvents 不崩溃不触发回调
    {
        int hits = 0;
        {
            UiRefreshScheduler scheduler;
            scheduler.registerTarget(kBitA, [&]() { ++hits; });
            scheduler.markDirty(kBitA);
        }
        QCoreApplication::processEvents();
        EXPECT_EQ(hits, 0);
    }
}

TEST(UiRefreshSchedulerTest, UICommandBinder绑定调度器后合并多事件刷新并支持解绑与析构)
{
    AppEventBus eventBus;
    DraftingSettings settings(false, &eventBus);
    CoreCommandsScope coreCommands(settings);
    FakeDocumentManager docs;
    CommandDispatcher dispatcher(&docs, &eventBus);
    UiRefreshScheduler scheduler;

    bool guardedEnabled = false;
    ScopedInstantCmd cmdGuard(
        QStringLiteral("test.sched.guarded"),
        [](const CommandContext&) {},
        {.canExecute = [&](const CommandQueryContext&) { return guardedEnabled; }});

    {
        UICommandBinder binder(dispatcher, &settings, &eventBus);
        binder.setRefreshScheduler(&scheduler, kBitA);

        QToolButton orthoBtn;
        QAction guardedAction;
        binder.bindButton(&orthoBtn, QStringLiteral("restrict.toggle_orthogonal"));
        binder.bindAction(&guardedAction, QStringLiteral("test.sched.guarded"));

        int refreshed = 0;
        QObject::connect(&binder, &UICommandBinder::refreshed, [&]() { ++refreshed; });

        // 同一轮连续触发 5 类事件，只排期一次而不立即刷新
        guardedEnabled = true;
        settings.setRestriction(DM::RestrictOrthogonal);
        eventBus.publish(ActiveDocumentChangedEvent{});
        eventBus.publish(DocumentHistoryChangedEvent{});
        eventBus.publish(CommandEndedEvent{
            .commandId = QStringLiteral("test.sched.other"),
            .kind = CommandKind::Exclusive,
            .outcome = CommandFinishOutcome::Completed,
        });
        emit dispatcher.commandStatesChanged();
        EXPECT_EQ(refreshed, 0);
        EXPECT_TRUE(scheduler.hasPending());

        QCoreApplication::processEvents();
        EXPECT_EQ(refreshed, 1);
        EXPECT_TRUE(orthoBtn.isChecked());
        EXPECT_TRUE(guardedAction.isEnabled());

        // 显式 refreshAll() 立即刷新并清除待处理位，后续 processEvents 不重复触发
        guardedEnabled = false;
        eventBus.publish(DocumentHistoryChangedEvent{});
        EXPECT_TRUE(scheduler.hasPending());
        binder.refreshAll();
        EXPECT_EQ(refreshed, 2);
        EXPECT_FALSE(guardedAction.isEnabled());
        EXPECT_FALSE(scheduler.hasPending());
        QCoreApplication::processEvents();
        EXPECT_EQ(refreshed, 2);

        // 重绑到另一个调度器时应注销旧调度器；解绑后恢复同步刷新
        UiRefreshScheduler scheduler2;
        binder.setRefreshScheduler(&scheduler2, kBitB);
        eventBus.publish(DocumentHistoryChangedEvent{});
        EXPECT_FALSE(scheduler.hasPending());
        EXPECT_TRUE(scheduler2.hasPending());
        QCoreApplication::processEvents();
        EXPECT_EQ(refreshed, 3);

        binder.setRefreshScheduler(nullptr);
        eventBus.publish(DocumentHistoryChangedEvent{});
        EXPECT_EQ(refreshed, 4);

        // 先销毁调度器再销毁 binder 安全
        auto tempScheduler = std::make_unique<UiRefreshScheduler>();
        binder.setRefreshScheduler(tempScheduler.get(), kBitC);
        eventBus.publish(DocumentHistoryChangedEvent{});
        tempScheduler.reset();
        QCoreApplication::processEvents();
    }

    // binder 已销毁后再次发布事件无崩溃
    eventBus.publish(ActiveDocumentChangedEvent{});
    eventBus.publish(DocumentHistoryChangedEvent{});
    QCoreApplication::processEvents();
}

TEST(UiRefreshSchedulerTest, 多域事件经调度器合并且不依赖临时ChangeSet生命周期)
{
    constexpr std::uint32_t kLayerBit = 1u << 0;
    constexpr std::uint32_t kPenBit = 1u << 1;
    constexpr std::uint32_t kUndoRedoBit = 1u << 2;
    constexpr std::uint32_t kSelectionBit = 1u << 3;
    constexpr std::uint32_t kCommandStatesBit = 1u << 4;

    FakeDocumentManager docs;
    AppEventBus bus;
    DocumentLifecycleCoordinator coordinator(bus);
    DraftingSettings settings(false, &bus);
    CommandDispatcher dispatcher(&docs, &bus);
    UICommandBinder binder(dispatcher, &settings, &bus);
    UiRefreshScheduler scheduler;

    int layerRefreshes = 0;
    int penRefreshes = 0;
    int undoRedoRefreshes = 0;
    int selectionRefreshes = 0;
    int commandRefreshes = 0;

    scheduler.registerTarget(kSelectionBit, [&]() { ++selectionRefreshes; });
    scheduler.registerTarget(kLayerBit, [&]() { ++layerRefreshes; });
    scheduler.registerTarget(kPenBit, [&]() { ++penRefreshes; });
    scheduler.registerTarget(kUndoRedoBit, [&]() { ++undoRedoRefreshes; });
    binder.setRefreshScheduler(&scheduler, kCommandStatesBit);
    QObject::connect(&binder, &UICommandBinder::refreshed, [&]() { ++commandRefreshes; });

    auto subSel = bus.subscribe<SelectionChangedEvent>([&](const SelectionChangedEvent&)
    {
        scheduler.markDirty(kSelectionBit | kLayerBit);
    });
    auto subDoc = bus.subscribe<DocumentChangedEvent>([&](const DocumentChangedEvent& event)
    {
        if (!event.changes)
        {
            return;
        }
        std::uint32_t bits = 0;
        if (event.changes->layersChanged)
        {
            bits |= kLayerBit;
        }
        if (event.changes->activePenChanged || event.changes->lineTypesChanged)
        {
            bits |= kPenBit;
        }
        if (bits != 0)
        {
            scheduler.markDirty(bits);
        }
    });
    auto subHist = bus.subscribe<DocumentHistoryChangedEvent>([&](const DocumentHistoryChangedEvent&)
    {
        scheduler.markDirty(kUndoRedoBit | kCommandStatesBit);
    });

    AppDocument app(docs);
    docs.current = &app.document();
    coordinator.registerDocument(app, nullptr, nullptr);

    // 同一轮触发两次图层事务、一次线型/画笔变化、两次选区变化及命令结束事件
    for (int i = 0; i < 2; ++i)
    {
        Transaction tx("Add layer", &app.document());
        tx.start();
        auto* layer = new DmLayer();
        layer->setDocument(&app.document());
        layer->setData(
            DmLayerData(QStringLiteral("Layer%1").arg(i),
                        DmPen(DmColor(255, 0, 0), DM::Width05, app.document().getLineTypeTable()->continuousId()), false, false));
        app.document().getLayerTable()->add(layer);
        tx.commit();
    }

    auto* line = new DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    app.document().activeSpace()->add_direct(line);
    app.selection().add(line);
    app.selection().remove(line);

    {
        // 局部作用域内的栈上 DmChangeSet：同步回调提取脏位后即销毁
        DmChangeSet transientChanges;
        transientChanges.activePenChanged = true;
        bus.publish(DocumentChangedEvent{&app.document(), &transientChanges});
    }

    bus.publish(CommandEndedEvent{
        .document = &app.document(),
        .commandId = QStringLiteral("ext.draw.line"),
        .kind = CommandKind::Exclusive,
        .outcome = CommandFinishOutcome::Completed,
    });

    // 冲刷前全部刷新均未执行
    EXPECT_EQ(layerRefreshes, 0);
    EXPECT_EQ(penRefreshes, 0);
    EXPECT_EQ(undoRedoRefreshes, 0);
    EXPECT_EQ(selectionRefreshes, 0);
    EXPECT_EQ(commandRefreshes, 0);

    QCoreApplication::processEvents();

    // 每一类 UI 刷新各自仅合并执行一次
    EXPECT_EQ(layerRefreshes, 1);
    EXPECT_EQ(penRefreshes, 1);
    EXPECT_EQ(undoRedoRefreshes, 1);
    EXPECT_EQ(selectionRefreshes, 1);
    EXPECT_EQ(commandRefreshes, 1);
}
