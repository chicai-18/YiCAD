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


/// @file DmArc.cpp
/// @brief 圆弧实体类的实现，包括构造、几何计算、捕捉、序列化等功能

#include "DmArc.h"

#include <cmath>

#include "DmLine.h"
#include "Information.h"
#include "Math2d.h"
#include "Quadratic.h"
#include "Debug.h"

#include "IDmFiler.h"
#include "DmMemento.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmArc, DmCurve, 0)

namespace
{
using DmArcMemento = DmDataMemento<DmEntityBaseState, ArcData>;
}  // namespace

std::unique_ptr<IDmMemento> DmArc::captureMemento() const
{
    return std::make_unique<DmArcMemento>(captureEntityBase(), data);
}

void DmArc::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmArcMemento*>(&memento);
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

// Default constructor.
DmArc::DmArc(DmEntity* parent, const ArcData& d)
    : DmCurve(parent)
    , data(d)
{
    calculateBorders();
}

DmEntity* DmArc::clone() const
{
    DmArc* a = new DmArc(*this);
    a->resetId();
    return a;
}

DM::EntityType DmArc::getEntityType() const
{
    return DM::EntityArc;
}

ArcData DmArc::getData() const
{
    return data;
}

ArcData& DmArc::getDataRef()
{
    return data;
}

const ArcData& DmArc::getDataConstRef() const
{
    return data;
}

void DmArc::setData(const ArcData& d)
{
    data = d;
}

std::optional<GePoint3d> DmArc::getCenter() const
{
    return data.center();
}

void DmArc::setCenter(const GePoint3d& c)
{
    data.setCenter(c);
}

double DmArc::getRadius() const
{
    return data.getRadius();
}

void DmArc::setRadius(double r)
{
    data.setRadius(r);
}

double DmArc::getStartAngle() const
{
    return data.getStartAngle();
}

void DmArc::setStartAngle(double a1)
{
    data.setStartAngle(a1);
}

double DmArc::getStartAngleNormal() const
{
    if (isClockwise())
    {
        return Math2d::correctAngle(M_PI - getEndAngle());
    }
    else
    {
        return getStartAngle();
    }
}

double DmArc::getEndAngle() const
{
    return data.getEndAngle();
}

void DmArc::setEndAngle(double a2)
{
    data.setEndAngle(a2);
}

double DmArc::getEndAngleNormal() const
{
    if (isClockwise())
    {
        return Math2d::correctAngle(M_PI - getStartAngle());
    }
    else
    {
        return getEndAngle();
    }
}

double DmArc::getAngleNormal(double a) const
{
    if (isClockwise())
    {
        return Math2d::correctAngle(M_PI - a);
    }
    else
    {
        return a;
    }
}

double DmArc::getArcAngle(const GePoint3d& vp)
{
    return Math2d::correctAngle((vp - data.center()).angle2d());
}

/// @brief 从3个给定点创建圆弧
/// @param p1 第1个点
/// @param p2 第2个点
/// @param p3 第3个点
/// @return 创建成功返回true，否则返回false
bool DmArc::createFrom3P(const GePoint3d& p1, const GePoint3d& p2, const GePoint3d& p3)
{
    // 求出向量p1p2, p1p3的圆心，再平移p1位移
    const GeVector3d vra = p2 - p1;
    const GeVector3d vrb = p3 - p1;
    const double ra2 = vra.length2dSq() * 0.5;
    const double rb2 = vrb.length2dSq() * 0.5;
    double crossp = vra.x * vrb.y - vra.y * vrb.x;
    if (fabs(crossp) < DM_TOLERANCE2)
    {
        return false;
    }
    crossp = 1. / crossp;
    const GeVector3d offset((ra2 * vrb.y - rb2 * vra.y) * crossp, (rb2 * vra.x - ra2 * vrb.x) * crossp, 0.0);
    data.setRadius(offset.length2d());
    const GePoint3d center = p1 + offset;
    data.setCenter(center);

    //计算起始终止角度，法向
    const double p1Angle = Math2d::correctAngle((p1 - center).angle2d());
    const double p3Angle = Math2d::correctAngle((p3 - center).angle2d());
    const double p2Angle = Math2d::correctAngle((p2 - center).angle2d());
    if (Math2d::isAngleBetween(p2Angle, p1Angle, p3Angle))
    {
        data.setStartAngle(p1Angle);
        data.setEndAngle(p3Angle);
        data.setNormal(GeVector3d::kZAxis);
    }
    else
    {
        const double startAngle = Math2d::correctAngle(M_PI - p1Angle);
        const double endAngle = Math2d::correctAngle(M_PI - p3Angle);
        data.setStartAngle(startAngle);
        data.setEndAngle(endAngle);
        data.setNormal(GeVector3d(0.0, 0.0, -1.0));
        setClockwise(!isClockwise());//最终法向设置为正
    }
    calculateBorders();
    return true;
}

