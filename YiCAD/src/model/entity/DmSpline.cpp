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


/// @file DmSpline.cpp
/// @brief DmSpline B样条曲线实体类的实现，包括求值、求交、拟合、最近点等

#include "DmSpline.h"

#include<iostream>
#include<cmath>
#include<numeric>

#include "DmLine.h"
#include "DmCircle.h"
#include "DmArc.h"
#include "DmEllipse.h"
#include "GiNurbs.h"
#include "IGiGeometry.h"
#include "Information.h"
#include "Quadratic.h"

#include "Debug.h"
#include "DmDocument.h"
#include "Math2d.h"
#include "ConvexHull.h"
#include "DmMemento.h"
#include "IDmFiler.h"
#include <cassert>
#include <Eigen/Dense>

// 迭代容差取为DM_TOLERANCE，与DmEntity::isPointOnEntity()默认容差一致，获取最近点才正常
constexpr double TOL = DM_TOLERANCE;
constexpr int MAX_ITERATIONS = 20;

using DmLinePtr = std::shared_ptr<DmLine>;
using namespace Eigen;

TYPESYSTEM_SOURCE(DmSpline, DmCurve, 0);

namespace
{
struct DmSplineMemento final : IDmMemento
{
	DmEntityBaseState base;
	SplineData data;

	DmSplineMemento(DmEntityBaseState b, SplineData d)
		: base(std::move(b))
		, data(std::move(d))
	{
	}

	std::size_t memoryBytes() const override
	{
		return sizeof(*this)
			+ static_cast<std::size_t>(data.getControlPointsSize()) * sizeof(GePoint3d)
			+ static_cast<std::size_t>(data.getKnotsSize()) * sizeof(double)
			+ static_cast<std::size_t>(data.getFitPointsSize()) * sizeof(GePoint3d);
	}
};
}  // namespace

std::unique_ptr<IDmMemento> DmSpline::captureMemento() const
{
	return std::make_unique<DmSplineMemento>(captureEntityBase(), data);
}

void DmSpline::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmSplineMemento*>(&memento);
	assert(m != nullptr);
	if (!m)
	{
		return;
	}
	swapEntityBase(m->base);
	std::swap(data, m->data);
	update();
}

DmSpline::DmSpline(DmEntity* parent)
	: DmCurve(parent)
{
}

DmSpline::DmSpline(DmEntity* parent, const SplineData& d)
	: DmCurve(parent)
	, data(d)
{
	calculateBorders();
}

DmSpline::~DmSpline() = default;

DmEntity* DmSpline::clone() const
{
	DmSpline* l = new DmSpline(*this);
	l->resetId();
	l->update();
	return l;
}

DM::EntityType DmSpline::getEntityType() const
{
	return DM::EntitySpline;
}

SplineData DmSpline::getData() const
{
	return data;
}

void DmSpline::setData(const SplineData& d)
{
    data = d;
}

void DmSpline::calculateBorders()
{
	m_bounds.reset();
	for (const GePoint3d& pt : m_sampledPoints)
	{
		m_bounds.addPoint(pt);
	}
}

GeVectorSolutions DmSpline::getIntersection(const DmEntity* e1, const DmEntity* e2)
{
	GeVectorSolutions ret;
	if (e1->getEntityType() != DM::EntitySpline && e2->getEntityType() != DM::EntitySpline)
		return ret;

	if (e1->getEntityType() == DM::EntitySpline && e2->getEntityType() == DM::EntitySpline)
	{
		ret = getIntersectionSplineSpline(static_cast<const DmSpline*>(e1), static_cast<const DmSpline*>(e2));
	}
	else if (e1->getEntityType() == DM::EntitySpline)
	{
		ret = getIntersectionSplineOther(static_cast<const DmSpline*>(e1), e2);
	}
	else if (e2->getEntityType() == DM::EntitySpline)
	{
		ret = getIntersectionSplineOther(static_cast<const DmSpline*>(e2), e1);
	}

	return ret;
}

GeVectorSolutions DmSpline::getIntersectionSplineOther(const DmSpline* spline1, const DmEntity* e2)
{
    if (e2->getEntityType() == DM::EntityLine)
    {
        return getIntersectionSplineLine(spline1, static_cast<const DmLine*>(e2));
    }
    else if (e2->getEntityType() == DM::EntityCircle)
    {
        return getIntersectionSplineCircle(spline1, static_cast<const DmCircle*>(e2));
    }
    else if (e2->getEntityType() == DM::EntityArc)
    {
        return getIntersectionSplineArc(spline1, static_cast<const DmArc*>(e2), false); //不限制在圆弧上
    }
    else if (e2->getEntityType() == DM::EntityEllipse)
    {
        return getIntersectionSplineEllipse(spline1, static_cast<const DmEllipse*>(e2), false); //不限制在椭圆弧上
    }

    return GeVectorSolutions();
}

GeVectorSolutions DmSpline::getIntersectionSplineSpline(const DmSpline* spline1, const DmSpline* spline2)
{
    if (spline1 == spline2)
    {
        return getIntersectionSplineSpline_selfIntersection(spline1);
    }
    return getIntersectionSplineSpline_intersectionOther(spline1, spline2);
}

GeVectorSolutions DmSpline::getIntersectionSplineSpline_selfIntersection(const DmSpline* spline1)
{
    GeVectorSolutions res;
    if (spline1->getDegree() == 1)
    {
        std::vector<DmLinePtr> lines = getLinesOfSplineDegree1(spline1);
        const int size = static_cast<int>(lines.size());
        for (int i = 0; i < size - 2; i++)
        {
            auto l1 = lines.at(i);
            for (int j = i + 2; j < size; j++)
            {
                auto l2 = lines.at(j);
                res.push_back(Information::getIntersectionLineLine(l1.get(), l2.get()));
            }
        }
        return res;
    }

    auto sections = spline1->getSectionsByCloseControlPoints();
    const int size = static_cast<int>(sections.size());
    for (int i = 0; i < size - 1; i++)
    {
        const auto& sec1 = sections.at(i);
        const std::optional<GePoint3d> t1Pt = spline1->evaluate(sec1.first);
        const std::optional<GePoint3d> t2Pt = spline1->evaluate(sec1.second);
        for (int j = i + 1; j < size; j++)
        {
            const auto& sec2 = sections.at(j);
            const GeVectorSolutions tempRes = getIntersectionSplineSpline_bySection(spline1, sec1.first, sec1.second, spline1, sec2.first, sec2.second);
            GeVectorSolutions tempRes_NoT1T2;
            for (const GePoint3d& v : tempRes)
            {
                if (j == i + 1 || (j == size - 1 && i == 0 && spline1->isClosed()))
                {
                    if ((!t1Pt || v.distanceTo(*t1Pt) > TOL) && (!t2Pt || v.distanceTo(*t2Pt) > TOL))
                    {
                        tempRes_NoT1T2.push_back(v);
                    }
                }
                else
                {
                    tempRes_NoT1T2.push_back(v);
                }
            }
            res.push_back(tempRes_NoT1T2);
        }
    }
    res.distinct();
    return res;
}

GeVectorSolutions DmSpline::getIntersectionSplineSpline_intersectionOther(const DmSpline* spline1, const DmSpline* spline2)
{
    GeVectorSolutions res;
    if (spline1 == spline2)
        return res;

    if (spline1->getDegree() == 1)
    {
        std::vector<DmLinePtr> lines = getLinesOfSplineDegree1(spline1);
        for (const auto& l : lines)
        {
            res.push_back(getIntersectionSplineLine(spline2, l.get()));
        }
        res.distinct();
        return res;
    }
    else if (spline2->getDegree() == 1)
    {
        std::vector<DmLinePtr> lines = getLinesOfSplineDegree1(spline2);
        for (const auto& l : lines)
        {
            res.push_back(getIntersectionSplineLine(spline1, l.get()));
        }
        return res;
    }

    auto sections1 = spline1->getSectionsByCloseControlPoints();
    auto sections2 = spline2->getSectionsByCloseControlPoints();
    for (const auto& sec1 : sections1)
    {
        for (const auto& sec2 : sections2)
        {
            res.push_back(getIntersectionSplineSpline_bySection(spline1, sec1.first, sec1.second, spline2, sec2.first, sec2.second));
        }
    }
    res.distinct();
    return res;
}

GeVectorSolutions DmSpline::getIntersectionSplineSpline_bySection(const DmSpline* spline1, double t11, double t12, const DmSpline* spline2, double t21, double t22)
{
    const double midT1 = (t11 + t12) / 2.0;
    const std::vector<GePoint3d> relativeControlPts1 = spline1->getControlPoints(midT1);
    ConvexHull controlPtsHull1(relativeControlPts1);
    const double midT2 = (t21 + t22) / 2.0;
    const std::vector<GePoint3d> relativeControlPts2 = spline2->getControlPoints(midT2);
    ConvexHull controlPtsHull2(relativeControlPts2);
    if (!controlPtsHull1.intersects(controlPtsHull2))
        return GeVectorSolutions();

    const double maxStep1 = std::abs(t12 - t11) / 3.0;
    const double maxStep2 = std::abs(t22 - t21) / 3.0;
    auto v1 = newtonRaphsonBSplineSpline(spline1, t11, maxStep1, spline2, t21, maxStep2);
    auto v2 = newtonRaphsonBSplineSpline(spline1, t12, maxStep1, spline2, t21, maxStep2);
    auto v3 = newtonRaphsonBSplineSpline(spline1, t11, maxStep1, spline2, t22, maxStep2);
    auto v4 = newtonRaphsonBSplineSpline(spline1, t12, maxStep1, spline2, t22, maxStep2);
    GeVectorSolutions res;
    for (const auto& v : {v1, v2, v3, v4})
    {
        const std::optional<GePoint3d> pt = std::get<0>(v);
        const double t1 = std::get<1>(v);
        const double t2 = std::get<2>(v);
        if (pt && (t1 >= t11 && t1 <= t12) && (t2 >= t21 && t2 <= t22))
        {
            res.push_back(*pt);
        }
    }
    return res;
}

GeVectorSolutions DmSpline::getIntersectionSplineLine(const DmSpline* spline1, const DmLine* line)
{
    GeVectorSolutions res;
    if (!isCrossBoundingBox(spline1, line->getMin(), line->getMax()))
        return res;

    if (spline1->getDegree() == 1)
    {
        return getIntersectionSplineEntity_ForDegree1(spline1, line);
    }

    std::vector<double> approxTs;
    const auto sections_less180 = spline1->getSections();
    const GeVector3d lineDir = GeVector3d::polar(1.0, line->getDirection1());
    const GePoint3d startPt = line->getStartpoint().value_or(GePoint3d::kOrigin);
    ConvexHull boxHull(line->getMin(), line->getMax());
    for (const auto& s : sections_less180)
    {
        const double t_1 = s.first;
        const double t_2 = s.second;
        const double tempT = (t_1 + t_2) / 2.0;
        const std::vector<GePoint3d> relativeControlPts = spline1->getControlPoints(tempT);
        ConvexHull controlPtsHull(relativeControlPts);
        if (!controlPtsHull.intersects(boxHull))
            continue;

        double splitT = 0.0;
        std::vector<std::pair<double, double>> sections;
        if (getSplineTForLine(spline1, lineDir, t_1, t_2, splitT))
        {
            sections.emplace_back(t_1, splitT);
            sections.emplace_back(splitT, t_2);
        }
        else
        {
            sections.emplace_back(t_1, t_2);
        }
        for (const auto& sec : sections)
        {
            const std::optional<GePoint3d> p1 = spline1->evaluate(sec.first);
            const std::optional<GePoint3d> p2 = spline1->evaluate(sec.second);
            if (!p1 || !p2)
                continue;
            const GeVector3d dir1 = (*p1 - startPt).normalized();
            const GeVector3d dir2 = (*p2 - startPt).normalized();
            const GeVector3d crossP1 = dir1.cross(lineDir);
            const GeVector3d crossP2 = lineDir.cross(dir2);
            if (crossP1.z * crossP2.z >= 0.0)
            {
                approxTs.emplace_back((sec.first + sec.second) / 2.0);
            }
        }
    }

    for (double t : approxTs)
    {
        if (const std::optional<GePoint3d> pt = newtonRaphsonBSplineLine(spline1, startPt, lineDir, t))
        {
            res.push_back(*pt);
        }
    }
    res.distinct();
    return res;
}

