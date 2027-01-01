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

/// @file DmHandleTable.cpp
/// @brief 文档稳定句柄池与持久句柄映射表实现

#include "DmHandleTable.h"

#include <limits>

#include "DmObject.h"
#include "YiCadLog.h"

DmObjectId DmHandleTable::bindNew(DmDocument* doc, DmObject* obj)
{
    if (!obj)
    {
        return DmObjectId{};
    }

    // 跳过 0（保留为空句柄）与已被占用的句柄值
    while (m_nextHandle == 0 || m_byHandle.find(m_nextHandle) != m_byHandle.end())
    {
        ++m_nextHandle;
    }

    const std::uint64_t handleVal = m_nextHandle++;
    m_pool.push_back(DmObjectStub{doc, DmHandle{handleVal}, obj});
    DmObjectStub* stub = &m_pool.back();
    m_byHandle.emplace(handleVal, stub);

    const DmObjectId id(stub);
    obj->setObjectId(id);
    return id;
}

DmObjectId DmHandleTable::getOrCreateStub(DmDocument* doc, DmHandle handle)
{
    if (handle.isNull())
    {
        return DmObjectId{};
    }

    const auto it = m_byHandle.find(handle.value);
    if (it != m_byHandle.end())
    {
        return DmObjectId(it->second);
    }

    m_pool.push_back(DmObjectStub{doc, handle, nullptr});
    DmObjectStub* stub = &m_pool.back();
    m_byHandle.emplace(handle.value, stub);

    if (handle.value >= m_nextHandle && handle.value < std::numeric_limits<std::uint64_t>::max())
    {
        m_nextHandle = handle.value + 1;
    }
    return DmObjectId(stub);
}

DmObjectId DmHandleTable::bindHandle(DmDocument* doc, DmHandle handle, DmObject* obj)
{
    if (!obj)
    {
        return DmObjectId{};
    }
    if (handle.isNull())
    {
        return bindNew(doc, obj);
    }

    const auto it = m_byHandle.find(handle.value);
    if (it != m_byHandle.end())
    {
        DmObjectStub* stub = it->second;
        if (stub->object == nullptr || stub->object == obj)
        {
            stub->document = doc;
            stub->object = obj;
            if (handle.value >= m_nextHandle && handle.value < std::numeric_limits<std::uint64_t>::max())
            {
                m_nextHandle = handle.value + 1;
            }
            const DmObjectId id(stub);
            obj->setObjectId(id);
            return id;
        }

        // 冲突保护：例如二次导入时未清空的自定义线型仍占用同号句柄，绝不覆写活对象 Stub
        YICAD_LOG(yicad::log::model(), yicad::LogLevel::Warning)
            << "DmHandleTable::bindHandle 检测到句柄冲突，已为新对象改配新句柄: handle="
            << handle.toHexString();
        return bindNew(doc, obj);
    }

    m_pool.push_back(DmObjectStub{doc, handle, obj});
    DmObjectStub* stub = &m_pool.back();
    m_byHandle.emplace(handle.value, stub);

    if (handle.value >= m_nextHandle && handle.value < std::numeric_limits<std::uint64_t>::max())
    {
        m_nextHandle = handle.value + 1;
    }
    const DmObjectId id(stub);
    obj->setObjectId(id);
    return id;
}

DmObjectId DmHandleTable::findByHandle(DmHandle handle) const noexcept
{
    if (handle.isNull())
    {
        return DmObjectId{};
    }
    const auto it = m_byHandle.find(handle.value);
    if (it == m_byHandle.end())
    {
        return DmObjectId{};
    }
    return DmObjectId(it->second);
}

void DmHandleTable::detachDestroyed(DmObjectId id) noexcept
{
    if (id.isNull())
    {
        return;
    }
    DmObjectStub* stub = id.m_stub;
    const auto it = m_byHandle.find(stub->handle.value);
    if (it != m_byHandle.end() && it->second == stub)
    {
        m_byHandle.erase(it);
    }
    stub->object = nullptr;
}

void DmHandleTable::unbindObject(DmObjectId id, const DmObject* expectedObj) noexcept
{
    if (id.isNull())
    {
        return;
    }
    DmObjectStub* stub = id.m_stub;
    if (stub->object == expectedObj)
    {
        stub->object = nullptr;
    }
}
