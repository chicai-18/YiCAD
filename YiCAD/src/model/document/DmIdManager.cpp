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


/// @file DmIdManager.cpp
/// @brief 实体ID管理器实现，使用 thread_local PRNG 生成 UUID v4 唯一ID

#include "DmIdManager.h"

#include <array>
#include <cstdint>
#include <random>
#include <string>

namespace
{
/// @brief 使用线程局部持久化 64 位 PRNG 生成 RFC 4122 UUID v4 字符串
/// @details 避免每次分配实体 ID 时重复构造 boost::uuids::random_generator() 触发系统加密源初始化
std::string generateUuidV4String()
{
    static thread_local std::mt19937_64 engine = []() {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd()};
        return std::mt19937_64(seq);
    }();

    uint64_t hi = engine();
    uint64_t lo = engine();
    // 设置 UUID version = 4（字节 6 高 4 位）与 variant = 10xx（字节 8 高 2 位）
    hi = (hi & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL;
    lo = (lo & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL;

    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(36, '-');
    auto writeHex = [&](std::size_t pos, uint64_t value, int digits) {
        for (int i = digits - 1; i >= 0; --i)
        {
            out[pos + static_cast<std::size_t>(i)] = kHex[value & 0xFU];
            value >>= 4;
        }
    };

    // 格式：xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx
    writeHex(0, hi >> 32, 8);
    writeHex(9, (hi >> 16) & 0xFFFFU, 4);
    writeHex(14, hi & 0xFFFFU, 4);
    writeHex(19, (lo >> 48) & 0xFFFFU, 4);
    writeHex(24, lo & 0xFFFFFFFFFFFFULL, 12);
    return out;
}
}  // namespace

DmIdManager::DmIdManager()
    : m_entitiesMap(ENTITIESIDMAP())
{
}

DmId DmIdManager::assignID(DmObject* pObj)
{
    DmId id;
    do
    {
        id = DmId(generateUuidV4String());
    }
    while (isExistGUID(id));

    m_entitiesMap[id] = pObj;
    pObj->setId(id);
    return id;
}

bool DmIdManager::isExistGUID(const DmId& id) const
{
    if (m_entitiesMap.find(id) != m_entitiesMap.end())
    {
        return true;
    }
    else
    {
        return false;
    }
}

void DmIdManager::removeID(const DmId& id)
{
    auto it = m_entitiesMap.find(id);
    if (it != m_entitiesMap.end())
    {
        m_entitiesMap.erase(it);
    }
}

DmObject* DmIdManager::getEntity(const DmId& id)
{
    auto it = m_entitiesMap.find(id);
    if (it != m_entitiesMap.end())
    {
        return m_entitiesMap[id];
    }

    return nullptr;
}

void DmIdManager::clear()
{
    m_entitiesMap.clear();
}

void DmIdManager::assignID(DmObject* pObj, const DmId& id)
{
    m_entitiesMap[id] = pObj;
    pObj->setId(id);
}
