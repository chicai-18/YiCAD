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

/// @file RayData.h
/// @brief 射线数据结构类（纯值类型，内部采用 GePoint3d 与 GeVector3d）

#ifndef RAYDATA_H
#define RAYDATA_H

#include "DmVector.h"
#include "GeLinear3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

/// @brief 射线数据结构（WCS 3D 射线）
class RayData
{
public:
    /// @brief 默认构造函数
    RayData() = default;

    /// @brief 由 GePoint3d 与方向向量构造
    RayData(const GePoint3d& startPt, const GeVector3d& dir) noexcept;

    /// @brief 由 DmVector 构造（临时桥接，供 S12A/S12B 清理）
    RayData(const DmVector& startPt, const DmVector& dir) noexcept;

    /// @brief 获取基点（GePoint3d）
    const GePoint3d& basePoint() const noexcept { return m_basePoint; }
    /// @brief 设置基点（GePoint3d）
    void setBasePoint(const GePoint3d& pt) noexcept { m_basePoint = pt; }

    /// @brief 获取方向向量（GeVector3d）
    const GeVector3d& direction() const noexcept { return m_direction; }
    /// @brief 设置方向向量（GeVector3d）
    void setDirection(const GeVector3d& dir) noexcept { m_direction = dir; }

    /// @brief 转换为纯数学 3D 射线
    GeRay3d toGeRay3d() const noexcept { return GeRay3d(m_basePoint, m_direction); }

    /// @brief 获取起点（DmVector 桥接）
    DmVector getBasePoint() const noexcept;
    /// @brief 设置起点（DmVector 桥接）
    void setBasePoint(const DmVector& pt) noexcept;

    /// @brief 获取方向向量（DmVector 桥接）
    DmVector getDirection() const noexcept;
    /// @brief 设置方向向量（DmVector 桥接）
    void setDirection(const DmVector& pt) noexcept;

private:
    GePoint3d m_basePoint = GePoint3d::origin(); ///< 起点
    GeVector3d m_direction = GeVector3d::zero(); ///< 方向向量
};

#endif // RAYDATA_H
