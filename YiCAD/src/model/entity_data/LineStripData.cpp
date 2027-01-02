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

/// @file LineStripData.cpp
/// @brief 线段串数据结构类实现

#include "LineStripData.h"
#include "GeInterop.h"

LineStripData::LineStripData(const std::vector<DmVector>& pts, bool isClosed)
    : m_isClosed(isClosed)
{
    setPoints(pts);
}

std::vector<DmVector> LineStripData::getPoints() const
{
    std::vector<DmVector> out;
    out.reserve(m_points.size());
    for (const GePoint3d& p : m_points)
    {
        out.push_back(toDmVector(p));
    }
    return out;
}

void LineStripData::setPoints(const std::vector<DmVector>& pts)
{
    m_points.clear();
    m_points.reserve(pts.size());
    for (const DmVector& v : pts)
    {
        m_points.push_back(toGePoint3d(v));
    }
}

void LineStripData::appendPoint(const DmVector& pt)
{
    m_points.push_back(toGePoint3d(pt));
}

int LineStripData::getPointCount() const
{
    return static_cast<int>(m_points.size());
}

DmVector LineStripData::getPointAt(int i) const
{
    return toDmVector(m_points.at(i));
}

void LineStripData::setPointAt(int i, const DmVector& pt)
{
    m_points.at(i) = toGePoint3d(pt);
}

void LineStripData::clear()
{
    m_points.clear();
}

bool LineStripData::isClosed() const
{
    return m_isClosed;
}

void LineStripData::setIsClosed(bool isClosed)
{
    m_isClosed = isClosed;
}
