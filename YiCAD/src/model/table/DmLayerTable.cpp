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

/// @file DmLayerTable.cpp
/// @brief 图层表实现

#include "DmLayerTable.h"

#include "Debug.h"
#include "DmLayer.h"
#include "DmDocument.h"

DmLayerTable::DmLayerTable()
{
}

DmLayerTable::~DmLayerTable()
{
    for (auto l : m_layers)
    {
        delete l;
    }
    m_layers.clear();
}

unsigned int DmLayerTable::count() const
{
    unsigned int size = 0;
    for (auto layer : m_layers)
    {
        if (!layer->isErased())
        {
            size++;
        }
    }
    return size;
}

/// @brief 按名称激活图层
void DmLayerTable::activate(const QString& name)
{
    activate(find(name));
}

/// @brief 激活图层
void DmLayerTable::activate(DmLayer* layer)
{
    if (!m_pDoc || !layer || !find(layer->getId()))
    {
        return;
    }
    m_pDoc->undoManager().recordActivate(this, layer);
}

/// @brief 获取当前激活的图层
DmLayer* DmLayerTable::getActive()
{
    return m_pActiveLayer;
}

/// @brief 查找图层（不能获得已删除的）
DmLayer* DmLayerTable::find(const QString& name)
{
    DmLayer* ret = NULL;

    for (int i = 0; i < m_layers.size(); ++i)
    {
        DmLayer* l = m_layers.at(i);
        if (l->isErased())
            continue;
        if (l->getName() == name)
        {
            ret = l;
            break;
        }
    }
    return ret;
}

/// @brief 开始修改图层
void DmLayerTable::startModify(DmObject *e)
{
    if (!m_pDoc || !e)
    {
        return;
    }
    m_pDoc->undoManager().recordModify(this, e);
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layer);
}

/// @brief 添加图层
void DmLayerTable::add(DmLayer *e)
{
    if (!m_pDoc || !e)
    {
        return;
    }
    DmObjectId id = e->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, e);
    }
    if (find(id) != nullptr)
    {
        return;
    }
    // 先记录 AddObjectOp，再执行 add_direct 避免写屏障误报
    m_pDoc->undoManager().recordAdd(this, e);
    add_direct(e);
}

/// @brief 通过 id 移除图层
void DmLayerTable::remove(DmObjectId id)
{
    if (!m_pDoc)
    {
        return;
    }
    auto it = m_layerMap.find(id);
    if (it == m_layerMap.end())
    {
        return;
    }
    m_pDoc->undoManager().recordRemove(this, it->second);
}

/// @brief 移除图层
void DmLayerTable::remove(DmLayer *e)
{
    if (!e)
    {
        return;
    }
    remove(e->getId());
}

/// @brief 直接添加图层
bool DmLayerTable::add_direct(DmLayer *e)
{
    if (!m_pDoc || !e)
        return false;
    DmObjectId id = e->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, e);
    }
    auto it = m_layerMap.find(id);
    if (it != m_layerMap.end())
        return false;
    if (e->getDocument() != m_pDoc)
    {
        e->setDocument(m_pDoc);
    }
    e->setOwnerTable(this);
    m_layerMap[id] = e;
    m_layers.emplace_back(e);
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layer);
    return true;
}

/// @brief 直接删除图层
bool DmLayerTable::remove_direct(DmLayer* e)
{
    if (!e)
        return false;
    const DmObjectId id = e->getId();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layer);
    }
    auto it2 = std::find(m_layers.begin(), m_layers.end(), e);
    if (it2 != m_layers.end())
    {
        m_layers.erase(it2);
    }
    m_layerMap.erase(id);
    if (m_pActiveLayer == e)
    {
        m_pActiveLayer = nullptr;
    }
    if (m_pDoc)
    {
        m_pDoc->handleTable().detachDestroyed(id);
    }
    delete e;
    return true;
}

void DmLayerTable::setObjectErased(DmObject* obj, bool erased)
{
    auto* layer = static_cast<DmLayer*>(obj);
    if (!layer || layer->isErased() == erased)
    {
        return;
    }
    layer->setErased(erased);
    if (erased && m_pActiveLayer == layer)
    {
        m_pActiveLayer = nullptr;
    }
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layer);
    }
}

void DmLayerTable::onObjectModified(DmObject* obj)
{
    if (!obj)
    {
        return;
    }
    obj->update();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layer);
    }
}

void DmLayerTable::destroyObject(DmObject* obj)
{
    remove_direct(static_cast<DmLayer*>(obj));
}

void DmLayerTable::setActiveObjectDirect(DmObject* obj)
{
    m_pActiveLayer = static_cast<DmLayer*>(obj);
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layer);
    }
}

DmLayerTable::iterator DmLayerTable::begin()
{
    return DmLayerTable::iterator(m_layers.begin(), m_layers.end());
}

DmLayerTable::iterator DmLayerTable::end()
{
    return DmLayerTable::iterator(m_layers.end());
}

/// @brief 直接激活图层
void DmLayerTable::activate_direct(DmLayer *layer)
{
    m_pActiveLayer = layer;
}

/// @brief 直接激活图层（按名称）
void DmLayerTable::activate_direct(const QString& name)
{
    activate_direct(find(name));
}

/// @brief 通过 id 查找图层
DmLayer *DmLayerTable::find(DmObjectId id)
{
    auto it = m_layerMap.find(id);
    if (it == m_layerMap.end())
        return nullptr;
    return it->second;
}

/// @brief 设置关联文档并初始化
void DmLayerTable::setDocument(DmDocument *pDoc)
{
    IDmObjectTable::setDocument(pDoc);
    addMissingDefaults();
}

/// @brief 补上缺少的 "0" 图层；没有当前图层时以它为当前
void DmLayerTable::addMissingDefaults()
{
    DmLayer* layer0 = find(QStringLiteral("0"));
    if (!layer0)
    {
        layer0 = new DmLayer("0");
        layer0->setDocument(m_pDoc);
        add_direct(layer0);
    }
    if (!m_pActiveLayer)
    {
        m_pActiveLayer = layer0;
    }
}

/// @brief 直接删除全部图层（不产生命令），当前图层随之置空
void DmLayerTable::clear_direct()
{
    for (DmLayer* layer : m_layers)
    {
        if (m_pDoc)
        {
            m_pDoc->handleTable().detachDestroyed(layer->getId());
        }
        delete layer;
    }
    m_layers.clear();
    m_layerMap.clear();
    m_pActiveLayer = nullptr;
}
