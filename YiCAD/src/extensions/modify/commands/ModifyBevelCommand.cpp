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

/// @file ModifyBevelCommand.cpp
/// @brief ModifyBevelCommand 与倒角工具的实现；工具的事件处理从原 ActionModifyBevel 机械改写而来

#include "DmSpline.h"
#include "DmEllipse.h"
#include "DmCircle.h"
#include "DmArc.h"
#include "ModifyBevelCommand.h"

#include <memory>
#include <optional>

#include <QMouseEvent>

#include "BasePlaceTool.h"
#include "CommandPreview.h"
#include "ModifyCommands.h"
#include "Commands.h"
#include "DmCurve.h"
#include "DmDocument.h"
#include "DmLine.h"
#include "EntityTable.h"
#include "GuiCommandEvent.h"
#include "HostUiService.h"
#include "HighlightSet.h"
#include "IDocumentView.h"
#include "ISnapService.h"
#include "Information.h"
#include "LineData.h"
#include "Math2d.h"
#include "ModifySplitHelpers.h"
#include "SelectionSet.h"
#include "Transaction.h"

namespace
{
constexpr double BEVEL_ENDPOINT_TOLERANCE = 1e-10; ///< 端点判定距离阈值

/// @brief 倒角工具：选第一个实体，再选第二个实体后倒角；可连续倒角
class ModifyBevelTool : public BasePlaceTool
{
public:
    /// @brief 交互状态
    enum Status
    {
        SetEntity1, ///< 选择第一个实体
        SetEntity2, ///< 选择第二个实体
        SetLength1, ///< 在命令行中设置长度1
        SetLength2  ///< 在命令行中设置长度2
    };

    ModifyBevelTool(ModifyBevelCommand& command, DmDocument* doc, IDocumentView* view)
        : BasePlaceTool(command, doc, view)
        , m_command(command)
    {
        clearSnapMode();
    }

    std::optional<DM::CursorType> getCursor() const override { return DM::SelectCursor; }

protected:
    void updateHints() override;
    void onMouseMove(QMouseEvent* e) override;
    void onMouseRelease(QMouseEvent* e) override;
    void onCommand(GuiCommandEvent* e) override;

private:
    /// @brief 倒角计算结果
    struct BevelResult
    {
        bool valid = false;
        GePoint3d point1 = GePoint3d::kOrigin;       ///< entity1 上的倒角点（距交点 length1）
        GePoint3d point2 = GePoint3d::kOrigin;       ///< entity2 上的倒角点（距交点 length2）
        GePoint3d intersection = GePoint3d::kOrigin; ///< 两实体交点
    };

    /// @brief 两个实体上的点击位置
    struct Points
    {
        std::optional<GePoint3d> coord1;
        std::optional<GePoint3d> coord2;
    };

    /// @brief 原 Action 只拾取实体，不捕捉点：初始化捕捉器之后清空捕捉方式
    void clearSnapMode()
    {
        snapper()->getSnapMode()->clear();
        snapper()->getSnapMode()->restriction = DM::RestrictNothing;
    }

    /// @brief 回到某一状态（原 init(status)）；status < 0 时结束命令
    void init(int s)
    {
        if (s < 0)
        {
            command().finish();
            return;
        }
        restart(s);
        clearSnapMode();
    }

    BevelResult computeBevel(const GePoint3d& ref1, DmCurve* e1, const GePoint3d& ref2, DmCurve* e2,
                             double l1, double l2) const;
    void trigger();
    std::optional<GePoint3d> setmousePoint(const GePoint3d& m_p, DmEntity* e);
    QStringList availableCommands() const;
    void clearHighlight();