GeVectorSolutions DmSpline::getIntersectionSplineEntity_ForDegree1(const DmSpline* spline1, const DmEntity* e)
{
    GeVectorSolutions res;
    if (spline1->getDegree() != 1)
        return res;

    std::vector<DmLinePtr> lines = getLinesOfSplineDegree1(spline1);
    const auto* curve = yicad_dynamic_cast<const DmCurve>(e);
    if (!curve)
        return res;
    const auto qf2 = curve->getQuadratic();
    for (const auto& l : lines)
    {
        const auto qf1 = l->getQuadratic();
        res.push_back(Quadratic::getIntersection(qf1, qf2));
    }
    res.distinct();
    return res;
}

GeVectorSolutions DmSpline::getIntersectionSplineCircle(const DmSpline* spline1, const DmCircle* circle)
{
    GeVectorSolutions res;
    if (!isCrossBoundingBox(spline1, circle->getMin(), circle->getMax()))
        return res;

    if (spline1->getDegree() == 1)
    {
        return getIntersectionSplineEntity_ForDegree1(spline1, circle);
    }

    std::vector<double> approxTs;
    const auto sections_less180 = spline1->getSections();
    ConvexHull boxHull(circle->getMin(), circle->getMax());
    const GePoint3d center = circle->getCenter().value_or(GePoint3d::kOrigin);
    const double radius = circle->getRadius();
    for (const auto& s : sections_less180)
    {
        const double t_1 = s.first;
        const double t_2 = s.second;
        const double tempT = (t_1 + t_2) / 2.0;
        const std::vector<GePoint3d> relativeControlPts = spline1->getControlPoints(tempT);
        ConvexHull controlPtsHull(relativeControlPts);
        if (!controlPtsHull.intersects(boxHull))
            continue;

        const std::optional<GePoint3d> t1Pt = spline1->evaluate(t_1);
        const std::optional<GePoint3d> t2Pt = spline1->evaluate(t_2);
        if (!t1Pt || !t2Pt)
            continue;
        const bool isT1Inside = t1Pt->distanceTo(center) <= radius;
        const bool isT2Inside = t2Pt->distanceTo(center) <= radius;
        const bool isT1T2SameSide = (isT1Inside == isT2Inside);
        std::vector<std::pair<double, double>> splitSections;
        if (isT1T2SameSide)
        {
            double tanT = 0.0;
            if (getTangentTOfPoint(spline1, center, t_1, t_2, tanT))
            {
                const std::optional<GePoint3d> tanPt = spline1->evaluate(tanT);
                if (!tanPt)
                    continue;
                const double distToCenter = tanPt->distanceTo(center);
                if (distToCenter < TOL)
                {
                    if (isT1Inside)
                        continue;
                    splitSections.emplace_back(t_1, tanT);
                    splitSections.emplace_back(tanT, t_2);
                }
                else
                {
                    const bool isTanPtInside = distToCenter < radius;
                    if (isTanPtInside != isT1Inside)
                    {
                        splitSections.emplace_back(t_1, tanT);
                        splitSections.emplace_back(tanT, t_2);
                    }
                }
            }
        }
        else
        {
            splitSections.emplace_back(t_1, t_2);
        }

        for (const auto& splitSec : splitSections)
        {
            approxTs.emplace_back((splitSec.first + splitSec.second) / 2.0);
        }
    }

    for (double t : approxTs)
    {
        if (const std::optional<GePoint3d> pt = newtonRaphsonBSplineCircle(spline1, center, radius, t))
        {
            res.push_back(*pt);
        }
    }
    res.distinct();
    return res;
}

GeVectorSolutions DmSpline::getIntersectionSplineArc(const DmSpline* spline1, const DmArc* arc, bool onArc /*= true*/)
{
    const GePoint3d center = arc->getCenter().value_or(GePoint3d::kOrigin);
    const double r = arc->getRadius();
    DmCircle circle(nullptr, CircleData(center, r));
    GeVectorSolutions res = getIntersectionSplineCircle(spline1, &circle);

    if (onArc)
    {
        GeVectorSolutions arcRes;
        for (const GePoint3d& pt : res)
        {
            if (arc->isPointOnEntity(pt))
            {
                arcRes.push_back(pt);
            }
        }
        return arcRes;
    }
    return res;
}

GeVectorSolutions DmSpline::getIntersectionSplineEllipse(const DmSpline* spline1, const DmEllipse* ellipse, bool onEllipse /*= true*/)
{
    if (ellipse->isClosed())
    {
        return getIntersectionSplineEllipse_Closed(spline1, ellipse);
    }
    DmEllipse ellipse_closed(nullptr, ellipse->getData());
    ellipse_closed.setStartAngle(0);
    ellipse_closed.setEndAngle(M_PI * 2);
    ellipse_closed.setClosed(true);
    GeVectorSolutions res = getIntersectionSplineEllipse_Closed(spline1, &ellipse_closed);

    if (onEllipse)
    {
        GeVectorSolutions ellipseRes;
        for (const GePoint3d& pt : res)
        {
            if (ellipse->isPointOnEntity(pt))
            {
                ellipseRes.push_back(pt);
            }
        }
        return ellipseRes;
    }
    return res;
}

GeVectorSolutions DmSpline::getIntersectionSplineEllipse_Closed(const DmSpline* spline1, const DmEllipse* ellipse)
{
    GeVectorSolutions res;
    if (!isCrossBoundingBox(spline1, ellipse->getMin(), ellipse->getMax()))
        return res;

    if (spline1->getDegree() == 1)
    {
        return getIntersectionSplineEntity_ForDegree1(spline1, ellipse);
    }

    std::vector<double> approxTs;
    const auto sections_less180 = spline1->getSections();
    ConvexHull boxHull(ellipse->getMin(), ellipse->getMax());
    const GePoint3d center = ellipse->getCenter().value_or(GePoint3d::kOrigin);
    for (const auto& s : sections_less180)
    {
        const double t_1 = s.first;
        const double t_2 = s.second;
        const double tempT = (t_1 + t_2) / 2.0;
        const std::vector<GePoint3d> relativeControlPts = spline1->getControlPoints(tempT);
        ConvexHull controlPtsHull(relativeControlPts);
        if (!controlPtsHull.intersects(boxHull))
            continue;

        const std::optional<GePoint3d> t1Pt = spline1->evaluate(t_1);
        const std::optional<GePoint3d> t2Pt = spline1->evaluate(t_2);
        if (!t1Pt || !t2Pt)
            continue;
        const bool isT1Inside = ellipse->isPointInside(*t1Pt);
        const bool isT2Inside = ellipse->isPointInside(*t2Pt);
        const bool isT1T2SameSide = (isT1Inside == isT2Inside);
        std::vector<std::pair<double, double>> splitSections;
        if (isT1T2SameSide)
        {
            double tanT = 0.0;
            if (getTangentTOfPoint(spline1, center, t_1, t_2, tanT))
            {
                const std::optional<GePoint3d> tanPt = spline1->evaluate(tanT);
                if (!tanPt)
                    continue;
                if (tanPt->distanceTo(center) < TOL)
                {
                    if (isT1Inside)
                        continue;
                    splitSections.emplace_back(t_1, tanT);
                    splitSections.emplace_back(tanT, t_2);
                }
                else
                {
                    const bool isTanPtInside = ellipse->isPointInside(*tanPt);
                    if (isTanPtInside != isT1Inside)
                    {
                        splitSections.emplace_back(t_1, tanT);
                        splitSections.emplace_back(tanT, t_2);
                    }
                }
            }
        }
        else
        {
            splitSections.emplace_back(t_1, t_2);
        }

        for (const auto& splitSec : splitSections)
        {
            approxTs.emplace_back((splitSec.first + splitSec.second) / 2.0);
        }
    }

    for (double t : approxTs)
    {
        if (const std::optional<GePoint3d> pt = newtonRaphsonBSplineEllipse(spline1, ellipse, t))
        {
            res.push_back(*pt);
        }
    }
    res.distinct();
    return res;
}

bool DmSpline::getSplineTForLine(const DmSpline* spline1, const GeVector3d& lineDir, double t1, double t2, double& foundT)
{
    const std::optional<GeVector3d> d1 = spline1->derivative(t1);
    const std::optional<GeVector3d> d2 = spline1->derivative(t2);
    if (!d1 || !d2)
        return false;
    const GeVector3d dir1 = d1->normalized();
    const GeVector3d dir2 = d2->normalized();
    const GeVector3d crossP1 = dir1.cross(lineDir);
    const GeVector3d crossP2 = lineDir.cross(dir2);
    const double res = crossP1.z * crossP2.z;
    if (std::abs(res) < TOL)
    {
        foundT = (t1 + t2) / 2.0;
        return true;
    }
    else if (res > 0)
    {
        const double midT = (t1 + t2) / 2.0;
        if (getSplineTForLine(spline1, lineDir, t1, midT, foundT))
            return true;
        return getSplineTForLine(spline1, lineDir, midT, t2, foundT);
    }
    return false;
}

bool DmSpline::getSplineTForLimitAngles(const DmSpline* spline, bool isClockwise, const GeVector3d& boundryDir1, const GeVector3d& boundryDir2, double t1, double t2, double& midT)
{
    const double t = (t1 + t2) / 2.0;
    const std::optional<GeVector3d> d = spline->derivative(t);
    if (!d)
        return false;
    const GeVector3d dir = d->normalized();
    double angleToBoundary1 = Math2d::correctAngle(dir.angle2d() - boundryDir1.angle2d());
    if (isClockwise)
    {
        angleToBoundary1 = M_PI * 2 - angleToBoundary1;
    }
    double angleToBoundary2 = Math2d::correctAngle(boundryDir2.angle2d() - dir.angle2d());
    if (isClockwise)
    {
        angleToBoundary2 = M_PI * 2 - angleToBoundary2;
    }

    if (angleToBoundary1 < M_PI && angleToBoundary2 < M_PI)
    {
        midT = t;
        return true;
    }
    else if (std::abs(t2 - t1) < TOL)
    {
        return false;
    }
    else if (angleToBoundary1 >= M_PI)
    {
        return getSplineTForLimitAngles(spline, isClockwise, boundryDir1, boundryDir2, t1, t, midT);
    }
    else
    {
        return getSplineTForLimitAngles(spline, isClockwise, boundryDir1, boundryDir2, t, t2, midT);
    }
}

