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


/// @file DmEllipse.cpp
/// @brief 椭圆/椭圆弧实体类实现

#include "DmEllipse.h"


#include "DmCircle.h"
#include "DmLine.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "DmMemento.h"
#include "Information.h"
#include "Math2d.h"
#include <cassert>
#include <cmath>
#include  "Quadratic.h"
#include "QuarticEquation.h"
#include "Debug.h"

#ifndef Q_MOC_RUN
#include <boost/version.hpp>
#include <boost/math/tools/roots.hpp>
#include <boost/math/special_functions/ellint_2.hpp>
#if BOOST_VERSION > 104500
#include <boost/math/tools/tuple.hpp>
#endif
#endif

#ifndef EMU_C99
using std::isnormal;
#endif

#include "IDmFiler.h"
#include "IGiGeometry.h"

TYPESYSTEM_SOURCE(DmEllipse, DmCurve, 0)

namespace
{
using DmEllipseMemento = DmDataMemento<DmEntityBaseState, EllipseData>;
}  // namespace

std::unique_ptr<IDmMemento> DmEllipse::captureMemento() const
{
    return std::make_unique<DmEllipseMemento>(captureEntityBase(), data);
}

void DmEllipse::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmEllipseMemento*>(&memento);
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

//functor to solve for distance, used by snapDistance
class EllipseDistanceFunctor
{
public:
    EllipseDistanceFunctor(DmEllipse const* ellipse, double const& target)
        : distance(target)
        , e(ellipse)
        , ra(e->getMajorRadius())
        , k2(1. - e->getRatio() * e->getRatio())
        , k2ra(k2* ra)
    {
    }

    void setDistance(const double& target)
    {
        distance = target;
    }

#if BOOST_VERSION > 104500
    boost::math::tuple<double, double, double> operator()(double const& z) const
    {
#else
    boost::fusion::tuple<double, double, double> operator()(double const& z) const
    {
#endif
        double const cz = cos(z);
        double const sz = sin(z);
        //delta amplitude
        double const d = sqrt(1 - k2 * sz * sz);
        // return f(x), f'(x) and f''(x)
#if BOOST_VERSION > 104500
        return boost::math::make_tuple(
#else
        return boost::fusion::make_tuple(
#endif
            e->getEllipseLength(z) - distance, ra * d, k2ra * sz * cz / d);
    }

private:
    double distance;
    DmEllipse const* const e;
    const double ra;
    const double k2;
    const double k2ra;
};

/// @brief getNearestDistHelper find end point after trimmed by amount
/// @param e ellipse which is not reversed, assume ratio (a/b) >= 1
/// @param trimAmount the length of the trimmed is increased by this amount
/// @param coord current mouse position
/// @param dist if this pointer is not nullptr, save the distance from the new end point to mouse position coord
/// @return the new end point of the trimmed. Only one end of the entity is trimmed
std::optional<GePoint3d> getNearestDistHelper(DmEllipse const& e, double trimAmount, GePoint3d const& coord, double* dist = nullptr)
{
    double const x1 = e.getStartParam();

    double const guess = x1 + M_PI;
    int const digits = std::numeric_limits<double>::digits;

    double const wholeLength = e.getEllipseLength(0, 0); // start/end angle 0 is used for whole ellipses

    double trimmed = e.getLength() + trimAmount;

    // choose the end to trim by the mouse position coord
    const auto sp = e.getStartpoint();
    const auto ep = e.getEndpoint();
    bool const trimEnd = (sp && ep) && coord.distanceSqTo(*sp) <= coord.distanceSqTo(*ep);

    if (trimEnd)
    {
        trimmed = trimAmount > 0 ? wholeLength - trimAmount : -trimAmount;
    }

    // solve equation of the distance by second order newton_raphson
    EllipseDistanceFunctor X(&e, trimmed);
    using namespace boost::math::tools;
    double const sol = halley_iterate<EllipseDistanceFunctor, double>(X, guess, x1, x1 + 2 * M_PI - DM_TOLERANCE_ANGLE, digits);

    GePoint3d const vp = e.getEllipsePoint(sol);
    if (dist)
    {
        *dist = vp.distanceTo(coord);
    }
    return vp;
}

DmEllipse::DmEllipse(DmEntity* parent, const EllipseData& d)
    : DmCurve(parent)
    , data(d)
{
    calculateBorders();
}

DmEntity* DmEllipse::clone() const
{
    DmEllipse* e = new DmEllipse(*this);
    e->resetId();
    return e;
}

DM::EntityType DmEllipse::getEntityType() const
{
    return DM::EntityEllipse;
}

// Calculates the boundary box of this ellipse.
void DmEllipse::calculateBorders()
{
    const GeEllipse3d e = data.toGeEllipse3d();
    if (!e.isValid())
    {
        m_bounds.reset();
        return;
    }
    m_bounds = e.boundingBox();
}

GeVectorSolutions DmEllipse::getFoci() const
{
    DmEllipse e = *this;
    if (getRatio() > 1.)
    {
        e.switchMajorMinor();
    }
    GeVector3d vp(e.getMajorP() * sqrt(1. - e.getRatio() * e.getRatio()));  //长轴方向（MajorP），c长度的矢量
    const GePoint3d c = data.center();
    return GeVectorSolutions({ c + vp, c - vp });
}

GeVectorSolutions DmEllipse::getRefPoints() const
{
    GeVectorSolutions ret;
    if (!isClosed())
    {
        //no start/end point for whole ellipse
        if (auto sp = getStartpoint())
        {
            ret.push_back(*sp);
        }
        if (auto ep = getEndpoint())
        {
            ret.push_back(*ep);
        }
    }
    ret.push_back(data.center());
    //ret.push_back(getFoci()); //不显示焦点
    ret.push_back(getMajorPoint());
    ret.push_back(getMinorPoint());
    return ret;
}

GeVector3d DmEllipse::getNormal() const
{
    return data.normal();
}

void DmEllipse::setNormal(const GeVector3d& normal)
{
    data.setNormal(normal);
}

bool DmEllipse::isClockwise() const
{
    return getNormal().z < 0.0;
}

void DmEllipse::setClockwise(const bool& clockwise)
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
            data.setNormal(GeVector3d(0.0, 0.0, 1.0));
            changed = true;
        }
    }
    if (changed)
    {
        // todo :待验证
        double oldStart = getStartParam();
        double oldEnd = getEndParam();
        double newStart = Math2d::correctAngle(M_PI * 2.0 - oldEnd);
        double newEnd = Math2d::correctAngle(M_PI * 2.0 - oldStart);
        data.setStartParam(newStart);
        data.setEndParam(newEnd);
    }
}

