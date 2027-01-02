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

/// @file GeOffset.cpp
/// @brief 纯数学 2D/共面 3D 曲线偏移算法实现

#include "GeOffset.h"

#include <algorithm>
#include <cmath>

#include "GeIntersect.h"
#include "GeMatrix3d.h"

namespace
{
/// @brief 计算沿 T × planeNormal 的单位偏移方向
std::optional<GeVector3d> offsetDir(const GeVector3d& tangent,
                                    const GeVector3d& planeNormal,
                                    const GeTol& tol) noexcept
{
    return tangent.cross(planeNormal).tryNormalized(tol);
}

struct OffsetSeg
{
    bool        isArc = false;
    double      bulge = 0.0;
    GeLineSeg3d line;
    GeCircArc3d arc;
    GePoint3d   startPt;
    GePoint3d   endPt;
};

/// @brief 在多段线顶点处求两相邻偏移段的衔接点（取离原顶点最近的延长交点）
GePoint3d joinOffsetSegments(const OffsetSeg& prev,
                             const OffsetSeg& curr,
                             const GePoint3d& origCorner,
                             const GeTol& tol)
{
    GeIntersectResult hits;
    if (!prev.isArc && !curr.isArc)
    {
        hits = GeIntersect::intersect(prev.line.asInfiniteLine(), curr.line.asInfiniteLine(), tol);
    }
    else if (!prev.isArc && curr.isArc)
    {
        hits = GeIntersect::intersect(prev.line.asInfiniteLine(), curr.arc.asCircle(), tol);
    }
    else if (prev.isArc && !curr.isArc)
    {
        hits = GeIntersect::intersect(curr.line.asInfiniteLine(), prev.arc.asCircle(), tol);
    }
    else
    {
        hits = GeIntersect::intersect(prev.arc.asCircle(), curr.arc.asCircle(), tol);
    }

    if (hits.empty())
    {
        return prev.endPt.midPoint(curr.startPt);
    }
    GePoint3d best = hits.points[0].point;
    double bestDistSq = best.distanceSqTo(origCorner);
    for (std::size_t i = 1; i < hits.size(); ++i)
    {
        const double dSq = hits.points[i].point.distanceSqTo(origCorner);
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            best = hits.points[i].point;
        }
    }
    return best;
}
} // namespace

std::optional<GeLine3d> GeOffset::offset(const GeLine3d& line,
                                         double distance,
                                         const GeVector3d& planeNormal,
                                         const GeTol& tol) noexcept
{
    if (!line.isValid(tol))
    {
        return std::nullopt;
    }
    const auto dir = offsetDir(line.direction, planeNormal, tol);
    if (!dir)
    {
        return std::nullopt;
    }
    return GeLine3d(line.origin + (*dir) * distance, line.direction);
}

std::optional<GeRay3d> GeOffset::offset(const GeRay3d& ray,
                                        double distance,
                                        const GeVector3d& planeNormal,
                                        const GeTol& tol) noexcept
{
    if (!ray.isValid(tol))
    {
        return std::nullopt;
    }
    const auto dir = offsetDir(ray.direction, planeNormal, tol);
    if (!dir)
    {
        return std::nullopt;
    }
    return GeRay3d(ray.origin + (*dir) * distance, ray.direction);
}

std::optional<GeLineSeg3d> GeOffset::offset(const GeLineSeg3d& seg,
                                            double distance,
                                            const GeVector3d& planeNormal,
                                            const GeTol& tol) noexcept
{
    if (!seg.isValid(tol))
    {
        return std::nullopt;
    }
    const auto dir = offsetDir(seg.direction(tol), planeNormal, tol);
    if (!dir)
    {
        return std::nullopt;
    }
    const GeVector3d delta = (*dir) * distance;
    return GeLineSeg3d(seg.startPoint + delta, seg.endPoint + delta);
}

std::optional<GeCircle3d> GeOffset::offset(const GeCircle3d& circle,
                                           double distance,
                                           const GeTol& tol) noexcept
{
    if (!circle.isValid(tol))
    {
        return std::nullopt;
    }
    const double newR = circle.radius + distance;
    if (newR <= tol.equalPoint)
    {
        return std::nullopt;
    }
    return GeCircle3d(circle.center, newR, circle.normal);
}