// Creates an arc from its startpoint, endpoint and bulge.
bool DmArc::createFrom2PBulge(const GePoint3d& startPoint, const GePoint3d& endPoint, double bulge)
{
    const double alpha = atan(bulge) * 4.0;    //圆弧所对应的弧度角。逆时针为正，顺时针为负

    const GePoint3d middle = startPoint + (endPoint - startPoint) * 0.5;
    const double dist = startPoint.distance2dTo(endPoint) / 2.0;    //半个弦长

    // alpha can't be 0.0 at this point
    data.setRadius(fabs(dist / sin(alpha / 2.0)));

    const double wu = fabs(Math2d::pow(data.getRadius(), 2.0) - Math2d::pow(dist, 2.0));
    double h = sqrt(wu);
    double angle = Math2d::correctAngle((endPoint - startPoint).angle2d());    //h对应的向量。指向圆心方向

    if (bulge > 0.0)
    {
        angle += M_PI_2;
    }
    else
    {
        angle -= M_PI_2;
    }

    if (fabs(alpha) > M_PI)
    {
        h *= -1.0;
    }

    const GePoint3d center = middle + GeVector3d(std::cos(angle) * h, std::sin(angle) * h, 0.0);
    data.setCenter(center);

    const double startAngle = Math2d::correctAngle((startPoint - center).angle2d());
    const double endAngle = Math2d::correctAngle((endPoint - center).angle2d());
    if (bulge > 0.0)
    {
        data.setStartAngle(startAngle);
        data.setEndAngle(endAngle);
    }
    else
    {
        data.setStartAngle(endAngle);
        data.setEndAngle(startAngle);
    }
    data.setNormal(GeVector3d::kZAxis);

    calculateBorders();

    return true;
}

void DmArc::calculateBorders()
{
    if (!data.isValid())
    {
        m_bounds.reset();
        return;
    }
    m_bounds = data.toGeCircArc3d().boundingBox();
}

std::optional<GePoint3d> DmArc::getStartpoint() const
{
    const double angle = isClockwise()
        ? Math2d::correctAngle(M_PI - getStartAngle())
        : data.getStartAngle();
    return data.center() + GeVector3d(std::cos(angle), std::sin(angle), 0.0) * data.getRadius();
}

std::optional<GePoint3d> DmArc::getEndpoint() const
{
    const double angle = isClockwise()
        ? Math2d::correctAngle(M_PI - getEndAngle())
        : data.getEndAngle();
    return data.center() + GeVector3d(std::cos(angle), std::sin(angle), 0.0) * data.getRadius();
}

GeVectorSolutions DmArc::getRefPoints() const
{
    // order: start, end, center
    return { *getStartpoint(), *getEndpoint(), data.center() };
}

double DmArc::getDirection1() const
{
    if (isClockwise())
    {
        double temp = Math2d::correctAngle(M_PI - data.getStartAngle());
        return Math2d::correctAngle(temp - M_PI_2);
    }
    else
    {
        return Math2d::correctAngle(data.getStartAngle() + M_PI_2);
    }
}

