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

/// @file DmLayout.cpp
/// @brief 布局对象及布局对象表实现

#include "DmLayout.h"

#include <algorithm>
#include <cassert>

#include "DmBlock.h"
#include "DmChangeSet.h"
#include "DmDocument.h"
#include "DmMemento.h"
#include "IDmFiler.h"

TYPESYSTEM_SOURCE(DmLayout, DmObject, 0)

const QString DmLayout::kModelLayoutName = QStringLiteral("Model");
const QString DmLayout::kDefaultPaperLayoutName = QStringLiteral("Layout1");

namespace
{
using DmLayoutMemento = DmDataMemento<DmObjectBaseState, DmLayoutData>;
} // namespace

DmLayout::DmLayout(const DmLayoutData& data)
    : m_data(data)
{
}

DmLayout::DmLayout(const DmLayout& other)
    : DmObject(other)
    , m_data(other.m_data)
    , m_reserved(false)
{
}

DmLayout& DmLayout::operator=(const DmLayout& other)
{
    if (this != &other)
    {
        DmObject::operator=(other);
        m_data = other.m_data;
        // 保留目标对象自身的 m_reserved
    }
    return *this;
}

DmLayout* DmLayout::clone() const
{
    auto* copy = new DmLayout(*this);
    copy->resetId();
    copy->setOwnerTable(nullptr);
    return copy;
}

void DmLayout::setName(const QString& newName)
{
    if (m_data.name == newName)
    {
        return;
    }
    m_data.name = newName;
    notifyChanged();
}

void DmLayout::setBlockId(DmTypedId<DmBlock> id)
{
    if (m_data.blockId == id)
    {
        return;
    }
    m_data.blockId = id;
    notifyChanged();
}

DmBlock* DmLayout::block() const
{
    return m_data.blockId.get();
}

void DmLayout::setTabOrder(int order)
{
    if (m_data.tabOrder == order)
    {
        return;
    }
    m_data.tabOrder = order;
    notifyChanged();
}

void DmLayout::setMediaName(const QString& media)
{
    if (m_data.mediaName == media)
    {
        return;
    }
    m_data.mediaName = media;
    notifyChanged();
}

void DmLayout::setPaperSize(double width, double height)
{
    if (m_data.paperWidth == width && m_data.paperHeight == height)
    {
        return;
    }
    m_data.paperWidth = width;
    m_data.paperHeight = height;
    notifyChanged();
}

void DmLayout::setData(const DmLayoutData& data)
{
    m_data = data;
    notifyChanged();
}

void DmLayout::notifyChanged()
{
    bumpRevision();
    if (m_pDocument)
    {
        m_pDocument->changeTracker().touchTable(DmSymbolTableKind::Layout);
    }
}

std::unique_ptr<IDmMemento> DmLayout::captureMemento() const
{
    return std::make_unique<DmLayoutMemento>(captureObjectBase(), m_data);
}

void DmLayout::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmLayoutMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapObjectBase(m->base);
    std::swap(m_data, m->data);
    notifyChanged();
}

void DmLayout::filerOut(IDmFiler& filer) const
{
    DmObject::filerOut(filer);
    filer.writeBool(m_reserved);
    filer.writeQString(m_data.name);
    filer.writeSoftPointerId(m_data.blockId);
    filer.writeInt32(m_data.tabOrder);
    filer.writeBool(m_data.isModelLayout);
    filer.writeQString(m_data.mediaName);
    filer.writeDouble(m_data.paperWidth);
    filer.writeDouble(m_data.paperHeight);
    filer.writeDouble(m_data.marginLeft);
    filer.writeDouble(m_data.marginBottom);
    filer.writeDouble(m_data.marginRight);
    filer.writeDouble(m_data.marginTop);
    filer.writePoint3d(m_data.limMin);
    filer.writePoint3d(m_data.limMax);
}