std::optional<GePoint3d> DmSpline::newtonRaphsonBSplineLine(const DmSpline* bspline, const GePoint3d& linePoint, const GeVector3d& lineDirection, double initialT)
{
    const GeVector3d normal = GeVector3d(lineDirection.y, -lineDirection.x, 0.0).normalized();
    double t = initialT;
    for (int iter = 0; iter < MAX_ITERATIONS; iter++)
    {
        const std::optional<GePoint3d> point = bspline->evaluate(t);
        const std::optional<GeVector3d> deriv = bspline->derivative(t);
        if (!point || !deriv)
            break;

        const double f = (*point - linePoint).dot(normal);
        const double df = deriv->dot(normal);
        if (std::abs(df) < TOL)
            break;
        const double delta = -f / df;
        t = bspline->getValidT(t + delta);
        if (std::abs(delta) < TOL)
            return bspline->evaluate(t);
    }
    return std::nullopt;
}

std::optional<GePoint3d> DmSpline::newtonRaphsonBSplineCircle(const DmSpline* bspline, const GePoint3d& circleCenter, double radius, double initialT)
{
    double t = initialT;
    for (int iter = 0; iter < MAX_ITERATIONS; iter++)
    {
        const std::optional<GePoint3d> point = bspline->evaluate(t);
        const std::optional<GeVector3d> deriv = bspline->derivative(t);
        if (!point || !deriv)
            break;
        const GeVector3d vec = *point - circleCenter;
        const double dist = vec.length();
        const double f = dist - radius;
        if (std::abs(f) < TOL)
            return point;
        if (dist <= 0.0)
            break;
        const double df = vec.dot(*deriv) / dist;
        if (std::abs(df) < TOL)
            break;
        const double delta = -f / df;
        t = bspline->getValidT(t + delta);
        if (std::abs(delta) < TOL)
            return bspline->evaluate(t);
    }
    return std::nullopt;
}

std::optional<GePoint3d> DmSpline::newtonRaphsonBSplineEllipse(const DmSpline* bspline, const DmEllipse* ellipse, double initialT)
{
    const double a = ellipse->getMajorRadius();
    const double b = ellipse->getMinorRadius();
    const double ang = ellipse->getAngle();
    double t = initialT;
    for (int iter = 0; iter < MAX_ITERATIONS; iter++)
    {
        const std::optional<GePoint3d> point = bspline->evaluate(t);
        const std::optional<GeVector3d> deriv = bspline->derivative(t);
        if (!point || !deriv)
            break;

        const GePoint3d localPt = ellipse->getLocalOfPoint(*point);
        const GeVector3d localDeriv = deriv->rotateBy(-ang, GeVector3d::kZAxis);
        const double x = localPt.x, y = localPt.y;
        const double dx = localDeriv.x, dy = localDeriv.y;
        const double f = (x * x) / (a * a) + (y * y) / (b * b) - 1.0;
        const double df = (2 * x * dx) / (a * a) + (2 * y * dy) / (b * b);
        if (std::abs(df) < TOL)
            break;

        const double delta = -f / df;
        t = bspline->getValidT(t + delta);
        if (std::abs(delta) < TOL && std::abs(f) < TOL)
            return bspline->evaluate(t);
    }
    return std::nullopt;
}

std::tuple<std::optional<GePoint3d>, double, double> DmSpline::newtonRaphsonBSplineSpline(const DmSpline* spline1, double initialT1, double maxStep1, const DmSpline* spline2, double initialT2, double maxStep2)
{
    double t1 = initialT1;
    double t2 = initialT2;
    for (int iter = 0; iter < MAX_ITERATIONS; iter++)
    {
        const std::optional<GePoint3d> point1 = spline1->evaluate(t1);
        const std::optional<GePoint3d> point2 = spline2->evaluate(t2);
        const std::optional<GeVector3d> deriv1 = spline1->derivative(t1);
        const std::optional<GeVector3d> deriv2 = spline2->derivative(t2);
        if (!point1 || !point2 || !deriv1 || !deriv2)
            return {std::nullopt, t1, t2};

        const GeVector3d F = *point1 - *point2;
        const double J[2][2] = {
            {deriv1->x, -deriv2->x},
            {deriv1->y, -deriv2->y}
        };
        const double det = J[0][0] * J[1][1] - J[0][1] * J[1][0];
        if (std::abs(det) < TOL)
            return {std::nullopt, t1, t2};
        const double inv_det = 1.0 / det;
        double delta_t1 = -inv_det * (J[1][1] * F.x - J[0][1] * F.y);
        double delta_t2 = -inv_det * (-J[1][0] * F.x + J[0][0] * F.y);
        if (std::abs(delta_t1) > maxStep1)
            delta_t1 = std::signbit(delta_t1) ? -maxStep1 : maxStep1;
        if (std::abs(delta_t2) > maxStep2)
            delta_t2 = std::signbit(delta_t2) ? -maxStep2 : maxStep2;

        t1 += delta_t1;
        t2 += delta_t2;

        if (std::abs(delta_t1) < TOL && std::abs(delta_t2) < TOL)
            return {spline1->evaluate(t1), t1, t2};
    }
    return {std::nullopt, t1, t2};
}

std::pair<std::optional<GePoint3d>, double> DmSpline::newtonRaphsonBSplinePoint(const DmSpline* bspline, const GePoint3d& pt, double t0, double maxStep)
{
    double t = t0;
    if (bspline->getDegree() <= 1)
        return {std::nullopt, t};

    for (int iter = 0; iter < MAX_ITERATIONS; iter++)
    {
        const std::optional<GePoint3d> point = bspline->evaluate(t);
        const std::optional<GeVector3d> deriv = bspline->derivative(t);
        const std::optional<GeVector3d> sec_deriv = bspline->secondDerivative(t);
        if (!point || !deriv || !sec_deriv)
            break;

        const double dist = point->distanceTo(pt);
        const bool con1 = dist < TOL;
        bool con2 = false;
        const GeVector3d C_minus_P = *point - pt;
        const double fac1 = deriv->dot(C_minus_P);
        const double fac2 = deriv->length() * dist;
        if (fac2 != 0.0)
            con2 = std::abs(fac1 / fac2) < TOL;
        if (con1 || con2)
            return {bspline->evaluate(t), t};

        const double f = deriv->dot(C_minus_P);
        const double deriv_f = sec_deriv->dot(C_minus_P) + deriv->dot(*deriv);
        double delta = -f / deriv_f;
        if (std::abs(delta) > maxStep)
            delta = std::signbit(delta) ? -maxStep : maxStep;
        t = bspline->getValidT(t + delta);
        if (std::abs(delta) < TOL)
            return {bspline->evaluate(t), t};
    }
    return {std::nullopt, t};
}

bool DmSpline::isCrossBoundingBox(const DmSpline* bspline, const GePoint3d& min, const GePoint3d& max)
{
    ConvexHull splineHull(bspline->getControlPoints());
    ConvexHull boxHull(min, max);
    return splineHull.intersects(boxHull);
}

bool DmSpline::getTangentTOfPoint(const DmSpline* bspline, const GePoint3d& pt, double t1, double t2, double& t)
{
    if (bspline->getDegree() <= 1)
        return false;
    const double midT = (t1 + t2) / 2.0;
    const double maxStep = std::abs(t2 - t1) / 3.0;
    const auto findTanItem = newtonRaphsonBSplinePoint(bspline, pt, midT, maxStep);
    if (findTanItem.first)
    {
        const double resultT = findTanItem.second;
        if (t1 <= resultT && resultT <= t2)
        {
            t = resultT;
            return true;
        }
    }
    return false;
}

std::vector<std::shared_ptr<DmLine>> DmSpline::getLinesOfSplineDegree1(const DmSpline* spline1)
{
    std::vector<std::shared_ptr<DmLine>> lines;
    const int k = spline1->getDegree();
    if (k != 1)
        return lines;

    if (spline1->isClosed())
    {
        const int ctrlPtsCount = static_cast<int>(spline1->getNumberOfControlPoints()) - k;
        for (int i = 0; i < ctrlPtsCount; i++)
        {
            const GePoint3d pt1 = spline1->getControlPointAt(i);
            const GePoint3d pt2 = (i == ctrlPtsCount - 1)
                ? spline1->getControlPointAt(0)
                : spline1->getControlPointAt(i + 1);
            lines.emplace_back(std::make_shared<DmLine>(pt1, pt2));
        }
    }
    else
    {
        const int ctrlPtsCount = static_cast<int>(spline1->getNumberOfControlPoints());
        for (int i = 0; i < ctrlPtsCount - 1; i++)
        {
            lines.emplace_back(std::make_shared<DmLine>(spline1->getControlPointAt(i), spline1->getControlPointAt(i + 1)));
        }
    }
    return lines;
}

bool DmSpline::cutForSpline(const GePoint3d& cutCoord, const DmSpline* spline, DmEntity*& cut1, DmEntity*& cut2)
{
    if (!spline || spline->isClosed())
        return false;

    DmSplinePtr tempSpline(static_cast<DmSpline*>(spline->clone()));
    const auto closetItem = tempSpline->getClosetPt(cutCoord);
    if (!std::get<0>(closetItem))
        return false;
    return cutForSpline(tempSpline.get(), std::get<1>(closetItem), cut1, cut2);
}

bool DmSpline::cutForSpline(DmSpline* spline, double t, DmEntity*& cut1, DmEntity*& cut2)
{
    if (spline->isClosed())
        return false;

    const int k = spline->getDegree();
    for (int i = 0; i <= k; i++)
    {
        spline->insertKnot(t);
    }

    const std::vector<double> knots = spline->getKnots();
    const auto controlPoints = spline->getControlPoints();
    int splitIndex = -1;
    for (int i = 0; i < static_cast<int>(knots.size()) - 1; i++)
    {
        if (knots[i] == t && knots[i + 1] > t)
        {
            splitIndex = i;
            break;
        }
    }

    std::vector<GePoint3d> leftControlPoints;
    std::vector<double> leftKnots;
    for (int i = 0; i < splitIndex - k; i++)
        leftControlPoints.push_back(controlPoints[i]);
    for (int i = 0; i <= splitIndex; i++)
        leftKnots.push_back(knots[i]);

    std::vector<GePoint3d> rightControlPoints;
    std::vector<double> rightKnots;
    for (int i = splitIndex - k; i < static_cast<int>(controlPoints.size()); i++)
        rightControlPoints.push_back(controlPoints[i]);
    for (int i = splitIndex - k; i < static_cast<int>(knots.size()); i++)
        rightKnots.push_back(knots[i]);

    SplineData data1(k, false);
    DmSpline* spline1 = new DmSpline(nullptr, data1);
    spline1->setKnots(leftKnots);
    spline1->setControlPts(leftControlPoints);
    cut1 = spline1;
    spline1->update();
    SplineData data2(k, false);
    DmSpline* spline2 = new DmSpline(nullptr, data2);
    spline2->setKnots(rightKnots);
    spline2->setControlPts(rightControlPoints);
    cut2 = spline2;
    spline2->update();
    return true;
}

