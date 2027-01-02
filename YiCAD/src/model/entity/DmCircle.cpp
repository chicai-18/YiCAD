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


/// @file DmCircle.cpp
/// @brief 圆实体类实现

#include <cfloat>
#include <QPolygonF>
#include "DmCircle.h"

#include "DmArc.h"
#include "DmLine.h"
#include "Information.h"
#include "Math2d.h"
#include "Quadratic.h"
#include "Debug.h"

#include "IDmFiler.h"
#include "DmMemento.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmCircle, DmCurve, 0)

namespace
{
using DmCircleMemento = DmDataMemento<DmEntityBaseState, CircleData>;
}  // namespace

std::unique_ptr<IDmMemento> DmCircle::captureMemento() const
{
    return std::make_unique<DmCircleMemento>(captureEntityBase(), data);
}

void DmCircle::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmCircleMemento*>(&memento);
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

DmCircle::DmCircle(DmEntity* parent, const CircleData& d)
    : DmCurve(parent)
    , data(d)
{
    calculateBorders();
}

DmEntity* DmCircle::clone() const
{
    DmCircle* c = new DmCircle(*this);
    c->resetId();
    return c;
}

DM::EntityType DmCircle::getEntityType() const
{
    return DM::EntityCircle;
}

const CircleData& DmCircle::getData() const
{
    return data;
}

void DmCircle::setData(const CircleData& d)
{
    data = d;
}

void DmCircle::calculateBorders()
{
    if (!data.isValid())
    {
        m_bounds.reset();
        return;
    }
    m_bounds = data.toGeCircle3d().boundingBox();
}

/// @return The center point of this circle
std::optional<GePoint3d> DmCircle::getCenter() const
{
    return data.center();
}

// Sets new center.
void DmCircle::setCenter(const GePoint3d& c)
{
    data.setCenter(c);
}

/// @return The radius of this circle
double DmCircle::getRadius() const
{
    return data.getRadius();
}

// Sets new radius.
void DmCircle::setRadius(double r)
{
    data.setRadius(r);
}

/// @return Angle length in rad.
double DmCircle::getAngleLength() const
{
    return 2 * M_PI;
}

/// @return Length of the circle which is the circumference.
double DmCircle::getLength() const
{
    return 2 * M_PI * data.getRadius();
}

bool DmCircle::isTangent(const CircleData& circleData) const
{
    const double d = circleData.center().distance2dTo(data.center());
    const double r0 = fabs(circleData.getRadius());
    const double r1 = fabs(data.getRadius());
    if (fabs(d - fabs(r0 - r1)) < 20. * DM_TOLERANCE || fabs(d - fabs(r0 + r1)) < 20. * DM_TOLERANCE)
    {
        return true;
    }
    return false;
}

/// @brief Creates this circle from two opposite points.
/// @param p1 1st point.
/// @param p2 2nd point.
bool DmCircle::createFrom2P(const GePoint3d& p1, const GePoint3d& p2)
{
    const double r = 0.5 * p1.distance2dTo(p2);
    if (r > DM_TOLERANCE)
    {
        data.setRadius(r);
        data.setCenter(p1 + (p2 - p1) * 0.5);
        calculateBorders();
        return true;
    }
    else
    {
        return false;
    }
}

/// @brief Creates this circle from 3 given points which define the circle line.
/// @param p1 1st point.
/// @param p2 2nd point.
/// @param p3 3rd point.
bool DmCircle::createFrom3P(const GePoint3d& p1, const GePoint3d& p2, const GePoint3d& p3)
{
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
    data.setCenter(p1 + offset);
    calculateBorders();
    return true;
}

std::vector<DmEntity* > DmCircle::offsetTwoSides(const double& distance) const
{
    std::vector<DmEntity*> ret;
    ret.push_back(new DmCircle(nullptr, CircleData(data.center(), data.getRadius() + distance)));
    if (fabs(data.getRadius() - distance) > DM_TOLERANCE)
    {
        ret.push_back(new DmCircle(nullptr, CircleData(data.center(), fabs(data.getRadius() - distance))));
    }
    return ret;
}