double DmArc::getDirection2() const
{
    if (isClockwise())
    {
        double temp = Math2d::correctAngle(M_PI - data.getEndAngle());
        return Math2d::correctAngle(temp + M_PI_2);
    }
    else
    {
        return Math2d::correctAngle(data.getEndAngle() - M_PI_2);
    }
}

bool DmArc::isClockwise() const
{
    return data.normal().z < 0.0;
}

void DmArc::setClockwise(const bool& clockwise)
{
    bool changed = false;
    if (clockwise)
    {
        if (!isClockwise())
        {
            data.setNormal(GeVector3d(0.0, 0.0, -1.0));
            changed = true;
        }
    }
    else
    {
        if (isClockwise())
        {
            data.setNormal(GeVector3d::kZAxis);
            changed = true;
        }
    }
    if (changed)
    {
        const double oldStart = getStartAngle();
        const double oldEnd = getEndAngle();
        const double newStart = Math2d::correctAngle(M_PI - oldEnd);
        const double newEnd = Math2d::correctAngle(M_PI - oldStart);
        data.setStartAngle(newStart);
        data.setEndAngle(newEnd);
    }
}

void DmArc::switchStartEndAngle()
{
    const double oldStart = data.getStartAngle();
    const double oldEnd = data.getEndAngle();
    data.setStartAngle(oldEnd);
    data.setEndAngle(oldStart);
}

GeVector3d DmArc::getNormal() const
{
    return data.normal();
}

void DmArc::setNormal(const GeVector3d& normal)
{
    data.setNormal(normal);
}

std::optional<GePoint3d> DmArc::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
    const GePoint3d startpoint = *getStartpoint();
    const GePoint3d endpoint = *getEndpoint();

    const double dist1 = (coord - startpoint).length2dSq();
    const double dist2 = (coord - endpoint).length2dSq();

    if (dist2 < dist1)
    {
        if (dist)
        {
            *dist = std::sqrt(dist2);
        }
        return endpoint;
    }
    else
    {
        if (dist)
        {
            *dist = std::sqrt(dist1);
        }
        return startpoint;
    }
}

// find the tangential points from a given point, i.e., the tangent lines should pass the given point and tangential points
GeVectorSolutions DmArc::getTangentPoint(const GePoint3d& point) const
{
    GeVectorSolutions ret;
    const double r = data.getRadius();
    const double r2 = r * r;
    if (r2 < DM_TOLERANCE2)
    {
        return ret; // circle too small
    }
    const GeVector3d vp = point - data.center();
    const double c2 = vp.length2dSq();
    if (c2 < r2 - r * 2. * DM_TOLERANCE)
    {
        //inside point, no tangential point
        return ret;
    }
    if (c2 > r2 + r * 2. * DM_TOLERANCE)
    {
        //external point
        GeVector3d vp1(-vp.y, vp.x, 0.0);
        vp1 *= r * sqrt(c2 - r2) / c2;
        const GePoint3d base = data.center() + vp * (r2 / c2);
        if (vp1.length2dSq() > DM_TOLERANCE2)
        {
            ret.push_back(base + vp1);
            ret.push_back(base - vp1);
            return ret;
        }
    }
    ret.push_back(point);
    return ret;
}

std::optional<GeVector3d> DmArc::getTangentDirection(const GePoint3d& point) const
{
    const GeVector3d vp = point - data.center();
    return GeVector3d(-vp.y, vp.x, 0.0);
}

