/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This file is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file Snapper.cpp
/// @brief 画布鼠标捕捉功能的实现，包括多种捕捉模式和实体捕获

#include <cmath>
#include <QMouseEvent>
#include "Snapper.h"
#include "ScopedTimer.h"

#include "DmPoint.h"
#include "DmCircle.h"
#include "DmLine.h"
#include "HostUiService.h"
#include "IDocumentView.h"
#include "GuiGrid.h"
#include "DmSettings.h"
#include "GuiCoordinateEvent.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "DmPen.h"
#include "Debug.h"
#include "GeInterop.h"
#include "Information.h"

// 禁用所有捕捉模式
SnapMode const& SnapMode::clear()
{
    snapIntersection = false;
    snapOnEntity = false;
    snapCenter = false;
    snapMiddle = false;
    snapEndpoint = false;
    snapGrid = false;
    snapFree = false;
    snapAngle = false;
    snapSubsection = false;

    restriction = DM::RestrictNothing;

    return *this;
}

bool SnapMode::operator==(SnapMode const& rhs) const
{
    return snapIntersection == rhs.snapIntersection
        && snapOnEntity == rhs.snapOnEntity
        && snapCenter == rhs.snapCenter
        && snapMiddle == rhs.snapMiddle
        && snapSubsection == rhs.snapSubsection
        && snapEndpoint == rhs.snapEndpoint
        && snapGrid == rhs.snapGrid
        && snapFree == rhs.snapFree
        && restriction == rhs.restriction
        && snapAngle == rhs.snapAngle;
}

// 将模式捕捉转换为整数
unsigned int SnapMode::toInt(const SnapMode& s)
{
    uint ret = 0;

    if (s.snapIntersection) { ret |= SnapMode::SnapIntersection; }
    if (s.snapOnEntity)     { ret |= SnapMode::SnapOnEntity; }
    if (s.snapCenter)       { ret |= SnapMode::SnapCenter; }
    if (s.snapMiddle)       { ret |= SnapMode::SnapMiddle; }
    if (s.snapSubsection)   { ret |= SnapMode::SnapSubsection; }
    if (s.snapEndpoint)     { ret |= SnapMode::SnapEndpoint; }
    if (s.snapGrid)         { ret |= SnapMode::SnapGrid; }
    if (s.snapFree)         { ret |= SnapMode::SnapFree; }
    if (s.snapAngle)        { ret |= SnapMode::SnapAngle; }

    switch (s.restriction)
    {
    case DM::RestrictHorizontal:
        ret |= SnapMode::RestrictHorizontal;
        break;
    case DM::RestrictVertical:
        ret |= SnapMode::RestrictVertical;
        break;
    case DM::RestrictOrthogonal:
        ret |= SnapMode::RestrictOrthogonal;
        break;
    default:
        break;
    }

    return ret;
}

// 将整数转换为枚举型
SnapMode SnapMode::fromInt(unsigned int ret)
{
    SnapMode s;

    if (SnapMode::SnapIntersection & ret) { s.snapIntersection = true; }
    if (SnapMode::SnapOnEntity & ret) { s.snapOnEntity = true; }
    if (SnapMode::SnapCenter & ret) { s.snapCenter = true; }
    if (SnapMode::SnapMiddle & ret) { s.snapMiddle = true; }
    if (SnapMode::SnapSubsection & ret) { s.snapSubsection = true; }
    if (SnapMode::SnapEndpoint & ret) { s.snapEndpoint = true; }
    if (SnapMode::SnapGrid & ret) { s.snapGrid = true; }
    if (SnapMode::SnapFree & ret) { s.snapFree = true; }
    if (SnapMode::SnapAngle & ret) { s.snapAngle = true; }

    switch (SnapMode::RestrictOrthogonal & ret)
    {
    case SnapMode::RestrictHorizontal:
        s.restriction = DM::RestrictHorizontal;
        break;
    case SnapMode::RestrictVertical:
        s.restriction = DM::RestrictVertical;
        break;
    case SnapMode::RestrictOrthogonal:
        s.restriction = DM::RestrictOrthogonal;
        break;
    default:
        s.restriction = DM::RestrictNothing;
        break;
    }

    return s;
}