void DmEllipse::switchStartEndParam()
{
    double oldStart = data.startParam();
    double oldEnd = data.endParam();
    data.setStartParam(oldEnd);
    data.setEndParam(oldStart);
}

std::optional<GePoint3d> DmEllipse::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
    const auto startpoint = getStartpoint();
    const auto endpoint = getEndpoint();
    if (!startpoint || !endpoint)
    {
        if (dist)
        {
            *dist = DM_MAXDOUBLE;
        }
        return std::nullopt;
    }

    const double dist1 = startpoint->distanceSqTo(coord);
    const double dist2 = endpoint->distanceSqTo(coord);

    if (dist2 < dist1)
    {
        if (dist)
        {
            *dist = sqrt(dist2);
        }
        return endpoint;
    }
    else
    {
        if (dist)
        {
            *dist = sqrt(dist1);
        }
        return startpoint;
    }
}

// find the tangential points from a given point, i.e., the tangent lines should pass the given point and tangential points
GeVectorSolutions DmEllipse::getTangentPoint(const GePoint3d& point) const
{
    const GePoint3d cPt = data.center();
    GeVector3d point2 = point - cPt;
    const double angle = getAngle();
    point2 = point2.rotateBy(-angle);
    GeVectorSolutions sol;
    double a = getMajorRadius();
    if (a < DM_TOLERANCE || getRatio() < DM_TOLERANCE)
    {
        return sol;
    }
    DmCircle c(nullptr, CircleData(GePoint3d::kOrigin, a));
    point2.y /= getRatio();
    sol = c.getTangentPoint(GePoint3d(point2.x, point2.y, point2.z));
    sol.scale(GeVector3d(1., getRatio(), 1.));
    sol.rotate(GePoint3d::kOrigin, angle);
    sol.move(cPt.asVector());
    return sol;
}

std::optional<GeVector3d> DmEllipse::getTangentDirection(const GePoint3d& point) const
{
    const double angle = getAngle();
    GeVector3d vp = (point - data.center()).rotateBy(-angle);
    vp.y /= getRatio();
    double a = getMajorRadius();
    if (a < DM_TOLERANCE || getRatio() < DM_TOLERANCE)
    {
        return std::nullopt;
    }
    DmCircle c(nullptr, CircleData(GePoint3d::kOrigin, a));
    auto direction = c.getTangentDirection(GePoint3d(vp.x, vp.y, vp.z));
    if (!direction)
    {
        return std::nullopt;
    }
    direction->y *= getRatio();
    return direction->rotateBy(angle);
}

// find total length of the ellipse (arc)
double DmEllipse::getLength() const
{
    return length();
}

double DmEllipse::getEllipseLength(double x1, double x2) const
{
    double a(getMajorRadius()), k(getRatio());
    k = 1 - k * k;//elliptic modulus, or eccentricity
    x1 = Math2d::correctAngle(x1);
    x2 = Math2d::correctAngle(x2);
    if (x2 < x1 + DM_TOLERANCE_ANGLE)
    {
        x2 += 2. * M_PI;
    }
    double ret = 0.;
    if (x2 >= M_PI)
    {
        ret = (static_cast<int>((x2 + DM_TOLERANCE_ANGLE) / M_PI) - (static_cast<int>((x1 + DM_TOLERANCE_ANGLE) / M_PI))) * 2;
        ret *= boost::math::ellint_2<double>(k);
    }
    x1 = fmod(x1, M_PI);
    x2 = fmod(x2, M_PI);
    if (fabs(x2 - x1) > DM_TOLERANCE_ANGLE)
    {
        ret += Math2d::ellipticIntegral_2(k, x2) - Math2d::ellipticIntegral_2(k, x1);
    }
    return a * ret;
}

// arc length from start point (startAngle)
double DmEllipse::getEllipseLength(double x2) const
{
    return getEllipseLength(getStartParam(), x2);
}

bool DmEllipse::switchMajorMinor(void)
{
    if (fabs(data.ratio()) < DM_TOLERANCE)
    {
        return false;
    }
    const auto vp_start = getStartpoint();
    const auto vp_end = getEndpoint();
    GeVector3d vp = getMajorP();
    setMajorP(GeVector3d(-data.ratio() * vp.y, data.ratio() * vp.x, 0.0)); // direction pi/2 relative to old MajorP;
    setRatio(1. / data.ratio());
    if (!isClosed() && vp_start && vp_end)
    {
        // only reset start/end points for ellipse arcs, i.e., startAngle endAngle are not both zero
        setStartParam(getEllipseParam(*vp_start));
        setEndParam(getEllipseParam(*vp_end));
    }
    return true;
}

std::optional<GePoint3d> DmEllipse::getStartpoint() const
{
    if (!isClosed())
    {
        return getEllipsePoint(data.startParam());
    }
    return std::nullopt;
}

std::optional<GePoint3d> DmEllipse::getEndpoint() const
{
    if (!isClosed())
    {
        return getEllipsePoint(data.endParam());
    }
    return std::nullopt;
}

GePoint3d DmEllipse::getEllipsePoint(const double& a) const
{
    double ra = getMajorRadius();
    double x = 0.0;
    double y = 0.0;
    // 逆时针
    if (!isClockwise())
    {
        x = ra * std::cos(a);
        y = ra * getRatio() * std::sin(a);
    }
    // 顺时针
    else
    {
        x = ra * std::cos(-a);
        y = ra * getRatio() * std::sin(-a);
    }
    const GeVector3d point = GeVector3d(x, y, 0.0).rotateBy(getAngle());
    return data.center() + point;
}

