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
#include <QEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMouseEvent>

#include "DmChar.h"
#include "DmLine.h"
#include "DmMText.h"
#include "DmMTextLine.h"
#include "DmMTextParagraph.h"
#include "DmTextStyleTable.h"
#include "DrawMTextCommand.h"
#include "ExtensionManager.h"
#include "GuiDocumentView.h"
#include "HiddenSet.h"
#include "LineData.h"
#include "ModifyMTextCommand.h"
#include "MTextData.h"
#include "MTextEditCmd.h"
#include "MTextEditContext.h"
#include "MTextEditor.h"
#include "MTextEditWidget.h"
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
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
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
    ASSERT_TRUE(doc.activeSpace()->add_direct(text));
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
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));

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

TEST_F(TextFixture, 多行文字拉编辑框首点前移动刷新光标且编辑态保持箭头光标)
{
    struct CoordUiRecorder : UiRecorder
    {
        int coordUpdates = 0;
        void updateCoordinateWidget(const DmVector&, const DmVector&, bool = false) override { ++coordUpdates; }
    } coordUi;

    HostUiService::instance()->setService(&coordUi);
    struct RestoreUi
    {
        UiRecorder* prev;
        ~RestoreUi() { HostUiService::instance()->setService(prev); }
    } restoreUi{&ui};

    // 1. 假视图验证：指定第一角点之前移动鼠标也会刷新画布与坐标
    ASSERT_TRUE(start("ext.text.mtext"));
    EXPECT_EQ(cursor(), DM::CadCursor);

    const int redrawBeforeFirst = view.redrawCount;
    const int coordBeforeFirst = coordUi.coordUpdates;
    move(10, 15);
    EXPECT_GT(view.redrawCount, redrawBeforeFirst);
    EXPECT_GT(coordUi.coordUpdates, coordBeforeFirst);
    EXPECT_EQ(previewCount(), 0);

    typeCoordinate(0, 0);
    const int redrawAfterFirst = view.redrawCount;
    move(20, -10);
    EXPECT_GT(view.redrawCount, redrawAfterFirst);
    EXPECT_EQ(previewCount(), 1);
    rightClick();
    EXPECT_FALSE(bus.hasActiveCommand());

    // 2. 真实画布验证：进入编辑态后仲裁不会用 DM::ArrowCursor（Qt::BlankCursor）覆盖系统箭头光标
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
    mselect.setOverlayQuery([&]()
    {
        if (mbus.hasActiveCommand())
        {
            return SelectTool::Overlay::Command;
        }
        return mbus.editMode() ? SelectTool::Overlay::EditMode : SelectTool::Overlay::None;
    });
    mhost.attach(mbus);

    auto mcmd = CommandRegistry::instance().createCommand(
        QStringLiteral("ext.text.mtext"), CommandContext{&mdoc, &docView, &mselection});
    ASSERT_NE(mcmd, nullptr);
    ASSERT_TRUE(mbus.start(std::move(mcmd)));
    EXPECT_EQ(docView.cursor().shape(), Qt::BlankCursor);

    {
        ExclusiveCommandBus::DispatchScope scope(&mbus);
        mcontrol.coordinateEvent(DmVector(0.0, 0.0));
        mcontrol.coordinateEvent(DmVector(20.0, -10.0));
    }
    EXPECT_TRUE(mbus.hasActiveCommand());
    EXPECT_EQ(docView.cursor().shape(), Qt::ArrowCursor);

    auto* active = dynamic_cast<DrawMTextCommand*>(mbus.activeCommand());
    ASSERT_NE(active, nullptr);
    ASSERT_NE(active->getContext(), nullptr);
    active->getContext()->emitEscPressed(false);
    for (int i = 0; i < 10 && mbus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    EXPECT_FALSE(mbus.hasActiveCommand());
}

TEST_F(TextFixture, 双击未选中多行文字退出属性面板并直接进入就地编辑)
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

    mselect.setOverlayQuery([&]()
    {
        if (mbus.hasActiveCommand())
        {
            return SelectTool::Overlay::Command;
        }
        return mbus.editMode() ? SelectTool::Overlay::EditMode : SelectTool::Overlay::None;
    });
    mselect.setCommandStarter([&](const QString& commandId, DmEntity* entity, const DmVector& point)
    {
        CommandContext ctx{&mdoc, &docView, &mselection, entity, point};
        ctx.host = &mhost;
        std::unique_ptr<IExclusiveCommand> command = CommandRegistry::instance().createCommand(commandId, ctx);
        return command && mbus.start(std::move(command));
    });
    QObject::connect(&docView, &GuiDocumentView::selectedChanged, &docView, [&]()
    {
        extensionHost.events.publish(SelectionChangedEvent{&mdoc, &docView, &mselection, &mhost});
    });

    DmTextStyle* style = mdoc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);
    MTextData data(DmVector(0.0, 0.0), 5.0, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 50.0,
                   QStringLiteral("Hello"), style, 0.0);
    auto* mtext = new DmMText(nullptr, data);
    mtext->setDocument(&mdoc);
    mtext->update();
    ASSERT_TRUE(mdoc.modelSpace()->add_direct(mtext));

    const DmVector center = (mtext->getMin() + mtext->getMax()) * 0.5;
    docView.setView(center, 0.2);
    const DmVector guiCenter = docView.toGui(center);
    const int gx = static_cast<int>(guiCenter.x);
    const int gy = static_cast<int>(guiCenter.y);

    auto sendMouse = [&](QEvent::Type type)
    {
        QMouseEvent e = makeMouse(type, gx, gy, Qt::LeftButton);
        ExclusiveCommandBus::DispatchScope scope(&mbus);
        switch (type)
        {
        case QEvent::MouseButtonPress:
            mcontrol.mousePressEvent(&e);
            break;
        case QEvent::MouseButtonRelease:
            mcontrol.mouseReleaseEvent(&e);
            break;
        case QEvent::MouseButtonDblClick:
            mcontrol.mouseDoubleClickEvent(&e);
            break;
        default:
            break;
        }
    };

    // 完整双击序列：第一次松开启动属性面板，随后双击透传到 SelectTool 直接切换为就地编辑
    sendMouse(QEvent::MouseButtonPress);
    sendMouse(QEvent::MouseButtonRelease);
    EXPECT_EQ(mbus.activeCommandId(), QStringLiteral("ext.text.modify_mtext"));

    sendMouse(QEvent::MouseButtonDblClick);
    sendMouse(QEvent::MouseButtonRelease);
    EXPECT_EQ(mbus.activeCommandId(), QStringLiteral("ext.text.edit_mtext"));

    auto* active = dynamic_cast<DrawMTextCommand*>(mbus.activeCommand());
    ASSERT_NE(active, nullptr);
    ASSERT_NE(active->getContext(), nullptr);
    EXPECT_TRUE(mhost.hidden()->isHidden(*mtext));

    active->getContext()->emitEscPressed(false);
    for (int i = 0; i < 10 && mbus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_EQ(docView.findChild<MTextEditWidget*>(), nullptr);
    EXPECT_FALSE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
}