    ModifyBevelCommand& m_command;
    DmEntity* entity1 = nullptr;         ///< 第一个选中实体
    DmEntity* entity2 = nullptr;         ///< 第二个选中实体
    Points m_points;                     ///< 两个实体上的点击位置
    Status lastStatus = SetEntity1;      ///< 进入长度设置前的上一个状态
    bool isEndPt = false;                ///< 鼠标是否在实体端点附近
    DmEntity* prevHighlighted = nullptr; ///< 上次高亮的实体
};
}  // namespace

/// @brief 取消全部高亮：选第一个实体时光标换了实体、提交或退回时
void ModifyBevelTool::clearHighlight()
{
    command().highlight()->clear();
    prevHighlighted = nullptr;
}

ModifyBevelTool::BevelResult ModifyBevelTool::computeBevel(
    const GePoint3d& ref1, DmCurve* e1,
    const GePoint3d& ref2, DmCurve* e2,
    double l1, double l2) const
{
    BevelResult result;

    if (!e1 || !e2 || l1 < 0.0 || l2 < 0.0)
        return result;

    const GeVectorSolutions sol = Information::getIntersection(e1, e2, false);
    const auto pOpt = sol.getClosest(ref1);
    if (!pOpt.has_value())
        return result;

    const GePoint3d P = *pOpt;
    result.intersection = P;

    // 计算 point1：在 entity1 上从交点向 ref1（entity1 上的点击位置）方向走 l1
    const Type t1 = e1->getTypeId();
    if (t1 == DmLine::getClassTypeId())
    {
        const GeVector3d dir = e1->getTangentDirection(P).value_or(GeVector3d::kZero).normalized();
        const GePoint3d candA = P + dir * l1;
        const GePoint3d candB = P - dir * l1;
        result.point1 = candA.distanceTo(ref1) < candB.distanceTo(ref1) ? candA : candB;
    }
    else if (t1 == DmArc::getClassTypeId() || t1 == DmCircle::getClassTypeId())
    {
        const GePoint3d center = e1->getCenter().value_or(GePoint3d::kOrigin);
        const double radius = e1->getRadius();
        const double angleP = (P - center).angle2d();
        const double angularChange = l1 / radius;
        const GePoint3d candCCW = center + GeVector3d::polar(radius, angleP + angularChange);
        const GePoint3d candCW = center + GeVector3d::polar(radius, angleP - angularChange);
        result.point1 = candCCW.distanceTo(ref1) < candCW.distanceTo(ref1) ? candCCW : candCW;
    }
    else
    {
        return result;
    }

    // 计算 point2：在 entity2 上从交点向 ref2（entity2 上的点击位置）方向走 l2
    const Type t2 = e2->getTypeId();
    if (t2 == DmLine::getClassTypeId())
    {
        const GeVector3d dir = e2->getTangentDirection(P).value_or(GeVector3d::kZero).normalized();
        const GePoint3d candA = P + dir * l2;
        const GePoint3d candB = P - dir * l2;
        result.point2 = candA.distanceTo(ref2) < candB.distanceTo(ref2) ? candA : candB;
    }
    else if (t2 == DmArc::getClassTypeId() || t2 == DmCircle::getClassTypeId())
    {
        const GePoint3d center = e2->getCenter().value_or(GePoint3d::kOrigin);
        const double radius = e2->getRadius();
        const double angleP = (P - center).angle2d();
        const double angularChange = l2 / radius;
        const GePoint3d candCCW = center + GeVector3d::polar(radius, angleP + angularChange);
        const GePoint3d candCW = center + GeVector3d::polar(radius, angleP - angularChange);
        result.point2 = candCCW.distanceTo(ref2) < candCW.distanceTo(ref2) ? candCCW : candCW;
    }
    else
    {
        return result;
    }

    result.valid = true;
    return result;
}

