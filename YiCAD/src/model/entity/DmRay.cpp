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


/// @file DmRay.cpp
/// @brief 射线实体类实现：几何变换、最近点计算、包围盒、持久化

#include "DmRay.h"
#include <cmath>

#include "IDmFiler.h"
#include "DmMemento.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmRay, DmCurve, 0)

namespace
{
using DmRayMemento = DmDataMemento<DmEntityBaseState, RayData>;
}  // namespace

std::unique_ptr<IDmMemento> DmRay::captureMemento() const
{
    return std::make_unique<DmRayMemento>(captureEntityBase(), data);
}

void DmRay::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmRayMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapEntityBase(m->base);
    std::swap(data, m->data);
    calculateBorders();
    bumpRevision();
}

DmRay::DmRay(DmEntity* parent, const RayData& d)
    : DmCurve(parent)
    , data(d)
{
    calculateBorders();
}

DmRay::~DmRay()
{
}

DmEntity* DmRay::clone() const
{
    DmRay* c = new DmRay(*this);
    c->resetId();
    return c;
}

DM::EntityType DmRay::getEntityType() const
{
    return DM::EntityRay;
}

GePoint3d DmRay::getBasePoint()
{
    return data.basePoint();
}

void DmRay::setBasePoint(const GePoint3d& pt)
{
    data.setBasePoint(pt);
}

GeVector3d DmRay::getDirecion()
{
    return data.direction();
}

void DmRay::setDirection(const GeVector3d& vec)
{
    data.setDirection(vec);
}

RayData DmRay::getData() const
{
    return data;
}

double DmRay::getAngle() const
{
    double k = data.direction().y / data.direction().x;
    return atan(k);
}

GeVectorSolutions DmRay::getRefPoints() const
{
    return GeVectorSolutions({ data.basePoint(),
                               data.basePoint() + data.direction() });
}

std::optional<GePoint3d> DmRay::getMiddlePoint() const
{
    return std::nullopt;
}

std::optional<GePoint3d> DmRay::getNearestEndpoint(const GePoint3d& /*coord*/,
                                                   double* /*dist*/) const
{
    return data.basePoint();
}

std::optional<GePoint3d> DmRay::getNearestPointOnEntity(const GePoint3d& coord,
                                                        bool /*onEntity*/, double* dist,
                                                        DmEntity** entity) const
{
    if (entity)
    {
        *entity = const_cast<DmRay*>(this);
    }

    const GeVector3d vec = coord - data.basePoint();
    const double distance = data.direction().length2dSq();
    const double t = vec.dot2d(data.direction()) / distance;
    const GePoint3d res = (t < 0)
        ? data.basePoint()
        : (data.basePoint() + data.direction() * t);

    if (dist)
    {
        *dist = res.distance2dTo(coord);
    }

    return res;
}

std::optional<GePoint3d> DmRay::getNearestMiddle(const GePoint3d& /*coord*/, double* /*dist*/,
                                                 int /*middlePoints*/) const
{
    return std::nullopt;
}

std::optional<GeVector3d> DmRay::getTangentDirection(const GePoint3d& /*point*/) const
{
    return data.direction().isZeroLength() ? std::nullopt : std::optional<GeVector3d>(data.direction());
}

bool DmRay::offset(const GePoint3d& coord, const double& distance)
{
    GeVector3d direction = data.direction();
    const double ds = direction.length2d();
    if (ds < DM_TOLERANCE)
    {
        return false;
    }

    direction /= ds;
    const GeVector3d vp = coord - getBasePoint();
    direction = GeVector3d(-direction.y, direction.x, 0.0);  // rotate pi/2
    if (direction.dot2d(vp) < 0.0)
    {
        direction *= -1.0;
    }

    direction *= distance;
    move(direction);
    return true;
}

bool DmRay::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    const GeVector3d newDir = xform.transformVector(data.direction());
    if (newDir.lengthSq() <= GeTol::defaultTol().equalVectorSq())
    {
        return false;
    }
    data.setBasePoint(xform.transformPoint(data.basePoint()));
    data.setDirection(newDir);
    calculateBorders();
    return true;
}

void DmRay::rotate(const double& angle)
{
    (void)transformBy(GeMatrix3d::rotationZ(angle));
}

void DmRay::moveRef(const GePoint3d& /*ref*/, const GeVector3d& /*offset*/)
{
}

void DmRay::calculateBorders()
{
    resetBorders();
    const GeVector3d& dir = data.direction();
    const GePoint3d& basePt = data.basePoint();
    double minx = 0.0, miny = 0.0, maxx = 0.0, maxy = 0.0;

    if (dir.x == 0.0)
    {
        minx = maxx = basePt.x;
    }
    else if (dir.x > 0.0)
    {
        maxx = DM_MAXDOUBLE;
        minx = basePt.x;
    }
    else
    {
        maxx = basePt.x;
        minx = DM_MINDOUBLE;
    }

    if (dir.y == 0.0)
    {
        miny = maxy = basePt.y;
    }
    else if (dir.y > 0.0)
    {
        maxy = DM_MAXDOUBLE;
        miny = basePt.y;
    }
    else
    {
        maxy = basePt.y;
        miny = DM_MINDOUBLE;
    }

    m_bounds = GeBox3d(GePoint3d(minx, miny, basePt.z), GePoint3d(maxx, maxy, basePt.z));
}

bool DmRay::pointInPolygon(const GePoint3d& point,
                           const std::vector<GePoint3d>& vec)
{
    int nCross = 0;
    const int nCount = static_cast<int>(vec.size());
    for (int i = 0; i < nCount; i++)
    {
        const GePoint3d& p1 = vec[i];                       // 当前节点
        const GePoint3d& p2 = vec[(i + 1) % nCount];        // 下一个节点

        if (p1.y == p2.y)  // p1p2 与 y=p0.y平行
        {
            continue;
        }

        if (point.y < std::min(p1.y, p2.y))  // 交点在p1p2延长线上
        {
            continue;
        }

        if (point.y >= std::max(p1.y, p2.y))  // 交点在p1p2延长线上
        {
            continue;
        }

        double x = (double)(point.y - p1.y) * (double)(p2.x - p1.x)
                   / (double)(p2.y - p1.y) + p1.x;

        if (x > point.x)
        {
            nCross++;  // 只统计单边交点
        }
    }

    // 单边交点为偶数，点在多边形之外 ---
    return (nCross % 2 == 1);
}

Quadratic DmRay::getQuadratic() const
{
    std::vector<double> ce(3, 0.0);
    const GeVector3d& dvp = data.direction();
    const GeVector3d normal(-dvp.y, dvp.x, 0.0);
    ce[0] = normal.x;
    ce[1] = normal.y;
    ce[2] = -normal.dot2d((data.basePoint() + data.direction()).asVector());
    return Quadratic(ce);
}

void DmRay::filerOut(IDmFiler& filer) const
{
    DmCurve::filerOut(filer);
    filer.writePoint3d(data.basePoint());
    filer.writeVector3d(data.direction());
}

void DmRay::filerIn(IDmFiler& filer)
{
    DmCurve::filerIn(filer);
    data.setBasePoint(filer.readPoint3d());
    data.setDirection(filer.readVector3d());
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmRay::postLoadFinalize()
{
    calculateBorders();
}

void DmRay::worldDraw(IGiWorldDraw& wd) const
{
    wd.geometry().ray(data.getBasePoint(), data.getDirection());
}
