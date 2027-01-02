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


/// @file DmBlock.cpp
/// @brief 图块定义类的实现，包括实体管理、序列化、嵌套查找等功能

#include <iostream>
#include "DmBlock.h"
#include "DmCustomEntity.h"

#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmBlockTable.h"
#include "DmBlockReference.h"
#include "DmLine.h"
#include "DmCircle.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmArc.h"
#include "DmEllipse.h"
#include "DmSolid.h"
#include "DmSpline.h"
#include "DmRay.h"
#include "DmAttributeDefinition.h"
#include "DmAttribute.h"
#include "DmDimLinear.h"
#include "DmMemento.h"
#include "GeInterop.h"
#include "IDmFiler.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmBlock, DmSymbolTableRecord, 0)

namespace
{
using DmBlockMemento = DmDataMemento<DmObjectBaseState, DmBlockData>;
}  // namespace

std::unique_ptr<IDmMemento> DmBlock::captureMemento() const
{
    return std::make_unique<DmBlockMemento>(captureObjectBase(), data);
}

void DmBlock::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmBlockMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapObjectBase(m->base);
    std::swap(data, m->data);
    notifyOwnerNameChanged();
    bumpRevision();
}

DmBlockData::DmBlockData(const QString& _name, const DmVector& _basePoint, bool _frozen, const QString& path, const QString& modify)
    : name(_name)
    , basePoint(_basePoint)
    , frozen(_frozen)
    , pathName(path)
    , modifyDate(modify)
{
}

bool DmBlockData::isValid() const
{
    return (!name.isEmpty() && basePoint.valid);
}

DmBlock::DmBlock()
{
    m_entityTable.setOwnerBlock(this);
}

/// @param doc 该块所属的文档
/// @param d 块的定义数据
DmBlock::DmBlock(DmDocument* doc, const DmBlockData& d)
    : DmSymbolTableRecord()
    , data(d)
{
    m_entityTable.setOwnerBlock(this);
    setDocument(doc);
}

DmBlock::~DmBlock()
{
    m_entityTable.clear_direct();
    // 变更跟踪器里可能记着本块（块内图元改过），释放之后不能再解引用
    if (getDocument())
    {
        getDocument()->changeTracker().destroyBlock(this);
    }
}

DmBlock* DmBlock::clone() const
{
    auto* blk = new DmBlock(getDocument(), data);
    blk->setOwnerTable(nullptr);
    blk->m_varList = m_varList;
    for (DmEntity* e : m_entityTable)
    {
        if (!e)
        {
            continue;
        }
        DmEntity* copy = e->clone();
        copy->resetId();
        if (!blk->m_entityTable.add_direct(copy))
        {
            delete copy;
        }
    }
    return blk;
}

void DmBlock::setDocument(DmDocument* pDoc)
{
    DmSymbolTableRecord::setDocument(pDoc);
    m_entityTable.setDocument(pDoc);
}

DmBlock* DmBlock::copyInto(DmDocumentTransfer& transfer) const
{
    DmBlockData copyData = data;
    copyData.layoutId = DmTypedId<DmLayout>{};
    auto* copy = new DmBlock(&transfer.target(), copyData);
    copy->m_varList = m_varList;
    for (DmEntity* e : m_entityTable)
    {
        DmEntity* c = e->clone();
        c->resetId();
        c->transferTo(transfer);
        copy->m_entityTable.add_direct(c);
    }
    return copy;
}

QString DmBlock::name() const
{
    return data.name;
}

QString DmBlock::getPath() const
{
    return data.pathName;
}

void DmBlock::setPath(const QString& path)
{
    data.pathName = path;
}

QString DmBlock::getModifyDate()
{
    return data.modifyDate;
}

void DmBlock::setModifyDate(const QString& date)
{
    data.modifyDate = date;
}

DmVector DmBlock::getBasePoint() const
{
    return data.basePoint;
}

void DmBlock::setBasePoint(const DmVector& pt)
{
    data.basePoint = pt;
}

bool DmBlock::blockIsModify()
{
    return data.isMidify;
}

void DmBlock::setBlockIsModify(bool is)
{
    data.isMidify = is;
}

//bool DmBlock::save(bool isAutoSave)
//{
//    //todo :暂不支持块的保存
//    return false;
//}

//bool DmBlock::saveAs(const QString& filename, const QString& formatType, bool force)
//{
//    DmDocument* g = getDocument();
//    if (g)
//    {
//        return g->saveAs(filename, formatType, force);
//    }
//    else
//    {
//        return false;
//    }
//}

//bool DmBlock::open(const QString&)
//{
//    // do nothing
//    return false;
//}

void DmBlock::setName(const QString& n)
{
    data.name = n;
    notifyOwnerNameChanged();
}

bool DmBlock::isFrozen() const
{
    return data.frozen;
}

void DmBlock::freeze(bool freeze)
{
    data.frozen = freeze;
}

void DmBlock::toggle()
{
    data.frozen = !data.frozen;
}

