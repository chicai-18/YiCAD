/// @file test_command_registry.cpp
/// @brief CommandRegistry 的单测
///
/// 覆盖阶段4第一部分（doc/ARCHITECTURE_EVOLUTION_PLAN.md 7.4节任务①）的核心
/// 行为：字符串 ID 注册、重复注册被拒绝；以及业务
/// 工具化第二步新增的交互命令、即时命令两类注册（doc/COMMAND_TOOL_MIGRATION_PLAN.md
/// 第二步第 2 项），第三步新增的临时视图工具注册与即时命令的打断策略。
/// makeSelectFirstFactory 随先选后建命令的迁移删除，旧版 Action 的注册类型随旧
/// Action 体系在第四步删除，DM::ActionType 桥接随 keyconfig.xml 改以命令 ID 为键删除。
///
/// CommandRegistry 是进程范围的单例，同一个测试二进制内的所有用例共享同一份
/// 注册表状态，且 gtest 不保证跨用例的严格声明顺序（如加 --gtest_shuffle）。
/// 因此每个用例都用互不相同的字符串 ID。

#include <gtest/gtest.h>

#include <memory>
#include <utility>

#include "DmCircle.h"
#include "DmArc.h"
#include "BaseExclusiveCommand.h"
#include "CommandArgs.h"
#include "CommandRegistry.h"
#include "DmDocument.h"
#include "DmPoint.h"
#include "EntityTable.h"
#include "ICommandHost.h"
#include "SelectionSet.h"
#include "support/CommandExtensions.h"
#include "support/FakeDocumentManager.h"
#include "support/FakeDocumentView.h"

namespace
{
/// @brief 最小的交互命令测试替身
class TestCommand : public BaseExclusiveCommand
{
protected:
    bool onActivate() override { return true; }
    void onDeactivate() override {}
};

ExclusiveCommandFactory testCommandFactory()
{
    return [](const CommandContext&) -> std::unique_ptr<IExclusiveCommand> { return std::make_unique<TestCommand>(); };
}
}  // namespace

TEST(CommandRegistryTest, 重复注册同一字符串ID被拒绝)
{
    ASSERT_TRUE(CommandRegistry::instance().registerInstantCommand("test.cr.dup_id", [](const CommandContext&) {}));
    EXPECT_FALSE(CommandRegistry::instance().registerInstantCommand("test.cr.dup_id", [](const CommandContext&) {}));
}

TEST(CommandRegistryTest, 别名大小写不敏感并随说明与选项条一起登记)
{
    CommandInfo info;
    info.description = QStringLiteral("Alias test");
    info.aliases = QStringList{QStringLiteral(" CrFoo "), QStringLiteral("crbar"), QStringLiteral("crbar"), QString()};
    info.commandOptionsFactory = [](QWidget*, IExclusiveCommand*, bool) -> QWidget* { return nullptr; };
    ASSERT_TRUE(CommandRegistry::instance().registerExclusiveCommand("test.cr.alias", testCommandFactory(), info));
    ASSERT_TRUE(CommandRegistry::instance().registerExclusiveCommand("test.cr.no_options", testCommandFactory()));

    EXPECT_EQ(CommandRegistry::instance().commandForAlias("crfoo"), QStringLiteral("test.cr.alias"));
    EXPECT_EQ(CommandRegistry::instance().commandForAlias("CRBAR"), QStringLiteral("test.cr.alias"));
    EXPECT_TRUE(CommandRegistry::instance().commandForAlias("crbaz").isEmpty());
    EXPECT_TRUE(CommandRegistry::instance().aliases().contains(QStringLiteral("crfoo")));
    EXPECT_EQ(CommandRegistry::instance().description("test.cr.alias"), QStringLiteral("Alias test"));
    EXPECT_TRUE(static_cast<bool>(CommandRegistry::instance().commandOptionsFactory("test.cr.alias")));
    EXPECT_FALSE(static_cast<bool>(CommandRegistry::instance().commandOptionsFactory("test.cr.no_options")));
}

