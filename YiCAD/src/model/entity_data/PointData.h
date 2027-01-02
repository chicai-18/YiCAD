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

/// @file PointData.h
/// @brief 点数据结构类（纯值类型，内部采用 3D GePoint3d）

#ifndef POINTDATA_H
#define POINTDATA_H

#include "DmVector.h"
#include "GePoint3d.h"

/// @brief 点数据结构（WCS 3D 点）
class PointData
{
public:
    /// @brief 默认构造函数
    PointData() = default;

    /// @brief 由 GePoint3d 构造
    explicit PointData(const GePoint3d& pos) noexcept;

    /// @brief 由 DmVector 构造（临时桥接，供 S12A/S12B 清理）
    PointData(const DmVector& pos) noexcept;

    /// @brief 获取位置（GePoint3d）
    const GePoint3d& position() const noexcept { return m_position; }
    /// @brief 设置位置（GePoint3d）
    void setPosition(const GePoint3d& pt) noexcept { m_position = pt; }

    /// @brief 获取位置（DmVector 桥接）
    DmVector getPosition() const noexcept;
    /// @brief 设置位置（DmVector 桥接）
    void setPosition(const DmVector& pt) noexcept;

private:
    GePoint3d m_position = GePoint3d::origin(); ///< 定位点坐标
};

#endif // POINTDATA_H