// create a circle of radius r and tangential to two given entities
GeVectorSolutions DmCircle::createTan2(const std::vector<DmEntity*>& circles, const double& r)
{
    if (circles.size() < 2)
    {
        return {};
    }

    const auto* c0 = yicad_dynamic_cast<const DmCurve>(circles[0]);
    const auto* c1 = yicad_dynamic_cast<const DmCurve>(circles[1]);
    if (!c0 || !c1)
    {
        return {};
    }

    auto e0 = c0->offsetTwoSides(r);
    auto e1 = c1->offsetTwoSides(r);
    GeVectorSolutions centers;
    if (!e0.empty() && !e1.empty())
    {
        for (auto it0 = e0.begin(); it0 != e0.end(); it0++)
        {
            for (auto it1 = e1.begin(); it1 != e1.end(); it1++)
            {
                const GeVectorSolutions pts = Information::getIntersection(*it0, *it1);
                for (const GePoint3d& p : pts)
                {
                    centers.push_back(p);
                }
            }
        }
    }
    for (auto* e : e0)
    {
        delete e;
    }
    for (auto* e : e1)
    {
        delete e;
    }
    return centers;
}

std::vector<DmCircle> DmCircle::createTan3(const std::vector<DmEntity*>& circles)
{
    std::vector<DmCircle> ret;
    if (circles.size() != 3)
    {
        return ret;
    }

    std::vector<DmCircle> cs;
    for (auto c : circles)
    {
        if (!c)
        {
            return ret;
        }
        const std::optional<GePoint3d> center = c->getCenter();
        if (!center)
        {
            return ret;
        }
        cs.emplace_back(DmCircle(nullptr, CircleData(*center, c->getRadius())));
    }
    unsigned short flags = 0;
    do {
        for (unsigned short j = 0u; j < 3u; ++j)
        {
            if (flags & (1u << j))
            {
                cs[j].setRadius(-fabs(cs[j].getRadius()));
            }
            else
            {
                cs[j].setRadius(fabs(cs[j].getRadius()));
            }
        }
        auto list = solveAppolloniusSingle(cs);
        if (list.size() >= 1)
        {
            for (DmCircle& c0 : list)
            {
                bool addNew = true;
                for (DmCircle& c : ret)
                {
                    if ((c0.data.center() - c.data.center()).length2dSq() < DM_TOLERANCE15 && fabs(c0.getRadius() - c.getRadius()) < DM_TOLERANCE)
                    {
                        addNew = false;
                        break;
                    }
                }
                if (addNew)
                {
                    ret.push_back(c0);
                }
            }
        }
    } while (++flags < 8u);

    for (size_t i = 0; i < ret.size();)
    {
        if (ret[i].testTan3(circles) == false)
        {
            ret.erase(ret.begin() + i);
        }
        else
        {
            ++i;
        }
    }
    for (auto& e : ret)
    {
        e.calculateBorders();
    }
    return ret;
}

bool DmCircle::testTan3(const std::vector<DmEntity*>& circles)
{
    if (circles.size() != 3)
    {
        return false;
    }
    for (auto const& c : circles)
    {
        if (!c)
        {
            return false;
        }
        const std::optional<GePoint3d> cc = c->getCenter();
        if (!cc)
        {
            return false;
        }
        const double r0 = fabs(data.getRadius());
        const double r1 = fabs(c->getRadius());
        const double dist = fabs((data.center() - *cc).length2d());

        double const rmax = std::max(r0, r1);
        if (dist < rmax)
        {
            return fabs(dist - fabs(r0 - r1)) <= sqrt(DBL_EPSILON) * rmax;
        }
        else
        {
            return fabs(dist - fabs(r0 + r1)) <= sqrt(DBL_EPSILON) * rmax;
        }
    }
    return true;
}

