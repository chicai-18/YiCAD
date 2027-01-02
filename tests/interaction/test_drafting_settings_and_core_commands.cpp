/// @file test_drafting_settings_and_core_commands.cpp
/// @brief DraftingSettings 与 CoreCommandsScope 的单元测试
///
/// 覆盖：DraftingSettings 默认状态与变更信号、CoreCommandsScope RAII 注册/注销、
/// 14 条宿主内置命令的元信息与作用域判定、捕捉与约束命令无文档执行及勾选态联动、
/// edit.kill_all 否决保护与选择集清空、view.grid 按文档切换与仅重绘同文档视图。

#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <optional>
#include <utility>

#include <QObject>
#include <QString>

#include "BaseExclusiveCommand.h"
#include "CommandRegistry.h"
#include "CoreCommands.h"
#include "DmDocument.h"
#include "DmLine.h"
#include "DraftingSettings.h"
#include "EntityTable.h"
#include "GuiDocumentView.h"
#include "HostUiService.h"
#include "LineData.h"
#include "SelectionSet.h"
#include "support/CommandTestFixture.h"
#include "support/FakeDocumentManager.h"
#include "support/FakeDocumentView.h"

using namespace yicad_test;

namespace
{
/// @brief 支持否决结束请求的测试交互命令
class VetoableCommand : public BaseExclusiveCommand
{
public:
    bool allowEnd = false;
    int endRequests = 0;

protected:
    bool onActivate() override { return true; }
    bool onEndRequested(CommandEndReason) override
    {
        ++endRequests;
        return allowEnd;
    }
    void onDeactivate() override {}
};

/// @brief 记录重绘次数的 GuiDocumentView 派生类（不创建 GPU 表面）
class CountingGridView : public GuiDocumentView
{
public:
    using GuiDocumentView::GuiDocumentView;

    int redrawCount = 0;
    void redraw() override { ++redrawCount; }
};

/// @brief 全部 14 条宿主内置命令 ID
const std::array<const char*, 14> kAllCoreCommandIds = {
    "edit.kill_all",
    "snap.free",
    "snap.grid",
    "snap.endpoint",
    "snap.on_entity",
    "snap.center",
    "snap.middle",
    "snap.intersection",
    "restrict.nothing",
    "restrict.orthogonal",
    "restrict.horizontal",
    "restrict.vertical",
    "restrict.toggle_orthogonal",
    "view.grid",
};
}  // namespace

