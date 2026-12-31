/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */


/// @file DmObject.cpp
/// @brief CAD 对象基类实现：ID管理、删除标记、流式持久化

#include "DmObject.h"
#include "DmDocument.h"
#include "DmMemento.h"
#include "DmUndoManager.h"
#include "TableBase.h"
#include <cassert>
#include <sstream>

TYPESYSTEM_SOURCE_ABSTRACT(DmObject, DmFlags, 0)

namespace
{
struct DmObjectMemento final : IDmMemento
{
    DmObjectBaseState base;

    explicit DmObjectMemento(DmObjectBaseState b)
        : base(b)
    {
    }
};
}  // namespace

DmObject::DmObject(const DmObject& other)
    : DmFlags(other)
    , m_ulID(other.m_ulID)
    , m_pDocument(other.m_pDocument)
    , m_ownerTable(nullptr)
    , m_bIsErased(other.m_bIsErased)
    , m_revision(other.m_revision)
{
}

DmObject& DmObject::operator=(const DmObject& other)
{
    if (this != &other)
    {
        DmFlags::operator=(other);
        m_ulID = other.m_ulID;
        m_pDocument = other.m_pDocument;
        m_bIsErased = other.m_bIsErased;
        m_revision = other.m_revision;
    }
    return *this;
}

DmObjectBaseState DmObject::captureObjectBase() const
{
    DmObjectBaseState state;
    state.flags = getFlags();
    return state;
}

void DmObject::swapObjectBase(DmObjectBaseState& state)
{
    const unsigned int currentFlags = getFlags();
    setFlags(state.flags);
    state.flags = currentFlags;
}

std::unique_ptr<IDmMemento> DmObject::captureMemento() const
{
    return std::make_unique<DmObjectMemento>(captureObjectBase());
}

void DmObject::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmObjectMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapObjectBase(m->base);
    bumpRevision();
}

/// @brief 获取对象唯一标识
/// @return 对象ID
DmId DmObject::getId() const
{
    return m_ulID;
}

void DmObject::resetId()
{
    m_ulID = DmId();
}

/// @brief 获取所属文档指针
/// @return 文档指针
DmDocument* DmObject::getDocument() const
{
    return m_pDocument;
}

/// @brief 判断对象是否已被标记为删除
/// @return 已删除返回 true
bool DmObject::isErased() const
{
    return m_bIsErased;
}

/// @brief 设置对象唯一标识
/// @param id 新的ID值
void DmObject::setId(DmId id)
{
    m_ulID = id;
}

/// @brief 设置删除标记
/// @param erased 是否标记为已删除
void DmObject::setErased(bool erased)
{
    m_bIsErased = erased;
}

void DmObject::bumpRevision()
{
    ++m_revision;
    if (m_pDocument)
    {
        if (const DmUndoManager* undoMgr = m_pDocument->undoManagerPtr())
        {
            undoMgr->verifyObjectRecorded(this);
        }
    }
}

void DmObject::saveStream(OutputStream& wrt) const
{
    DmFlags::saveStream(wrt);
    wrt << (std::string)m_ulID.asString();
}

void DmObject::restoreStream(InputStream& reader, const std::vector<PAIR>& revs)
{
    int fileRev = getRevisionId("DmObject", revs);
    if (revId > fileRev)
    {
        DmFlags::restoreStream(reader, revs);
        // 老文件格式
        restoreStreamWithRev(reader, fileRev);
    }
    else
    {
        restoreStream(reader);
    }
}

void DmObject::restoreStreamWithRev(InputStream& rdr, int rev)
{
    if (rev == 0)
    {
    }
    else // big change, e.g. change supper class of DmEntity
    {
        // step1.
        // read all legacy data one by one
    }
}

void DmObject::restoreStream(InputStream& rdr)
{
    DmFlags::restoreStream(rdr);
    std::string idStr;
    rdr >> (std::string&)idStr;
    m_ulID = DmId(idStr);
}
