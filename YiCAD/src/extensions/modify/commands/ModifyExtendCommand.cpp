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

/// @file ModifyExtendCommand.cpp
/// @brief 延伸命令 ext.modify.extend，取代原 ActionModifyExtend：把直线、圆弧、开放的多段线、
///        椭圆弧和样条曲线的近端延伸到边界。命令开始时有选中的实体就以它们为边界，
///        否则以视图内的实体为边界
///
/// 命令没有选项条，只在本文件里定义；工具的事件处理与延伸计算从原 Action 机械改写而来。

#include <memory>
#include <vector>

#include <QCoreApplication>
#include <QMouseEvent>

#include "BasePlaceTool.h"
#include "CommandPreview.h"
#include "ModifyCommands.h"
#include "GeInterop.h"
#include "DmArc.h"
#include "DmCircle.h"
#include "DmDocument.h"
#include "DmEllipse.h"
#include "DmLine.h"
#include "DmPolyline.h"
#include "DmSpline.h"
#include "EntityTable.h"
#include "GeometryMethods.h"
#include "HostUiService.h"
#include "HiddenSet.h"
#include "GuiDocumentView.h"
#include "IDocumentView.h"
#include "ISnapService.h"
#include "Information.h"
#include "Math2d.h"
#include "PlaceCommand.h"
#include "SelectionSet.h"
#include "Tools.h"
#include "Transaction.h"

namespace
{
/// @brief 延伸命令；交互由 ModifyExtendTool 驱动
class ModifyExtendCommand : public PlaceCommand
{
    Q_DECLARE_TR_FUNCTIONS(ModifyExtendCommand)

protected:
    std::unique_ptr<BasePlaceTool> createTool() override;
};

/// @brief 延伸工具：悬停预览延伸结果，单击延伸；可连续延伸
class ModifyExtendTool : public BasePlaceTool
{
public:
    /// @brief 交互状态
    enum Status
    {
        ChooseEntity ///< 选择实体
    };

    /// @brief 拾取实体端点侧
    enum class PickEntitySide
    {
        Begin, ///< 起始端
        End    ///< 末端
    };

    ModifyExtendTool(ModifyExtendCommand& command, DmDocument* doc, IDocumentView* view)
        : BasePlaceTool(command, doc, view)
        , m_command(command)
    {
        // 以视图内的实体为边界时，视图变化后重新收集（假视图没有 QObject，跳过）
        if (auto* guiView = qobject_cast<GuiDocumentView*>(view->asQObject()))
        {
            m_viewChanged = QObject::connect(guiView, &GuiDocumentView::viewChanged, [this]() { onViewChanged(); });
        }
        resetState();
    }

    ~ModifyExtendTool() override { QObject::disconnect(m_viewChanged); }

    std::optional<DM::CursorType> getCursor() const override { return DM::SelectCursor; }

protected:
    /// @brief 原 Action 没有按键提示
    void updateHints() override {}
    void onMouseMove(QMouseEvent* e) override;
    void onMouseRelease(QMouseEvent* e) override;
    void onFinish() override { restoreEntityUnderCursor(); }

private:
    /// @brief 回到某一状态并重新收集边界（原 init(status)）；status < 0 时结束命令
    void init(int s = ChooseEntity)
    {
        if (s < 0)
        {
            command().finish();
            return;
        }
        restart(s);
        resetState();
    }

    /// @brief 清空拾取状态，按当前选择重新确定边界
    void resetState();

    /// @brief 预览延伸时临时隐藏了光标下的实体；结束前恢复显示
    /// @details 临时隐藏在视图的临时隐藏集里，不改实体的可见性（RENDER_PLAN.md 第 4.3.9 节，P18）
    void restoreEntityUnderCursor()
    {
        if (m_entUnderCursor)
        {
            command().hidden()->remove(m_entUnderCursor);
        }
    }

    void trigger();
    PickEntitySide getEntitySide(DmEntity* e, const DmVector& pt);
    PickEntitySide getEntitySideOfLine(DmLine* e, const DmVector& pt);
    PickEntitySide getEntitySideOfArc(DmArc* e, const DmVector& pt);
    PickEntitySide getEntitySideOfPolyline(DmPolyline* e, const DmVector& pt);
    PickEntitySide getEntitySideOfEllipse(DmEllipse* e, const DmVector& pt);
    PickEntitySide getEntitySideOfSpline(DmSpline* e, const DmVector& pt);
    DmEntity* extend(DmEntity* e, PickEntitySide side);
    DmLine* extendForLine(DmLine* line, PickEntitySide side);
    DmArc* extendForArc(DmArc* arc, PickEntitySide side);
    DmPolyline* extendForPolyline(DmPolyline* poly, PickEntitySide side);
    DmEllipse* extendForEllipse(DmEllipse* ellipse, PickEntitySide side);
    DmSpline* extendForSpline(DmSpline* spline, PickEntitySide side);
    static bool isExtendableEntity(DmEntity* ent);
    void updateEntitiesInView();
    void onViewChanged();