TEST(DraftingSettingsTest, 默认自由捕捉开启且修改发信号同值静默)
{
    DraftingSettings settings(false);
    int signalsCount = 0;
    SnapMode lastMode;
    QObject::connect(&settings, &DraftingSettings::snapModeChanged,
                     [&](const SnapMode& mode)
                     {
                         ++signalsCount;
                         lastMode = mode;
                     });

    // 默认自由捕捉开启，其余常规捕捉关闭，无方向约束
    EXPECT_TRUE(settings.snapMode().snapFree);
    EXPECT_FALSE(settings.snapMode().snapGrid);
    EXPECT_FALSE(settings.snapMode().snapEndpoint);
    EXPECT_FALSE(settings.snapMode().snapOnEntity);
    EXPECT_FALSE(settings.snapMode().snapCenter);
    EXPECT_FALSE(settings.snapMode().snapMiddle);
    EXPECT_FALSE(settings.snapMode().snapIntersection);
    EXPECT_EQ(settings.restriction(), DM::RestrictNothing);

    // 设置相同值不发信号
    settings.setSnapMode(settings.snapMode());
    EXPECT_EQ(signalsCount, 0);

    // 7 个捕捉开关逐一验证
    settings.toggleSnapFree();
    EXPECT_FALSE(settings.snapMode().snapFree);
    EXPECT_FALSE(lastMode.snapFree);
    EXPECT_EQ(signalsCount, 1);

    settings.toggleSnapGrid();
    EXPECT_TRUE(settings.snapMode().snapGrid);
    EXPECT_EQ(signalsCount, 2);

    settings.toggleSnapEndpoint();
    EXPECT_TRUE(settings.snapMode().snapEndpoint);
    EXPECT_EQ(signalsCount, 3);

    settings.toggleSnapOnEntity();
    EXPECT_TRUE(settings.snapMode().snapOnEntity);
    EXPECT_EQ(signalsCount, 4);

    settings.toggleSnapCenter();
    EXPECT_TRUE(settings.snapMode().snapCenter);
    EXPECT_EQ(signalsCount, 5);

    settings.toggleSnapMiddle();
    EXPECT_TRUE(settings.snapMode().snapMiddle);
    EXPECT_EQ(signalsCount, 6);

    settings.toggleSnapIntersection();
    EXPECT_TRUE(settings.snapMode().snapIntersection);
    EXPECT_EQ(signalsCount, 7);

    // 方向约束：同值不发信号，变值发信号
    settings.setRestriction(DM::RestrictNothing);
    EXPECT_EQ(signalsCount, 7);

    settings.setRestriction(DM::RestrictHorizontal);
    EXPECT_EQ(settings.restriction(), DM::RestrictHorizontal);
    EXPECT_EQ(signalsCount, 8);

    // 从 Horizontal 切换正交 -> 开启正交
    EXPECT_TRUE(settings.toggleOrthogonal());
    EXPECT_EQ(settings.restriction(), DM::RestrictOrthogonal);
    EXPECT_EQ(signalsCount, 9);

    // 再次切换正交 -> 关闭正交回到 Nothing
    EXPECT_FALSE(settings.toggleOrthogonal());
    EXPECT_EQ(settings.restriction(), DM::RestrictNothing);
    EXPECT_EQ(signalsCount, 10);

    // 从 Vertical 切换正交 -> 开启正交
    settings.setRestriction(DM::RestrictVertical);
    EXPECT_EQ(settings.restriction(), DM::RestrictVertical);
    EXPECT_TRUE(settings.toggleOrthogonal());
    EXPECT_EQ(settings.restriction(), DM::RestrictOrthogonal);
    EXPECT_EQ(signalsCount, 12);
}

TEST(CoreCommandsTest, RAII注册全部14条命令的元信息并在析构时注销)
{
    CommandRegistry& registry = CommandRegistry::instance();
    for (const char* id : kAllCoreCommandIds)
    {
        EXPECT_FALSE(registry.hasCommand(QString::fromLatin1(id))) << id;
    }

    {
        DraftingSettings settings(false);
        CoreCommandsScope scope(settings);
        EXPECT_EQ(scope.registeredCommandIds().size(), static_cast<int>(kAllCoreCommandIds.size()));

        for (const char* idStr : kAllCoreCommandIds)
        {
            const QString id = QString::fromLatin1(idStr);
            SCOPED_TRACE(idStr);
            EXPECT_TRUE(registry.hasCommand(id));
            EXPECT_EQ(registry.kind(id), CommandKind::Instant);
            EXPECT_EQ(registry.instantInterrupt(id), InstantInterrupt::KeepAll);
            EXPECT_FALSE(registry.recordInHistory(id));

            if (id == QLatin1String("edit.kill_all"))
            {
                EXPECT_EQ(registry.scope(id), CommandScope::View);
            }
            else if (id == QLatin1String("view.grid"))
            {
                EXPECT_EQ(registry.scope(id), CommandScope::Document);
            }
            else
            {
                EXPECT_EQ(registry.scope(id), CommandScope::Application);
            }
        }
    }

    for (const char* id : kAllCoreCommandIds)
    {
        EXPECT_FALSE(registry.hasCommand(QString::fromLatin1(id))) << id;
    }
}