std::optional<GePoint3d> DmArc::getNearestPointOnEntity(const GePoint3d& coord, bool onEntity, double* dist, DmEntity** entity) const
{
    if (entity)
    {
        *entity = const_cast<DmArc*>(this);
    }

    const double angle = Math2d::correctAngle((coord - data.center()).angle2d());
    GePoint3d vec;
    if (!onEntity || Math2d::isAngleBetween(angle, getStartAngleNormal(), getEndAngleNormal()))
    {
        vec = data.center() + GeVector3d(std::cos(angle), std::sin(angle), 0.0) * data.getRadius();
    }
    else
    {
        return getNearestEndpoint(coord, dist);
    }
    if (dist)
    {
        *dist = vec.distance2dTo(coord);
    }

    return vec;
}

std::optional<GePoint3d> DmArc::getNearestCenter(const GePoint3d& coord, double* dist) const
{
    if (dist)
    {
        *dist = coord.distance2dTo(data.center());
    }
    return data.center();
}

/// @brief get the nearest equidistant middle points
/// @param coord coordinate
/// @param middlePoints number of equidistant middle points
std::optional<GePoint3d> DmArc::getNearestMiddle(const GePoint3d& coord, double* dist, int middlePoints) const
{
#ifndef EMU_C99
    using std::isnormal;
#endif

    const double amin = getStartAngleNormal();
    const double amax = getEndAngleNormal();
    if (!(isnormal(amin) || isnormal(amax)))
    {
        if (dist)
        {
            *dist = DM_MAXDOUBLE;
        }
        return std::nullopt;
    }
    double da = fmod(amax - amin + 2. * M_PI, 2. * M_PI);
    if (da < DM_TOLERANCE)
    {
        da = 2. * M_PI; // whole circle
    }
    const std::optional<GePoint3d> nearest = getNearestPointOnEntity(coord, true, dist);
    if (!nearest)
    {
        return std::nullopt;
    }
    double angle = Math2d::correctAngle((*nearest - data.center()).angle2d());
    const int counts = middlePoints + 1;
    int i = static_cast<int>(fmod(angle - amin + 2. * M_PI, 2. * M_PI) / da * counts + 0.5);
    if (!i)
    {
        i++; // remove end points
    }
    if (i == counts)
    {
        i--;
    }
    angle = amin + da * (double(i) / double(counts));
    const GePoint3d vp = data.center() + GeVector3d(std::cos(angle), std::sin(angle), 0.0) * data.getRadius();

    if (dist)
    {
        *dist = vp.distance2dTo(coord);
    }
    return vp;
}

std::optional<GePoint3d> DmArc::getNearestOrthTan(const GePoint3d& coord, const DmLine& normal, bool onEntity) const
{
    double angle = normal.getStartAngle();
    const GeVector3d vp(std::cos(angle) * data.getRadius(), std::sin(angle) * data.getRadius(), 0.0);
    std::vector<GeVector3d> sol;
    for (int i = 0; i <= 1; i++)
    {
        if (!onEntity || Math2d::isAngleBetween(angle, getStartAngleNormal(), getEndAngleNormal()))
        {
            sol.push_back(i ? -vp : vp);
        }
        angle = Math2d::correctAngle(angle + M_PI);
    }
    GeVector3d chosen;
    switch (sol.size())
    {
    case 0:
        return std::nullopt;
    case 2:
        if (sol[1].dot2d(coord - data.center()) > 0.)
        {
            chosen = sol[1];
            break;
        }
        // fall-through
    default:
        chosen = sol[0];
        break;
    }
    return data.center() + chosen;
}

void DmArc::moveStartpoint(const GePoint3d& pos)
{
    const double bulge = getBulge();
    createFrom2PBulge(pos, *getEndpoint(), bulge);
    setClockwise(!(bulge > 0.0));    //createFrom2PBulge会将法向设为正，设置回原始值
    correctAngles();
}

void DmArc::moveEndpoint(const GePoint3d& pos)
{
    const double bulge = getBulge();
    createFrom2PBulge(*getStartpoint(), pos, bulge);
    setClockwise(!(bulge > 0.0));    //createFrom2PBulge会将法向设为正，设置回原始值
    correctAngles();
}

