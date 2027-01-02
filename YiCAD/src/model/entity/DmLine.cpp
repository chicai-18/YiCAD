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


/// @file DmLine.cpp
/// @brief 线段实体实现，支持两点定义、变换、求交和顶点渲染

#include "DmLine.h"

#include "Debug.h"
#include "DmDocument.h"
#include "Information.h"
#include "Quadratic.h"
#include "DmCircle.h"
#include "Math2d.h"

#include "IDmFiler.h"
#include "DmMemento.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmLine, DmCurve, 0)

namespace
{
using DmLineMemento = DmDataMemento<DmEntityBaseState, LineData>;
}  // namespace

std::unique_ptr<IDmMemento> DmLine::captureMemento() const
{
    return std::make_unique<DmLineMemento>(captureEntityBase(), data);
}

void DmLine::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmLineMemento*>(&memento);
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

DmLine::DmLine(DmEntity* parent, const LineData& d)
    : DmCurve(parent)
    , data(d)
{
    calculateBorders();
}

DmLine::DmLine(DmEntity* parent, const GePoint3d& pStart,
    const GePoint3d& pEnd)
    : DmCurve(parent)
{
    data = LineData(pStart, pEnd);
    calculateBorders();
}

DmLine::DmLine(const GePoint3d& pStart, const GePoint3d& pEnd)
    : DmCurve(nullptr)
{
    data = LineData(pStart, pEnd);
    calculateBorders();
}

DmEntity* DmLine::clone() const
{
    DmLine* l = new DmLine(*this);
    l->resetId();
    return l;
}

DM::EntityType DmLine::getEntityType() const
{
    return DM::EntityLine;
}

void DmLine::calculateBorders()
{
    m_bounds = GeBox3d(data.startPoint(), data.endPoint());
}

LineData DmLine::getData() const
{
    return data;
}

void DmLine::setData(const LineData& d)
{
    data = d;
}

GeVectorSolutions DmLine::getRefPoints() const
{
    return GeVectorSolutions({data.startPoint(), data.endPoint()});
}

std::optional<GePoint3d> DmLine::getStartpoint() const
{
    return data.startPoint();
}

std::optional<GePoint3d> DmLine::getEndpoint() const
{
    return data.endPoint();
}

void DmLine::setStartpoint(const GePoint3d& s)
{
    data.setStartPoint(s);
    calculateBorders();
}

void DmLine::setEndpoint(const GePoint3d& e)
{
    data.setEndPoint(e);
    calculateBorders();
}

double DmLine::getDirection1() const
{
    return getStartAngle();
}

std::optional<GePoint3d> DmLine::getNearestEndpoint(const GePoint3d& coord,
    double* dist) const
{
    const double dist1 = (data.startPoint() - coord).length2dSq();
    const double dist2 = (data.endPoint() - coord).length2dSq();

    if (dist2 < dist1)
    {
        if (dist)
        {
            *dist = std::sqrt(dist2);
        }
        return data.endPoint();
    }
    else
    {
        if (dist)
        {
            *dist = std::sqrt(dist1);
        }
        return data.startPoint();
    }
}

std::optional<GePoint3d> DmLine::getNearestPointOnEntity(const GePoint3d& coord,
    bool onEntity, double* dist, DmEntity** entity) const
{
    if (entity)
    {
        *entity = const_cast<DmLine*>(this);
    }
    const GeVector3d direction = data.endPoint() - data.startPoint();
    GeVector3d vpc = coord - data.startPoint();
    const double a = direction.length2dSq();
    GePoint3d result;

    if (a < DM_TOLERANCE2)
    {
        // 线太短，取中点
        result = data.startPoint() + direction * 0.5;
    }
    else
    {
        // 获得点到直线的投影参数t（0=<t<=1表示范围内）
        const double t = vpc.dot2d(direction) / a;
        if (onEntity && (t <= -DM_TOLERANCE || t >= 1. + DM_TOLERANCE))
        {
            // 投影不在直线范围内，获得最近的端点
            return getNearestEndpoint(coord, dist);
        }

        result = data.startPoint() + direction * t;
    }

    if (dist)
    {
        *dist = result.distance2dTo(coord);
    }

    return result;
}

