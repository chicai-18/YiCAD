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

/// @file GeVectorSolutions.cpp
/// @brief 3D 纯值多解点集类型实现

#include "GeVectorSolutions.h"

#include <algorithm>
#include <cmath>
#include <ostream>

#include "Datamodel.h"
#include "GeMatrix3d.h"
#include "KDTree.h"

GeVectorSolutions::GeVectorSolutions(const std::vector<GePoint3d>& points)
    : m_points(points)
{
}

GeVectorSolutions::GeVectorSolutions(std::vector<GePoint3d>&& points) noexcept
    : m_points(std::move(points))
{
}

GeVectorSolutions::GeVectorSolutions(std::initializer_list<GePoint3d> init)
    : m_points(init)
{
}

GeVectorSolutions::GeVectorSolutions(int count)
{
    if (count > 0)
    {
        alloc(static_cast<std::size_t>(count));
    }
}

void GeVectorSolutions::alloc(std::size_t count)
{
    m_points.assign(count, GePoint3d::origin());
    m_tangent = false;
}

void GeVectorSolutions::clear() noexcept
{
    m_points.clear();
    m_tangent = false;
}

void GeVectorSolutions::reserve(std::size_t capacity)
{
    m_points.reserve(capacity);
}

void GeVectorSolutions::resize(std::size_t n)
{
    m_points.resize(n);
}

std::optional<GePoint3d> GeVectorSolutions::get(std::size_t i) const noexcept
{
    if (i < m_points.size())
    {
        return m_points[i];
    }
    return std::nullopt;
}

void GeVectorSolutions::set(std::size_t i, const GePoint3d& pt)
{
    if (i >= m_points.size())
    {
        m_points.resize(i + 1);
    }
    m_points[i] = pt;
}

void GeVectorSolutions::push_back(const GePoint3d& pt)
{
    m_points.push_back(pt);
}

GeVectorSolutions& GeVectorSolutions::push_back(const GeVectorSolutions& other)
{
    m_points.insert(m_points.end(), other.m_points.begin(), other.m_points.end());
    return *this;
}

void GeVectorSolutions::removeAt(std::size_t i)
{
    if (i < m_points.size())
    {
        m_points.erase(m_points.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

std::optional<GePoint3d> GeVectorSolutions::getClosest(const GePoint3d& coord,
                                                       double* dist,
                                                       std::size_t* index) const noexcept
{
    double curMinDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> closest;
    for (std::size_t i = 0; i < m_points.size(); ++i)
    {
        const double d = coord.distanceSqTo(m_points[i]);
        if (d < curMinDist)
        {
            closest = m_points[i];
            curMinDist = d;
            if (index != nullptr)
            {
                *index = i;
            }
        }
    }
    if (dist != nullptr)
    {
        *dist = closest.has_value() ? std::sqrt(curMinDist) : DM_MAXDOUBLE;
    }
    return closest;
}

double GeVectorSolutions::getClosestDistance(const GePoint3d& coord, int counts) const noexcept
{
    double minDistSq = DM_MAXDOUBLE;
    const int limit = counts < 0
        ? static_cast<int>(m_points.size())
        : std::min(counts, static_cast<int>(m_points.size()));
    for (int i = 0; i < limit; ++i)
    {
        const double d = coord.distanceSqTo(m_points[static_cast<std::size_t>(i)]);
        if (d < minDistSq)
        {
            minDistSq = d;
        }
    }
    return minDistSq < DM_MAXDOUBLE ? std::sqrt(minDistSq) : DM_MAXDOUBLE;
}

void GeVectorSolutions::transformBy(const GeMatrix3d& xform) noexcept
{
    for (GePoint3d& p : m_points)
    {
        p.transformBy(xform);
    }
}

void GeVectorSolutions::move(const GeVector3d& offset) noexcept
{
    for (GePoint3d& p : m_points)
    {
        p += offset;
    }
}

void GeVectorSolutions::rotate(double angleRad, const GePoint3d& center) noexcept
{
    const GeMatrix3d m = GeMatrix3d::rotationZ(angleRad, center);
    transformBy(m);
}

void GeVectorSolutions::rotate(const GePoint3d& center, const GeVector3d& angleVector) noexcept
{
    if (angleVector.isZeroLength())
    {
        return;
    }
    rotate(angleVector.angle2d(), center);
}

void GeVectorSolutions::scale(const GePoint3d& center, const GeVector3d& factor) noexcept
{
    const double sz = std::abs(factor.z) > 0.0 ? factor.z : 1.0;
    transformBy(GeMatrix3d::scaling(factor.x, factor.y, sz, center));
}

void GeVectorSolutions::scale(const GeVector3d& factor) noexcept
{
    scale(GePoint3d::kOrigin, factor);
}

void GeVectorSolutions::distinct(double tol)
{
    if (m_points.size() <= 1)
    {
        return;
    }
    const double tolSq = tol * tol;
    KDTree<GePoint3d> tree(m_points);
    std::vector<bool> removed(m_points.size(), false);
    std::vector<GePoint3d> result;
    result.reserve(m_points.size());

    for (std::size_t i = 0; i < m_points.size(); ++i)
    {
        if (removed[i])
        {
            continue;
        }
        const GePoint3d pt = m_points[i];
        result.push_back(pt);
        const std::vector<std::size_t> neighbors = tree.getPointsWithinCube(pt, tol);
        for (const std::size_t idx : neighbors)
        {
            if (idx > i && !removed[idx] && pt.distanceSqTo(m_points[idx]) <= tolSq)
            {
                removed[idx] = true;
            }
        }
    }
    m_points = std::move(result);
}

GeVectorSolutions GeVectorSolutions::flipXY() const
{
    GeVectorSolutions ret;
    ret.m_points.reserve(m_points.size());
    for (const GePoint3d& p : m_points)
    {
        ret.m_points.emplace_back(p.y, p.x, p.z);
    }
    ret.m_tangent = m_tangent;
    return ret;
}

std::ostream& operator<<(std::ostream& os, const GeVectorSolutions& s)
{
    for (const GePoint3d& p : s.m_points)
    {
        os << "(" << p.x << ", " << p.y << ", " << p.z << ") ";
    }
    os << " m_tangent: " << static_cast<int>(s.m_tangent) << "\n";
    return os;
}
