/// @file test_command_binder.cpp
/// @brief UICommandBinder 绑定器单元测试
///
/// 覆盖：bindAction 联动 ext.edit.undo/redo（经 AppEventBus 自动刷新）、
/// bindButton 联动 restrict.toggle_orthogonal/view.grid（无回调递归、外部变更同步、
/// 无文档禁用回弹、未注册命令回弹）、动态 argsProvider 求值、已销毁控件安全跳过与 refreshed 信号。

#include <gtest/gtest.h>

#include <memory>

#include <QAction>
#include <QString>
#include <QToolButton>

#include "AppEventBus.h"
#include "CommandDispatcher.h"
#include "CommandRegistry.h"
#include "CoreCommands.h"
#include "DmDocument.h"
#include "DmLine.h"
#include "DraftingSettings.h"
#include "EditExtension.h"
#include "EntityTable.h"
#include "ExtensionManager.h"
#include "GuiDocumentView.h"
#include "LineData.h"
#include "Transaction.h"
#include "UICommandBinder.h"
#include "support/FakeDocumentManager.h"
#include "support/FakeExtensionHost.h"

using yicad_test::FakeDocumentManager;
using yicad_test::FakeExtensionHost;

namespace
{
/// @brief RAII 注册与注销单个测试即时命令
class ScopedInstantCommand
{
public:
    ScopedInstantCommand(const QString& id, InstantCommand action, CommandInfo info = {})
        : m_id(id)
    {
        EXPECT_TRUE(CommandRegistry::instance().registerInstantCommand(m_id, std::move(action), std::move(info)));
    }
    ~ScopedInstantCommand() { CommandRegistry::instance().unregisterCommand(m_id); }

private:
    QString m_id;
};
}  // namespace

TEST(CommandBinderTest, 绑定撤销重做动作并随领域事件自动刷新)
{
    FakeExtensionHost extHost;
    FakeDocumentManager docs;
    extHost.documents = &docs;

    auto& manager = ExtensionManager::instance();
    ASSERT_TRUE(manager.Register(std::make_unique<EditExtension>()));
    manager.BootAll(extHost);

    AppEventBus eventBus;
    CommandDispatcher dispatcher(&docs);
    UICommandBinder binder(dispatcher, nullptr, &eventBus);

    QAction undoAction;
    QAction redoAction;
    binder.bindAction(&undoAction, QStringLiteral("ext.edit.undo"));
    binder.bindAction(&redoAction, QStringLiteral("ext.edit.redo"));

    // 初始无文档：全部禁用
    EXPECT_FALSE(undoAction.isEnabled());
    EXPECT_FALSE(redoAction.isEnabled());

    // 切换到空文档：双栈为空仍禁用
    DmDocument doc;
    docs.current = &doc;
    eventBus.publish(ActiveDocumentChangedEvent{.document = &doc});
    EXPECT_FALSE(undoAction.isEnabled());
    EXPECT_FALSE(redoAction.isEnabled());

    // 提交事务并发布历史变更：undo 可用、redo 禁用
    auto* line = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
    {
        Transaction tx("AddLine", &doc);
        tx.start();
        doc.activeSpace()->add(line);
        tx.commit();
    }
    eventBus.publish(DocumentHistoryChangedEvent{.document = &doc});
    EXPECT_TRUE(undoAction.isEnabled());
    EXPECT_FALSE(redoAction.isEnabled());

    // 触发撤销动作：undo 禁用、redo 可用
    undoAction.trigger();
    EXPECT_FALSE(undoAction.isEnabled());
    EXPECT_TRUE(redoAction.isEnabled());

    // 触发重做动作：undo 可用、redo 禁用
    redoAction.trigger();
    EXPECT_TRUE(undoAction.isEnabled());
    EXPECT_FALSE(redoAction.isEnabled());

    manager.Shutdown();
}

