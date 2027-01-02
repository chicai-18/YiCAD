/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file DrawMTextCommand.cpp
/// @brief DrawMTextCommand 与多行文字工具的实现（提交、放弃与界面的收放从原 ActionDrawMText 搬来）

#include "DrawMTextCommand.h"

#include <algorithm>

#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMouseEvent>
#include <QWidget>

#include "BasePlaceTool.h"
#include "CommandPreview.h"
#include "DmColor.h"
#include "DmDocument.h"
#include "DmLineTypeTable.h"
#include "DmMText.h"
#include "DmPen.h"
#include "DmPolyline.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DmTransaction.h"
#include "EntityTable.h"
#include "HiddenSet.h"
#include "HostUiService.h"
#include "IDocumentView.h"
#include "ISnapService.h"
#include "MTextEditContext.h"
#include "MTextEditor.h"
#include "Preview.h"
#include "SelectionSet.h"
#include "TextConsts.h"
#include "UIDialogRunner.h"
#include "UIMTextOptions.h"

namespace
{
constexpr int BOUNDING_BOX_PREVIEW_RGB = 255; ///< 编辑框预览的颜色分量（白色）
constexpr double DEFAULT_DEFINE_WIDTH = 100.0; ///< 就地编辑时定义宽度为 0 的文字取的宽度

constexpr int OPTION_PANEL_X = 1;      ///< 选项条在主窗口里的位置与大小（与原 Action 相同）
constexpr int OPTION_PANEL_Y = 186;
constexpr int OPTION_PANEL_WIDTH = 655;
constexpr int OPTION_PANEL_HEIGHT = 90;

/// @brief 多行文字工具：拉编辑框的两个角点，编辑中在画布上按下提交
class DrawMTextTool : public BasePlaceTool
{
public:
    /// @brief 交互状态
    enum Status
    {
        DrawingBoundingBox, ///< 拉编辑框
        Editing             ///< 编辑中
    };

    DrawMTextTool(DrawMTextCommand& command, DmDocument* doc, IDocumentView* view)
        : BasePlaceTool(command, doc, view)
        , m_command(command)
    {
    }

    /// @brief 进入编辑并清理拉框阶段残留的捕捉状态
    void setEditing()
    {
        setStatus(Editing);
        // 清除拉框阶段残留的捕捉点与捕捉提示，避免编辑态继续显示捕捉标记/浮标
        if (snapper())
        {
            snapper()->init();
        }
    }
    bool isEditing() const { return status() == Editing; }

    /// @brief 编辑时保持直接设置的系统箭头光标（返回 nullopt 避免仲裁覆盖），拉框时用十字光标
    std::optional<DM::CursorType> getCursor() const override
    {
        if (status() == Editing)
        {
            return std::nullopt;
        }
        return DM::CadCursor;
    }

    /// @brief 编辑态回到画布（或 focusView 触发 focusInEvent）时不恢复捕捉器与预览
    void enterEvent() override
    {
        if (status() == Editing)
        {
            return;
        }
        BasePlaceTool::enterEvent();
    }

    /// @brief 编辑态离开画布（如移向顶部选项条）时不清空预览与叠层
    void leaveEvent() override
    {
        if (status() == Editing)
        {
            return;
        }
        BasePlaceTool::leaveEvent();
    }

protected:
    /// @brief 原 Action 只在拉编辑框时有提示；编辑时保持原样
    void updateHints() override
    {
        if (status() != DrawingBoundingBox)
        {
            return;
        }
        if (!m_first.has_value())
        {
            HOSTUISERVICE->updateMouseWidget(DrawMTextCommand::tr("Specify first point of edit box"),
                                                DrawMTextCommand::tr("Cancel"));
        }
        else
        {
            HOSTUISERVICE->updateMouseWidget(DrawMTextCommand::tr("Specify second point of edit box"),
                                                DrawMTextCommand::tr("Cancel"));
        }
    }

