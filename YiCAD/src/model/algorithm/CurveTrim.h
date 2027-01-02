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

/// @file CurveTrim.h
/// @brief 曲线修剪与两点打断的无状态纯几何算法

#ifndef CURVETRIM_H
#define CURVETRIM_H

#include <memory>
#include <span>
#include <vector>

#include "DmEntity.h"
#include "GePoint3d.h"

/// @brief 曲线裁剪或两点打断的纯几何计算结果（不含预览颜色与文档状态）
struct CurveTrimResult
{
    std::vector<std::unique_ptr<DmEntity>> remaining; ///< 保留段
    std::unique_ptr<DmEntity> removed;                ///< 待删段（保留原实体画笔与图层，未上预览色）
};

/// @brief 曲线裁剪与两点打断的无状态纯几何算法
class CurveTrim
{
public:
    /// @brief 按边界实体集与拾取点计算修剪结果
    /// @param boundaries 边界实体集合（自动忽略空指针与 target 自身）
    /// @param target 待修剪的目标实体
    /// @param pickPoint 拾取点坐标（会投影到目标实体上定位待删段）
    /// @param out 输出修剪结果；进入函数先清空，失败时保持为空
    /// @return 修剪计算成功返回 true
    static bool trim(std::span<DmEntity* const> boundaries,
                     const DmEntity* target,
                     const GePoint3d& pickPoint,
                     CurveTrimResult& out);

    /// @brief 按两点计算打断并移除中间段的结果
    /// @param target 待打断的目标实体
    /// @param firstCoord 第一打断点
    /// @param secondCoord 第二打断点
    /// @param out 输出打断结果；进入函数先清空，失败时保持为空
    /// @return 打断计算成功返回 true
    static bool breakBetween(const DmEntity* target,
                             const GePoint3d& firstCoord,
                             const GePoint3d& secondCoord,
                             CurveTrimResult& out);
};

#endif // CURVETRIM_H