/// @brief this function creates offset
/// @param coord, position indicates the direction of offset
/// @param distance, distance of offset
/// @return true, if success, otherwise, false
bool DmArc::offset(const GePoint3d& coord, const double& distance)
{
    double r0 = coord.distance2dTo(data.center());
    if (r0 > data.getRadius())
    {
        r0 = data.getRadius() + fabs(distance);
    }
    else
    {
        r0 = data.getRadius() - fabs(distance);
        if (r0 < DM_TOLERANCE)
        {
            return false;
        }
    }
    setRadius(r0);
    calculateBorders();
    return true;
}

std::vector<DmEntity*> DmArc::offsetTwoSides(const double& distance) const
{
    std::vector<DmEntity*> ret;
    ret.push_back(new DmArc(nullptr, ArcData(data.center(), data.normal(), data.getRadius() + distance, getStartAngle(), getEndAngle())));
    if (data.getRadius() > distance)
    {
        ret.push_back(new DmArc(nullptr, ArcData(data.center(), data.normal(), data.getRadius() - distance, getStartAngle(), getEndAngle())));
    }
    return ret;
}

// make sure angleLength() is not more than 2*M_PI
void DmArc::correctAngles()
{
    data.setEndAngle(data.getStartAngle() + fmod(data.getEndAngle() - data.getStartAngle(), 2. * M_PI));
    if (fabs(getAngleLength()) < DM_TOLERANCE_ANGLE)
    {
        data.setEndAngle(data.getEndAngle() + 2. * M_PI);
    }
}

void DmArc::trimStartpoint(const GePoint3d& pos)
{
    data.setStartAngle(Math2d::correctAngle((pos - data.center()).angle2d()));
    correctAngles();
    calculateBorders();
}

void DmArc::trimEndpoint(const GePoint3d& pos)
{
    data.setEndAngle(Math2d::correctAngle((pos - data.center()).angle2d()));
    correctAngles();
    calculateBorders();
}

// trimCoord, mouse point
// trimPoint, trim to this intersection point
DM::Ending DmArc::getTrimPoint(const GePoint3d& trimCoord, const GePoint3d& /*trimPoint*/)
{
    const double angMouse = Math2d::correctAngle((trimCoord - data.center()).angle2d());
    if (fabs(remainder(angMouse - data.getStartAngle(), 2. * M_PI)) < fabs(remainder(angMouse - data.getEndAngle(), 2. * M_PI)))
    {
        return DM::EndingEnd;
    }
    else
    {
        return DM::EndingStart;
    }
}

bool DmArc::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    const GeVector3d oldNormal = data.normal();
    const GeCircArc3d srcArc = data.toGeCircArc3d();
    const bool wasFullCircle = srcArc.isClosed();
    auto transformed = srcArc.transformBy(xform);
    if (!transformed)
    {
        return false;
    }
    GeVector3d desiredNormal = xform.transformNormal(oldNormal);
    if (desiredNormal.lengthSq() <= GeTol::defaultTol().equalVectorSq())
    {
        return false;
    }
    desiredNormal.normalize();
    GeCircArc3d arc = *transformed;
    if (arc.normal.dot(desiredNormal) < 0.0)
    {
        arc = arc.reversed();
    }
    // 统一在目标法向的 AutoCAD 任意轴 OCS 基底下提取起止角
    GeVector3d ocsX;
    GeVector3d ocsY;
    GeVector3d ocsZ;
    GeVector3d::arbitraryAxisBasis(arc.normal, ocsX, ocsY, ocsZ);
    const GeVector3d startDir = arc.startPoint() - arc.center;
    const GeVector3d endDir = arc.endPoint() - arc.center;
    const double newStart = geNormalizeAngle(std::atan2(startDir.dot(ocsY), startDir.dot(ocsX)));
    double newEnd = newStart;
    if (wasFullCircle)
    {
        newEnd = newStart + kGeTwoPi;
    }
    else
    {
        newEnd = geNormalizeAngle(std::atan2(endDir.dot(ocsY), endDir.dot(ocsX)));
    }
    data.setCenter(arc.center);
    data.setRadius(arc.radius);
    data.setNormal(arc.normal);
    data.setStartAngle(newStart);
    data.setEndAngle(newEnd);
    data.setElevation(arc.center.asVector().dot(arc.normal));
    calculateBorders();
    return true;
}

