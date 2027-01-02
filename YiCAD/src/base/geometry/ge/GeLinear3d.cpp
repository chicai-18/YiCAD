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

/// @file GeLinear3d.cpp
/// @brief 3D 纯值线性曲线实现

#include "GeLinear3d.h"

#include <algorithm>

#include "GeMatrix3d.h"

// ---------------------------------------------------------------------------
// GeLine3d
// ---------------------------------------------------------------------------

GeLine3d::GeLine3d(const GePoint3d& pt, const GeVector3d& dir) noexcept
    : origin(pt)
    , direction(dir.normalized())
{
}

std::optional<GeLine3d> GeLine3d::fromTwoPoints(const GePoint3d& p1,
                                                const GePoint3d& p2,
                                                const GeTol& tol) noexcept
{
    const std::optional<GeVector3d> d = (p2 - p1).tryNormalized(tol);
    if (!d)
    {
        return std::nullopt;
    }
    return GeLine3d(p1, *d);
}

bool GeLine3d::isValid(const GeTol& tol) const noexcept
{
    return !direction.isZeroLength(tol);
}

GePoint3d GeLine3d::pointAtParam(double t) const noexcept
{
    return origin + direction * t;
}

double GeLine3d::projectedParam(const GePoint3d& pt) const noexcept
{
    const double lenSq = direction.lengthSq();
    if (lenSq <= GeTol::defaultTol().equalVectorSq())
    {
        return 0.0;
    }
    return (pt - origin).dot(direction) / lenSq;
}

std::optional<double> GeLine3d::paramAtPoint(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    if (!isValid(tol))
    {
        return std::nullopt;
    }
    const double t = projectedParam(pt);
    if (pointAtParam(t).distanceTo(pt) <= tol.equalPoint)
    {
        return t;
    }
    return std::nullopt;
}

GePoint3d GeLine3d::closestPointTo(const GePoint3d& pt) const noexcept
{
    return pointAtParam(projectedParam(pt));
}

double GeLine3d::distanceTo(const GePoint3d& pt) const noexcept
{
    return closestPointTo(pt).distanceTo(pt);
}

bool GeLine3d::isOn(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    return paramAtPoint(pt, tol).has_value();
}

std::optional<GeLine3d> GeLine3d::transformBy(const GeMatrix3d& xform, const GeTol& tol) const noexcept
{
    const std::optional<GeVector3d> d = xform.transformVector(direction).tryNormalized(tol);
    if (!d)
    {
        return std::nullopt;
    }
    return GeLine3d(xform.transformPoint(origin), *d);
}

// ---------------------------------------------------------------------------
// GeRay3d
// ---------------------------------------------------------------------------

GeRay3d::GeRay3d(const GePoint3d& startPt, const GeVector3d& dir) noexcept
    : origin(startPt)
    , direction(dir.normalized())
{
}

std::optional<GeRay3d> GeRay3d::fromTwoPoints(const GePoint3d& startPt,
                                              const GePoint3d& throughPt,
                                              const GeTol& tol) noexcept
{
    const std::optional<GeVector3d> d = (throughPt - startPt).tryNormalized(tol);
    if (!d)
    {
        return std::nullopt;
    }
    return GeRay3d(startPt, *d);
}

bool GeRay3d::isValid(const GeTol& tol) const noexcept
{
    return !direction.isZeroLength(tol);
}

GePoint3d GeRay3d::pointAtParam(double t) const noexcept
{
    return origin + direction * t;
}

double GeRay3d::projectedParam(const GePoint3d& pt) const noexcept
{
    const double lenSq = direction.lengthSq();
    if (lenSq <= GeTol::defaultTol().equalVectorSq())
    {
        return 0.0;
    }
    return (pt - origin).dot(direction) / lenSq;
}