TEST(CommandRegistryTest, 别名冲突时整条命令被拒绝且不留半成品)
{
    ASSERT_TRUE(CommandRegistry::instance().registerInstantCommand(
        "test.cr.alias_owner", [](const CommandContext&) {}, {.aliases = {"crtaken"}}));
    EXPECT_FALSE(CommandRegistry::instance().registerInstantCommand(
        "test.cr.alias_thief", [](const CommandContext&) {}, {.aliases = {"crfree", "CRTAKEN"}}));

    EXPECT_FALSE(CommandRegistry::instance().hasCommand("test.cr.alias_thief"));
    EXPECT_TRUE(CommandRegistry::instance().commandForAlias("crfree").isEmpty());
    EXPECT_EQ(CommandRegistry::instance().commandForAlias("crtaken"), QStringLiteral("test.cr.alias_owner"));
}

TEST(CommandRegistryTest, 注销清除命令与别名)
{
    ASSERT_TRUE(CommandRegistry::instance().registerInstantCommand("test.cr.unregister", [](const CommandContext&) {}));

    EXPECT_TRUE(CommandRegistry::instance().unregisterCommand("test.cr.unregister"));
    EXPECT_FALSE(CommandRegistry::instance().hasCommand("test.cr.unregister"));
    EXPECT_FALSE(CommandRegistry::instance().unregisterCommand("test.cr.unregister"));

    ASSERT_TRUE(CommandRegistry::instance().registerInstantCommand(
        "test.cr.unregister_alias", [](const CommandContext&) {}, {.aliases = {"crgone"}}));
    EXPECT_TRUE(CommandRegistry::instance().unregisterCommand("test.cr.unregister_alias"));
    EXPECT_TRUE(CommandRegistry::instance().commandForAlias("crgone").isEmpty());
}

TEST(CommandRegistryTest, 交互命令按ID创建并记录命令ID)
{
    ASSERT_TRUE(CommandRegistry::instance().registerExclusiveCommand("test.cr.exclusive", testCommandFactory()));
    EXPECT_EQ(CommandRegistry::instance().kind("test.cr.exclusive"), CommandKind::Exclusive);

    CommandContext ctx{};
    std::unique_ptr<IExclusiveCommand> command = CommandRegistry::instance().createCommand("test.cr.exclusive", ctx);
    ASSERT_NE(command, nullptr);
    EXPECT_EQ(command->commandId(), QStringLiteral("test.cr.exclusive"));

    // 类型不对的入口都返回空：交互命令不能当即时命令执行
    EXPECT_FALSE(CommandRegistry::instance().runInstant("test.cr.exclusive", ctx));
}

TEST(CommandRegistryTest, 即时命令按ID执行)
{
    static int runs = 0;
    runs = 0;
    ASSERT_TRUE(CommandRegistry::instance().registerInstantCommand(
        "test.cr.instant", [](const CommandContext&) { ++runs; }));
    EXPECT_EQ(CommandRegistry::instance().kind("test.cr.instant"), CommandKind::Instant);

    CommandContext ctx{};
    EXPECT_TRUE(CommandRegistry::instance().runInstant("test.cr.instant", ctx));
    EXPECT_EQ(runs, 1);
    EXPECT_EQ(CommandRegistry::instance().createCommand("test.cr.instant", ctx), nullptr);
    EXPECT_FALSE(CommandRegistry::instance().runInstant("test.cr.instant_missing", ctx));
    EXPECT_EQ(CommandRegistry::instance().kind("test.cr.instant_missing"), CommandKind::None);
}

TEST(CommandRegistryTest, 空工厂与空函数被拒绝)
{
    EXPECT_FALSE(CommandRegistry::instance().registerExclusiveCommand("test.cr.null_exclusive", nullptr));
    EXPECT_FALSE(CommandRegistry::instance().registerInstantCommand("test.cr.null_instant", nullptr));
    EXPECT_FALSE(CommandRegistry::instance().hasCommand("test.cr.null_exclusive"));
    EXPECT_FALSE(CommandRegistry::instance().hasCommand("test.cr.null_instant"));
}

TEST(CommandRegistryTest, 三类命令共用ID与别名空间)
{
    ASSERT_TRUE(CommandRegistry::instance().registerExclusiveCommand(
        "test.cr.shared", testCommandFactory(), {.aliases = {"crshared"}}));
    // 同一 ID 不能再以另一类注册
    EXPECT_FALSE(CommandRegistry::instance().registerInstantCommand("test.cr.shared", [](const CommandContext&) {}));
    // 别名冲突时整条拒绝
    EXPECT_FALSE(CommandRegistry::instance().registerInstantCommand(
        "test.cr.shared_alias", [](const CommandContext&) {}, {.aliases = {"CRSHARED"}}));
    EXPECT_FALSE(CommandRegistry::instance().hasCommand("test.cr.shared_alias"));
    EXPECT_EQ(CommandRegistry::instance().commandForAlias("crshared"), QStringLiteral("test.cr.shared"));
}

