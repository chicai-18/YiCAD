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

/// @file GuiGrid.h
/// @brief 栅格背景类，管理栅格交点和网格捕捉

#ifndef GUIGRID_H
#define GUIGRID_H

#include <vector>

#include "GePoint3d.h"
#include "GeVector3d.h"

/// @brief 栅格背景
class GuiGrid
{
public:
    GuiGrid();

    /// @brief 获取栅格交点集合
    /// @return 栅格交点集合的常量引用
    std::vector<GePoint3d> const& getPoints() const;
    /// @brief 设置栅格交点集合
    /// @param points 栅格交点集合
    void setPoints(const std::vector<GePoint3d>& points);

    /// @brief 获取最近的栅格交点
    /// @param coord 当前鼠标点击的点
    /// @return 最近的栅格交点坐标
    GePoint3d snapGrid(const GePoint3d& coord) const;

    /// @brief 获取网格单元向量
    /// @return 网格单元向量 (dx, dy)
    GeVector3d const& getCellVector() const;
    /// @brief 设置网格单元向量
    /// @param cellVec 网格单元向量 (dx, dy)
    void setCellVector(const GeVector3d& cellVec);

    /// @brief 设置基准网格点
    /// @param baseGrid 左下角的基准网格点
    void setBaseGrid(const GePoint3d& baseGrid);

private:
    std::vector<GePoint3d>  m_pts;          ///< 栅格交点集
    GeVector3d              m_cellV;        ///< 网格单元向量 (dx, dy)
    GePoint3d               m_baseGrid;     ///< 左下角基准网格点
};

#endif