    ModifyExtendCommand& m_command;
    QMetaObject::Connection m_viewChanged; ///< 与视图 viewChanged 信号的连接

    DmEntity* m_entToTrim = nullptr;      ///< 待延伸的实体
    DmEntity* m_entUnderCursor = nullptr; ///< 当前鼠标下的实体
    DmVector m_trimPt{false};             ///< 确认延伸时，鼠标点下的位置
    bool m_bExtendToSelect = false;       ///< 是否延伸至选择的实体

    PickEntitySide m_side = PickEntitySide::Begin; ///< 延伸的端，鼠标移动时记录同一实体端变化以减少延伸计算
    std::unique_ptr<DmEntity> m_extendedEnt;       ///< 预览时临时的延伸后的实体

    std::vector<DmEntity*> m_seleltedEnts; ///< 选择的实体，作为延伸的边界，也可以是待延伸的实体
    std::vector<DmEntity*> m_entsInView;   ///< 当前视图内的实体
};

void ModifyExtendTool::resetState()
{
    m_entToTrim = nullptr;
    m_entUnderCursor = nullptr;
    m_trimPt = DmVector(false);
    m_bExtendToSelect = false;
    m_side = PickEntitySide::Begin;
    m_extendedEnt.reset(nullptr);
    m_seleltedEnts.clear();

    // 判断是否有选择的实体
    for (auto e : command().selection()->entities())
    {
        m_seleltedEnts.emplace_back(e);
    }
    m_bExtendToSelect = m_seleltedEnts.size() > 0;
    if (!m_bExtendToSelect)
    {
        updateEntitiesInView();
    }
}

/// @brief 触发延伸操作
void ModifyExtendTool::trigger()
{
    if (m_entToTrim)
    {
        m_side = getEntitySide(m_entToTrim, m_trimPt);
        DmEntity* extendEnt = extend(m_entToTrim, m_side);
        if (extendEnt)
        {
            Transaction t(ModifyExtendCommand::tr("extend entity").toStdString(), document());
            t.start();
            document()->activeSpace()->startModify(m_entToTrim);
            (void)m_entToTrim->copyGeometryFrom(*extendEnt);
            delete extendEnt;
            extendEnt = nullptr;
            t.commit();

            HOSTUISERVICE->commandMessage(ModifyExtendCommand::tr("Extend success."));
            init();
        }
        else
        {
            HOSTUISERVICE->commandMessage(ModifyExtendCommand::tr("Entity extend failure."));
        }
    }
}

/// @brief 鼠标移动事件处理
/// @param [in] e 鼠标事件指针
void ModifyExtendTool::onMouseMove(QMouseEvent* e)
{
    DmEntity* se = snapper()->catchEntity(e);
    DmVector mouse = toDmVector(view()->toGraph(e->pos().x(), e->pos().y()));
    switch (status())
    {
    case ChooseEntity:
    {
        // 上次光标下的实体与现在不同，恢复显示
        if (m_entUnderCursor && m_entUnderCursor != se)
        {
            command().hidden()->remove(m_entUnderCursor);
        }
        // 拾取的是同一实体且延伸的边不变，不再求交
        bool needRecalculate = true;
        if (se == m_entUnderCursor && m_entUnderCursor != nullptr)
        {
            DmVector ptOnEntity = toDmVector(se->getNearestPointOnEntity(toGePoint3d(mouse)));
            auto side = getEntitySide(se, ptOnEntity);
            if (side == m_side && m_extendedEnt != nullptr)
            {
                needRecalculate = false;
            }
        }

        m_command.preview().clear();
        m_entUnderCursor = se;
        if (!needRecalculate)
        {
            m_command.preview().entities().getEntityContainer()->addEntity(m_extendedEnt->clone());
        }
        else
        {
            m_extendedEnt.reset(nullptr);
            if (nullptr != m_entUnderCursor)
            {
                if (isExtendableEntity(m_entUnderCursor))
                {
                    DmVector ptOnEntity = toDmVector(m_entUnderCursor->getNearestPointOnEntity(toGePoint3d(mouse)));
                    auto side = getEntitySide(m_entUnderCursor, ptOnEntity);
                    DmEntity* extendEnt = extend(m_entUnderCursor, side);
                    if (extendEnt)
                    {
                        command().hidden()->add(m_entUnderCursor);
                        m_command.preview().entities().addEntity(extendEnt);
                        m_extendedEnt.reset(extendEnt->clone());
                        m_side = side;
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

/// @brief 鼠标释放事件处理
/// @param [in] e 鼠标事件指针
void ModifyExtendTool::onMouseRelease(QMouseEvent* e)
{
    DmVector mouse = toDmVector(view()->toGraph(e->pos().x(), e->pos().y()));
    if (e->button() == Qt::LeftButton)
    {
        switch (status())
        {
        case ChooseEntity:
        {
            m_entToTrim = snapper()->catchEntity(e);
            if (m_entToTrim == nullptr)
            {
                HOSTUISERVICE->commandMessage(ModifyExtendCommand::tr("No Entity found."));
            }
            else
            {
                command().hidden()->remove(m_entToTrim);
                if (!isExtendableEntity(m_entToTrim))
                {
                    HOSTUISERVICE->commandMessage(ModifyExtendCommand::tr("Entity is not extendable."));
                }
                else
                {
                    DmVector ptOnEntity = toDmVector(m_entToTrim->getNearestPointOnEntity(toGePoint3d(mouse)));
                    m_trimPt = ptOnEntity;
                    trigger();
                    snapper()->deleteSnapper();
                }
            }
            break;
        }
        default:
            break;
        }
    }
    else if (e->button() == Qt::RightButton)
    {
        command().finish();
    }
}

/// @brief 计算点距离哪个端更近
/// @param [in] e 实体指针
/// @param [in] pt 参考点
/// @return 拾取的实体端点侧
ModifyExtendTool::PickEntitySide ModifyExtendTool::getEntitySide(DmEntity* e, const DmVector& pt)
{
    switch (e->getEntityType())
    {
    case DM::EntityLine:
    {
        DmLine* line = static_cast<DmLine*>(e);
        return getEntitySideOfLine(line, pt);
    }
    break;
    case DM::EntityArc:
    {
        DmArc* arc = static_cast<DmArc*>(e);
        return getEntitySideOfArc(arc, pt);
    }
    break;
    case DM::EntityPolyline:
    {
        DmPolyline* poly = static_cast<DmPolyline*>(e);
        return getEntitySideOfPolyline(poly, pt);
    }
    break;
    case DM::EntityEllipse:
    {
        DmEllipse* ellipse = static_cast<DmEllipse*>(e);
        return getEntitySideOfEllipse(ellipse, pt);
    }
    break;
    case DM::EntitySpline:
    {
        DmSpline* spline = static_cast<DmSpline*>(e);
        return getEntitySideOfSpline(spline, pt);
    }
    break;
    default:
        break;
    }
    return PickEntitySide::Begin;
}

/// @brief 计算点在直线上的哪一端更近
/// @param [in] line 直线实体指针
/// @param [in] pt 参考点
/// @return 拾取的实体端点侧
ModifyExtendTool::PickEntitySide ModifyExtendTool::getEntitySideOfLine(DmLine* line, const DmVector& pt)
{
    double d1 = toDmVector(line->getStartpoint()).distanceTo(pt);
    double d2 = toDmVector(line->getEndpoint()).distanceTo(pt);
    if (d1 <= d2)
    {
        return PickEntitySide::Begin;
    }
    else
    {
        return PickEntitySide::End;
    }
}

/// @brief 计算点在圆弧上的哪一端更近
/// @param [in] arc 圆弧实体指针
/// @param [in] pt 参考点
/// @return 拾取的实体端点侧
ModifyExtendTool::PickEntitySide ModifyExtendTool::getEntitySideOfArc(DmArc* arc, const DmVector& pt)
{
    double sAngle = arc->getStartAngle();
    double eAngle = arc->getEndAngle();
    double angle = toDmVector(arc->getCenter()).angleTo(pt);
    if (arc->isClockwise())
    {
        angle = Math2d::correctAngle(M_PI - angle);
    }
    double del1 = Math2d::correctAngle(angle - sAngle);
    double del2 = Math2d::correctAngle(eAngle - angle);
    if (del1 < del2)
    {
        return PickEntitySide::Begin;
    }
    else
    {
        return PickEntitySide::End;
    }
}

/// @brief 计算点在多段线上的哪一端更近
/// @param [in] poly 多段线实体指针
/// @param [in] pt 参考点
/// @return 拾取的实体端点侧
ModifyExtendTool::PickEntitySide ModifyExtendTool::getEntitySideOfPolyline(DmPolyline* poly, const DmVector& pt)
{
    double minDist = DM_MAXDOUBLE;
    int minDistIdx = -1;
    int segCount = poly->getSegmentCount();
    double bulge = 0.0, radius = 0.0, startAng = 0.0, endAng = 0.0;
    GePoint3d pt1, pt2, center;
    GeVector3d normal;
    const GePoint3d pt3d = toGePoint3d(pt);
    // 多段
    if (segCount > 1)
    {
        for (int i = 0; i < segCount; i++)
        {
            poly->getSegmentInfoAt(i, bulge, pt1, pt2);
            double dist = 0.0;
            if (bulge == 0.0)
            {
                DmLine line(pt1, pt2);
                dist = line.getDistanceToPoint(pt3d);
            }
            else
            {
                GeometryMethods::getArcInfo(pt1, pt2, bulge, center, radius, startAng, endAng, normal);
                DmArc arc(nullptr, ArcData(center, normal, radius, startAng, endAng));
                dist = arc.getDistanceToPoint(pt3d);
            }
            if (dist < minDist)
            {
                minDist = dist;
                minDistIdx = i;
            }
        }
        if (minDistIdx < segCount / 2)
        {
            return PickEntitySide::Begin;
        }
        else
        {
            return PickEntitySide::End;
        }
    }
    // 1个段
    else
    {
        poly->getSegmentInfoAt(0, bulge, pt1, pt2);
        if (bulge == 0.0)
        {
            DmLine line(pt1, pt2);
            return getEntitySideOfLine(&line, pt);
        }
        else
        {
            GeometryMethods::getArcInfo(pt1, pt2, bulge, center, radius, startAng, endAng, normal);
            DmArc arc(nullptr, ArcData(center, normal, radius, startAng, endAng));
            return getEntitySideOfArc(&arc, pt);
        }
    }
}

/// @brief 计算点在椭圆弧上的哪一端更近
/// @param [in] ellipse 椭圆弧实体指针
/// @param [in] pt 参考点
/// @return 拾取的实体端点侧
ModifyExtendTool::PickEntitySide ModifyExtendTool::getEntitySideOfEllipse(DmEllipse* ellipse, const DmVector& pt)
{
    // 跟圆弧一样处理
    double sAngle = ellipse->getStartAngle();
    double eAngle = ellipse->getEndAngle();
    double angle = toDmVector(ellipse->getCenter()).angleTo(pt);
    if (ellipse->isClockwise())
    {
        angle = Math2d::correctAngle(M_PI - angle);
    }
    double del1 = Math2d::correctAngle(angle - sAngle);
    double del2 = Math2d::correctAngle(eAngle - angle);
    if (del1 < del2)
    {
        return PickEntitySide::Begin;
    }
    else
    {
        return PickEntitySide::End;
    }
}

/// @brief 计算点在样条曲线上的哪一端更近
/// @param [in] e 样条曲线实体指针
/// @param [in] pt 参考点
/// @return 拾取的实体端点侧
ModifyExtendTool::PickEntitySide ModifyExtendTool::getEntitySideOfSpline(DmSpline* e, const DmVector& pt)
{
    double d1 = toDmVector(e->getStartpoint()).distanceTo(pt);
    double d2 = toDmVector(e->getEndpoint()).distanceTo(pt);
    if (d1 <= d2)
    {
        return PickEntitySide::Begin;
    }
    else
    {
        return PickEntitySide::End;
    }
}

/// @brief 执行实体延伸
/// @param [in] e 待延伸实体指针
/// @param [in] side 延伸端侧
/// @return 延伸后的新实体指针，失败返回nullptr
DmEntity* ModifyExtendTool::extend(DmEntity* e, PickEntitySide side)
{
    switch (e->getEntityType())
    {
    case DM::EntityLine:
    {
        DmLine* line = static_cast<DmLine*>(e);
        return extendForLine(line, side);
    }
    break;
    case DM::EntityArc:
    {
        DmArc* arc = static_cast<DmArc*>(e);
        return extendForArc(arc, side);
    }
    break;
    case DM::EntityPolyline:
    {
        DmPolyline* poly = static_cast<DmPolyline*>(e);
        return extendForPolyline(poly, side);
    }
    break;
    case DM::EntityEllipse:
    {
        DmEllipse* ellipse = static_cast<DmEllipse*>(e);
        return extendForEllipse(ellipse, side);
    }
    break;
    case DM::EntitySpline:
    {
        DmSpline* spline = static_cast<DmSpline*>(e);
        return extendForSpline(spline, side);
    }
    break;
    default:
        break;
    }

    return nullptr;
}

/// @brief 延伸直线
/// @param [in] line 直线实体指针
/// @param [in] side 延伸端侧
/// @return 延伸后的新直线指针，失败返回nullptr
DmLine* ModifyExtendTool::extendForLine(DmLine* line, PickEntitySide side)
{
    // 计算直线求交时需要延伸的长度
    double extLength = 0.0;
    DmVector min(false), max(false);
    if (m_bExtendToSelect)
    {
        for (auto e : m_seleltedEnts)
        {
            if (min.valid == false)
            {
                min = toDmVector(e->getMin());
                max = toDmVector(e->getMax());
            }
            else
            {
                min = DmVector::minimum(toDmVector(e->getMin()), min);
                max = DmVector::maximum(toDmVector(e->getMax()), max);
            }
        }
        min = DmVector::minimum(toDmVector(line->getMin()), min);
        max = DmVector::maximum(toDmVector(line->getMax()), max);
        extLength = 2.0 * (std::max(max.x - min.x, max.y - min.y));
    }
    else
    {
        const GeBox3d rect = view()->getViewRect();
        min = toDmVector(rect.minPoint());
        max = toDmVector(rect.maxPoint());
        extLength = 2.0 * (std::max(max.x - min.x, max.y - min.y));
    }

    // 求交
    DmVector extendPartStart{false}, extendPartEnd{false}, extendPartDir{false}; // 直线延伸部分的起终点
    const DmVector lineStart = toDmVector(line->getStartpoint());
    const DmVector lineEnd = toDmVector(line->getEndpoint());
    if (side == PickEntitySide::Begin)
    {
        extendPartDir = (lineStart - lineEnd).normalize();
        extendPartStart = lineStart;
    }
    else
    {
        extendPartDir = (lineEnd - lineStart).normalize();
        extendPartStart = lineEnd;
    }
    DmLine extendLine(toGePoint3d(extendPartStart), toGePoint3d(extendPartStart + extendPartDir * extLength));
    double minDistSquare = DM_MAXDOUBLE;
    std::vector<DmEntity*>* entsToIntersect = nullptr;
    if (m_bExtendToSelect)
    {
        entsToIntersect = &m_seleltedEnts;
    }
    else
    {
        entsToIntersect = &m_entsInView;
    }
    for (auto e : *entsToIntersect)
    {
        auto sol = toDmVectorSolutions(Information::getIntersection(&extendLine, e, true));
        for (auto pt : sol)
        {
            double distSquare = pt.squaredTo(extendPartStart);
            if (distSquare < DM_TOLERANCE) // 延伸终点在端点上
            {
                return nullptr;
            }
            if (distSquare < minDistSquare)
            {
                minDistSquare = distSquare;
                extendPartEnd = pt;
            }
        }
    }

    // 没有相交实体
    if (!extendPartEnd.valid)
    {
        return nullptr;
    }
    if (side == PickEntitySide::Begin)
    {
        return new DmLine(nullptr, toGePoint3d(extendPartEnd), toGePoint3d(lineEnd));
    }
    else
    {
        return new DmLine(nullptr, toGePoint3d(lineStart), toGePoint3d(extendPartEnd));
    }
}

/// @brief 延伸圆弧
/// @param [in] arc 圆弧实体指针
/// @param [in] side 延伸端侧
/// @return 延伸后的新圆弧指针，失败返回nullptr
DmArc* ModifyExtendTool::extendForArc(DmArc* arc, PickEntitySide side)
{
    // 获得一些参数
    const GePoint3d center3d = arc->getCenter().value_or(GePoint3d::kOrigin);
    const DmVector center = toDmVector(center3d);
    DmCircle circle(nullptr, CircleData(center3d, arc->getRadius()));
    std::vector<DmEntity*>* entsToIntersect = nullptr;
    if (m_bExtendToSelect)
    {
        entsToIntersect = &m_seleltedEnts;
    }
    else
    {
        entsToIntersect = &m_entsInView;
    }
    double startAngleNormal = arc->getStartAngleNormal();
    double endAngleNormal = arc->getEndAngleNormal();
    double sideAngle = 0.0;                // 延伸所要接近的角度
    bool isSideStart = true;               // 延伸起始角还是终止角
    double minAngleToSide = DM_MAXDOUBLE;
    DmVector extendPartEndPt(false);
    if (arc->isClockwise())
    {
        if (side == PickEntitySide::Begin)
        {
            sideAngle = endAngleNormal;
            isSideStart = false;
        }
        else
        {
            sideAngle = startAngleNormal;
            isSideStart = true;
        }
    }
    else
    {
        if (side == PickEntitySide::Begin)
        {
            sideAngle = startAngleNormal;
            isSideStart = true;
        }
        else
        {
            sideAngle = endAngleNormal;
            isSideStart = false;
        }
    }

    // 求交，获得最近的延伸点
    for (auto e : *entsToIntersect)
    {
        auto sol = toDmVectorSolutions(Information::getIntersection(&circle, e, true));
        for (auto pt : sol)
        {
            double angle = center.angleTo(pt);
            // 不考虑圆弧内或端点处的交点
            if (Math2d::isAngleBetween(angle, startAngleNormal, endAngleNormal))
            {
                continue;
            }
            double delta = std::fabs(angle - sideAngle);
            if (delta < minAngleToSide)
            {
                minAngleToSide = delta;
                extendPartEndPt = pt;
            }
        }
    }
    if (!extendPartEndPt.valid)
    {
        return nullptr;
    }

    // 构建新圆弧
    double newAngle = center.angleTo(extendPartEndPt);
    DmArc* newArc = nullptr;
    if (isSideStart)
    {
        newArc = new DmArc(nullptr, ArcData(center3d, GeVector3d::kZAxis, arc->getRadius(), newAngle, endAngleNormal));
    }
    else
    {
        newArc = new DmArc(nullptr, ArcData(center3d, GeVector3d::kZAxis, arc->getRadius(), startAngleNormal, newAngle));
    }
    if (arc->isClockwise())
    {
        newArc->setClockwise(true);
    }
    return newArc;
}

/// @brief 延伸多段线
/// @param [in] poly 多段线实体指针
/// @param [in] side 延伸端侧
/// @return 延伸后的新多段线指针，失败返回nullptr
DmPolyline* ModifyExtendTool::extendForPolyline(DmPolyline* poly, PickEntitySide side)
{
    int segCount = poly->getSegmentCount();
    double bulge = 0.0, radius = 0.0, startAng = 0.0, endAng = 0.0;
    GePoint3d pt1, pt2, center;
    GeVector3d normal;
    int modifiedSegIndex = 0;
    // 多段
    if (segCount > 1)
    {
        if (side == PickEntitySide::Begin)
        {
            poly->getSegmentInfoAt(0, bulge, pt1, pt2);
            modifiedSegIndex = 0;
        }
        else
        {
            poly->getSegmentInfoAt(segCount - 1, bulge, pt1, pt2);
            modifiedSegIndex = segCount - 1;
        }
    }
    // 1个段
    else
    {
        poly->getSegmentInfoAt(0, bulge, pt1, pt2);
        modifiedSegIndex = 0;
    }

    // 根据不同情况设置data
    auto data = poly->getData();
    // 延伸直线
    if (bulge == 0.0)
    {
        DmLine line(pt1, pt2);
        std::unique_ptr<DmLine> newLine(extendForLine(&line, side));
        if (newLine != nullptr)
        {
            if (modifiedSegIndex == 0)
            {
                if (side == PickEntitySide::Begin)
                {
                    data.setVertexAt(0, newLine->getStartpoint().value_or(GePoint3d::kOrigin));
                }
                else
                {
                    data.setVertexAt(1, newLine->getEndpoint().value_or(GePoint3d::kOrigin));
                }
            }
            else
            {
                data.setVertexAt(data.getVertexCount() - 1, newLine->getEndpoint().value_or(GePoint3d::kOrigin));
            }
        }
        else
        {
            return nullptr;
        }
    }
    // 延伸圆弧
    else
    {
        GeometryMethods::getArcInfo(pt1, pt2, bulge, center, radius, startAng, endAng, normal);
        DmArc arc(nullptr, ArcData(center, normal, radius, startAng, endAng));
        std::unique_ptr<DmArc> newArc(extendForArc(&arc, side));
        if (newArc != nullptr)
        {
            if (modifiedSegIndex == 0)
            {
                if (side == PickEntitySide::Begin)
                {
                    data.setVertexAt(0, newArc->getStartpoint().value_or(GePoint3d::kOrigin));
                }
                else
                {
                    data.setVertexAt(1, newArc->getEndpoint().value_or(GePoint3d::kOrigin));
                }
                auto bulges = data.getBulges();
                bulges.at(0) = newArc->getBulge();
                data.setBulges(bulges);
            }
            else
            {
                data.setVertexAt(data.getVertexCount() - 1, newArc->getEndpoint().value_or(GePoint3d::kOrigin));
                auto bulges = data.getBulges();
                bulges.at(bulges.size() - 1) = newArc->getBulge();
                data.setBulges(bulges);
            }
        }
        else
        {
            return nullptr;
        }
    }

    // 构造新多段线
    DmPolyline* newPloy = new DmPolyline(nullptr, data);
    newPloy->update();
    return newPloy;
}

/// @brief 延伸椭圆弧
/// @param [in] ellipse 椭圆弧实体指针
/// @param [in] side 延伸端侧
/// @return 延伸后的新椭圆弧指针，失败返回nullptr
DmEllipse* ModifyExtendTool::extendForEllipse(DmEllipse* ellipse, PickEntitySide side)
{
    // 与圆弧类似处理
    // 获得一些参数
    const GePoint3d center3d = ellipse->getCenter().value_or(GePoint3d::kOrigin);
    const DmVector center = toDmVector(center3d);
    DmEllipse fullEllipse(nullptr, EllipseData(center3d, ellipse->getMajorP(), ellipse->getNormal(), ellipse->getRatio(), true, 0.0, M_PI * 2.0));
    std::vector<DmEntity*>* entsToIntersect = nullptr;
    if (m_bExtendToSelect)
    {
        entsToIntersect = &m_seleltedEnts;
    }
    else
    {
        entsToIntersect = &m_entsInView;
    }
    double startParamNormal = ellipse->getStartParamNormal();
    double endParamNormal = ellipse->getEndParamNormal();
    double sideParam = 0.0;                // 延伸所要接近的参数
    bool isSideStart = true;               // 延伸起始参数还是终止参数
    double minParamToSide = DM_MAXDOUBLE;
    DmVector extendPartEndPt(false);
    if (ellipse->isClockwise())
    {
        if (side == PickEntitySide::Begin)
        {
            sideParam = endParamNormal;
            isSideStart = false;
        }
        else
        {
            sideParam = startParamNormal;
            isSideStart = true;
        }
    }
    else
    {
        if (side == PickEntitySide::Begin)
        {
            sideParam = startParamNormal;
            isSideStart = true;
        }
        else
        {
            sideParam = endParamNormal;
            isSideStart = false;
        }
    }

    // 求交，获得最近的延伸点
    for (auto e : *entsToIntersect)
    {
        auto sol = toDmVectorSolutions(Information::getIntersection(&fullEllipse, e, true));
        for (auto pt : sol)
        {
            double angle = center.angleTo(pt);
            double param = fullEllipse.getParam(angle);
            // 不考虑圆弧内或端点处的交点
            if (Math2d::isAngleBetween(param, startParamNormal, endParamNormal))
            {
                continue;
            }
            double delta = std::fabs(param - sideParam);
            if (delta < minParamToSide)
            {
                minParamToSide = delta;
                extendPartEndPt = pt;
            }
        }
    }
    if (!extendPartEndPt.valid)
    {
        return nullptr;
    }

    // 构建新椭圆弧
    double newAngle = center.angleTo(extendPartEndPt);
    double newParam = fullEllipse.getParam(newAngle);
    DmEllipse* newEllipse = nullptr;
    if (isSideStart)
    {
        newEllipse = new DmEllipse(nullptr, EllipseData(center3d, ellipse->getMajorP(), GeVector3d::kZAxis, ellipse->getRatio(), false, newParam, endParamNormal));
    }
    else
    {
        newEllipse = new DmEllipse(nullptr, EllipseData(center3d, ellipse->getMajorP(), GeVector3d::kZAxis, ellipse->getRatio(), false, startParamNormal, newParam));
    }
    if (ellipse->isClockwise())
    {
        newEllipse->setClockwise(true);
    }
    return newEllipse;
}

/// @brief 延伸样条曲线
/// @param [in] spline 样条曲线实体指针
/// @param [in] side 延伸端侧
/// @return 延伸后的新样条曲线指针，失败返回nullptr
DmSpline* ModifyExtendTool::extendForSpline(DmSpline* spline, PickEntitySide side)
{
    // 获得端点及端点方向
    DmVector beginPt(false);
    DmVector dir(false);
    double t1 = 0.0, t2 = 0.0;
    spline->getDomainOfDefinition(t1, t2);
    if (side == ModifyExtendTool::PickEntitySide::Begin)
    {
        beginPt = toDmVector(spline->getStartpoint());
        dir = -toDmVector(spline->derivative(t1)).normalize(); // 切向的反向
    }
    else
    {
        beginPt = toDmVector(spline->getEndpoint());
        dir = toDmVector(spline->derivative(t2)).normalize();
    }

    // 构造直线并与其他实体求交（与extendForLine相似）
    double extLength = 0.0;
    DmVector min(false), max(false);
    if (m_bExtendToSelect)
    {
        for (auto e : m_seleltedEnts)
        {
            if (min.valid == false)
            {
                min = toDmVector(e->getMin());
                max = toDmVector(e->getMax());
            }
            else
            {
                min = DmVector::minimum(toDmVector(e->getMin()), min);
                max = DmVector::maximum(toDmVector(e->getMax()), max);
            }
        }
        min = DmVector::minimum(beginPt, min);
        max = DmVector::maximum(beginPt, max);
        extLength = 2.0 * (std::max(max.x - min.x, max.y - min.y));
    }
    else
    {
        const GeBox3d rect = view()->getViewRect();
        min = toDmVector(rect.minPoint());
        max = toDmVector(rect.maxPoint());
        extLength = 2.0 * (std::max(max.x - min.x, max.y - min.y));
    }

    // 求交
    DmVector extendPartStart = beginPt, extendPartEnd{false}, extendPartDir = dir; // 与extendForLine不同处
    DmLine extendLine(toGePoint3d(extendPartStart), toGePoint3d(extendPartStart + extendPartDir * extLength));
    double minDistSquare = DM_MAXDOUBLE;
    std::vector<DmEntity*>* entsToIntersect = nullptr;
    if (m_bExtendToSelect)
    {
        entsToIntersect = &m_seleltedEnts;
    }
    else
    {
        entsToIntersect = &m_entsInView;
    }
    for (auto e : *entsToIntersect)
    {
        auto sol = toDmVectorSolutions(Information::getIntersection(&extendLine, e, true));
        for (auto pt : sol)
        {
            double distSquare = pt.squaredTo(extendPartStart);
            if (distSquare < DM_TOLERANCE) // 延伸终点在端点上
            {
                return nullptr;
            }
            if (distSquare < minDistSquare)
            {
                minDistSquare = distSquare;
                extendPartEnd = pt;
            }
        }
    }
    // 没有相交实体
    if (!extendPartEnd.valid)
    {
        return nullptr;
    }

    // 由求出的最近交点与起点构造直线，与原样条线合并
    DmSpline* addSpline = DmSpline::createSplineWithTwoPoints(toGePoint3d(beginPt), toGePoint3d(extendPartEnd), spline->getDegree());
    std::shared_ptr<DmSpline> addSpline_sptr(addSpline);
    DmSpline* combinedSpline = nullptr;
    DmSpline::combineTwoSplines(spline, addSpline, combinedSpline);

    return combinedSpline;
}

/// @brief 判断实体是否可被延伸
/// @param [in] ent 实体指针
/// @return 可延伸返回true，否则返回false
bool ModifyExtendTool::isExtendableEntity(DmEntity* ent)
{
    if (ent->isLocked() || !ent->isVisible())
    {
        return false;
    }
    switch (ent->getEntityType())
    {
    case DM::EntityArc:
    case DM::EntityLine:
        return true;
    case DM::EntityPolyline:
    {
        DmPolyline* poly = static_cast<DmPolyline*>(ent);
        if (poly->isClosed())
        {
            return false;
        }
        else
        {
            return true;
        }
    }
    case DM::EntityEllipse:
    {
        DmEllipse* ellipse = static_cast<DmEllipse*>(ent);
        if (ellipse->isClosed())
        {
            return false;
        }
        else
        {
            return true;
        }
    }
    case DM::EntitySpline:
    {
        DmSpline* spline = static_cast<DmSpline*>(ent);
        if (spline->isClosed())
        {
            return false;
        }
        else
        {
            return true;
        }
    }
    default:
        return false;
    }
    return false;
}

/// @brief 更新当前视图内的实体列表
void ModifyExtendTool::updateEntitiesInView()
{
    m_entsInView.clear();
    const GeBox3d rect = view()->getViewRect();
    document()->searchEntities(rect.minPoint(), rect.maxPoint(), m_entsInView);
}

/// @brief 视图变化后重新收集视图内的实体（原 slotViewChanged）
void ModifyExtendTool::onViewChanged()
{
    if (!m_bExtendToSelect)
    {
        updateEntitiesInView();
    }
}

std::unique_ptr<BasePlaceTool> ModifyExtendCommand::createTool()
{
    return std::make_unique<ModifyExtendTool>(*this, document(), view());
}

}  // namespace

ExclusiveCommandFactory ModifyCommands::extend()
{
    return exclusiveCommandFactory<ModifyExtendCommand>();
}
