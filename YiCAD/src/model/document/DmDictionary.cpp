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

/// @file DmDictionary.cpp
/// @brief 命名字典对象及字典对象表实现

#include "DmDictionary.h"

#include <algorithm>
#include <cassert>

#include "DmChangeSet.h"
#include "DmDocument.h"
#include "DmMemento.h"

TYPESYSTEM_SOURCE(DmDictionary, DmObject, 0)

const QString DmDictionary::kAcadLayoutKey = QStringLiteral("ACAD_LAYOUT");

namespace
{
struct DmDictionaryMemento final : IDmMemento
{
    DmObjectBaseState base;
    std::map<QString, DmObjectId> entries;
    DmObjectId ownerDictId;

    DmDictionaryMemento(DmObjectBaseState b, std::map<QString, DmObjectId> e, DmObjectId owner)
        : base(std::move(b))
        , entries(std::move(e))
        , ownerDictId(owner)
    {
    }

    std::size_t memoryBytes() const override
    {
        return sizeof(*this) + entries.size() * (sizeof(QString) + sizeof(DmObjectId) + 32);
    }
};
} // namespace

DmDictionary::DmDictionary(const DmDictionary& other)
    : DmObject(other)
    , m_entries(other.m_entries)
    , m_ownerDictId(other.m_ownerDictId)
    , m_reserved(false)
{
}

DmDictionary& DmDictionary::operator=(const DmDictionary& other)
{
    if (this != &other)
    {
        DmObject::operator=(other);
        m_entries = other.m_entries;
        m_ownerDictId = other.m_ownerDictId;
        // 保留目标对象自身的 m_reserved
    }
    return *this;
}

DmDictionary* DmDictionary::clone() const
{
    auto* copy = new DmDictionary(*this);
    copy->resetId();
    copy->setOwnerTable(nullptr);
    return copy;
}

DmObjectId DmDictionary::getAt(const QString& key) const
{
    const auto it = m_entries.find(key);
    return (it == m_entries.end()) ? DmObjectId{} : it->second;
}

bool DmDictionary::contains(const QString& key) const
{
    return m_entries.find(key) != m_entries.end();
}

bool DmDictionary::setAt(const QString& key, DmObjectId objectId)
{
    if (key.isEmpty())
    {
        return false;
    }
    const auto it = m_entries.find(key);
    if (it != m_entries.end() && it->second == objectId)
    {
        return false;
    }
    m_entries.insert_or_assign(key, objectId);
    notifyChanged();
    return true;
}

bool DmDictionary::remove(const QString& key)
{
    if (m_entries.erase(key) == 0)
    {
        return false;
    }
    notifyChanged();
    return true;
}

void DmDictionary::clear()
{
    if (m_entries.empty())
    {
        return;
    }
    m_entries.clear();
    notifyChanged();
}

void DmDictionary::notifyChanged()
{
    bumpRevision();
    if (m_pDocument)
    {
        m_pDocument->changeTracker().touchTable(DmSymbolTableKind::Dictionary);
    }
}

std::unique_ptr<IDmMemento> DmDictionary::captureMemento() const
{
    return std::make_unique<DmDictionaryMemento>(captureObjectBase(), m_entries, m_ownerDictId);
}

void DmDictionary::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmDictionaryMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapObjectBase(m->base);
    std::swap(m_entries, m->entries);
    std::swap(m_ownerDictId, m->ownerDictId);
    notifyChanged();
}

void DmDictionary::saveStream(OutputStream& wrt) const
{
    DmObject::saveStream(wrt);
    wrt << static_cast<std::uint64_t>(m_ownerDictId.handle().value);
    wrt << static_cast<std::uint32_t>(m_entries.size());
    for (const auto& [key, id] : m_entries)
    {
        wrt << key.toStdString() << static_cast<std::uint64_t>(id.handle().value);
    }
}

void DmDictionary::restoreStream(InputStream& reader, const std::vector<PAIR>& revs)
{
    const int fileRev = getRevisionId("DmDictionary", revs);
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

void DmDictionary::restoreStreamWithRev(InputStream& /*rdr*/, int /*rev*/)
{
}

void DmDictionary::restoreStream(InputStream& rdr)
{
    DmObject::restoreStream(rdr);
    std::uint64_t ownerHandle = 0;
    std::uint32_t count = 0;
    rdr >> ownerHandle >> count;
    if (m_pDocument && ownerHandle != 0)
    {
        m_ownerDictId = m_pDocument->handleTable().getOrCreateStub(m_pDocument, DmHandle{ownerHandle});
    }
    else
    {
        m_ownerDictId = DmObjectId{};
    }

    m_entries.clear();
    for (std::uint32_t i = 0; i < count; ++i)
    {
        std::string key;
        std::uint64_t entryHandle = 0;
        rdr >> key >> entryHandle;
        DmObjectId id;
        if (m_pDocument && entryHandle != 0)
        {
            id = m_pDocument->handleTable().getOrCreateStub(m_pDocument, DmHandle{entryHandle});
        }
        m_entries.insert_or_assign(QString::fromStdString(key), id);
    }
}

// ---------------------------------------------------------------------------
// DmDictionaryTable
// ---------------------------------------------------------------------------

DmDictionaryTable::~DmDictionaryTable()
{
    clear_direct();
}

void DmDictionaryTable::startModify(DmObject* obj)
{
    if (!m_pDoc || !obj)
    {
        return;
    }
    m_pDoc->undoManager().recordModify(this, obj);
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Dictionary);
}

