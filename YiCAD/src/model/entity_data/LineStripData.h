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

/// @file LineStripData.h
/// @brief 线段串数据结构类（纯值类型，内部采用 GePoint3d）

#ifndef LINESTRIPDATA_H
#define LINESTRIPDATA_H

#include <vector>

#include "DmVector.h"
#include "GePoint3d.h"

/// @brief 线段串数据结构
class LineStripData
{
public:
    /// @brief 默认构造函数
    LineStripData() = default;

    /// @brief 带顶点集合的构造函数（DmVector 桥接）
    LineStripData(const std::vector<DmVector>& pts, bool isClosed);

    /// @brief 获取所有顶点（GePoint3d）
    const std::vector<GePoint3d>& points() const noexcept { return m_points; }
    /// @brief 设置所有顶点（GePoint3d）
    void setPoints(const std::vector<GePoint3d>& pts) { m_points = pts; }

    /// @brief 获取所有顶点（DmVector 桥接）
    std::vector<DmVector> getPoints() const;
    /// @brief 设置所有顶点（DmVector 桥接）
    void setPoints(const std::vector<DmVector>& pts);
    /// @brief 追加一个顶点
    void appendPoint(const DmVector& pt);
    /// @brief 获取顶点数量
    int getPointCount() const;
    /// @brief 获取指定索引的顶点
    DmVector getPointAt(int i) const;
    /// @brief 设置指定索引的顶点
    void setPointAt(int i, const DmVector& pt);
    /// @brief 清空所有顶点
    void clear();

    /// @brief 判断是否闭合
    bool isClosed() const;
    /// @brief 设置是否闭合
    void setIsClosed(bool isClosed);

private:
    std::vector<GePoint3d> m_points;         ///< 顶点列表
    bool                   m_isClosed = false; ///< 是否闭合
};

#endif // LINESTRIPDATA_H
