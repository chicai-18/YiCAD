/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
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

/// @file GePolyline2d.cpp
/// @brief 带凸度与 OCS 法向/高程的轻量化多段线实现

#include "GePolyline2d.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "GeMatrix3d.h"

GePolyline2d::GePolyline2d(std::vector<GePolylineVertex> vertices,
                           bool closed,
                           const GeVector3d& normal,
                           double elevation)
    : m_vertices(std::move(vertices))
    , m_closed(closed)
    , m_normal(normal.tryNormalized().value_or(GeVector3d::kZAxis))
    , m_elevation(elevation)
{
}

std::size_t GePolyline2d::segmentCount() const noexcept
{
    if (m_vertices.size() < 2)
    {
        return 0;
    }
    return m_closed ? m_vertices.size() : (m_vertices.size() - 1);
}

void GePolyline2d::setNormal(const GeVector3d& normal) noexcept
{
    m_normal = normal.tryNormalized().value_or(GeVector3d::kZAxis);
}

GePlane GePolyline2d::plane() const noexcept
{
    return GePlane::fromNormalAndElevation(m_normal, m_elevation);
}

void GePolyline2d::addVertex(double x, double y, double bulge)
{
    m_vertices.push_back(GePolylineVertex{x, y, bulge});
}

void GePolyline2d::addVertex(const GePolylineVertex& v)
{
    m_vertices.push_back(v);
}

GePoint3d GePolyline2d::vertexPoint3d(std::size_t i) const
{
    const GePolylineVertex& v = m_vertices.at(i);
    const GeMatrix3d ocs2wcs = GeMatrix3d::planeToWorld(m_normal);
    return ocs2wcs.transformPoint(GePoint3d(v.x, v.y, m_elevation));
}

GePolyline2d::SegmentKind GePolyline2d::segmentKindAt(std::size_t segIndex, const GeTol& tol) const
{
    const double b = m_vertices.at(segIndex).bulge;
    return (std::fabs(b) > tol.equalVector) ? SegmentKind::Arc : SegmentKind::Line;
}

GeLineSeg3d GePolyline2d::lineSegmentAt(std::size_t segIndex) const
{
    const std::size_t next = (segIndex + 1) % m_vertices.size();
    return GeLineSeg3d(vertexPoint3d(segIndex), vertexPoint3d(next));
}

std::optional<GeCircArc3d> GePolyline2d::arcSegmentAt(std::size_t segIndex, const GeTol& tol) const
{
    const double b = m_vertices.at(segIndex).bulge;
    if (std::fabs(b) <= tol.equalVector)
    {
        return std::nullopt;
    }
    const std::size_t next = (segIndex + 1) % m_vertices.size();
    return GeCircArc3d::fromStartEndBulge(vertexPoint3d(segIndex), vertexPoint3d(next), b, m_normal, tol);
}

GePoint3d GePolyline2d::pointAtParam(double t) const
{
    const std::size_t segs = segmentCount();
    if (segs == 0)
    {
        return m_vertices.empty() ? GePoint3d::kOrigin : vertexPoint3d(0);
    }
    const double clamped = std::clamp(t, 0.0, static_cast<double>(segs));
    std::size_t idx = static_cast<std::size_t>(std::floor(clamped));
    if (idx >= segs)
    {
        idx = segs - 1;
    }
    const double u = clamped - static_cast<double>(idx);
    if (const auto arc = arcSegmentAt(idx))
    {
        return arc->pointAtParam(arc->startAngle + u * arc->sweepAngle());
    }
    return lineSegmentAt(idx).pointAtParam(u);
}

GeVector3d GePolyline2d::firstDeriv(double t) const
{
    const std::size_t segs = segmentCount();
    if (segs == 0)
    {
        return GeVector3d::kZero;
    }
    const double clamped = std::clamp(t, 0.0, static_cast<double>(segs));
    std::size_t idx = static_cast<std::size_t>(std::floor(clamped));
    if (idx >= segs)
    {
        idx = segs - 1;
    }
    const double u = clamped - static_cast<double>(idx);
    if (const auto arc = arcSegmentAt(idx))
    {
        const double sweep = arc->sweepAngle();
        return arc->firstDeriv(arc->startAngle + u * sweep) * sweep;
    }
    return lineSegmentAt(idx).firstDeriv(u);
}

std::optional<double> GePolyline2d::paramAtPoint(const GePoint3d& pt, const GeTol& tol) const
{
    const std::size_t segs = segmentCount();
    for (std::size_t i = 0; i < segs; ++i)
    {
        if (const auto arc = arcSegmentAt(i, tol))
        {
            if (const auto ang = arc->paramAtPoint(pt, tol))
            {
                const double sweep = arc->sweepAngle();
                const double u = (sweep > 0.0) ? ((*ang - arc->startAngle) / sweep) : 0.0;
                return static_cast<double>(i) + std::clamp(u, 0.0, 1.0);
            }
        }
        else
        {
            if (const auto u = lineSegmentAt(i).paramAtPoint(pt, tol))
            {
                return static_cast<double>(i) + *u;
            }
        }
    }
    return std::nullopt;
}

GePoint3d GePolyline2d::startPoint() const
{
    return m_vertices.empty() ? GePoint3d::kOrigin : vertexPoint3d(0);
}

GePoint3d GePolyline2d::endPoint() const
{
    if (m_vertices.empty())
    {
        return GePoint3d::kOrigin;
    }
    return m_closed ? vertexPoint3d(0) : vertexPoint3d(m_vertices.size() - 1);
}