TEST(CoreCommandsTest, 捕捉与约束全部12条命令在无文档上下文执行且勾选态一致)
{
    DraftingSettings settings(false);
    CoreCommandsScope scope(settings);
    CommandRegistry& registry = CommandRegistry::instance();
    UiRecorder ui;
    HostUiService::instance()->setService(&ui);

    const CommandQueryContext emptyQuery{};
    const CommandContext emptyCtx{};

    const char* snapIds[] = {
        "snap.free",
        "snap.grid",
        "snap.endpoint",
        "snap.on_entity",
        "snap.center",
        "snap.middle",
        "snap.intersection",
    };
    for (const char* idStr : snapIds)
    {
        const QString id = QString::fromLatin1(idStr);
        SCOPED_TRACE(idStr);
        EXPECT_TRUE(registry.canExecute(id, emptyQuery));
        const std::optional<bool> before = registry.isChecked(id, emptyQuery);
        ASSERT_TRUE(before.has_value());
        EXPECT_TRUE(registry.runInstant(id, emptyCtx));
        EXPECT_EQ(registry.isChecked(id, emptyQuery), std::optional<bool>(!*before));
    }

    EXPECT_FALSE(settings.snapMode().snapFree);
    EXPECT_TRUE(settings.snapMode().snapGrid);
    EXPECT_TRUE(settings.snapMode().snapEndpoint);
    EXPECT_TRUE(settings.snapMode().snapOnEntity);
    EXPECT_TRUE(settings.snapMode().snapCenter);
    EXPECT_TRUE(settings.snapMode().snapMiddle);
    EXPECT_TRUE(settings.snapMode().snapIntersection);

    // 约束命令
    EXPECT_TRUE(registry.canExecute(QStringLiteral("restrict.orthogonal"), emptyQuery));
    EXPECT_TRUE(registry.runInstant(QStringLiteral("restrict.orthogonal"), emptyCtx));
    EXPECT_EQ(registry.isChecked(QStringLiteral("restrict.orthogonal"), emptyQuery), std::optional<bool>(true));
    EXPECT_EQ(registry.isChecked(QStringLiteral("restrict.nothing"), emptyQuery), std::optional<bool>(false));

    EXPECT_TRUE(registry.runInstant(QStringLiteral("restrict.horizontal"), emptyCtx));
    EXPECT_EQ(registry.isChecked(QStringLiteral("restrict.horizontal"), emptyQuery), std::optional<bool>(true));

    EXPECT_TRUE(registry.runInstant(QStringLiteral("restrict.vertical"), emptyCtx));
    EXPECT_EQ(registry.isChecked(QStringLiteral("restrict.vertical"), emptyQuery), std::optional<bool>(true));

    EXPECT_TRUE(registry.runInstant(QStringLiteral("restrict.nothing"), emptyCtx));
    EXPECT_EQ(registry.isChecked(QStringLiteral("restrict.nothing"), emptyQuery), std::optional<bool>(true));

    // 正交切换命令同步发出提示消息
    EXPECT_TRUE(registry.runInstant(QStringLiteral("restrict.toggle_orthogonal"), emptyCtx));
    EXPECT_EQ(registry.isChecked(QStringLiteral("restrict.toggle_orthogonal"), emptyQuery), std::optional<bool>(true));
    ASSERT_EQ(ui.messages.size(), 1u);
    EXPECT_EQ(ui.messages[0], QStringLiteral("orthogonal: open"));

    EXPECT_TRUE(registry.runInstant(QStringLiteral("restrict.toggle_orthogonal"), emptyCtx));
    EXPECT_EQ(registry.isChecked(QStringLiteral("restrict.toggle_orthogonal"), emptyQuery), std::optional<bool>(false));
    ASSERT_EQ(ui.messages.size(), 2u);
    EXPECT_EQ(ui.messages[1], QStringLiteral("orthogonal: close"));

    HostUiService::instance()->setService(nullptr);
}

