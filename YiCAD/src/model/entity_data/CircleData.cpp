/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is free software: you can redistribute it and/or modify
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

/// @file CircleData.cpp
/// @brief 圆数据结构类实现

#include "CircleData.h"

#include <cmath>

#include "GeInterop.h"
#include "Tools.h"

namespace
{
GeVector3d normalizeOrZ(const GeVector3d& n) noexcept
{
    return (std::isfinite(n.x) && std::isfinite(n.y) && std::isfinite(n.z)
            && n.lengthSq() > GeTol::defaultTol().equalVectorSq())
        ? n.normalized()
        : GeVector3d::kZAxis;
}
}  // namespace

CircleData::CircleData(const GePoint3d& center, double radius, const GeVector3d& normal, double elevation) noexcept
    : m_center(center)
    , m_radius(radius)
    , m_normal(normalizeOrZ(normal))
    , m_elevation(elevation)
{
}

CircleData::CircleData(const DmVector& center, double radius) noexcept
    : m_center(center.valid ? toGePoint3d(center) : GePoint3d::origin())
    , m_radius(center.valid ? radius : 0.0)
    , m_normal(GeVector3d::kZAxis)
    , m_elevation(center.valid ? center.z : 0.0)
{
}

bool CircleData::isValid() const noexcept
{
    return std::isfinite(m_center.x) && std::isfinite(m_center.y) && std::isfinite(m_center.z)
        && std::isfinite(m_radius) && m_radius > DM_TOLERANCE;
}

bool CircleData::operator==(const CircleData& rhs) const noexcept
{
    if (m_center.distanceSqTo(rhs.m_center) > DM_TOLERANCE2)
    {
        return false;
    }
    if (std::fabs(m_radius - rhs.m_radius) >= DM_TOLERANCE)
    {
        return false;
    }
    if (!m_normal.isEqualTo(rhs.m_normal))
    {
        return false;
    }
    return std::fabs(m_elevation - rhs.m_elevation) < DM_TOLERANCE;
}

void CircleData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}

DmVector CircleData::getCenter() const noexcept
{
    return toDmVector(m_center);
}

void CircleData::setCenter(const DmVector& ptCenter) noexcept
{
    m_center = toGePoint3d(ptCenter);
}