void DmArc::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
    const GeVectorSolutions refs = getRefPoints();
    double dMin = DM_MAXDOUBLE;
    std::size_t index = 0;
    const std::optional<GePoint3d> vp = refs.getClosest(ref, &dMin, &index);
    if (!vp || dMin >= 1.0e-4)
    {
        return;
    }

    //reference points must be by the order: start, end, center
    switch (index)
    {
    case 0:
        moveStartpoint(*vp + offset);
        return;
    case 1:
        moveEndpoint(*vp + offset);
        return;
    default:
        move(offset);
        break;
    }
    correctAngles(); // make sure angleLength is no more than 2*M_PI
}

std::vector<double> DmArc::calculateVertexs(const GePoint3d& center, const double radius)
{
    std::vector<double> vertexs;
    double start = 0.;
    double end = 0.;

    // 角度定义：x正轴绕z正轴转向y正轴所经过的角度
    start = data.getStartAngle();
    end = data.getEndAngle();
    if (start > end)
    {
        start -= 2 * DM_PI;
    }

    float delta = std::abs(end - start);
    float angle = 0;

    // z轴由里向外为正，x轴向右为正，y轴向上为正
    if (data.normal().z > 0)
    {
        for (int i = 0; i <= DM_CURVE_VERTEXS; i++)
        {
            angle = start + (((float)i) / DM_CURVE_VERTEXS) * (delta);
            vertexs.emplace_back(center.x + radius * cos(angle));
            vertexs.emplace_back(center.y + radius * sin(angle));
        }
    }
    // z轴由外向里为正，x轴向左为正，y轴向上为正
    else
    {
        for (int i = 0; i <= DM_CURVE_VERTEXS; i++)
        {
            angle = -start + M_PI - (((float)i) / DM_CURVE_VERTEXS) * (delta);
            vertexs.emplace_back(center.x + radius * cos(angle));
            vertexs.emplace_back(center.y + radius * sin(angle));
        }
    }
    return vertexs;
}

void DmArc::getPoints(std::vector<GePoint3d>& pts, bool reverse /*= false*/)
{
    // 计算分段数
    double a = getEndAngle() - getStartAngle();
    a = Math2d::correctAngle(a);
    double delta = 6.0;
    double count = Math2d::rad2deg(a) / delta;    //一圆周60份
    count = std::round(count);
    count = std::max(count, 2.0);
    delta = a / count;

    // 计算点
    const int iCount = static_cast<int>(count);
    const GePoint3d startPt = *getStartpoint();
    const GePoint3d center = data.center();
    const double r = data.getRadius();
    const int startIdx = static_cast<int>(pts.size());
    pts.emplace_back(startPt);
    const double startAng = getStartAngle();
    for (int i = 1; i <= iCount; i++)
    {
        double ang = startAng + delta * i;
        ang = getAngleNormal(ang); // 翻正之后的角度
        pts.emplace_back(center + GeVector3d(std::cos(ang), std::sin(ang), 0.0) * r);
    }
    if (reverse)
    {
        std::reverse(pts.begin() + startIdx, pts.end());
    }
}

/// @return Middle point of the entity.
std::optional<GePoint3d> DmArc::getMiddlePoint() const
{
    double a = getStartAngleNormal();
    const double b = getEndAngleNormal();
    a += Math2d::correctAngle(b - a) * 0.5;
    return data.center() + GeVector3d(std::cos(a), std::sin(a), 0.0) * data.getRadius();
}

