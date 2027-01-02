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

/// @file GePlane.cpp
/// @brief 3D 纯数学平面类型实现

#include "GePlane.h"

#include <cmath>

#include "GeMatrix3d.h"

GePlane::GePlane(const GePoint3d& origin, const GeVector3d& normal) noexcept
    : m_origin(origin)
    , m_normal(normal)
{
    if (!m_normal.normalize())
    {
        m_normal = GeVector3d::kZAxis;
    }
}

GePlane::GePlane(const GePoint3d& origin, const GeVector3d& uAxis, const GeVector3d& vAxis) noexcept
    : m_origin(origin)
    , m_normal(uAxis.cross(vAxis))
{
    if (!m_normal.normalize())
    {
        m_normal = GeVector3d::kZAxis;
    }
}

std::optional<GePlane> GePlane::fromThreePoints(const GePoint3d& p1,
                                                const GePoint3d& p2,
                                                const GePoint3d& p3,
                                                const GeTol& tol) noexcept
{
    const GeVector3d u = p2 - p1;
    const GeVector3d v = p3 - p1;
    const GeVector3d c = u.cross(v);
    if (c.length() <= tol.equalVector * tol.equalPoint)
    {
        return std::nullopt;
    }
    const std::optional<GeVector3d> n = c.tryNormalized(tol);
    if (!n)
    {
        return std::nullopt;
    }
    return GePlane(p1, *n);
}

GePlane GePlane::fromNormalAndElevation(const GeVector3d& normal, double elevation) noexcept
{
    const GeVector3d unitN = normal.tryNormalized().value_or(GeVector3d::kZAxis);
    return GePlane(GePoint3d::kOrigin + unitN * elevation, unitN);
}

double GePlane::signedDistanceTo(const GePoint3d& pt) const noexcept
{
    return (pt - m_origin).dot(m_normal);
}

double GePlane::distanceTo(const GePoint3d& pt) const noexcept
{
    return std::fabs(signedDistanceTo(pt));
}

bool GePlane::contains(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    return distanceTo(pt) <= tol.equalPoint;
}

GePoint3d GePlane::closestPointTo(const GePoint3d& pt) const noexcept
{
    return projectPoint(pt);
}

GePoint3d GePlane::projectPoint(const GePoint3d& pt) const noexcept
{
    return pt - m_normal * signedDistanceTo(pt);
}

GeVector3d GePlane::projectVector(const GeVector3d& v) const noexcept
{
    return v - m_normal * v.dot(m_normal);
}

GePoint3d GePlane::mirrorPoint(const GePoint3d& pt) const noexcept
{
    return pt - m_normal * (2.0 * signedDistanceTo(pt));
}

GeVector3d GePlane::mirrorVector(const GeVector3d& v) const noexcept
{
    return v - m_normal * (2.0 * v.dot(m_normal));
}

bool GePlane::isParallelTo(const GePlane& other, const GeTol& tol) const noexcept
{
    return m_normal.isParallelTo(other.m_normal, tol);
}

bool GePlane::isCoplanarTo(const GePlane& other, const GeTol& tol) const noexcept
{
    return isParallelTo(other, tol) && contains(other.m_origin, tol);
}

bool GePlane::isPerpendicularTo(const GePlane& other, const GeTol& tol) const noexcept
{
    return m_normal.isPerpendicularTo(other.m_normal, tol);
}

void GePlane::getCoordinateSystem(GePoint3d& outOrigin, GeVector3d& outXAxis, GeVector3d& outYAxis) const noexcept
{
    GeVector3d outZ;
    GeVector3d::arbitraryAxisBasis(m_normal, outXAxis, outYAxis, outZ);
    outOrigin = m_origin;
}

GePlane& GePlane::transformBy(const GeMatrix3d& xform) noexcept
{
    m_origin = xform.transformPoint(m_origin);
    const GeVector3d n = xform.transformNormal(m_normal);
    m_normal = n.isZeroLength() ? GeVector3d::kZAxis : n;
    return *this;
}

bool GePlane::isEqualTo(const GePlane& other, const GeTol& tol) const noexcept
{
    return m_normal.isCodirectionalTo(other.m_normal, tol) && contains(other.m_origin, tol);
}