TEST(CommandRegistryTest, 迁移后的先选后建命令注册为新类型)
{
    // 第四步起这些命令在修改、编辑、查询扩展里
    yicad_test::CommandExtensionsScope extensions;
    const char* const migrated[] = {
        "ext.modify.move",    "ext.modify.copy",    "ext.modify.rotate", "ext.modify.scale", "ext.modify.mirror",
        "ext.modify.explode", "ext.modify.reverse", "ext.modify.delete", "ext.edit.copy",    "ext.edit.cut",
        "ext.modify.copy_to_layer", "ext.measure.total_length",
    };
    for (const char* id : migrated)
    {
        SCOPED_TRACE(id);
        EXPECT_EQ(CommandRegistry::instance().kind(id), CommandKind::Exclusive);
        // 原先只供 ActionSelect 选择完成后使用的 _no_select 入口随之删除（删除的除外，见下）
        if (QLatin1String(id) != QLatin1String("ext.modify.delete"))
        {
            EXPECT_FALSE(CommandRegistry::instance().hasCommand(QString::fromLatin1(id) + "_no_select"));
        }
    }
    // Delete 键与手写板橡皮擦用的直接删除保留为即时命令
    EXPECT_EQ(CommandRegistry::instance().kind("ext.modify.delete_no_select"), CommandKind::Instant);
}

TEST(CommandRegistryTest, 即时命令的打断策略随注册登记)
{
    ASSERT_TRUE(CommandRegistry::instance().registerInstantCommand(
        "test.cr.keep_all", [](const CommandContext&) {}, {.instantInterrupt = InstantInterrupt::KeepAll}));
    ASSERT_TRUE(CommandRegistry::instance().registerInstantCommand("test.cr.default_interrupt",
                                                                   [](const CommandContext&) {}));
    EXPECT_EQ(CommandRegistry::instance().instantInterrupt("test.cr.keep_all"), InstantInterrupt::KeepAll);
    EXPECT_EQ(CommandRegistry::instance().instantInterrupt("test.cr.default_interrupt"),
              InstantInterrupt::EndUninterruptible);
    EXPECT_EQ(CommandRegistry::instance().instantInterrupt("test.cr.interrupt_missing"),
              InstantInterrupt::EndUninterruptible);
}

TEST(CommandRegistryTest, 第三步迁移的视图与即时命令注册为新类型)
{
    // 第四步起这些命令在视图、编辑、查询扩展里
    yicad_test::CommandExtensionsScope extensions;
    // 平移模式（原叠在命令之上的临时视图工具）已删除
    EXPECT_FALSE(CommandRegistry::instance().hasCommand("ext.view.pan"));

    for (const char* id : {"ext.view.zoom_in", "ext.view.zoom_out", "ext.edit.undo", "ext.edit.redo", "ext.measure.selected"})
    {
        SCOPED_TRACE(id);
        EXPECT_EQ(CommandRegistry::instance().kind(id), CommandKind::Instant);
    }
    // 原视图 Action 不打断任何命令（多行文字编辑中缩放不结束它）；撤销等照旧结束不可打断的
    EXPECT_EQ(CommandRegistry::instance().instantInterrupt("ext.view.zoom_in"), InstantInterrupt::KeepAll);
    EXPECT_EQ(CommandRegistry::instance().instantInterrupt("ext.view.zoom_out"), InstantInterrupt::KeepAll);
    EXPECT_EQ(CommandRegistry::instance().instantInterrupt("ext.edit.undo"), InstantInterrupt::EndUninterruptible);
}