// solve one of the eight Appollonius Equations
// | Cx - Ci|^2=(Rx+Ri)^2
// with Cx the center of the common tangent circle, Rx the radius. Ci and Ri are the Center and radius of the i-th existing circle
std::vector<DmCircle> DmCircle::solveAppolloniusSingle(const std::vector<DmCircle>& circles)
{
    std::vector<DmCircle> ret;

    std::vector<GePoint3d> centers;
    std::vector<double> radii;

    for (const auto& c : circles)
    {
        const std::optional<GePoint3d> cc = c.getCenter();
        if (!cc)
        {
            return ret;
        }
        centers.push_back(*cc);
        radii.push_back(c.getRadius());
    }

    std::vector<std::vector<double> > mat(2, std::vector<double>(3, 0.));
    mat[0][0] = centers[2].x - centers[0].x;
    mat[0][1] = centers[2].y - centers[0].y;
    mat[1][0] = centers[2].x - centers[1].x;
    mat[1][1] = centers[2].y - centers[1].y;
    if (fabs(mat[0][0] * mat[1][1] - mat[0][1] * mat[1][0]) < DM_TOLERANCE2)
    {
        size_t i0 = 0;
        if (centers[0].distance2dTo(centers[1]) <= DM_TOLERANCE || centers[0].distance2dTo(centers[2]) <= DM_TOLERANCE)
        {
            i0 = 1;
        }
        Quadratic lc0(&(circles[i0]), &(circles[(i0 + 1) % 3]));
        Quadratic lc1(&(circles[i0]), &(circles[(i0 + 2) % 3]));
        auto c0 = Quadratic::getIntersection(lc0, lc1);
        for (size_t i = 0; i < c0.size(); i++)
        {
            const double dc = c0[i].distance2dTo(centers[i0]);
            ret.push_back(DmCircle(nullptr, CircleData(c0[i], fabs(dc - radii[i0]))));
            if (dc > radii[i0])
            {
                ret.push_back(DmCircle(nullptr, CircleData(c0[i], dc + radii[i0])));
            }
        }
        return ret;
    }
    // r^0 term
    const auto sq2 = [](const GePoint3d& p) { return p.x * p.x + p.y * p.y; };
    mat[0][2] = 0.5 * (sq2(centers[2]) - sq2(centers[0]) + radii[0] * radii[0] - radii[2] * radii[2]);
    mat[1][2] = 0.5 * (sq2(centers[2]) - sq2(centers[1]) + radii[1] * radii[1] - radii[2] * radii[2]);
    std::vector<double> sm(2, 0.);
    if (Math2d::linearSolver(mat, sm) == false)
    {
        return ret;
    }

    const GePoint3d vp(sm[0], sm[1], 0.0);

    // r term
    mat[0][2] = radii[0] - radii[2];
    mat[1][2] = radii[1] - radii[2];
    if (Math2d::linearSolver(mat, sm) == false)
    {
        return ret;
    }
    const GeVector3d vq(sm[0], sm[1], 0.0);

    // form quadratic equation for r
    const GeVector3d dcp = vp - centers[0];
    const double a = vq.length2dSq() - 1.;
    if (fabs(a) < DM_TOLERANCE * 1e-4)
    {
        return ret;
    }
    std::vector<double> ce;
    ce.push_back(2. * (dcp.dot2d(vq) - radii[0]) / a);
    ce.push_back((dcp.length2dSq() - radii[0] * radii[0]) / a);
    std::vector<double>&& vr = Math2d::quadraticSolver(ce);
    for (size_t i = 0; i < vr.size(); i++)
    {
        if (vr.at(i) < DM_TOLERANCE)
        {
            continue;
        }
        ret.emplace_back(DmCircle(nullptr, CircleData(vp + vq * vr.at(i), fabs(vr.at(i)))));
    }

    return ret;
}

GeVectorSolutions DmCircle::getRefPoints() const
{
    const GeVector3d v1(data.getRadius(), 0.0, 0.0);
    const GeVector3d v2(0.0, data.getRadius(), 0.0);

    return GeVectorSolutions({data.center(), data.center() + v1, data.center() + v2, data.center() - v1, data.center() - v2});
}

std::optional<GePoint3d> DmCircle::getNearestEndpoint(const GePoint3d& coord, double* dist /*= nullptr*/) const
{
    return getNearestMiddle(coord, dist, 0);
}

std::optional<GePoint3d> DmCircle::getNearestPointOnEntity(const GePoint3d& coord, bool /*onEntity*/, double* dist, DmEntity** entity) const
{
    if (entity)
    {
        *entity = const_cast<DmCircle*>(this);
    }

    GeVector3d vp = coord - data.center();
    const double d = vp.length2d();
    if (d < DM_TOLERANCE)
    {
        return std::nullopt;
    }
    const GePoint3d res = data.center() + vp * (data.getRadius() / d);

    if (dist)
    {
        *dist = coord.distance2dTo(res);
    }
    return res;
}