bool DmSpline::cutForSpline2P_Closed(const DmSpline* spline, const GePoint3d& firstCoord, const GePoint3d& secondCoord, DmEntity*& cut1, DmEntity*& cut2)
{
    if (!spline->isClosed())
        return false;

    std::shared_ptr<DmSpline> tempSpline(static_cast<DmSpline*>(spline->clone()));
    tempSpline->changeCloseToNormal();
    const auto closetItem1 = tempSpline->getClosetPt(firstCoord);
    const auto closetItem2 = tempSpline->getClosetPt(secondCoord);
    if (!std::get<0>(closetItem1) || !std::get<0>(closetItem2))
        return false;
    GePoint3d closePt1 = *std::get<0>(closetItem1);
    GePoint3d closePt2 = *std::get<0>(closetItem2);
    double t1 = std::get<1>(closetItem1);
    double t2 = std::get<1>(closetItem2);
    if (std::abs(t1 - t2) < DM_TOLERANCE)
        return false;
    if (t1 > t2)
    {
        std::swap(t1, t2);
        std::swap(closePt1, closePt2);
    }
    double defT1 = 0.0, defT2 = 0.0;
    tempSpline->getDomainOfDefinition(defT1, defT2);

    if (std::abs(t1 - defT1) < DM_TOLERANCE || std::abs(t1 - defT2) < DM_TOLERANCE)
    {
        DmEntity* ent1 = nullptr;
        DmEntity* ent2 = nullptr;
        if (!cutForSpline(closePt2, tempSpline.get(), ent1, ent2))
            return false;
        cut1 = ent1;
        cut2 = ent2;
        return true;
    }
    else if (std::abs(t2 - defT1) < DM_TOLERANCE || std::abs(t2 - defT2) < DM_TOLERANCE)
    {
        DmEntity* ent1 = nullptr;
        DmEntity* ent2 = nullptr;
        if (!cutForSpline(closePt1, tempSpline.get(), ent1, ent2))
            return false;
        cut1 = ent1;
        cut2 = ent2;
        return true;
    }
    else
    {
        DmEntity* ent1 = nullptr;
        DmEntity* ent2 = nullptr;
        DmEntity* ent3 = nullptr;
        DmEntity* ent4 = nullptr;
        if (!cutForSpline(closePt1, tempSpline.get(), ent1, ent2))
            return false;
        if (!cutForSpline(closePt2, static_cast<DmSpline*>(ent2), ent3, ent4))
        {
            delete ent1;
            delete ent2;
            return false;
        }
        cut1 = ent3;
        DmSpline* combineSpline = nullptr;
        DmSpline::combineTwoSplines(static_cast<DmSpline*>(ent4), static_cast<DmSpline*>(ent1), combineSpline);
        cut2 = combineSpline;
        delete ent1;
        delete ent4;
        delete ent2;
        return true;
    }
}

bool DmSpline::combineTwoSplines(const DmSpline* spline1, const DmSpline* spline2, DmSpline*& resSpline)
{
    const int k1 = spline1->getDegree();
    const int k2 = spline2->getDegree();
    if (k1 != k2)
        return false;
    DmSpline newSpline1(nullptr, spline1->getData());
    DmSpline newSpline2(nullptr, spline2->getData());
    double t11 = 0.0, t12 = 0.0, t21 = 0.0, t22 = 0.0;
    newSpline1.getDomainOfDefinition(t11, t12);
    newSpline2.getDomainOfDefinition(t21, t22);
    const std::optional<GePoint3d> beginPt1 = newSpline1.evaluate(t11);
    const std::optional<GePoint3d> endPt1 = newSpline1.evaluate(t12);
    const std::optional<GePoint3d> beginPt2 = newSpline2.evaluate(t21);
    const std::optional<GePoint3d> endPt2 = newSpline2.evaluate(t22);
    if (!beginPt1 || !endPt1 || !beginPt2 || !endPt2)
        return false;
    if (beginPt1->distanceTo(*beginPt2) < TOL)
    {
        newSpline1.reverse();
    }
    else if (beginPt1->distanceTo(*endPt2) < TOL)
    {
        newSpline1.reverse();
        newSpline2.reverse();
    }
    else if (endPt1->distanceTo(*beginPt2) < TOL)
    {
    }
    else if (endPt1->distanceTo(*endPt2) < TOL)
    {
        newSpline2.reverse();
    }
    else
    {
        return false;
    }

    const double lastKnot1 = newSpline1.getKnotAt(newSpline1.getNumberOfKnots() - 1);
    const double firstKnot2 = newSpline2.getKnotAt(0);
    auto newKnots1 = newSpline1.getKnots();
    auto newKnots2 = newSpline2.getKnots();
    const auto newCtrlPoints1 = newSpline1.getControlPoints();
    const auto newCtrlPoints2 = newSpline2.getControlPoints();
    if (lastKnot1 != firstKnot2)
    {
        const double delta = firstKnot2 - lastKnot1;
        for (double& kt : newKnots2)
            kt -= delta;
        newSpline2.setKnots(newKnots2);
    }

    std::vector<GePoint3d> newCtrlPoints;
    newCtrlPoints.reserve(newCtrlPoints1.size() + newCtrlPoints2.size());
    newCtrlPoints.insert(newCtrlPoints.end(), newCtrlPoints1.begin(), newCtrlPoints1.end());
    newCtrlPoints.insert(newCtrlPoints.end(), newCtrlPoints2.begin(), newCtrlPoints2.end());
    std::vector<double> newKnots;
    newKnots.reserve(newKnots1.size() + newKnots2.size());
    newKnots.insert(newKnots.end(), newKnots1.begin(), newKnots1.end());
    newKnots.insert(newKnots.end(), newKnots2.begin() + k1 + 1, newKnots2.end());
    DmSpline conbineSpline(nullptr, SplineData(k1, false));
    conbineSpline.setKnots(newKnots);
    conbineSpline.setControlPts(newCtrlPoints);
    resSpline = new DmSpline(nullptr, conbineSpline.getData());
    resSpline->update();
    return true;
}

DmSpline* DmSpline::createSplineWithTwoPoints(const GePoint3d& p1, const GePoint3d& p2, int k)
{
    const int n = k + 1;
    const int m = n + k + 1;
    std::vector<GePoint3d> controlPts(static_cast<std::size_t>(n + 1));
    std::vector<double> knots(static_cast<std::size_t>(m + 1), -1.0);
    controlPts.at(0) = p1;
    controlPts.at(n) = p2;
    const GeVector3d stepVec = (p2 - p1) / static_cast<double>(n);
    for (int i = 1; i < n; i++)
    {
        controlPts.at(i) = p1 + stepVec * static_cast<double>(i);
    }

    std::fill(knots.begin(), knots.begin() + k, 0.0);
    int i = 0;
    for (i = 0; i < m + 1 - k * 2; i++)
    {
        knots.at(k + i) = i;
    }
    i--;
    std::fill(knots.begin() + n + 1, knots.end(), i);

    SplineData d(k, false);
    DmSpline* spline = new DmSpline(nullptr, std::move(d));
    spline->setControlPts(controlPts);
    spline->setKnots(knots);
    return spline;
}

bool DmSpline::getFitKnots(bool close, const std::vector<GePoint3d>& fitPoints, std::vector<double>& knots, std::vector<double>& u_waves)
{
    const int fitPointsCount = static_cast<int>(fitPoints.size());
    if (fitPointsCount < 4)
        return false;

    const int n = fitPointsCount - 1;
    knots.clear();
    u_waves.clear();
    constexpr int k = 3;
    if (close)
    {
        u_waves.reserve(n + 1);
        u_waves.emplace_back(0.0);
        GePoint3d lastPt = fitPoints.front();
        double totalDist = 0.0;
        for (auto it = fitPoints.begin() + 1; it != fitPoints.end(); ++it)
        {
            totalDist += it->distanceTo(lastPt);
            u_waves.emplace_back(totalDist);
            lastPt = *it;
        }
        const double u_4 = u_waves.at(1);
        const double u_5 = u_waves.at(2);
        const double u_6 = u_waves.at(3);
        const double u_n_2 = u_waves.at(n - 1);
        const double u_n_1 = u_waves.at(n - 2);
        const double u_n = u_waves.at(n - 3);
        const double u_0 = u_n - totalDist;
        const double u_1 = u_n_1 - totalDist;
        const double u_2 = u_n_2 - totalDist;
        const double u_n_4 = totalDist + u_4;
        const double u_n_5 = totalDist + u_5;
        const double u_n_6 = totalDist + u_6;
        knots.reserve(n + 7);
        knots.emplace_back(u_0);
        knots.emplace_back(u_1);
        knots.emplace_back(u_2);
        knots.insert(knots.end(), u_waves.begin(), u_waves.end());
        knots.emplace_back(u_n_4);
        knots.emplace_back(u_n_5);
        knots.emplace_back(u_n_6);
        const double offset = -u_0;
        for (double& kt : knots)
            kt += offset;
    }
    else
    {
        u_waves.reserve(n + 1);
        u_waves.emplace_back(0.0);
        GePoint3d lastPt = fitPoints.front();
        double totalDist = 0.0;
        for (auto it = fitPoints.begin() + 1; it != fitPoints.end(); ++it)
        {
            totalDist += it->distanceTo(lastPt);
            u_waves.emplace_back(totalDist);
            lastPt = *it;
        }
        knots.reserve(n + 7);
        knots.insert(knots.begin(), k + 1, 0.0);
        for (int j = 1; j <= n - 3; j++)
        {
            double sum = 0.0;
            for (int i = j; i <= j + k - 1; i++)
                sum += u_waves.at(i);
            knots.emplace_back(sum / k);
        }
        knots.insert(knots.end(), k + 1, u_waves.back());
    }
    return true;
}

void DmSpline::setControlPointsKnotsByClose(DmSpline* spline, bool isClosed, const std::vector<GePoint3d>& ctrlPts)
{
    std::vector<GePoint3d> controlPts = ctrlPts;
    const int k = spline->getDegree();
    int n = static_cast<int>(controlPts.size());
    if (isClosed)
    {
        for (int i = 0; i < k; i++)
            controlPts.emplace_back(controlPts.at(i % n));
    }
    spline->setControlPts(controlPts);
    spline->setClosed(isClosed);

    n = static_cast<int>(spline->getNumberOfControlPoints()) - 1;
    std::vector<double> knots;
    if (spline->isClosed())
        getKnotsOfUniform(n, k, knots);
    else
        getKnotsOfQuasiUniform(n, k, knots);
    spline->setKnots(knots);
    spline->update();
}

void DmSpline::getKnotsOfQuasiUniform(int n, int k, std::vector<double>& knots)
{
    knots.clear();
    knots.resize(k, 0.0);
    int count = n-k+2;
    for(int i=0;i<count;i++)
    {
        knots.emplace_back((double)i);
    }
    knots.insert(knots.end(), k, knots.back());
}

void DmSpline::getKnotsOfUniform(int n, int k, std::vector<double>& knots)
{
    knots.clear();
    int m = n + k + 1; //节点个数m+1
    knots.reserve(m+1);
    for(int i=0;i<m+1;i++)
    {
        knots.emplace_back(i);
    }
}