TEST(CommandRegistryTest, 实体双击编辑命令只接受交互命令且一类实体只登记一个)
{
    CommandRegistry& registry = CommandRegistry::instance();
    ASSERT_TRUE(registry.registerInstantCommand("test.cr.editor_instant", [](const CommandContext&) {}));
    ASSERT_TRUE(registry.registerExclusiveCommand(
        "test.cr.editor_a", [](const CommandContext&) -> std::unique_ptr<IExclusiveCommand> { return nullptr; }));
    ASSERT_TRUE(registry.registerExclusiveCommand(
        "test.cr.editor_b", [](const CommandContext&) -> std::unique_ptr<IExclusiveCommand> { return nullptr; }));

    EXPECT_FALSE(registry.registerEntityEditor(DmArc::getClassTypeId(), "test.cr.editor_instant"));
    EXPECT_FALSE(registry.registerEntityEditor(DmArc::getClassTypeId(), "test.cr.no_such_command"));
    EXPECT_TRUE(registry.registerEntityEditor(DmArc::getClassTypeId(), "test.cr.editor_a"));
    EXPECT_FALSE(registry.registerEntityEditor(DmArc::getClassTypeId(), "test.cr.editor_b"));
    EXPECT_EQ(registry.entityEditor(DmArc::getClassTypeId()), QStringLiteral("test.cr.editor_a"));

    // 命令注销时登记随之删除，这类实体可以再登记
    registry.unregisterCommand("test.cr.editor_a");
    EXPECT_TRUE(registry.entityEditor(DmArc::getClassTypeId()).isEmpty());
    EXPECT_TRUE(registry.registerEntityEditor(DmArc::getClassTypeId(), "test.cr.editor_b"));

    registry.unregisterCommand("test.cr.editor_b");
    registry.unregisterCommand("test.cr.editor_instant");
}

TEST(CommandRegistryTest, 属性编辑命令接受即时命令与交互命令且一类实体只登记一个)
{
    CommandRegistry& registry = CommandRegistry::instance();
    ASSERT_TRUE(registry.registerInstantCommand("test.cr.props_instant", [](const CommandContext&) {}));
    ASSERT_TRUE(registry.registerExclusiveCommand(
        "test.cr.props_panel", [](const CommandContext&) -> std::unique_ptr<IExclusiveCommand> { return nullptr; }));

    EXPECT_FALSE(registry.registerPropertyEditor(DmArc::getClassTypeId(), "test.cr.no_such_command"));
    EXPECT_TRUE(registry.registerPropertyEditor(DmArc::getClassTypeId(), "test.cr.props_instant"));
    EXPECT_FALSE(registry.registerPropertyEditor(DmArc::getClassTypeId(), "test.cr.props_panel"));
    EXPECT_TRUE(registry.registerPropertyEditor(DmCircle::getClassTypeId(), "test.cr.props_panel"));
    EXPECT_EQ(registry.propertyEditor(DmArc::getClassTypeId()), QStringLiteral("test.cr.props_instant"));
    EXPECT_EQ(registry.propertyEditor(DmCircle::getClassTypeId()), QStringLiteral("test.cr.props_panel"));
    // 与双击编辑命令是两张表
    EXPECT_TRUE(registry.entityEditor(DmArc::getClassTypeId()).isEmpty());

    // 命令注销时登记随之删除
    registry.unregisterCommand("test.cr.props_instant");
    registry.unregisterCommand("test.cr.props_panel");
    EXPECT_TRUE(registry.propertyEditor(DmArc::getClassTypeId()).isEmpty());
    EXPECT_TRUE(registry.propertyEditor(DmCircle::getClassTypeId()).isEmpty());
}

namespace
{
/// @brief 仅用于测试作用域与宿主透传的轻量 ICommandHost 桩
class DummyCommandHost final : public ICommandHost
{
public:
    DmDocument* document() override { return nullptr; }
    SelectionSet* selection() override { return nullptr; }
    HighlightSet* highlight() override { return nullptr; }
    HiddenSet* hidden() override { return nullptr; }
    IDocumentView* view() override { return nullptr; }
    ViewToolControl* viewToolControl() override { return nullptr; }
    ExclusiveCommandBus* commandBus() override { return nullptr; }
    void beginSelectionPhase(const EntityTypeList&) override {}
    void endSelectionPhase() override {}
    bool startCommand(std::unique_ptr<IExclusiveCommand>) override { return false; }
    bool prepareInstantCommand(InstantInterrupt) override { return true; }
    void commandEvent(GuiCommandEvent*) override {}
    void back() override {}
    bool killAllActions() override { return true; }
};

/// @brief 仅实现纯虚方法的最小 IDocumentManager 桩，用来验证基类默认实现
class MinimalDocumentManager final : public IDocumentManager
{
public:
    DmDocument* doc = nullptr;
    SelectionSet* sel = nullptr;