std::optional<GePoint3d> DmEllipse::getNearestPointOnEntity(const GePoint3d& coord, bool onEntity, double* dist, DmEntity** entity) const
{
    if (entity)
    {
        *entity = const_cast<DmEllipse*>(this);
    }

    const GePoint3d cPt = data.center();
    const double majorAng = getAngle();
    const GeVector3d coordVec = (coord - cPt).rotateBy(-majorAng);
    const GePoint3d coord_copy(coordVec.x, coordVec.y, 0.0);
    double x0 = coord_copy.x;
    double y0 = coord_copy.y;
    double a = getMajorRadius();
    double b = a * getRatio();
    double A = b * b - a * a;
    double B = a * x0;
    double C = -b * y0;
    double a_ = -C; //a'
    double b_ = 2.0 * (B - A); //b'
    double d_ = 2.0 * (B + A); //d'
    double e_ = C;//e'
    QuarticEquation equation(a_, b_, 0.0, d_, e_);
    std::vector<double> res = equation.getResults();
    double startParam = getStartParamNormal();
    double endParam = getEndParamNormal();
    double minDist = DM_MAXDOUBLE;
    bool found = false;
    GePoint3d closetPt;
    for (int i = 0; i < (int)res.size(); i++)
    {
        double mres = res[i];
        double theta = std::atan(mres) * 2.0;
        theta = Math2d::correctAngle(theta);
        if (onEntity)
        {
            if (!Math2d::isAngleBetween(theta, startParam, endParam))
            {
                continue;
            }
        }
        double xa = a * std::cos(theta);
        double ya = b * std::sin(theta);
        GePoint3d tanPt(xa, ya, 0.0);
        double distance = coord_copy.distanceTo(tanPt);
        if (distance < minDist)
        {
            minDist = distance;
            closetPt = tanPt;
            found = true;
        }
    }

    if (!found)
    {
        if (dist)
        {
            *dist = DM_MAXDOUBLE;
        }
        return std::nullopt;
    }
    const GePoint3d ret = cPt + GeVector3d(closetPt.x, closetPt.y, 0.0).rotateBy(majorAng);

    if (dist)
    {
        *dist = minDist;
    }
    return ret;
}

bool DmEllipse::isPointOnEntity(const GePoint3d& coord, double tolerance) const
{
    // 将点转到以majorP为X轴，椭圆中心为原点的坐标系，判断椭圆方程左边的值是否接近1。
    double t = fabs(tolerance);
    double a = getMajorRadius();
    double b = a * getRatio();
    GeVector3d vp = (coord - data.center()).rotateBy(-getAngle());
    vp.x /= a;
    vp.y /= b;
    if (fabs(vp.length2dSq() - 1.) > t)
    {
        return false;
    }
    return Math2d::isAngleBetween(std::atan2(vp.y, vp.x), getStartParam(), getEndParam());
}

bool DmEllipse::isPointInside(const GePoint3d& coord, double tolerance) const
{
    // 将点转到以majorP为X轴，椭圆中心为原点的坐标系，判断椭圆方程左边的值是否<=1。
    double t = fabs(tolerance);
    double a = getMajorRadius();
    double b = a * getRatio();
    GeVector3d vp = (coord - data.center()).rotateBy(-getAngle());
    vp.x /= a;
    vp.y /= b;
    if (vp.length2dSq() <= t + 1.0)
    {
        return true;
    }
    return false;
}

GePoint3d DmEllipse::getLocalOfPoint(const GePoint3d& coord) const
{
    const GeVector3d vp = (coord - data.center()).rotateBy(-getAngle());
    return GePoint3d(vp.x, vp.y, vp.z);
}

std::optional<GePoint3d> DmEllipse::getNearestCenter(const GePoint3d& coord, double* dist) const
{
    GePoint3d vCenter = data.center();
    double distCenter = coord.distanceTo(vCenter);

    GeVectorSolutions vsFoci = getFoci();
    if (const auto vFocus1 = vsFoci.get(0))
    {
        const double distFocus1 = coord.distanceTo(*vFocus1);
        if (distFocus1 < distCenter)
        {
            vCenter = *vFocus1;
            distCenter = distFocus1;
        }
    }
    if (const auto vFocus2 = vsFoci.get(1))
    {
        const double distFocus2 = coord.distanceTo(*vFocus2);
        if (distFocus2 < distCenter)
        {
            vCenter = *vFocus2;
            distCenter = distFocus2;
        }
    }

    if (dist)
    {
        *dist = distCenter;
    }
    return vCenter;
}

/// @brief create from quadratic form:
/// dn[0] x^2 + dn[1] xy + dn[2] y^2 =1
/// keep the ellipse center before calling this function
bool DmEllipse::createFromQuadratic(const std::vector<double>& dn)
{
    if (dn.size() != 3)
    {
        return false;
    }
    double a = dn[0];
    const double c = dn[1];
    double b = dn[2];

    //Eigen system
    const double d = a - b;
    const double s = hypot(d, c);

    // eigenvalues are required to be positive for ellipses
    if (s >= a + b)
    {
        return false;
    }
    const double denom = sqrt(0.5 * (a + b - s));
    const double ang = (a >= b) ? atan2(d + s, -c) : atan2(-c, s - d);
    setMajorP(GeVector3d(std::cos(ang), std::sin(ang), 0.0) / denom);
    setRatio(sqrt((a + b - s) / (a + b + s)));

    // start/end angle at 0. means a whole ellipse, instead of an elliptic arc
    setStartParam(0.);
    setEndParam(0.);
    calculateBorders();
    return true;
}

bool DmEllipse::createFromQuadratic(const Quadratic& q)
{
    if (!q.isQuadratic())
    {
        return false;
    }
    auto const& mQ = q.getQuad();
    double const& a = mQ(0, 0);
    double const& c = 2. * mQ(0, 1);
    double const& b = mQ(1, 1);
    auto const& mL = q.getLinear();
    double const& d = mL(0);
    double const& e = mL(1);
    double determinant = c * c - 4. * a * b;
    if (determinant >= -DBL_EPSILON)
    {
        return false;
    }

    const GeVector3d eCenter = GeVector3d(2. * b * d - e * c, 2. * a * e - d * c, 0.0) / determinant;
    // generate centered quadratic
    Quadratic qCentered = q;
    qCentered.move(-eCenter);
    if (qCentered.constTerm() >= -DBL_EPSILON)
    {
        return false;
    }
    const auto& mq2 = qCentered.getQuad();
    const double factor = -1. / qCentered.constTerm();
    // quadratic terms
    if (!createFromQuadratic({ mq2(0,0) * factor, 2. * mq2(0,1) * factor, mq2(1,1) * factor }))
    {
        return false;
    }

    // move back to center
    move(eCenter);
    return true;
}

