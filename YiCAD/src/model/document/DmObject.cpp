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

TYPESYSTEM_SOURCE_ABSTRACT(DmObject, Persistence, 0)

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
    : Persistence(other)
    , m_objectId()
    , m_pDocument(other.m_pDocument)
    , m_ownerTable(nullptr)
    , m_bIsErased(false)
    , m_revision(0)
    , m_varList(other.m_varList)
{
}

DmObject& DmObject::operator=(const DmObject& other)
{
    if (this != &other)
    {
        Persistence::operator=(other);
        m_objectId = other.m_objectId;
        m_pDocument = other.m_pDocument;
        m_bIsErased = other.m_bIsErased;
        m_revision = other.m_revision;
        m_varList = other.m_varList;
    }
    return *this;
}

DmObjectBaseState DmObject::captureObjectBase() const
{
    DmObjectBaseState state;
    state.userVars = m_varList;
    return state;
}

void DmObject::swapObjectBase(DmObjectBaseState& state)
{
    std::swap(m_varList, state.userVars);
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

/// @brief 获取对象运行时标识
/// @return 运行时对象标识
DmObjectId DmObject::getId() const noexcept
{
    return m_objectId;
}

void DmObject::resetId() noexcept
{
    m_objectId = DmObjectId{};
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

/// @brief 绑定对象运行时标识
/// @param id 新的运行时标识
void DmObject::setObjectId(DmObjectId id) noexcept
{
    m_objectId = id;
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

QString DmObject::getUserDefVar(const QString& key) const
{
    const auto it = m_varList.find(key);
    if (it == m_varList.end())
    {
        return QString();
    }
    return it->second;
}

std::vector<QString> DmObject::getAllKeys() const
{
    std::vector<QString> ret;
    ret.reserve(m_varList.size());
    for (const auto& v : m_varList)
    {
        ret.push_back(v.first);
    }
    return ret;
}

void DmObject::setUserDefVar(QString key, QString val)
{
    m_varList.insert_or_assign(std::move(key), std::move(val));
}

void DmObject::delUserDefVar(QString key)
{
    m_varList.erase(key);
}

void DmObject::saveStream(OutputStream& wrt) const
{
    wrt << static_cast<std::uint64_t>(m_objectId.handle().value);
}

void DmObject::restoreStream(InputStream& reader, const std::vector<PAIR>& revs)
{
    int fileRev = getRevisionId("DmObject", revs);
    if (revId > fileRev)
    {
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
    std::uint64_t handleVal = 0;
    rdr >> handleVal;
    if (m_pDocument && handleVal != 0)
    {
        m_pDocument->handleTable().bindHandle(m_pDocument, DmHandle{handleVal}, this);
    }
    else
    {
        m_objectId = DmObjectId{};
    }
}