    DmDocument* currentDocument() const override { return doc; }
    GuiDocumentView* currentDocumentView() const override { return nullptr; }
    std::vector<DmDocument*> documents() const override { return {}; }
    std::vector<GuiDocumentView*> documentViews() const override { return {}; }
    SelectionSet* selection(const DmDocument* document) const override { return document == doc ? sel : nullptr; }
    void newDocument() override {}
    void openDocument() override {}
    void saveDocument() override {}
    void saveDocumentAs() override {}
    void exportImage() override {}
    QString untitledDocumentName(const DmDocument*) const override { return {}; }
};
}  // namespace

TEST(CommandRegistryTest, CommandArgs读写默认值与空串区分)
{
    CommandArgs empty;
    EXPECT_TRUE(empty.isEmpty());
    EXPECT_FALSE(empty.contains(QStringLiteral("layerName")));
    EXPECT_EQ(empty.string(QStringLiteral("layerName"), QStringLiteral("fallback")), QStringLiteral("fallback"));
    EXPECT_TRUE(empty.boolean(QStringLiteral("flag"), true));
    EXPECT_EQ(empty.integer(QStringLiteral("count"), 7), 7);
    EXPECT_DOUBLE_EQ(empty.number(QStringLiteral("scale"), 1.5), 1.5);
    EXPECT_FALSE(empty.value(QStringLiteral("missing")).isValid());

    CommandArgs args{
        {QStringLiteral("layerName"), QStringLiteral("0")},
        {QStringLiteral("emptyStr"), QStringLiteral("")},
        {QStringLiteral("invalid"), QVariant{}},
        {QStringLiteral("flag"), true},
        {QStringLiteral("count"), 42},
        {QStringLiteral("badInt"), QStringLiteral("abc")},
        {QStringLiteral("scale"), 2.25},
        {QStringLiteral("badNum"), QStringLiteral("xyz")},
    };
    EXPECT_FALSE(args.isEmpty());
    EXPECT_TRUE(args.contains(QStringLiteral("layerName")));
    EXPECT_EQ(args.string(QStringLiteral("layerName")), QStringLiteral("0"));
    // 显式空串不是 null，应原样返回 "" 而非默认值
    EXPECT_EQ(args.string(QStringLiteral("emptyStr"), QStringLiteral("fallback")), QStringLiteral(""));
    EXPECT_EQ(args.string(QStringLiteral("invalid"), QStringLiteral("fallback")), QStringLiteral("fallback"));
    EXPECT_TRUE(args.boolean(QStringLiteral("flag"), false));
    EXPECT_FALSE(args.boolean(QStringLiteral("invalid"), false));
    EXPECT_EQ(args.integer(QStringLiteral("count"), -1), 42);
    EXPECT_EQ(args.integer(QStringLiteral("badInt"), -1), -1);
    EXPECT_EQ(args.integer(QStringLiteral("invalid"), -1), -1);
    EXPECT_DOUBLE_EQ(args.number(QStringLiteral("scale"), -1.0), 2.25);
    EXPECT_DOUBLE_EQ(args.number(QStringLiteral("badNum"), -1.0), -1.0);

    // 链式 set 与覆写
    args.set(QStringLiteral("layerName"), QStringLiteral("Walls")).set(QStringLiteral("extra"), 9);
    EXPECT_EQ(args.string(QStringLiteral("layerName")), QStringLiteral("Walls"));
    EXPECT_EQ(args.integer(QStringLiteral("extra")), 9);
}

