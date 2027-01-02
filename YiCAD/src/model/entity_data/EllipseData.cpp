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

/// @file EllipseData.cpp
/// @brief 椭圆/椭圆弧数据结构类实现

#include "EllipseData.h"

#include <cmath>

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

EllipseData::EllipseData(const GePoint3d& center,
                         const GeVector3d& majorVec,
                         const GeVector3d& normal,
                         double ratio,
                         bool isClosed,
                         double startParam,
                         double endParam,
                         double elevation) noexcept
    : m_startParam(startParam)
    , m_endParam(endParam)
    , m_center(center)
    , m_majorVec(majorVec)
    , m_ratio(ratio)
    , m_normal(normalizeOrZ(normal))
    , m_elevation(elevation)
    , m_isClosed(isClosed)
{
}

void EllipseData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}

GeEllipse3d EllipseData::toGeEllipse3d() const noexcept
{
    if (m_isClosed)
    {
        return GeEllipse3d::fromMajorVector(m_center, m_majorVec, m_normal, m_ratio, 0.0, kGeTwoPi);
    }
    double start = geNormalizeAngle(m_startParam);
    double end = geNormalizeAngle(m_endParam);
    if (end <= start)
    {
        end += kGeTwoPi;
    }
    return GeEllipse3d::fromMajorVector(m_center, m_majorVec, m_normal, m_ratio, start, end);
}