    void onMouseMove(QMouseEvent* e) override
    {
        if (status() == Editing)
        {
            if (e)
            {
                if (MTextEditor* editor = m_command.editor())
                {
                    const GePoint3d worldPos = view()->toGraph(e->pos().x(), e->pos().y());
                    editor->handleMouseMove(worldPos);
                }
            }
            return;
        }
        if (status() != DrawingBoundingBox)
        {
            return;
        }
        const GePoint3d mouse = snapper()->snapPoint(e);
        if (m_first.has_value())
        {
            m_command.previewBox(*m_first, mouse);
        }
    }

    void onMouseRelease(QMouseEvent* e) override
    {
        if (status() == Editing)
        {
            if (e && e->button() == Qt::LeftButton)
            {
                if (MTextEditor* editor = m_command.editor())
                {
                    const GePoint3d worldPos = view()->toGraph(e->pos().x(), e->pos().y());
                    editor->handleMouseRelease(worldPos, e->button());
                }
            }
            return;
        }
        if (status() != DrawingBoundingBox)
        {
            return;
        }
        if (e->button() == Qt::LeftButton)
        {
            onCoordinate(snapper()->snapPoint(e));
        }
        else if (e->button() == Qt::RightButton)
        {
            m_command.preview().clear();
            command().finish();
        }
    }

    /// @brief 编辑中左键按下：框内或缩放边缘交给 MTextEditor，框外提交并结束
    void onMousePress(QMouseEvent* e) override
    {
        if (status() != Editing || !e || e->button() != Qt::LeftButton)
        {
            return;
        }
        const GePoint3d worldPos = view()->toGraph(e->pos().x(), e->pos().y());
        if (MTextEditor* editor = m_command.editor(); editor && editor->handleMousePress(worldPos, e->button()))
        {
            return;
        }
        m_command.commitAndFinish();
    }

    /// @brief 编辑态左键连点按普通按下交给编辑器，不落回选择层
    ViewToolResult onMouseDoubleClick(QMouseEvent* e) override
    {
        if (status() == Editing && e && e->button() == Qt::LeftButton)
        {
            onMousePress(e);
        }
        return ViewToolResult::Handled;
    }

    /// @brief 编辑态按键交给 MTextEditor
    void onKeyPress(QKeyEvent* e) override
    {
        if (status() == Editing)
        {
            MTextEditor* editor = m_command.editor();
            if (editor && editor->handleKeyPress(e))
            {
                return;
            }
            if (e)
            {
                e->ignore();
            }
            return;
        }
        BasePlaceTool::onKeyPress(e);
    }

    /// @brief 编辑态输入法事件交给 MTextEditor
    void onInputMethodEvent(QInputMethodEvent* e) override
    {
        if (status() == Editing)
        {
            MTextEditor* editor = m_command.editor();
            if (editor && editor->handleInputMethodEvent(e))
            {
                return;
            }
            if (e)
            {
                e->ignore();
            }
            return;
        }
        BasePlaceTool::onInputMethodEvent(e);
    }

    /// @brief 编辑态输入法查询交给 MTextEditor
    QVariant onInputMethodQuery(Qt::InputMethodQuery query) const override
    {
        if (status() == Editing)
        {
            if (MTextEditor* editor = m_command.editor())
            {
                return editor->handleInputMethodQuery(query);
            }
        }
        return BasePlaceTool::onInputMethodQuery(query);
    }

    void onCoordinate(const GePoint3d& coord) override
    {
        if (status() != DrawingBoundingBox)
        {
            return;
        }
        if (!m_first.has_value())
        {
            m_first = coord;
            updateHints();
            return;
        }
        // 左上、右下角点
        const GePoint3d topLeft(std::min(m_first->x, coord.x), std::max(m_first->y, coord.y), 0.0);
        const GePoint3d bottomRight(std::max(m_first->x, coord.x), std::min(m_first->y, coord.y), 0.0);
        m_command.startEditing(topLeft, bottomRight);
    }

    /// @brief 结束时关掉编辑框与选项条（任何结束方式都经过这里）
    void onFinish() override;

private:
    DrawMTextCommand& m_command;
    std::optional<GePoint3d> m_first; ///< 编辑框的第一个角点
};
}  // namespace