// find the tangential points from a given point, i.e., the tangent lines should pass the given point and tangential points
GeVectorSolutions DmCircle::getTangentPoint(const GePoint3d& point) const
{
    GeVectorSolutions ret;
    const double r = data.getRadius();
    const double r2 = r * r;
    if (r2 < DM_TOLERANCE2)
    {
        return ret; // circle too small
    }
    GeVector3d vp = point - data.center();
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

std::optional<GeVector3d> DmCircle::getTangentDirection(const GePoint3d& point) const
{
    const GeVector3d vp = point - data.center();
    return GeVector3d(-vp.y, vp.x, 0.0);
}

std::optional<GePoint3d> DmCircle::getNearestCenter(const GePoint3d& coord, double* dist) const
{
    if (dist)
    {
        *dist = coord.distance2dTo(data.center());
    }
    return data.center();
}

std::optional<GePoint3d> DmCircle::getMiddlePoint(void) const
{
    return std::nullopt;
}

std::optional<GePoint3d> DmCircle::getNearestMiddle(const GePoint3d& coord, double* dist /*= nullptr*/, const int middlePoints /*= 1*/) const
{
    if (data.getRadius() <= DM_TOLERANCE)
    {
        // circle too short
        if (nullptr != dist)
        {
            *dist = DM_MAXDOUBLE;
        }
        return std::nullopt;
    }

    const std::optional<GePoint3d> nearest = getNearestPointOnEntity(coord, true, dist);
    if (!nearest)
    {
        return std::nullopt;
    }
    const int iCounts = middlePoints + 1;
    const double dAngleSteps = M_PI_2 / iCounts;
    const double dAngleToPoint = Math2d::correctAngle((*nearest - data.center()).angle2d());
    int iStepCount = static_cast<int>((dAngleToPoint + 0.5 * dAngleSteps) / dAngleSteps);
    if (0 < middlePoints)
    {
        // for nearest middle eliminate start/endpoints
        int iQuadrant = static_cast<int>(dAngleToPoint / 0.5 / M_PI);
        int iQuadrantStep = iStepCount - iQuadrant * iCounts;
        if (0 == iQuadrantStep)
        {
            ++iStepCount;
        }
        else if (iCounts == iQuadrantStep)
        {
            --iStepCount;
        }
    }

    const double a = dAngleSteps * iStepCount;
    const GePoint3d vPoint = data.center() + GeVector3d(std::cos(a), std::sin(a), 0.0) * data.getRadius();

    if (dist)
    {
        *dist = vPoint.distance2dTo(coord);
    }

    return vPoint;
}

std::optional<GePoint3d> DmCircle::getNearestOrthTan(const GePoint3d& coord, const DmLine& normal, bool /*onEntity = false*/) const
{
    const GeVector3d vp0 = coord - data.center();
    const double ang = normal.getStartAngle();
    const GeVector3d vp1(std::cos(ang), std::sin(ang), 0.0);
    const double d = vp0.dot2d(vp1);
    if (d >= 0.)
    {
        return data.center() + vp1 * data.getRadius();
    }
    else
    {
        return data.center() - vp1 * data.getRadius();
    }
}

bool DmCircle::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    const auto transformed = data.toGeCircle3d().transformBy(xform);
    if (!transformed)
    {
        return false;
    }
    GeVector3d newNormal = xform.transformNormal(data.normal());
    if (newNormal.lengthSq() <= GeTol::defaultTol().equalVectorSq())
    {
        return false;
    }
    newNormal.normalize();
    data.setCenter(transformed->center);
    data.setRadius(transformed->radius);
    data.setNormal(newNormal);
    data.setElevation(transformed->center.asVector().dot(newNormal));
    calculateBorders();
    return true;
}

