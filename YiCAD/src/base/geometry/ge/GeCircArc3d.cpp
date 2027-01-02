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

/// @file GeCircArc3d.cpp
/// @brief 3D 纯值圆与圆弧实现

#include "GeCircArc3d.h"

#include <algorithm>
#include <cmath>

#include "GeMatrix3d.h"

namespace
{
/// @brief 计算三点外接圆心与半径，失败返回 false
bool circumcircle3d(const GePoint3d& p1,
                    const GePoint3d& p2,
                    const GePoint3d& p3,
                    const GeTol& tol,
                    GePoint3d& outCenter,
                    GeVector3d& outNormal,
                    double& outRadius) noexcept
{
    const GeVector3d a = p2 - p1;
    const GeVector3d b = p3 - p1;
    const GeVector3d axb = a.cross(b);
    const double axbLenSq = axb.lengthSq();
    if (axbLenSq <= tol.equalPointSq() * tol.equalVectorSq())
    {
        return false;
    }
    const double axbLen = std::sqrt(axbLenSq);
    outNormal = axb * (1.0 / axbLen);

    // 外接圆心闭式公式：c = p1 + (|b|^2 * (a×b)×a + |a|^2 * b×(a×b)) / (2 * |a×b|^2)
    const double aLenSq = a.lengthSq();
    const double bLenSq = b.lengthSq();
    const GeVector3d num = axb.cross(a) * bLenSq + b.cross(axb) * aLenSq;
    const GeVector3d offset = num * (1.0 / (2.0 * axbLenSq));
    outCenter = p1 + offset;
    outRadius = offset.length();
    return outRadius > tol.equalPoint;
}
} // namespace

// ---------------------------------------------------------------------------
// GeCircle3d
// ---------------------------------------------------------------------------

GeCircle3d::GeCircle3d(const GePoint3d& centerPt, double r, const GeVector3d& n) noexcept
    : center(centerPt)
    , normal(n.tryNormalized().value_or(GeVector3d::kZAxis))
    , radius(r)
{
}

std::optional<GeCircle3d> GeCircle3d::fromThreePoints(const GePoint3d& p1,
                                                      const GePoint3d& p2,
                                                      const GePoint3d& p3,
                                                      const GeTol& tol) noexcept
{
    GePoint3d c;
    GeVector3d n;
    double r = 0.0;
    if (!circumcircle3d(p1, p2, p3, tol, c, n, r))
    {
        return std::nullopt;
    }
    return GeCircle3d(c, r, n);
}

bool GeCircle3d::isValid(const GeTol& tol) const noexcept
{
    return radius > tol.equalPoint && !normal.isZeroLength(tol);
}

GeVector3d GeCircle3d::refAxis() const noexcept
{
    GeVector3d x, y, z;
    GeVector3d::arbitraryAxisBasis(normal, x, y, z);
    return x;
}

GeVector3d GeCircle3d::yAxis() const noexcept
{
    return normal.cross(refAxis());
}

GePoint3d GeCircle3d::pointAtParam(double t) const noexcept
{
    const GeVector3d u = refAxis();
    const GeVector3d v = normal.cross(u);
    return center + u * (radius * std::cos(t)) + v * (radius * std::sin(t));
}

GeVector3d GeCircle3d::firstDeriv(double t) const noexcept
{
    const GeVector3d u = refAxis();
    const GeVector3d v = normal.cross(u);
    return u * (-radius * std::sin(t)) + v * (radius * std::cos(t));
}

double GeCircle3d::angleOfPoint(const GePoint3d& pt) const noexcept
{
    const GeVector3d u = refAxis();
    const GeVector3d v = normal.cross(u);
    const GeVector3d d = pt - center;
    return geNormalizeAngle(std::atan2(d.dot(v), d.dot(u)));
}

std::optional<double> GeCircle3d::paramAtPoint(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    if (!isValid(tol))
    {
        return std::nullopt;
    }
    const double t = angleOfPoint(pt);
    if (pointAtParam(t).distanceTo(pt) <= tol.equalPoint)
    {
        return t;
    }
    return std::nullopt;
}

GePoint3d GeCircle3d::closestPointTo(const GePoint3d& pt) const noexcept
{
    const GeVector3d proj = (pt - center) - normal * (pt - center).dot(normal);
    const std::optional<GeVector3d> dir = proj.tryNormalized();
    if (!dir)
    {
        return center + refAxis() * radius;
    }
    return center + (*dir) * radius;
}

double GeCircle3d::distanceTo(const GePoint3d& pt) const noexcept
{
    return closestPointTo(pt).distanceTo(pt);
}

bool GeCircle3d::isOn(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    return paramAtPoint(pt, tol).has_value();
}

GeBox3d GeCircle3d::boundingBox() const noexcept
{
    if (radius <= 0.0)
    {
        return GeBox3d(center, center);
    }
    // 3D 圆在各坐标轴方向上的精确半跨度：R * sqrt(1 - n_i^2)
    const double dx = radius * std::sqrt((std::max)(0.0, 1.0 - normal.x * normal.x));
    const double dy = radius * std::sqrt((std::max)(0.0, 1.0 - normal.y * normal.y));
    const double dz = radius * std::sqrt((std::max)(0.0, 1.0 - normal.z * normal.z));
    return GeBox3d(GePoint3d(center.x - dx, center.y - dy, center.z - dz),
                   GePoint3d(center.x + dx, center.y + dy, center.z + dz));
}

