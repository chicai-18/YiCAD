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

/// @file DmSymbolTable.cpp
/// @brief 符号表非模板桥接基类实现

#include "DmSymbolTable.h"
#include "DmDocument.h"

DmObjectId DmSymbolTableBase::docBindNew(DmObject* obj) const
{
    return m_pDoc ? m_pDoc->handleTable().bindNew(m_pDoc, obj) : DmObjectId{};
}

void DmSymbolTableBase::docDetachDestroyed(DmObjectId id) const
{
    if (m_pDoc)
    {
        m_pDoc->handleTable().detachDestroyed(id);
    }
}

void DmSymbolTableBase::docRecordAdd(DmObject* obj)
{
    if (m_pDoc)
    {
        m_pDoc->undoManager().recordAdd(this, obj);
    }
}

void DmSymbolTableBase::docRecordRemove(DmObject* obj)
{
    if (m_pDoc)
    {
        m_pDoc->undoManager().recordRemove(this, obj);
    }
}

void DmSymbolTableBase::docRecordModify(DmObject* obj)
{
    if (m_pDoc)
    {
        m_pDoc->undoManager().recordModify(this, obj);
    }
}

void DmSymbolTableBase::docRecordActivate(DmObject* obj)
{
    if (m_pDoc)
    {
        m_pDoc->undoManager().recordActivate(this, obj);
    }
}

void DmSymbolTableBase::docTouchTable(DmSymbolTableKind kind) const
{
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(kind);
    }
}

void DmSymbolTableBase::docTouchBlock(const DmBlock* block) const
{
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchBlock(block);
    }
}

void DmSymbolTableBase::docDestroyBlock(const DmBlock* block) const
{
    if (m_pDoc)
    {
        m_pDoc->changeTracker().destroyBlock(block);
    }
}