/// @brief this function creates offset
/// @param coord, position indicates the direction of offset
/// @param distance, distance of offset
/// @return true, if success, otherwise, false
bool DmCircle::offset(const GePoint3d& coord, const double& distance)
{
    double r0 = coord.distance2dTo(data.center());
    if (r0 > data.getRadius())
    {
        // external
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

double DmCircle::getDirection1() const
{
    return M_PI_2;
}

/// @return Direction 2. The angle at which the arc starts at the endpoint.
double DmCircle::getDirection2() const
{
    return M_PI_2 * 3.0;
}

/// @brief 计算获得圆的离散化点
/// @param center 圆心坐标
/// @param radius 半径
/// @return 离散化顶点坐标
std::vector<double> DmCircle::calculateVertexs(const GePoint3d& center, const double radius)
{
    std::vector<double> vertexs;
    auto curve_points = DM_CURVE_VERTEXS;
    float angle = 0;
    for (int i = 0; i <= curve_points; i++)
    {
        angle = (((float)i) / curve_points) * (2 * DM_PI);
        vertexs.emplace_back((center.x + radius * cos(angle)));
        vertexs.emplace_back((center.y + radius * sin(angle)));
    }
    return vertexs;
}

void DmCircle::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
    constexpr double kRefThreshold = 1.0e-4;
    if (ref.distance2dTo(data.center()) < kRefThreshold)
    {
        data.setCenter(data.center() + offset);
        moveBorders(offset);
        return;
    }
    const GeVector3d vx(data.getRadius(), 0.0, 0.0);
    const GeVector3d vy(0.0, data.getRadius(), 0.0);
    GeVectorSolutions sol;
    sol.push_back(data.center() + vx);
    sol.push_back(data.center() - vx);
    sol.push_back(data.center() + vy);
    sol.push_back(data.center() - vy);
    double dist = 0.0;
    const std::optional<GePoint3d> closest = sol.getClosest(ref, &dist);
    if (!closest || dist > kRefThreshold)
    {
        return;
    }
    data.setRadius(data.center().distance2dTo(*closest + offset));
    calculateBorders();
}

/// @brief return the equation of the entity for quadratic
/// return a vector contains:
/// m0 x^2 + m1 xy + m2 y^2 + m3 x + m4 y + m5 =0
/// for linear:
/// m0 x + m1 y + m2 =0
Quadratic DmCircle::getQuadratic() const
{
    std::vector<double> ce(6, 0.);
    ce[0] = 1.;
    ce[2] = 1.;
    ce[5] = -data.getRadius() * data.getRadius();
    Quadratic ret(ce);
    ret.move(data.center().asVector());
    return ret;
}

void DmCircle::filerOut(IDmFiler& filer) const
{
    DmCurve::filerOut(filer);
    filer.writePoint3d(data.center());
    filer.writeDouble(data.radius());
    filer.writeVector3d(data.normal());
    filer.writeDouble(data.elevation());
}

void DmCircle::filerIn(IDmFiler& filer)
{
    DmCurve::filerIn(filer);
    data.setCenter(filer.readPoint3d());
    data.setRadius(filer.readDouble());
    data.setNormal(filer.readVector3d());
    data.setElevation(filer.readDouble());
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmCircle::postLoadFinalize()
{
    calculateBorders();
}

void DmCircle::worldDraw(IGiWorldDraw& wd) const
{
    wd.geometry().circle(data.center(), data.getRadius());
}

bool DmCircle::canSplit() const
{
    return true;
}

bool DmCircle::canSplitAtPoint() const
{
    return false;
}

bool DmCircle::splitBetween(const GePoint3d& firstCoord,
                            const GePoint3d& secondCoord,
                            std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    if (!validateSplitBetweenPoints(firstCoord, secondCoord))
    {
        return false;
    }

    const double a1 = Math2d::correctAngle((firstCoord - data.center()).angle2d());
    const double a2 = Math2d::correctAngle((secondCoord - data.center()).angle2d());
    auto seg1 = std::make_unique<DmArc>(
        nullptr, ArcData(data.center(), GeVector3d::kZAxis, data.getRadius(), a1, a2));
    auto seg2 = std::make_unique<DmArc>(
        nullptr, ArcData(data.center(), GeVector3d::kZAxis, data.getRadius(), a2, a1));
    applySplitSegmentAttributes(*seg1);
    applySplitSegmentAttributes(*seg2);
    outSegments.push_back(std::move(seg1));
    outSegments.push_back(std::move(seg2));
    return true;
}

bool DmCircle::copyGeometryFrom(const DmEntity& other)
{
    if (other.getEntityType() != DM::EntityCircle)
    {
        return false;
    }
    setData(static_cast<const DmCircle&>(other).getData());
    // DmCircle 未覆写 update()，须显式重算包围盒
    calculateBorders();
    update();
    return true;
}
