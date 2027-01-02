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
 * This file is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file DmBlockTable.cpp
/// @brief 块表的实现，包括保留空间块初始化、块增删查改、重命名与激活

#include "DmBlockTable.h"

#include <algorithm>
#include <QRegularExpression>

const QString DmBlockTable::kModelSpaceName = QStringLiteral("*Model_Space");
const QString DmBlockTable::kPaperSpaceName = QStringLiteral("*Paper_Space");

DmBlockTable::~DmBlockTable()
{
    // 必须在派生类析构期内显式调用 clear_direct()，确保 onBeforeDestroyRecord 虚分发有效
    clear_direct();
}

void DmBlockTable::setDocument(DmDocument* pDoc)
{
    DmSymbolTable<DmBlock>::setDocument(pDoc);
    ensureSpaceBlocks();
}

void DmBlockTable::ensureSpaceBlocks()
{
    if (!m_pDoc)
    {
        return;
    }

    auto ensureOne = [&](const QString& spaceName, DmBlockKind kind,
                         DmBlock*& cachePtr, DmTypedId<DmBlock>& cacheId)
    {
        DmBlock* blk = find(spaceName);
        if (!blk)
        {
            DmBlockData data(spaceName, DmVector(0.0, 0.0), false);
            data.kind = kind;
            data.visibleInBlockList = false;
            blk = new DmBlock(m_pDoc, data);
            blk->setReserved(true);
            add_direct(blk);
        }
        else
        {
            blk->setKind(kind);
            blk->setReserved(true);
            blk->visibleInBlockList(false);
        }
        cachePtr = blk;
        cacheId = DmTypedId<DmBlock>(blk->getId());
    };

    ensureOne(kModelSpaceName, DmBlockKind::ModelSpace, m_modelSpaceBlock, m_modelSpaceId);
    ensureOne(kPaperSpaceName, DmBlockKind::PaperSpace, m_paperSpaceBlock, m_paperSpaceId);
}

void DmBlockTable::bindSpaceBlocks(DmBlock* modelSpace, DmBlock* paperSpace)
{
    if (!modelSpace)
    {
        modelSpace = find(kModelSpaceName);
    }
    if (!paperSpace)
    {
        paperSpace = find(kPaperSpaceName);
    }
    m_modelSpaceBlock = modelSpace;
    m_modelSpaceId = modelSpace ? DmTypedId<DmBlock>(modelSpace->getId()) : DmTypedId<DmBlock>{};
    m_paperSpaceBlock = paperSpace;
    m_paperSpaceId = paperSpace ? DmTypedId<DmBlock>(paperSpace->getId()) : DmTypedId<DmBlock>{};
    if (m_modelSpaceBlock)
    {
        m_modelSpaceBlock->setKind(DmBlockKind::ModelSpace);
        m_modelSpaceBlock->setReserved(true);
        m_modelSpaceBlock->visibleInBlockList(false);
    }
    if (m_paperSpaceBlock)
    {
        m_paperSpaceBlock->setKind(DmBlockKind::PaperSpace);
        m_paperSpaceBlock->setReserved(true);
        m_paperSpaceBlock->visibleInBlockList(false);
    }
}

void DmBlockTable::clearForImport_direct()
{
    std::vector<DmBlock*> kept;
    kept.reserve(m_records.size());
    std::vector<DmBlock*> toDelete;
    for (DmBlock* blk : m_records)
    {
        if (!blk)
        {
            continue;
        }
        // 仅保留内置 *Model_Space 与 *Paper_Space；用户布局的 *Paper_SpaceN 一并释放，避免孤儿块与句柄冲突
        if (blk->isReserved())
        {
            kept.push_back(blk);
        }
        else
        {
            toDelete.push_back(blk);
        }
    }
    m_records = std::move(kept);

    for (DmBlock* blk : toDelete)
    {
        const DmObjectId id = blk->getId();
        onBeforeDestroyRecord(blk);
        m_byId.erase(id);
        if (m_activeId == DmTypedId<DmBlock>(id))
        {
            m_activeId = DmTypedId<DmBlock>{};
        }
        docDetachDestroyed(id);
        delete blk;
    }

    m_liveCount = 0;
    for (const DmBlock* blk : m_records)
    {
        if (blk && !blk->isErased())
        {
            ++m_liveCount;
        }
    }
    rebuildNameIndex();
}

QString DmBlockTable::newPaperSpaceName() const
{
    for (int index = 0; ; ++index)
    {
        const QString candidate = QStringLiteral("%1%2").arg(kPaperSpaceName).arg(index);
        if (!find(candidate))
        {
            return candidate;
        }
    }
}

void DmBlockTable::notifyRecordChanged(DmBlock* block) const
{
    if (block)
    {
        docTouchBlock(block);
    }
}

void DmBlockTable::onBeforeDestroyRecord(DmBlock* block)
{
    if (!block)
    {
        return;
    }
    // 块内图元加入时在文档登记了句柄，EntityTable 的析构不注销，先清空再删块
    block->getEntityTable().clear_direct();
    docDestroyBlock(block);
    if (block == m_modelSpaceBlock)
    {
        m_modelSpaceBlock = nullptr;
        m_modelSpaceId = DmTypedId<DmBlock>{};
    }
    if (block == m_paperSpaceBlock)
    {
        m_paperSpaceBlock = nullptr;
        m_paperSpaceId = DmTypedId<DmBlock>{};
    }
}

bool DmBlockTable::isRecordReserved(const DmBlock* block) const
{
    return block && (block->isReserved() || block->isSpaceBlock());
}

void DmBlockTable::activate(const QString& name)
{
    activate_direct(name);
}

void DmBlockTable::activate(DmBlock* block)
{
    activate_direct(block);
}

bool DmBlockTable::add(DmBlock* block, bool notify)
{
    (void)notify;
    if (!block || !m_pDoc || find(block->getName()) != nullptr)
    {
        return false;
    }
    return DmSymbolTable<DmBlock>::add(block);
}

bool DmBlockTable::rename(DmBlock* block, const QString& name)
{
    if (!block || block->isReserved() || block->isSpaceBlock() || name.trimmed().isEmpty())
    {
        return false;
    }
    if (block->name() == name)
    {
        return true;
    }
    if (!find(name))
    {
        block->setName(name);
        return true;
    }
    return false;
}

QString DmBlockTable::newName(const QString& suggestion)
{
    if (!find(suggestion))
    {
        return suggestion;
    }

    QString name = suggestion;
    const QRegularExpression rx(R"(-\d+$)");
    int index = name.lastIndexOf(rx);
    int i = -1;
    if (index > 0)
    {
        i = name.mid(index + 1).toInt();
        name = name.mid(0, index);
    }
    for (DmBlock* b : m_records)
    {
        if (!b || b->isErased())
        {
            continue;
        }
        index = b->getName().lastIndexOf(rx);
        if (index < 0)
        {
            continue;
        }
        const QString part1 = b->getName().mid(0, index);
        if (part1 != name)
        {
            continue;
        }
        i = std::max(b->getName().mid(index + 1).toInt(), i);
    }
    return QStringLiteral("%1-%2").arg(name).arg(i + 1);
}

void DmBlockTable::toggle(const QString& name)
{
    toggle(find(name));
}

void DmBlockTable::toggle(DmBlock* block)
{
    if (!block)
    {
        return;
    }
    block->toggle();
}
