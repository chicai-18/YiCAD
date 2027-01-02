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

/// @file XLineData.cpp
/// @brief 构造线（双向射线）数据类实现

#include "XLineData.h"
#include "GeInterop.h"

XLineData::XLineData(const GePoint3d& startPt, const GeVector3d& dir) noexcept
    : m_basePoint(startPt)
    , m_direction(dir)
{
}

XLineData::XLineData(const DmVector& startPt, const DmVector& dir) noexcept
    : m_basePoint(toGePoint3d(startPt))
    , m_direction(toGeVector3d(dir))
{
}

DmVector XLineData::getBasePoint() const noexcept
{
    return toDmVector(m_basePoint);
}

void XLineData::setBasePoint(const DmVector& pt) noexcept
{
    m_basePoint = toGePoint3d(pt);
}

DmVector XLineData::getDirection() const noexcept
{
    return toDmVector(m_direction);
}

void XLineData::setDirection(const DmVector& pt) noexcept
{
    m_direction = toGeVector3d(pt);
}
