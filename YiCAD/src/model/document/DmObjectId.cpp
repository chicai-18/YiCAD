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

/// @file DmObjectId.cpp
/// @brief 运行时对象标识 DmObjectId 实现

#include "DmObjectId.h"

#include "DmObject.h"

bool DmObjectId::isErased() const noexcept
{
    return !isValid() || m_stub->object->isErased();
}

DmObject* DmObjectId::resolveRaw() const noexcept
{
    if (!m_stub || !m_stub->object || m_stub->object->isErased())
    {
        return nullptr;
    }
    return m_stub->object;
}

DmObject* DmObjectId::resolveRawIncludingErased() const noexcept
{
    if (!m_stub || !m_stub->object)
    {
        return nullptr;
    }
    return m_stub->object;
}
