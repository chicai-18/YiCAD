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

/// @file EntityTable.h
/// @brief 实体表，管理文档中所有 CAD 实体

#ifndef ENTITYTABLE_H
#define ENTITYTABLE_H

#include <list>
#include <vector>
#include "DmId.h"
#include "DmConstructionLine.h"
#include "DmEntityContainer.h"
#include "Information.h"
#include "SpacialSearchTree.h"
#include "TableBase.h"
#include <unordered_map>

class DmBlock;
class DmDocument;

/// @brief 实体表
class EntityTable : public IDmObjectTable
{
public:
    using iterator = FilterIterator<std::vector<DmEntity*>::iterator>;
    using const_iterator = FilterIterator<std::vector<DmEntity*>::const_iterator>;
public:
    EntityTable();
    ~EntityTable();

    /// @brief 添加实体
    void add(DmEntity* e);
    /// @brief 通过 id 移除实体
    void remove(DmId id);
    /// @brief 移除实体
    void remove(DmEntity* e);
    /// @brief 通过 id 查找实体
    DmEntity* find(DmId id);
    /// @brief 表中不存在该实体，直接添加
    bool add_direct(DmEntity* e);
    /// @brief 直接删除从表中实体
    bool remove_direct(DmEntity* e);
    /// @brief 直接清空所有实体
    void clear_direct();
    void startModify(DmObject* e) override;
    void setObjectErased(DmObject* obj, bool erased) override;
    void onObjectModified(DmObject* obj) override;
    void destroyObject(DmObject* obj) override;
    DmTableKind tableKind() const override { return DmTableKind::Entity; }
    iterator begin();
    iterator end();
    const_iterator begin() const;
    const_iterator end() const;
    /// @brief 获得实体数（不含已删除）
    int count() const;
    /// @brief 查找从指定坐标沿指定角度方向延伸的虚拟构造线与最近实体的交点
    DmVector getNearestVirtualIntersection(const DmVector& coord, const double& angle, double* dist);

    /// @brief 更新实体容器（用于渲染）
    void updateContainer();
    /// @brief 获取实体容器
    DmEntityContainer* getEntityContainer() {return &m_entContainer;}
    /// @brief 搜索包围框与指定区域有重叠的实体
    void searchEntities(const DmVector& min, const DmVector& max, std::vector<DmEntity*>& ents, bool onlyVisible = true, bool searchSubEnts = true);
    /// @brief 完全落在矩形内的顶层实体（窗选），不改任何状态
    /// @param corner1 矩形的一个角点（世界坐标）
    /// @param corner2 矩形的对角点（世界坐标）
    /// @param types 限定的实体类型，为空时不限
    /// @return 命中的实体，不含不可见与已删除的实体
    std::vector<DmEntity*> entitiesInsideRect(const DmVector& corner1, const DmVector& corner2,
        const std::list<DM::EntityType>& types = {});
    /// @brief 落在矩形内或与矩形边界相交的顶层实体（交叉选），不改任何状态
    /// @param corner1 矩形的一个角点（世界坐标）
    /// @param corner2 矩形的对角点（世界坐标）
    /// @param types 限定的实体类型，为空时不限
    /// @return 命中的实体，不含不可见与已删除的实体
    std::vector<DmEntity*> entitiesCrossingRect(const DmVector& corner1, const DmVector& corner2,
        const std::list<DM::EntityType>& types = {});
    /// @brief 空间搜索树中全部实体包围框的并集；表中没有可索引的实体时返回 false
    bool getSearchBounds(DmVector& min, DmVector& max) const { return m_searchTree.getBounds(min, max); }
    /// @brief 通知实体已修改：更新空间搜索树中的包围盒，并向文档登记变更
    void notifyEntityModified(DmEntity* e);

    /// @brief 本表所属的块定义；为空表示文档的模型空间。块定义构造时设置
    void setOwnerBlock(const DmBlock* block) { m_ownerBlock = block; }
    const DmBlock* ownerBlock() const override { return m_ownerBlock; }

    /// @brief 向文档的变更跟踪器登记实体增、删、改（RENDER_PLAN.md 第 4.3.6 节）；没有文档时什么也不做
    void touch(DmEntity* e);
private:
    /// @brief 获得第一个未被删除的索引，没有则返回 -1
    int getFirstValidIndex() const;
    /// @brief 两个矩形查询的共同实现
    /// @param crossing true 时与矩形边界相交也算命中
    std::vector<DmEntity*> entitiesInRect(const DmVector& corner1, const DmVector& corner2,
        bool crossing, const std::list<DM::EntityType>& types);
    friend class EntityTableAddCmd;
    friend class EntityTableRemoveCmd;
    friend class EntityTableModifyCmd;
protected:
    DmEntityContainer m_entContainer;           ///< 用于渲染的实体容器（对实体没有控制权）
    std::unordered_map<DmId, DmEntity*> m_entMap;    ///< 所有实体字典（含已删除）
    std::vector<DmEntity*> m_ents;                  ///< 所有实体列表
private:
    SpacialSearchTree m_searchTree;                 ///< 空间搜索树
    const DmBlock* m_ownerBlock = nullptr;          ///< 所属的块定义；为空表示模型空间
    std::size_t m_liveCount = 0;                    ///< 未删除实体计数（O(1) count()）
};

#endif //ENTITYTABLE_H
