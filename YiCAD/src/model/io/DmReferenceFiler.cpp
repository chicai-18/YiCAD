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

/// @file DmReferenceFiler.cpp
/// @brief 引用收集归档器实现

#include "DmReferenceFiler.h"

#include <algorithm>

#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmDictionary.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmEntity.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLayout.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmObject.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "EntityTable.h"
#include "Tools.h"

namespace
{
[[noreturn]] void throwReadUnsupported()
{
    throw OneException("DmReferenceFiler does not support reading");
}

bool vecContains(const std::vector<DmObjectId>& vec, DmObjectId target) noexcept
{
    return std::find(vec.begin(), vec.end(), target) != vec.end();
}
} // namespace

bool DmReferenceFiler::readBool() { throwReadUnsupported(); }
std::int32_t DmReferenceFiler::readInt32() { throwReadUnsupported(); }
std::uint32_t DmReferenceFiler::readUInt32() { throwReadUnsupported(); }
std::uint64_t DmReferenceFiler::readUInt64() { throwReadUnsupported(); }
double DmReferenceFiler::readDouble() { throwReadUnsupported(); }
std::string DmReferenceFiler::readString() { throwReadUnsupported(); }
std::vector<std::byte> DmReferenceFiler::readBytes() { throwReadUnsupported(); }
GePoint3d DmReferenceFiler::readPoint3d() { throwReadUnsupported(); }
GeVector3d DmReferenceFiler::readVector3d() { throwReadUnsupported(); }
DmColor DmReferenceFiler::readColor() { throwReadUnsupported(); }
DmObjectId DmReferenceFiler::readHardPointerId() { throwReadUnsupported(); }
DmObjectId DmReferenceFiler::readSoftPointerId() { throwReadUnsupported(); }
DmObjectId DmReferenceFiler::readHardOwnershipId() { throwReadUnsupported(); }
DmObjectId DmReferenceFiler::readSoftOwnershipId() { throwReadUnsupported(); }

void DmReferenceFiler::writeHardPointerId(DmObjectId id)
{
    if (!id.isNull())
    {
        m_hardPointers.push_back(id);
    }
}

void DmReferenceFiler::writeSoftPointerId(DmObjectId id)
{
    if (!id.isNull())
    {
        m_softPointers.push_back(id);
    }
}

void DmReferenceFiler::writeHardOwnershipId(DmObjectId id)
{
    if (!id.isNull())
    {
        m_hardOwnerships.push_back(id);
    }
}

void DmReferenceFiler::writeSoftOwnershipId(DmObjectId id)
{
    if (!id.isNull())
    {
        m_softOwnerships.push_back(id);
    }
}

void DmReferenceFiler::clear()
{
    m_hardPointers.clear();
    m_softPointers.clear();
    m_hardOwnerships.clear();
    m_softOwnerships.clear();
}

std::vector<DmObjectId> DmReferenceFiler::allPointers() const
{
    std::vector<DmObjectId> out;
    out.reserve(m_hardPointers.size() + m_softPointers.size());
    out.insert(out.end(), m_hardPointers.begin(), m_hardPointers.end());
    out.insert(out.end(), m_softPointers.begin(), m_softPointers.end());
    return out;
}

std::vector<DmObjectId> DmReferenceFiler::allReferences() const
{
    std::vector<DmObjectId> out;
    out.reserve(m_hardPointers.size() + m_softPointers.size() + m_hardOwnerships.size() + m_softOwnerships.size());
    out.insert(out.end(), m_hardPointers.begin(), m_hardPointers.end());
    out.insert(out.end(), m_softPointers.begin(), m_softPointers.end());
    out.insert(out.end(), m_hardOwnerships.begin(), m_hardOwnerships.end());
    out.insert(out.end(), m_softOwnerships.begin(), m_softOwnerships.end());
    return out;
}

bool DmReferenceFiler::contains(DmObjectId targetId) const noexcept
{
    if (targetId.isNull())
    {
        return false;
    }
    return vecContains(m_hardPointers, targetId)
           || vecContains(m_softPointers, targetId)
           || vecContains(m_hardOwnerships, targetId)
           || vecContains(m_softOwnerships, targetId);
}

DmReferenceFiler DmReferenceFiler::collect(const DmObject& obj)
{
    DmReferenceFiler filer;
    obj.filerOut(filer);
    return filer;
}

bool DmReferenceFiler::references(const DmObject& obj, DmObjectId targetId)
{
    if (targetId.isNull())
    {
        return false;
    }
    return collect(obj).contains(targetId);
}

bool DmReferenceFiler::isReferencedInDocument(const DmDocument& doc,
                                              DmObjectId targetId,
                                              const DmObject* excludeOwner)
{
    if (targetId.isNull())
    {
        return false;
    }

    auto& nonConstDoc = const_cast<DmDocument&>(doc);
    bool referenced = false;

    nonConstDoc.forEachEntityTable([&](const EntityTable& table)
    {
        if (referenced)
        {
            return;
        }
        if (excludeOwner && table.ownerBlock() == excludeOwner)
        {
            return;
        }
        for (const DmEntity* entity : table)
        {
            if (!entity || entity->isErased() || entity == excludeOwner)
            {
                continue;
            }
            if (references(*entity, targetId))
            {
                referenced = true;
                return;
            }
        }
    });
    if (referenced)
    {
        return true;
    }

    auto checkTable = [&](const auto* table) -> bool
    {
        if (!table)
        {
            return false;
        }
        for (const auto* rec : *table)
        {
            if (!rec || rec->isErased() || rec == excludeOwner || rec->getId() == targetId)
            {
                continue;
            }
            if (references(*rec, targetId))
            {
                return true;
            }
        }
        return false;
    };

    if (checkTable(nonConstDoc.getLayerTable())) return true;
    if (checkTable(nonConstDoc.getLineTypeTable())) return true;
    if (checkTable(nonConstDoc.getTextStyleTable())) return true;
    if (checkTable(nonConstDoc.getDimStyleTable())) return true;
    if (checkTable(nonConstDoc.getBlockTable())) return true;
    if (checkTable(nonConstDoc.getDictionaryTable())) return true;
    if (checkTable(nonConstDoc.getLayoutTable())) return true;
    return false;
}
