/// @file test_text_extension.cpp
/// @brief 文字扩展（业务工具化第三步第⑦批）与它用到的内核机制的单元测试
///
/// 覆盖：注册的命令类型、打断方式与别名、多行文字的双击编辑登记（Shutdown 后随命令注销）、
/// 原内置 ID 不再存在、按钮挂进宿主占位的"绘图/文字"面板；单行文字取消对话框
/// 时启动失败；多行文字拉编辑框的提示与预览（阶段 4 起直接在主画布 via MTextEditor
/// 进入就地编辑，假视图同样支持）；属性面板不可打断、单击取消选中并结束；选择层双击实体
/// 按登记的编辑命令经视图启动，没有登记时弹出属性对话框。

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include <QCoreApplication>
#include <QEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMouseEvent>

#include "DmText.h"
#include "DmLine.h"
#include "DmMText.h"
#include "DmMTextParser.h"
#include "DmTextLayout.h"
#include "DmTextStyleTable.h"
#include "DrawMTextCommand.h"
#include "ExtensionManager.h"
#include "GuiDocumentView.h"
#include "GuiPreviewWidget.h"
#include "HiddenSet.h"
#include "IDmFont.h"
#include "LineData.h"
#include "ModifyMTextCommand.h"
#include "MTextData.h"
#include "MTextEditCmd.h"
#include "MTextEditContext.h"
#include "MTextEditDocument.h"
#include "MTextEditor.h"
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
    std::optional<GePoint3d> point;
};

