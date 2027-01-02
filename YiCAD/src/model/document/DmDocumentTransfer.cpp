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

/// @file DmDocumentTransfer.cpp
/// @brief 实体改归目标文档时解析引用的表项

#include "DmDocumentTransfer.h"

#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmObject.h"
#include "DmPen.h"
#include "DmReferenceFiler.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"

namespace
{
/// @brief 按约定把复制出的条目放进目标表：直接放入，或经命令放入
template <typename Table, typename Entry>
void addTo(Table* table, Entry* entry, DmDocumentTransfer::Missing missing)
{
    if (missing == DmDocumentTransfer::Missing::AddDirect)
    {
        table->add_direct(entry);
    }
    else
    {
        table->add(entry);
    }
}
}  // namespace

DmDocumentTransfer::DmDocumentTransfer(DmDocument& target, Missing missing)
    : m_target(target)
    , m_missing(missing)
{
}

DmDocument& DmDocumentTransfer::target() const
{
    return m_target;
}

DmTypedId<DmLayer> DmDocumentTransfer::layerId(DmTypedId<DmLayer> sourceId)
{
    DmLayer* source = sourceId.get();
    if (!source)
    {
        return DmTypedId<DmLayer>{};
    }
    DmLayerTable* table = m_target.getLayerTable();
    if (DmLayer* found = table->find(source->getName()))
    {
        return DmTypedId<DmLayer>(found->getId());
    }
    if (m_missing == Missing::KeepSource)
    {
        return sourceId;
    }
    DmLayer* copy = source->clone();
    DmPen pen = copy->getPen();
    pen.setLineTypeId(lineTypeId(pen.lineTypeId()));
    copy->setPen(pen);
    copy->setDocument(&m_target);
    addTo(table, copy, m_missing);
    return DmTypedId<DmLayer>(copy->getId());
}

DmTypedId<DmLineType> DmDocumentTransfer::lineTypeId(DmTypedId<DmLineType> sourceId)
{
    DmLineType* source = sourceId.get();
    if (!source)
    {
        return DmTypedId<DmLineType>{};
    }
    DmLineTypeTable* table = m_target.getLineTypeTable();
    if (DmLineType* found = table->find(source->getLineTypeName()))
    {
        return DmTypedId<DmLineType>(found->getId());
    }
    if (m_missing == Missing::KeepSource)
    {
        return sourceId;
    }
    auto* copy = new DmLineType(source);  // 只复制线型数据，id 由目标表分配
    copy->setDocument(&m_target);
    addTo(table, copy, m_missing);
    return DmTypedId<DmLineType>(copy->getId());
}

DmTypedId<DmTextStyle> DmDocumentTransfer::textStyleId(DmTypedId<DmTextStyle> sourceId)
{
    DmTextStyle* source = sourceId.get();
    if (!source)
    {
        return DmTypedId<DmTextStyle>{};
    }
    DmTextStyleTable* table = m_target.getTextStyleTable();
    if (DmTextStyle* found = table->find(source->getName()))
    {
        return DmTypedId<DmTextStyle>(found->getId());
    }
    if (m_missing == Missing::KeepSource)
    {
        return sourceId;
    }
    DmTextStyle* copy = source->clone();
    copy->resetId();
    copy->setDocument(&m_target);
    addTo(table, copy, m_missing);
    return DmTypedId<DmTextStyle>(copy->getId());
}

DmTypedId<DmDimensionStyle> DmDocumentTransfer::dimStyleId(DmTypedId<DmDimensionStyle> sourceId)
{
    DmDimensionStyle* source = sourceId.get();
    if (!source)
    {
        return DmTypedId<DmDimensionStyle>{};
    }
    DmDimensionStyleTable* table = m_target.getDimStyleTable();
    if (DmDimensionStyle* found = table->find(source->getName()))
    {
        return DmTypedId<DmDimensionStyle>(found->getId());
    }
    if (m_missing == Missing::KeepSource)
    {
        return sourceId;
    }
    auto* copy = new DmDimensionStyle(*source);  // 只复制样式数据，id 由目标表分配
    copy->getDataRef().setTextStyleId(textStyleId(source->getDataConstRef().textStyleId()));
    copy->getDataRef().setDimLineTypeId(lineTypeId(source->getDataConstRef().dimLineTypeId()));
    copy->getDataRef().setBoundLineTypeId(lineTypeId(source->getDataConstRef().boundLineTypeId()));
    copy->setDocument(&m_target);
    addTo(table, copy, m_missing);
    return DmTypedId<DmDimensionStyle>(copy->getId());
}

DmTypedId<DmBlock> DmDocumentTransfer::blockId(DmTypedId<DmBlock> sourceId)
{
    DmBlock* source = sourceId.get();
    if (!source)
    {
        return DmTypedId<DmBlock>{};
    }
    DmBlockTable* table = m_target.getBlockTable();
    if (DmBlock* found = table->find(source->getName()))
    {
        return DmTypedId<DmBlock>(found->getId());
    }
    if (m_missing == Missing::KeepSource)
    {
        return sourceId;
    }
    DmBlock* copy = source->copyInto(*this);
    if (m_missing == Missing::AddDirect)
    {
        table->add_direct(copy);
    }
    else
    {
        table->add(copy);
    }
    return DmTypedId<DmBlock>(copy->getId());
}

void DmDocumentTransfer::preRegisterDependencies(const DmObject& source)
{
    const DmReferenceFiler refs = DmReferenceFiler::collect(source);
    auto registerIds = [&](const std::vector<DmObjectId>& ids)
    {
        for (DmObjectId id : ids)
        {
            DmObject* obj = id.resolve<DmObject>();
            if (!obj || obj->isErased())
            {
                continue;
            }
            if (yicad_dynamic_cast<DmLayer>(obj))
            {
                (void)layerId(DmTypedId<DmLayer>(id));
            }
            else if (yicad_dynamic_cast<DmLineType>(obj))
            {
                (void)lineTypeId(DmTypedId<DmLineType>(id));
            }
            else if (yicad_dynamic_cast<DmTextStyle>(obj))
            {
                (void)textStyleId(DmTypedId<DmTextStyle>(id));
            }
            else if (yicad_dynamic_cast<DmDimensionStyle>(obj))
            {
                (void)dimStyleId(DmTypedId<DmDimensionStyle>(id));
            }
            else if (yicad_dynamic_cast<DmBlock>(obj))
            {
                (void)blockId(DmTypedId<DmBlock>(id));
            }
        }
    };

    registerIds(refs.hardPointers());
    registerIds(refs.softPointers());
    registerIds(refs.hardOwnerships());
    registerIds(refs.softOwnerships());
}

DmLayer* DmDocumentTransfer::layer(DmLayer* source)
{
    return source ? layerId(DmTypedId<DmLayer>(source->getId())).get() : nullptr;
}

DmLineType* DmDocumentTransfer::lineType(DmLineType* source)
{
    return source ? lineTypeId(DmTypedId<DmLineType>(source->getId())).get() : nullptr;
}

DmTextStyle* DmDocumentTransfer::textStyle(DmTextStyle* source)
{
    return source ? textStyleId(DmTypedId<DmTextStyle>(source->getId())).get() : nullptr;
}

DmDimensionStyle* DmDocumentTransfer::dimStyle(DmDimensionStyle* source)
{
    return source ? dimStyleId(DmTypedId<DmDimensionStyle>(source->getId())).get() : nullptr;
}

DmBlock* DmDocumentTransfer::block(DmBlock* source)
{
    return source ? blockId(DmTypedId<DmBlock>(source->getId())).get() : nullptr;
}