std::vector<DmLine*> DmSpline::test(DmSpline* spline)
{
    std::vector<DmLine*> lines;
    if(spline->isValid())
    {
        int sCount = spline->getSegmentCount();
        double t1, t2;
        spline->getDomainOfDefinition(t1, t2);
        DmColor c1(255,0,0), c2(0,255,0), c3(0,0,255);
        const DmTypedId<DmLineType> continuousId = (spline->getDocument() && spline->getDocument()->getLineTypeTable())
            ? spline->getDocument()->getLineTypeTable()->continuousId()
            : DmTypedId<DmLineType>{};
        std::vector<DmPen> pens{DmPen(c1, DM::Width00, continuousId), DmPen(c2, DM::Width00, continuousId), DmPen(c3, DM::Width00, continuousId)};
        int k = spline->getDegree();
        int c = k + 1;
        double step = (t2-t1)/sCount;
        double t=t1;
        double len = 20;
        for(int i=0;i<sCount;i++)
        {
            DmPen p = pens.at(i%pens.size());
            for(int j=0;j<c;j++)
            {
                double tempT = t+ j*step/c;
                const GePoint3d pt = spline->evaluate(tempT).value_or(GePoint3d::kOrigin);
                const GeVector3d dir = spline->derivative(tempT).value_or(GeVector3d::kXAxis).normalized().rotateBy(Math2d::deg2rad(90.0), GeVector3d::kZAxis);
                const GePoint3d p3 = pt + dir * len;
                const GePoint3d p4 = pt - dir * len;
                auto l2 = new DmLine(nullptr, p3, p4);
                l2->setDocument(spline->getDocument());
                l2->setPen(p);
                lines.emplace_back(l2);
            }
            t+=step;
        }

        double len2 = 5;
        DmPen pen2(DmColor(255,255,0), DM::Width00, continuousId);
        auto sections = spline->getSectionsByCloseControlPoints();
        for (const auto& sec : sections)
        {
            for (double tempT : {sec.first, sec.second})
            {
                const GePoint3d pt = spline->evaluate(tempT).value_or(GePoint3d::kOrigin);
                const GeVector3d dir = spline->derivative(tempT).value_or(GeVector3d::kXAxis).normalized().rotateBy(Math2d::deg2rad(90.0), GeVector3d::kZAxis);
                const GePoint3d p3 = pt + dir * len2;
                const GePoint3d p4 = pt - dir * len2;
                auto l2 = new DmLine(nullptr, p3, p4);
                l2->setDocument(spline->getDocument());
                l2->setPen(pen2);
                lines.emplace_back(l2);
            }
        }
    }
    return lines;
}

void DmSpline::setDegree(size_t deg)
{
	if (deg >= 1 && deg <= 3)
	{
		data.setDegree(deg);
	}
}

int DmSpline::getDegree() const
{
	return data.getDegree();
}

int DmSpline::getNumberOfKnots()
{
	return data.getKnotsSize();
}

double DmSpline::getKnotAt(int i) const
{
    return data.getKnotAt(i);
}

size_t DmSpline::getNumberOfControlPoints() const
{
	return data.getControlPointsSize();
}

std::vector<double> DmSpline::getKnots() const
{
    return data.getKnots();
}

bool DmSpline::isClosed() const
{
	return data.getIsClosed();
}

void DmSpline::setClosed(bool c)
{
	data.setIsClosed(c);
}

void DmSpline::setKnots(const std::vector<double>& knots)
{
    data.setKnots(knots);
}

GeVectorSolutions DmSpline::getRefPoints() const
{
    if (data.getSplineType() == ESplineType::eControlPoints)
    {
        return GeVectorSolutions(data.controlPoints());
    }
    return GeVectorSolutions(data.fitPoints());
}

std::optional<GePoint3d> DmSpline::getNearestRef(const GePoint3d& coord, double* dist /*= nullptr*/) const
{
	return DmEntity::getNearestRef(coord, dist);
}

std::optional<GePoint3d> DmSpline::getNearestPointOnEntity(const GePoint3d& coord, bool /*onEntity*/, double* dist, DmEntity** entity) const
{
    double minDist = DM_MAXDOUBLE;
    const auto closetPtItem = getClosetPt(coord);
    const std::optional<GePoint3d> closetPt = std::get<0>(closetPtItem);
    if (closetPt)
    {
        minDist = closetPt->distanceTo(coord);
    }
    if (entity)
    {
        *entity = const_cast<DmSpline*>(this);
    }
    if (dist)
    {
        *dist = minDist;
    }
    return closetPt;
}

double DmSpline::getDirection1() const
{
    double t1 = 0.0, t2 = 0.0;
    getDomainOfDefinition(t1, t2);
    const std::optional<GeVector3d> d = derivative(t1);
    return d ? Math2d::correctAngle(d->angle2d()) : 0.0;
}

double DmSpline::getDirection2() const
{
    double t1 = 0.0, t2 = 0.0;
    getDomainOfDefinition(t1, t2);
    const std::optional<GeVector3d> d = derivative(t2);
    return d ? Math2d::correctAngle2(Math2d::correctAngle(d->angle2d()) + M_PI) : 0.0;
}

void DmSpline::update()
{
	bumpRevision();
	m_sampledPoints.clear();

	if (!isValid())
	{
		calculateBorders();
		return;
	}

	getPoints(m_sampledPoints);
	calculateBorders();
}

GiNurbs DmSpline::toNurbs() const
{
    GiNurbs curve;
    curve.degree = data.getDegree();
    curve.knots = data.getKnots();
    curve.controlPoints = data.controlPoints();
    curve.closed = data.getIsClosed();
    return curve;
}

void DmSpline::getPoints(std::vector<GePoint3d>& pts, bool reverse /*= false*/)
{
    const int startIdx = static_cast<int>(pts.size());
    toNurbs().sample(pts);
    if (reverse)
    {
        std::reverse(pts.begin() + startIdx, pts.end());
    }
}

void DmSpline::worldDraw(IGiWorldDraw& wd) const
{
    if (!isValid())
    {
        return;
    }
    wd.geometry().nurbs(toNurbs());
}

double DmSpline::basisFunctionValue(double t, int i, int k) const
{
    // 参考《计算几何算法与实现 _ Visual C++版- 孔令德 》 P155
    // 通过de Boor地推定义计算
    double v1, v2, v;
    if(k == 0)
    {
        if(t>= data.getKnotAt(i) && t < data.getKnotAt(i+1))
        {
            return 1.0;
        }
        else
        {
            return 0.0;
        }
    }
    if(k > 0)
    {
        if(t < data.getKnotAt(i) || t > data.getKnotAt(i+k+1))
        {
            return 0.0;
        }
        else
        {
            double c1, c2;
            double d = data.getKnotAt(i+k) - data.getKnotAt(i);
            if(0.0 == d)        //约定0/0
            {
                c1 = 0.0;
            }
            else
            {
                c1 = (t - data.getKnotAt(i)) / d;   //Fi,k-1(t)
            }

            d = data.getKnotAt(i+k+1) - data.getKnotAt(i+1);
            if(0.0 == d)
            {
                c2 = 0.0;
            }
            else
            {
                c2 = (data.getKnotAt(i+k+1) - t) / d;   //Fi+1,k-1(t)
            }
            v1 = c1 * basisFunctionValue(t, i, k-1);
            v2 = c2 * basisFunctionValue(t, i+1, k-1);
            v = v1 + v2;
        }
    }
    return v;
}

double DmSpline::basisDerivative(double t, int i, int k) const
{
    // 参考《非均匀有理B样条  第2版》P42，式2.7
    double N1 = basisFunctionValue(t, i, k-1);
    double N2 = basisFunctionValue(t, i+1, k-1);
    double deno1 = data.getKnotAt(i+k) - data.getKnotAt(i);
    double deno2 = data.getKnotAt(i+k+1) - data.getKnotAt(i+1);
    double a1 = 0.0;
    if(deno1!=0.0)
    {
        a1 = 1.0 / deno1;
    }
    double a2 = 0.0;
    if(deno2!=0.0)
    {
        a2 = 1.0 / deno2;
    }
    double val = (a1*N1 - a2*N2) * (double)k;
    return val;
}

double DmSpline::basisDerivativeQ(double t, int i, int k, int q) const
{
    // 参考《非均匀有理B样条  第2版》P44，式2.9
    if(q==1)
    {
        return basisDerivative(t,i,k);
    }
    else
    {
        double N1 = basisDerivativeQ(t, i, k-1, q-1);
        double N2 = basisDerivativeQ(t, i+1, k-1, q-1);
        double deno1 = data.getKnotAt(i+k) - data.getKnotAt(i);
        double deno2 = data.getKnotAt(i+k+1) - data.getKnotAt(i+1);
        double a1 = 0.0;
        if(deno1!=0.0)
        {
            a1 = 1.0 / deno1;
        }
        double a2 = 0.0;
        if(deno2!=0.0)
        {
            a2 = 1.0 / deno2;
        }
        double val = (a1*N1 - a2*N2) * (double)k;
        return val;
    }
}

std::optional<GeVector3d> DmSpline::derivativeQth(double t, int q) const
{
    double t1 = 0.0, t2 = 0.0;
    getDomainOfDefinition(t1, t2);
    if (t < (t1 - TOL) || t > (t2 + TOL))
        return std::nullopt;
    if (t >= t2 - TOL)
    {
        t -= TOL;
    }

    const int n = static_cast<int>(data.getControlPointsSize()) - 1;
    const int k = data.getDegree();
    GeVector3d res = GeVector3d::zero();
    for (int i = 0; i <= n; i++)
    {
        const GePoint3d pt = data.getControlPointAt(i);
        const double N = basisDerivativeQ(t, i, k, q);
        res += pt.asVector() * N;
    }
    return res;
}

std::optional<GePoint3d> DmSpline::evaluate(double t) const
{
    double tStart = 0.0, tEnd = 0.0;
    getDomainOfDefinition(tStart, tEnd);
    if (t == tEnd && !isClosed())
    {
        return data.getControlPointAt(static_cast<int>(data.getControlPointsSize()) - 1);
    }
    const int k = data.getDegree();
    const int found_i = findSpan(t);
    if (found_i == -1)
        return std::nullopt;

    GeVector3d pt = GeVector3d::zero();
    for (int i = found_i - k; i <= found_i; i++)
    {
        const double v = basisFunctionValue(t, i, k);
        pt += data.getControlPointAt(i).asVector() * v;
    }
    return GePoint3d::fromVector(pt);
}

std::optional<GeVector3d> DmSpline::derivative(double t) const
{
    return derivativeQth(t, 1);
}

std::optional<GeVector3d> DmSpline::secondDerivative(double t) const
{
    return derivativeQth(t, 2);
}

void DmSpline::getDomainOfDefinition(double& t1, double& t2) const
{
    if(!isValid())
        return;
    // 定义域：[t(k), t(n+1))
    int k = data.getDegree();
    int n = data.getControlPointsSize() - 1;
    if(k<n+1)
    {
        t1 = getKnotAt(k);
        t2 = getKnotAt(n+1);
    }
}

int DmSpline::getSegmentCount() const
{
    if(!isValid())
        return 0;
    int k = data.getDegree();
    int n = data.getControlPointsSize() - 1;
    return n-k+1;
}

bool DmSpline::isValid() const
{
    if (data.getDegree() < 1)
    {
        return false;
    }
    if (!data.getIsClosed() && data.getControlPointsSize() < data.getDegree() + 1)
    {
        return false;
    }
    // 闭合的情况会追加k个控制点，这里保证闭合满足绘制条件
    if(data.getIsClosed() && data.getControlPointsSize() - data.getDegree() < data.getDegree() + 1)
    {
        return false;
    }
    if(data.getIsClosed() && data.getControlPointsSize() - data.getDegree() < 3)
    {
        return false;
    }

    // 定义域范围有效
    int k = data.getDegree();
    int n = data.getControlPointsSize() - 1;
    return k<n+1;
}

