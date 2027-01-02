/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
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

/// @file GeBox3d.h
/// @brief 3D 轴对齐包围盒（以显式 m_empty 标志表达空盒）

#ifndef GEBOX3D_H
#define GEBOX3D_H

#include <array>
#include <type_traits>

#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class GeMatrix3d;

/// @brief 3D 轴对齐包围盒值类型
class GeBox3d
{
public:
    /// @brief 默认构造为空包围盒
    constexpr GeBox3d() noexcept = default;

    /// @brief 由两点构造包围盒（自动排序 min/max）
    GeBox3d(const GePoint3d& p1, const GePoint3d& p2) noexcept;

    /// @brief 是否为空包围盒
    constexpr bool isEmpty() const noexcept { return m_empty; }

    /// @brief 重置为空包围盒
    constexpr void reset() noexcept
    {
        m_min = GePoint3d::origin();
        m_max = GePoint3d::origin();
        m_empty = true;
    }

    /// @brief 返回最小角点（空盒时为原点）
    constexpr const GePoint3d& minPoint() const noexcept { return m_min; }

    /// @brief 返回最大角点（空盒时为原点）
    constexpr const GePoint3d& maxPoint() const noexcept { return m_max; }

    /// @brief 返回包围盒中心（空盒时为原点）
    GePoint3d center() const noexcept;

    /// @brief 返回各轴尺寸（空盒时为零向量）
    GeVector3d size() const noexcept;

    /// @brief X 方向宽度
    double width() const noexcept { return m_empty ? 0.0 : (m_max.x - m_min.x); }

    /// @brief Y 方向高度
    double height() const noexcept { return m_empty ? 0.0 : (m_max.y - m_min.y); }

    /// @brief Z 方向深度
    double depth() const noexcept { return m_empty ? 0.0 : (m_max.z - m_min.z); }

    /// @brief 对角线长度
    double diagonalLength() const noexcept;

    /// @brief 合并一个点
    GeBox3d& addPoint(const GePoint3d& pt) noexcept;

    /// @brief 合并另一个包围盒
    GeBox3d& merge(const GeBox3d& other) noexcept;

    /// @brief 返回与另一包围盒的并集
    GeBox3d merged(const GeBox3d& other) const noexcept;

    /// @brief 各方向向外扩展 margin（空盒不变）
    GeBox3d& expand(double margin) noexcept;

    /// @brief 判断 3D 点是否在盒内
    bool contains(const GePoint3d& pt, double tol = 0.0) const noexcept;

    /// @brief 判断另一包围盒是否完全包含于本盒内
    bool contains(const GeBox3d& other, double tol = 0.0) const noexcept;

    /// @brief 判断点在 XY 投影上是否在盒内
    bool contains2d(const GePoint3d& pt, double tol = 0.0) const noexcept;

    /// @brief 判断另一包围盒在 XY 投影上是否完全包含于本盒内
    bool contains2d(const GeBox3d& other, double tol = 0.0) const noexcept;

    /// @brief 判断两包围盒在 3D 上是否相交
    bool intersects(const GeBox3d& other, double tol = 0.0) const noexcept;

    /// @brief 判断两包围盒在 XY 投影上是否相交
    bool intersects2d(const GeBox3d& other, double tol = 0.0) const noexcept;

    /// @brief 计算两包围盒的交集（无交集或任一为空则返回空盒）
    GeBox3d intersection(const GeBox3d& other, double tol = 0.0) const noexcept;

    /// @brief 返回 8 个角点
    std::array<GePoint3d, 8> corners() const noexcept;

    /// @brief 使用 4x4 矩阵变换 8 个角点并原地重算轴对齐包围盒
    GeBox3d& transformBy(const GeMatrix3d& xform) noexcept;

    /// @brief 容差相等比较
    bool isEqualTo(const GeBox3d& other, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    constexpr bool operator==(const GeBox3d&) const noexcept = default;

private:
    GePoint3d m_min = GePoint3d::origin();
    GePoint3d m_max = GePoint3d::origin();
    bool      m_empty = true;
};

static_assert(!std::is_polymorphic_v<GeBox3d>);
static_assert(std::is_trivially_copyable_v<GeBox3d>);

#endif // GEBOX3D_H