std::optional<GeCircle3d> GeCircle3d::transformBy(const GeMatrix3d& xform,
                                                  const GeTol& tol) const noexcept
{
    double scale = 1.0;
    if (!xform.isPlanarSimilarity(normal, &scale, tol))
    {
        return std::nullopt;
    }
    const GeVector3d newNormal = xform.transformNormal(normal);
    if (newNormal.isZeroLength(tol))
    {
        return std::nullopt;
    }
    return GeCircle3d(xform.transformPoint(center), radius * scale, newNormal);
}

// ---------------------------------------------------------------------------
// GeCircArc3d
// ---------------------------------------------------------------------------

GeCircArc3d::GeCircArc3d(const GePoint3d& centerPt,
                         double r,
                         double startAng,
                         double endAng,
                         const GeVector3d& n) noexcept
    : center(centerPt)
    , normal(n.tryNormalized().value_or(GeVector3d::kZAxis))
    , radius(r)
    , startAngle(startAng)
    , endAngle(endAng)
{
    GeVector3d x, y, z;
    GeVector3d::arbitraryAxisBasis(normal, x, y, z);
    refVec = x;
    if (endAngle < startAngle)
    {
        endAngle += kGeTwoPi;
    }
}

GeCircArc3d::GeCircArc3d(const GePoint3d& centerPt,
                         const GeVector3d& n,
                         const GeVector3d& refAxis,
                         double r,
                         double startAng,
                         double endAng) noexcept
    : center(centerPt)
    , normal(n.tryNormalized().value_or(GeVector3d::kZAxis))
    , radius(r)
    , startAngle(startAng)
    , endAngle(endAng)
{
    GeVector3d projRef = refAxis - normal * refAxis.dot(normal);
    if (!projRef.normalize())
    {
        GeVector3d x, y, z;
        GeVector3d::arbitraryAxisBasis(normal, x, y, z);
        refVec = x;
    }
    else
    {
        refVec = projRef;
    }
    if (endAngle < startAngle)
    {
        endAngle += kGeTwoPi;
    }
}

std::optional<GeCircArc3d> GeCircArc3d::fromThreePoints(const GePoint3d& p1,
                                                        const GePoint3d& p2,
                                                        const GePoint3d& p3,
                                                        const GeTol& tol) noexcept
{
    GePoint3d c;
    GeVector3d n;
    double r = 0.0;
    if (!circumcircle3d(p1, p2, p3, tol, c, n, r))
    {
        return std::nullopt;
    }
    const GeVector3d ref = (p1 - c).normalized(tol);
    const GeVector3d y = n.cross(ref);
    const GeVector3d d3 = p3 - c;
    double endAng = geNormalizeAngle(std::atan2(d3.dot(y), d3.dot(ref)));
    if (endAng <= tol.equalAngle)
    {
        endAng = kGeTwoPi;
    }
    return GeCircArc3d(c, n, ref, r, 0.0, endAng);
}

std::optional<GeCircArc3d> GeCircArc3d::fromStartEndBulge(const GePoint3d& startPt,
                                                          const GePoint3d& endPt,
                                                          double bulge,
                                                          const GeVector3d& n,
                                                          const GeTol& tol) noexcept
{
    if (std::fabs(bulge) <= tol.equalVector)
    {
        return std::nullopt;
    }
    const GeVector3d chord = endPt - startPt;
    const double chordLen = chord.length();
    if (chordLen <= tol.equalPoint)
    {
        return std::nullopt;
    }
    GeVector3d arcNormal = n.tryNormalized().value_or(GeVector3d::kZAxis);
    double absBulge = std::fabs(bulge);
    if (bulge < 0.0)
    {
        arcNormal = -arcNormal;
    }

    const double sweep = 4.0 * std::atan(absBulge);
    const double sinHalf = std::sin(0.5 * sweep);
    if (std::fabs(sinHalf) <= tol.equalVector)
    {
        return std::nullopt;
    }
    const double radius = chordLen / (2.0 * sinHalf);
    const double h = radius * std::cos(0.5 * sweep);

    const GeVector3d chordDir = chord * (1.0 / chordLen);
    // 绕 arcNormal 逆时针扫过 sweep：圆心在 chordDir 左侧（arcNormal × chordDir）
    const GeVector3d left = arcNormal.cross(chordDir);
    const GePoint3d mid = startPt.midPoint(endPt);
    const GePoint3d center = mid + left * h;
    const GeVector3d ref = (startPt - center).normalized(tol);
    return GeCircArc3d(center, arcNormal, ref, radius, 0.0, sweep);
}

bool GeCircArc3d::isValid(const GeTol& tol) const noexcept
{
    return radius > tol.equalPoint && !normal.isZeroLength(tol) && !refVec.isZeroLength(tol)
        && sweepAngle() >= -tol.equalAngle;
}