void ModifyBevelTool::trigger()
{
    if (!entity1 || !entity2)
        return;

    if (entity1 == entity2)
        return;

    auto pe1 = yicad_dynamic_cast<DmCurve>(entity1);
    auto pe2 = yicad_dynamic_cast<DmCurve>(entity2);
    if (!pe1 || !pe2)
        return;

    m_command.preview().clear();

    double l1 = m_command.length1();
    double l2 = m_command.length2();
    bool trim = m_command.isTrimOn();

    const GePoint3d ref1 = m_points.coord1.value_or(GePoint3d::kOrigin);
    const GePoint3d ref2 = m_points.coord2.value_or(GePoint3d::kOrigin);
    BevelResult br = computeBevel(ref1, pe1, ref2, pe2, l1, l2);
    if (!br.valid)
        return;

    const GeVectorSolutions sol2 = Information::getIntersection(pe1, pe2, false);

    Transaction t(ModifyBevelCommand::tr("Bevel").toStdString(), document());
    t.start();

    auto entTable = document()->activeSpace();

    if (trim)
    {
        DmCurve* trimmed1 = static_cast<DmCurve*>(pe1->clone());
        DmCurve* trimmed2 = static_cast<DmCurve*>(pe2->clone());

        // 裁剪 entity1
        const GePoint3d is2a = sol2.getClosest(ref2).value_or(GePoint3d::kOrigin);
        DM::Ending ending1 = pe1->getTrimPoint(ref1, is2a);
        switch (ending1)
        {
        case DM::EndingStart:
            trimmed1->trimStartpoint(br.point1);
            break;
        case DM::EndingEnd:
            trimmed1->trimEndpoint(br.point1);
            break;
        default:
            break;
        }

        // 裁剪 entity2
        const GePoint3d is2b = sol2.getClosest(ref1).value_or(GePoint3d::kOrigin);
        DM::Ending ending2 = pe2->getTrimPoint(ref2, is2b);
        switch (ending2)
        {
        case DM::EndingStart:
            trimmed2->trimStartpoint(br.point2);
            break;
        case DM::EndingEnd:
            trimmed2->trimEndpoint(br.point2);
            break;
        default:
            break;
        }

        entTable->remove(pe1);
        entTable->remove(pe2);
        entTable->add(trimmed1);
        entTable->add(trimmed2);
    }

    DmLine* line = new DmLine(nullptr, LineData(br.point1, br.point2));
    line->setPen(pe1->getPen());
    line->setLayer(pe1->getLayer());
    entTable->add(line);

    t.commit();

    // 不依赖修改命令清掉第一个实体的高亮：不裁剪时它不被修改
    clearHighlight();
    m_points.coord1.reset();
    entity1 = nullptr;
    m_points.coord2.reset();
    entity2 = nullptr;
    setStatus(SetEntity1);
}

std::optional<GePoint3d> ModifyBevelTool::setmousePoint(const GePoint3d& m_p, DmEntity* e)
{
    isEndPt = false;

    if (const auto* curve = yicad_dynamic_cast<const DmCurve>(e))
    {
        const auto nearestPt = curve->getNearestPointOnEntity(m_p, true, nullptr, nullptr);
        if (!nearestPt.has_value())
        {
            return std::nullopt;
        }
        const auto start = curve->getStartpoint();
        const auto end = curve->getEndpoint();
        if ((start.has_value() && start->distanceTo(*nearestPt) < BEVEL_ENDPOINT_TOLERANCE) ||
            (end.has_value() && end->distanceTo(*nearestPt) < BEVEL_ENDPOINT_TOLERANCE))
        {
            isEndPt = true;
            return std::nullopt;
        }
        return nearestPt;
    }
    return std::nullopt;
}