std::optional<GeCircArc3d> GeOffset::offset(const GeCircArc3d& arc,
                                            double distance,
                                            const GeTol& tol) noexcept
{
    if (!arc.isValid(tol))
    {
        return std::nullopt;
    }
    const double newR = arc.radius + distance;
    if (newR <= tol.equalPoint)
    {
        return std::nullopt;
    }
    return GeCircArc3d(arc.center, arc.normal, arc.refVec, newR, arc.startAngle, arc.endAngle);
}

std::optional<GeEllipse3d> GeOffset::offset(const GeEllipse3d& ellipse,
                                            double distance,
                                            const GeTol& tol) noexcept
{
    if (!ellipse.isValid(tol))
    {
        return std::nullopt;
    }
    const double newA = ellipse.majorRadius + distance;
    const double newB = ellipse.minorRadius + distance;
    if (newA <= tol.equalPoint || newB <= tol.equalPoint)
    {
        return std::nullopt;
    }
    return GeEllipse3d(ellipse.center, ellipse.majorAxis, ellipse.normal, newA, newB,
                       ellipse.startParam, ellipse.endParam);
}

std::vector<GePoint3d> GeOffset::offsetParallelPoints(const GeEllipse3d& ellipse,
                                                      double distance,
                                                      int samples)
{
    std::vector<GePoint3d> out;
    if (!ellipse.isValid() || samples < 2)
    {
        return out;
    }
    const bool closed = ellipse.isClosed();
    const int count = closed ? samples : (samples + 1);
    out.reserve(static_cast<std::size_t>(count));
    const double sweep = ellipse.sweepParam();
    for (int i = 0; i < count; ++i)
    {
        const double u = static_cast<double>(i) / static_cast<double>(samples);
        const double t = ellipse.startParam + u * sweep;
        const GePoint3d p = ellipse.pointAtParam(t);
        const GeVector3d tangent = ellipse.firstDeriv(t);
        const GeVector3d outN = tangent.cross(ellipse.normal).normalized();
        out.push_back(p + outN * distance);
    }
    return out;
}

std::optional<GePolyline2d> GeOffset::offset(const GePolyline2d& poly,
                                             double distance,
                                             const GeTol& tol)
{
    const std::size_t segCount = poly.segmentCount();
    if (segCount == 0)
    {
        return std::nullopt;
    }
    if (std::fabs(distance) <= tol.equalPoint)
    {
        return poly;
    }

    const GeVector3d& n = poly.normal();
    std::vector<OffsetSeg> offsets;
    offsets.reserve(segCount);

    for (std::size_t i = 0; i < segCount; ++i)
    {
        OffsetSeg os;
        const double b = poly.vertexAt(i).bulge;
        os.bulge = b;
        if (const auto arc = poly.arcSegmentAt(i, tol))
        {
            // 若原凸度为负，arc->normal 与 poly.normal() 反向；取反距离以保证偏移方向统一为 T × poly.normal()
            const double arcDist = (b >= 0.0) ? distance : -distance;
            const auto offArc = offset(*arc, arcDist, tol);
            if (!offArc)
            {
                return std::nullopt;
            }
            os.isArc = true;
            os.arc = *offArc;
            os.startPt = offArc->startPoint();
            os.endPt = offArc->endPoint();
        }
        else
        {
            const auto offLine = offset(poly.lineSegmentAt(i), distance, n, tol);
            if (!offLine)
            {
                return std::nullopt;
            }
            os.isArc = false;
            os.line = *offLine;
            os.startPt = offLine->startPoint;
            os.endPt = offLine->endPoint;
        }
        offsets.push_back(os);
    }

    const GeMatrix3d wcs2ocs = GeMatrix3d::worldToPlane(n);
    const std::size_t nVerts = poly.vertexCount();
    const bool closed = poly.isClosed();

    std::vector<GePoint3d> corners(nVerts);
    if (closed)
    {
        for (std::size_t i = 0; i < nVerts; ++i)
        {
            const std::size_t prevSeg = (i + segCount - 1) % segCount;
            corners[i] = joinOffsetSegments(offsets[prevSeg], offsets[i], poly.vertexPoint3d(i), tol);
        }
    }
    else
    {
        corners[0] = offsets[0].startPt;
        for (std::size_t i = 1; i + 1 < nVerts; ++i)
        {
            corners[i] = joinOffsetSegments(offsets[i - 1], offsets[i], poly.vertexPoint3d(i), tol);
        }
        corners[nVerts - 1] = offsets[segCount - 1].endPt;
    }

    // 重建 OCS 顶点及更新圆弧段凸度
    std::vector<GePolylineVertex> newVerts;
    newVerts.reserve(nVerts);
    for (std::size_t i = 0; i < nVerts; ++i)
    {
        const GePoint3d local = wcs2ocs.transformPoint(corners[i]);
        double newBulge = 0.0;
        if (i < segCount && offsets[i].isArc)
        {
            const GeCircArc3d& a = offsets[i].arc;
            const GePoint3d& sp = corners[i];
            const GePoint3d& ep = corners[(i + 1) % nVerts];
            const double angS = a.angleOfPoint(sp);
            const double angE = a.angleOfPoint(ep);
            double sweep = geNormalizeAngle(angE - angS);
            if (sweep <= tol.equalAngle)
            {
                sweep = 0.0;
            }
            const double mag = std::tan(0.25 * sweep);
            newBulge = (offsets[i].bulge >= 0.0) ? mag : -mag;
        }
        newVerts.push_back(GePolylineVertex{local.x, local.y, newBulge});
    }

    return GePolyline2d(std::move(newVerts), closed, n, poly.elevation());
}

