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


/// @file DmPoint.cpp
/// @brief 点实体类实现：几何变换、最近点计算、持久化

#include "DmPoint.h"

#include <iostream>
#include <cmath>

#include "DmCircle.h"

#include "IDmFiler.h"
#include "DmMemento.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmPoint, DmEntity, 0)

namespace
{
using DmPointMemento = DmDataMemento<DmEntityBaseState, PointData>;
}  // namespace

std::unique_ptr<IDmMemento> DmPoint::captureMemento() const
{
    return std::make_unique<DmPointMemento>(captureEntityBase(), data);
}

void DmPoint::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmPointMemento*>(&memento);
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

DmPoint::DmPoint(DmEntity* /*parent*/, const PointData& d)
    : DmEntity()
    , data(d)
{
    calculateBorders();
}

DmEntity* DmPoint::clone() const
{
    DmPoint* p = new DmPoint(*this);
    p->resetId();
    return p;
}

DM::EntityType DmPoint::getEntityType() const
{
    return DM::EntityPoint;
}

void DmPoint::calculateBorders()
{
    m_bounds = GeBox3d(data.position(), data.position());
}

GeVectorSolutions DmPoint::getRefPoints() const
{
    return GeVectorSolutions{ data.position() };
}

PointData DmPoint::getData() const
{
    return data;
}

GePoint3d DmPoint::getPos() const
{
    return data.position();
}

std::optional<GePoint3d> DmPoint::getCenter() const
{
    return data.position();
}

double DmPoint::getRadius() const
{
    return 0.0;
}

bool DmPoint::isTangent(const CircleData& circleData) const
{
    const double dist = data.position().distance2dTo(circleData.center());
    return fabs(dist - fabs(circleData.getRadius()))
           < 50.0 * DM_TOLERANCE;
}

void DmPoint::setPos(const GePoint3d& pos)
{
    data.setPosition(pos);
}

std::optional<GePoint3d> DmPoint::getNearestEndpoint(const GePoint3d& coord,
                                                     double* dist) const
{
    if (dist)
    {
        *dist = data.position().distance2dTo(coord);
    }

    return data.position();
}

std::optional<GePoint3d> DmPoint::getNearestPointOnEntity(const GePoint3d& coord,
                                                          bool /*onEntity*/,
                                                          double* dist,
                                                          DmEntity** entity) const
{
    if (dist)
    {
        *dist = data.position().distance2dTo(coord);
    }

    if (entity)
    {
        *entity = const_cast<DmPoint*>(this);
    }

    return data.position();
}

std::optional<GePoint3d> DmPoint::getNearestCenter(const GePoint3d& coord,
                                                   double* dist) const
{
    if (dist)
    {
        *dist = data.position().distance2dTo(coord);
    }

    return data.position();
}

std::optional<GePoint3d> DmPoint::getMiddlePoint() const
{
    return data.position();
}

std::optional<GePoint3d> DmPoint::getNearestMiddle(const GePoint3d& coord,
                                                   double* dist,
                                                   const int /*middlePoints*/) const
{
    if (dist)
    {
        *dist = data.position().distance2dTo(coord);
    }

    return data.position();
}

double DmPoint::getDistanceToPoint(const GePoint3d& coord,
                                   DmEntity** entity,
                                   DM::ResolveLevel /*level*/) const
{
    if (entity)
    {
        *entity = const_cast<DmPoint*>(this);
    }

    return data.position().distance2dTo(coord);
}

bool DmPoint::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    data.setPosition(xform.transformPoint(data.position()));
    calculateBorders();
    return true;
}

void DmPoint::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);
    filer.writePoint3d(data.position());
}

void DmPoint::filerIn(IDmFiler& filer)
{
    DmEntity::filerIn(filer);
    data.setPosition(filer.readPoint3d());
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmPoint::postLoadFinalize()
{
    calculateBorders();
}

void DmPoint::worldDraw(IGiWorldDraw& wd) const
{
    wd.geometry().point(getPos());
}