double DmSpline::getValidT(double t) const
{
    // 参考《非均匀有理B样条  第2版》P165
    double t1, t2;
    getDomainOfDefinition(t1, t2);
    double res;
    if(isClosed())
    {
        if(t<t1)
            res = t2-(t1-t);
        else if(t>t2)
            res = t1+(t-t2);
        else
            res = t;
    }
    else
    {
        if(t<t1)
            res = t1;
        else if(t>t2)
            res = t2;
        else
            res = t;
    }
    return res;
}

std::vector<std::pair<double, double>> DmSpline::getSections() const
{
    std::vector<std::pair<double, double>> sections_less180;
    int segmentCount = getSegmentCount();
    int k = getDegree();
    for(int i=0;i<segmentCount;i++) {
        double t1 = getKnotAt(k + i);
        double t2 = getKnotAt(k + i + 1);
        //再将这个区间分成k段，每一段最多一个凹/凸处（因为仅受k+1个控制点影响，且曲线走向与控制点走向一致，此处是个人猜测，未找到论证）
        double step = (t2 - t1) / k;
        for (int j = 0; j < k; j++) {
            double t11 = t1 + j * step;
            double t12 = t1 + (j + 1) * step;
            double midT = (t11 + t12) / 2.0;
            const std::optional<GeVector3d> da = derivative(t11);
            const std::optional<GeVector3d> dc = derivative(t12);
            const std::optional<GeVector3d> db = derivative(midT);
            if (!da || !dc || !db)
                continue;
            const GeVector3d a = da->normalized();
            const GeVector3d c = dc->normalized();
            const GeVector3d b = db->normalized();
            const GeVector3d result = a.cross(b) + b.cross(c) + c.cross(a);
            const bool isClockwise = result.z < 0.0;
            double angle = Math2d::correctAngle(c.angle2d() - a.angle2d());
            if (isClockwise) {
                angle = M_PI * 2 - angle;
            }
            // 大于180度要分割成小于180度的两个部分。即使分成k个区间，区间还有可能围成一个闭合，需要将这个区间分割（不闭合）来进一步处理
            if (angle > M_PI) {
                double tempMidT;
                bool ret = getSplineTForLimitAngles(this, isClockwise, a, b, t11, t12, tempMidT);
                if(ret)
                {
                    sections_less180.emplace_back(t11, tempMidT);
                    sections_less180.emplace_back(tempMidT, t12);
                }
                else
                {
                    sections_less180.emplace_back(t11, t12);
                }
            }
            else
            {
                sections_less180.emplace_back(t11, t12);
            }
        }
    }
    return sections_less180;
}

std::vector<std::pair<double, double>> DmSpline::getSectionsByCloseControlPoints() const
{
    std::vector<std::pair<double, double>> sections;
    int segmentCount = getSegmentCount();
    int k = getDegree();

    // 1次特殊处理
    if(k==1)
    {
        for(int i=0;i<segmentCount;i++) {
            double t1 = getKnotAt(k + i);
            double t2 = getKnotAt(k + i + 1);
            sections.emplace_back(t1, t2);
        }
        return sections;
    }

    //2次及以上
    for(int i=0;i<segmentCount;i++) {
        double t1 = getKnotAt(k + i);
        double t2 = getKnotAt(k + i + 1);
        double midT = (t1+t2)/2.0;
        // 一个区间关联k+1个控制点，计算距离各控制点最近的点，以此分割区间
        double deltaT = t2 - t1;
        if(deltaT != 0.0)
        {
            auto ctrlPts = getControlPoints(midT);
            int ctrlPtsSize = (int)ctrlPts.size();
            std::vector<double> secTs{t1, t2};  //子区间的t
            double step = deltaT / k;
            double maxStep = std::abs(step)/3.0;
            for(int j=0;j<ctrlPtsSize;j++)
            {
                double t0 = t1+j*step;  //迭代初始值
                auto secRes = newtonRaphsonBSplinePoint(this, ctrlPts.at(j), t0, maxStep);
                if (secRes.first)
                {
                    double t = secRes.second;
                    if(t >=t1 && t <=t2)
                    {
                        if(secTs.end() == std::find(secTs.begin(), secTs.end(), t))
                        {
                            secTs.emplace_back(t);
                        }
                    }
                }
            }
            // 排序并添加子区间
            std::sort(secTs.begin(), secTs.end());
            for(int j =0;j<(int)secTs.size()-1;j++)
            {
                double t_1 = secTs.at(j);
                double t_2 = secTs.at(j+1);
                sections.emplace_back(t_1, t_2);
            }
        }
    }
    return sections;
}

int DmSpline::findSpan(double t) const
{
    // 参考《非均匀有理B样条  第2版》P49
    double t1, t2;
    getDomainOfDefinition(t1, t2);
    if(t<t1 || t>t2) //避免后面的死循环
        return -1;

    int k = data.getDegree();
    int n = data.getControlPointsSize() - 1;
    if(t==data.getKnotAt(n+1)) //特殊情况
    {
        return n;
    }
    int low = k;
    int high = n+1;
    int mid=(low+high)/2;
    //进行二分搜索
    while(t<data.getKnotAt(mid) || t>=data.getKnotAt(mid+1))
    {
        if(t<data.getKnotAt(mid))
        {
            high=mid;
        }
        else
        {
            low=mid;
        }
        mid=(low+high)/2;
    }
    return mid;
}

bool DmSpline::insertKnot(double t)
{
    // 参考《计算几何算法与实现 _ Visual C++版- 孔令德》 P182
    double t1, t2;
    getDomainOfDefinition(t1, t2);
    // 超出定义域的无效节点
    if(t>t2 && t>t1)
        return false;
    if(t<t2 && t<t1)
        return false;

    // deepseek提示词：如何分割b样条曲线？分割后的曲线与原b样条曲线形状一样，但是变成两条，给出c++代码。
    int kCount = getNumberOfKnots();
    int idx = findSpan(t);

    // 参考《计算机辅助几何设计与非均匀有理B样条  修订版》P260，r是原始节点矢量t的重复度。如果插入节点为定义域的边界，多次插入r不变，还是原始值（这是个人想法，因为经测试r变化的化有误）。这里考虑r均为0。
    // 计算t的原始重复度
    int r = 0;
//    for(int i=0;i<kCount;i++)
//    {
//        double knot = data.getKnotAt(i);
//        if(knot == t)
//        {
//            r++;
//        }
//        else if(knot>t)
//        {
//            break;
//        }
//    }

    // 计算插入节点后的控制点
    const int n = static_cast<int>(data.getControlPointsSize()) - 1;
    const int k = data.getDegree();
    std::vector<GePoint3d> newCtrlPts;
    newCtrlPts.reserve(static_cast<std::size_t>(n + 2));
    for (int j = 0; j <= idx - k; j++)
    {
        newCtrlPts.emplace_back(data.getControlPointAt(j));
    }
    for (int j = idx - k + 1; j <= idx - r; j++)
    {
        const double t_j = data.getKnotAt(j);
        const double t_jk = data.getKnotAt(j + k);
        const double fac2 = t_jk - t_j;
        const double alpha_j = (fac2 == 0.0) ? 0.0 : ((t - t_j) / fac2);
        const GePoint3d pCurr = data.getControlPointAt(j);
        const GePoint3d pPrev = data.getControlPointAt(j - 1);
        newCtrlPts.emplace_back(GePoint3d::fromVector(pCurr.asVector() * alpha_j + pPrev.asVector() * (1.0 - alpha_j)));
    }
    for (int j = idx - r + 1; j <= n + 1; j++)
    {
        newCtrlPts.emplace_back(data.getControlPointAt(j - 1));
    }
    data.setControlPoints(newCtrlPts);

    // 插入节点
    std::vector<double> newKnots = data.getKnots();
    newKnots.insert(newKnots.begin() + idx + 1, t);
    data.setKnots(newKnots);
    return true;
}

//bool DmSpline::removeKnot(double t)
//{
//    double t1, t2;
//    getDomainOfDefinition(t1, t2);
//    // 超出定义域的无效节点
//    if(t>t2 && t>t1)
//        return false;
//    if(t<t2 && t<t1)
//        return false;
//
//    int idx = findSpan(t);
//    int kCount = getNumberOfKnots();
//    int n = data.getControlPointsSize() - 1;
//    int k = getDegree();
//    // 检查节点重复度
//    int multiplicity = 0;
//    bool isFirst = true;
//    int minIdx = idx;
//    for (int i = idx - k -1; i>=0 && i < kCount; i++) {
//        if(t == data.getKnotAt(i))
//        {
//            multiplicity++;
//            if(isFirst)
//            {
//                minIdx = i;
//                isFirst = false;
//            }
//        }
//    }
//    if (multiplicity <= 1) {
//        return false;
//    }
//    if (multiplicity > k + 1) {
//        return false;
//    }
//    idx = minIdx;
//
//    // 参考：《非均匀有理B样条  第2版》P134，仅能删除重节点，而且有异常（3控制点2次曲线，插入2个节点，删除一个都不行），仅作参考
//    int r = idx; //待消去的节点下标
//    int p = getDegree();
//    int m=n+p+1;
//    int num = p; //预设消去次数
//    int ord = p+1;
//    //int s = multiplicity - 1; //重复度
//    int s=1;
//    int fout = (2*r-s-p)/2;
//    int last = r - s;
//    int first = r - p;
//    std::vector<GePoint3d> Pw = data.getControlPoints();
//    Pw.resize(2*k+1);
//    std::vector<double> U = data.getKnots();
//    std::vector<GePoint3d> temp;
//    temp.resize(2*k+1);
//    int i, j, ii, jj;
//    double alfi, alfj;
//    int T = 0;  //代替原来循环的t，实际消去次数
//    for(T = 0;T<num;T++)
//    {
//        int off = first - 1;
//        temp[0] = Pw[off];
//        temp[last+1-off] = Pw[last+1];
//        i = first;
//        j = last;
//        ii = 1;
//        jj = last - off;
//        bool remflag = false;
//        while(j-i>T)
//        {
//            alfi = (t-U[i]) / (U[i+ord+T] - U[i]);
//            alfj = (t-U[j-T]) / (U[j+ord] - U[j-T]);
//            temp[ii] = (Pw[i] - temp[ii-1]*(1.0-alfi)) / alfi;
//            temp[jj] = (Pw[j] - temp[jj+1]*alfj) / (1.0-alfj);
//            i++;
//            ii++;
//            j--;
//            jj--;
//        }
//        if(j-i<T)
//        {
//            if(temp[ii-1].distanceTo(temp[jj+1])<TOL)
//                remflag = true;
//        }
//        else
//        {
//            alfi = (t-U[i])/(U[i+ord+T]-U[i]);
//            GePoint3d pt =temp[ii+T+1]*alfi + temp[ii-1]*(1.0-alfi);
//            if(Pw[i].distanceTo(pt) <= TOL)
//                remflag = true;
//        }
//        if(!remflag)
//            break;
//        else        //节点被成功删除，保存新的控制点
//        {
//            i=first;
//            j=last;
//            while(j-i>T)
//            {
//                Pw[i] = temp[i-off];
//                Pw[j] = temp[j-off];
//                i++;
//                j=j-1;
//            }
//        }
//        first = first -1;
//        last=last+1;
//    }
//    if(T==0)
//        return false;
//    for(int kk=r+1;kk<=m;kk++)
//    {
//        if(std::fmod(kk,2) == 1)
//            i++;
//        else
//            j--;
//    }
//    for(int kk=i+1;kk<n;kk++)
//    {
//        Pw[j]=Pw[kk];
//        j++;
//    }
//
//
//    // 创建新的控制顶点和节点向量
//    //std::vector<GePoint3d> newControlPoints;
//    std::vector<double> newKnots;
//    // 复制节点向量，跳过要消去的那个节点
//    for (int i = 0; i < kCount; i++) {
//        if (i != idx) {
//            newKnots.push_back(data.getKnotAt(i));
//        }
//    }
//
//
//    data.setControlPoints(Pw);
//    data.setKnots(newKnots);
//    return true;
//}

