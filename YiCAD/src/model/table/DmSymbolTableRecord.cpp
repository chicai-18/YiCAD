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

/// @file DmSymbolTableRecord.cpp
/// @brief 符号表记录抽象基类实现

#include "DmSymbolTableRecord.h"
#include "DmSymbolTable.h"
#include "IDmFiler.h"

TYPESYSTEM_SOURCE_ABSTRACT(DmSymbolTableRecord, DmObject, 0)

DmSymbolTableRecord::DmSymbolTableRecord(const DmSymbolTableRecord& other)
    : DmObject(other)
    , m_reserved(false)
{
}

DmSymbolTableRecord& DmSymbolTableRecord::operator=(const DmSymbolTableRecord& other)
{
    if (this != &other)
    {
        DmObject::operator=(other);
        // 保留目标对象自身的 m_reserved 标记
    }
    return *this;
}

bool DmSymbolTableRecord::setNameValidated(const QString& newName)
{
    if (isReserved() || newName.trimmed().isEmpty())
    {
        return false;
    }
    if (newName == name())
    {
        return true;
    }
    if (auto* tbl = dynamic_cast<DmSymbolTableBase*>(ownerTable()))
    {
        if (tbl->hasLiveNameConflict(newName, this))
        {
            return false;
        }
    }
    setName(newName);
    return true;
}

void DmSymbolTableRecord::notifyOwnerNameChanged()
{
    if (auto* tbl = dynamic_cast<DmSymbolTableBase*>(ownerTable()))
    {
        tbl->onRecordNameChanged(this);
    }
}

void DmSymbolTableRecord::filerOut(IDmFiler& filer) const
{
    DmObject::filerOut(filer);
    filer.writeQString(name());
    filer.writeBool(m_reserved);
}

void DmSymbolTableRecord::filerIn(IDmFiler& filer)
{
    DmObject::filerIn(filer);
    setName(filer.readQString());
    m_reserved = filer.readBool();
}