double DmArc::getAngleLength() const
{
    double ret;
    double a = getStartAngleNormal();
    double b = getEndAngleNormal();
    ret = Math2d::correctAngle(b - a);
    // full circle:
    if (fabs(remainder(ret, 2. * M_PI)) < DM_TOLERANCE_ANGLE)
    {
        ret = 2 * M_PI;
    }

    return ret;
}

/// @return Length of the arc.
double DmArc::getLength() const
{
    return getAngleLength() * data.getRadius();
}

/// Gets the arc's bulge (tangens of angle length divided by 4).
double DmArc::getBulge() const
{
    double bulge = tan(getAngleLength() / 4.0);
    if (isClockwise())
    {
        bulge *= -1.0;
    }
    return bulge;
}

// return the equation of the entity for quadratic,
// return a vector contains:
// m0 x^2 + m1 xy + m2 y^2 + m3 x + m4 y + m5 =0
// for linear:
Quadratic DmArc::getQuadratic() const
{
    std::vector<double> ce(6, 0.);
    ce[0] = 1.;
    ce[2] = 1.;
    ce[5] = -data.getRadius() * data.getRadius();
    Quadratic ret(ce);
    ret.move(data.center().asVector());
    return ret;
}

void DmArc::filerOut(IDmFiler& filer) const
{
    DmCurve::filerOut(filer);
    filer.writePoint3d(data.center());
    filer.writeDouble(data.radius());
    filer.writeDouble(data.startAngle());
    filer.writeDouble(data.endAngle());
    filer.writeVector3d(data.normal());
    filer.writeDouble(data.elevation());
}

void DmArc::filerIn(IDmFiler& filer)
{
    DmCurve::filerIn(filer);
    data.setCenter(filer.readPoint3d());
    data.setRadius(filer.readDouble());
    data.setStartAngle(filer.readDouble());
    data.setEndAngle(filer.readDouble());
    data.setNormal(filer.readVector3d());
    data.setElevation(filer.readDouble());
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmArc::postLoadFinalize()
{
    calculateBorders();
}

void DmArc::worldDraw(IGiWorldDraw& wd) const
{
    // 按"翻正"后的角度从起点逆时针画到终点（顺时针圆弧的法向朝 -Z）
    const double start = getStartAngleNormal();
    double sweep = getEndAngleNormal() - start;
    if (sweep < 0.0)
    {
        sweep += 2.0 * M_PI;
    }
    wd.geometry().arc(data.center(), data.getRadius(), start, sweep);
}

bool DmArc::canSplit() const
{
    return true;
}

bool DmArc::splitAt(const GePoint3d& cutCoord,
                    std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    if (!validateSplitAtPoint(cutCoord))
    {
        return false;
    }

    const bool clockwise = isClockwise();
    const double startAngle = getStartAngleNormal();
    const double endAngle = getEndAngleNormal();
    const double cutAngle = Math2d::correctAngle((cutCoord - data.center()).angle2d());

    auto seg1 = std::make_unique<DmArc>(
        nullptr, ArcData(data.center(), GeVector3d::kZAxis, data.getRadius(), startAngle, cutAngle));
    auto seg2 = std::make_unique<DmArc>(
        nullptr, ArcData(data.center(), GeVector3d::kZAxis, data.getRadius(), cutAngle, endAngle));
    if (clockwise)
    {
        seg1->setClockwise(true);
        seg2->setClockwise(true);
        seg1->calculateBorders();
        seg2->calculateBorders();
    }
    applySplitSegmentAttributes(*seg1);
    applySplitSegmentAttributes(*seg2);
    outSegments.push_back(std::move(seg1));
    outSegments.push_back(std::move(seg2));
    return true;
}

bool DmArc::copyGeometryFrom(const DmEntity& other)
{
    if (other.getEntityType() != DM::EntityArc)
    {
        return false;
    }
    setData(static_cast<const DmArc&>(other).getData());
    // DmArc 未覆写 update()，须显式重算包围盒
    calculateBorders();
    update();
    return true;
}