/// @brief 判断画布控件下是否存在任何 GuiPreviewWidget 子控件（GuiPreviewWidget 无 Q_OBJECT）
bool hasPreviewWidgetChild(const QWidget& root)
{
    for (QWidget* w : root.findChildren<QWidget*>())
    {
        if (dynamic_cast<GuiPreviewWidget*>(w) != nullptr)
        {
            return true;
        }
    }
    return false;
}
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
    EXPECT_EQ(CommandRegistry::instance().entityEditor(DmMText::getClassTypeId()), QStringLiteral("ext.text.edit_mtext"));
    ExtensionManager::instance().Shutdown();
    EXPECT_TRUE(CommandRegistry::instance().entityEditor(DmMText::getClassTypeId()).isEmpty());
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
    EXPECT_EQ(registry.propertyEditor(DmText::getClassTypeId()), QStringLiteral("ext.text.properties"));
    EXPECT_EQ(registry.kind(QStringLiteral("ext.text.properties")), CommandKind::Instant);
    EXPECT_EQ(registry.propertyEditor(DmMText::getClassTypeId()), QStringLiteral("ext.text.modify_mtext"));

    // 不是单行文字时什么也不做（属性定义也是 DmText，归块扩展）
    auto* line = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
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

    // 假视图同样通过 MTextEditor 进入主画布就地编辑
    typeCoordinate(20, -10);
    EXPECT_TRUE(bus.hasActiveCommand());
    EXPECT_EQ(previewCount(), 0);
    EXPECT_NE(view.borrowedPreviewEntity, nullptr);
    EXPECT_TRUE(view.isTextInputActive());
    EXPECT_GT(view.focusViewCount, 0);
    EXPECT_FALSE(view.toolOverlays.empty());
    ASSERT_NE(mtext->editor(), nullptr);

    // 经工具栈输入文本后按 Esc 选择放弃，验证会话态对称清空且文档未被写入
    {
        QKeyEvent keyA(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("A"));
        dispatch([&] { return control.keyPressEvent(&keyA); });
        EXPECT_TRUE(keyA.isAccepted());
    }
    dialogs.result = QMessageBox::No;
    {
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        dispatch([&] { return control.keyPressEvent(&esc); });
    }
    for (int i = 0; i < 5 && bus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(view.borrowedPreviewEntity, nullptr);
    EXPECT_FALSE(view.isTextInputActive());
    EXPECT_TRUE(view.toolOverlays.empty());
    EXPECT_EQ(doc.activeSpace()->count(), 0);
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
    auto line = std::make_unique<DmLine>(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(1, 0, 0)));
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
    extensionHost.events.publish(SelectionChangedEvent{
        .document = nullptr,
        .selection = nullptr,
        .reason = SelectionChangeReason::UserIdle,
        .sourceView = nullptr,
        .sourceHost = nullptr,
    });
    // 没有命令宿主时不启动属性面板
    extensionHost.events.publish(SelectionChangedEvent{
        .document = &doc,
        .selection = &selection,
        .reason = SelectionChangeReason::UserIdle,
        .sourceView = &view,
        .sourceHost = nullptr,
    });
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(SelectEditorFixture, 选择层双击优先启动编辑命令没有时运行属性编辑命令)
{
    auto* line = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
    line->calculateBorders();
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));

    std::vector<StartRecord> started;
    selectTool.setCommandStarter([&started](const QString& id, DmEntity* entity, const GePoint3d& point)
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
        CommandRegistry::instance().registerPropertyEditor(DmLine::getClassTypeId(), QStringLiteral("test.text.line_properties")));
    selection.remove(line);
    doubleClick(5, 0);
    EXPECT_TRUE(started.empty());
    ASSERT_EQ(properties.size(), 1u);
    EXPECT_EQ(properties.front().entity, line);
    EXPECT_EQ(properties.front().point, GePoint3d(5, 0));

    // 再登记了编辑命令：优先经视图启动它，带上双击的实体与位置
    ASSERT_TRUE(CommandRegistry::instance().registerExclusiveCommand(
        QStringLiteral("test.text.line_editor"),
        [](const CommandContext&) -> std::unique_ptr<IExclusiveCommand> { return nullptr; }));
    ASSERT_TRUE(CommandRegistry::instance().registerEntityEditor(DmLine::getClassTypeId(), QStringLiteral("test.text.line_editor")));
    selection.remove(line);
    doubleClick(5, 0);
    ASSERT_EQ(started.size(), 1u);
    EXPECT_EQ(started.front().commandId, QStringLiteral("test.text.line_editor"));
    EXPECT_EQ(started.front().entity, line);
    EXPECT_EQ(started.front().point, GePoint3d(5, 0));
    EXPECT_EQ(properties.size(), 1u);

    CommandRegistry::instance().unregisterCommand(QStringLiteral("test.text.line_editor"));
    CommandRegistry::instance().unregisterCommand(QStringLiteral("test.text.line_properties"));
    EXPECT_TRUE(CommandRegistry::instance().entityEditor(DmLine::getClassTypeId()).isEmpty());
    EXPECT_TRUE(CommandRegistry::instance().propertyEditor(DmLine::getClassTypeId()).isEmpty());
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
    MTextData data(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 20.0,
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
            CommandContext{&mdoc, &docView, &mselection, mtext, GePoint3d(1.0, -1.0)});
        EXPECT_NE(cmd, nullptr);
        if (!cmd || !mbus.start(std::move(cmd)))
        {
            return nullptr;
        }
        return dynamic_cast<DrawMTextCommand*>(mbus.activeCommand());
    };

    // 1. 进入就地编辑并取消：原文字进入 HiddenSet 但 visible 仍为 true，无活动事务，无子预览控件，取消后零脏零历史
    DrawMTextCommand* cmd = startEdit();
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->getContext(), nullptr);
    EXPECT_TRUE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_TRUE(docView.isTextInputActive());
    EXPECT_TRUE(docView.hasBorrowedPreview());
    EXPECT_TRUE(docView.hasToolOverlays());
    EXPECT_FALSE(hasPreviewWidgetChild(docView));
    EXPECT_FALSE(mdoc.undoManager().hasActiveTransaction());
    EXPECT_FALSE(mdoc.isModified());

    cmd->getContext()->emitEscPressed(false);
    for (int i = 0; i < 5 && mbus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(mhost.hidden()->isHidden(*mtext));
    EXPECT_FALSE(docView.isTextInputActive());
    EXPECT_FALSE(docView.hasBorrowedPreview());
    EXPECT_FALSE(docView.hasToolOverlays());
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_FALSE(mdoc.isModified());
    EXPECT_FALSE(mdoc.canUndo());

    // 2. 再次进入就地编辑并确认提交：生成单条 Modify MText 短事务，Undo/Redo 往返正常
    cmd = startEdit();
    ASSERT_NE(cmd, nullptr);
    EXPECT_TRUE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_TRUE(docView.isTextInputActive());
    EXPECT_TRUE(docView.hasBorrowedPreview());
    EXPECT_TRUE(docView.hasToolOverlays());
    EXPECT_FALSE(hasPreviewWidgetChild(docView));
    EXPECT_FALSE(mdoc.undoManager().hasActiveTransaction());

    cmd->commitAndFinish();
    for (int i = 0; i < 5 && mbus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(mhost.hidden()->isHidden(*mtext));
    EXPECT_FALSE(docView.isTextInputActive());
    EXPECT_FALSE(docView.hasBorrowedPreview());
    EXPECT_FALSE(docView.hasToolOverlays());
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
        void updateCoordinateWidget(const GePoint3d&, const GeVector3d&, bool = false) override { ++coordUpdates; }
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
        mcontrol.coordinateEvent(GePoint3d(0.0, 0.0));
        mcontrol.coordinateEvent(GePoint3d(20.0, -10.0));
    }
    EXPECT_TRUE(mbus.hasActiveCommand());
    EXPECT_EQ(docView.cursor().shape(), Qt::ArrowCursor);
    EXPECT_TRUE(docView.isTextInputActive());
    EXPECT_TRUE(docView.hasBorrowedPreview());
    EXPECT_TRUE(docView.hasToolOverlays());
    EXPECT_FALSE(hasPreviewWidgetChild(docView));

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
    EXPECT_FALSE(docView.isTextInputActive());
    EXPECT_FALSE(docView.hasBorrowedPreview());
    EXPECT_FALSE(docView.hasToolOverlays());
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
    mselect.setCommandStarter([&](const QString& commandId, DmEntity* entity, const GePoint3d& point)
    {
        CommandContext ctx{&mdoc, &docView, &mselection, entity, point};
        ctx.host = &mhost;
        std::unique_ptr<IExclusiveCommand> command = CommandRegistry::instance().createCommand(commandId, ctx);
        return command && mbus.start(std::move(command));
    });
    QObject::connect(&mselection, &SelectionSet::changed, &docView, [&](SelectionChangeReason reason)
    {
        extensionHost.events.publish(SelectionChangedEvent{
            .document = &mdoc,
            .selection = &mselection,
            .reason = reason,
            .sourceView = &docView,
            .sourceHost = &mhost,
        });
    });

    DmTextStyle* style = mdoc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);
    MTextData data(GePoint3d(0.0, 0.0, 0.0), 5.0, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 50.0,
                   QStringLiteral("Hello"), style, 0.0);
    auto* mtext = new DmMText(nullptr, data);
    mtext->setDocument(&mdoc);
    mtext->update();
    ASSERT_TRUE(mdoc.modelSpace()->add_direct(mtext));

    const GePoint3d center = mtext->getMin() + (mtext->getMax() - mtext->getMin()) * 0.5;
    docView.setView(center, 0.2);
    const GePoint3d guiCenter = docView.toGui(center);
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
    EXPECT_TRUE(docView.isTextInputActive());
    EXPECT_TRUE(docView.hasBorrowedPreview());
    EXPECT_TRUE(docView.hasToolOverlays());
    EXPECT_FALSE(hasPreviewWidgetChild(docView));

    active->getContext()->emitEscPressed(false);
    for (int i = 0; i < 10 && mbus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(docView.isTextInputActive());
    EXPECT_FALSE(docView.hasBorrowedPreview());
    EXPECT_FALSE(docView.hasToolOverlays());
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
        MTextData data(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 100.0,
                       content, style, 0.0);
        auto* mtext = new DmMText(nullptr, data);
        mtext->setDocument(&mdoc);
        mtext->update();
        EXPECT_TRUE(mdoc.modelSpace()->add_direct(mtext));
        return mtext;
    };

    auto startEdit = [&](DmMText* mtext, const GePoint3d& clickPt) -> DrawMTextCommand*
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

    auto sendKey = [&](int key, Qt::KeyboardModifiers mods = Qt::NoModifier,
                       const QString& text = QString())
    {
        QKeyEvent e(QEvent::KeyPress, key, mods, text);
        ExclusiveCommandBus::DispatchScope scope(&mbus);
        mcontrol.keyPressEvent(&e);
    };

    // 1. MTextEditDocument 命中测试：在无尾换行符的行外定位落在段尾
    DmMText* mtext = makeMText(QStringLiteral("ABCD"));
    ASSERT_EQ(mtext->layout().lines().size(), 1u);
    {
        MTextEditDocument editDoc;
        editDoc.loadFromMText(*mtext);
        editDoc.relayout(*mtext->getDataConstPtr(), mtext->getStyle(), doc.getLineTypeTable()->continuousId());
        const MTextPos hit = editDoc.hitTest(GePoint3d(1000.0, 100.0, 0.0));
        EXPECT_EQ(hit.para, 0);
        EXPECT_EQ(hit.offset, 4);
    }

    // 2. 光标移至段落中间（AB|CD）按回车拆分并提交，冲刷 DeferredDelete 无双重释放崩溃
    auto plainTextOf = [](const DmMText* mt)
    {
        return DmMTextParser::parse(mt->getContent()).plainText();
    };

    DrawMTextCommand* cmd = startEdit(mtext, GePoint3d(1000.0, -1000.0));
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->editor(), nullptr);
    EXPECT_FALSE(hasPreviewWidgetChild(docView));
    sendKey(Qt::Key_Left);
    sendKey(Qt::Key_Left);
    sendKey(Qt::Key_Return);
    cmd->commitAndFinish();
    flushDeferred();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(docView.hasBorrowedPreview());
    EXPECT_FALSE(docView.isTextInputActive());
    EXPECT_EQ(mtext->layout().lines().size(), 2u);
    EXPECT_TRUE(mtext->getContent().contains(QStringLiteral("\\P")));
    EXPECT_EQ(plainTextOf(mtext), QStringLiteral("AB\nCD"));

    // 3. 中间回车 -> 内部 Undo -> 内部 Redo -> 内部 Undo -> 输入 X 覆盖 Redo -> 提交并冲刷 DeferredDelete
    DmMText* mtextUndo = makeMText(QStringLiteral("ABCD"));
    cmd = startEdit(mtextUndo, GePoint3d(1000.0, -1000.0));
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->editor(), nullptr);
    sendKey(Qt::Key_Left);
    sendKey(Qt::Key_Left);
    sendKey(Qt::Key_Return);
    sendKey(Qt::Key_Z, Qt::ControlModifier);
    sendKey(Qt::Key_Y, Qt::ControlModifier);
    sendKey(Qt::Key_Z, Qt::ControlModifier);
    sendKey(Qt::Key_X, Qt::NoModifier, QStringLiteral("X"));
    cmd->commitAndFinish();
    flushDeferred();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(docView.hasBorrowedPreview());
    EXPECT_FALSE(docView.isTextInputActive());
    EXPECT_TRUE(mtextUndo->getContent().contains(QStringLiteral("X")));
    EXPECT_FALSE(mtextUndo->getContent().contains(QStringLiteral("\\P")));

    // 4. 第二段段首按 Backspace 合并回第一段并提交，冲刷 DeferredDelete 无双重释放
    cmd = startEdit(mtext, GePoint3d(1000.0, -1000.0));
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->editor(), nullptr);
    sendKey(Qt::Key_Left);
    sendKey(Qt::Key_Left);
    sendKey(Qt::Key_Backspace);
    cmd->commitAndFinish();
    flushDeferred();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_EQ(mtext->layout().lines().size(), 1u);
    EXPECT_FALSE(mtext->getContent().contains(QStringLiteral("\\P")));
    EXPECT_EQ(plainTextOf(mtext), QStringLiteral("ABCD"));

    // 5. 直接验证 MTextEdit_ReplaceRangeCmd 同段含换行删除与跨段删除的 Undo/Redo/clear 无双重释放
    auto makeEmptyFrag = [](DmMTextParagraphAlign align)
    {
        MTextDocFragment frag;
        MTextEditParagraph p;
        p.align = align;
        frag.paragraphs.push_back(std::move(p));
        return frag;
    };
    {
        MTextEditDocument d1;
        d1.loadFromContent(QStringLiteral("AB\\PCD"), style, 2.5);
        MTextEdit_ReplaceRangeCmd rmSame(&d1, nullptr, MTextPos{0, 1}, MTextPos{1, 0},
                                         makeEmptyFrag(d1.paragraphAlign(0))); // 删除 'B' 与 '\n'
        rmSame.execute();
        EXPECT_EQ(d1.plainText(), QStringLiteral("ACD"));
        rmSame.undo();
        EXPECT_EQ(d1.plainText(), QStringLiteral("AB\nCD"));
        rmSame.redo();
        EXPECT_EQ(d1.plainText(), QStringLiteral("ACD"));
        rmSame.clear();
    }
    {
        MTextEditDocument d2;
        d2.loadFromContent(QStringLiteral("AB\\PXY\\PCD"), style, 2.5);
        MTextEdit_ReplaceRangeCmd rmCross(&d2, nullptr, MTextPos{0, 1}, MTextPos{2, 1},
                                          makeEmptyFrag(d2.paragraphAlign(0))); // 删除 "B\nXY\nC"
        rmCross.execute();
        EXPECT_EQ(d2.plainText(), QStringLiteral("AD"));
        rmCross.undo();
        EXPECT_EQ(d2.plainText(), QStringLiteral("AB\nXY\nCD"));
        rmCross.redo();
        EXPECT_EQ(d2.plainText(), QStringLiteral("AD"));
        rmCross.clear();
    }
    {
        // undo 后清 Redo（!m_isExecuted 分支）也应安全无双重释放/泄漏
        MTextEditDocument d3;
        d3.loadFromContent(QStringLiteral("AB\\PXY\\PCD"), style, 2.5);
        MTextEdit_ReplaceRangeCmd rmUndoClear(&d3, nullptr, MTextPos{0, 1}, MTextPos{2, 1},
                                              makeEmptyFrag(d3.paragraphAlign(0)));
        rmUndoClear.execute();
        rmUndoClear.undo();
        EXPECT_EQ(d3.plainText(), QStringLiteral("AB\nXY\nCD"));
        rmUndoClear.clear();
    }
}