DrawMTextCommand::DrawMTextCommand()
    : m_isModify(false)
{
}

DrawMTextCommand::DrawMTextCommand(DmMText* originText, const std::optional<GePoint3d>& clickPt)
    : m_isModify(true)
    , m_clickPt(clickPt)
    , m_pOriginText(originText)
{
    m_pEditingText = static_cast<DmMText*>(originText->clone());
    // 文字不正时放正后编辑，提交时再转回去，双击定位点同步旋转
    const double angle = m_pEditingText->getDataConstPtr()->getAngle();
    if (angle != 0.0)
    {
        const GePoint3d pos = m_pEditingText->getDataConstPtr()->getPosition();
        m_pEditingText->moveEntities(GePoint3d::kOrigin - pos);
        m_pEditingText->rotateEntities(GePoint3d::kOrigin, -angle);
        m_pEditingText->moveEntities(pos - GePoint3d::kOrigin);
        if (m_clickPt.has_value())
        {
            m_clickPt = pos + (*m_clickPt - pos).rotateBy(-angle);
        }
    }
}

DrawMTextCommand::~DrawMTextCommand()
{
    freeUI();
    // 提交或放弃时已交给文档或释放；否则（如没有进入编辑）在这里释放
    delete m_pEditingText;
}

std::unique_ptr<BasePlaceTool> DrawMTextCommand::createTool()
{
    return std::make_unique<DrawMTextTool>(*this, document(), view());
}

bool DrawMTextCommand::onStarted()
{
    if (m_isModify)
    {
        initDisplayDialogs();
    }
    return true;
}

MTextEditContext* DrawMTextCommand::getContext()
{
    return m_context.get();
}

void DrawMTextCommand::focusEditWidget()
{
    if (view())
    {
        view()->focusView();
    }
}

bool DrawMTextCommand::isEditing() const
{
    auto* tool = static_cast<DrawMTextTool*>(placeTool());
    return tool && tool->isEditing() && !m_done;
}

void DrawMTextCommand::previewBox(const GePoint3d& corner1, const GePoint3d& corner2)
{
    preview().clear();
    const DmColor color(BOUNDING_BOX_PREVIEW_RGB, BOUNDING_BOX_PREVIEW_RGB, BOUNDING_BOX_PREVIEW_RGB);
    auto* poly = new DmPolyline(nullptr, PolylineData());
    const DmTypedId<DmLineType> continuousId = (document() && document()->getLineTypeTable())
        ? document()->getLineTypeTable()->continuousId()
        : DmTypedId<DmLineType>{};
    poly->setPen(DmPen(color, DM::Width00, continuousId));
    poly->appendVertex(corner1);
    poly->appendVertex(GePoint3d(corner2.x, corner1.y, 0.0));
    poly->appendVertex(corner2);
    poly->appendVertex(GePoint3d(corner1.x, corner2.y, 0.0));
    poly->setClosed(true);
    poly->update();
    preview().entities().addEntity(poly);
    preview().draw();
}

void DrawMTextCommand::startEditing(const GePoint3d& topLeft, const GePoint3d& bottomRight)
{
    m_pos = topLeft;
    m_secPos = bottomRight;
    initDisplayDialogs();
}

