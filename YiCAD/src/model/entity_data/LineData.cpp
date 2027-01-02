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

/// @file LineData.cpp
/// @brief 直线数据结构类实现

#include "LineData.h"
#include "GeInterop.h"

LineData::LineData(const GePoint3d& startPt, const GePoint3d& endPt) noexcept
    : m_startPoint(startPt)
    , m_endPoint(endPt)
{
}

LineData::LineData(const DmVector& startPt, const DmVector& endPt) noexcept
    : m_startPoint(toGePoint3d(startPt))
    , m_endPoint(toGePoint3d(endPt))
{
}

DmVector LineData::getStartPoint() const noexcept
{
    return toDmVector(m_startPoint);
}

void LineData::setStartPoint(const DmVector& pt) noexcept
{
    m_startPoint = toGePoint3d(pt);
}

DmVector LineData::getEndPoint() const noexcept
{
    return toDmVector(m_endPoint);
}

void LineData::setEndPoint(const DmVector& pt) noexcept
{
    m_endPoint = toGePoint3d(pt);
}