bool GeCircArc3d::isClosed(const GeTol& tol) const noexcept
{
    return sweepAngle() >= kGeTwoPi - tol.equalAngle;
}

double GeCircArc3d::bulge() const noexcept
{
    return std::tan(0.25 * sweepAngle());
}

GePoint3d GeCircArc3d::pointAtParam(double t) const noexcept
{
    const GeVector3d v = yAxis();
    return center + refVec * (radius * std::cos(t)) + v * (radius * std::sin(t));
}

GeVector3d GeCircArc3d::firstDeriv(double t) const noexcept
{
    const GeVector3d v = yAxis();
    return refVec * (-radius * std::sin(t)) + v * (radius * std::cos(t));
}

double GeCircArc3d::angleOfPoint(const GePoint3d& pt) const noexcept
{
    const GeVector3d v = yAxis();
    const GeVector3d d = pt - center;
    const double raw = std::atan2(d.dot(v), d.dot(refVec));
    return startAngle + geNormalizeAngle(raw - startAngle);
}

std::optional<double> GeCircArc3d::paramAtPoint(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    if (!isValid(tol))
    {
        return std::nullopt;
    }
    const double t = angleOfPoint(pt);
    const double angTol = (radius > tol.equalPoint) ? (std::max)(tol.equalAngle, tol.equalPoint / radius) : tol.equalAngle;
    if (!geIsAngleInRange(t, startAngle, endAngle, angTol))
    {
        return std::nullopt;
    }
    if (pointAtParam(t).distanceTo(pt) <= tol.equalPoint)
    {
        return t;
    }
    return std::nullopt;
}

GePoint3d GeCircArc3d::closestPointTo(const GePoint3d& pt, bool bounded) const noexcept
{
    const GeVector3d proj = (pt - center) - normal * (pt - center).dot(normal);
    if (proj.isZeroLength())
    {
        return startPoint();
    }
    const double ang = angleOfPoint(pt);
    if (!bounded || geIsAngleInRange(ang, startAngle, endAngle))
    {
        return pointAtParam(ang);
    }
    const GePoint3d sp = startPoint();
    const GePoint3d ep = endPoint();
    return (pt.distanceSqTo(sp) <= pt.distanceSqTo(ep)) ? sp : ep;
}

double GeCircArc3d::distanceTo(const GePoint3d& pt, bool bounded) const noexcept
{
    return closestPointTo(pt, bounded).distanceTo(pt);
}

bool GeCircArc3d::isOn(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    return paramAtPoint(pt, tol).has_value();
}

GeBox3d GeCircArc3d::boundingBox() const noexcept
{
    GeBox3d box;
    box.addPoint(startPoint());
    box.addPoint(endPoint());
    if (radius <= 0.0)
    {
        return box;
    }
    const GeVector3d v = yAxis();
    for (int axis = 0; axis < 3; ++axis)
    {
        const double uk = refVec[axis];
        const double vk = v[axis];
        if (std::fabs(uk) < 1.0e-15 && std::fabs(vk) < 1.0e-15)
        {
            continue;
        }
        // d/dt (u_k cos t + v_k sin t) = 0 => tan t = v_k / u_k
        const double t1 = std::atan2(vk, uk);
        const double t2 = t1 + kGePi;
        if (geIsAngleInRange(t1, startAngle, endAngle))
        {
            box.addPoint(pointAtParam(t1));
        }
        if (geIsAngleInRange(t2, startAngle, endAngle))
        {
            box.addPoint(pointAtParam(t2));
        }
    }
    return box;
}

GeCircArc3d GeCircArc3d::reversed() const noexcept
{
    const GeVector3d newNormal = -normal;
    const GeVector3d newRef = refVec;
    // 在 -normal 坐标系中，新 y 轴为 -yAxis，因此原角度 t 对应 -t
    const double newStart = -endAngle;
    const double newEnd = -startAngle;
    return GeCircArc3d(center, newNormal, newRef, radius, newStart, newEnd);
}

std::optional<GeCircArc3d> GeCircArc3d::transformBy(const GeMatrix3d& xform,
                                                    const GeTol& tol) const noexcept
{
    double scale = 1.0;
    if (!xform.isPlanarSimilarity(normal, &scale, tol))
    {
        return std::nullopt;
    }
    const GeVector3d tu = xform.transformVector(refVec);
    const GeVector3d tv = xform.transformVector(yAxis());
    const std::optional<GeVector3d> newRef = tu.tryNormalized(tol);
    const std::optional<GeVector3d> newY = tv.tryNormalized(tol);
    if (!newRef || !newY)
    {
        return std::nullopt;
    }
    const std::optional<GeVector3d> newNormal = newRef->cross(*newY).tryNormalized(tol);
    if (!newNormal)
    {
        return std::nullopt;
    }
    // 镜像时 newNormal = newRef × newY 自动翻转，起点/终点/参数映射完全保持不变
    return GeCircArc3d(xform.transformPoint(center), *newNormal, *newRef, radius * scale, startAngle, endAngle);
}