TEST_F(TextFixture, 多行文字单击编辑删换行后Undo不崩溃及Delete可撤销与选区边界加固)
{
    DmDocument mdoc;
    SelectionSet mselection{mdoc};
    GuiDocumentView docView(nullptr, Qt::WindowFlags(), &mdoc);
    docView.resize(800, 600);
    docView.setView(GePoint3d(50.0, -25.0, 0.0), 0.2);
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
        MTextData data(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 100.0,
                       content, style, 0.0);
        auto* mtext = new DmMText(nullptr, data);
        mtext->setDocument(&mdoc);
        mtext->update();
        EXPECT_TRUE(mdoc.modelSpace()->add_direct(mtext));
        return mtext;
    };

    auto plainTextOf = [](const DmMText* mt)
    {
        return DmMTextParser::parse(mt->getContent()).plainText();
    };

    auto startEdit = [&](DmMText* mtext, const GePoint3d& clickPt) -> DrawMTextCommand*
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

    auto sendKey = [&](int key, Qt::KeyboardModifiers mods = Qt::NoModifier,
                       const QString& text = QString())
    {
        QKeyEvent e(QEvent::KeyPress, key, mods, text);
        ExclusiveCommandBus::DispatchScope scope(&mbus);
        mcontrol.keyPressEvent(&e);
    };

    auto sendCanvasMouse = [&](QEvent::Type type, const GePoint3d& worldPos,
                               Qt::MouseButtons buttons = Qt::NoButton)
    {
        const GePoint3d guiPt = docView.toGui(GePoint3d(worldPos.x, worldPos.y, worldPos.z));
        const QPointF pos(guiPt.x, guiPt.y);
        const Qt::MouseButton btn = (type == QEvent::MouseMove) ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent e(type, pos, docView.mapToGlobal(pos.toPoint()), btn, buttons, Qt::NoModifier);
        ExclusiveCommandBus::DispatchScope scope(&mbus);
        switch (type)
        {
        case QEvent::MouseButtonPress:
            mcontrol.mousePressEvent(&e);
            break;
        case QEvent::MouseMove:
            mcontrol.mouseMoveEvent(&e);
            break;
        case QEvent::MouseButtonRelease:
            mcontrol.mouseReleaseEvent(&e);
            break;
        default:
            break;
        }
    };

    auto charEdgeWorld = [](const DmMText* mt, std::size_t lineIdx, std::size_t colIdx, bool afterChar)
    {
        const DmTextLayout& layout = mt->layout();
        const DmLayoutLine& line = layout.lines().at(lineIdx);
        const DmLayoutGlyph& g = layout.glyphs().at(line.firstGlyph + colIdx);
        const GePoint3d pos = mt->getPosition();
        const double worldX = pos.x + g.baselinePos.x + (afterChar ? (g.advance + 0.05) : -0.05);
        const double worldY = pos.y + line.topY - line.lineHeight * 0.5;
        return GePoint3d(worldX, worldY);
    };

    // 1. 直接验证 MTextEditDocument 选区边界与 selectionRects / charCountBetween 防护
    {
        DmMText* mt = makeMText(QStringLiteral("AB\\PCD"));
        ASSERT_EQ(mt->layout().lines().size(), 2u);
        MTextEditDocument editDoc;
        editDoc.loadFromMText(*mt);
        editDoc.relayout(*mt->getDataConstPtr(), mt->getStyle(), mdoc.getLineTypeTable()->continuousId());

        // 零宽选区返回空
        EXPECT_TRUE(editDoc.selectionRects(MTextPos{1, 0}, MTextPos{1, 0}).empty());
        // 反向选区（从 'D' 前到 'C' 前）返回非空遮罩
        EXPECT_EQ(editDoc.selectionRects(MTextPos{1, 1}, MTextPos{1, 0}).size(), 1u);
        // 跨段越界坐标自动夹紧，不崩溃
        EXPECT_GT(editDoc.charCountBetween(MTextPos{0, 0}, MTextPos{99, 99}), 0);
        EXPECT_FALSE(editDoc.selectionRects(MTextPos{0, 0}, MTextPos{99, 99}).empty());

        // 末尾空段落选区遮罩非空且 charCountBetween 为正
        MTextEditDocument trailDoc;
        trailDoc.loadFromContent(QStringLiteral("AB\\P"), style, 2.5);
        trailDoc.relayout(*mt->getDataConstPtr(), mt->getStyle(), mdoc.getLineTypeTable()->continuousId());
        EXPECT_EQ(trailDoc.paragraphCount(), 2);
        EXPECT_GT(trailDoc.charCountBetween(MTextPos{0, 0}, MTextPos{1, 0}), 0);
        EXPECT_FALSE(trailDoc.selectionRects(MTextPos{0, 0}, MTextPos{1, 0}).empty());
    }

    // 2. 多段双击编辑 -> 单击第二段段首不拖动 -> Backspace 删换行 -> UI Undo/Redo/Undo
    {
        DmMText* mt = makeMText(QStringLiteral("AB\\PCD"));
        DrawMTextCommand* cmd = startEdit(mt, GePoint3d(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        ASSERT_NE(cmd->editor(), nullptr);
        const GePoint3d pStart2 = charEdgeWorld(mt, 1, 0, false);
        sendCanvasMouse(QEvent::MouseButtonPress, pStart2, Qt::LeftButton);
        sendCanvasMouse(QEvent::MouseButtonRelease, pStart2, Qt::NoButton);

        sendKey(Qt::Key_Backspace);
        EXPECT_EQ(cmd->editor()->plainText(), QStringLiteral("ABCD"));
        cmd->getContext()->emitUiUndo();
        EXPECT_EQ(cmd->editor()->plainText(), QStringLiteral("AB\nCD"));
        cmd->getContext()->emitUiRedo();
        EXPECT_EQ(cmd->editor()->plainText(), QStringLiteral("ABCD"));
        cmd->getContext()->emitUiUndo();
        EXPECT_EQ(cmd->editor()->plainText(), QStringLiteral("AB\nCD"));

        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_FALSE(mbus.hasActiveCommand());
        EXPECT_EQ(plainTextOf(mt), QStringLiteral("AB\nCD"));
    }

    // 3. 单段文字单击不拖动 -> Backspace -> UI Undo 不崩溃
    {
        DmMText* mtSingle = makeMText(QStringLiteral("ABCD"));
        DrawMTextCommand* cmd = startEdit(mtSingle, GePoint3d(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        ASSERT_NE(cmd->editor(), nullptr);
        const GePoint3d pAfterD = charEdgeWorld(mtSingle, 0, 3, true);
        sendCanvasMouse(QEvent::MouseButtonPress, pAfterD, Qt::LeftButton);
        sendCanvasMouse(QEvent::MouseButtonRelease, pAfterD, Qt::NoButton);
        sendKey(Qt::Key_Backspace);
        cmd->getContext()->emitUiUndo();
        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_EQ(plainTextOf(mtSingle), QStringLiteral("ABCD"));
    }

    // 4. Delete 键删除换行与字符可撤销
    {
        DmMText* mtDel = makeMText(QStringLiteral("AB\\PCD"));
        DrawMTextCommand* cmd = startEdit(mtDel, GePoint3d(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        ASSERT_NE(cmd->editor(), nullptr);
        // 光标在 'D' 后，左移 3 次到达第一段末尾换行符前 ("AB|\nCD")
        sendKey(Qt::Key_Left);
        sendKey(Qt::Key_Left);
        sendKey(Qt::Key_Left);
        sendKey(Qt::Key_X, Qt::NoModifier, QStringLiteral("X"));
        sendKey(Qt::Key_Delete);
        // 连续两次 Undo：先撤 Delete 换行，再撤输入 'X'
        sendKey(Qt::Key_Z, Qt::ControlModifier);
        sendKey(Qt::Key_Z, Qt::ControlModifier);
        // 再两次 Redo：恢复 'X' 与 Delete 换行
        sendKey(Qt::Key_Y, Qt::ControlModifier);
        sendKey(Qt::Key_Y, Qt::ControlModifier);
        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_EQ(plainTextOf(mtDel), QStringLiteral("ABXCD"));
    }

    // 5. 空中间段 "A\\P\\PB" 与末尾空段 "AB\\P" 的 Delete + Undo/Redo
    {
        DmMText* mtEmptyMid = makeMText(QStringLiteral("A\\P\\PB"));
        DrawMTextCommand* cmd = startEdit(mtEmptyMid, GePoint3d(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        ASSERT_NE(cmd->editor(), nullptr);
        sendKey(Qt::Key_Left);
        sendKey(Qt::Key_Left);
        sendKey(Qt::Key_Delete);
        sendKey(Qt::Key_Z, Qt::ControlModifier);
        sendKey(Qt::Key_Y, Qt::ControlModifier);
        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_EQ(plainTextOf(mtEmptyMid), QStringLiteral("A\nB"));
    }
    {
        DmMText* mtEmptyEnd = makeMText(QStringLiteral("AB"));
        DrawMTextCommand* cmd = startEdit(mtEmptyEnd, GePoint3d(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        ASSERT_NE(cmd->editor(), nullptr);
        sendKey(Qt::Key_Return);
        sendKey(Qt::Key_Left);
        sendKey(Qt::Key_Delete);
        sendKey(Qt::Key_Z, Qt::ControlModifier);
        sendKey(Qt::Key_Y, Qt::ControlModifier);
        cmd->commitAndFinish();
        flushDeferred();
        EXPECT_EQ(plainTextOf(mtEmptyEnd), QStringLiteral("AB"));
    }

    // 6. 拖动选区遮罩叠层、零宽清除、直接 Undo 与跨段选区删除 -> 内部 Undo/Redo -> 提交 -> 文档级 Undo/Redo
    {
        DmMText* mtSel = makeMText(QStringLiteral("AB\\PCD"));
        mdoc.markSaved();
        DrawMTextCommand* cmd = startEdit(mtSel, GePoint3d(1000.0, -1000.0));
        ASSERT_NE(cmd, nullptr);
        MTextEditor* editor = cmd->editor();
        ASSERT_NE(editor, nullptr);
        const GePoint3d pB = charEdgeWorld(mtSel, 0, 1, false);
        const GePoint3d pAfterC = charEdgeWorld(mtSel, 1, 0, true);

        // 先输入一次产生可撤销记录，再拖选验证选区遮罩与退回零宽清除
        sendKey(Qt::Key_Z, Qt::NoModifier, QStringLiteral("Z"));
        sendCanvasMouse(QEvent::MouseButtonPress, pB, Qt::LeftButton);
        sendCanvasMouse(QEvent::MouseMove, pAfterC, Qt::LeftButton);
        EXPECT_TRUE(editor->hasSelectedChar());
        EXPECT_EQ(editor->selectionRects().size(), 2u);
        // 退回零宽选区：遮罩立即清空
        sendCanvasMouse(QEvent::MouseMove, pB, Qt::LeftButton);
        EXPECT_FALSE(editor->hasSelectedChar());
        EXPECT_TRUE(editor->selectionRects().empty());
        // 再拖选后直接触发 Undo
        sendCanvasMouse(QEvent::MouseMove, pAfterC, Qt::LeftButton);
        EXPECT_TRUE(editor->hasSelectedChar());
        sendCanvasMouse(QEvent::MouseButtonRelease, pAfterC, Qt::NoButton);
        cmd->getContext()->emitUiUndo();

        // 再拖选跨换行范围 ("B\nC") 并删除 -> 内部 Undo -> 内部 Redo -> 提交
        sendCanvasMouse(QEvent::MouseButtonPress, pB, Qt::LeftButton);
        sendCanvasMouse(QEvent::MouseMove, pAfterC, Qt::LeftButton);
        sendCanvasMouse(QEvent::MouseButtonRelease, pAfterC, Qt::NoButton);
        sendKey(Qt::Key_Backspace);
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

    auto plainTextOf = [](const MTextEditor& ed)
    {
        return ed.plainText();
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

    MTextData data(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                   LINE_HEIGHT_PER_CHAR_HEIGHT * 2.5, 100.0, QString(), style, 0.0);
    auto mtext = std::make_unique<DmMText>(nullptr, data);
    mtext->setDocument(&doc);
    MTextEditContext context;
    context.init(&doc);
    MTextEditor editor(mtext.get(), &view, &context);

    editor.setCornersForNew(GePoint3d(0.0, 0.0), GePoint3d(100.0, -40.0));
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
    EXPECT_EQ(plainTextOf(editor), QStringLiteral("ABCD"));
    EXPECT_GT(view.specifyPreviewModifiedCount, previewBeforeBlink);

    const int previewBeforeMove = view.specifyPreviewModifiedCount;
    sendKey(Qt::Key_Left);
    sendKey(Qt::Key_Left);
    EXPECT_EQ(view.specifyPreviewModifiedCount, previewBeforeMove);

    // 拆段、合并与 Delete 往返
    sendKey(Qt::Key_Return);
    EXPECT_EQ(plainTextOf(editor), QStringLiteral("AB\nCD"));
    sendKey(Qt::Key_Backspace);
    EXPECT_EQ(plainTextOf(editor), QStringLiteral("ABCD"));
    sendKey(Qt::Key_Delete);
    EXPECT_EQ(plainTextOf(editor), QStringLiteral("ABD"));

    // 连续 Undo / Redo 同步恢复内容
    sendKey(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(plainTextOf(editor), QStringLiteral("ABCD"));
    sendKey(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(plainTextOf(editor), QStringLiteral("AB\nCD"));
    sendKey(Qt::Key_Y, Qt::ControlModifier);
    EXPECT_EQ(plainTextOf(editor), QStringLiteral("ABCD"));
    sendKey(Qt::Key_Y, Qt::ControlModifier);
    EXPECT_EQ(plainTextOf(editor), QStringLiteral("ABD"));

    const int clearBeforeDetach = view.clearToolOverlaysCount;
    editor.detach();
    EXPECT_TRUE(view.toolOverlays.empty());
    EXPECT_EQ(view.clearToolOverlaysCount, clearBeforeDetach + 1);
}

TEST_F(TextFixture, MTextEditor_跨段选区叠层零宽清除与格式修改不触发拖选预览重建)
{
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);

    MTextData data(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                   LINE_HEIGHT_PER_CHAR_HEIGHT * 2.5, 100.0, QStringLiteral("AB\\PCD"), style, 0.0);
    auto mtext = std::make_unique<DmMText>(nullptr, data);
    mtext->setDocument(&doc);
    mtext->update();
    ASSERT_EQ(mtext->layout().lines().size(), 2u);

    MTextEditContext context;
    context.init(&doc);
    MTextEditor editor(mtext.get(), &view, &context);
    editor.setCornersForModify(GePoint3d(0.0, 0.0), GePoint3d(100.0, -40.0), std::nullopt);

    auto charPoint = [&](std::size_t lineIdx, std::size_t colIdx, bool afterChar)
    {
        const DmTextLayout& layout = mtext->layout();
        const DmLayoutLine& line = layout.lines().at(lineIdx);
        const DmLayoutGlyph& g = layout.glyphs().at(line.firstGlyph + colIdx);
        const double x = g.baselinePos.x + (afterChar ? (g.advance + 0.05) : -0.05);
        const double y = line.topY - line.lineHeight * 0.5;
        return GePoint3d(x, y);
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

    const GePoint3d pBeforeB = charPoint(0, 1, false);
    const GePoint3d pAfterC = charPoint(1, 0, true);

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

    const auto& p0 = editor.document().paragraphs().at(0).chars;
    const auto& p1 = editor.document().paragraphs().at(1).chars;
    EXPECT_NE(p0.at(0).format.color, red);
    EXPECT_EQ(p0.at(1).format.color, red);
    EXPECT_EQ(p1.at(0).format.color, red);
    EXPECT_NE(p1.at(1).format.color, red);
    EXPECT_FALSE(p0.at(0).format.underline);
    EXPECT_TRUE(p0.at(1).format.underline);
    EXPECT_TRUE(p1.at(0).format.underline);
    EXPECT_FALSE(p1.at(1).format.underline);

    context.emitUiUndo();
    EXPECT_FALSE(editor.document().paragraphs().at(0).chars.at(1).format.underline);
    context.emitUiUndo();
    EXPECT_NE(editor.document().paragraphs().at(0).chars.at(1).format.color, red);
    context.emitUiRedo();
    EXPECT_EQ(editor.document().paragraphs().at(0).chars.at(1).format.color, red);
    context.emitUiRedo();
    EXPECT_TRUE(editor.document().paragraphs().at(0).chars.at(1).format.underline);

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

    view.factor = GeVector3d(0.5, 0.5, 1.0);
    MTextData data(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                   LINE_HEIGHT_PER_CHAR_HEIGHT * 2.5, 40.0, QString(), style, 0.0);
    auto mtext = std::make_unique<DmMText>(nullptr, data);
    mtext->setDocument(&doc);
    MTextEditContext context;
    context.init(&doc);
    MTextEditor editor(mtext.get(), &view, &context);
    editor.setCornersForNew(GePoint3d(0.0, 0.0), GePoint3d(40.0, -20.0));

    // 1. 边缘命中（10 逻辑像素 * 0.5 = 5 世界单位）与悬停光标
    EXPECT_EQ(editor.hitTestPosition(GePoint3d(15.0, -10.0)), MTextEditor::Position::Inside);
    EXPECT_TRUE(editor.handleMouseMove(GePoint3d(15.0, -10.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::IBeamCursor);

    EXPECT_EQ(editor.hitTestPosition(GePoint3d(42.0, -10.0)), MTextEditor::Position::Right);
    EXPECT_TRUE(editor.handleMouseMove(GePoint3d(42.0, -10.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::SizeHorCursor);

    EXPECT_EQ(editor.hitTestPosition(GePoint3d(20.0, -22.0)), MTextEditor::Position::Bottom);
    EXPECT_TRUE(editor.handleMouseMove(GePoint3d(20.0, -22.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::SizeVerCursor);

    EXPECT_EQ(editor.hitTestPosition(GePoint3d(42.0, -22.0)), MTextEditor::Position::BottomRight);
    EXPECT_TRUE(editor.handleMouseMove(GePoint3d(42.0, -22.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::SizeFDiagCursor);

    EXPECT_EQ(editor.hitTestPosition(GePoint3d(80.0, -80.0)), MTextEditor::Position::Outside);
    EXPECT_FALSE(editor.handleMouseMove(GePoint3d(80.0, -80.0)));
    EXPECT_EQ(view.lastQtCursor, Qt::ArrowCursor);
    EXPECT_FALSE(editor.handleMousePress(GePoint3d(80.0, -80.0), Qt::LeftButton));

    // 2. 拖拽右下角缩放编辑框及 Undo/Redo
    const int previewBeforeResize = view.specifyPreviewModifiedCount;
    ASSERT_TRUE(editor.handleMousePress(GePoint3d(40.0, -20.0), Qt::LeftButton));
    ASSERT_TRUE(editor.handleMouseMove(GePoint3d(60.0, -35.0)));
    ASSERT_TRUE(editor.handleMouseRelease(GePoint3d(60.0, -35.0), Qt::LeftButton));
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
    shortEditor.setCornersForNew(GePoint3d(0.0, 0.0), GePoint3d(40.0, -3.0));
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
    shortEditor.syncContentToMText();
    EXPECT_TRUE(shortText->getContent().contains(QStringLiteral("测试")));

    const QVariant cursorRectVar = shortEditor.handleInputMethodQuery(Qt::ImCursorRectangle);
    ASSERT_TRUE(cursorRectVar.isValid());
    const QRect cursorRect = cursorRectVar.toRect();
    EXPECT_GE(cursorRect.height(), 1);
    const GePoint3d cursorPos = shortEditor.getCursorPos();
    const GePoint3d guiPos = view.toGui(GePoint3d(cursorPos.x, cursorPos.y, cursorPos.z));
    EXPECT_NEAR(cursorRect.x(), guiPos.x, 1.5);

    shortCtx.emitUiUndo();
    shortEditor.syncContentToMText();
    EXPECT_FALSE(shortText->getContent().contains(QStringLiteral("测试")));
}

TEST_F(TextFixture, 主画布就地编辑框外单击提交边缘缩放不提交与右键不误结束)
{
    ASSERT_TRUE(start("ext.text.mtext"));
    typeCoordinate(0.0, 0.0);
    typeCoordinate(40.0, -20.0);

    auto* cmd = dynamic_cast<DrawMTextCommand*>(bus.activeCommand());
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->editor(), nullptr);
    EXPECT_TRUE(view.isTextInputActive());
    EXPECT_NE(view.borrowedPreviewEntity, nullptr);
    EXPECT_FALSE(view.toolOverlays.empty());

    {
        QKeyEvent a(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("A"));
        dispatch([&] { return control.keyPressEvent(&a); });
    }

    // 右键按下释放不误提交、不结束编辑
    {
        QMouseEvent pressR = makeMouse(QEvent::MouseButtonPress, 100, -100, Qt::RightButton);
        QMouseEvent relR = makeMouse(QEvent::MouseButtonRelease, 100, -100, Qt::RightButton);
        dispatch([&] { return control.mousePressEvent(&pressR); });
        dispatch([&] { return control.mouseReleaseEvent(&relR); });
    }
    EXPECT_TRUE(bus.hasActiveCommand());

    // 拖拽右边缘（10 逻辑像素容差内）缩放编辑框，不触发提交
    {
        QMouseEvent pressEdge = makeMouse(QEvent::MouseButtonPress, 42, -10, Qt::LeftButton);
        QMouseEvent moveEdge = makeMouse(QEvent::MouseMove, 60, -10, Qt::NoButton);
        QMouseEvent relEdge = makeMouse(QEvent::MouseButtonRelease, 60, -10, Qt::LeftButton);
        dispatch([&] { return control.mousePressEvent(&pressEdge); });
        dispatch([&] { return control.mouseMoveEvent(&moveEdge); });
        dispatch([&] { return control.mouseReleaseEvent(&relEdge); });
    }
    EXPECT_TRUE(bus.hasActiveCommand());
    EXPECT_NEAR(cmd->editor()->getRightBottom().x, 60.0, 1e-6);

    // 左键点击编辑框外部：立即提交并写入文档，清空会话态
    click(120, -120, Qt::LeftButton);
    for (int i = 0; i < 5 && bus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_FALSE(view.isTextInputActive());
    EXPECT_EQ(view.borrowedPreviewEntity, nullptr);
    EXPECT_TRUE(view.toolOverlays.empty());
    ASSERT_EQ(doc.activeSpace()->count(), 1);
    auto* created = dynamic_cast<DmMText*>(*doc.activeSpace()->begin());
    ASSERT_NE(created, nullptr);
    EXPECT_TRUE(created->getContent().contains(QStringLiteral("A")));
    EXPECT_NEAR(created->getWidth(), 60.0, 1e-6);
}

TEST_F(TextFixture, 主画布编辑态移向选项条不清空编辑态)
{
    ASSERT_TRUE(start("ext.text.mtext"));
    typeCoordinate(0.0, 0.0);
    typeCoordinate(40.0, -20.0);
    auto* cmd = dynamic_cast<DrawMTextCommand*>(bus.activeCommand());
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->editor(), nullptr);

    {
        QKeyEvent h(QEvent::KeyPress, Qt::Key_H, Qt::NoModifier, QStringLiteral("H"));
        dispatch([&] { return control.keyPressEvent(&h); });
    }

    DmEntity* borrowedBefore = view.borrowedPreviewEntity;
    const auto overlaysBefore = view.toolOverlays.size();
    ASSERT_NE(borrowedBefore, nullptr);
    ASSERT_GT(overlaysBefore, 0u);

    // 模拟鼠标移向顶部 UIMTextOptions 后再返回画布
    dispatch([&] { control.leaveEvent(); return ViewToolResult::Handled; });
    EXPECT_TRUE(bus.hasActiveCommand());
    EXPECT_EQ(view.borrowedPreviewEntity, borrowedBefore);
    EXPECT_EQ(view.toolOverlays.size(), overlaysBefore);
    EXPECT_TRUE(view.isTextInputActive());

    dispatch([&] { control.enterEvent(); return ViewToolResult::Handled; });
    EXPECT_TRUE(bus.hasActiveCommand());
    EXPECT_EQ(view.borrowedPreviewEntity, borrowedBefore);
    EXPECT_EQ(view.toolOverlays.size(), overlaysBefore);
    EXPECT_TRUE(view.isTextInputActive());

    {
        QKeyEvent i(QEvent::KeyPress, Qt::Key_I, Qt::NoModifier, QStringLiteral("I"));
        dispatch([&] { return control.keyPressEvent(&i); });
    }
    cmd->commitAndFinish();
    for (int i = 0; i < 5 && bus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    ASSERT_EQ(doc.activeSpace()->count(), 1);
    auto* created = dynamic_cast<DmMText*>(*doc.activeSpace()->begin());
    ASSERT_NE(created, nullptr);
    EXPECT_TRUE(created->getContent().contains(QStringLiteral("HI")));
}

TEST_F(TextFixture, 主画布编辑中缩放与中键平移后点击命中与格式刷仍准确)
{
    DmDocument mdoc;
    SelectionSet mselection{mdoc};
    GuiDocumentView docView(nullptr, Qt::WindowFlags(), &mdoc);
    docView.resize(800, 600);
    docView.setView(GePoint3d(20.0, -10.0, 0.0), 0.25);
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
    MTextData data(GePoint3d(0.0, 0.0, 0.0), 4.0, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                   LINE_HEIGHT_PER_CHAR_HEIGHT * 4.0, 80.0, QStringLiteral("ABCD"), style, 0.0);
    auto* mtext = new DmMText(nullptr, data);
    mtext->setDocument(&mdoc);
    mtext->update();
    ASSERT_TRUE(mdoc.modelSpace()->add_direct(mtext));

    CommandContext ctx{&mdoc, &docView, &mselection, mtext, GePoint3d(1000.0, -1000.0)};
    ctx.host = &mhost;
    auto createdCmd = CommandRegistry::instance().createCommand(QStringLiteral("ext.text.edit_mtext"), ctx);
    ASSERT_NE(createdCmd, nullptr);
    ASSERT_TRUE(mbus.start(std::move(createdCmd)));
    auto* cmd = dynamic_cast<DrawMTextCommand*>(mbus.activeCommand());
    ASSERT_NE(cmd, nullptr);
    MTextEditor* editor = cmd->editor();
    ASSERT_NE(editor, nullptr);

    // 1. 中键平移（超过 8px 阈值触发 PanZoomTool::zoomPan），不应退出编辑
    const GeBox3d rectBeforePan = docView.getViewRect();
    const GePoint3d centerBeforePan = rectBeforePan.minPoint() + (rectBeforePan.maxPoint() - rectBeforePan.minPoint()) * 0.5;
    {
        QMouseEvent pressM = makeMouse(QEvent::MouseButtonPress, 400, 300, Qt::MiddleButton);
        QMouseEvent moveM(QEvent::MouseMove, QPointF(440, 320), QPointF(440, 320),
                          Qt::NoButton, Qt::MiddleButton, Qt::NoModifier);
        QMouseEvent relM = makeMouse(QEvent::MouseButtonRelease, 440, 320, Qt::MiddleButton);
        ExclusiveCommandBus::DispatchScope scope(&mbus);
        mcontrol.mousePressEvent(&pressM);
        mcontrol.mouseMoveEvent(&moveM);
        mcontrol.mouseReleaseEvent(&relM);
    }
    EXPECT_TRUE(mbus.hasActiveCommand());
    EXPECT_TRUE(docView.isTextInputActive());
    const GeBox3d rectAfterPan = docView.getViewRect();
    const GePoint3d centerAfterPan = rectAfterPan.minPoint() + (rectAfterPan.maxPoint() - rectAfterPan.minPoint()) * 0.5;
    EXPECT_GT(centerAfterPan.distanceTo(centerBeforePan), 1.0);

    // 2. 缩放视图后按最新 toGui() 定位拖选第 1 个字符 'A' 并应用格式刷到 'B'
    docView.zoomOut(1.5, GePoint3d(10.0, -2.0, 0.0));
    EXPECT_TRUE(mbus.hasActiveCommand());

    auto sendCanvasMouse = [&](QEvent::Type type, const GePoint3d& worldPos, Qt::MouseButtons buttons)
    {
        const GePoint3d guiPt = docView.toGui(GePoint3d(worldPos.x, worldPos.y, worldPos.z));
        const QPointF pos(guiPt.x, guiPt.y);
        const Qt::MouseButton btn = (type == QEvent::MouseMove) ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent e(type, pos, docView.mapToGlobal(pos.toPoint()), btn, buttons, Qt::NoModifier);
        ExclusiveCommandBus::DispatchScope scope(&mbus);
        if (type == QEvent::MouseButtonPress)
        {
            mcontrol.mousePressEvent(&e);
        }
        else if (type == QEvent::MouseMove)
        {
            mcontrol.mouseMoveEvent(&e);
        }
        else if (type == QEvent::MouseButtonRelease)
        {
            mcontrol.mouseReleaseEvent(&e);
        }
    };

    ASSERT_EQ(mtext->layout().lines().size(), 1u);
    const DmTextLayout& layout0 = mtext->layout();
    const DmLayoutLine& line0 = layout0.lines().at(0);
    // 用字形真实垂直中线（不含下方行间距空白），避免单行文字落在底边 25% 缩放容差带内
    const double lineMidY = line0.topY - mtext->getCharHeight() * 0.5;
    const auto& g1 = layout0.glyphs().at(line0.firstGlyph + 1);
    const auto& g2 = layout0.glyphs().at(line0.firstGlyph + 2);
    const GePoint3d pBeforeB(g1.baselinePos.x - 0.05, lineMidY);
    const GePoint3d pAfterB(g1.baselinePos.x + g1.advance + 0.05, lineMidY);
    const GePoint3d pBeforeC(g2.baselinePos.x - 0.05, lineMidY);
    const GePoint3d pAfterC(g2.baselinePos.x + g2.advance + 0.05, lineMidY);

    // 选中 'B' 设红色并开启格式刷（避开贴近左边界 x=0 的像素取整误差）
    const GePoint3d guiBeforeB = docView.toGui(GePoint3d(pBeforeB.x, pBeforeB.y, pBeforeB.z));
    const GePoint3d graphBeforeB = docView.toGraph(guiBeforeB.x, guiBeforeB.y);
    ASSERT_EQ(editor->hitTestPosition(GePoint3d(graphBeforeB.x, graphBeforeB.y, graphBeforeB.z)),
              MTextEditor::Position::Inside);
    sendCanvasMouse(QEvent::MouseButtonPress, pBeforeB, Qt::LeftButton);
    ASSERT_TRUE(mbus.hasActiveCommand());
    sendCanvasMouse(QEvent::MouseMove, pAfterB, Qt::LeftButton);
    sendCanvasMouse(QEvent::MouseButtonRelease, pAfterB, Qt::NoButton);
    ASSERT_TRUE(editor->hasSelectedChar());
    const DmColor red(255, 0, 0);
    cmd->getContext()->setCurColor(red);
    cmd->getContext()->emitUiColorChanged();
    cmd->getContext()->setIsMatching(true);
    cmd->getContext()->emitUiMatching();
    ASSERT_TRUE(editor->isMatching());

    // 拖选 'C' 完成格式刷
    sendCanvasMouse(QEvent::MouseButtonPress, pBeforeC, Qt::LeftButton);
    sendCanvasMouse(QEvent::MouseMove, pAfterC, Qt::LeftButton);
    sendCanvasMouse(QEvent::MouseButtonRelease, pAfterC, Qt::NoButton);

    // 缩放平移后点击框外仍准确提交
    sendCanvasMouse(QEvent::MouseButtonPress, GePoint3d(200.0, -200.0), Qt::LeftButton);
    for (int i = 0; i < 10 && mbus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(docView.isTextInputActive());
    EXPECT_FALSE(docView.hasBorrowedPreview());
    EXPECT_FALSE(docView.hasToolOverlays());
    const auto& finalGlyphs = mtext->layout().glyphs();
    const auto& finalRuns = mtext->layout().styleRuns();
    ASSERT_GE(finalGlyphs.size(), 3u);
    EXPECT_NE(finalRuns.at(finalGlyphs.at(0).styleRunIndex).color, red);
    EXPECT_EQ(finalRuns.at(finalGlyphs.at(1).styleRunIndex).color, red);
    EXPECT_EQ(finalRuns.at(finalGlyphs.at(2).styleRunIndex).color, red);
}

TEST_F(TextFixture, 旋转多行文字就地编辑与外部中断onEndRequested支持Yes和No)
{
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);

    constexpr double kAngle = M_PI / 4.0;
    MTextData data(GePoint3d(10.0, 20.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                   LINE_HEIGHT_PER_CHAR_HEIGHT * 2.5, 40.0, QStringLiteral("ROT"), style, kAngle);
    auto* mtext = new DmMText(nullptr, data);
    mtext->setDocument(&doc);
    mtext->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(mtext));
    doc.markSaved();

    auto startModify = [&](const GePoint3d& clickPt) -> DrawMTextCommand*
    {
        CommandContext ctx{&doc, &view, &selection, mtext, clickPt};
        ctx.host = &host;
        auto cmd = CommandRegistry::instance().createCommand(QStringLiteral("ext.text.edit_mtext"), ctx);
        EXPECT_NE(cmd, nullptr);
        if (!cmd || !bus.start(std::move(cmd)))
        {
            return nullptr;
        }
        return dynamic_cast<DrawMTextCommand*>(bus.activeCommand());
    };

    // 1. 旋转 45° 文字进入编辑、插入字符并外部中断选择 No：不保存、角度与内容保持原样
    const GePoint3d endClickWorld = GePoint3d(10.0, 20.0, 0.0) + GeVector3d(100.0, 0.0, 0.0).rotateBy(kAngle);
    DrawMTextCommand* cmd = startModify(endClickWorld);
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->editor(), nullptr);
    cmd->editor()->insertTextAtCursor(QStringLiteral("!"));
    dialogs.result = QMessageBox::No;
    dialogs.shown.clear();
    endCommand();
    for (int i = 0; i < 5 && bus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    EXPECT_EQ(dialogs.shown.size(), 1u);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_FALSE(view.isTextInputActive());
    EXPECT_EQ(view.borrowedPreviewEntity, nullptr);
    EXPECT_TRUE(view.toolOverlays.empty());
    EXPECT_NEAR(mtext->getAngle(), kAngle, 1e-6);
    EXPECT_EQ(mtext->getContent(), QStringLiteral("ROT"));

    // 2. 再次进入编辑并外部中断选择 Yes：提交修改且角度仍保持 45°
    cmd = startModify(endClickWorld);
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->editor(), nullptr);
    cmd->editor()->insertTextAtCursor(QStringLiteral("!"));
    dialogs.result = QMessageBox::Yes;
    dialogs.shown.clear();
    endCommand();
    for (int i = 0; i < 5 && bus.hasActiveCommand(); ++i)
    {
        QCoreApplication::processEvents();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    EXPECT_EQ(dialogs.shown.size(), 1u);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_FALSE(view.isTextInputActive());
    EXPECT_EQ(view.borrowedPreviewEntity, nullptr);
    EXPECT_TRUE(view.toolOverlays.empty());
    EXPECT_NEAR(mtext->getAngle(), kAngle, 1e-6);
    EXPECT_TRUE(mtext->getContent().contains(QStringLiteral("ROT!")));
}

TEST_F(TextFixture, MTextEditor_嵌套作用域与宽因子负倾斜角及中文IME多段混合编辑)
{
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);
    const QString nested = QStringLiteral("A{\\C1;\\W1.8;\\Q-30;B{\\c255;C}D}E");
    MTextData data(GePoint3d(0.0, 0.0, 0.0), 4.0, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                   LINE_HEIGHT_PER_CHAR_HEIGHT * 4.0, 80.0, nested, style, 0.0);
    auto* mtext = new DmMText(nullptr, data);
    mtext->setDocument(&doc);
    mtext->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(mtext));

    // 验证多行文字已全线走 Slug Outline 字体路径
    ASSERT_EQ(mtext->layout().glyphs().size(), 5u);
    for (const DmLayoutGlyph& g : mtext->layout().glyphs())
    {
        ASSERT_NE(g.font, nullptr);
        EXPECT_EQ(g.font->fontKind(), GiFontKind::Outline);
    }

    // 验证嵌套作用域宽因子 1.8 与负倾斜角 -30° 反映到实时排版矩阵
    constexpr double kNegRad = -30.0 * 3.14159265358979323846 / 180.0;
    const GiTransform& xfB = mtext->layout().glyphs().at(1).transform;
    EXPECT_NEAR(xfB.a(), 4.0 * 1.8, 1.0e-9);
    EXPECT_NEAR(xfB.c(), 4.0 * std::tan(kNegRad), 1.0e-9);
    EXPECT_NEAR(xfB.d(), 4.0, 1.0e-9);
    // 作用域结束后 'E' 恢复默认 widthFactor = 1.0 与 slashAngle = 0
    const GiTransform& xfE = mtext->layout().glyphs().at(4).transform;
    EXPECT_NEAR(xfE.a(), 4.0, 1.0e-9);
    EXPECT_NEAR(xfE.c(), 0.0, 1.0e-9);

    // 1. 就地编辑：加载嵌套内容 -> 修改选中 'E' 的宽因子与负倾斜角 -> Undo/Redo -> 插入中文 IME 多段 -> 提交
    MTextEditContext context;
    context.init(&doc);
    MTextEditor editor(mtext, &view, &context);
    editor.setCornersForModify(GePoint3d(0.0, 0.0), GePoint3d(80.0, -40.0), std::nullopt);
    EXPECT_EQ(editor.plainText(), QStringLiteral("ABCDE"));

    // 选中 'E' 并仅修改宽因子与倾斜角（不覆盖颜色）
    editor.setCursorAndSelection(MTextPos{0, 5}, MTextPos{0, 4}, MTextPos{0, 5});
    context.setWidthFactor(1.5);
    context.emitUiWidthFactorChanged();
    context.setOblique(-20.0 * 3.14159265358979323846 / 180.0);
    context.emitUiObliqueChanged();
    EXPECT_NEAR(editor.document().paragraphs().at(0).chars.at(4).format.widthFactor, 1.5, 1.0e-9);
    EXPECT_NEAR(editor.document().paragraphs().at(0).chars.at(4).format.slashAngle,
                -20.0 * 3.14159265358979323846 / 180.0, 1.0e-9);
    EXPECT_EQ(mtext->layout().glyphs().at(4).transform.a(), 4.0 * 1.5);

    context.emitUiUndo();
    EXPECT_NEAR(editor.document().paragraphs().at(0).chars.at(4).format.slashAngle, 0.0, 1.0e-9);
    context.emitUiRedo();
    EXPECT_NEAR(editor.document().paragraphs().at(0).chars.at(4).format.slashAngle,
                -20.0 * 3.14159265358979323846 / 180.0, 1.0e-9);

    // 2. 在末尾换行后通过 IME 提交中文内容并撤销/重做
    editor.setCursorAndSelection(MTextPos{0, 5}, MTextPos{0, 5}, MTextPos{0, 5});
    QKeyEvent ret(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    ASSERT_TRUE(editor.handleKeyPress(&ret));
    QInputMethodEvent ime;
    ime.setCommitString(QStringLiteral("中文测试"));
    ASSERT_TRUE(editor.handleInputMethodEvent(&ime));
    EXPECT_EQ(editor.plainText(), QStringLiteral("ABCDE\n中文测试"));

    context.emitUiUndo();
    EXPECT_EQ(editor.plainText(), QStringLiteral("ABCDE\n"));
    context.emitUiRedo();
    EXPECT_EQ(editor.plainText(), QStringLiteral("ABCDE\n中文测试"));

    editor.syncContentToMText();
    const DmMTextAst reparsed = DmMTextParser::parse(mtext->getContent());
    EXPECT_EQ(reparsed.plainText(), QStringLiteral("ABCDE\n中文测试"));
    ASSERT_EQ(reparsed.paragraphs.size(), 2u);
    editor.detach();
}
