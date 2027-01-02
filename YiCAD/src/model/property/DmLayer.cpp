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


/// @file DmLayer.cpp
/// @brief 图层类实现，管理图层的持久化和属性操作

#include "DmLayer.h"
#include "DmDocument.h"
#include "DmLineTypeTable.h"
#include "DmMemento.h"
#include "IDmFiler.h"

#include <cassert>
#include <iostream>
#include <QString>

TYPESYSTEM_SOURCE(DmLayer, DmSymbolTableRecord, 0)

namespace
{
using DmLayerMemento = DmDataMemento<DmObjectBaseState, DmLayerData>;
}  // namespace

std::unique_ptr<IDmMemento> DmLayer::captureMemento() const
{
    DmLayerData snapshot = m_data ? *m_data : DmLayerData();
    return std::make_unique<DmLayerMemento>(
        captureObjectBase(),
        std::move(snapshot));
}

void DmLayer::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmLayerMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }

    if (!m_data)
    {
        m_data = std::make_shared<DmLayerData>();
    }

    swapObjectBase(m->base);
    std::swap(*m_data, m->data);
    notifyOwnerNameChanged();
    bumpRevision();
}

DmLayerData::DmLayerData(const QString& name, const DmPen& pen,
    bool frozen, bool locked)
    : name(name)
    , pen(pen)
    , frozen(frozen)
    , locked(locked)
{
}

DmLayer::DmLayer()
{
    m_data = std::shared_ptr<DmLayerData>(new DmLayerData());
}

DmLayer::DmLayer(const QString& name)
{
    m_data = std::make_shared<DmLayerData>(name,
        DmPen(DmColor(255, 255, 255), DM::Width00,
            DmTypedId<DmLineType>{}),
        false, false);
}

void DmLayer::setDocument(DmDocument* pDoc)
{
    DmSymbolTableRecord::setDocument(pDoc);
    if (pDoc && pDoc->getLineTypeTable() && m_data && m_data->pen.lineTypeId().isNull())
    {
        m_data->pen.setLineTypeId(pDoc->getLineTypeTable()->continuousId());
    }
}

DmTypedId<DmLineType> DmLayer::lineTypeId() const noexcept
{
    return m_data ? m_data->pen.lineTypeId() : DmTypedId<DmLineType>{};
}

void DmLayer::setLineTypeId(DmTypedId<DmLineType> id)
{
    if (m_data)
    {
        m_data->pen.setLineTypeId(id);
    }
}

DmLineType* DmLayer::lineType() const
{
    return m_data ? m_data->pen.getLineType() : nullptr;
}

DmLayer* DmLayer::clone() const
{
    auto l = new DmLayer(*this);
    l->resetId();
    l->m_data = std::shared_ptr<DmLayerData>(
        new DmLayerData(*m_data));
    return l;
}

QString DmLayer::name() const
{
    return m_data ? m_data->name : QString();
}

void DmLayer::setName(const QString& name)
{
    if (!m_data)
    {
        m_data = std::make_shared<DmLayerData>();
    }
    m_data->name = name;
    notifyOwnerNameChanged();
}

void DmLayer::setPen(const DmPen& pen)
{
    m_data->pen = pen;
}

DmPen DmLayer::getPen() const
{
    return m_data->pen;
}

bool DmLayer::isFrozen() const
{
    return m_data->frozen;
}

void DmLayer::toggle()
{
    m_data->frozen = !m_data->frozen;
}

void DmLayer::freeze(bool freeze)
{
    m_data->frozen = freeze;
}

void DmLayer::lock(bool l)
{
    m_data->locked = l;
}

bool DmLayer::isLocked() const
{
    return m_data->locked;
}

bool DmLayer::setPrint(const bool print)
{
    return m_data->print = print;
}

bool DmLayer::isPrint() const
{
    return m_data->print;
}

DmLayerData DmLayer::getData() const
{
    return *m_data;
}

void DmLayer::setData(const DmLayerData& d)
{
    m_data.reset(new DmLayerData(d));
    notifyOwnerNameChanged();
}

void DmLayer::filerOut(IDmFiler& filer) const
{
    DmSymbolTableRecord::filerOut(filer);
    filer.writeBool(m_data ? m_data->frozen : false);
    filer.writeBool(m_data ? m_data->locked : false);
    filer.writeBool(m_data ? m_data->print : true);
    filer.writePen(m_data ? m_data->pen : DmPen{});
}

void DmLayer::filerIn(IDmFiler& filer)
{
    if (!m_data)
    {
        m_data = std::make_shared<DmLayerData>();
    }
    DmSymbolTableRecord::filerIn(filer);
    m_data->frozen = filer.readBool();
    m_data->locked = filer.readBool();
    m_data->print = filer.readBool();
    m_data->pen = filer.readPen();
    notifyOwnerNameChanged();
}
