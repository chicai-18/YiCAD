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

/// @file SolidData.h
/// @brief 二维填充实体数据类（纯值类型，内部采用 GePoint3d 与 OCS 法向/高程）

#ifndef SOLIDDATA_H
#define SOLIDDATA_H

#include <vector>

#include "DmVector.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

/// @brief 实心填充数据结构（平面 OCS 实体）
class SolidData
{
public:
    SolidData() = default;

    /// @brief 使用顶点列表构造（DmVector 桥接）
    explicit SolidData(const std::vector<DmVector>& corners);

    /// @brief 获取顶点列表（GePoint3d）
    const std::vector<GePoint3d>& corners() const noexcept { return m_corners; }
    /// @brief 设置顶点列表（GePoint3d）
    void setCorners(const std::vector<GePoint3d>& corners) { m_corners = corners; }

    /// @brief 获取平面单位法向量
    const GeVector3d& normal() const noexcept { return m_normal; }
    /// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
    void setNormal(const GeVector3d& n) noexcept;

    /// @brief 获取平面高程
    double elevation() const noexcept { return m_elevation; }
    /// @brief 设置平面高程
    void setElevation(double elev) noexcept { m_elevation = elev; }

    /// @brief 获取顶点列表（DmVector 桥接）
    std::vector<DmVector> getCorners() const;
    /// @brief 设置顶点列表（DmVector 桥接）
    void setCorners(const std::vector<DmVector>& corners);
    /// @brief 获取指定索引位置的顶点
    DmVector getCornerAt(const int& index) const;
    /// @brief 设置指定索引位置的顶点
    void setCornerAt(const int& index, const DmVector& corner);
    /// @brief 获取顶点数量
    int getCornerSize() const;

private:
    std::vector<GePoint3d> m_corners;                     ///< 按多边形顺序排列的顶点（至少 3 个）
    GeVector3d             m_normal = GeVector3d::kZAxis; ///< 平面单位法向量（DXF 210）
    double                 m_elevation = 0.0;             ///< 平面高程
};

#endif // SOLIDDATA_H
