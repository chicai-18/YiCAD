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

/// @file DmLineTypeTable.cpp
/// @brief 线型表实现

#include "DmLineTypeTable.h"
#include "LineTypeTableCmd.h"
#include "DmDocument.h"

bool LineType::isLinetypeByLayerName(const QString& name)
{
    return name.compare(ByLayer, Qt::CaseInsensitive) == 0;
}

bool LineType::isLinetypeByBlockName(const QString& name)
{
    return name.compare(ByBlock, Qt::CaseInsensitive) == 0;
}

bool LineType::isLinetypeContinuousName(const QString& name)
{
    return name.compare(Continuous, Qt::CaseInsensitive) == 0;
}

DmLineType* DmLineTypeTable::Continuous = new DmLineType(DmLineTypeData(LineType::Continuous, "Continuous __________", "__________", {}));
DmLineType* DmLineTypeTable::DashLine = new DmLineType(DmLineTypeData(LineType::DashLine, "DashLine _ _ _ _ _ ", "_ _ _ _ _ ", { 5,-5 }));

DmLineTypeTable::DmLineTypeTable()
    : m_lineTypes(),
      m_pActLineType(nullptr)
{
}

DmLineTypeTable::~DmLineTypeTable()
{
    for (auto l : m_lineTypes)
    {
        delete l;
    }
    m_lineTypes.clear();
}

/// @brief 设置关联文档并创建保留记录
void DmLineTypeTable::setDocument(DmDocument *pDoc)
{
    IDmObjectTable::setDocument(pDoc);
    // ByLayer、ByBlock 只有名字（同 AutoCAD/ODA），外观只给线型下拉框显示一条实线；Continuous 是没有图案的实线
    m_byLayer = new DmLineType(DmLineTypeData(LineType::ByLayer, QString(), "__________", {}));
    add_direct(m_byLayer);
    m_byBlock = new DmLineType(DmLineTypeData(LineType::ByBlock, QString(), "__________", {}));
    add_direct(m_byBlock);
    m_continuous = new DmLineType(DmLineTypeTable::Continuous);
    add_direct(m_continuous);
    activate_direct(m_byLayer); // 与初始（第一个）一致
}

bool DmLineTypeTable::isByLayer(const DmLineType* lineType)
{
    DmDocument* doc = lineType ? lineType->getDocument() : nullptr;
    return doc && lineType == doc->getLineTypeTable()->getLineTypeByLayer();
}

bool DmLineTypeTable::isByBlock(const DmLineType* lineType)
{
    DmDocument* doc = lineType ? lineType->getDocument() : nullptr;
    return doc && lineType == doc->getLineTypeTable()->getLineTypeByBlock();
}

bool DmLineTypeTable::isReserved(const DmLineType* lineType) const
{
    return lineType && (lineType == m_byLayer || lineType == m_byBlock || lineType == m_continuous);
}

/// @brief 开始修改线型
void DmLineTypeTable::startModify(DmObject* e)
{
    DmLineType* ent = static_cast<DmLineType*>(e);
    LineTypeTableModifyCmd* cmd = new LineTypeTableModifyCmd(this, ent);
    m_pDoc->getCmdManager()->addToCurrentCmd(cmd);
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::LineType);
}

/// @brief 添加线型
void DmLineTypeTable::add(DmLineType* e)
{
    if (!m_pDoc)
        return;
    DmId id = e->getId();
    if (!id.isValid())
    {
        id = m_pDoc->getIdManager()->assignID(e);
    }
    LineTypeTableAddCmd* cmd = new LineTypeTableAddCmd(this, e);
    m_pDoc->getCmdManager()->addAndExecuteCmd(cmd);
}

/// @brief 通过 id 移除线型
void DmLineTypeTable::remove(DmId id)
{
    if (!m_pDoc)
        return;
    auto it = m_lineTypeMap.find(id);
    if (it == m_lineTypeMap.end() || isReserved(it->second))
        return;
    LineTypeTableRemoveCmd* cmd = new LineTypeTableRemoveCmd(this, it->second);
    m_pDoc->getCmdManager()->addAndExecuteCmd(cmd);
}

/// @brief 移除线型
void DmLineTypeTable::remove(DmLineType* e)
{
    remove(e->getId());
}

