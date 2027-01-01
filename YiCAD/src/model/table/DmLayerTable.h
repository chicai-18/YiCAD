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

/// @file DmLayerTable.h
/// @brief 图层表，管理文档中所有图层对象

#ifndef DMLAYERTABLE_H
#define DMLAYERTABLE_H

#include <vector>

#include "DmLayer.h"
#include "TableBase.h"

/// @brief 图层表
/// @details 用来维护文档里的所有图层对象
class DmLayerTable : public IDmObjectTable
{
public:
    using iterator = FilterIterator<std::vector<DmLayer*>::iterator>;
public:
    DmLayerTable();
    virtual ~DmLayerTable();
    void setDocument(DmDocument *pDoc) override;

    void startModify(DmObject* e) override;
    void setObjectErased(DmObject* obj, bool erased) override;
    void onObjectModified(DmObject* obj) override;
    void destroyObject(DmObject* obj) override;
    DmObject* getActiveObject() const override { return m_pActiveLayer; }
    void setActiveObjectDirect(DmObject* obj) override;
    DmTableKind tableKind() const override { return DmTableKind::Layer; }

    /// @brief 补上新文档自带而表里缺少的 "0" 图层
    /// @details 已有的同名图层不动；没有当前图层时以 "0" 为当前
    void addMissingDefaults();

    /// @brief 直接删除全部图层（不产生命令），当前图层随之置空
    void clear_direct();

    /// @brief 添加图层
    void add(DmLayer* e);
    /// @brief 通过 id 移除图层
    void remove(DmObjectId id);
    /// @brief 移除图层
    void remove(DmLayer* e);
    /// @brief 查找图层（不能获得已删除的图层）
    DmLayer* find(const QString& name);
    /// @brief 通过 id 查找图层，采用此方法可获得已删除的（未从内存删除）图层
    DmLayer* find(DmObjectId id);
    /// @brief 表中不存在该实体，直接添加
    bool add_direct(DmLayer* e);
    /// @brief 直接删除从表中实体
    bool remove_direct(DmLayer* e);

    iterator begin();
    iterator end();

    unsigned int count() const;

    /// @brief 按名称激活图层
    void activate(const QString& name);
    /// @brief 激活图层
    void activate(DmLayer* layer);
    /// @brief 直接激活图层（不产生命令）
    void activate_direct(const QString& name);
    /// @brief 直接激活图层
    void activate_direct(DmLayer* layer);
    /// @brief 获取当前激活的图层
    DmLayer* getActive();

private:
    std::unordered_map<DmObjectId, DmLayer*>  m_layerMap;     ///< 图层字典（包含已删除但未清理的图层）
    std::vector<DmLayer*>               m_layers;       ///< 图层列表（包含已删除但未清理的图层）
    DmLayer*                            m_pActiveLayer = nullptr; ///< 当前激活的图层
};

#endif