struct Snapper::ImpData
{
    std::optional<GePoint3d> snapCoord;
    std::optional<GePoint3d> snapSpot;
    SnapResultType snapResult = SnapResultType::SnapNone;
};


Snapper::Snapper(DmDocument* doc, IDocumentView* docView)
    : pDocument(doc)
    , docView(docView)
    , m_pImpData(new ImpData())
{}

Snapper::~Snapper()
{
}

void Snapper::init()
{
    this->snapMode = docView->getDefaultSnapMode();
    keyEntity = nullptr;
    m_pImpData->snapSpot.reset();
    m_pImpData->snapCoord.reset();
    m_pImpData->snapResult = SnapResultType::SnapNone;
    snapDistance = 1.0;

    snapRange = getSnapRange();
}

void Snapper::finish()
{
    finished = true;
    deleteSnapper();
}

void Snapper::resetOrthogonal()
{
    m_orthogonalPoint = GePoint3d::kOrigin;
    docView->setOrthogonalZero(GePoint3d::kOrigin);
}

DmEntity* Snapper::getKeyEntity() const
{
    return keyEntity;
}

void Snapper::setSnapMode(const SnapMode& snapMode)
{
    this->snapMode = snapMode;
    HOSTUISERVICE->requestSnapMiddleOptions(snapSubsectionPts, snapMode.snapSubsection);
}

SnapMode const* Snapper::getSnapMode() const
{
    return &this->snapMode;
}

SnapMode* Snapper::getSnapMode()
{
    return &this->snapMode;
}

SnapResultType Snapper::getSnapResult() const
{
    return m_pImpData->snapResult;
}

std::optional<GePoint3d> Snapper::getSnapSpot() const
{
    return m_pImpData->snapSpot;
}

std::optional<GePoint3d> Snapper::getSnapCoord() const
{
    return m_pImpData->snapCoord;
}

void Snapper::setSnapRestriction(DM::SnapRestriction)
{
}

// get current mouse coordinates
GePoint3d Snapper::snapFree(QMouseEvent* e)
{
    if (!e)
    {
        return GePoint3d::kOrigin;
    }
    const GePoint3d pt = docView->toGraph(e->pos().x(), e->pos().y());
    m_pImpData->snapSpot = pt;
    m_pImpData->snapCoord = pt;
    return pt;
}

