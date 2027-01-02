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

/// @file DmLayerTable.cpp
/// @brief 图层表实现

#include "DmLayerTable.h"

#include "DmChangeSet.h"

void DmLayerTable::setDocument(DmDocument* pDoc)
{
    DmSymbolTable<DmLayer>::setDocument(pDoc);
    addMissingDefaults();
}

void DmLayerTable::notifyTableChanged() const
{
    docTouchTable(DmSymbolTableKind::Layer);
}

void DmLayerTable::addMissingDefaults()
{
    DmLayer* layer0 = find(QStringLiteral("0"));
    if (!layer0)
    {
        layer0 = new DmLayer(QStringLiteral("0"));
        layer0->setDocument(m_pDoc);
        layer0->setReserved(true);
        add_direct(layer0);
    }
    else
    {
        layer0->setReserved(true);
    }
    if (!getActive())
    {
        activate_direct(layer0);
    }
}