// create Ellipse inscribed in a quadrilateral finding the tangential points and ellipse center
bool DmEllipse::createInscribeQuadrilateral(const std::vector<DmLine*>& lines)
{
    if (lines.size() != 4)
    {
        return false; // only do 4 lines
    }
    std::vector<std::unique_ptr<DmLine> > quad(4);
    {
        // form quadrilateral from intersections
        DmEntityGroup c0(false);
        for (DmLine* const p : lines)
        {
            // copy the line pointers
            c0.addEntity(p);
        }
        GeVectorSolutions const& s0 = Information::createQuadrilateral(c0);
        if (s0.size() != 4)
        {
            return false;
        }
        for (size_t i = 0; i < 4; ++i)
        {
            quad[i].reset(new DmLine{ s0[i], s0[(i + 1) % 4] });
        }
    }

    // center of original square projected, intersection of diagonal
    GePoint3d centerProjection;
    {
        std::vector<DmLine> diagonal;
        diagonal.emplace_back(quad[0]->getStartpoint().value_or(GePoint3d::kOrigin),
                              quad[1]->getEndpoint().value_or(GePoint3d::kOrigin));
        diagonal.emplace_back(quad[1]->getStartpoint().value_or(GePoint3d::kOrigin),
                              quad[2]->getEndpoint().value_or(GePoint3d::kOrigin));
        GeVectorSolutions const& sol = Information::getIntersectionLineLine(&diagonal[0], &diagonal[1]);
        const auto cp = sol.get(0);
        if (!cp)
        {
            //this should not happen
            return false;
        }
        centerProjection = *cp;
    }
    std::vector<GeVector3d> tangent;//holds the tangential points on edges, in the order of edges: 1 3 2 0
    int parallel = 0;
    int parallel_index = 0;
    for (int i = 0; i <= 1; ++i)
    {
        GeVectorSolutions const& sol1 = Information::getIntersectionLineLine(quad[i].get(), quad[(i + 2) % 4].get());
        GeVector3d direction;
        if (const auto s1 = sol1.get(0))
        {
            direction = *s1 - centerProjection;
        }
        else
        {
            direction = quad[i]->getEndpoint().value_or(GePoint3d::kOrigin)
                      - quad[i]->getStartpoint().value_or(GePoint3d::kOrigin);
            ++parallel;
            parallel_index = i;
        }
        DmLine l(centerProjection, centerProjection + direction);
        for (int k = 1; k <= 3; k += 2)
        {
            GeVectorSolutions sol2 = Information::getIntersectionLineLine(&l, quad[(i + k) % 4].get());
            if (const auto s2 = sol2.get(0))
            {
                tangent.push_back(s2->asVector());
            }
        }
    }

    if (tangent.size() < 3)
    {
        return false;
    }

    //find ellipse center by projection
    GePoint3d ellipseCenter;
    {
        const GeVector3d m0 = (tangent[0] + tangent[2]) * 0.5;
        const GeVector3d m1 = (tangent[1] + tangent[2]) * 0.5;
        DmLine cl0(quad[1]->getEndpoint().value_or(GePoint3d::kOrigin), GePoint3d(m0.x, m0.y, m0.z));
        DmLine cl1(quad[2]->getEndpoint().value_or(GePoint3d::kOrigin), GePoint3d(m1.x, m1.y, m1.z));
        GeVectorSolutions const& sol = Information::getIntersection(&cl0, &cl1, false);
        const auto ec = sol.get(0);
        if (!ec)
        {
            return false;
        }
        ellipseCenter = *ec;
    }
    if (parallel == 1)
    {
        // trapezoid
        DmLine* l0 = quad[parallel_index].get();
        DmLine* l1 = quad[(parallel_index + 2) % 4].get();
        const GePoint3d mid0 = l0->getMiddlePoint().value_or(GePoint3d::kOrigin);
        const GePoint3d mid1 = l1->getMiddlePoint().value_or(GePoint3d::kOrigin);
        const GePoint3d centerPoint((mid0.x + mid1.x) * 0.5, (mid0.y + mid1.y) * 0.5, (mid0.z + mid1.z) * 0.5);
        const GePoint3d l0Start = l0->getStartpoint().value_or(GePoint3d::kOrigin);
        const GePoint3d l0End = l0->getEndpoint().value_or(GePoint3d::kOrigin);
        // not symmetric, no inscribed ellipse
        if (fabs(centerPoint.distanceTo(l0Start) - centerPoint.distanceTo(l0End)) > DM_TOLERANCE)
        {
            return false;
        }
        // symmetric
        double d = l0->getDistanceToPoint(centerPoint);
        double l = ((l0->getLength() + l1->getLength())) * 0.25;
        double k = 4. * d / fabs(l0->getLength() - l1->getLength());
        double theta = d / (l * k);
        if (theta >= 1. || d < DM_TOLERANCE)
        {
            return false;
        }
        theta = asin(theta);

        // major axis
        double a = d / (k * tan(theta));
        setCenter(GePoint3d::kOrigin);
        setMajorP(GeVector3d(a, 0., 0.));
        setRatio(d / a);
        rotate(l0->getStartAngle());
        setCenter(centerPoint);
        return true;
    }
    std::vector<double> dn(3);
    std::optional<GeVector3d> angleVector;

    const GeVector3d ecVec = ellipseCenter.asVector();
    for (size_t i = 0; i < tangent.size(); i++)
    {
        tangent[i] -= ecVec; // relative to ellipse center
    }
    std::vector<std::vector<double> > mt;
    mt.clear();
    const double symTolerance = 20. * DM_TOLERANCE;
    for (const GeVector3d& vp : tangent)
    {
        // form the linear equation
        // need to remove duplicated {x^2, xy, y^2} terms due to symmetry (x => -x, y=> -y)
        // i.e. rotation of 180 degrees around ellipse center
        std::vector<double> mtRow;
        mtRow.push_back(vp.x * vp.x);
        mtRow.push_back(vp.x * vp.y);
        mtRow.push_back(vp.y * vp.y);
        const double l = hypot(hypot(mtRow[0], mtRow[1]), mtRow[2]);
        bool addRow(true);
        for (const auto& v : mt)
        {
            GeVector3d const dv{ v[0] - mtRow[0], v[1] - mtRow[1], v[2] - mtRow[2] };
            if (dv.length() < symTolerance * l)
            {
                // symmetric
                addRow = false;
                break;
            }
        }
        if (addRow)
        {
            mtRow.push_back(1.);
            mt.push_back(mtRow);
        }
    }
    switch (mt.size())
    {
    case 2:
    {
        // fixme, need to handle degenerate case better
        GeVector3d majorP(tangent[0]);
        double dx(majorP.length());
        if (dx < DM_TOLERANCE2)
        {
            return false; // refuse to return zero size ellipse
        }
        angleVector = GeVector3d(majorP.x / dx, -majorP.y / dx, 0.0);
        const double rotAng = std::atan2(angleVector->y, angleVector->x);
        for (size_t i = 0; i < tangent.size(); i++)
        {
            tangent[i] = tangent[i].rotateBy(rotAng);
        }

        GeVector3d minorP(tangent[2]);
        double dy2(minorP.length2dSq());
        if (fabs(minorP.y) < DM_TOLERANCE || dy2 < DM_TOLERANCE2)
        {
            return false; // refuse to return zero size ellipse
        }

        double ia2 = 1. / (dx * dx);
        double ib2 = 1. / (minorP.y * minorP.y);
        dn[0] = ia2;
        dn[1] = -2. * ia2 * minorP.x / minorP.y;
        dn[2] = ib2 * ia2 * minorP.x * minorP.x + ib2;
    }
    break;
    case 4:
        mt.pop_back(); // only 3 points needed to form the qudratic form
        if (!Math2d::linearSolver(mt, dn))
        {
            return false;
        }
        break;
    default:
        return false; // invalid quadrilateral
    }

    if (!createFromQuadratic(dn))
    {
        return false;
    }
    setCenter(ellipseCenter);

    if (angleVector)
    {
        // need to rotate back, for the parallelogram case
        angleVector->y *= -1.;
        rotate(ellipseCenter, *angleVector);
    }
    calculateBorders();
    return true;
}

