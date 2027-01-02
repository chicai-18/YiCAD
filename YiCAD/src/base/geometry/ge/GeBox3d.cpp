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

/// @file GeBox3d.cpp
/// @brief 3D 轴对齐包围盒实现

#include "GeBox3d.h"

#include <algorithm>

#include "GeMatrix3d.h"

GeBox3d::GeBox3d(const GePoint3d& p1, const GePoint3d& p2) noexcept
    : m_min((std::min)(p1.x, p2.x), (std::min)(p1.y, p2.y), (std::min)(p1.z, p2.z))
    , m_max((std::max)(p1.x, p2.x), (std::max)(p1.y, p2.y), (std::max)(p1.z, p2.z))
    , m_empty(false)
{
}

GePoint3d GeBox3d::center() const noexcept
{
    if (m_empty)
    {
        return GePoint3d::kOrigin;
    }
    return m_min.midPoint(m_max);
}

GeVector3d GeBox3d::size() const noexcept
{
    if (m_empty)
    {
        return GeVector3d::kZero;
    }
    return m_max - m_min;
}

double GeBox3d::diagonalLength() const noexcept
{
    return m_empty ? 0.0 : m_min.distanceTo(m_max);
}

GeBox3d& GeBox3d::addPoint(const GePoint3d& pt) noexcept
{
    if (m_empty)
    {
        m_min = pt;
        m_max = pt;
        m_empty = false;
        return *this;
    }
    m_min.x = (std::min)(m_min.x, pt.x);
    m_min.y = (std::min)(m_min.y, pt.y);
    m_min.z = (std::min)(m_min.z, pt.z);
    m_max.x = (std::max)(m_max.x, pt.x);
    m_max.y = (std::max)(m_max.y, pt.y);
    m_max.z = (std::max)(m_max.z, pt.z);
    return *this;
}

GeBox3d& GeBox3d::merge(const GeBox3d& other) noexcept
{
    if (other.m_empty)
    {
        return *this;
    }
    if (m_empty)
    {
        *this = other;
        return *this;
    }
    m_min.x = (std::min)(m_min.x, other.m_min.x);
    m_min.y = (std::min)(m_min.y, other.m_min.y);
    m_min.z = (std::min)(m_min.z, other.m_min.z);
    m_max.x = (std::max)(m_max.x, other.m_max.x);
    m_max.y = (std::max)(m_max.y, other.m_max.y);
    m_max.z = (std::max)(m_max.z, other.m_max.z);
    return *this;
}

GeBox3d GeBox3d::merged(const GeBox3d& other) const noexcept
{
    GeBox3d copy(*this);
    copy.merge(other);
    return copy;
}

GeBox3d& GeBox3d::expand(double margin) noexcept
{
    if (m_empty)
    {
        return *this;
    }
    m_min.x -= margin;
    m_min.y -= margin;
    m_min.z -= margin;
    m_max.x += margin;
    m_max.y += margin;
    m_max.z += margin;
    if (m_min.x > m_max.x || m_min.y > m_max.y || m_min.z > m_max.z)
    {
        reset();
    }
    return *this;
}

bool GeBox3d::contains(const GePoint3d& pt, double tol) const noexcept
{
    if (m_empty)
    {
        return false;
    }
    return pt.x >= m_min.x - tol && pt.x <= m_max.x + tol
        && pt.y >= m_min.y - tol && pt.y <= m_max.y + tol
        && pt.z >= m_min.z - tol && pt.z <= m_max.z + tol;
}

bool GeBox3d::contains(const GeBox3d& other, double tol) const noexcept
{
    if (m_empty || other.m_empty)
    {
        return false;
    }
    return other.m_min.x >= m_min.x - tol && other.m_max.x <= m_max.x + tol
        && other.m_min.y >= m_min.y - tol && other.m_max.y <= m_max.y + tol
        && other.m_min.z >= m_min.z - tol && other.m_max.z <= m_max.z + tol;
}

bool GeBox3d::contains2d(const GePoint3d& pt, double tol) const noexcept
{
    if (m_empty)
    {
        return false;
    }
    return pt.x >= m_min.x - tol && pt.x <= m_max.x + tol
        && pt.y >= m_min.y - tol && pt.y <= m_max.y + tol;
}

bool GeBox3d::contains2d(const GeBox3d& other, double tol) const noexcept
{
    if (m_empty || other.m_empty)
    {
        return false;
    }
    return other.m_min.x >= m_min.x - tol && other.m_max.x <= m_max.x + tol
        && other.m_min.y >= m_min.y - tol && other.m_max.y <= m_max.y + tol;
}

bool GeBox3d::intersects(const GeBox3d& other, double tol) const noexcept
{
    if (m_empty || other.m_empty)
    {
        return false;
    }
    return m_max.x >= other.m_min.x - tol && other.m_max.x >= m_min.x - tol
        && m_max.y >= other.m_min.y - tol && other.m_max.y >= m_min.y - tol
        && m_max.z >= other.m_min.z - tol && other.m_max.z >= m_min.z - tol;
}

bool GeBox3d::intersects2d(const GeBox3d& other, double tol) const noexcept
{
    if (m_empty || other.m_empty)
    {
        return false;
    }
    return m_max.x >= other.m_min.x - tol && other.m_max.x >= m_min.x - tol
        && m_max.y >= other.m_min.y - tol && other.m_max.y >= m_min.y - tol;
}

GeBox3d GeBox3d::intersection(const GeBox3d& other, double tol) const noexcept
{
    if (!intersects(other, tol))
    {
        return GeBox3d{};
    }
    const double minX = (std::max)(m_min.x, other.m_min.x);
    const double minY = (std::max)(m_min.y, other.m_min.y);
    const double minZ = (std::max)(m_min.z, other.m_min.z);
    const double maxX = (std::min)(m_max.x, other.m_max.x);
    const double maxY = (std::min)(m_max.y, other.m_max.y);
    const double maxZ = (std::min)(m_max.z, other.m_max.z);
    if (minX > maxX + tol || minY > maxY + tol || minZ > maxZ + tol)
    {
        return GeBox3d{};
    }
    GeBox3d res;
    res.m_min = GePoint3d(minX, minY, minZ);
    res.m_max = GePoint3d((std::max)(minX, maxX), (std::max)(minY, maxY), (std::max)(minZ, maxZ));
    res.m_empty = false;
    return res;
}

std::array<GePoint3d, 8> GeBox3d::corners() const noexcept
{
    return {
        GePoint3d(m_min.x, m_min.y, m_min.z),
        GePoint3d(m_max.x, m_min.y, m_min.z),
        GePoint3d(m_min.x, m_max.y, m_min.z),
        GePoint3d(m_max.x, m_max.y, m_min.z),
        GePoint3d(m_min.x, m_min.y, m_max.z),
        GePoint3d(m_max.x, m_min.y, m_max.z),
        GePoint3d(m_min.x, m_max.y, m_max.z),
        GePoint3d(m_max.x, m_max.y, m_max.z),
    };
}

GeBox3d& GeBox3d::transformBy(const GeMatrix3d& xform) noexcept
{
    if (m_empty)
    {
        return *this;
    }
    const auto pts = corners();
    reset();
    for (const GePoint3d& p : pts)
    {
        addPoint(xform.transformPoint(p));
    }
    return *this;
}

bool GeBox3d::isEqualTo(const GeBox3d& other, const GeTol& tol) const noexcept
{
    if (m_empty != other.m_empty)
    {
        return false;
    }
    if (m_empty)
    {
        return true;
    }
    return m_min.isEqualTo(other.m_min, tol) && m_max.isEqualTo(other.m_max, tol);
}