/// @brief 使用当前捕捉模式捕捉到图形中的坐标
/// @param e 鼠标事件
/// @return 鼠标事件点的坐标
GePoint3d Snapper::snapPoint(QMouseEvent* e)
{
    m_pImpData->snapSpot.reset();
    m_pImpData->snapResult = SnapResultType::SnapNone;
    std::optional<GePoint3d> t;

    if (!e)
    {
        return GePoint3d::kOrigin;
    }

    snapFree(e);

    const GePoint3d mouseCoord = docView->toGraph(e->pos().x(), e->pos().y());
    double ds2Min = DM_MAXDOUBLE * DM_MAXDOUBLE;

    if (this->snapMode.snapEndpoint)
    {
        t = snapEndpoint(mouseCoord);
        if (t.has_value())
        {
            const double ds2 = mouseCoord.distance2dSqTo(*t);
            if (ds2 < ds2Min)
            {
                ds2Min = ds2;
                m_pImpData->snapSpot = *t;
                m_pImpData->snapResult = SnapResultType::SnapEndpoint;
            }
        }
    }
    if (this->snapMode.snapCenter)
    {
        t = snapCenter(mouseCoord);
        if (t.has_value())
        {
            const double ds2 = mouseCoord.distance2dSqTo(*t);
            if (ds2 < ds2Min)
            {
                ds2Min = ds2;
                m_pImpData->snapSpot = *t;
                m_pImpData->snapResult = SnapResultType::SnapCenter;
            }
        }
    }
    if (this->snapMode.snapMiddle)
    {
        t = snapMiddle(mouseCoord);
        if (t.has_value())
        {
            const double ds2 = mouseCoord.distance2dSqTo(*t);
            if (ds2 < ds2Min)
            {
                ds2Min = ds2;
                m_pImpData->snapSpot = *t;
                m_pImpData->snapResult = SnapResultType::SnapMiddle;
            }
        }
    }
    if (this->snapMode.snapSubsection)
    {
        // this is still brutal force
        // todo: accept value from widget UISnapMiddleOptions
        HOSTUISERVICE->requestSnapMiddleOptions(snapSubsectionPts, this->snapMode.snapSubsection);
        t = snapSubsection(mouseCoord);
        if (t.has_value())
        {
            const double ds2 = mouseCoord.distance2dSqTo(*t);
            if (ds2 < ds2Min)
            {
                ds2Min = ds2;
                m_pImpData->snapSpot = *t;
                m_pImpData->snapResult = SnapResultType::SnapSubsection;
            }
        }
    }
    if (this->snapMode.snapIntersection)
    {
        t = snapIntersection(mouseCoord);
        if (t.has_value())
        {
            const double ds2 = mouseCoord.distance2dSqTo(*t);
            if (ds2 < ds2Min)
            {
                ds2Min = ds2;
                m_pImpData->snapSpot = *t;
                m_pImpData->snapResult = SnapResultType::SnapIntersection;
            }
        }
    }

    if (this->snapMode.snapOnEntity)
    {
        t = snapOnEntity(mouseCoord);
        if (t.has_value())
        {
            const double ds2 = mouseCoord.distance2dSqTo(*t);
            if (ds2 < ds2Min)
            {
                ds2Min = ds2;
                m_pImpData->snapSpot = *t;
                m_pImpData->snapResult = SnapResultType::SnapOnEntity;
            }
        }
    }

    if (this->snapMode.snapGrid)
    {
        t = snapGrid(mouseCoord);
        if (t.has_value())
        {
            const double ds2 = mouseCoord.distance2dSqTo(*t);
            if (ds2 < ds2Min)
            {
                m_pImpData->snapSpot = *t;
                m_pImpData->snapResult = SnapResultType::SnapGrid;
            }
        }
    }

    // 根据距离判断是否设置鼠标捕捉点到指定目标点
    GePoint3d currentSpot = m_pImpData->snapSpot.value_or(mouseCoord);
    const GeVector3d ds = mouseCoord - currentSpot;
    const double snapDis = docView->toGraphDX(ADSORPTIONDISTANCE);
    if (fabs(ds.x) > fabs(snapDis) || fabs(ds.y) > fabs(snapDis))
    {
        currentSpot = mouseCoord;
        m_pImpData->snapSpot = currentSpot;
        m_pImpData->snapResult = SnapResultType::SnapNone;
    }

    // 极轴 0度90度180度270度捕捉模式
    const GePoint3d zeroPoint = docView->getOrthogonalZero();
    const GePoint3d vpv(zeroPoint.x, currentSpot.y);
    const GePoint3d vph(currentSpot.x, zeroPoint.y);
    switch (this->snapMode.restriction)
    {
    case DM::RestrictOrthogonal:
        if (m_orthogonalPoint.x > -0.000001 && m_orthogonalPoint.x < 0.000001 && m_orthogonalPoint.y > -0.000001 && m_orthogonalPoint.y < 0.000001)
        {
            if (fabs(ds.x) > fabs(snapDis) || fabs(ds.y) > fabs(snapDis))
            {
                m_pImpData->snapCoord = mouseCoord;
            }
            else
            {
                m_pImpData->snapCoord = currentSpot;
            }
        }
        else
        {
            m_pImpData->snapCoord = (mouseCoord.distanceTo(vpv) < mouseCoord.distanceTo(vph)) ? vpv : vph;
        }
        m_orthogonalPoint = zeroPoint;
        break;
    case DM::RestrictHorizontal:
        m_pImpData->snapCoord = vph;
        break;
    case DM::RestrictVertical:
        m_pImpData->snapCoord = vpv;
        break;
    default:
        m_pImpData->snapCoord = currentSpot;
        break;
    }

    snapPoint(currentSpot, false);

    return m_pImpData->snapCoord.value_or(mouseCoord);
}