void ModifyBevelTool::onMouseMove(QMouseEvent* e)
{
    const GePoint3d mouse = view()->toGraph(e->pos().x(), e->pos().y());
    DmEntity* se = snapper()->catchEntity(e, { DmLine::getClassTypeId(), DmArc::getClassTypeId(), DmCircle::getClassTypeId(), DmEllipse::getClassTypeId(), DmSpline::getClassTypeId() }, DM::ResolveAllButTextImage);

    switch (status())
    {
    case SetEntity1:
    {
        if (se != prevHighlighted)
        {
            clearHighlight();
            entity1 = se;
            if (entity1)
            {
                command().highlight()->add(entity1);
                prevHighlighted = entity1;
            }
        }
        m_points.coord1 = setmousePoint(mouse, entity1);
    }
    break;

    case SetEntity2:
    {
        if (se != prevHighlighted)
        {
            if (prevHighlighted != entity1)
            {
                command().highlight()->remove(prevHighlighted);
            }
            entity2 = se;
            if (entity2 && entity2 != entity1)
            {
                command().highlight()->add(entity2);
                prevHighlighted = entity2;
            }
            else
            {
                prevHighlighted = entity1;
            }
        }
        else
        {
            entity2 = se;
        }
        m_points.coord2 = setmousePoint(mouse, entity2);

        m_command.preview().clear();
        if (entity1 && entity2 && entity2 != entity1 && !isEndPt &&
            isEditableSplitEntity(entity1) && isEditableSplitEntity(entity2))
        {
            auto pe1 = yicad_dynamic_cast<DmCurve>(entity1);
            auto pe2 = yicad_dynamic_cast<DmCurve>(entity2);
            if (pe1 && pe2)
            {
                const GePoint3d ref1 = m_points.coord1.value_or(GePoint3d::kOrigin);
                const GePoint3d ref2 = m_points.coord2.value_or(GePoint3d::kOrigin);
                BevelResult br = computeBevel(ref1, pe1, ref2, pe2, m_command.length1(), m_command.length2());
                if (br.valid)
                {
                    // 预览倒角线
                    DmLine* previewLine = new DmLine(nullptr, LineData(br.point1, br.point2));
                    m_command.preview().entities().addEntity(previewLine);

                    if (m_command.isTrimOn())
                    {
                        DmCurve* t1 = static_cast<DmCurve*>(pe1->clone());
                        DmCurve* t2 = static_cast<DmCurve*>(pe2->clone());

                        const GeVectorSolutions sol2 = Information::getIntersection(pe1, pe2, false);

                        const GePoint3d is2a = sol2.getClosest(ref2).value_or(GePoint3d::kOrigin);
                        DM::Ending e1 = pe1->getTrimPoint(ref1, is2a);
                        if (e1 == DM::EndingStart)
                            t1->trimStartpoint(br.point1);
                        else if (e1 == DM::EndingEnd)
                            t1->trimEndpoint(br.point1);

                        const GePoint3d is2b = sol2.getClosest(ref1).value_or(GePoint3d::kOrigin);
                        DM::Ending e2 = pe2->getTrimPoint(ref2, is2b);
                        if (e2 == DM::EndingStart)
                            t2->trimStartpoint(br.point2);
                        else if (e2 == DM::EndingEnd)
                            t2->trimEndpoint(br.point2);

                        m_command.preview().entities().addEntity(t1);
                        m_command.preview().entities().addEntity(t2);
                    }
                }
            }
        }
        m_command.preview().draw();
    }
    break;

    default:
        break;
    }
}

void ModifyBevelTool::onMouseRelease(QMouseEvent* e)
{
    const GePoint3d mouse = view()->toGraph(e->pos().x(), e->pos().y());
    DmEntity* se = snapper()->catchEntity(e, { DmLine::getClassTypeId(), DmArc::getClassTypeId(), DmCircle::getClassTypeId(), DmEllipse::getClassTypeId(), DmSpline::getClassTypeId() }, DM::ResolveAll);

    if (e->button() == Qt::LeftButton)
    {
        switch (status())
        {
        case SetEntity1:
        {
            entity1 = se;
            m_points.coord1 = setmousePoint(mouse, entity1);
            if (entity1 && !isEndPt && isEditableSplitEntity(entity1))
            {
                // 没有先移动光标就点的（提交后接着点），悬停时没有高亮它
                command().highlight()->add(entity1);
                setStatus(SetEntity2);
            }
        }
        break;

        case SetEntity2:
        {
            entity2 = se;
            m_points.coord2 = setmousePoint(mouse, entity2);
            if (entity2 && entity2 != entity1 && !isEndPt && isEditableSplitEntity(entity2))
            {
                trigger();
            }
        }
        break;

        default:
            break;
        }
    }
    else if (e->button() == Qt::RightButton)
    {
        clearHighlight();
        m_command.preview().clear();
        init(status() - 1);
    }
}