bool DmBlock::loadTemplate(const QString&)
{
    // 无需处理
    return false;
}

void DmBlock::visibleInBlockList(bool v)
{
    data.visibleInBlockList = v;
}

bool DmBlock::isVisibleInBlockList() const
{
    return data.visibleInBlockList;
}

void DmBlock::selectedInBlockList(bool v)
{
    data.selectedInBlockList = v;
}

bool DmBlock::isSelectedInBlockList() const
{
    return data.selectedInBlockList;
}

QStringList DmBlock::findNestedInsert(const QString& bName)
{
    QStringList bnChain;

    for (DmEntity* e : m_entityTable)
    {
        if (e->getEntityType() == DM::EntityBlockReference)
        {
            DmBlockReference* i = ((DmBlockReference*)e);
            QString iName = i->getName();
            if (iName == bName)
            {
                bnChain << data.name;
                break;
            }
            else
            {
                DmBlockTable* blockTable = getDocument()->getBlockTable();
                if (blockTable)
                {
                    DmBlock* nestedBlock = blockTable->find(iName);
                    if (nestedBlock)
                    {
                        QStringList nestedChain;
                        nestedChain = nestedBlock->findNestedInsert(bName);
                        if (!nestedChain.empty())
                        {
                            bnChain << data.name;
                            bnChain << nestedChain;
                            break;
                        }
                    }
                }
            }
        }
    }

    return bnChain;
}

void DmBlock::collectNestedBlockNames(QStringList& names, QSet<QString>& visited)
{
    if (visited.contains(data.name))
        return;

    visited.insert(data.name);
    names.append(data.name);

    DmBlockTable* blockTable = getDocument()->getBlockTable();
    if (!blockTable)
        return;

    for (auto e : m_entityTable)
    {
        if (e->getEntityType() == DM::EntityBlockReference)
        {
            DmBlockReference* ref = static_cast<DmBlockReference*>(e);
            QString refName = ref->getName();
            if (!visited.contains(refName))
            {
                DmBlock* nestedBlock = blockTable->find(refName);
                if (nestedBlock)
                {
                    nestedBlock->collectNestedBlockNames(names, visited);
                }
            }
        }
    }
}

bool DmBlock::hasAttributeDefinitions() const
{
    for (auto ent : m_entityTable)
    {
        if (ent->getEntityType() == DM::EntityAttributeDefinition)
        {
            return true;
        }
    }
    return false;
}

std::list<DmAttributeDefinition*> DmBlock::getAttributeDefinitions() const
{
    std::list<DmAttributeDefinition*> attrDefs;
    for (auto ent : m_entityTable)
    {
        if (ent->getEntityType() == DM::EntityAttributeDefinition)
        {
            attrDefs.emplace_back(static_cast<DmAttributeDefinition*>(ent));
        }
    }
    return attrDefs;
}

void DmBlock::filerOut(IDmFiler& filer) const
{
    DmSymbolTableRecord::filerOut(filer);
    filer.writePoint3d(toGePoint3d(data.basePoint));
    filer.writeQString(data.pathName);
    filer.writeQString(data.modifyDate);
    filer.writeBool(data.isMidify);
    filer.writeBool(data.frozen);
    filer.writeBool(data.visibleInBlockList);
    filer.writeBool(data.selectedInBlockList);
    filer.writeUInt32(static_cast<std::uint32_t>(data.kind));
    filer.writeSoftPointerId(data.layoutId);

    std::vector<DmObjectId> entIds;
    for (const DmEntity* ent : m_entityTable)
    {
        if (ent && !ent->isErased())
        {
            entIds.push_back(ent->getId());
        }
    }
    filer.writeUInt32(static_cast<std::uint32_t>(entIds.size()));
    for (DmObjectId eid : entIds)
    {
        filer.writeHardOwnershipId(eid);
    }
}

void DmBlock::filerIn(IDmFiler& filer)
{
    DmSymbolTableRecord::filerIn(filer);
    data.basePoint = toDmVector(filer.readPoint3d());
    data.pathName = filer.readQString();
    data.modifyDate = filer.readQString();
    data.isMidify = filer.readBool();
    data.frozen = filer.readBool();
    data.visibleInBlockList = filer.readBool();
    data.selectedInBlockList = filer.readBool();
    data.kind = static_cast<DmBlockKind>(filer.readUInt32());
    data.layoutId = filer.readSoftPointerTypedId<DmLayout>();

    const std::uint32_t entCount = filer.readUInt32();
    m_pendingEntityIds.clear();
    m_pendingEntityIds.reserve(entCount);
    for (std::uint32_t i = 0; i < entCount; ++i)
    {
        m_pendingEntityIds.push_back(filer.readHardOwnershipId());
    }
    notifyOwnerNameChanged();
}

void DmBlock::worldDraw(IGiWorldDraw& wd) const
{
    for (const DmEntity* e : m_entityTable)
    {
        if (e && e->getEntityType() != DM::EntityAttributeDefinition)
        {
            wd.geometry().draw(*e);
        }
    }
}