/// @brief 手动设置捕捉点
/// @param coord 坐标
/// @param setSpot 是否设置捕捉点
/// @return 坐标
GePoint3d Snapper::snapPoint(const GePoint3d& coord, bool setSpot)
{
    m_pImpData->snapSpot = coord;
    if (setSpot)
    {
        m_pImpData->snapCoord = coord;
    }
    drawSnapper();
    const GePoint3d snapCoord = m_pImpData->snapCoord.value_or(coord);
    const GeVector3d rel = snapCoord - docView->getRelativeZero();
    HOSTUISERVICE->updateCoordinateWidget(toDmVector(snapCoord), toDmVector(rel));
    return coord;
}

double Snapper::getSnapRange() const
{
    if (docView)
    {
        return (docView->getGrid()->getCellVector() * 0.5).length2d();
    }

    constexpr double DEFAULT_SNAP_RANGE = 20.;
    return DEFAULT_SNAP_RANGE;
}

void Snapper::getAdsorptionExtentOfPoint(const GePoint3d& pt, GePoint3d& min, GePoint3d& max)
{
    const GeVector3d factor = docView->getFactor();
    const double xTol = ADSORPTIONDISTANCE * factor.x;
    const double yTol = ADSORPTIONDISTANCE * factor.y;
    min.x = pt.x - xTol;
    min.y = pt.y - yTol;
    max.x = pt.x + xTol;
    max.y = pt.y + yTol;
}

void Snapper::getCatchExtentOfPoint(const GePoint3d& pt, GePoint3d& min, GePoint3d& max)
{
    const GeVector3d factor = docView->getFactor();
    const double xTol = CATCH_ENTITY_DISTANCE * factor.x;
    const double yTol = CATCH_ENTITY_DISTANCE * factor.y;
    min.x = pt.x - xTol;
    min.y = pt.y - yTol;
    max.x = pt.x + xTol;
    max.y = pt.y + yTol;
}

/// @brief 捕捉到自由坐标
/// @param coord 鼠标坐标
/// @return 点坐标
GePoint3d Snapper::snapFree(const GePoint3d& coord)
{
    keyEntity = nullptr;
    return coord;
}

std::optional<GePoint3d> Snapper::snapEndpoint(const GePoint3d& coord)
{
    std::function<std::optional<GePoint3d>(DmEntity*, const GePoint3d&, double*)> func =
        [](DmEntity* e, const GePoint3d& pt, double* dist)
    {
        return e->getNearestEndpoint(pt, dist);
    };
    return snapByFunc(coord, func);
}

/// @brief 捕捉到栅格点
/// @param coord 鼠标坐标
/// @return 点坐标
std::optional<GePoint3d> Snapper::snapGrid(const GePoint3d& coord)
{
    return docView->getGrid()->snapGrid(coord);
}

std::optional<GePoint3d> Snapper::snapOnEntity(const GePoint3d& coord)
{
    std::function<std::optional<GePoint3d>(DmEntity*, const GePoint3d&, double*)> func =
        [=](DmEntity* e, const GePoint3d& pt, double* dist)
    {
        return e->getNearestPointOnEntity(pt, true, dist, &keyEntity);
    };
    return snapByFunc(coord, func);
}

