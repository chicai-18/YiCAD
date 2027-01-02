/// @file TestCommandHost.h
/// @brief 测试用的命令宿主：像 UIView 一样实现 ICommandHost，并随命令启停让出、收回空闲态的工具
///
/// UIView 是 QOpenGLWidget，单测不构造它。夹具照 UIView 装配导航层、选择层、夹点编辑工具与
/// 工具控制器，本类补上 UIView 作为宿主的那部分：宿主能力，像 UIView 一样持有视图的高亮集，
/// 以及 UIView::onCommandStarting()/onCommandFinished() 的同样做法。改动 UIView 的这部分时要同步这里。

#ifndef YICAD_TEST_TEST_COMMAND_HOST_H
#define YICAD_TEST_TEST_COMMAND_HOST_H

#include <memory>
#include <utility>

#include <QMouseEvent>
#include <QObject>

#include "CommandRegistry.h"
#include "DmDocument.h"
#include "EditTool.h"
#include "ExclusiveCommandBus.h"
#include "GuiCommandEvent.h"
#include "GuiCoordinateInput.h"
#include "GeInterop.h"
#include "HiddenSet.h"
#include "HighlightSet.h"
#include "HostUiService.h"
#include "ICommandHost.h"
#include "IDocumentView.h"
#include "IExclusiveCommand.h"
#include "SelectTool.h"
#include "SelectionSet.h"
#include "ViewToolControl.h"

namespace yicad_test
{
/// @brief 测试用的命令宿主
class TestCommandHost : public ICommandHost
{
public:
    /// @param selection 文档的选择集，同 UIView 取自 AppDocument
    /// @param editTool 夹点编辑工具；可为空，此时不装
    TestCommandHost(DmDocument& doc, SelectionSet& selection, IDocumentView& view, ViewToolControl& control,
                    SelectTool& selectTool, EditTool* editTool = nullptr)
        : m_doc(doc)
        , m_selection(selection)
        , m_highlight(doc)
        , m_hidden(doc)
        , m_view(view)
        , m_control(control)
        , m_selectTool(selectTool)
        , m_editTool(editTool)
    {
    }

    /// @brief 接上总线：夹点编辑工具放上业务栈，连接命令启停的通知（与 UIView 构造时相同）
    /// @note 总线要在本对象之后构造、之前析构：它析构时仍会发 commandFinished()
    void attach(ExclusiveCommandBus& bus)
    {
        m_bus = &bus;
        if (m_editTool)
        {
            m_control.activate(m_editTool);
        }
        QObject::connect(&bus, &ExclusiveCommandBus::commandStarting, [this]() { onCommandStarting(); });
        QObject::connect(&bus, &ExclusiveCommandBus::commandFinished, [this]() { onCommandFinished(); });
    }

    DmDocument* document() override { return &m_doc; }
    SelectionSet* selection() override { return &m_selection; }
    HighlightSet* highlight() override { return &m_highlight; }
    HiddenSet* hidden() override { return &m_hidden; }
    IDocumentView* view() override { return &m_view; }
    ViewToolControl* viewToolControl() override { return &m_control; }
    ExclusiveCommandBus* commandBus() override { return m_bus; }
    void beginSelectionPhase(const EntityTypeList& entityTypes) override
    {
        m_selectTool.beginSelectionPhase(SelectTool::SelectionPhase{entityTypes});
    }
    void endSelectionPhase() override { m_selectTool.endSelectionPhase(); }

    bool startCommand(std::unique_ptr<IExclusiveCommand> command) override
    {
        return m_bus && m_bus->start(std::move(command));
    }

    bool prepareInstantCommand(InstantInterrupt interrupt) override
    {
        switch (interrupt)
        {
        case InstantInterrupt::KeepAll:
            return true;

        case InstantInterrupt::EndAll:
            if (m_bus && !m_bus->endAll(CommandEndReason::Replaced))
            {
                return false;
            }
            resetIdleTools();
            return true;

        case InstantInterrupt::EndUninterruptible:
            if (m_bus && !m_bus->isInCallback() && m_bus->activeCommand() &&
                m_bus->activeCommand()->isUninterruptible() &&
                !m_bus->endCommand(CommandEndReason::Replaced))
            {
                return false;
            }
            break;
        }
        return true;
    }

    void commandEvent(GuiCommandEvent* e) override
    {
        if (!hasBusinessOnBus() || !e || e->isAccepted())
        {
            return;
        }

        ExclusiveCommandBus::DispatchScope scope(m_bus);
        const GuiCoordinateInput input = GuiCoordinateInput::parse(e->getCommand(), m_view.getRelativeZero());
        switch (input.status)
        {
        case GuiCoordinateInput::Status::Ok:
            m_control.coordinateEvent(toDmVector(input.position));
            e->accept();
            break;
        case GuiCoordinateInput::Status::SyntaxError:
            if (HOSTUISERVICE)
            {
                HOSTUISERVICE->commandMessage(QStringLiteral("Expression Syntax Error"));
            }
            e->accept();
            break;
        case GuiCoordinateInput::Status::NotCoordinate:
            m_control.commandEvent(e);
            break;
        }
    }

    void back() override
    {
        if (!hasBusinessOnBus())
        {
            return;
        }
        QMouseEvent e(QEvent::MouseButtonRelease, QPointF(0, 0), QPointF(0, 0),
                      Qt::RightButton, Qt::RightButton, Qt::NoModifier);
        ExclusiveCommandBus::DispatchScope scope(m_bus);
        m_control.mouseReleaseEvent(&e);
    }

    bool killAllActions() override
    {
        if (m_bus && !m_bus->endAll(CommandEndReason::Cancelled))
        {
            return false;
        }
        resetIdleTools();
        return true;
    }

private:
    /// @brief 命令总线上是否有活动命令或编辑模式
    bool hasBusinessOnBus() const
    {
        return m_bus && (m_bus->hasActiveCommand() || m_bus->editMode());
    }

    /// @brief 结束全部命令后复位夹点编辑工具与选择层（与 UIView::resetIdleTools() 相同）
    void resetIdleTools()
    {
        if (m_editTool)
        {
            m_editTool->cancel();
        }
        m_selectTool.init();
    }
    /// @brief 同 UIView::onCommandStarting()
    void onCommandStarting()
    {
        if (m_editTool)
        {
            m_control.deactivate(m_editTool);
        }
        m_selectTool.onCommandStarting();
    }

    /// @brief 同 UIView::onCommandFinished()
    void onCommandFinished()
    {
        m_highlight.clear();
        m_hidden.clear();
        m_view.setTextInputActive(false);
        m_view.clearToolOverlays();
        m_view.clearBorrowedPreview();
        if (m_selectTool.inSelectionPhase())
        {
            m_selectTool.endSelectionPhase();
        }
        m_selectTool.onCommandFinished();
        if (m_editTool)
        {
            m_control.activate(m_editTool);
        }
    }

    DmDocument& m_doc;
    SelectionSet& m_selection;
    HighlightSet m_highlight;  ///< 视图的高亮集，同 UIView 由宿主持有
    HiddenSet m_hidden;        ///< 视图的临时隐藏集，同 UIView 由宿主持有
    IDocumentView& m_view;
    ViewToolControl& m_control;
    SelectTool& m_selectTool;
    EditTool* m_editTool = nullptr;
    ExclusiveCommandBus* m_bus = nullptr;
};
}  // namespace yicad_test

#endif  // YICAD_TEST_TEST_COMMAND_HOST_H