void DmLayout::filerIn(IDmFiler& filer)
{
    DmObject::filerIn(filer);
    m_reserved = filer.readBool();
    m_data.name = filer.readQString();
    m_data.blockId = filer.readSoftPointerTypedId<DmBlock>();
    m_data.tabOrder = filer.readInt32();
    m_data.isModelLayout = filer.readBool();
    m_data.mediaName = filer.readQString();
    m_data.paperWidth = filer.readDouble();
    m_data.paperHeight = filer.readDouble();
    m_data.marginLeft = filer.readDouble();
    m_data.marginBottom = filer.readDouble();
    m_data.marginRight = filer.readDouble();
    m_data.marginTop = filer.readDouble();
    m_data.limMin = filer.readPoint3d();
    m_data.limMax = filer.readPoint3d();
}

// ---------------------------------------------------------------------------
// DmLayoutTable
// ---------------------------------------------------------------------------

DmLayoutTable::~DmLayoutTable()
{
    clear_direct();
}

void DmLayoutTable::startModify(DmObject* obj)
{
    if (!m_pDoc || !obj)
    {
        return;
    }
    m_pDoc->undoManager().recordModify(this, obj);
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layout);
}

void DmLayoutTable::setObjectErased(DmObject* obj, bool erased)
{
    auto* layout = static_cast<DmLayout*>(obj);
    if (!layout || layout->isErased() == erased)
    {
        return;
    }
    layout->setErased(erased);
    if (erased)
    {
        if (m_liveCount > 0)
        {
            --m_liveCount;
        }
        if (m_activeId == DmTypedId<DmLayout>(layout->getId()))
        {
            m_activeId = DmTypedId<DmLayout>{};
            if (m_pDoc)
            {
                m_pDoc->syncActiveLayoutFromTable(nullptr, true);
            }
        }
    }
    else
    {
        ++m_liveCount;
    }
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layout);
    }
}

void DmLayoutTable::onObjectModified(DmObject* obj)
{
    if (!obj)
    {
        return;
    }
    obj->update();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layout);
    }
}

void DmLayoutTable::destroyObject(DmObject* obj)
{
    destroyUnchecked(static_cast<DmLayout*>(obj));
}

void DmLayoutTable::setActiveObjectDirect(DmObject* obj)
{
    auto* layout = static_cast<DmLayout*>(obj);
    const DmTypedId<DmLayout> nextId = layout ? DmTypedId<DmLayout>(layout->getId()) : DmTypedId<DmLayout>{};
    const bool changed = (m_activeId != nextId);
    m_activeId = nextId;
    if (m_pDoc)
    {
        m_pDoc->syncActiveLayoutFromTable(layout, changed);
    }
}

bool DmLayoutTable::add(DmLayout* layout)
{
    if (!m_pDoc || !layout)
    {
        return false;
    }
    DmObjectId id = layout->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, layout);
    }
    if (find(id) != nullptr)
    {
        return false;
    }
    m_pDoc->undoManager().recordAdd(this, layout);
    return add_direct(layout);
}

bool DmLayoutTable::add_direct(DmLayout* layout)
{
    if (!m_pDoc || !layout)
    {
        return false;
    }
    DmObjectId id = layout->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, layout);
    }
    if (m_byId.find(id) != m_byId.end())
    {
        return false;
    }
    if (layout->getDocument() != m_pDoc)
    {
        layout->setDocument(m_pDoc);
    }
    layout->setOwnerTable(this);
    m_byId[id] = layout;
    m_layouts.emplace_back(layout);
    if (!layout->isErased())
    {
        ++m_liveCount;
    }
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layout);
    return true;
}

void DmLayoutTable::remove(DmObjectId id)
{
    if (!m_pDoc)
    {
        return;
    }
    auto it = m_byId.find(id);
    if (it == m_byId.end() || !it->second || it->second->isReserved())
    {
        return;
    }
    m_pDoc->undoManager().recordRemove(this, it->second);
}

void DmLayoutTable::remove(DmLayout* layout)
{
    if (layout)
    {
        remove(layout->getId());
    }
}

bool DmLayoutTable::remove_direct(DmLayout* layout)
{
    if (!layout || layout->isReserved())
    {
        return false;
    }
    return destroyUnchecked(layout);
}