// a naive implementation of middle point
// to accurately locate the middle point from arc length is possible by using elliptic integral to find the total arc length, then, using elliptic function to find the half length point
std::optional<GePoint3d> DmEllipse::getMiddlePoint() const
{
    return getNearestMiddle(data.center());
}

// get Nearest equidistant point
std::optional<GePoint3d> DmEllipse::getNearestMiddle(const GePoint3d& coord, double* dist, int middlePoints) const
{
    if (isClosed())
    {
        // no middle point for whole ellipse, startAngle=endAngle=0
        if (dist)
        {
            *dist = DM_MAXDOUBLE;
        }
        return std::nullopt;
    }
    const GePoint3d cPt = data.center();
    double ra(getMajorRadius());
    double rb(getRatio() * ra);
    if (ra < DM_TOLERANCE || rb < DM_TOLERANCE)
    {
        // zero radius, return the center
        if (dist)
        {
            *dist = cPt.distanceTo(coord);
        }
        return cPt;
    }
    const auto sp = getStartpoint();
    const auto ep = getEndpoint();
    if (!sp || !ep)
    {
        if (dist)
        {
            *dist = DM_MAXDOUBLE;
        }
        return std::nullopt;
    }
    double amin = geNormalizeAngle(std::atan2(sp->y - cPt.y, sp->x - cPt.x));
    double amax = geNormalizeAngle(std::atan2(ep->y - cPt.y, ep->x - cPt.x));
    if (isClockwise())
    {
        std::swap(amin, amax);
    }
    double da = fmod(amax - amin + 2. * M_PI, 2. * M_PI);
    if (da < DM_TOLERANCE)
    {
        da = 2. * M_PI; //whole ellipse
    }

    //获得距离coord最近的分段点
    const auto nearOpt = getNearestPointOnEntity(coord, true, dist);
    if (!nearOpt)
    {
        if (dist)
        {
            *dist = DM_MAXDOUBLE;
        }
        return std::nullopt;
    }
    double a = geNormalizeAngle(std::atan2(nearOpt->y - cPt.y, nearOpt->x - cPt.x));
    int counts(middlePoints + 1);
    int i(static_cast<int>(fmod(a - amin + 2. * M_PI, 2. * M_PI) / da * counts + 0.5));
    if (!i)
    {
        i++; // remove end points
    }
    if (i == counts)
    {
        i--;
    }
    a = amin + da * (double(i) / double(counts)) - getAngle();
    GeVector3d vp(std::cos(a), std::sin(a), 0.0);
    const double invMag = std::hypot(vp.x / ra, vp.y / rb);
    vp = (vp / invMag).rotateBy(getAngle());
    const GePoint3d res = cPt + vp;

    if (dist)
    {
        *dist = res.distanceTo(coord);
    }
    return res;
}

/// @brief get the tangential point of a tangential line orthogonal to a given line
/// @param coord current cursor position
/// @param normal the given line
/// @param onEntity should the tangential be required to on entity of the elliptic arc
std::optional<GePoint3d> DmEllipse::getNearestOrthTan(const GePoint3d& coord, const DmLine& normal, bool onEntity) const
{
    const auto sp = normal.getStartpoint();
    const auto ep = normal.getEndpoint();
    if (!sp || !ep)
    {
        return std::nullopt;
    }
    GeVector3d direction = *ep - *sp;
    if (direction.length2dSq() < DM_TOLERANCE15)
    {
        // undefined direction
        return std::nullopt;
    }
    // scale to ellipse angle
    const double majorAng = getAngle();
    direction = direction.rotateBy(-majorAng);
    direction.y *= getRatio();
    double angle = geNormalizeAngle(std::atan2(direction.y, direction.x));
    double ra(getMajorRadius());
    direction = GeVector3d(ra * cos(angle), getRatio() * ra * sin(angle), 0.0); // relative to center
    std::vector<GeVector3d> sol;
    for (int i = 0; i < 2; i++)
    {
        if (!onEntity || Math2d::isAngleBetween(angle, getStartParam(), getEndParam()))
        {
            if (i)
            {
                sol.push_back(-direction);
            }
            else
            {
                sol.push_back(direction);
            }
        }
        angle = Math2d::correctAngle(angle + M_PI);
    }
    if (sol.empty())
    {
        return std::nullopt;
    }
    for (auto& v : sol)
    {
        v = v.rotateBy(majorAng);
    }
    const GePoint3d cPt = data.center();
    GeVector3d vp;
    switch (sol.size())
    {
    case 0:
        return std::nullopt;
    case 2:
        if (sol[1].dot(coord - cPt) > 0.)
        {
            vp = sol[1];
            break;
        }
        // fallthrough for case 2 if dotP <= 0
    default:
        vp = sol[0];
        break;
    }
    return cPt + vp;
}

