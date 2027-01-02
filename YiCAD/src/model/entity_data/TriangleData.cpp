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

/// @file TriangleData.cpp
/// @brief 三角形数据类实现

#include "TriangleData.h"
#include "GeInterop.h"

TriangleData::TriangleData(const GeTriangle3d& tri) noexcept
    : m_triangle(tri)
{
}

TriangleData::TriangleData(const DmVector& p0, const DmVector& p1, const DmVector& p2) noexcept
    : m_triangle(toGePoint3d(p0), toGePoint3d(p1), toGePoint3d(p2))
{
}

std::array<DmVector, 3> TriangleData::getPoints() const noexcept
{
    return {toDmVector(m_triangle.a), toDmVector(m_triangle.b), toDmVector(m_triangle.c)};
}

void TriangleData::setPoints(const std::array<DmVector, 3>& pts) noexcept
{
    m_triangle.a = toGePoint3d(pts[0]);
    m_triangle.b = toGePoint3d(pts[1]);
    m_triangle.c = toGePoint3d(pts[2]);
}

DmVector TriangleData::getPointAt(int i) const noexcept
{
    if (i == 0)
    {
        return toDmVector(m_triangle.a);
    }
    if (i == 1)
    {
        return toDmVector(m_triangle.b);
    }
    return toDmVector(m_triangle.c);
}

void TriangleData::setPointAt(int i, const DmVector& pt) noexcept
{
    const GePoint3d p = toGePoint3d(pt);
    if (i == 0)
    {
        m_triangle.a = p;
    }
    else if (i == 1)
    {
        m_triangle.b = p;
    }
    else
    {
        m_triangle.c = p;
    }
}