void DrawMTextCommand::initDisplayDialogs()
{
    if (!view())
    {
        m_done = true;
        finish();
        return;
    }
    preview().clear();

    // 就地编辑时经视图临时隐藏集隐藏原文字，不修改实体可见性也不开启长驻事务（D4）
    if (m_isModify && m_pOriginText)
    {
        if (HiddenSet* hiddenSet = hidden())
        {
            hiddenSet->add(m_pOriginText);
        }
    }

    m_context = std::make_unique<MTextEditContext>();
    m_context->init(document());
    // Esc 在编辑器的按键处理里发出；结束请求在分发之外，由总线延后执行
    QObject::connect(m_context.get(), &MTextEditContext::escPressed, [this](bool save) { onEscPressed(save); });

    // 选项条挂在主窗口上；测试用的假视图没有 QWidget 窗口时跳过界面控件创建
    QWidget* canvas = view()->asQObject() ? qobject_cast<QWidget*>(view()->asQObject()) : nullptr;
    if (canvas)
    {
        m_pOptionBack = new QWidget(canvas->window());
        m_pOptionBack->setObjectName("mTextOptionBackWidget");
        auto* options = new UIMTextOptions(m_pOptionBack);
        options->setCommand(this);
        m_pOptionBack->setGeometry(OPTION_PANEL_X, OPTION_PANEL_Y, OPTION_PANEL_WIDTH, OPTION_PANEL_HEIGHT);
        m_pOptionBack->show();
    }

    // 准备编辑文字实体（新建态或修改态）
    if (m_isModify)
    {
        const GePoint3d pos = m_pEditingText->getPosition();
        m_pos = pos;
        auto* mtextData = const_cast<MTextData*>(m_pEditingText->getDataConstPtr());
        double defineHeight = mtextData->getDefineHeight();
        const double minHeight = m_pEditingText->calculateHeight();
        if (defineHeight < minHeight)
        {
            // 定义高度比较小时用真实高度代替
            defineHeight = minHeight;
            mtextData->setDefineHeight(defineHeight);
        }
        double defineWidth = mtextData->getDefineWidth();
        if (defineWidth == 0.0)
        {
            defineWidth = DEFAULT_DEFINE_WIDTH;
            mtextData->setDefineWidth(defineWidth);
        }
        m_secPos = pos + GeVector3d(defineWidth, -defineHeight, 0.0);
    }
    else
    {
        DmTextStyle* activeStyle = document()->getTextStyleTable()->getActive();
        const double defaultHeight = activeStyle->getValidDefaultHeight();
        const GePoint3d topLeft = m_pos.value_or(GePoint3d::kOrigin);
        const GePoint3d bottomRight = m_secPos.value_or(GePoint3d::kOrigin);
        const double defineWidth = bottomRight.x - topLeft.x;
        MTextData data(topLeft, defaultHeight, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                       LINE_HEIGHT_PER_CHAR_HEIGHT * defaultHeight, defineWidth, "", activeStyle, 0.0);
        m_pEditingText = new DmMText(nullptr, data);
        m_pEditingText->setDocument(document());
    }

    m_editSessionActive = true;
    view()->setBorrowedPreviewEntity(m_pEditingText);
    m_editor = std::make_unique<MTextEditor>(m_pEditingText, view(), m_context.get());
    if (m_isModify)
    {
        m_editor->setCornersForModify(*m_pos, *m_secPos, m_clickPt);
    }
    else
    {
        m_editor->setCornersForNew(m_pos.value_or(GePoint3d::kOrigin), m_secPos.value_or(GePoint3d::kOrigin));
    }

    // 必须先切换工具状态为 Editing，再开启文本输入并 focusView()：
    // 否则 focusView() 同步触发 UIView::focusInEvent() -> enterEvent()/refreshCursor() 时，
    // 工具仍处于 DrawingBoundingBox，会用 DM::CadCursor（BlankCursor）覆盖 Qt::ArrowCursor。
    static_cast<DrawMTextTool*>(placeTool())->setEditing();
    view()->setIsDrawCursor(false);
    view()->setCursor(Qt::ArrowCursor);
    view()->setTextInputActive(true);
    view()->focusView();
}