bool DmEllipse::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    const GeVector3d oldNormal = data.normal();
    const bool closed = data.isClosed();
    auto transformed = data.toGeEllipse3d().transformBy(xform);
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

    double newStart = transformed->startParam;
    double newEnd = transformed->endParam;
    if (transformed->normal.dot(desiredNormal) < 0.0)
    {
        transformed->normal = desiredNormal;
        if (!closed)
        {
            // 法向翻转后短轴反向，参数镜像以保持椭圆弧起终点与曲线几何一致
            newStart = geNormalizeAngle(kGeTwoPi - transformed->endParam);
            newEnd = geNormalizeAngle(kGeTwoPi - transformed->startParam);
        }
    }
    else if (!closed)
    {
        newStart = geNormalizeAngle(newStart);
        newEnd = geNormalizeAngle(newEnd);
    }

    data.setCenter(transformed->center);
    data.setMajorVector(transformed->majorVector());
    data.setRatio(transformed->radiusRatio());
    data.setNormal(desiredNormal);
    data.setElevation(transformed->center.asVector().dot(desiredNormal));
    if (closed)
    {
        data.setStartParam(0.0);
        data.setEndParam(kGeTwoPi);
    }
    else
    {
        data.setStartParam(newStart);
        data.setEndParam(newEnd);
    }
    calculateBorders();
    return true;
}

void DmEllipse::rotate(const double& angle)
{
    (void)transformBy(GeMatrix3d::rotationZ(angle));
}

void DmEllipse::rotate(const GeVector3d& angleVector)
{
    if (angleVector.length2dSq() <= 1.0e-24)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::rotationZ(std::atan2(angleVector.y, angleVector.x)));
}

// make sure angleLength() is not more than 2*M_PI
void DmEllipse::correctAngles()
{
    double pa1 = data.startParam();
    double pa2 = data.endParam();
    pa2 = pa1 + fmod(pa2 - pa1, 2. * M_PI);
    if (fabs(data.startParam() - data.endParam()) < DM_TOLERANCE_ANGLE)
    {
        pa2 += 2. * M_PI;
    }
    data.setStartParam(pa2);
    data.setEndParam(pa1);
}

void DmEllipse::moveStartpoint(const GePoint3d& pos)
{
    data.setStartParam(getEllipseParam(pos));
    correctAngles(); // make sure angleLength is no more than 2*M_PI
    calculateBorders();
}

void DmEllipse::moveEndpoint(const GePoint3d& pos)
{
    data.setEndParam(getEllipseParam(pos));
    correctAngles(); // make sure angleLength is no more than 2*M_PI
    calculateBorders();
}

DM::Ending DmEllipse::getTrimPoint(const GePoint3d& trimCoord, const GePoint3d& /*trimPoint*/)
{
    double angM = getEllipseParam(trimCoord);
    if (Math2d::getAngleDifference(angM, data.startParam()) > Math2d::getAngleDifference(data.endParam(), angM))
    {
        return DM::EndingStart;
    }
    else
    {
        return DM::EndingEnd;
    }
}

double DmEllipse::getEllipseParam(const GePoint3d& pos) const
{
    // 计算：中心到pos的角度所代表的参数。

    GeVector3d m = (pos - data.center()).rotateBy(-getAngle());
    // 逆时针
    if (!isClockwise())
    {
        m.x *= data.ratio(); //等效于m.y /= data.getRatio();
    }
    // 顺时针
    else
    {
        m.x *= data.ratio();
        m.y *= -1.0;    //计算顺时针角度时y得取反
    }

    return geNormalizeAngle(std::atan2(m.y, m.x));
}

double DmEllipse::paramToAngle(double param) const
{
    double a = getMajorRadius();
    double b = getRatio() * a;
    double y = std::sin(param) * b;
    double x = std::cos(param) * a;
    double angle = std::atan2(y, x);    //[-pi, +pi]
    angle = Math2d::correctAngle(angle);
    return angle;
}

double DmEllipse::angleToParam(double angle) const
{
    angle = Math2d::correctAngle(angle);
    // 特殊角度处理
    if (std::abs(angle - M_PI_2) < DM_TOLERANCE_ANGLE || std::abs(angle - M_PI_2 * 3.0) < DM_TOLERANCE_ANGLE)
    {
        return angle;
    }
    // 简化的计算方法：tan(angle) = tan(param) * ratio
    double tan_angle = std::tan(angle);
    double theta = std::atan(tan_angle / getRatio());
    double angle_correct = Math2d::correctAngle2(angle);
    if (angle_correct > M_PI_2 || angle_correct < -M_PI_2)
    {
        theta = Math2d::correctAngle(M_PI + theta);
    }
    else
    {
        theta = Math2d::correctAngle(theta);
    }
    return theta;
}

EllipseData DmEllipse::getData() const
{
    return data;
}

void DmEllipse::setData(const EllipseData& d)
{
    data = d;
}

double DmEllipse::getDirection1() const
{
    double vx = -sin(getStartParam());
    double vy = isClockwise() ? -getRatio() * cos(getStartParam()) : getRatio() * cos(getStartParam());
    return geNormalizeAngle(std::atan2(vy, vx)) + getAngle();
}

// getDirection2 for end point
double DmEllipse::getDirection2() const
{
    double vx = sin(getEndParam());
    double vy = isClockwise() ? getRatio() * cos(getEndParam()) : -getRatio() * cos(getEndParam());
    return geNormalizeAngle(std::atan2(vy, vx)) + getAngle();
}

void DmEllipse::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
    //椭圆弧移动端点
    if (!isClosed())
    {
        if (const auto startpoint = getStartpoint())
        {
            if (ref.distanceSqTo(*startpoint) < DM_TOLERANCE_ANGLE)
            {
                moveStartpoint(*startpoint + offset);
                correctAngles();// avoid extra 2.*M_PI in angles
                calculateBorders();
                return;
            }
        }
        if (const auto endpoint = getEndpoint())
        {
            if (ref.distanceSqTo(*endpoint) < DM_TOLERANCE_ANGLE)
            {
                moveEndpoint(*endpoint + offset);
                correctAngles();// avoid extra 2.*M_PI in angles
                calculateBorders();
                return;
            }
        }
    }

    //移动中心
    const GePoint3d cPt = data.center();
    if (ref.distanceSqTo(cPt) < DM_TOLERANCE_ANGLE)
    {
        // move center
        setCenter(cPt + offset);
        moveBorders(offset);
        return;
    }

    if (data.ratio() > 1.)
    {
        switchMajorMinor();
    }

    // 移动长轴端点
    if (ref.distanceSqTo(getMajorPoint()) < DM_TOLERANCE_ANGLE)
    {
        GeVector3d majorP = getMajorP() + offset;
        double r = majorP.length2d();
        if (r < DM_TOLERANCE)
        {
            return;
        }
        double ratio = getRatio() * getMajorRadius() / r;
        setMajorP(majorP);
        setRatio(ratio);
        if (data.ratio() > 1.)
        {
            switchMajorMinor();
        }
        calculateBorders();
        return;
    }

    //移动短轴端点
    if (ref.distanceSqTo(getMinorPoint()) < DM_TOLERANCE_ANGLE)
    {
        GePoint3d minorP = getMinorPoint() + offset;     // 移动后的短轴端点
        GeVector3d majorV = getMajorP();
        double r2 = majorV.length2dSq();
        if (r2 < DM_TOLERANCE2)
        {
            return;
        }
        GePoint3d projected = cPt + majorV * majorV.dot2d(minorP - cPt) / r2;   //移动后的短轴端点在长轴的投影点
        double r = (minorP - projected).length2d();
        if (r < DM_TOLERANCE)
        {
            return;
        }
        double ratio = getRatio() * r / getMinorRadius();
        setRatio(ratio);
        if (data.ratio() > 1.)
        {
            switchMajorMinor();
        }
        calculateBorders();
        return;
    }
}