std::optional<GePoint3d> Snapper::snapCenter(const GePoint3d& coord)
{
    std::function<std::optional<GePoint3d>(DmEntity*, const GePoint3d&, double*)> func =
        [](DmEntity* e, const GePoint3d& pt, double* dist)
    {
        return e->getNearestCenter(pt, dist);
    };
    return snapByFunc(coord, func);
}

std::optional<GePoint3d> Snapper::snapMiddle(const GePoint3d& coord)
{
    std::function<std::optional<GePoint3d>(DmEntity*, const GePoint3d&, double*)> func =
        [](DmEntity* e, const GePoint3d& pt, double* dist)
    {
        return e->getNearestMiddle(pt, dist, 1);
    };
    return snapByFunc(coord, func);
}

std::optional<GePoint3d> Snapper::snapSubsection(const GePoint3d& coord)
{
    // 关于传递成员变量，参考：https://www.cnblogs.com/yajiu/p/15693724.html
    std::function<std::optional<GePoint3d>(DmEntity*, const GePoint3d&, double*)> func =
        [=](DmEntity* e, const GePoint3d& pt, double* dist)
    {
        return e->getNearestMiddle(pt, dist, snapSubsectionPts - 1);
    };
    return snapByFunc(coord, func);
}

std::optional<GePoint3d> Snapper::snapIntersection(const GePoint3d& coord)
{
    // 获得鼠标包围框相交的实体
    GePoint3d min;
    GePoint3d max;
    std::vector<DmEntity*> ents;
    getAdsorptionExtentOfPoint(coord, min, max);
    pDocument->searchEntities(min, max, ents);

    // 从中过滤出最近的（子）实体
    double minDist = DM_MAXDOUBLE;      // minimum measured distance
    double curDist;                     // currently measured distance
    DmEntity* closestEntity = nullptr;    // closest entity found
    DmEntity* subEntity = nullptr;
    for (auto e : ents)
    {
        curDist = e->getDistanceToPoint(coord, &subEntity, DM::ResolveAllButTextImage);
        if (curDist <= minDist)
        {
            closestEntity = subEntity;
            minDist = curDist;
        }
    }
    if (!closestEntity)
    {
        return std::nullopt;
    }

    //用最近的子实体与其他实体求交
    DmEntityGroup ec(false);
    for (auto e : ents)
    {
        ec.addEntity(e);
    }
    minDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> closestPoint;
    GeVectorSolutions sol;
    for (DmEntity* en : ec)
    {
        if (!en->isVisible())
        {
            continue;
        }
        sol = Information::getIntersection(closestEntity, en, true);

        const std::optional<GePoint3d> point = sol.getClosest(coord, &curDist, nullptr);
        if (point.has_value() && curDist < minDist)
        {
            closestPoint = point;
            minDist = curDist;
        }
    }
    return closestPoint;
}

/// @brief 将给定坐标修正到当前相对零点的0/90/180/270度方向
/// @param coord 原始坐标
/// @return 修正后的坐标
GePoint3d Snapper::restrictOrthogonal(const GePoint3d& coord)
{
    const GePoint3d rz = docView->getRelativeZero();
    GePoint3d ret(coord);

    const GePoint3d retx(rz.x, ret.y);
    const GePoint3d rety(ret.x, rz.y);

    if (retx.distanceTo(ret) > rety.distanceTo(ret))
    {
        ret = rety;
    }
    else
    {
        ret = retx;
    }

    return ret;
}

/// @brief 将给定坐标修正到当前相对零点的0/180度方向
/// @param coord 原始坐标
/// @return 修正后的坐标
GePoint3d Snapper::restrictHorizontal(const GePoint3d& coord)
{
    const GePoint3d rz = docView->getRelativeZero();
    return GePoint3d(coord.x, rz.y);
}

