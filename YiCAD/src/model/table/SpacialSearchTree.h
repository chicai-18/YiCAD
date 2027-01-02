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

/// @file SpacialSearchTree.h
/// @brief 空间搜索树类，采用 RTree 实现（内部使用 GeBox3d）

#ifndef SPACIALSEARCHTREE_H
#define SPACIALSEARCHTREE_H

#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>

#include "DmObjectId.h"
#include "DmVector.h"
#include "GeBox3d.h"
#include "GePoint3d.h"

class SpacialSearchTreePrivate;
class DmEntity;
class DmBlockReference;

/// @brief 空间搜索树（基于 RTree）
class SpacialSearchTree
{
public:
    SpacialSearchTree();
    ~SpacialSearchTree();

    /// @brief 插入实体；实体已在树中时只更新其包围盒
    void insert(DmEntity* entity);

    /// @brief 移除实体
    void remove(DmEntity* entity);

    /// @brief 更新实体包围盒
    void update(DmEntity* entity);

    /// @brief 搜索与给定 3D 包围盒（XY 投影）相交的实体
    void search(const GeBox3d& box, std::vector<DmEntity*>& ents);

    /// @brief 搜索指定范围内的实体（DmVector 桥接，保留至 S12A）
    void search(const DmVector& min, const DmVector& max, std::vector<DmEntity*>& ents);

    /// @brief 最近邻查询（GePoint3d）
    DmEntity* nearest(const GePoint3d& pt,
                      const std::function<double(DmEntity*)>& distanceFn,
                      double* dist = nullptr) const;

    /// @brief 最近邻查询（DmVector 桥接，保留至 S12A）
    DmEntity* nearest(const DmVector& pt,
                      const std::function<double(DmEntity*)>& distanceFn,
                      double* dist = nullptr) const;

    /// @brief 返回树中全部实体包围盒的并集；树为空时返回 std::nullopt
    std::optional<GeBox3d> bounds() const;

    /// @brief 树中全部实体包围框的并集（DmVector 桥接，保留至 S12A）
    bool getBounds(DmVector& min, DmVector& max) const;

    /// @brief 清空树
    void clear();

private:
    /// @brief 递归获取块参照中的实体
    void getEntitiesOfBlockReferenceRecursive(DmBlockReference* blkRef, std::vector<DmEntity*>& ents);

private:
    SpacialSearchTreePrivate* m_pTreePrivate;                       ///< 空间树私有实现
    std::unordered_map<const DmEntity*, GeBox3d> m_searchTreeBoundingBoxes; ///< 实体指针与包围盒映射
};

#endif // SPACIALSEARCHTREE_H