std::optional<GePoint3d> DmLine::getMiddlePoint() const
{
    return data.startPoint() + (data.endPoint() - data.startPoint()) * 0.5;
}

std::optional<GePoint3d> DmLine::getNearestMiddle(const GePoint3d& coord,
    double* dist, int middlePoints) const
{
    const GeVector3d dvp = data.endPoint() - data.startPoint();
    const double l = dvp.length2d();
    if (l <= DM_TOLERANCE)
    {
        // line too short
        return getNearestCenter(coord, dist);
    }
    const std::optional<GePoint3d> nearest = getNearestPointOnEntity(coord, true, dist);
    GePoint3d vp0 = nearest.value_or(data.startPoint());
    const int counts = middlePoints + 1;
    int i = static_cast<int>(vp0.distance2dTo(data.startPoint()) / l * counts + 0.5);
    if (!i)
    {
        i++; // remove end points
    }
    if (i == counts)
    {
        i--;
    }
    vp0 = data.startPoint() + dvp * (double(i) / double(counts));

    if (dist)
    {
        *dist = vp0.distance2dTo(coord);
    }
    return vp0;
}

Quadratic DmLine::getQuadratic() const
{
    // Ax+By+C=0，ce由{A,B,C}构成
    std::vector<double> ce(3, 0.);
    const GeVector3d dvp = data.endPoint() - data.startPoint();
    const GeVector3d normal(-dvp.y, dvp.x, 0.0);
    ce[0] = normal.x;
    ce[1] = normal.y;
    ce[2] = -normal.dot2d(data.endPoint().asVector());
    return Quadratic(ce);
}

double DmLine::getDirection2() const
{
    return getEndAngle();
}

std::optional<GeVector3d> DmLine::getTangentDirection(const GePoint3d& /*point*/) const
{
    return data.endPoint() - data.startPoint();
}

void DmLine::moveStartpoint(const GePoint3d& pos)
{
    data.setStartPoint(pos);
    calculateBorders();
}

void DmLine::moveEndpoint(const GePoint3d& pos)
{
    data.setEndPoint(pos);
    calculateBorders();
}

DM::Ending DmLine::getTrimPoint(const GePoint3d& trimCoord,
    const GePoint3d& trimPoint)
{
    const GeVector3d vp1 = data.startPoint() - trimCoord;
    const GeVector3d vp2 = trimPoint - trimCoord;
    if (vp1.dot2d(vp2) < 0)
    {
        return DM::EndingEnd;
    }
    else
    {
        return DM::EndingStart;
    }
}

bool DmLine::hasEndpointsWithinWindow(const GePoint3d& firstCorner,
    const GePoint3d& secondCorner)
{
    const GePoint3d vLow(std::min(firstCorner.x, secondCorner.x),
        std::min(firstCorner.y, secondCorner.y), 0.0);
    const GePoint3d vHigh(std::max(firstCorner.x, secondCorner.x),
        std::max(firstCorner.y, secondCorner.y), 0.0);
    const auto inWin = [&vLow, &vHigh](const GePoint3d& p)
    {
        return p.x >= vLow.x && p.x <= vHigh.x && p.y >= vLow.y && p.y <= vHigh.y;
    };

    return inWin(data.startPoint()) || inWin(data.endPoint());
}

double DmLine::getLength() const
{
    return data.startPoint().distanceTo(data.endPoint());
}

double DmLine::getStartAngle() const
{
    return Math2d::correctAngle((data.endPoint() - data.startPoint()).angle2d());
}

bool DmLine::offset(const GePoint3d& coord, const double& distance)
{
    GeVector3d direction = data.endPoint() - data.startPoint();
    const double ds = direction.length2d();
    if (ds < DM_TOLERANCE)
    {
        return false;
    }

    direction /= ds;
    const GeVector3d vp = coord - data.startPoint();
    direction = GeVector3d(-direction.y, direction.x, 0.0); // rotate pi/2
    if (direction.dot2d(vp) < 0.)
    {
        direction *= -1.;
    }
    direction *= distance;
    move(direction);
    return true;
}