/// @brief 将给定坐标修正到当前相对零点的90/270度方向
/// @param coord 原始坐标
/// @return 修正后的坐标
GePoint3d Snapper::restrictVertical(const GePoint3d& coord)
{
    const GePoint3d rz = docView->getRelativeZero();
    return GePoint3d(rz.x, coord.y);
}

DmEntity* Snapper::catchEntity(const GePoint3d& pos, DM::ResolveLevel level)
{
    // 拾取耗时埋点，默认关闭，见 ScopedTimer.h
    YICAD_SCOPED_TIMER(yicad::counters::catchEntity());

    // 获得鼠标包围框相交的实体
    GePoint3d min;
    GePoint3d max;
    std::vector<DmEntity*> ents;
    getCatchExtentOfPoint(pos, min, max);
    if (level == DM::ResolveNone)
    {
        pDocument->searchEntities(min, max, ents, false, false);
    }
    else
    {
        pDocument->searchEntities(min, max, ents, true);
    }

    // 从中过滤出最近的（子）实体
    double minDist = DM_MAXDOUBLE;      // minimum measured distance
    double curDist = 0.0;                     // currently measured distance
    DmEntity* closestEntity = nullptr;    // closest entity found
    DmEntity* subEntity = nullptr;
    for (auto e : ents)
    {
        curDist = e->getDistanceToPoint(pos, &subEntity, level);
        if (curDist <= minDist)
        {
            if (level == DM::ResolveAll || level == DM::ResolveAllButTextImage)
            {
                closestEntity = subEntity;
            }
            else
            {
                closestEntity = e;
            }
            minDist = curDist;
        }
    }
    if (closestEntity && minDist < max.x - min.x)
    {
        return closestEntity;
    }
    else
    {
        return nullptr;
    }
}

DmEntity* Snapper::catchEntity(const GePoint3d& pos, DM::EntityType enType, DM::ResolveLevel level)
{
    // 拾取耗时埋点，默认关闭，见 ScopedTimer.h
    YICAD_SCOPED_TIMER(yicad::counters::catchEntity());

    // 获得鼠标包围框相交的实体
    GePoint3d min;
    GePoint3d max;
    std::vector<DmEntity*> ents;
    getCatchExtentOfPoint(pos, min, max);
    if (level == DM::ResolveNone)
    {
        pDocument->searchEntities(min, max, ents, false, false);
    }
    else
    {
        pDocument->searchEntities(min, max, ents, true);
    }

    // 从中过滤出指定类型的实体
    DmEntityGroup ec(false);
    for (auto en : ents)
    {
        if (en && en->getEntityType() == enType)
        {
            ec.addEntity(en);
        }
    }
    if (ec.size() == 0)
    {
        return nullptr;
    }

    //从中选择最近的
    double dist(0.0);
    DmEntity* entity = ec.getNearestEntity(pos, &dist, DM::ResolveNone);

    if (entity && dist < max.x - min.x)
    {
        return entity;
    }
    else
    {
        return nullptr;
    }
}

DmEntity* Snapper::catchEntity(QMouseEvent* e, DM::ResolveLevel level)
{
    return catchEntity(GePoint3d(docView->toGraphX(e->pos().x()), docView->toGraphY(e->pos().y())), level);
}

DmEntity* Snapper::catchEntity(QMouseEvent* e, DM::EntityType enType, DM::ResolveLevel level)
{
    return catchEntity(GePoint3d(docView->toGraphX(e->pos().x()), docView->toGraphY(e->pos().y())), enType, level);
}

DmEntity* Snapper::catchEntity(QMouseEvent* e, const EntityTypeList& enTypeList, DM::ResolveLevel level)
{
    DmEntity* pten = nullptr;
    const GePoint3d coord(docView->toGraphX(e->pos().x()), docView->toGraphY(e->pos().y()));
    switch (enTypeList.size())
    {
    case 0:
        return catchEntity(coord, level);
    default:
    {
        DmEntityGroup ec(false);
        for (auto t0 : enTypeList)
        {
            DmEntity* en = catchEntity(coord, t0, level);
            if (en) { ec.addEntity(en); }
        }
        if (ec.size() > 0)
        {
            ec.getDistanceToPoint(coord, &pten, DM::ResolveNone);
            return pten;
        }
    }
    }
    return nullptr;
}