void ModifyBevelTool::onCommand(GuiCommandEvent* e)
{
    QString c = e->getCommand().toLower();

    if (Commands::checkCommand("help", c))
    {
        HOSTUISERVICE->commandMessage(Commands::msgAvailableCommands() + availableCommands().join(", "));
        return;
    }

    switch (status())
    {
    case SetEntity1:
    case SetEntity2:
        if (Commands::checkCommand("length1", c))
        {
            e->accept();
            m_command.preview().clear();
            lastStatus = (Status)status();
            setStatus(SetLength1);
        }
        else if (Commands::checkCommand("length2", c))
        {
            e->accept();
            m_command.preview().clear();
            lastStatus = (Status)status();
            setStatus(SetLength2);
        }
        else if (Commands::checkCommand("trim", c))
        {
            e->accept();
            m_command.setTrim(!m_command.isTrimOn());
            m_command.refreshOptions();
        }
        break;

    case SetLength1:
    {
        bool ok = false;
        double l = Math2d::eval(c, &ok);
        if (ok)
        {
            e->accept();
            m_command.setLength1(l);
        }
        else
        {
            HOSTUISERVICE->commandMessage(ModifyBevelCommand::tr("Not a valid expression"));
        }
        m_command.refreshOptions();
        setStatus(lastStatus);
    }
    break;

    case SetLength2:
    {
        bool ok = false;
        double l = Math2d::eval(c, &ok);
        if (ok)
        {
            e->accept();
            m_command.setLength2(l);
        }
        else
        {
            HOSTUISERVICE->commandMessage(ModifyBevelCommand::tr("Not a valid expression"));
        }
        m_command.refreshOptions();
        setStatus(lastStatus);
    }
    break;

    default:
        break;
    }
}

void ModifyBevelTool::updateHints()
{
    switch (status())
    {
    case SetEntity1:
        HOSTUISERVICE->updateMouseWidget(ModifyBevelCommand::tr("Specify first entity"), ModifyBevelCommand::tr("Back"));
        break;

    case SetEntity2:
        HOSTUISERVICE->updateMouseWidget(ModifyBevelCommand::tr("Specify second entity"), ModifyBevelCommand::tr("Back"));
        break;

    case SetLength1:
        HOSTUISERVICE->updateMouseWidget(ModifyBevelCommand::tr("Enter length 1:"), ModifyBevelCommand::tr("Cancel"));
        break;

    case SetLength2:
        HOSTUISERVICE->updateMouseWidget(ModifyBevelCommand::tr("Enter length 2:"), ModifyBevelCommand::tr("Cancel"));
        break;

    default:
        HOSTUISERVICE->updateMouseWidget();
        break;
    }
}
QStringList ModifyBevelTool::availableCommands() const
{
    QStringList cmd;
    switch (status())
    {
    case SetEntity1:
    case SetEntity2:
        cmd += Commands::command("length1");
        cmd += Commands::command("length2");
        cmd += Commands::command("trim");
        break;

    default:
        break;
    }
    return cmd;
}

std::unique_ptr<BasePlaceTool> ModifyBevelCommand::createTool()
{
    return std::make_unique<ModifyBevelTool>(*this, document(), view());
}

ExclusiveCommandFactory ModifyCommands::bevel()
{
    return exclusiveCommandFactory<ModifyBevelCommand>();
}
