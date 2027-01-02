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

SolidData::SolidData(const std::vector<GePoint3d>& corners)
    : m_corners(corners)
{
}

void SolidData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}

GePoint3d SolidData::getCornerAt(const int& index) const
{
    if (index < 0 || index >= static_cast<int>(m_corners.size()))
    {
        return GePoint3d::origin();
    }
    return m_corners.at(index);
}

void SolidData::setCornerAt(const int& index, const GePoint3d& corner)
{
    if (index >= 0 && index < static_cast<int>(m_corners.size()))
    {
        m_corners.at(index) = corner;
    }
}

int SolidData::getCornerSize() const
{
    return static_cast<int>(m_corners.size());
}