std::optional<GeLine3d> GeOffset::offsetToward(const GeLine3d& line,
                                               const GePoint3d& sidePoint,
                                               double distance,
                                               const GeVector3d& planeNormal,
                                               const GeTol& tol) noexcept
{
    const auto dir = offsetDir(line.direction, planeNormal, tol);
    if (!dir)
    {
        return std::nullopt;
    }
    const double s = (sidePoint - line.origin).dot(*dir);
    const double signedDist = (s >= 0.0) ? std::fabs(distance) : -std::fabs(distance);
    return offset(line, signedDist, planeNormal, tol);
}

std::optional<GeRay3d> GeOffset::offsetToward(const GeRay3d& ray,
                                              const GePoint3d& sidePoint,
                                              double distance,
                                              const GeVector3d& planeNormal,
                                              const GeTol& tol) noexcept
{
    const auto dir = offsetDir(ray.direction, planeNormal, tol);
    if (!dir)
    {
        return std::nullopt;
    }
    const double s = (sidePoint - ray.origin).dot(*dir);
    const double signedDist = (s >= 0.0) ? std::fabs(distance) : -std::fabs(distance);
    return offset(ray, signedDist, planeNormal, tol);
}

std::optional<GeLineSeg3d> GeOffset::offsetToward(const GeLineSeg3d& seg,
                                                  const GePoint3d& sidePoint,
                                                  double distance,
                                                  const GeVector3d& planeNormal,
                                                  const GeTol& tol) noexcept
{
    const auto dir = offsetDir(seg.direction(tol), planeNormal, tol);
    if (!dir)
    {
        return std::nullopt;
    }
    const double s = (sidePoint - seg.startPoint).dot(*dir);
    const double signedDist = (s >= 0.0) ? std::fabs(distance) : -std::fabs(distance);
    return offset(seg, signedDist, planeNormal, tol);
}

std::optional<GeCircle3d> GeOffset::offsetToward(const GeCircle3d& circle,
                                                 const GePoint3d& sidePoint,
                                                 double distance,
                                                 const GeTol& tol) noexcept
{
    const GeVector3d rel = (sidePoint - circle.center) - circle.normal * (sidePoint - circle.center).dot(circle.normal);
    const double signedDist = (rel.length() >= circle.radius) ? std::fabs(distance) : -std::fabs(distance);
    return offset(circle, signedDist, tol);
}

std::optional<GeCircArc3d> GeOffset::offsetToward(const GeCircArc3d& arc,
                                                  const GePoint3d& sidePoint,
                                                  double distance,
                                                  const GeTol& tol) noexcept
{
    const GeVector3d rel = (sidePoint - arc.center) - arc.normal * (sidePoint - arc.center).dot(arc.normal);
    const double signedDist = (rel.length() >= arc.radius) ? std::fabs(distance) : -std::fabs(distance);
    return offset(arc, signedDist, tol);
}

std::optional<GePolyline2d> GeOffset::offsetToward(const GePolyline2d& poly,
                                                   const GePoint3d& sidePoint,
                                                   double distance,
                                                   const GeTol& tol)
{
    if (poly.segmentCount() == 0)
    {
        return std::nullopt;
    }
    const double absD = std::fabs(distance);
    const auto pos = offset(poly, absD, tol);
    const auto neg = offset(poly, -absD, tol);
    if (pos && neg)
    {
        return (pos->distanceTo(sidePoint) <= neg->distanceTo(sidePoint)) ? pos : neg;
    }
    return pos ? pos : neg;
}