double GePolyline2d::length() const
{
    double total = 0.0;
    const std::size_t segs = segmentCount();
    for (std::size_t i = 0; i < segs; ++i)
    {
        if (const auto arc = arcSegmentAt(i))
        {
            total += arc->length();
        }
        else
        {
            total += lineSegmentAt(i).length();
        }
    }
    return total;
}

double GePolyline2d::signedArea() const
{
    const std::size_t n = m_vertices.size();
    if (n < 2)
    {
        return 0.0;
    }
    double sum = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const GePolylineVertex& a = m_vertices[i];
        const GePolylineVertex& b = m_vertices[(i + 1) % n];
        // 鞋带公式计算多边形有向面积
        sum += 0.5 * (a.x * b.y - b.x * a.y);

        // 加上圆弧弓形的有向面积：A_seg = 0.5 * R^2 * (theta - sin(theta))
        const double bulge = a.bulge;
        if (std::fabs(bulge) > GeTol::defaultTol().equalVector)
        {
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            const double chord = std::hypot(dx, dy);
            const double absB = std::fabs(bulge);
            const double theta = 4.0 * std::atan(absB);
            const double sinHalf = std::sin(0.5 * theta);
            if (sinHalf > GeTol::defaultTol().equalVector)
            {
                const double r = chord / (2.0 * sinHalf);
                const double segArea = 0.5 * r * r * (theta - std::sin(theta));
                sum += (bulge > 0.0) ? segArea : -segArea;
            }
        }
    }
    return sum;
}

GePoint3d GePolyline2d::closestPointTo(const GePoint3d& pt, double* outParam) const
{
    const std::size_t segs = segmentCount();
    if (segs == 0)
    {
        if (outParam)
        {
            *outParam = 0.0;
        }
        return m_vertices.empty() ? GePoint3d::kOrigin : vertexPoint3d(0);
    }

    double bestDistSq = 1.0e300;
    GePoint3d bestPt = startPoint();
    double bestParam = 0.0;

    for (std::size_t i = 0; i < segs; ++i)
    {
        GePoint3d cand;
        double u = 0.0;
        if (const auto arc = arcSegmentAt(i))
        {
            cand = arc->closestPointTo(pt, true);
            const double ang = arc->angleOfPoint(cand);
            const double sweep = arc->sweepAngle();
            u = (sweep > 0.0) ? std::clamp((ang - arc->startAngle) / sweep, 0.0, 1.0) : 0.0;
        }
        else
        {
            const GeLineSeg3d seg = lineSegmentAt(i);
            cand = seg.closestPointTo(pt, true);
            const GeVector3d d = seg.endPoint - seg.startPoint;
            const double lenSq = d.lengthSq();
            u = (lenSq > 0.0) ? std::clamp((cand - seg.startPoint).dot(d) / lenSq, 0.0, 1.0) : 0.0;
        }
        const double dSq = pt.distanceSqTo(cand);
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            bestPt = cand;
            bestParam = static_cast<double>(i) + u;
        }
    }

    if (outParam)
    {
        *outParam = bestParam;
    }
    return bestPt;
}

double GePolyline2d::distanceTo(const GePoint3d& pt) const
{
    return closestPointTo(pt).distanceTo(pt);
}

bool GePolyline2d::isOn(const GePoint3d& pt, const GeTol& tol) const
{
    return distanceTo(pt) <= tol.equalPoint;
}

GeBox3d GePolyline2d::boundingBox() const
{
    GeBox3d box;
    const std::size_t segs = segmentCount();
    if (segs == 0)
    {
        for (std::size_t i = 0; i < m_vertices.size(); ++i)
        {
            box.addPoint(vertexPoint3d(i));
        }
        return box;
    }
    for (std::size_t i = 0; i < segs; ++i)
    {
        if (const auto arc = arcSegmentAt(i))
        {
            box.merge(arc->boundingBox());
        }
        else
        {
            box.merge(lineSegmentAt(i).boundingBox());
        }
    }
    return box;
}

std::optional<GePolyline2d> GePolyline2d::transformBy(const GeMatrix3d& xform,
                                                      const GeTol& tol) const
{
    double scale = 1.0;
    if (!xform.isPlanarSimilarity(m_normal, &scale, tol))
    {
        return std::nullopt;
    }

    GeVector3d oldX, oldY, oldZ;
    GeVector3d::arbitraryAxisBasis(m_normal, oldX, oldY, oldZ);
    const GeVector3d tu = xform.transformVector(oldX);
    const GeVector3d tv = xform.transformVector(oldY);
    const GeVector3d newNormal = xform.transformNormal(m_normal);
    if (newNormal.isZeroLength(tol))
    {
        return std::nullopt;
    }

    // 对比变换后平面基向量手性与新法向：相反则说明发生了镜像，需要翻转凸度符号
    const bool flipBulge = (tu.cross(tv).dot(newNormal) < 0.0);
    const GeMatrix3d wcs2newOcs = GeMatrix3d::worldToPlane(newNormal);

    double newElevation = 0.0;
    if (!m_vertices.empty())
    {
        const GePoint3d w0 = xform.transformPoint(vertexPoint3d(0));
        newElevation = wcs2newOcs.transformPoint(w0).z;
    }

    std::vector<GePolylineVertex> newVerts;
    newVerts.reserve(m_vertices.size());
    for (std::size_t i = 0; i < m_vertices.size(); ++i)
    {
        const GePoint3d w = xform.transformPoint(vertexPoint3d(i));
        const GePoint3d local = wcs2newOcs.transformPoint(w);
        const double b = flipBulge ? -m_vertices[i].bulge : m_vertices[i].bulge;
        newVerts.push_back(GePolylineVertex{local.x, local.y, b});
    }

    return GePolyline2d(std::move(newVerts), m_closed, newNormal, newElevation);
}
