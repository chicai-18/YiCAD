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

/// @file XLineData.h
/// @brief 构造线（双向射线）数据类（纯值类型，内部采用 GePoint3d 与 GeVector3d）

#ifndef XLINEDATA_H
#define XLINEDATA_H

#include "DmVector.h"
#include "GeLinear3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

/// @brief 构造线（WCS 3D 无限直线）
class XLineData
{
public:
    XLineData() = default;

    /// @brief 由 GePoint3d 与方向向量构造
    XLineData(const GePoint3d& startPt, const GeVector3d& dir) noexcept;

    /// @brief 由 DmVector 构造（临时桥接，供 S12A/S12B 清理）
    XLineData(const DmVector& startPt, const DmVector& dir) noexcept;

    /// @brief 获取基点（GePoint3d）
    const GePoint3d& basePoint() const noexcept { return m_basePoint; }
    /// @brief 设置基点（GePoint3d）
    void setBasePoint(const GePoint3d& pt) noexcept { m_basePoint = pt; }

    /// @brief 获取方向向量（GeVector3d）
    const GeVector3d& direction() const noexcept { return m_direction; }
    /// @brief 设置方向向量（GeVector3d）
    void setDirection(const GeVector3d& dir) noexcept { m_direction = dir; }

    /// @brief 转换为纯数学 3D 直线
    GeLine3d toGeLine3d() const noexcept { return GeLine3d(m_basePoint, m_direction); }

    /// @brief 获取基点（DmVector 桥接）
    DmVector getBasePoint() const noexcept;
    /// @brief 设置基点（DmVector 桥接）
    void setBasePoint(const DmVector& pt) noexcept;

    /// @brief 获取方向向量（DmVector 桥接）
    DmVector getDirection() const noexcept;
    /// @brief 设置方向向量（DmVector 桥接）
    void setDirection(const DmVector& pt) noexcept;

private:
    GePoint3d m_basePoint = GePoint3d::origin(); ///< 基点
    GeVector3d m_direction = GeVector3d::zero(); ///< 方向向量
};

#endif // XLINEDATA_H