TEST_F(TextFixture, 多行文字双击编辑中段落拆分合并与内部UndoRedo无双重释放)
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

    auto makeMText = [&](const QString& content) -> DmMText*
    {
        MTextData data(DmVector(0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 100.0,
                       content, style, 0.0);
        auto* mtext = new DmMText(nullptr, data);
        mtext->setDocument(&mdoc);
        mtext->update();
        EXPECT_TRUE(mdoc.modelSpace()->add_direct(mtext));
        return mtext;
    };

    auto startEdit = [&](DmMText* mtext, const DmVector& clickPt) -> DrawMTextCommand*
    {
        CommandContext ctx{&mdoc, &docView, &mselection, mtext, clickPt};
        ctx.host = &mhost;
        auto cmd = CommandRegistry::instance().createCommand(QStringLiteral("ext.text.edit_mtext"), ctx);
        EXPECT_NE(cmd, nullptr);
        if (!cmd || !mbus.start(std::move(cmd)))
        {
            return nullptr;
        }
        return dynamic_cast<DrawMTextCommand*>(mbus.activeCommand());
    };

    auto flushDeferred = [&]()
    {
        for (int i = 0; i < 10 && mbus.hasActiveCommand(); ++i)
        {
            QCoreApplication::processEvents();
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    };

    auto sendKey = [](MTextEditWidget* w, int key, Qt::KeyboardModifiers mods = Qt::NoModifier,
                      const QString& text = QString())
    {
        QKeyEvent e(QEvent::KeyPress, key, mods, text);
        QCoreApplication::sendEvent(w, &e);
    };

    // 1. locateChar(..., force=true) 在无尾换行符的行外定位不应产生 preChar == postChar
    DmMText* mtext = makeMText(QStringLiteral("ABCD"));
    ASSERT_NE(mtext->first(), nullptr);
    ASSERT_NE(mtext->first()->lineAt(0), nullptr);
    {
        DmChar* pre = nullptr;
        DmChar* post = nullptr;
        mtext->first()->lineAt(0)->locateChar(DmVector(0.0, 100.0), true, pre, post);
        EXPECT_NE(pre, nullptr);
        EXPECT_EQ(post, nullptr);
    }

    // 2. 光标移至段落中间（AB|CD）按回车拆分并提交，冲刷 DeferredDelete 无双重释放崩溃
    auto plainTextOf = [](const DmMText* mt)
    {
        QString out;
        for (const DmMTextParagraph* para : *mt)
        {
            for (const DmMTextLine* line : *para)
            {
                for (const DmChar* ch : *line)
                {
                    out.append(ch->isNewLine() ? QStringLiteral("\n") : ch->getName());
                }
            }
        }
        return out;
    };

    DrawMTextCommand* cmd = startEdit(mtext, DmVector(1000.0, -1000.0));
    ASSERT_NE(cmd, nullptr);
    auto* editWidget = docView.findChild<MTextEditWidget*>();
    ASSERT_NE(editWidget, nullptr);
    sendKey(editWidget, Qt::Key_Left);
    sendKey(editWidget, Qt::Key_Left);
    sendKey(editWidget, Qt::Key_Return);
    cmd->commitAndFinish();
    flushDeferred();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_EQ(docView.findChild<MTextEditWidget*>(), nullptr);
    EXPECT_EQ(mtext->size(), 2);
    EXPECT_TRUE(mtext->getContent().contains(QStringLiteral("\\P")));
    EXPECT_EQ(plainTextOf(mtext), QStringLiteral("AB\nCD"));

    // 3. 中间回车 -> 内部 Undo -> 内部 Redo -> 内部 Undo -> 输入 X 覆盖 Redo -> 提交并冲刷 DeferredDelete
    DmMText* mtextUndo = makeMText(QStringLiteral("ABCD"));
    cmd = startEdit(mtextUndo, DmVector(1000.0, -1000.0));
    ASSERT_NE(cmd, nullptr);
    editWidget = docView.findChild<MTextEditWidget*>();
    ASSERT_NE(editWidget, nullptr);
    sendKey(editWidget, Qt::Key_Left);
    sendKey(editWidget, Qt::Key_Left);
    sendKey(editWidget, Qt::Key_Return);
    sendKey(editWidget, Qt::Key_Z, Qt::ControlModifier);
    sendKey(editWidget, Qt::Key_Y, Qt::ControlModifier);
    sendKey(editWidget, Qt::Key_Z, Qt::ControlModifier);
    sendKey(editWidget, Qt::Key_X, Qt::NoModifier, QStringLiteral("X"));
    cmd->commitAndFinish();
    flushDeferred();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_EQ(docView.findChild<MTextEditWidget*>(), nullptr);
    EXPECT_TRUE(mtextUndo->getContent().contains(QStringLiteral("X")));
    EXPECT_FALSE(mtextUndo->getContent().contains(QStringLiteral("\\P")));

    // 4. 第二段段首按 Backspace 合并回第一段并提交，冲刷 DeferredDelete 无双重释放
    cmd = startEdit(mtext, DmVector(1000.0, -1000.0));
    ASSERT_NE(cmd, nullptr);
    editWidget = docView.findChild<MTextEditWidget*>();
    ASSERT_NE(editWidget, nullptr);
    sendKey(editWidget, Qt::Key_Left);
    sendKey(editWidget, Qt::Key_Left);
    sendKey(editWidget, Qt::Key_Backspace);
    cmd->commitAndFinish();
    flushDeferred();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_EQ(mtext->size(), 1);
    EXPECT_FALSE(mtext->getContent().contains(QStringLiteral("\\P")));
    EXPECT_EQ(plainTextOf(mtext), QStringLiteral("ABCD"));

    // 5. 直接验证 MTextEdit_RemoveParasAndCharsCmd 同段含换行删除与跨段删除的 Undo/Redo/clear 无双重释放
    {
        DmMText* tmp1 = makeMText(QStringLiteral("AB\\PCD"));
        MTextEdit_RemoveParasAndCharsCmd rmSame(tmp1, 1, 2);  // 删除 'B' 与 '\n'
        rmSame.execute();
        tmp1->updateContent();
        EXPECT_EQ(tmp1->getContent(), QStringLiteral("ACD"));
        rmSame.undo();
        tmp1->updateContent();
        EXPECT_EQ(tmp1->getContent(), QStringLiteral("AB\\PCD"));
        rmSame.redo();
        tmp1->updateContent();
        EXPECT_EQ(tmp1->getContent(), QStringLiteral("ACD"));
        rmSame.clear();
    }
    {
        DmMText* tmp2 = makeMText(QStringLiteral("AB\\PXY\\PCD"));
        MTextEdit_RemoveParasAndCharsCmd rmCross(tmp2, 1, 6);  // 删除 "B\nXY\nC"
        rmCross.execute();
        tmp2->updateContent();
        EXPECT_EQ(tmp2->getContent(), QStringLiteral("AD"));
        rmCross.undo();
        tmp2->updateContent();
        EXPECT_EQ(tmp2->getContent(), QStringLiteral("AB\\PXY\\PCD"));
        rmCross.redo();
        tmp2->updateContent();
        EXPECT_EQ(tmp2->getContent(), QStringLiteral("AD"));
        rmCross.clear();
    }
    {
        // undo 后清 Redo（!m_isExecuted 分支）也应安全无双重释放/泄漏
        DmMText* tmp3 = makeMText(QStringLiteral("AB\\PXY\\PCD"));
        MTextEdit_RemoveParasAndCharsCmd rmUndoClear(tmp3, 1, 6);
        rmUndoClear.execute();
        rmUndoClear.undo();
        tmp3->updateContent();
        EXPECT_EQ(tmp3->getContent(), QStringLiteral("AB\\PXY\\PCD"));
        rmUndoClear.clear();
    }
}

TEST_F(TextFixture, 多行文字单击编辑删换行后Undo不崩溃及Delete可撤销与选区边界加固)
{
    DmDocument mdoc;
    SelectionSet mselection{mdoc};
    GuiDocumentView docView(nullptr, Qt::WindowFlags(), &mdoc);
    docView.resize(800, 600);
    docView.setView(DmVector(50.0, -25.0), 0.2);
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

    auto makeMText = [&](const QString& content) -> DmMText*
    {
        MTextData data(DmVector(0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 100.0,
                       content, style, 0.0);
        auto* mtext = new DmMText(nullptr, data);
        mtext->setDocument(&mdoc);
        mtext->update();
        EXPECT_TRUE(mdoc.modelSpace()->add_direct(mtext));
        return mtext;
    };

    auto plainTextOf = [](const DmMText* mt)
    {
        QString out;
        for (const DmMTextParagraph* para : *mt)
        {
            for (const DmMTextLine* line : *para)
            {
                for (const DmChar* ch : *line)
                {
                    out.append(ch->isNewLine() ? QStringLiteral("\n") : ch->getName());
                }
            }
        }
        return out;
    };

    auto startEdit = [&](DmMText* mtext, const DmVector& clickPt) -> DrawMTextCommand*
    {
        CommandContext ctx{&mdoc, &docView, &mselection, mtext, clickPt};
        ctx.host = &mhost;
        auto cmd = CommandRegistry::instance().createCommand(QStringLiteral("ext.text.edit_mtext"), ctx);
        EXPECT_NE(cmd, nullptr);
        if (!cmd || !mbus.start(std::move(cmd)))
        {
            return nullptr;
        }
        return dynamic_cast<DrawMTextCommand*>(mbus.activeCommand());
    };

    auto flushDeferred = [&]()
    {
        for (int i = 0; i < 10 && mbus.hasActiveCommand(); ++i)
        {
            QCoreApplication::processEvents();
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    };

    auto sendKey = [](MTextEditWidget* w, int key, Qt::KeyboardModifiers mods = Qt::NoModifier,
                      const QString& text = QString())
    {
        QKeyEvent e(QEvent::KeyPress, key, mods, text);
        QCoreApplication::sendEvent(w, &e);
    };

    auto sendWidgetMouse = [](MTextEditWidget* w, QEvent::Type type, const QPointF& pos,
                              Qt::MouseButtons buttons = Qt::NoButton)
    {
        const Qt::MouseButton btn = (type == QEvent::MouseMove) ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent e(type, pos, w->mapToGlobal(pos.toPoint()), btn, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(w, &e);
    };

    auto charEdgeInWidget = [&](const DmMText* mt, const DmMTextLine* line, const DmChar* ch, bool afterChar)
    {
        const DmVector origin = mt->getPosition();
        const double worldX = afterChar ? (ch->getPosition().x + ch->getWidth() + ch->getNominalHeight() * 0.2)
                                        : (ch->getPosition().x - ch->getNominalHeight() * 0.1);
        const double worldY = line->getLeftTop().y - line->getHeightWithSpace() * 0.5;
        return QPointF(docView.toGuiDX(worldX - origin.x), docView.toGuiDY(origin.y - worldY));
    };

    // 1. 直接验证 DmMText 选区边界与 getSelectedCover / getSelectCharCount 防护
    {
        DmMText* mt = makeMText(QStringLiteral("AB\\PCD"));
        ASSERT_EQ(mt->size(), 2);
        DmMTextLine* line0 = mt->paraAt(0)->lineAt(0);
        DmMTextLine* line1 = mt->paraAt(1)->lineAt(0);
        ASSERT_NE(line0, nullptr);
        ASSERT_NE(line1, nullptr);
        DmChar* nl0 = line0->getLastChar(true);
        DmChar* c1 = line1->charAt(0);
        DmChar* d1 = line1->charAt(1);
        ASSERT_NE(nl0, nullptr);
        ASSERT_NE(c1, nullptr);
        ASSERT_NE(d1, nullptr);

        // 半初始化 (non-null, nullptr) 返回 nullptr（原 YiCAD.exe.58908.dmp 崩溃场景）
        std::unique_ptr<DmEntityContainer> halfCover(mt->getSelectedCover(nullptr, c1, nullptr, nullptr));
        EXPECT_EQ(halfCover, nullptr);

        // 从第 2 段 'C'|'D' 向左反选到 |'C' 返回非空遮罩（原 reverse 误判崩溃路径）
        std::unique_ptr<DmEntityContainer> revCover(mt->getSelectedCover(c1, d1, nullptr, c1));
        EXPECT_NE(revCover, nullptr);

        // 同缝隙跨换行 ('\n', nullptr) 与 (nullptr, 'C') 视为零宽选区，返回 nullptr
        std::unique_ptr<DmEntityContainer> zeroCover(mt->getSelectedCover(nl0, nullptr, nullptr, c1));
        EXPECT_EQ(zeroCover, nullptr);

        // 拖至末尾空段落时 getSelectCharCount 为正且遮罩非空
        // （注：splitContent 会丢弃以 \P 结尾的字符串，故从 "AB" 显式追加换行与末尾空段落）
        DmMText* mtTrail = makeMText(QStringLiteral("AB"));
        DmChar* aTrail = mtTrail->paraAt(0)->lineAt(0)->charAt(0);
        ASSERT_NE(aTrail, nullptr);
        DmMText* mtNlSrc = makeMText(QStringLiteral("X\\PY"));
        ASSERT_EQ(mtNlSrc->size(), 2);
        DmChar* nlClone = static_cast<DmChar*>(mtNlSrc->paraAt(0)->lineAt(0)->getLastChar(true)->clone());
        ASSERT_TRUE(mtTrail->paraAt(0)->appendLineFeed(nlClone));
        mtTrail->addPara(new DmMTextParagraph(mtTrail));
        mtTrail->updateTextPosition();
        ASSERT_EQ(mtTrail->size(), 2);
        EXPECT_GT(mtTrail->getSelectCharCount(nullptr, aTrail, nullptr, nullptr), 0);
        std::unique_ptr<DmEntityContainer> trailCover(mtTrail->getSelectedCover(nullptr, aTrail, nullptr, nullptr));
        EXPECT_NE(trailCover, nullptr);
    }

    // 2. 精确复现 YiCAD.exe.58908.dmp：多段双击编辑 -> 单击第二段段首不拖动 -> Backspace 删换行 -> UI Undo/Redo/Undo
    {
        DmMText* mt = makeMText(QStringLiteral("AB\\PCD"));
        DrawMTextCommand* cmd = startEdit(mt, DmVector(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        auto* editWidget = docView.findChild<MTextEditWidget*>();
        ASSERT_NE(editWidget, nullptr);
        // 定位到第二段段首：光标从末尾 ("CD|") 左移两次到达 "|CD"，并在该处模拟无拖动单击
        sendKey(editWidget, Qt::Key_Left);
        sendKey(editWidget, Qt::Key_Left);
        sendWidgetMouse(editWidget, QEvent::MouseButtonPress, QPointF(15.0, 25.0), Qt::LeftButton);
        sendWidgetMouse(editWidget, QEvent::MouseButtonRelease, QPointF(15.0, 25.0), Qt::NoButton);

        // 改为精准点击第二段段首：用克隆前几何位置近似点击（至少确保编辑框已走完 press/release 不拖动路径）
        // 重新点击编辑框第二段 'C' 左侧，确保确实命中第二段段首后再 Backspace 合并两段
        DmMTextLine* origLine1 = mt->paraAt(1)->lineAt(0);
        const QPointF pStart2 = charEdgeInWidget(mt, origLine1, origLine1->charAt(0), false);
        sendWidgetMouse(editWidget, QEvent::MouseButtonPress, pStart2, Qt::LeftButton);
        sendWidgetMouse(editWidget, QEvent::MouseButtonRelease, pStart2, Qt::NoButton);

        sendKey(editWidget, Qt::Key_Backspace);
        cmd->getContext()->emitUiUndo();
        cmd->getContext()->emitUiRedo();
        cmd->getContext()->emitUiUndo();

        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_FALSE(mbus.hasActiveCommand());
        EXPECT_EQ(plainTextOf(mt), QStringLiteral("AB\nCD"));
    }

    // 3. 单段文字单击不拖动 -> Backspace -> UI Undo 不崩溃（原 paraAt(-1) 空指针场景）
    {
        DmMText* mtSingle = makeMText(QStringLiteral("ABCD"));
        DrawMTextCommand* cmd = startEdit(mtSingle, DmVector(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        auto* editWidget = docView.findChild<MTextEditWidget*>();
        ASSERT_NE(editWidget, nullptr);
        DmMTextLine* origLine0 = mtSingle->paraAt(0)->lineAt(0);
        const QPointF pAfterD = charEdgeInWidget(mtSingle, origLine0, origLine0->charAt(3), true);
        sendWidgetMouse(editWidget, QEvent::MouseButtonPress, pAfterD, Qt::LeftButton);
        sendWidgetMouse(editWidget, QEvent::MouseButtonRelease, pAfterD, Qt::NoButton);
        sendKey(editWidget, Qt::Key_Backspace);
        cmd->getContext()->emitUiUndo();
        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_EQ(plainTextOf(mtSingle), QStringLiteral("ABCD"));
    }

    // 4. Delete 键删除换行与字符可撤销（不绕过 m_cmdManager 直接 delete 导致 Undo 悬空指针）
    {
        DmMText* mtDel = makeMText(QStringLiteral("AB\\PCD"));
        DrawMTextCommand* cmd = startEdit(mtDel, DmVector(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        auto* editWidget = docView.findChild<MTextEditWidget*>();
        ASSERT_NE(editWidget, nullptr);
        // 光标在 'D' 后，左移 3 次到达第一段末尾换行符前 ("AB|\nCD")
        sendKey(editWidget, Qt::Key_Left);
        sendKey(editWidget, Qt::Key_Left);
        sendKey(editWidget, Qt::Key_Left);
        sendKey(editWidget, Qt::Key_X, Qt::NoModifier, QStringLiteral("X"));
        sendKey(editWidget, Qt::Key_Delete);
        // 连续两次 Undo：先撤 Delete 换行，再撤输入 'X'
        sendKey(editWidget, Qt::Key_Z, Qt::ControlModifier);
        sendKey(editWidget, Qt::Key_Z, Qt::ControlModifier);
        // 再两次 Redo：恢复 'X' 与 Delete 换行
        sendKey(editWidget, Qt::Key_Y, Qt::ControlModifier);
        sendKey(editWidget, Qt::Key_Y, Qt::ControlModifier);
        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_EQ(plainTextOf(mtDel), QStringLiteral("ABXCD"));
    }

    // 5. 空中间段 "A\\P\\PB" 与末尾空段 "AB\\P" 的 Delete + Undo/Redo
    {
        DmMText* mtEmptyMid = makeMText(QStringLiteral("A\\P\\PB"));
        DrawMTextCommand* cmd = startEdit(mtEmptyMid, DmVector(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        auto* editWidget = docView.findChild<MTextEditWidget*>();
        ASSERT_NE(editWidget, nullptr);
        sendKey(editWidget, Qt::Key_Left);
        sendKey(editWidget, Qt::Key_Left);
        sendKey(editWidget, Qt::Key_Delete);
        sendKey(editWidget, Qt::Key_Z, Qt::ControlModifier);
        sendKey(editWidget, Qt::Key_Y, Qt::ControlModifier);
        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_EQ(plainTextOf(mtEmptyMid), QStringLiteral("A\nB"));
    }
    {
        DmMText* mtEmptyEnd = makeMText(QStringLiteral("AB"));
        DrawMTextCommand* cmd = startEdit(mtEmptyEnd, DmVector(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        auto* editWidget = docView.findChild<MTextEditWidget*>();
        ASSERT_NE(editWidget, nullptr);
        sendKey(editWidget, Qt::Key_Return);
        sendKey(editWidget, Qt::Key_Left);
        sendKey(editWidget, Qt::Key_Delete);
        sendKey(editWidget, Qt::Key_Z, Qt::ControlModifier);
        sendKey(editWidget, Qt::Key_Y, Qt::ControlModifier);
        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_EQ(plainTextOf(mtEmptyEnd), QStringLiteral("AB"));
    }

    // 6. 拖动选区后直接 Undo（removeSelectCover 清理）与跨段选区删除 -> 内部 Undo/Redo -> 提交 -> 文档级 Undo/Redo
    {
        DmMText* mtSel = makeMText(QStringLiteral("AB\\PCD"));
        mdoc.markSaved();
        DrawMTextCommand* cmd = startEdit(mtSel, DmVector(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        auto* editWidget = docView.findChild<MTextEditWidget*>();
        ASSERT_NE(editWidget, nullptr);
        DmMTextLine* origLine0 = mtSel->paraAt(0)->lineAt(0);
        DmMTextLine* origLine1 = mtSel->paraAt(1)->lineAt(0);
        const QPointF pB = charEdgeInWidget(mtSel, origLine0, origLine0->charAt(1), false);
        const QPointF pAfterC = charEdgeInWidget(mtSel, origLine1, origLine1->charAt(0), true);

        // 先输入一次产生可撤销记录，再拖选后直接触发 Undo
        sendKey(editWidget, Qt::Key_Z, Qt::NoModifier, QStringLiteral("Z"));
        sendWidgetMouse(editWidget, QEvent::MouseButtonPress, pB, Qt::LeftButton);
        sendWidgetMouse(editWidget, QEvent::MouseMove, pAfterC, Qt::LeftButton);
        sendWidgetMouse(editWidget, QEvent::MouseButtonRelease, pAfterC, Qt::NoButton);
        cmd->getContext()->emitUiUndo();

        // 再拖选跨换行范围 ("B\nC") 并删除 -> 内部 Undo -> 内部 Redo -> 提交
        sendWidgetMouse(editWidget, QEvent::MouseButtonPress, pB, Qt::LeftButton);
        sendWidgetMouse(editWidget, QEvent::MouseMove, pAfterC, Qt::LeftButton);
        sendWidgetMouse(editWidget, QEvent::MouseButtonRelease, pAfterC, Qt::NoButton);
        sendKey(editWidget, Qt::Key_Backspace);
        cmd->getContext()->emitUiUndo();
        cmd->getContext()->emitUiRedo();
        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_EQ(plainTextOf(mtSel), QStringLiteral("AD"));

        ASSERT_TRUE(mdoc.canUndo());
        mdoc.undo();
        EXPECT_EQ(plainTextOf(mtSel), QStringLiteral("AB\nCD"));
        ASSERT_TRUE(mdoc.canRedo());
        mdoc.redo();
        EXPECT_EQ(plainTextOf(mtSel), QStringLiteral("AD"));
    }
}

TEST_F(TextFixture, MTextEditor_无控件插入删除换行与UndoRedo及预览计数)
{
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);

    auto plainTextOf = [](const DmMText* mt)
    {
        QString out;
        for (const DmMTextParagraph* para : *mt)
        {
            for (const DmMTextLine* line : *para)
            {
                for (const DmChar* ch : *line)
                {
                    out.append(ch->isNewLine() ? QStringLiteral("\n") : ch->getName());
                }
            }
        }
        return out;
    };

    auto countItems = [&](GuiOverlayLayer layer, GuiOverlayKind kind, const QColor& color)
    {
        int count = 0;
        for (const GuiOverlayItem& item : view.toolOverlays)
        {
            if (item.layer == layer && item.kind == kind && item.color == color)
            {
                ++count;
            }
        }
        return count;
    };

    MTextData data(DmVector(0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                   LINE_HEIGHT_PER_CHAR_HEIGHT * 2.5, 100.0, QString(), style, 0.0);
    auto mtext = std::make_unique<DmMText>(nullptr, data);
    mtext->setDocument(&doc);
    MTextEditContext context;
    context.init(&doc);
    MTextEditor editor(mtext.get(), &view, &context);

    editor.setCornersForNew(DmVector(0.0, 0.0), DmVector(100.0, -40.0));
    EXPECT_EQ(countItems(GuiOverlayLayer::Underlay, GuiOverlayKind::FillRect, QColor(100, 100, 100, 80)), 1);
    EXPECT_EQ(countItems(GuiOverlayLayer::Overlay, GuiOverlayKind::Line, QColor(210, 210, 210, 200)), 4);
    EXPECT_EQ(countItems(GuiOverlayLayer::Overlay, GuiOverlayKind::Line, QColor(255, 255, 255, 255)), 1);
    EXPECT_TRUE(editor.isCursorVisible());

    // 光标闪烁只更新叠层，不触发预览模型重建
    const int previewBeforeBlink = view.specifyPreviewModifiedCount;
    const int overlayBeforeBlink = view.setToolOverlaysCount;
    editor.toggleCursorBlink();
    EXPECT_FALSE(editor.isCursorVisible());
    EXPECT_EQ(countItems(GuiOverlayLayer::Overlay, GuiOverlayKind::Line, QColor(255, 255, 255, 255)), 0);
    EXPECT_EQ(view.setToolOverlaysCount, overlayBeforeBlink + 1);
    EXPECT_EQ(view.specifyPreviewModifiedCount, previewBeforeBlink);
    editor.toggleCursorBlink();
    EXPECT_TRUE(editor.isCursorVisible());
    EXPECT_EQ(countItems(GuiOverlayLayer::Overlay, GuiOverlayKind::Line, QColor(255, 255, 255, 255)), 1);
    EXPECT_EQ(view.setToolOverlaysCount, overlayBeforeBlink + 2);
    EXPECT_EQ(view.specifyPreviewModifiedCount, previewBeforeBlink);

    auto sendKey = [&](int key, Qt::KeyboardModifiers mods = Qt::NoModifier, const QString& text = QString())
    {
        QKeyEvent e(QEvent::KeyPress, key, mods, text);
        EXPECT_TRUE(editor.handleKeyPress(&e));
        EXPECT_TRUE(e.isAccepted());
    };

    // 插入文本触发预览刷新；方向键移动零预览重建
    sendKey(Qt::Key_A, Qt::NoModifier, QStringLiteral("A"));
    sendKey(Qt::Key_B, Qt::NoModifier, QStringLiteral("B"));
    sendKey(Qt::Key_C, Qt::NoModifier, QStringLiteral("C"));
    sendKey(Qt::Key_D, Qt::NoModifier, QStringLiteral("D"));
    EXPECT_EQ(plainTextOf(mtext.get()), QStringLiteral("ABCD"));
    EXPECT_GT(view.specifyPreviewModifiedCount, previewBeforeBlink);

    const int previewBeforeMove = view.specifyPreviewModifiedCount;
    sendKey(Qt::Key_Left);
    sendKey(Qt::Key_Left);
    EXPECT_EQ(view.specifyPreviewModifiedCount, previewBeforeMove);

    // 拆段、合并与 Delete 往返
    sendKey(Qt::Key_Return);
    EXPECT_EQ(plainTextOf(mtext.get()), QStringLiteral("AB\nCD"));
    sendKey(Qt::Key_Backspace);
    EXPECT_EQ(plainTextOf(mtext.get()), QStringLiteral("ABCD"));
    sendKey(Qt::Key_Delete);
    EXPECT_EQ(plainTextOf(mtext.get()), QStringLiteral("ABD"));

    // 连续 Undo / Redo 同步恢复内容
    sendKey(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(plainTextOf(mtext.get()), QStringLiteral("ABCD"));
    sendKey(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(plainTextOf(mtext.get()), QStringLiteral("AB\nCD"));
    sendKey(Qt::Key_Y, Qt::ControlModifier);
    EXPECT_EQ(plainTextOf(mtext.get()), QStringLiteral("ABCD"));
    sendKey(Qt::Key_Y, Qt::ControlModifier);
    EXPECT_EQ(plainTextOf(mtext.get()), QStringLiteral("ABD"));

    const int clearBeforeDetach = view.clearToolOverlaysCount;
    editor.detach();
    EXPECT_TRUE(view.toolOverlays.empty());
    EXPECT_EQ(view.clearToolOverlaysCount, clearBeforeDetach + 1);
}

TEST_F(TextFixture, MTextEditor_跨段选区叠层零宽清除与格式修改不触发拖选预览重建)
{
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);

    MTextData data(DmVector(0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                   LINE_HEIGHT_PER_CHAR_HEIGHT * 2.5, 100.0, QStringLiteral("AB\\PCD"), style, 0.0);
    auto mtext = std::make_unique<DmMText>(nullptr, data);
    mtext->setDocument(&doc);
    mtext->update();
    ASSERT_EQ(mtext->size(), 2);

    MTextEditContext context;
    context.init(&doc);
    MTextEditor editor(mtext.get(), &view, &context);
    editor.setCornersForModify(DmVector(0.0, 0.0), DmVector(100.0, -40.0), DmVector(false));

    auto charPoint = [](const DmMTextLine* line, const DmChar* ch, bool afterChar)
    {
        const double x = afterChar ? (ch->getPosition().x + ch->getWidth() + ch->getNominalHeight() * 0.2)
                                   : (ch->getPosition().x - ch->getNominalHeight() * 0.1);
        const double y = line->getLeftTop().y - line->getHeightWithSpace() * 0.5;
        return DmVector(x, y);
    };

    auto countSelectionRects = [&]()
    {
        int count = 0;
        for (const GuiOverlayItem& item : view.toolOverlays)
        {
            if (item.layer == GuiOverlayLayer::Overlay && item.kind == GuiOverlayKind::FillRect
                && item.color == QColor(121, 144, 169, 100))
            {
                ++count;
            }
        }
        return count;
    };

    auto countCursorLines = [&]()
    {
        int count = 0;
        for (const GuiOverlayItem& item : view.toolOverlays)
        {
            if (item.layer == GuiOverlayLayer::Overlay && item.kind == GuiOverlayKind::Line
                && item.color == QColor(255, 255, 255, 255))
            {
                ++count;
            }
        }
        return count;
    };

    DmMTextLine* line0 = mtext->paraAt(0)->lineAt(0);
    DmMTextLine* line1 = mtext->paraAt(1)->lineAt(0);
    ASSERT_NE(line0, nullptr);
    ASSERT_NE(line1, nullptr);
    const DmVector pBeforeB = charPoint(line0, line0->charAt(1), false);
    const DmVector pAfterC = charPoint(line1, line1->charAt(0), true);

    // 1. 跨段拖选 "B\nC"：零预览重建，2 个半透明遮罩矩形，隐藏闪烁光标
    const int previewBeforeSelect = view.specifyPreviewModifiedCount;
    ASSERT_TRUE(editor.handleMousePress(pBeforeB, Qt::LeftButton));
    ASSERT_TRUE(editor.handleMouseMove(pAfterC));
    EXPECT_TRUE(editor.hasSelectedChar());
    EXPECT_EQ(editor.selectionRects().size(), 2u);
    EXPECT_EQ(countSelectionRects(), 2);
    EXPECT_EQ(countCursorLines(), 0);
    EXPECT_EQ(view.specifyPreviewModifiedCount, previewBeforeSelect);

    // 2. 拖动退回起点形成零宽选区：遮罩立即清零且递增叠层更新计数，仍零预览重建
    const int overlayBeforeCollapse = view.setToolOverlaysCount;
    ASSERT_TRUE(editor.handleMouseMove(pBeforeB));
    EXPECT_FALSE(editor.hasSelectedChar());
    EXPECT_EQ(countSelectionRects(), 0);
    EXPECT_GT(view.setToolOverlaysCount, overlayBeforeCollapse);
    EXPECT_EQ(view.specifyPreviewModifiedCount, previewBeforeSelect);
    ASSERT_TRUE(editor.handleMouseRelease(pBeforeB, Qt::LeftButton));
    EXPECT_EQ(view.specifyPreviewModifiedCount, previewBeforeSelect);

    // 3. 重新选中 "B\nC" 并修改颜色与下划线：仅目标字符变化，且支持 Undo/Redo
    ASSERT_TRUE(editor.handleMousePress(pBeforeB, Qt::LeftButton));
    ASSERT_TRUE(editor.handleMouseMove(pAfterC));
    ASSERT_TRUE(editor.handleMouseRelease(pAfterC, Qt::LeftButton));
    ASSERT_TRUE(editor.hasSelectedChar());

    const int previewBeforeFmt = view.specifyPreviewModifiedCount;
    const DmColor red(255, 0, 0);
    context.setCurColor(red);
    context.emitUiColorChanged();
    context.setHasUnderline(true);
    context.emitUiUnderlineChanged();
    EXPECT_GT(view.specifyPreviewModifiedCount, previewBeforeFmt);

    DmChar* chA = mtext->paraAt(0)->lineAt(0)->charAt(0);
    DmChar* chB = mtext->paraAt(0)->lineAt(0)->charAt(1);
    DmChar* chC = mtext->paraAt(1)->lineAt(0)->charAt(0);
    DmChar* chD = mtext->paraAt(1)->lineAt(0)->charAt(1);
    EXPECT_NE(chA->getPen(false).getColor(), red);
    EXPECT_EQ(chB->getPen(false).getColor(), red);
    EXPECT_EQ(chC->getPen(false).getColor(), red);
    EXPECT_NE(chD->getPen(false).getColor(), red);
    EXPECT_FALSE(chA->hasUnderline());
    EXPECT_TRUE(chB->hasUnderline());
    EXPECT_TRUE(chC->hasUnderline());
    EXPECT_FALSE(chD->hasUnderline());

    context.emitUiUndo();
    EXPECT_FALSE(chB->hasUnderline());
    context.emitUiUndo();
    EXPECT_NE(chB->getPen(false).getColor(), red);
    context.emitUiRedo();
    EXPECT_EQ(chB->getPen(false).getColor(), red);
    context.emitUiRedo();
    EXPECT_TRUE(chB->hasUnderline());

    // 4. 格式刷态按 Esc 只退出格式刷，不弹保存框
    int escCount = 0;
    bool lastSave = false;
    QObject::connect(&context, &MTextEditContext::escPressed, [&](bool save)
    {
        ++escCount;
        lastSave = save;
    });

    context.setIsMatching(true);
    context.emitUiMatching();
    EXPECT_TRUE(editor.isMatching());
    {
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        EXPECT_TRUE(editor.handleKeyPress(&esc));
    }
    EXPECT_FALSE(editor.isMatching());
    EXPECT_EQ(escCount, 0);
    EXPECT_TRUE(dialogs.shown.empty());

    // 5. 非格式刷态按 Esc：Cancel / Yes / No 三个分支
    dialogs.result = QMessageBox::Cancel;
    {
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        EXPECT_TRUE(editor.handleKeyPress(&esc));
    }
    EXPECT_EQ(escCount, 0);

    dialogs.result = QMessageBox::Yes;
    {
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        EXPECT_TRUE(editor.handleKeyPress(&esc));
    }
    EXPECT_EQ(escCount, 1);
    EXPECT_TRUE(lastSave);

    dialogs.result = QMessageBox::No;
    {
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        EXPECT_TRUE(editor.handleKeyPress(&esc));
    }
    EXPECT_EQ(escCount, 2);
    EXPECT_FALSE(lastSave);
}

TEST_F(TextFixture, MTextEditor_边缘命中拖拽缩放与UndoRedo及IME输入与光标矩形)
{
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);

    view.factor = DmVector(0.5, 0.5);
    MTextData data(DmVector(0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                   LINE_HEIGHT_PER_CHAR_HEIGHT * 2.5, 40.0, QString(), style, 0.0);
    auto mtext = std::make_unique<DmMText>(nullptr, data);
    mtext->setDocument(&doc);
    MTextEditContext context;
    context.init(&doc);
    MTextEditor editor(mtext.get(), &view, &context);
    editor.setCornersForNew(DmVector(0.0, 0.0), DmVector(40.0, -20.0));

    // 1. 边缘命中（10 逻辑像素 * 0.5 = 5 世界单位）与悬停光标
    EXPECT_EQ(editor.hitTestPosition(DmVector(15.0, -10.0)), MTextEditor::Position::Inside);
    EXPECT_TRUE(editor.handleMouseMove(DmVector(15.0, -10.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::IBeamCursor);

    EXPECT_EQ(editor.hitTestPosition(DmVector(42.0, -10.0)), MTextEditor::Position::Right);
    EXPECT_TRUE(editor.handleMouseMove(DmVector(42.0, -10.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::SizeHorCursor);

    EXPECT_EQ(editor.hitTestPosition(DmVector(20.0, -22.0)), MTextEditor::Position::Bottom);
    EXPECT_TRUE(editor.handleMouseMove(DmVector(20.0, -22.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::SizeVerCursor);

    EXPECT_EQ(editor.hitTestPosition(DmVector(42.0, -22.0)), MTextEditor::Position::BottomRight);
    EXPECT_TRUE(editor.handleMouseMove(DmVector(42.0, -22.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::SizeFDiagCursor);

    EXPECT_EQ(editor.hitTestPosition(DmVector(80.0, -80.0)), MTextEditor::Position::Outside);
    EXPECT_FALSE(editor.handleMouseMove(DmVector(80.0, -80.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::ArrowCursor);
    EXPECT_FALSE(editor.handleMousePress(DmVector(80.0, -80.0), Qt::LeftButton));

    // 2. 拖拽右下角缩放编辑框及 Undo/Redo
    const int previewBeforeResize = view.specifyPreviewModifiedCount;
    ASSERT_TRUE(editor.handleMousePress(DmVector(40.0, -20.0), Qt::LeftButton));
    ASSERT_TRUE(editor.handleMouseMove(DmVector(60.0, -35.0)));
    ASSERT_TRUE(editor.handleMouseRelease(DmVector(60.0, -35.0), Qt::LeftButton));
    EXPECT_NEAR(editor.getRightBottom().x, 60.0, 1e-6);
    EXPECT_NEAR(editor.getRightBottom().y, -35.0, 1e-6);
    EXPECT_NEAR(mtext->getWidth(), 60.0, 1e-6);
    EXPECT_NEAR(mtext->getHeight(), 35.0, 1e-6);
    EXPECT_GT(view.specifyPreviewModifiedCount, previewBeforeResize);

    context.emitUiUndo();
    EXPECT_NEAR(editor.getRightBottom().x, 40.0, 1e-6);
    EXPECT_NEAR(editor.getRightBottom().y, -20.0, 1e-6);
    EXPECT_NEAR(mtext->getWidth(), 40.0, 1e-6);
    EXPECT_NEAR(mtext->getHeight(), 20.0, 1e-6);

    context.emitUiRedo();
    EXPECT_NEAR(editor.getRightBottom().x, 60.0, 1e-6);
    EXPECT_NEAR(editor.getRightBottom().y, -35.0, 1e-6);

    // 3. 矮编辑框连续换行触发自动增高，Undo 恢复原高度
    editor.detach();
    auto shortText = std::make_unique<DmMText>(nullptr, data);
    shortText->setDocument(&doc);
    MTextEditContext shortCtx;
    shortCtx.init(&doc);
    MTextEditor shortEditor(shortText.get(), &view, &shortCtx);
    shortEditor.setCornersForNew(DmVector(0.0, 0.0), DmVector(40.0, -3.0));
    const double initialBottom = shortEditor.getRightBottom().y;
    for (int i = 0; i < 4; ++i)
    {
        QKeyEvent ret(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        ASSERT_TRUE(shortEditor.handleKeyPress(&ret));
    }
    EXPECT_LT(shortEditor.getRightBottom().y, initialBottom);
    const double expandedBottom = shortEditor.getRightBottom().y;
    shortCtx.emitUiUndo();
    EXPECT_GT(shortEditor.getRightBottom().y, expandedBottom);

    // 4. IME 提交与光标矩形查询
    EXPECT_TRUE(shortEditor.handleInputMethodQuery(Qt::ImEnabled).toBool());
    QInputMethodEvent imeEvent;
    imeEvent.setCommitString(QStringLiteral("测试"));
    EXPECT_TRUE(shortEditor.handleInputMethodEvent(&imeEvent));
    EXPECT_TRUE(imeEvent.isAccepted());
    shortText->updateContent();
    EXPECT_TRUE(shortText->getContent().contains(QStringLiteral("测试")));

    const QVariant cursorRectVar = shortEditor.handleInputMethodQuery(Qt::ImCursorRectangle);
    ASSERT_TRUE(cursorRectVar.isValid());
    const QRect cursorRect = cursorRectVar.toRect();
    EXPECT_GE(cursorRect.height(), 1);
    const DmVector guiPos = view.toGui(shortEditor.getCursorPos());
    EXPECT_NEAR(cursorRect.x(), guiPos.x, 1.5);

    shortCtx.emitUiUndo();
    shortText->updateContent();
    EXPECT_FALSE(shortText->getContent().contains(QStringLiteral("测试")));
}
