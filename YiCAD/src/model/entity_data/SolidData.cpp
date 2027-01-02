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

/// @file SolidData.cpp
/// @brief 二维填充实体数据类实现

#include "SolidData.h"

#include <cmath>

#include "GeInterop.h"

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

SolidData::SolidData(const std::vector<DmVector>& corners)
{
    setCorners(corners);
}

void SolidData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}

std::vector<DmVector> SolidData::getCorners() const
{
    std::vector<DmVector> out;
    out.reserve(m_corners.size());
    for (const GePoint3d& p : m_corners)
    {
        out.push_back(toDmVector(p));
    }
    return out;
}

void SolidData::setCorners(const std::vector<DmVector>& corners)
{
    m_corners.clear();
    m_corners.reserve(corners.size());
    for (const DmVector& v : corners)
    {
        m_corners.push_back(toGePoint3d(v));
    }
}

DmVector SolidData::getCornerAt(const int& index) const
{
    if (index < 0 || index >= static_cast<int>(m_corners.size()))
    {
        return DmVector(false);
    }
    return toDmVector(m_corners.at(index));
}

void SolidData::setCornerAt(const int& index, const DmVector& corner)
{
    if (index >= 0 && index < static_cast<int>(m_corners.size()))
    {
        m_corners.at(index) = toGePoint3d(corner);
    }
}

int SolidData::getCornerSize() const
{
    return static_cast<int>(m_corners.size());
}