TEST(CommandRegistryTest, 默认作用域打断策略历史标记与命令列表)
{
    CommandRegistry& registry = CommandRegistry::instance();
    const QString exclDefault = QStringLiteral("test.cr.meta_excl_default");
    const QString exclEndAll = QStringLiteral("test.cr.meta_excl_endall");
    const QString instDefault = QStringLiteral("test.cr.meta_inst_default");
    const QString missing = QStringLiteral("test.cr.meta_missing");

    ASSERT_TRUE(registry.registerExclusiveCommand(exclDefault, testCommandFactory()));
    ASSERT_TRUE(registry.registerExclusiveCommand(
        exclEndAll, testCommandFactory(),
        {.scope = CommandScope::Document, .exclusiveInterrupt = ExclusiveInterrupt::EndAll, .recordInHistory = false}));
    ASSERT_TRUE(registry.registerInstantCommand(instDefault, [](const CommandContext&) {}));

    // 默认作用域：Exclusive -> View，Instant -> Application
    EXPECT_EQ(registry.scope(exclDefault), CommandScope::View);
    EXPECT_EQ(registry.scope(instDefault), CommandScope::Application);
    EXPECT_EQ(registry.scope(exclEndAll), CommandScope::Document);
    EXPECT_EQ(registry.scope(missing), CommandScope::Application);

    // 交互命令打断策略
    EXPECT_EQ(registry.exclusiveInterrupt(exclDefault), ExclusiveInterrupt::ReplaceActive);
    EXPECT_EQ(registry.exclusiveInterrupt(exclEndAll), ExclusiveInterrupt::EndAll);
    EXPECT_EQ(registry.exclusiveInterrupt(missing), ExclusiveInterrupt::ReplaceActive);

    // 历史记录标记
    EXPECT_TRUE(registry.recordInHistory(exclDefault));
    EXPECT_TRUE(registry.recordInHistory(instDefault));
    EXPECT_FALSE(registry.recordInHistory(exclEndAll));
    EXPECT_FALSE(registry.recordInHistory(missing));

    // allCommandIds 随注册/注销同步变化
    const QStringList afterRegister = registry.allCommandIds();
    EXPECT_TRUE(afterRegister.contains(exclDefault));
    EXPECT_TRUE(afterRegister.contains(exclEndAll));
    EXPECT_TRUE(afterRegister.contains(instDefault));

    EXPECT_TRUE(registry.unregisterCommand(exclEndAll));
    EXPECT_FALSE(registry.allCommandIds().contains(exclEndAll));
    EXPECT_TRUE(registry.unregisterCommand(exclDefault));
    EXPECT_TRUE(registry.unregisterCommand(instDefault));
}

TEST(CommandRegistryTest, 作用域与自定义可用性及勾选状态判定)
{
    CommandRegistry& registry = CommandRegistry::instance();
    DmDocument doc;
    DummyCommandHost host;

    int appChecks = 0;
    int docChecks = 0;
    int viewChecks = 0;
    bool docAllowed = false;
    bool viewAllowed = true;
    std::optional<bool> checkedState = false;

    const QString idApp = QStringLiteral("test.cr.query_app");
    const QString idDoc = QStringLiteral("test.cr.query_doc");
    const QString idView = QStringLiteral("test.cr.query_view");
    const QString idMissing = QStringLiteral("test.cr.query_missing");

    ASSERT_TRUE(registry.registerInstantCommand(
        idApp, [](const CommandContext&) {},
        {
            .canExecute = [&appChecks](const CommandQueryContext&) { ++appChecks; return true; },
            .isChecked = [&checkedState](const CommandQueryContext&) { return checkedState; },
        }));
    ASSERT_TRUE(registry.registerInstantCommand(
        idDoc, [](const CommandContext&) {},
        {
            .scope = CommandScope::Document,
            .canExecute = [&docChecks, &docAllowed](const CommandQueryContext&) { ++docChecks; return docAllowed; },
        }));
    ASSERT_TRUE(registry.registerExclusiveCommand(
        idView, testCommandFactory(),
        {
            .canExecute = [&viewChecks, &viewAllowed](const CommandQueryContext&) { ++viewChecks; return viewAllowed; },
        }));

    CommandQueryContext emptyCtx{};
    CommandQueryContext docOnlyCtx{.document = &doc};
    CommandQueryContext docAndHostCtx{.document = &doc, .host = &host};

    // 未注册命令
    EXPECT_FALSE(registry.canExecute(idMissing, docAndHostCtx));
    EXPECT_FALSE(registry.isChecked(idMissing, docAndHostCtx).has_value());

    // Application 作用域在全空上下文即可执行
    EXPECT_TRUE(registry.canExecute(idApp, emptyCtx));
    EXPECT_EQ(appChecks, 1);

    // Document 作用域缺 document 时不触发自定义回调
    EXPECT_FALSE(registry.canExecute(idDoc, emptyCtx));
    EXPECT_EQ(docChecks, 0);
    EXPECT_FALSE(registry.canExecute(idDoc, docOnlyCtx));
    EXPECT_EQ(docChecks, 1);
    docAllowed = true;
    EXPECT_TRUE(registry.canExecute(idDoc, docOnlyCtx));
    EXPECT_EQ(docChecks, 2);

    // View 作用域仅提供 document 缺 host 时不触发自定义回调
    EXPECT_FALSE(registry.canExecute(idView, docOnlyCtx));
    EXPECT_EQ(viewChecks, 0);
    EXPECT_TRUE(registry.canExecute(idView, docAndHostCtx));
    EXPECT_EQ(viewChecks, 1);
    viewAllowed = false;
    EXPECT_FALSE(registry.canExecute(idView, docAndHostCtx));
    EXPECT_EQ(viewChecks, 2);

    // isChecked 返回 true / false / std::nullopt
    EXPECT_EQ(registry.isChecked(idApp, emptyCtx), std::optional<bool>(false));
    checkedState = true;
    EXPECT_EQ(registry.isChecked(idApp, emptyCtx), std::optional<bool>(true));
    checkedState = std::nullopt;
    EXPECT_FALSE(registry.isChecked(idApp, emptyCtx).has_value());
    EXPECT_FALSE(registry.isChecked(idDoc, docOnlyCtx).has_value());

    EXPECT_TRUE(registry.unregisterCommand(idApp));
    EXPECT_TRUE(registry.unregisterCommand(idDoc));
    EXPECT_TRUE(registry.unregisterCommand(idView));
}

