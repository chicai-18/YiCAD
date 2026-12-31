/// @file test_text_extension.cpp
/// @brief 文字扩展（业务工具化第三步第⑦批）与它用到的内核机制的单元测试
///
/// 覆盖：注册的命令类型、打断方式与别名、多行文字的双击编辑登记（Shutdown 后随命令注销）、
/// 原内置 ID 不再存在、按钮挂进宿主占位的"绘图/文字"面板；单行文字取消对话框
/// 时启动失败；多行文字拉编辑框的提示与预览（假视图没有画布，进入编辑时直接结束）；
/// 属性面板不可打断、单击取消选中并结束；选择层双击实体按登记的编辑命令经视图启动，没有
/// 登记时弹出属性对话框。编辑框本身要真正的画布，不在单测范围内。

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include <QCoreApplication>

#include "DmLine.h"
#include "DmMText.h"
#include "DmTextStyleTable.h"
#include "DrawMTextCommand.h"
#include "ExtensionManager.h"
#include "GuiDocumentView.h"
#include "HiddenSet.h"
#include "LineData.h"
#include "ModifyMTextCommand.h"
#include "MTextData.h"
#include "MTextEditContext.h"
#include "TextExtension.h"
#include "UIRibbonRegistry.h"
#include "support/CommandTestFixture.h"
#include "support/FakeExtensionHost.h"

using namespace yicad_test;

namespace
{
/// @brief 启动文字扩展的命令夹具
struct TextFixture : CommandFixture
{
    FakeExtensionHost extensionHost;

    TextFixture()
    {
        ExtensionManager::instance().Register(std::make_unique<TextExtension>());
        ExtensionManager::instance().BootAll(extensionHost);
    }
    ~TextFixture() override { ExtensionManager::instance().Shutdown(); }
};

/// @brief 选择层双击的夹具（不启动扩展）
struct SelectEditorFixture : CommandFixture
{
};

/// @brief 选择层启动命令的记录
struct StartRecord
{
    QString commandId;
    DmEntity* entity = nullptr;
    DmVector point;
};
}  // namespace

TEST_F(TextFixture, 注册的命令类型打断方式与别名)
{
    const CommandRegistry& registry = CommandRegistry::instance();
    for (const char* id : {"ext.text.draw", "ext.text.mtext", "ext.text.edit_mtext", "ext.text.modify_mtext"})
    {
        EXPECT_EQ(registry.kind(id), CommandKind::Exclusive) << id;
    }
    EXPECT_EQ(registry.kind("ext.text.style"), CommandKind::Instant);
    EXPECT_EQ(registry.instantInterrupt("ext.text.style"), InstantInterrupt::EndUninterruptible);
    // 选区变化已改由 AppEventBus 订阅，不再注册伪命令
    EXPECT_FALSE(registry.hasCommand("ext.text.selection_changed"));
    // 别名取原 keyconfig.xml 两组的并集；dhwz 原先按单行文字解析
    EXPECT_EQ(registry.commandForAlias("txt"), QStringLiteral("ext.text.draw"));
    EXPECT_EQ(registry.commandForAlias("dhwz"), QStringLiteral("ext.text.draw"));
    EXPECT_EQ(registry.commandForAlias("mtxt"), QStringLiteral("ext.text.mtext"));
}

TEST_F(TextFixture, 多行文字登记为双击编辑且Shutdown后注销)
{
    EXPECT_EQ(CommandRegistry::instance().entityEditor(DM::EntityMText), QStringLiteral("ext.text.edit_mtext"));
    ExtensionManager::instance().Shutdown();
    EXPECT_TRUE(CommandRegistry::instance().entityEditor(DM::EntityMText).isEmpty());
}

TEST_F(TextFixture, 原内置ID不再存在)
{
    const CommandRegistry& registry = CommandRegistry::instance();
    for (const char* id : {"draw.text", "draw.mtext", "text.style", "select.selection_changed"})
    {
        EXPECT_FALSE(registry.hasCommand(id)) << id;
    }
}

TEST_F(TextFixture, 按钮挂进宿主占位的文字面板)
{
    EXPECT_EQ(extensionHost.ribbon.entriesOf(UIRibbonIds::kPanelDraw2dText).size(), 3u);
}

TEST_F(TextFixture, 文字样式弹出文字样式对话框)
{
    EXPECT_TRUE(CommandRegistry::instance().runInstant(QStringLiteral("ext.text.style"),
                                                       CommandContext{&doc, &view, &selection}));
    EXPECT_EQ(dialogs.shown, std::vector<QString>{QStringLiteral("UIDlgTextStyle")});
}