void DrawMTextCommand::commit()
{
    preview().clear();
    // 先解除编辑器、借用预览槽位与 HiddenSet，再旋转、update() 或删除 m_pEditingText
    freeUI();

    if (!m_pEditingText)
    {
        m_done = true;
        return;
    }

    // 文字不正时编辑前放正了，现在转回去
    const double angle = m_pEditingText->getDataConstPtr()->getAngle();
    if (angle != 0.0)
    {
        const GePoint3d pos = m_pEditingText->getDataConstPtr()->getPosition();
        m_pEditingText->moveEntities(GePoint3d::kOrigin - pos);
        m_pEditingText->rotateEntities(GePoint3d::kOrigin, angle);
        m_pEditingText->moveEntities(pos - GePoint3d::kOrigin);
    }

    if (!m_pEditingText->isEmptyText())
    {
        if (!m_isModify)
        {
            DmTransaction t(tr("Create MText").toStdString(), document());
            t.start();
            m_pEditingText->updateContent();
            m_pEditingText->update();
            document()->activeSpace()->add(m_pEditingText);
            t.commit();
            // 文字已交给文档
            m_pEditingText = nullptr;
        }
        else
        {
            DmTransaction t(tr("Modify MText").toStdString(), document());
            t.start();
            m_pEditingText->updateContent();
            const MTextData editedData = m_pEditingText->getData();
            t.modify(m_pOriginText);
            m_pOriginText->setData(editedData);
            if (selection())
            {
                selection()->remove(m_pOriginText);
            }
            m_pOriginText->update();
            t.commit();
            delete m_pEditingText;
            m_pEditingText = nullptr;
        }
    }
    else
    {
        // 文字为空：修改时删除原文字，新建时什么也不做
        if (m_isModify)
        {
            DmTransaction t(tr("Delete MText").toStdString(), document());
            t.start();
            if (selection())
            {
                selection()->remove(m_pOriginText);
            }
            document()->activeSpace()->remove(m_pOriginText);
            t.commit();
        }
        delete m_pEditingText;
        m_pEditingText = nullptr;
    }

    m_done = true;
}

void DrawMTextCommand::cancel()
{
    freeUI();
    delete m_pEditingText;
    m_pEditingText = nullptr;
    m_done = true;
}

void DrawMTextCommand::commitAndFinish()
{
    if (!isEditing())
    {
        return;
    }
    commit();
    freeUI();
    finish();
}

void DrawMTextCommand::onEscPressed(bool save)
{
    if (!isEditing())
    {
        return;
    }
    if (save)
    {
        commit();
    }
    else
    {
        cancel();
    }
    freeUI();
    finish();
}

bool DrawMTextCommand::onEndRequested(CommandEndReason)
{
    if (isEditing())
    {
        QMessageBox msgBox(QMessageBox::Critical, tr("Tips"), tr("Save the changes?"),
                           QMessageBox::Yes | QMessageBox::No, UIDialogRunner::parentOf(view()));
        msgBox.setDefaultButton(QMessageBox::Yes);
        const int button = UIDialogRunner::exec(msgBox);
        if (button == QMessageBox::Yes)
        {
            commit();
        }
        else
        {
            cancel();
        }
        freeUI();
        // 结束全部命令时块编辑可能否决；已经提交或放弃，自己结束
        finish();
    }
    return true;
}

void DrawMTextCommand::freeUI()
{
    if (m_isModify && m_pOriginText)
    {
        if (HiddenSet* hiddenSet = hidden())
        {
            hiddenSet->remove(m_pOriginText);
        }
    }
    const bool hadUi = m_editSessionActive || (m_editor != nullptr) || (m_pOptionBack != nullptr);
    m_editSessionActive = false;
    if (m_editor)
    {
        // 先解除绑定与内部命令栈，再延后释放：onEscPressed() 可能在 MTextEditor 成员函数调用栈内同步触发
        m_editor->detach();
        m_editor.release()->deleteLater();
    }
    if (m_pOptionBack)
    {
        if (auto* options = m_pOptionBack->findChild<UIMTextOptions*>())
        {
            options->detach();
        }
        m_pOptionBack->close();
        m_pOptionBack->deleteLater();
        m_pOptionBack.clear();
    }
    if (hadUi && view())
    {
        view()->clearBorrowedPreview();
        view()->clearToolOverlays();
        view()->setTextInputActive(false);
        view()->setIsDrawCursor(true);
    }
}

void DrawMTextTool::onFinish()
{
    m_command.freeUI();
}