Quadratic DmEllipse::getQuadratic() const
{
    // 参考：https://chat.deepseek.com/share/btkje5jq173hhdlexp
    std::vector<double> ce(6, 0.);
    ce[0] = data.majorVector().length2dSq(); // a^2
    ce[2] = data.ratio() * data.ratio() * ce[0]; // b^2
    if (ce[0] < DM_TOLERANCE2 || ce[2] < DM_TOLERANCE2)
    {
        return Quadratic();
    }
    ce[0] = 1. / ce[0]; // A = 1/a^2
    ce[2] = 1. / ce[2]; // C =  1/b^2
    ce[5] = -1.;        // F = -1
    Quadratic ret(ce);
    ret.rotate(getAngle());
    ret.move(data.center().asVector());
    return ret;
}

double DmEllipse::getAngle() const
{
    const GeVector3d m = data.majorVector();
    return geNormalizeAngle(std::atan2(m.y, m.x));
}

double DmEllipse::getParam(double angle) const
{
    GePoint3d pos = data.center() + GeVector3d(std::cos(angle), std::sin(angle), 0.0);
    return getEllipseParam(pos);
}

double DmEllipse::getAngle(double param) const
{
    double a = getMajorRadius();
    double b = a * getRatio();
    double x_a = a * cos(param);
    double y_b = b * sin(param);
    double tan_alpha = y_b / x_a;
    double alpha = atan(tan_alpha); //摆正时的角度
    double mAngle = getAngle();
    double ret = 0.0;
    if (!isClockwise())
    {
        ret = Math2d::correctAngle(alpha + mAngle); //加上主轴的角度
    }
    else
    {
        ret = Math2d::correctAngle(-alpha + mAngle);
    }
    return ret;
}

double DmEllipse::getStartParam() const
{
    return data.startParam();
}

double DmEllipse::getStartParamNormal() const
{
    if (isClockwise())
    {
        return Math2d::correctAngle(M_PI * 2.0 - getEndParam());
    }
    else
    {
        return getStartParam();
    }
}

void DmEllipse::setStartParam(double a1)
{
    data.setStartParam(a1);
}

double DmEllipse::getEndParam() const
{
    return data.endParam();
}

double DmEllipse::getEndParamNormal() const
{
    if (isClockwise())
    {
        return Math2d::correctAngle(M_PI * 2.0 - getStartParam());
    }
    else
    {
        return getEndParam();
    }
}

void DmEllipse::setEndParam(double a2)
{
    data.setEndParam(a2);
}

double DmEllipse::getParaNormal(double a)
{
    if (isClockwise())
    {
        return Math2d::correctAngle(M_PI * 2.0 - a);
    }
    else
    {
        return a;
    }
}

double DmEllipse::getStartAngle() const
{
    double angle = paramToAngle(getStartParam());
    return angle;
}

void DmEllipse::setStartAngle(double startAngle)
{
    double param = angleToParam(startAngle);
    setStartParam(param);
}

double DmEllipse::getEndAngle() const
{
    double angle = paramToAngle(getEndParam());
    return angle;
}

void DmEllipse::setEndAngle(double endAngle)
{
    double param = angleToParam(endAngle);
    setEndParam(param);
}

std::optional<GePoint3d> DmEllipse::getCenter() const
{
    return data.center();
}

void DmEllipse::setCenter(const GePoint3d& c)
{
    data.setCenter(c);
}

GeVector3d DmEllipse::getMajorP() const
{
    return data.majorVector();
}

void DmEllipse::setMajorP(const GeVector3d& p)
{
    data.setMajorVector(p);
}

double DmEllipse::getRatio() const
{
    return data.ratio();
}

void DmEllipse::setRatio(double r)
{
    data.setRatio(r);
}

bool DmEllipse::isClosed() const
{
    return data.isClosed();
}

void DmEllipse::setClosed(bool closed)
{
    data.setClosed(closed);
}

double DmEllipse::getAngleLength() const
{
    double ret = Math2d::correctAngle(data.endParam() - data.startParam());
    if (ret < DM_TOLERANCE_ANGLE)
    {
        ret = 2. * M_PI;
    }
    return ret;
}

double DmEllipse::getMajorRadius() const
{
    return data.majorVector().length2d();
}

GePoint3d DmEllipse::getMajorPoint() const
{
    return data.center() + data.majorVector();
}

GePoint3d DmEllipse::getMinorPoint() const
{
    const GeVector3d m = data.majorVector();
    return data.center() + GeVector3d(-m.y, m.x, 0.0) * data.ratio();
}

double DmEllipse::getMinorRadius() const
{
    return data.majorVector().length2d() * data.ratio();
}

std::vector<double> DmEllipse::calculateVertexs(const GePoint3d& center, const double radius)
{
    std::vector<double> vertexs;
    double mAngle = getAngle();
    double start = 0.;  //此参数代表绘制时，按逆时针方向的起始角度
    double end = 0.;    //此参数代表绘制时，按逆时针方向的终止角度

    if (isClosed())
    {
        start = 0.0;
        end = M_PI * 2;
    }
    // 顺时针
    else if (isClockwise())
    {
        start = Math2d::correctAngle(M_PI * 2.0 - getEndParam());
        end = Math2d::correctAngle(M_PI * 2.0 - getStartParam());
    }
    // 逆时针
    else
    {
        start = getStartParam();
        end = getEndParam();
    }

    float delta = std::abs(end < start ? (end - start + DM_PI * 2) : (end - start));
    float EA = 0;
    float tx = 0.0f, ty = 0.0f, TX = 0.0f, TY = 0.0f;

    for (int i = 0; i <= DM_CURVE_VERTEXS; i++)
    {
        EA = (((float)i) / DM_CURVE_VERTEXS) * delta + start;

        tx = radius * cos(EA); // parametric equation
        ty = getRatio() * radius * sin(EA);

        TX = (tx * cos(mAngle) - ty * sin(mAngle)) + center.x; // first rotate then shift origin
        TY = (tx * sin(mAngle) + ty * cos(mAngle)) + center.y;

        vertexs.emplace_back(TX);
        vertexs.emplace_back(TY);
    }
    return vertexs;
}