TEST(CommandBinderTest, 绑定切换按钮无回调递归并支持外部变更与回弹)
{
    DraftingSettings draftingSettings(false);
    CoreCommandsScope coreCommands(draftingSettings);
    AppEventBus eventBus;
    FakeDocumentManager docs;
    CommandDispatcher dispatcher(&docs);
    UICommandBinder binder(dispatcher, &draftingSettings, &eventBus);

    DmDocument doc;
    GuiDocumentView view(nullptr, Qt::WindowFlags(), &doc);
    docs.current = &doc;
    docs.currentView = &view;
    docs.views = {&view};
    const bool initialGrid = view.isGridOn();

    QToolButton orthoBtn;
    QToolButton gridBtn;
    QToolButton missingBtn;
    missingBtn.setCheckable(true);
    missingBtn.setChecked(false);

    binder.bindButton(&orthoBtn, QStringLiteral("restrict.toggle_orthogonal"));
    binder.bindButton(&gridBtn, QStringLiteral("view.grid"));
    binder.bindButton(&missingBtn, QStringLiteral("test.binder.missing"));

    int orthoToggled = 0;
    QObject::connect(&orthoBtn, &QAbstractButton::toggled, [&]() { ++orthoToggled; });

    EXPECT_TRUE(orthoBtn.isEnabled());
    EXPECT_TRUE(orthoBtn.isCheckable());
    EXPECT_FALSE(orthoBtn.isChecked());
    EXPECT_TRUE(gridBtn.isEnabled());
    EXPECT_TRUE(gridBtn.isCheckable());
    EXPECT_EQ(gridBtn.isChecked(), initialGrid);
    EXPECT_FALSE(missingBtn.isEnabled());

    // 点击正交按钮：仅切换一次且无回调递归
    orthoBtn.click();
    EXPECT_EQ(draftingSettings.restriction(), DM::RestrictOrthogonal);
    EXPECT_TRUE(orthoBtn.isChecked());

    // 外部修改 DraftingSettings：按钮自动同步，且因 QSignalBlocker 不触发额外 toggled 回调
    const int toggledBeforeExternal = orthoToggled;
    draftingSettings.setRestriction(DM::RestrictNothing);
    EXPECT_FALSE(orthoBtn.isChecked());
    EXPECT_EQ(orthoToggled, toggledBeforeExternal);

    // 点击网格按钮 & 外部派发 view.grid 均自动同步
    gridBtn.click();
    EXPECT_EQ(view.isGridOn(), !initialGrid);
    EXPECT_EQ(gridBtn.isChecked(), !initialGrid);
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("view.grid")), DispatchStatus::Executed);
    EXPECT_EQ(view.isGridOn(), initialGrid);
    EXPECT_EQ(gridBtn.isChecked(), initialGrid);

    // 关闭文档：view.grid 自动禁用并取消勾选，restrict.toggle_orthogonal 仍可用
    docs.current = nullptr;
    docs.currentView = nullptr;
    docs.views.clear();
    eventBus.publish(ActiveDocumentChangedEvent{});
    EXPECT_FALSE(gridBtn.isEnabled());
    EXPECT_FALSE(gridBtn.isChecked());
    EXPECT_TRUE(orthoBtn.isEnabled());

    // 点击未注册/禁用的可勾选按钮时视觉勾选态回弹恢复
    missingBtn.click();
    EXPECT_FALSE(missingBtn.isChecked());
}

TEST(CommandBinderTest, 动态argsProvider在每次触发时求值)
{
    QString currentLayer = QStringLiteral("Walls");
    QString receivedLayer;
    ScopedInstantCommand guard(
        QStringLiteral("test.binder.args"),
        [&](const CommandContext& ctx) { receivedLayer = ctx.args.string(QStringLiteral("layerName")); });

    CommandDispatcher dispatcher;
    UICommandBinder binder(dispatcher);

    QToolButton btn;
    binder.bindButton(&btn, QStringLiteral("test.binder.args"),
                      [&currentLayer]() { return CommandArgs{{QStringLiteral("layerName"), currentLayer}}; });

    btn.click();
    EXPECT_EQ(receivedLayer, QStringLiteral("Walls"));

    currentLayer = QStringLiteral("Doors");
    btn.click();
    EXPECT_EQ(receivedLayer, QStringLiteral("Doors"));
}

TEST(CommandBinderTest, 已销毁控件安全跳过并发出refreshed信号)
{
    ScopedInstantCommand guard(QStringLiteral("test.binder.lifetime"), [](const CommandContext&) {});
    CommandDispatcher dispatcher;
    UICommandBinder binder(dispatcher);

    int refreshedCount = 0;
    QObject::connect(&binder, &UICommandBinder::refreshed, [&]() { ++refreshedCount; });

    {
        QAction tempAction;
        QToolButton tempButton;
        binder.bindAction(&tempAction, QStringLiteral("test.binder.lifetime"));
        binder.bindButton(&tempButton, QStringLiteral("test.binder.lifetime"));
    }

    // 控件已析构，refreshAll 应安全清理并正常发出 refreshed
    binder.refreshAll();
    EXPECT_EQ(refreshedCount, 1);
}
