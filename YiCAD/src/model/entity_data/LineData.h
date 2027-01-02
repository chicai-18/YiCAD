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

/// @file LineData.h
/// @brief 直线数据结构类（纯值类型，内部采用 3D GePoint3d）

#ifndef LINEDATA_H
#define LINEDATA_H

#include "DmVector.h"
#include "GeLinear3d.h"
#include "GePoint3d.h"

/// @brief 直线数据结构（WCS 3D 线段）
class LineData
{
public:
    /// @brief 默认构造函数
    LineData() = default;

    /// @brief 由 GePoint3d 构造
    LineData(const GePoint3d& startPt, const GePoint3d& endPt) noexcept;

    /// @brief 由 DmVector 构造（临时桥接，供 S12A/S12B 清理）
    LineData(const DmVector& startPt, const DmVector& endPt) noexcept;

    /// @brief 获取起点（GePoint3d）
    const GePoint3d& startPoint() const noexcept { return m_startPoint; }
    /// @brief 设置起点（GePoint3d）
    void setStartPoint(const GePoint3d& pt) noexcept { m_startPoint = pt; }

    /// @brief 获取终点（GePoint3d）
    const GePoint3d& endPoint() const noexcept { return m_endPoint; }
    /// @brief 设置终点（GePoint3d）
    void setEndPoint(const GePoint3d& pt) noexcept { m_endPoint = pt; }

    /// @brief 转换为纯数学 3D 线段
    GeLineSeg3d toGeLineSeg3d() const noexcept { return GeLineSeg3d(m_startPoint, m_endPoint); }

    /// @brief 获取起点（DmVector 桥接）
    DmVector getStartPoint() const noexcept;
    /// @brief 设置起点（DmVector 桥接）
    void setStartPoint(const DmVector& pt) noexcept;

    /// @brief 获取终点（DmVector 桥接）
    DmVector getEndPoint() const noexcept;
    /// @brief 设置终点（DmVector 桥接）
    void setEndPoint(const DmVector& pt) noexcept;

private:
    GePoint3d m_startPoint = GePoint3d::origin(); ///< 起点
    GePoint3d m_endPoint = GePoint3d::origin();   ///< 终点
};

#endif // LINEDATA_H