TEST_F(CommandFixture, edit_kill_all遵循作用域并在被否决时保留选择集)
{
    DraftingSettings settings(false);
    CoreCommandsScope scope(settings);
    CommandRegistry& registry = CommandRegistry::instance();
    const QString id = QStringLiteral("edit.kill_all");

    EXPECT_FALSE(registry.canExecute(id, CommandQueryContext{}));
    EXPECT_FALSE(registry.canExecute(id, CommandQueryContext{.document = &doc}));
    EXPECT_TRUE(registry.canExecute(id, CommandQueryContext{.document = &doc, .host = &host}));
    EXPECT_FALSE(registry.isChecked(id, CommandQueryContext{.document = &doc, .host = &host}).has_value());

    // 无宿主直接调用必须安全无操作
    EXPECT_TRUE(registry.runInstant(id, CommandContext{}));

    auto* line = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
    selection.add(line);

    std::vector<SelectionChangeReason> reasons;
    const QMetaObject::Connection conn = QObject::connect(
        &selection, &SelectionSet::changed,
        [&reasons](SelectionChangeReason reason) { reasons.push_back(reason); });

    auto command = std::make_unique<VetoableCommand>();
    VetoableCommand* rawCommand = command.get();
    rawCommand->allowEnd = false;
    ASSERT_TRUE(bus.start(std::move(command)));

    CommandContext ctx{&doc, &view, &selection};
    ctx.host = &host;

    // 被命令否决：命令继续、选择集不清空、不发选区变更事件
    EXPECT_TRUE(registry.runInstant(id, ctx));
    EXPECT_EQ(rawCommand->endRequests, 1);
    EXPECT_EQ(bus.activeCommand(), rawCommand);
    EXPECT_EQ(selection.count(), 1);
    EXPECT_TRUE(reasons.empty());
    EXPECT_EQ(ui.selectionUpdates, 0);

    // 允许结束：命令结束、选择集以 CommandAction 清空，不再直调 updateSelectionWidget
    rawCommand->allowEnd = true;
    EXPECT_TRUE(registry.runInstant(id, ctx));
    EXPECT_EQ(rawCommand->endRequests, 2);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(selection.count(), 0);
    EXPECT_EQ(reasons, (std::vector<SelectionChangeReason>{SelectionChangeReason::CommandAction}));
    EXPECT_EQ(ui.selectionUpdates, 0);
    QObject::disconnect(conn);
}

TEST(CoreCommandsTest, view_grid遵循文档作用域且仅重绘所属文档视图)
{
    CommandRegistry& registry = CommandRegistry::instance();
    const QString id = QStringLiteral("view.grid");

    // 1. 无 IDocumentManager 时，空上下文安全且通过 ctx.view 重绘
    {
        DraftingSettings settings(false);
        CoreCommandsScope scope(settings);
        DmDocument doc;
        FakeDocumentView fakeView;

        EXPECT_FALSE(registry.canExecute(id, CommandQueryContext{}));
        EXPECT_TRUE(registry.canExecute(id, CommandQueryContext{.document = &doc}));
        EXPECT_EQ(registry.isChecked(id, CommandQueryContext{}), std::optional<bool>(false));

        const bool initialGrid = fakeView.isGridOn();
        EXPECT_EQ(registry.isChecked(id, CommandQueryContext{.document = &doc, .view = &fakeView}),
                  std::optional<bool>(initialGrid));

        // 无文档安全无操作
        EXPECT_TRUE(registry.runInstant(id, CommandContext{}));

        CommandContext ctx{&doc, &fakeView, nullptr};
        EXPECT_TRUE(registry.runInstant(id, ctx));
        EXPECT_EQ(fakeView.isGridOn(), !initialGrid);
        EXPECT_EQ(registry.isChecked(id, CommandQueryContext{.document = &doc, .view = &fakeView}),
                  std::optional<bool>(!initialGrid));
        EXPECT_EQ(fakeView.redrawCount, 1);
    }

    // 2. 有 IDocumentManager 时，仅切换并重绘所属文档的全部视图
    {
        DmDocument docA;
        DmDocument docB;
        CountingGridView viewA1(nullptr, Qt::WindowFlags(), &docA);
        CountingGridView viewA2(nullptr, Qt::WindowFlags(), &docA);
        CountingGridView viewB1(nullptr, Qt::WindowFlags(), &docB);

        FakeDocumentManager docs;
        docs.views = {&viewA1, &viewA2, &viewB1};

        DraftingSettings settings(false);
        CoreCommandsScope scope(settings, &docs);

        const bool initialA = viewA1.isGridOn();
        const bool initialB = viewB1.isGridOn();
        CommandContext ctx{&docA, &viewA1, nullptr};
        EXPECT_TRUE(registry.runInstant(id, ctx));

        EXPECT_EQ(viewA1.isGridOn(), !initialA);
        EXPECT_EQ(viewA2.isGridOn(), !initialA);
        EXPECT_EQ(viewB1.isGridOn(), initialB);
        EXPECT_EQ(viewA1.redrawCount, 1);
        EXPECT_EQ(viewA2.redrawCount, 1);
        EXPECT_EQ(viewB1.redrawCount, 0);
    }
}