TEST(CommandRegistryTest, CommandContext透传args与host)
{
    CommandRegistry& registry = CommandRegistry::instance();
    DummyCommandHost host;

    QString instantLayer;
    ICommandHost* instantHost = nullptr;
    QString exclusiveLayer;
    ICommandHost* exclusiveHost = nullptr;

    const QString idInst = QStringLiteral("test.cr.ctx_inst");
    const QString idExcl = QStringLiteral("test.cr.ctx_excl");

    ASSERT_TRUE(registry.registerInstantCommand(idInst, [&](const CommandContext& c)
    {
        instantLayer = c.args.string(QStringLiteral("layerName"));
        instantHost = c.host;
    }));
    ASSERT_TRUE(registry.registerExclusiveCommand(
        idExcl,
        [&](const CommandContext& c) -> std::unique_ptr<IExclusiveCommand>
        {
            exclusiveLayer = c.args.string(QStringLiteral("layerName"));
            exclusiveHost = c.host;
            return std::make_unique<TestCommand>();
        }));

    CommandContext ctx{};
    ctx.args = CommandArgs{{QStringLiteral("layerName"), QStringLiteral("Dims")}};
    ctx.host = &host;

    EXPECT_TRUE(registry.runInstant(idInst, ctx));
    EXPECT_EQ(instantLayer, QStringLiteral("Dims"));
    EXPECT_EQ(instantHost, &host);

    std::unique_ptr<IExclusiveCommand> cmd = registry.createCommand(idExcl, ctx);
    ASSERT_NE(cmd, nullptr);
    EXPECT_EQ(exclusiveLayer, QStringLiteral("Dims"));
    EXPECT_EQ(exclusiveHost, &host);

    EXPECT_TRUE(registry.unregisterCommand(idInst));
    EXPECT_TRUE(registry.unregisterCommand(idExcl));
}

TEST(CommandRegistryTest, DocumentManager宿主查询默认实现与替身)
{
    DmDocument doc;
    SelectionSet selection{doc};
    DummyCommandHost host;

    MinimalDocumentManager minimal;
    EXPECT_EQ(minimal.currentCommandHost(), nullptr);
    EXPECT_EQ(minimal.commandHost(nullptr), nullptr);
    EXPECT_EQ(minimal.currentSelection(), nullptr);
    minimal.doc = &doc;
    minimal.sel = &selection;
    EXPECT_EQ(minimal.currentSelection(), &selection);

    yicad_test::FakeDocumentManager fake;
    fake.current = &doc;
    fake.selections[&doc] = &selection;
    fake.currentHost = &host;
    EXPECT_EQ(fake.currentSelection(), &selection);
    EXPECT_EQ(fake.currentCommandHost(), &host);
    EXPECT_EQ(fake.commandHost(nullptr), nullptr);
}
