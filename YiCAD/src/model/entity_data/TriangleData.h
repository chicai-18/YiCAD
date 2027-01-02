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

/// @file TriangleData.h
/// @brief 三角形数据类（纯值类型，内部采用 GeTriangle3d）

#ifndef TRIANGLEDATA_H
#define TRIANGLEDATA_H

#include <array>

#include "DmVector.h"
#include "GeTriangle3d.h"

/// @brief 三角形数据结构
class TriangleData
{
public:
    TriangleData() = default;

    /// @brief 使用 GeTriangle3d 构造
    explicit TriangleData(const GeTriangle3d& tri) noexcept;

    /// @brief 使用三个顶点构造三角形（DmVector 桥接）
    TriangleData(const DmVector& p0, const DmVector& p1, const DmVector& p2) noexcept;

    /// @brief 获取纯数学三角形
    const GeTriangle3d& triangle() const noexcept { return m_triangle; }
    /// @brief 设置纯数学三角形
    void setTriangle(const GeTriangle3d& tri) noexcept { m_triangle = tri; }

    /// @brief 获取三角形三个顶点（DmVector 桥接）
    std::array<DmVector, 3> getPoints() const noexcept;
    /// @brief 设置三角形三个顶点（DmVector 桥接）
    void setPoints(const std::array<DmVector, 3>& pts) noexcept;
    /// @brief 获取指定索引的顶点（0-2）
    DmVector getPointAt(int i) const noexcept;
    /// @brief 设置指定索引的顶点（0-2）
    void setPointAt(int i, const DmVector& pt) noexcept;

protected:
    GeTriangle3d m_triangle{}; ///< 三角形几何值
};

#endif // TRIANGLEDATA_H