/// @brief 查找线型
DmLineType* DmLineTypeTable::find(const QString& name)
{
    DmLineType* ret = NULL;

    for (int i = 0; i < m_lineTypes.size(); ++i)
    {
        DmLineType* l = m_lineTypes.at(i);
        if (l->isErased())
            continue;
        if (l->getLineTypeName() == name)
        {
            ret = l;
            break;
        }
    }
    return ret;
}

/// @brief 通过 id 查找线型
DmLineType* DmLineTypeTable::find(const DmId& id)
{
    auto it = m_lineTypeMap.find(id);
    if (it == m_lineTypeMap.end())
        return nullptr;
    return it->second;
}

/// @brief 直接添加线型
bool DmLineTypeTable::add_direct(DmLineType* e)
{
    if (!m_pDoc || !e)
        return false;
    DmId id = e->getId();
    if (!id.isValid())
    {
        id = m_pDoc->getIdManager()->assignID(e);
    }
    else if (!m_pDoc->getIdManager()->isExistGUID(id))
    {
        // 读盘时对象已携带原 ID，确保登记进 DmIdManager 以便 findObject(id) 命中
        m_pDoc->getIdManager()->assignID(e, id);
    }
    auto it = m_lineTypeMap.find(id);
    if (it != m_lineTypeMap.end())
        return false;
    e->setDocument(m_pDoc);  // 记录知道所属文档，isByLayer() 等由它找到文档的保留记录
    e->setOwnerTable(this);
    m_lineTypeMap[id] = e;
    m_lineTypes.emplace_back(e);
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::LineType);
    return true;
}

/// @brief 直接删除线型
bool DmLineTypeTable::remove_direct(DmLineType* e)
{
    if (!e)
        return false;
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::LineType);
    }
    auto it2 = std::find(m_lineTypes.begin(), m_lineTypes.end(), e);
    if (it2 != m_lineTypes.end())
    {
        m_lineTypes.erase(it2);
    }
    m_lineTypeMap.erase(e->getId());
    if (m_pActLineType == e)
    {
        m_pActLineType = nullptr;
    }
    if (m_pDoc)
    {
        m_pDoc->getIdManager()->removeID(e->getId());
    }
    delete e;
    return true;
}

void DmLineTypeTable::setObjectErased(DmObject* obj, bool erased)
{
    auto* lineType = static_cast<DmLineType*>(obj);
    if (!lineType || lineType->isErased() == erased)
    {
        return;
    }
    lineType->setErased(erased);
    if (erased && m_pActLineType == lineType)
    {
        m_pActLineType = nullptr;
    }
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::LineType);
    }
}

void DmLineTypeTable::onObjectModified(DmObject* obj)
{
    if (!obj)
    {
        return;
    }
    obj->update();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::LineType);
    }
}

void DmLineTypeTable::destroyObject(DmObject* obj)
{
    remove_direct(static_cast<DmLineType*>(obj));
}

void DmLineTypeTable::setActiveObjectDirect(DmObject* obj)
{
    m_pActLineType = static_cast<DmLineType*>(obj);
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::LineType);
    }
}

DmLineTypeTable::iterator DmLineTypeTable::begin()
{
    return DmLineTypeTable::iterator(m_lineTypes.begin(), m_lineTypes.end());
}

DmLineTypeTable::iterator DmLineTypeTable::end()
{
    return DmLineTypeTable::iterator(m_lineTypes.end());
}

unsigned int DmLineTypeTable::count() const
{
    unsigned int size = 0;
    for (auto lineType : m_lineTypes)
    {
        if (!lineType->isErased())
        {
            size++;
        }
    }
    return size;
}

/// @brief 按名称激活线型
void DmLineTypeTable::activate(const QString& name)
{
    activate(find(name));
}

/// @brief 激活线型
void DmLineTypeTable::activate(DmLineType* lineType)
{
    LineTypeTableActivateCmd* cmd = new LineTypeTableActivateCmd(this, lineType);
    m_pDoc->getCmdManager()->addAndExecuteCmd(cmd);
}

/// @brief 直接激活线型
void DmLineTypeTable::activate_direct(DmLineType* layer)
{
    m_pActLineType = layer;
}

/// @brief 获取当前激活的线型
DmLineType* DmLineTypeTable::getActive()
{
    return m_pActLineType;
}

/// @brief 删除所有静态线型实例
void DmLineTypeTable::deleteStaticLineTypes()
{
    if (Continuous)
    {
        delete Continuous;
        Continuous = nullptr;
    }
    if (DashLine)
    {
        delete DashLine;
        DashLine = nullptr;
    }
}