void DmSpline::reverse()
{
    // deepseek提示词：b样条曲线反向，给出c++代码和详细解释
    // 1. 反转控制点顺序
    std::vector<GePoint3d> reversedControlPoints = data.controlPoints();
    std::reverse(reversedControlPoints.begin(), reversedControlPoints.end());

    // 2. 计算反转后的节点向量
    std::vector<double> reversedKnots;
    int kCount = data.getKnotsSize();
    // 获取节点向量的最小值和最大值
    double minKnot = data.getKnotAt(0);
    double maxKnot = data.getKnotAt(kCount-1);

    // 计算反转后的节点值：new_knot = maxKnot + minKnot - old_knot
    for (int i = kCount - 1; i >= 0; --i) {
        double reversedKnot = maxKnot + minKnot - data.getKnotAt(i);
        reversedKnots.push_back(reversedKnot);
    }

    data.setKnots(reversedKnots);
    data.setControlPoints(reversedControlPoints);
}

void DmSpline::fit()
{
    // 清空原始节点矢量，控制点信息
    data.setKnots({});
    data.setControlPoints(std::vector<GePoint3d>{});

    constexpr int k = 3;
    std::vector<double> u_waves;
    std::vector<double> knots;
    // 节点向量及数据点的节点
    bool res = getFitKnots(data.getIsClosed(), data.getFitPoints(), knots, u_waves);
    if(!res)
        return;
    // 闭曲线
    if (data.getIsClosed())
    {
        data.setKnots(knots);
        std::vector<GePoint3d> tmpCtrlPts(knots.size() - 1 - k);
        data.setControlPoints(tmpCtrlPts);

        const int s = static_cast<int>(data.getFitPointsSize()) - 1;
        const int n = s;
        MatrixXd m = MatrixXd::Zero(s, s);
        const double u_3 = knots.at(3);
        const double u_n_2 = knots.at(n + 2);
        m(0, 0) = basisFunctionValue(u_3, 1, k);
        m(0, 1) = basisFunctionValue(u_3, 2, k);
        m(0, s - 1) = basisFunctionValue(u_3, 0, k);
        m(s - 1, 0) = basisFunctionValue(u_n_2, n + 1, k);
        m(s - 1, s - 2) = basisFunctionValue(u_n_2, n - 1, k);
        m(s - 1, s - 1) = basisFunctionValue(u_n_2, n, k);
        for (int i = 1; i < s - 1; i++)
        {
            const double u = knots.at(3 + i);
            m(i, i - 1) = basisFunctionValue(u, i, k);
            m(i, i) = basisFunctionValue(u, i + 1, k);
            m(i, i + 1) = basisFunctionValue(u, i + 2, k);
        }

        VectorXd Qx(s), Qy(s);
        for (int i = 0; i < n; i++)
        {
            const GePoint3d fp = data.getFitPointAt(i);
            Qx[i] = fp.x;
            Qy[i] = fp.y;
        }
        Eigen::PartialPivLU<Eigen::MatrixXd> lu(m);
        const Eigen::VectorXd x = lu.solve(Qx);
        const Eigen::VectorXd y = lu.solve(Qy);
        std::vector<GePoint3d> ctrlPts(static_cast<std::size_t>(n + 3));
        for (int i = 0; i < n; i++)
        {
            ctrlPts.at(i + 1) = GePoint3d(x(i), y(i), 0.0);
        }
        ctrlPts.at(0) = ctrlPts.at(n);
        ctrlPts.at(n + 1) = ctrlPts.at(1);
        ctrlPts.at(n + 2) = ctrlPts.at(2);
        data.setControlPoints(ctrlPts);
    }
    else
    {
        data.setKnots(knots);
        std::vector<GePoint3d> tmpCtrlPts(data.getFitPointsSize());
        data.setControlPoints(tmpCtrlPts);

        const int s = static_cast<int>(data.getFitPointsSize());
        MatrixXd m = MatrixXd::Zero(s, s);
        m(0, 0) = 1.0;
        m(s - 1, s - 1) = 1.0;
        for (int i = 1; i < s - 1; i++)
        {
            const double u_wave = u_waves.at(i);
            const int idx = findSpan(u_wave);
            for (int j = idx - k; j <= idx; j++)
            {
                m(i, j) = basisFunctionValue(u_wave, j, k);
            }
        }

        VectorXd Qx(s), Qy(s);
        for (int i = 0; i < s; i++)
        {
            const GePoint3d fp = data.getFitPointAt(i);
            Qx[i] = fp.x;
            Qy[i] = fp.y;
        }
        Eigen::PartialPivLU<Eigen::MatrixXd> lu(m);
        const Eigen::VectorXd x = lu.solve(Qx);
        const Eigen::VectorXd y = lu.solve(Qy);
        std::vector<GePoint3d> ctrlPts;
        ctrlPts.reserve(static_cast<std::size_t>(s));
        for (int i = 0; i < s; i++)
        {
            ctrlPts.emplace_back(x(i), y(i), 0.0);
        }
        data.setControlPoints(ctrlPts);
    }
}

std::tuple<std::optional<GePoint3d>, double, double> DmSpline::getClosetPt(const GePoint3d& coord) const
{
    const int k = data.getDegree();
    if (k == 1)
    {
        double distance = DM_MAXDOUBLE;
        double minDist = DM_MAXDOUBLE;
        double t = 0.0;
        std::optional<GePoint3d> nearestPt;
        const std::vector<DmLinePtr> lines = getLinesOfSplineDegree1(this);
        for (int j = 0; j < static_cast<int>(lines.size()); j++)
        {
            const int i = k + j;
            const std::optional<GePoint3d> tempPt = lines.at(j)->getNearestPointOnEntity(coord, true, &distance, nullptr);
            if (tempPt && distance < minDist)
            {
                minDist = distance;
                nearestPt = tempPt;
                t = getTForLine(i, *tempPt);
            }
        }
        return {nearestPt, t, minDist};
    }

    const auto sections = getSectionsByCloseControlPoints();
    double minDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> theClosetPt;
    double t = 0.0;
    for (const auto& sec : sections)
    {
        const double t0 = (sec.first + sec.second) / 2.0;
        const double maxStep = std::abs(sec.second - sec.first) / 3.0;
        const auto closePtItem = newtonRaphsonBSplinePoint(this, coord, t0, maxStep);
        if (closePtItem.first)
        {
            const double d = closePtItem.first->distanceTo(coord);
            if (d < minDist)
            {
                minDist = d;
                theClosetPt = closePtItem.first;
                t = closePtItem.second;
            }
        }
    }
    if (!isClosed() && !theClosetPt)
    {
        double t1 = 0.0, t2 = 0.0;
        getDomainOfDefinition(t1, t2);
        const std::optional<GePoint3d> startPt = getStartpoint();
        const std::optional<GePoint3d> endPt = getEndpoint();
        if (startPt && endPt)
        {
            const double dist1 = startPt->distanceTo(coord);
            const double dist2 = endPt->distanceTo(coord);
            if (dist1 <= dist2)
            {
                theClosetPt = startPt;
                t = t1;
                minDist = dist1;
            }
            else
            {
                theClosetPt = endPt;
                t = t2;
                minDist = dist2;
            }
        }
    }

    return {theClosetPt, t, minDist};
}

std::vector<std::tuple<std::optional<GePoint3d>, double, double>> DmSpline::getClosetPts(const GePoint3d& coord) const
{
    std::vector<std::tuple<std::optional<GePoint3d>, double, double>> res;
    const auto nearestItem = getClosetPt(coord);
    if (!std::get<0>(nearestItem))
        return res;

    const double minDist = std::get<2>(nearestItem);
    const int k = data.getDegree();
    if (k == 1)
    {
        const std::vector<DmLinePtr> lines = getLinesOfSplineDegree1(this);
        double distance = DM_MAXDOUBLE;
        for (int j = 0; j < static_cast<int>(lines.size()); j++)
        {
            const int i = k + j;
            const std::optional<GePoint3d> tempPt = lines.at(j)->getNearestPointOnEntity(coord, true, &distance, nullptr);
            if (tempPt && std::abs(distance - minDist) < TOL)
            {
                res.emplace_back(tempPt, getTForLine(i, *tempPt), distance);
            }
        }
        return res;
    }

    const auto sections = getSectionsByCloseControlPoints();
    for (const auto& sec : sections)
    {
        const double t0 = (sec.first + sec.second) / 2.0;
        const double maxStep = std::abs(sec.second - sec.first) / 3.0;
        const auto closePtItem = newtonRaphsonBSplinePoint(this, coord, t0, maxStep);
        if (closePtItem.first)
        {
            const double d = closePtItem.first->distanceTo(coord);
            if (std::abs(d - minDist) < TOL)
            {
                res.emplace_back(closePtItem.first, closePtItem.second, d);
            }
        }
    }

    if (res.empty())
    {
        res.emplace_back(nearestItem);
    }
    return res;
}

double DmSpline::getTForLine(int i, const GePoint3d& nearestPt) const
{
    if (data.getDegree() != 1)
        return 0.0;

    const double t_i = data.getKnotAt(i);
    const double t_i_1 = data.getKnotAt(i + 1);
    const GePoint3d P_i = data.getControlPointAt(i);
    const GePoint3d P_i_minus_1 = data.getControlPointAt(i - 1);
    const GeVector3d delta = P_i - P_i_minus_1;
    if (std::abs(delta.x) > std::abs(delta.y))
    {
        return ((t_i_1 - t_i) * nearestPt.x + t_i * P_i.x - t_i_1 * P_i_minus_1.x) / delta.x;
    }
    return ((t_i_1 - t_i) * nearestPt.y + t_i * P_i.y - t_i_1 * P_i_minus_1.y) / delta.y;
}

bool DmSpline::changeCloseToNormal()
{
    if(!isClosed())
        return false;

    // 参考：《计算机辅助几何设计与非均匀有理B样条  修订版》P262-263
    // 对于闭合的均匀Y样条，在定义域边界插入节点，插入起始节点然后删除第一个节点及控制点，插入终止节点然后删除最后一个节点及控制点，如此重复k次
    int knotsCount = getNumberOfKnots();
    double t1, t2;
    getDomainOfDefinition(t1, t2);
    double k = getDegree();
    for(int i=0;i<k;i++)
    {
        insertKnot(t1);
        // 移除开始的节点及控制点
        data.removeKnotAt(0);
        data.removeControlPointAt(0);
        // 移除结束的节点及控制点
        insertKnot(t2);
        data.removeKnotAt(data.getKnotsSize() - 1);
        data.removeControlPointAt(data.getControlPointsSize() - 1);
    }
    // 不再是闭合
    data.setIsClosed(false);
    return true;
}