void DmLayoutTable::clear_direct()
{
    std::vector<DmLayout*> layouts = std::move(m_layouts);
    m_layouts.clear();
    m_byId.clear();
    m_activeId = DmTypedId<DmLayout>{};
    m_liveCount = 0;

    for (DmLayout* layout : layouts)
    {
        if (!layout)
        {
            continue;
        }
        const DmObjectId id = layout->getId();
        if (m_pDoc)
        {
            m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layout);
            m_pDoc->handleTable().detachDestroyed(id);
        }
        delete layout;
    }
}

void DmLayoutTable::clearNonReserved_direct()
{
    std::vector<DmLayout*> kept;
    kept.reserve(m_layouts.size());
    std::vector<DmLayout*> toDelete;
    for (DmLayout* layout : m_layouts)
    {
        if (!layout)
        {
            continue;
        }
        if (layout->isReserved())
        {
            kept.push_back(layout);
        }
        else
        {
            toDelete.push_back(layout);
        }
    }
    m_layouts = std::move(kept);

    for (DmLayout* layout : toDelete)
    {
        const DmObjectId id = layout->getId();
        if (m_pDoc)
        {
            m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layout);
        }
        m_byId.erase(id);
        if (m_activeId == DmTypedId<DmLayout>(id))
        {
            m_activeId = DmTypedId<DmLayout>{};
        }
        if (m_pDoc)
        {
            m_pDoc->handleTable().detachDestroyed(id);
        }
        delete layout;
    }

    m_liveCount = 0;
    for (const DmLayout* layout : m_layouts)
    {
        if (layout && !layout->isErased())
        {
            ++m_liveCount;
        }
    }
}

DmLayout* DmLayoutTable::find(DmObjectId id)
{
    auto it = m_byId.find(id);
    return (it == m_byId.end()) ? nullptr : it->second;
}

const DmLayout* DmLayoutTable::find(DmObjectId id) const
{
    auto it = m_byId.find(id);
    return (it == m_byId.end()) ? nullptr : it->second;
}

DmLayout* DmLayoutTable::find(const QString& name)
{
    for (DmLayout* layout : m_layouts)
    {
        if (layout && !layout->isErased() && layout->name() == name)
        {
            return layout;
        }
    }
    return nullptr;
}

const DmLayout* DmLayoutTable::find(const QString& name) const
{
    for (const DmLayout* layout : m_layouts)
    {
        if (layout && !layout->isErased() && layout->name() == name)
        {
            return layout;
        }
    }
    return nullptr;
}

void DmLayoutTable::activate(DmLayout* layout)
{
    if (!m_pDoc || !layout || !find(layout->getId()))
    {
        return;
    }
    m_pDoc->undoManager().recordActivate(this, layout);
}

void DmLayoutTable::activate_direct(DmLayout* layout)
{
    setActiveObjectDirect(layout);
}

DmLayoutTable::iterator DmLayoutTable::begin()
{
    return iterator(m_layouts.begin(), m_layouts.end());
}

DmLayoutTable::iterator DmLayoutTable::end()
{
    return iterator(m_layouts.end());
}

DmLayoutTable::const_iterator DmLayoutTable::begin() const
{
    return const_iterator(m_layouts.begin(), m_layouts.end());
}

DmLayoutTable::const_iterator DmLayoutTable::end() const
{
    return const_iterator(m_layouts.end());
}

bool DmLayoutTable::destroyUnchecked(DmLayout* layout)
{
    if (!layout)
    {
        return false;
    }
    const DmObjectId id = layout->getId();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Layout);
    }
    auto it = std::find(m_layouts.begin(), m_layouts.end(), layout);
    if (it != m_layouts.end())
    {
        m_layouts.erase(it);
    }
    m_byId.erase(id);
    if (!layout->isErased() && m_liveCount > 0)
    {
        --m_liveCount;
    }
    if (m_activeId == DmTypedId<DmLayout>(id))
    {
        m_activeId = DmTypedId<DmLayout>{};
        if (m_pDoc)
        {
            m_pDoc->syncActiveLayoutFromTable(nullptr, true);
        }
    }
    if (m_pDoc)
    {
        m_pDoc->handleTable().detachDestroyed(id);
    }
    delete layout;
    return true;
}