double DmLine::getEndAngle() const
{
    return Math2d::correctAngle((data.startPoint() - data.endPoint()).angle2d());
}

bool DmLine::isTangent(const CircleData& circleData) const
{
    double d = 0.0;
    getNearestPointOnEntity(circleData.center(), false, &d);
    if (fabs(d - circleData.getRadius()) < 20. * DM_TOLERANCE)
    {
        return true;
    }
    return false;
}

std::optional<GeVector3d> DmLine::getNormalVector() const
{
    // direction vector
    const GeVector3d vp = data.endPoint() - data.startPoint();
    const double r = vp.length2d();
    if (r < DM_TOLERANCE)
    {
        return std::nullopt;
    }
    return GeVector3d(-vp.y / r, vp.x / r, 0.0);
}

std::vector<DmEntity*> DmLine::offsetTwoSides(
    const double& distance) const
{
    std::vector<DmEntity*> ret;
    const std::optional<GeVector3d> normal = getNormalVector();
    if (!normal)
    {
        return ret;
    }
    const GeVector3d vp = *normal * distance;
    ret.push_back(
        new DmLine(data.startPoint() + vp, data.endPoint() + vp));
    ret.push_back(
        new DmLine(data.startPoint() - vp, data.endPoint() - vp));
    return ret;
}

bool DmLine::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    data.setStartPoint(xform.transformPoint(data.startPoint()));
    data.setEndPoint(xform.transformPoint(data.endPoint()));
    calculateBorders();
    return true;
}

void DmLine::rotate(const double& angle)
{
    (void)transformBy(GeMatrix3d::rotationZ(angle));
}

void DmLine::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
    constexpr double TOL = 1.0e-4;

    if (fabs(data.startPoint().x - ref.x) < TOL
        && fabs(data.startPoint().y - ref.y) < TOL)
    {
        moveStartpoint(data.startPoint() + offset);
    }
    if (fabs(data.endPoint().x - ref.x) < TOL
        && fabs(data.endPoint().y - ref.y) < TOL)
    {
        moveEndpoint(data.endPoint() + offset);
    }
}

void DmLine::filerOut(IDmFiler& filer) const
{
    DmCurve::filerOut(filer);
    filer.writePoint3d(data.startPoint());
    filer.writePoint3d(data.endPoint());
}

void DmLine::filerIn(IDmFiler& filer)
{
    DmCurve::filerIn(filer);
    data.setStartPoint(filer.readPoint3d());
    data.setEndPoint(filer.readPoint3d());
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmLine::postLoadFinalize()
{
    calculateBorders();
}

void DmLine::update()
{
    bumpRevision();
    calculateBorders();
}

void DmLine::worldDraw(IGiWorldDraw& wd) const
{
    const GePoint3d points[2] = { data.startPoint(), data.endPoint() };
    wd.geometry().polyline(points, {}, {}, GiPolylineFlags::None);
}

bool DmLine::canSplit() const
{
    return true;
}

bool DmLine::splitAt(const GePoint3d& cutCoord,
                     std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    if (!validateSplitAtPoint(cutCoord))
    {
        return false;
    }

    auto seg1 = std::make_unique<DmLine>(nullptr, LineData(data.startPoint(), cutCoord));
    auto seg2 = std::make_unique<DmLine>(nullptr, LineData(cutCoord, data.endPoint()));
    applySplitSegmentAttributes(*seg1);
    applySplitSegmentAttributes(*seg2);
    outSegments.push_back(std::move(seg1));
    outSegments.push_back(std::move(seg2));
    return true;
}

bool DmLine::copyGeometryFrom(const DmEntity& other)
{
    if (other.getEntityType() != DM::EntityLine)
    {
        return false;
    }
    setData(static_cast<const DmLine&>(other).getData());
    update();
    return true;
}