std::optional<double> DmSpline::paramAtPoint(const GePoint3d& pt, const GeTol& tol) const
{
    const GeNurbsCurve3d nurbs = data.toGeNurbsCurve3d();
    if (!nurbs.isValid())
    {
        return std::nullopt;
    }
    double t = 0.0;
    const GePoint3d closest = nurbs.closestPointTo(pt, &t);
    if (closest.distanceTo(pt) <= tol.equalPoint)
    {
        return t;
    }
    return std::nullopt;
}

bool DmSpline::isPlanar(GePlane& outPlane) const
{
    const std::vector<GePoint3d>& pts = data.controlPoints();
    if (!isValid() || pts.empty())
    {
        return false;
    }
    const GeTol& tol = GeTol::defaultTol();
    const GePoint3d& p0 = pts.front();

    std::size_t idx1 = 0;
    double maxDistSq = 0.0;
    for (std::size_t i = 1; i < pts.size(); ++i)
    {
        const double dSq = p0.distanceSqTo(pts[i]);
        if (dSq > maxDistSq)
        {
            maxDistSq = dSq;
            idx1 = i;
        }
    }
    if (maxDistSq <= tol.equalPointSq())
    {
        outPlane = GePlane(p0, GeVector3d::kZAxis);
        return true;
    }

    const GeVector3d v1 = pts[idx1] - p0;
    const double v1Len = v1.length();
    std::size_t idx2 = 0;
    double maxCrossSq = 0.0;
    for (std::size_t i = 1; i < pts.size(); ++i)
    {
        const double cSq = v1.cross(pts[i] - p0).lengthSq();
        if (cSq > maxCrossSq)
        {
            maxCrossSq = cSq;
            idx2 = i;
        }
    }
    if (std::sqrt(maxCrossSq) <= tol.equalPoint * v1Len)
    {
        outPlane = planeForLinear(p0, v1);
        return true;
    }

    GeVector3d normal = v1.cross(pts[idx2] - p0).normalized();
    if (normal.z < -0.999999)
    {
        normal = -normal;
    }
    const GePlane plane(p0, normal);
    for (const GePoint3d& p : pts)
    {
        if (plane.distanceTo(p) > tol.equalPoint)
        {
            return false;
        }
    }
    outPlane = plane;
    return true;
}

std::optional<GePoint3d> DmSpline::getStartpoint() const
{
	if (data.getIsClosed())
	{
		return std::nullopt;
	}
    double t1 = 0.0, t2 = 0.0;
    getDomainOfDefinition(t1, t2);
	return evaluate(t1);
}

std::optional<GePoint3d> DmSpline::getEndpoint() const
{
	if (data.getIsClosed())
	{
		return std::nullopt;
	}
    double t1 = 0.0, t2 = 0.0;
    getDomainOfDefinition(t1, t2);
    return evaluate(t2);
}

std::optional<GePoint3d> DmSpline::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
	double minDist = DM_MAXDOUBLE;
	std::optional<GePoint3d> ret;
	if (!data.getIsClosed())
	{
		const std::optional<GePoint3d> vp1 = getStartpoint();
		const std::optional<GePoint3d> vp2 = getEndpoint();
		if (vp1 && vp2)
		{
			const double d1 = (coord - *vp1).lengthSq();
			const double d2 = (coord - *vp2).lengthSq();
			if (d1 < d2)
			{
				ret = vp1;
				minDist = std::sqrt(d1);
			}
			else
			{
				ret = vp2;
				minDist = std::sqrt(d2);
			}
		}
	}
	if (dist)
	{
		*dist = minDist;
	}
	return ret;
}

std::optional<GePoint3d> DmSpline::getNearestCenter(const GePoint3d& /*coord*/, double* dist) const
{
	if (dist)
	{
		*dist = DM_MAXDOUBLE;
	}
	return std::nullopt;
}

std::optional<GePoint3d> DmSpline::getNearestMiddle(const GePoint3d& /*coord*/, double* dist, int /*middlePoints*/) const
{
	if (dist)
	{
		*dist = DM_MAXDOUBLE;
	}
	return std::nullopt;
}

bool DmSpline::transformBy(const GeMatrix3d& xform)
{
	if (!isValidTransform(xform))
	{
		return false;
	}
	std::vector<GePoint3d> ctrlPts = data.controlPoints();
	for (GePoint3d& p : ctrlPts)
	{
		p = xform.transformPoint(p);
	}
	data.setControlPoints(ctrlPts);

	std::vector<GePoint3d> fitPts = data.fitPoints();
	for (GePoint3d& p : fitPts)
	{
		p = xform.transformPoint(p);
	}
	data.setFitPoints(fitPts);

	update();
	calculateBorders();
	return true;
}

void DmSpline::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
    if (isByFit())
    {
        std::vector<GePoint3d> tempVps = data.fitPoints();
        for (GePoint3d& vp : tempVps)
        {
            if (ref.distanceTo(vp) < 1.0e-4)
            {
                vp += offset;
            }
        }
        data.setFitPoints(tempVps);
        fit();
    }
    else
    {
        std::vector<GePoint3d> tempVps = data.controlPoints();
        for (GePoint3d& vp : tempVps)
        {
            if (ref.distanceTo(vp) < 1.0e-4)
            {
                vp += offset;
            }
        }
        data.setControlPoints(tempVps);
    }

	update();
}

std::vector<GePoint3d> DmSpline::getControlPoints() const
{
	return data.controlPoints();
}

std::vector<GePoint3d> DmSpline::getControlPoints(double t) const
{
    const int k = getDegree();
    const int i = findSpan(t);
    if (i == -1)
        return {};
    std::vector<GePoint3d> pts;
    pts.reserve(static_cast<std::size_t>(k + 1));
    for (int j = i - k; j <= i; j++)
    {
        pts.emplace_back(data.getControlPointAt(j));
    }
    return pts;
}

GePoint3d DmSpline::getControlPointAt(int i) const
{
    return data.getControlPointAt(i);
}

std::vector<GePoint3d> DmSpline::getFitPoints() const
{
    return data.fitPoints();
}

void DmSpline::setFitPts(const std::vector<GePoint3d>& pts)
{
    setByFit(true);
    data.setFitPoints(pts);
}

bool DmSpline::isByFit() const
{
    return data.getSplineType() == ESplineType::eFitPoints;
}

void DmSpline::setByFit(bool fit)
{
    data.setSplineType(fit ? ESplineType::eFitPoints : ESplineType::eControlPoints);
}

void DmSpline::addControlPoint(const GePoint3d& v)
{
	std::vector<GePoint3d> pts = data.controlPoints();
	pts.emplace_back(v);
	data.setControlPoints(pts);
}

void DmSpline::setControlPts(const std::vector<GePoint3d>& pts)
{
    data.setControlPoints(pts);
}

void DmSpline::filerOut(IDmFiler& filer) const
{
    DmCurve::filerOut(filer);
    filer.writeInt32(static_cast<std::int32_t>(data.getSplineType()));
    filer.writeInt32(static_cast<std::int32_t>(data.getDegree()));
    filer.writeBool(data.getIsClosed());

    const auto& ctrlPts = data.controlPoints();
    filer.writeUInt32(static_cast<std::uint32_t>(ctrlPts.size()));
    for (const GePoint3d& pt : ctrlPts)
    {
        filer.writePoint3d(pt);
    }

    const auto& fitPts = data.fitPoints();
    filer.writeUInt32(static_cast<std::uint32_t>(fitPts.size()));
    for (const GePoint3d& pt : fitPts)
    {
        filer.writePoint3d(pt);
    }

    const auto knots = data.getKnots();
    filer.writeUInt32(static_cast<std::uint32_t>(knots.size()));
    for (double k : knots)
    {
        filer.writeDouble(k);
    }
}

void DmSpline::filerIn(IDmFiler& filer)
{
    DmCurve::filerIn(filer);
    const auto splineType = static_cast<ESplineType>(filer.readInt32());
    const int degree = filer.readInt32();
    const bool closed = filer.readBool();

    const std::uint32_t numCtrl = filer.readUInt32();
    std::vector<GePoint3d> ctrlPts;
    ctrlPts.reserve(numCtrl);
    for (std::uint32_t i = 0; i < numCtrl; ++i)
    {
        ctrlPts.push_back(filer.readPoint3d());
    }

    const std::uint32_t numFit = filer.readUInt32();
    std::vector<GePoint3d> fitPts;
    fitPts.reserve(numFit);
    for (std::uint32_t i = 0; i < numFit; ++i)
    {
        fitPts.push_back(filer.readPoint3d());
    }

    const std::uint32_t numKnots = filer.readUInt32();
    std::vector<double> knots;
    knots.reserve(numKnots);
    for (std::uint32_t i = 0; i < numKnots; ++i)
    {
        knots.push_back(filer.readDouble());
    }

    data.setSplineType(splineType);
    data.setDegree(degree);
    data.setIsClosed(closed);
    data.setControlPoints(ctrlPts);
    data.setFitPoints(fitPts);
    data.setKnots(knots);
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmSpline::postLoadFinalize()
{
    update();
}

bool DmSpline::canSplit() const
{
    return true;
}

bool DmSpline::canSplitAtPoint() const
{
    return !isClosed();
}

bool DmSpline::splitAt(const GePoint3d& cutCoord,
                       std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    if (!isValid() || !validateSplitAtPoint(cutCoord))
    {
        return false;
    }

    DmEntity* raw1 = nullptr;
    DmEntity* raw2 = nullptr;
    const bool ok = cutForSpline(cutCoord, this, raw1, raw2);
    std::unique_ptr<DmEntity> seg1(raw1);
    std::unique_ptr<DmEntity> seg2(raw2);
    if (!ok || (!seg1 && !seg2))
    {
        return false;
    }
    if (seg1)
    {
        applySplitSegmentAttributes(*seg1);
        outSegments.push_back(std::move(seg1));
    }
    if (seg2)
    {
        applySplitSegmentAttributes(*seg2);
        outSegments.push_back(std::move(seg2));
    }
    return !outSegments.empty();
}

bool DmSpline::splitBetween(const GePoint3d& firstCoord,
                            const GePoint3d& secondCoord,
                            std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    if (!isClosed())
    {
        return DmCurve::splitBetween(firstCoord, secondCoord, outSegments);
    }

    outSegments.clear();
    if (!isValid() || !validateSplitBetweenPoints(firstCoord, secondCoord))
    {
        return false;
    }

    DmEntity* raw1 = nullptr;
    DmEntity* raw2 = nullptr;
    const bool ok = cutForSpline2P_Closed(this, firstCoord, secondCoord, raw1, raw2);
    std::unique_ptr<DmEntity> seg1(raw1);
    std::unique_ptr<DmEntity> seg2(raw2);
    if (!ok || !seg1 || !seg2)
    {
        return false;
    }
    applySplitSegmentAttributes(*seg1);
    applySplitSegmentAttributes(*seg2);
    outSegments.push_back(std::move(seg1));
    outSegments.push_back(std::move(seg2));
    return true;
}

bool DmSpline::copyGeometryFrom(const DmEntity& other)
{
    if (other.getEntityType() != DM::EntitySpline)
    {
        return false;
    }
    setData(static_cast<const DmSpline&>(other).getData());
    update();
    return true;
}