TEST_F(TextFixture, 单行文字取消对话框时启动失败)
{
    // DialogRecorder 让对话框视为取消
    EXPECT_FALSE(start("ext.text.draw"));
    EXPECT_EQ(dialogs.shown, std::vector<QString>{QStringLiteral("UIDlgText")});
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(TextFixture, 登记单行文字的属性对话框与多行文字的属性面板)
{
    const CommandRegistry& registry = CommandRegistry::instance();
    EXPECT_EQ(registry.propertyEditor(DM::EntityText), QStringLiteral("ext.text.properties"));
    EXPECT_EQ(registry.kind(QStringLiteral("ext.text.properties")), CommandKind::Instant);
    EXPECT_EQ(registry.propertyEditor(DM::EntityMText), QStringLiteral("ext.text.modify_mtext"));

    // 不是单行文字时什么也不做（属性定义也是 DmText，归块扩展）
    auto* line = new DmLine(nullptr, LineData(DmVector(0, 0), DmVector(10, 0)));
    ASSERT_TRUE(doc.getEntityTable()->add_direct(line));
    EXPECT_TRUE(registry.runInstant(QStringLiteral("ext.text.properties"),
                                    CommandContext{&doc, &view, &selection, line}));
    EXPECT_TRUE(dialogs.shown.empty());
}

TEST_F(TextFixture, 多行文字拉编辑框)
{
    ASSERT_TRUE(start("ext.text.mtext"));
    auto* mtext = dynamic_cast<DrawMTextCommand*>(bus.activeCommand());
    ASSERT_NE(mtext, nullptr);
    EXPECT_TRUE(mtext->isUninterruptible());
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify first point of edit box"));

    typeCoordinate(0, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify second point of edit box"));
    move(20, -10);
    EXPECT_EQ(previewCount(), 1);

    // 假视图没有画布，进入编辑时直接结束
    typeCoordinate(20, -10);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(previewCount(), 0);
}

TEST_F(TextFixture, 多行文字拉编辑框时右键结束)
{
    ASSERT_TRUE(start("ext.text.mtext"));
    typeCoordinate(0, 0);
    rightClick();
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(TextFixture, 编辑与属性面板命令只接受多行文字)
{
    const CommandRegistry& registry = CommandRegistry::instance();
    auto line = std::make_unique<DmLine>(nullptr, LineData(DmVector(0, 0), DmVector(1, 0)));
    for (const char* id : {"ext.text.edit_mtext", "ext.text.modify_mtext"})
    {
        SCOPED_TRACE(id);
        EXPECT_EQ(registry.createCommand(id, CommandContext{&doc, &view, &selection}), nullptr);
        EXPECT_EQ(registry.createCommand(id, CommandContext{&doc, &view, &selection, line.get()}), nullptr);
    }
    // 编辑命令构造时要复制文字，默认构造的 DmMText 没有样式复制不了，这里只看属性面板
    auto text = std::make_unique<DmMText>(nullptr, MTextData());
    EXPECT_NE(registry.createCommand(QStringLiteral("ext.text.modify_mtext"),
                                     CommandContext{&doc, &view, &selection, text.get()}),
              nullptr);
}

TEST_F(TextFixture, 属性面板不可打断单击取消选中并结束)
{
    // 选择集只记当前实体表里的实体，文字要先放进表（表持有它）
    auto* text = new DmMText(nullptr, MTextData());
    ASSERT_TRUE(doc.getEntityTable()->add_direct(text));
    selection.add(text);
    ASSERT_TRUE(selection.contains(text));
    std::unique_ptr<IExclusiveCommand> command = CommandRegistry::instance().createCommand(
        QStringLiteral("ext.text.modify_mtext"), CommandContext{&doc, &view, &selection, text});
    ASSERT_NE(command, nullptr);
    EXPECT_TRUE(command->isUninterruptible());
    ASSERT_TRUE(bus.start(std::move(command)));

    click(5, 5);
    EXPECT_FALSE(selection.contains(text));
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(TextFixture, 没有视图时选择变化的监听者什么也不做)
{
    extensionHost.events.publish(SelectionChangedEvent{});
    // 没有命令宿主时不启动属性面板
    extensionHost.events.publish(SelectionChangedEvent{&doc, &view, &selection, nullptr});
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(SelectEditorFixture, 选择层双击优先启动编辑命令没有时运行属性编辑命令)
{
    auto* line = new DmLine(nullptr, LineData(DmVector(0, 0), DmVector(10, 0)));
    line->calculateBorders();
    ASSERT_TRUE(doc.getEntityTable()->add_direct(line));

    std::vector<StartRecord> started;
    selectTool.setCommandStarter([&started](const QString& id, DmEntity* entity, const DmVector& point)
                                 {
                                     started.push_back({id, entity, point});
                                     return true;
                                 });
    auto doubleClick = [this](int x, int y)
    {
        QMouseEvent e = makeMouse(QEvent::MouseButtonDblClick, x, y, Qt::LeftButton);
        dispatch([&] { return control.mouseDoubleClickEvent(&e); });
    };

    // 什么也没有登记（本夹具不启动扩展）：什么也不做
    doubleClick(5, 0);
    EXPECT_TRUE(started.empty());

    // 登记了属性编辑命令（即时命令，如属性对话框）：直接运行，带上双击的实体与位置
    std::vector<StartRecord> properties;
    ASSERT_TRUE(CommandRegistry::instance().registerInstantCommand(
        QStringLiteral("test.text.line_properties"),
        [&properties](const CommandContext& ctx) { properties.push_back({QString(), ctx.entity, ctx.point}); }));
    ASSERT_TRUE(
        CommandRegistry::instance().registerPropertyEditor(DM::EntityLine, QStringLiteral("test.text.line_properties")));
    selection.remove(line);
    doubleClick(5, 0);
    EXPECT_TRUE(started.empty());
    ASSERT_EQ(properties.size(), 1u);
    EXPECT_EQ(properties.front().entity, line);
    EXPECT_EQ(properties.front().point, DmVector(5, 0));

    // 再登记了编辑命令：优先经视图启动它，带上双击的实体与位置
    ASSERT_TRUE(CommandRegistry::instance().registerExclusiveCommand(
        QStringLiteral("test.text.line_editor"),
        [](const CommandContext&) -> std::unique_ptr<IExclusiveCommand> { return nullptr; }));
    ASSERT_TRUE(CommandRegistry::instance().registerEntityEditor(DM::EntityLine, QStringLiteral("test.text.line_editor")));
    selection.remove(line);
    doubleClick(5, 0);
    ASSERT_EQ(started.size(), 1u);
    EXPECT_EQ(started.front().commandId, QStringLiteral("test.text.line_editor"));
    EXPECT_EQ(started.front().entity, line);
    EXPECT_EQ(started.front().point, DmVector(5, 0));
    EXPECT_EQ(properties.size(), 1u);

    CommandRegistry::instance().unregisterCommand(QStringLiteral("test.text.line_editor"));
    CommandRegistry::instance().unregisterCommand(QStringLiteral("test.text.line_properties"));
    EXPECT_TRUE(CommandRegistry::instance().entityEditor(DM::EntityLine).isEmpty());
    EXPECT_TRUE(CommandRegistry::instance().propertyEditor(DM::EntityLine).isEmpty());
}

TEST_F(TextFixture, 就地编辑多行文字使用HiddenSet隐藏原文字且取消零污染确认单步撤销)
{
    DmDocument mdoc;
    SelectionSet mselection{mdoc};
    GuiDocumentView docView(nullptr, Qt::WindowFlags(), &mdoc);
    docView.resize(800, 600);
    Preview mpreview{&mselection, &docView};
    Snapper msnapper{&mdoc, &docView};
    PanZoomTool mpan{&docView};
    SelectTool mselect{&mdoc, &mselection, &docView, &msnapper, &mpreview, &mpan};
    EditTool medit{&mdoc, &mselection, &docView, &msnapper, &mpreview, &mpan};
    ViewToolControl mcontrol{&docView};
    TestCommandHost mhost{mdoc, mselection, docView, mcontrol, mselect, &medit};
    ExclusiveCommandBus mbus{mhost};
    mcontrol.setNavigationTool(&mpan);
    mcontrol.setSelectionTool(&mselect);
    mhost.attach(mbus);

    DmTextStyle* style = mdoc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);
    MTextData data(DmVector(0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 20.0,
                   QStringLiteral("Hello"), style, 0.0);
    auto* mtext = new DmMText(nullptr, data);
    mtext->setDocument(&mdoc);
    mtext->update();
    ASSERT_TRUE(mdoc.modelSpace()->add_direct(mtext));
    mdoc.markSaved();

    auto startEdit = [&]() -> DrawMTextCommand*
    {
        auto cmd = CommandRegistry::instance().createCommand(
            QStringLiteral("ext.text.edit_mtext"),
            CommandContext{&mdoc, &docView, &mselection, mtext, DmVector(1.0, -1.0)});
        EXPECT_NE(cmd, nullptr);
        if (!cmd || !mbus.start(std::move(cmd)))
        {
            return nullptr;
        }
        return dynamic_cast<DrawMTextCommand*>(mbus.activeCommand());
    };

    // 1. 进入就地编辑并取消：原文字进入 HiddenSet 但 visible 仍为 true，无活动事务，取消后零脏零历史
    DrawMTextCommand* cmd = startEdit();
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->getContext(), nullptr);
    EXPECT_TRUE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_FALSE(mdoc.undoManager().hasActiveTransaction());
    EXPECT_FALSE(mdoc.isModified());

    cmd->getContext()->emitEscPressed(false);
    for (int i = 0; i < 5 && mbus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_FALSE(mdoc.isModified());
    EXPECT_FALSE(mdoc.canUndo());

    // 2. 再次进入就地编辑并确认提交：生成单条 Modify MText 短事务，Undo/Redo 往返正常
    cmd = startEdit();
    ASSERT_NE(cmd, nullptr);
    EXPECT_TRUE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_FALSE(mdoc.undoManager().hasActiveTransaction());

    cmd->commitAndFinish();
    for (int i = 0; i < 5 && mbus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_FALSE(mdoc.undoManager().hasActiveTransaction());
    EXPECT_TRUE(mdoc.canUndo());
    EXPECT_EQ(mdoc.undoManager().undoName(), "Modify MText");
    EXPECT_EQ(mdoc.undoManager().undoCount(), 1u);

    mdoc.undo();
    EXPECT_EQ(mtext->getContent(), QStringLiteral("Hello"));
    EXPECT_TRUE(mtext->isVisible());
    mdoc.redo();
    EXPECT_TRUE(mtext->isVisible());
}
