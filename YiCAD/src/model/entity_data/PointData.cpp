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

/// @file PointData.cpp
/// @brief 点数据结构类实现

#include "PointData.h"
#include "GeInterop.h"

PointData::PointData(const GePoint3d& pos) noexcept
    : m_position(pos)
{
}

PointData::PointData(const DmVector& pos) noexcept
    : m_position(toGePoint3d(pos))
{
}

DmVector PointData::getPosition() const noexcept
{
    return toDmVector(m_position);
}

void PointData::setPosition(const DmVector& pt) noexcept
{
    m_position = toGePoint3d(pt);
}
