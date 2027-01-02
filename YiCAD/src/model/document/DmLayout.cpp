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

void DmLayout::saveStream(OutputStream& wrt) const
{
    DmObject::saveStream(wrt);
    wrt << m_data.name.toStdString()
        << static_cast<std::uint64_t>(m_data.blockId.handle().value)
        << m_data.tabOrder
        << m_data.isModelLayout
        << m_data.mediaName.toStdString()
        << m_data.paperWidth
        << m_data.paperHeight
        << m_data.marginLeft
        << m_data.marginBottom
        << m_data.marginRight
        << m_data.marginTop
        << m_data.limMin.x << m_data.limMin.y << m_data.limMin.z
        << m_data.limMax.x << m_data.limMax.y << m_data.limMax.z;
}

void DmLayout::restoreStream(InputStream& reader, const std::vector<PAIR>& revs)
{
    const int fileRev = getRevisionId("DmLayout", revs);
    if (revId > fileRev)
    {
        DmObject::restoreStream(reader, revs);
        restoreStreamWithRev(reader, fileRev);
    }
    else
    {
        restoreStream(reader);
    }
}

void DmLayout::restoreStreamWithRev(InputStream& /*rdr*/, int /*rev*/)
{
}

void DmLayout::restoreStream(InputStream& rdr)
{
    DmObject::restoreStream(rdr);
    std::string name;
    std::uint64_t blockHandle = 0;
    std::string mediaName;
    rdr >> name
        >> blockHandle
        >> m_data.tabOrder
        >> m_data.isModelLayout
        >> mediaName
        >> m_data.paperWidth
        >> m_data.paperHeight
        >> m_data.marginLeft
        >> m_data.marginBottom
        >> m_data.marginRight
        >> m_data.marginTop
        >> m_data.limMin.x >> m_data.limMin.y >> m_data.limMin.z
        >> m_data.limMax.x >> m_data.limMax.y >> m_data.limMax.z;
    m_data.name = QString::fromStdString(name);
    m_data.mediaName = QString::fromStdString(mediaName);
    if (m_pDocument && blockHandle != 0)
    {
        m_data.blockId = DmTypedId<DmBlock>(
            m_pDocument->handleTable().getOrCreateStub(m_pDocument, DmHandle{blockHandle}));
    }
    else
    {
        m_data.blockId = DmTypedId<DmBlock>{};
    }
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