void DmEllipse::getPoints(std::vector<GePoint3d>& pts, bool reverse /*= false*/)
{
    // 计算分段数
    double a = getEndParam() - getStartParam();
    a = Math2d::correctAngle(a);
    constexpr double kDefaultDelta = 6.0;
    double delta = kDefaultDelta;
    double count = Math2d::rad2deg(a) / delta;    //一圆周60份
    count = std::round(count);
    count = std::max(count, 2.0);
    delta = a / count;

    // 计算点
    int iCount = (int)count;
    GePoint3d startPt = getStartpoint().value_or(data.center());
    GePoint3d center = data.center();
    GeVector3d major = getMajorP();
    double majorLen = major.length2d();
    double majorAng = std::atan2(major.y, major.x);
    double ratio = getRatio();
    int startIdx = (int)pts.size();
    pts.emplace_back(startPt);
    double startPara = getStartParam();
    for (int i = 1; i <= iCount; i++)
    {
        double ang = startPara + delta * i;
        ang = getParaNormal(ang); // 翻正之后的参数
        double tx = majorLen * std::cos(ang); // parametric equation
        double ty = ratio * majorLen * std::sin(ang);
        GePoint3d p = center + GeVector3d(tx, ty, 0.0).rotateBy(majorAng); // first rotate then shift origin
        pts.emplace_back(p);
    }
    if (reverse)
    {
        std::reverse(pts.begin() + startIdx, pts.end());
    }
}

void DmEllipse::filerOut(IDmFiler& filer) const
{
    DmCurve::filerOut(filer);
    filer.writePoint3d(data.center());
    filer.writeVector3d(data.majorVector());
    filer.writeDouble(data.ratio());
    filer.writeBool(data.isClosed());
    filer.writeDouble(data.startParam());
    filer.writeDouble(data.endParam());
    filer.writeVector3d(data.normal());
    filer.writeDouble(data.elevation());
}

void DmEllipse::filerIn(IDmFiler& filer)
{
    DmCurve::filerIn(filer);
    data.setCenter(filer.readPoint3d());
    data.setMajorVector(filer.readVector3d());
    data.setRatio(filer.readDouble());
    data.setClosed(filer.readBool());
    data.setStartParam(filer.readDouble());
    data.setEndParam(filer.readDouble());
    data.setNormal(filer.readVector3d());
    data.setElevation(filer.readDouble());
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmEllipse::postLoadFinalize()
{
    calculateBorders();
}

void DmEllipse::worldDraw(IGiWorldDraw& wd) const
{
    if (isClosed())
    {
        wd.geometry().ellipseArc(data.center(), getMajorP(), getRatio(), 0.0, 2.0 * M_PI);
        return;
    }
    // 按"翻正"后的参数从起点逆时针画到终点
    const double start = getStartParamNormal();
    double end = getEndParamNormal();
    if (end - start <= 0.0)
    {
        end += 2.0 * M_PI;
    }
    wd.geometry().ellipseArc(data.center(), getMajorP(), getRatio(), start, end);
}

bool DmEllipse::canSplit() const
{
    return true;
}

bool DmEllipse::canSplitAtPoint() const
{
    return !isClosed();
}

bool DmEllipse::splitAt(const GePoint3d& cutCoord,
                        std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    if (!validateSplitAtPoint(cutCoord))
    {
        return false;
    }

    const GePoint3d cPt = data.center();
    const double cutAngle = geNormalizeAngle(std::atan2(cutCoord.y - cPt.y, cutCoord.x - cPt.x));
    const double cutParam = getParam(cutAngle);
    auto seg1 = std::make_unique<DmEllipse>(
        nullptr,
        EllipseData(cPt, getMajorP(), getNormal(), getRatio(), false, getStartParam(), cutParam));
    auto seg2 = std::make_unique<DmEllipse>(
        nullptr,
        EllipseData(cPt, getMajorP(), getNormal(), getRatio(), false, cutParam, getEndParam()));
    seg1->calculateBorders();
    seg2->calculateBorders();
    applySplitSegmentAttributes(*seg1);
    applySplitSegmentAttributes(*seg2);
    outSegments.push_back(std::move(seg1));
    outSegments.push_back(std::move(seg2));
    return true;
}

bool DmEllipse::splitBetween(const GePoint3d& firstCoord,
                             const GePoint3d& secondCoord,
                             std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    if (!isClosed())
    {
        return DmCurve::splitBetween(firstCoord, secondCoord, outSegments);
    }

    outSegments.clear();
    if (!validateSplitBetweenPoints(firstCoord, secondCoord))
    {
        return false;
    }

    const GePoint3d cPt = data.center();
    const double param1 = getParam(geNormalizeAngle(std::atan2(firstCoord.y - cPt.y, firstCoord.x - cPt.x)));
    const double param2 = getParam(geNormalizeAngle(std::atan2(secondCoord.y - cPt.y, secondCoord.x - cPt.x)));
    auto seg1 = std::make_unique<DmEllipse>(
        nullptr,
        EllipseData(cPt, getMajorP(), getNormal(), getRatio(), false, param1, param2));
    auto seg2 = std::make_unique<DmEllipse>(
        nullptr,
        EllipseData(cPt, getMajorP(), getNormal(), getRatio(), false, param2, param1));
    seg1->calculateBorders();
    seg2->calculateBorders();
    applySplitSegmentAttributes(*seg1);
    applySplitSegmentAttributes(*seg2);
    outSegments.push_back(std::move(seg1));
    outSegments.push_back(std::move(seg2));
    return true;
}

bool DmEllipse::copyGeometryFrom(const DmEntity& other)
{
    if (other.getEntityType() != DM::EntityEllipse)
    {
        return false;
    }
    setData(static_cast<const DmEllipse&>(other).getData());
    // DmEllipse 未覆写 update()，须显式重算包围盒
    calculateBorders();
    update();
    return true;
}
