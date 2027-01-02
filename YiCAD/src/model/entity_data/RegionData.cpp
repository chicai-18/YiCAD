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

/// @file RegionData.cpp
/// @brief 面域数据类实现

#include "RegionData.h"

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

RegionData::RegionData()
    : m_boundary(std::make_shared<DmEntityGroup>(true))
{
}

RegionData::RegionData(DmEntityGroupPtr boundary, const std::vector<DmEntityGroupPtr>& holes)
    : m_holes(holes)
    , m_boundary(boundary)
{
}

DmEntityGroupPtr RegionData::getBoundary() const
{
    return m_boundary;
}

void RegionData::setBoundary(DmEntityGroupPtr b)
{
    m_boundary = b;
}

std::vector<DmEntityGroupPtr> RegionData::getHoles() const
{
    return m_holes;
}

void RegionData::setHoles(const std::vector<DmEntityGroupPtr>& holes)
{
    m_holes = holes;
}

void RegionData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}