std::optional<double> GeRay3d::paramAtPoint(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    if (!isValid(tol))
    {
        return std::nullopt;
    }
    const double t = projectedParam(pt);
    if (t < -tol.equalPoint)
    {
        return std::nullopt;
    }
    const double clampedT = (t < 0.0) ? 0.0 : t;
    if (pointAtParam(clampedT).distanceTo(pt) <= tol.equalPoint)
    {
        return clampedT;
    }
    return std::nullopt;
}

GePoint3d GeRay3d::closestPointTo(const GePoint3d& pt) const noexcept
{
    const double t = (std::max)(0.0, projectedParam(pt));
    return pointAtParam(t);
}

double GeRay3d::distanceTo(const GePoint3d& pt) const noexcept
{
    return closestPointTo(pt).distanceTo(pt);
}

bool GeRay3d::isOn(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    return paramAtPoint(pt, tol).has_value();
}

std::optional<GeRay3d> GeRay3d::transformBy(const GeMatrix3d& xform, const GeTol& tol) const noexcept
{
    const std::optional<GeVector3d> d = xform.transformVector(direction).tryNormalized(tol);
    if (!d)
    {
        return std::nullopt;
    }
    return GeRay3d(xform.transformPoint(origin), *d);
}

// ---------------------------------------------------------------------------
// GeLineSeg3d
// ---------------------------------------------------------------------------

bool GeLineSeg3d::isValid(const GeTol& tol) const noexcept
{
    return startPoint.distanceTo(endPoint) > tol.equalPoint;
}

GeVector3d GeLineSeg3d::direction(const GeTol& tol) const noexcept
{
    return (endPoint - startPoint).normalized(tol);
}

double GeLineSeg3d::length() const noexcept
{
    return startPoint.distanceTo(endPoint);
}

GePoint3d GeLineSeg3d::midPoint() const noexcept
{
    return startPoint.midPoint(endPoint);
}

GePoint3d GeLineSeg3d::pointAtParam(double t) const noexcept
{
    return startPoint.lerp(endPoint, t);
}

std::optional<double> GeLineSeg3d::paramAtPoint(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    const GeVector3d seg = endPoint - startPoint;
    const double lenSq = seg.lengthSq();
    if (lenSq <= tol.equalPointSq())
    {
        if (pt.isEqualTo(startPoint, tol))
        {
            return 0.0;
        }
        return std::nullopt;
    }
    const double len = std::sqrt(lenSq);
    const double t = (pt - startPoint).dot(seg) / lenSq;
    const double paramTol = tol.equalPoint / len;
    if (t < -paramTol || t > 1.0 + paramTol)
    {
        return std::nullopt;
    }
    const double clampedT = std::clamp(t, 0.0, 1.0);
    if (pointAtParam(clampedT).distanceTo(pt) <= tol.equalPoint)
    {
        return clampedT;
    }
    return std::nullopt;
}

GePoint3d GeLineSeg3d::closestPointTo(const GePoint3d& pt, bool bounded) const noexcept
{
    const GeVector3d seg = endPoint - startPoint;
    const double lenSq = seg.lengthSq();
    if (lenSq <= GeTol::defaultTol().equalPointSq())
    {
        return startPoint;
    }
    double t = (pt - startPoint).dot(seg) / lenSq;
    if (bounded)
    {
        t = std::clamp(t, 0.0, 1.0);
    }
    return pointAtParam(t);
}

double GeLineSeg3d::distanceTo(const GePoint3d& pt, bool bounded) const noexcept
{
    return closestPointTo(pt, bounded).distanceTo(pt);
}

bool GeLineSeg3d::isOn(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    return paramAtPoint(pt, tol).has_value();
}

GeBox3d GeLineSeg3d::boundingBox() const noexcept
{
    return GeBox3d(startPoint, endPoint);
}

GeLineSeg3d GeLineSeg3d::transformBy(const GeMatrix3d& xform) const noexcept
{
    return GeLineSeg3d(xform.transformPoint(startPoint), xform.transformPoint(endPoint));
}
