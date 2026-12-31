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

/// @file DmDependencyPropagator.h
/// @brief 统一文档依赖传播器：负责文字样式、标注样式与嵌套块的全空间刷新

#ifndef DMDEPENDENCYPROPAGATOR_H
#define DMDEPENDENCYPROPAGATOR_H

#include <unordered_set>

class DmBlock;
class DmDimensionStyle;
class DmDocument;
class DmTextStyle;

/// @brief 一次提交/撤销/重做/回滚/导入后需要向下游传播的根对象集合
struct DmDependencyDirty
{
    std::unordered_set<DmTextStyle*> textStyles;     ///< 变动的文字样式
    std::unordered_set<DmDimensionStyle*> dimStyles; ///< 变动的标注样式
    std::unordered_set<DmBlock*> blocks;             ///< 变动的块定义（含内容变动的块）

    /// @brief 是否无待传播对象
    bool empty() const
    {
        return textStyles.empty() && dimStyles.empty() && blocks.empty();
    }
};

/// @brief 统一依赖传播器（收拢样式与块参照的刷新逻辑，支持环安全拓扑排序）
class DmDependencyPropagator
{
public:
    /// @brief 按依赖顺序在全空间（模型空间 + 全部未删除块）传播更新
    /// @details 顺序：
    ///          1. TextStyle -> (Text / Attribute / AttributeDefinition / MText / Dim / Leader / BlockRef 属性)，
    ///             若位于块内则并入 dirty.blocks；
    ///          2. DimStyle -> (Dim / Leader)，若位于块内则并入 dirty.blocks；
    ///          3. Block -> 逆向传递闭包（环安全）-> 拓扑自底向上更新块内与模型空间的 BlockReference。
    /// @param doc 目标文档
    /// @param dirty 发生变动的根对象集合
    static void propagate(DmDocument& doc, DmDependencyDirty dirty);
};

#endif // DMDEPENDENCYPROPAGATOR_H
