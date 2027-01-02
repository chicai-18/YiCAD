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

/// @file ArcData.cpp
/// @brief 圆弧数据结构类实现

#include "ArcData.h"

#include <cmath>

#include "GeInterop.h"
#include "Math2d.h"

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

ArcData::ArcData(const GePoint3d& center,
                 const GeVector3d& normal,
                 double radius,
                 double startAngle,
                 double endAngle,
                 double elevation) noexcept
    : m_center(center)
    , m_radius(radius)
    , m_startAngle(startAngle)
    , m_endAngle(endAngle)
    , m_normal(normalizeOrZ(normal))
    , m_elevation(elevation)
{
}

ArcData::ArcData(const DmVector& center,
                 const DmVector& normal,
                 const double& radius,
                 const double& startAngle,
                 const double& endAngle) noexcept
    : m_center(center.valid ? toGePoint3d(center) : GePoint3d::origin())
    , m_radius(center.valid ? radius : 0.0)
    , m_startAngle(startAngle)
    , m_endAngle(endAngle)
    , m_normal(normal.valid ? normalizeOrZ(toGeVector3d(normal)) : GeVector3d::kZAxis)
    , m_elevation(center.valid ? center.z : 0.0)
{
}

void ArcData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}

GeCircArc3d ArcData::toGeCircArc3d() const noexcept
{
    // 保证 end >= start 且扫角落在 [0, 2π]，避免整圆被归一化成 0
    double start = geNormalizeAngle(m_startAngle);
    double sweep = m_endAngle - m_startAngle;
    if (sweep >= kGeTwoPi - GeTol::defaultTol().equalAngle)
    {
        return GeCircArc3d(m_center, m_radius, start, start + kGeTwoPi, m_normal);
    }
    double end = geNormalizeAngle(m_endAngle);
    if (end < start)
    {
        end += kGeTwoPi;
    }
    return GeCircArc3d(m_center, m_radius, start, end, m_normal);
}

DmVector ArcData::getCenter() const noexcept
{
    return toDmVector(m_center);
}

void ArcData::setCenter(const DmVector& center) noexcept
{
    m_center = toGePoint3d(center);
}

DmVector ArcData::getNormal() const noexcept
{
    return toDmVector(m_normal);
}

void ArcData::setNormal(const DmVector& normal) noexcept
{
    m_normal = normal.valid ? normalizeOrZ(toGeVector3d(normal)) : GeVector3d::kZAxis;
}

bool ArcData::isValid() const noexcept
{
    return std::isfinite(m_center.x) && std::isfinite(m_center.y) && std::isfinite(m_center.z)
        && std::isfinite(m_radius) && m_radius > DM_TOLERANCE
        && std::fabs(std::remainder(m_startAngle - m_endAngle, 2.0 * M_PI)) > DM_TOLERANCE_ANGLE;
}