void DmDictionaryTable::setObjectErased(DmObject* obj, bool erased)
{
    auto* dict = static_cast<DmDictionary*>(obj);
    if (!dict || dict->isErased() == erased)
    {
        return;
    }
    dict->setErased(erased);
    if (erased)
    {
        if (m_liveCount > 0)
        {
            --m_liveCount;
        }
    }
    else
    {
        ++m_liveCount;
    }
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Dictionary);
    }
}

void DmDictionaryTable::onObjectModified(DmObject* obj)
{
    if (!obj)
    {
        return;
    }
    obj->update();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Dictionary);
    }
}

void DmDictionaryTable::destroyObject(DmObject* obj)
{
    destroyUnchecked(static_cast<DmDictionary*>(obj));
}

bool DmDictionaryTable::add(DmDictionary* dict)
{
    if (!m_pDoc || !dict)
    {
        return false;
    }
    DmObjectId id = dict->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, dict);
    }
    if (find(id) != nullptr)
    {
        return false;
    }
    m_pDoc->undoManager().recordAdd(this, dict);
    return add_direct(dict);
}

bool DmDictionaryTable::add_direct(DmDictionary* dict)
{
    if (!m_pDoc || !dict)
    {
        return false;
    }
    DmObjectId id = dict->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, dict);
    }
    if (m_byId.find(id) != m_byId.end())
    {
        return false;
    }
    if (dict->getDocument() != m_pDoc)
    {
        dict->setDocument(m_pDoc);
    }
    dict->setOwnerTable(this);
    m_byId[id] = dict;
    m_dicts.emplace_back(dict);
    if (!dict->isErased())
    {
        ++m_liveCount;
    }
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Dictionary);
    return true;
}

void DmDictionaryTable::remove(DmObjectId id)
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

void DmDictionaryTable::remove(DmDictionary* dict)
{
    if (dict)
    {
        remove(dict->getId());
    }
}

bool DmDictionaryTable::remove_direct(DmDictionary* dict)
{
    if (!dict || dict->isReserved())
    {
        return false;
    }
    return destroyUnchecked(dict);
}

void DmDictionaryTable::clear_direct()
{
    std::vector<DmDictionary*> dicts = std::move(m_dicts);
    m_dicts.clear();
    m_byId.clear();
    m_liveCount = 0;

    for (DmDictionary* dict : dicts)
    {
        if (!dict)
        {
            continue;
        }
        const DmObjectId id = dict->getId();
        if (m_pDoc)
        {
            m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Dictionary);
            m_pDoc->handleTable().detachDestroyed(id);
        }
        delete dict;
    }
}

void DmDictionaryTable::clearNonReserved_direct()
{
    std::vector<DmDictionary*> kept;
    kept.reserve(m_dicts.size());
    std::vector<DmDictionary*> toDelete;
    for (DmDictionary* dict : m_dicts)
    {
        if (!dict)
        {
            continue;
        }
        if (dict->isReserved())
        {
            kept.push_back(dict);
        }
        else
        {
            toDelete.push_back(dict);
        }
    }
    m_dicts = std::move(kept);

    for (DmDictionary* dict : toDelete)
    {
        const DmObjectId id = dict->getId();
        if (m_pDoc)
        {
            m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Dictionary);
        }
        m_byId.erase(id);
        if (m_pDoc)
        {
            m_pDoc->handleTable().detachDestroyed(id);
        }
        delete dict;
    }

    m_liveCount = 0;
    for (const DmDictionary* dict : m_dicts)
    {
        if (dict && !dict->isErased())
        {
            ++m_liveCount;
        }
    }
}

DmDictionary* DmDictionaryTable::find(DmObjectId id)
{
    auto it = m_byId.find(id);
    return (it == m_byId.end()) ? nullptr : it->second;
}

const DmDictionary* DmDictionaryTable::find(DmObjectId id) const
{
    auto it = m_byId.find(id);
    return (it == m_byId.end()) ? nullptr : it->second;
}

DmDictionaryTable::iterator DmDictionaryTable::begin()
{
    return iterator(m_dicts.begin(), m_dicts.end());
}

DmDictionaryTable::iterator DmDictionaryTable::end()
{
    return iterator(m_dicts.end());
}

DmDictionaryTable::const_iterator DmDictionaryTable::begin() const
{
    return const_iterator(m_dicts.begin(), m_dicts.end());
}

DmDictionaryTable::const_iterator DmDictionaryTable::end() const
{
    return const_iterator(m_dicts.end());
}

bool DmDictionaryTable::destroyUnchecked(DmDictionary* dict)
{
    if (!dict)
    {
        return false;
    }
    const DmObjectId id = dict->getId();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::Dictionary);
    }
    auto it = std::find(m_dicts.begin(), m_dicts.end(), dict);
    if (it != m_dicts.end())
    {
        m_dicts.erase(it);
    }
    m_byId.erase(id);
    if (!dict->isErased() && m_liveCount > 0)
    {
        --m_liveCount;
    }
    if (m_pDoc)
    {
        m_pDoc->handleTable().detachDestroyed(id);
    }
    delete dict;
    return true;
}