void Snapper::suspend()
{
    m_pImpData->snapSpot.reset();
    m_pImpData->snapCoord.reset();
}

void Snapper::resume()
{
    drawSnapper();
}

// Hides the snapper options. Default implementation does nothing.
void Snapper::hideOptions()
{
    // not used any more, will be removed
}

// Shows the snapper options. Default implementation does nothing.
void Snapper::showOptions()
{
    // not used any more, will be removed
}

/// @brief 从画布上去掉捕捉标记：标记由画布按当前捕捉结果每帧画在叠加层里，这里只要求重画
void Snapper::deleteSnapper()
{
    if (docView)
    {
        docView->redraw();
    }
}

// 创建捕捉指示器
void Snapper::drawSnapper()
{
    docView->redraw();
}

/// @brief 将当前坐标按角度捕捉到参考点的指定角度增量上，实现极轴追踪功能
/// @param [in] currentCoord 当前鼠标坐标
/// @param [in] referenceCoord 参考点坐标（角度捕捉的基准点）
/// @param [in] angularResolution 角度分辨率（度数），通常为 15°
/// @return 角度捕捉后的坐标点；若同时开启了实体捕捉，返回该角度射线与最近实体的虚拟交点
GePoint3d Snapper::snapToAngle(const GePoint3d& currentCoord, const GePoint3d& referenceCoord, const double angularResolution)
{
    // 已有正交/水平/垂直限制或网格捕捉时，不叠加角度捕捉，直接返回当前坐标
    if (this->snapMode.restriction != DM::RestrictNothing || this->snapMode.snapGrid)
    {
        return currentCoord;
    }

    // 计算参考点到当前坐标的角度，量化到最近的 angularResolution 倍数
    double angle = (currentCoord - referenceCoord).angle2d() * 180.0 / M_PI;
    angle -= remainder(angle, angularResolution);
    angle *= M_PI / 180.;
    // 保持原始距离不变，以量化后的角度重建坐标点
    const GePoint3d res = referenceCoord + GeVector3d::polar(referenceCoord.distanceTo(currentCoord), angle);

    // 若开启实体捕捉，在角度锁定方向上查找与最近实体的虚拟交点
    if (this->snapMode.snapOnEntity)
    {
        const std::optional<GePoint3d> t = pDocument->activeSpace()->getNearestVirtualIntersection(res, angle, nullptr);
        if (t.has_value())
        {
            m_pImpData->snapSpot = *t;
            snapPoint(*t, true);
            return *t;
        }
        return res;
    }
    else
    {
        snapPoint(res, true);
        return res;
    }
}

std::optional<GePoint3d> Snapper::snapByFunc(
    const GePoint3d& coord,
    const std::function<std::optional<GePoint3d>(DmEntity*, const GePoint3d&, double*)>& func)
{
    std::optional<GePoint3d> res;
    GePoint3d min;
    GePoint3d max;
    std::vector<DmEntity*> ents;
    getAdsorptionExtentOfPoint(coord, min, max);
    pDocument->searchEntities(min, max, ents);
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> curCatchPt;
    GePoint3d minPt;
    for (auto e : ents)
    {
        if (!e->isVisible())
        {
            continue;
        }
        curCatchPt = func(e, coord, &curDist);
        if (!curCatchPt.has_value())
        {
            continue;
        }
        if (curDist < minDist)
        {
            minDist = curDist;
            minPt = *curCatchPt;
        }
    }
    if (minDist < max.x - min.x)
    {
        res = minPt;
    }
    return res;
}
