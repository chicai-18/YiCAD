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

/// @file DmLineTypeTable.cpp
/// @brief 线型表实现

#include "DmLineTypeTable.h"

#include "DmChangeSet.h"
#include "DmDocument.h"

bool LineType::isLinetypeByLayerName(const QString& name)
{
    return name.compare(ByLayer, Qt::CaseInsensitive) == 0;
}

bool LineType::isLinetypeByBlockName(const QString& name)
{
    return name.compare(ByBlock, Qt::CaseInsensitive) == 0;
}

bool LineType::isLinetypeContinuousName(const QString& name)
{
    return name.compare(Continuous, Qt::CaseInsensitive) == 0;
}

void DmLineTypeTable::setDocument(DmDocument* pDoc)
{
    DmSymbolTable<DmLineType>::setDocument(pDoc);
    // ByLayer、ByBlock 只有名字（同 AutoCAD/ODA），外观只给线型下拉框显示一条实线；Continuous 是没有图案的实线
    m_byLayer = new DmLineType(DmLineTypeData(LineType::ByLayer, QString(), "__________", {}));
    m_byLayer->setReserved(true);
    add_direct(m_byLayer);
    m_byLayerId = DmTypedId<DmLineType>(m_byLayer->getId());

    m_byBlock = new DmLineType(DmLineTypeData(LineType::ByBlock, QString(), "__________", {}));
    m_byBlock->setReserved(true);
    add_direct(m_byBlock);
    m_byBlockId = DmTypedId<DmLineType>(m_byBlock->getId());

    m_continuous = new DmLineType(DmLineTypeData(LineType::Continuous, "Continuous __________", "__________", {}));
    m_continuous->setReserved(true);
    add_direct(m_continuous);
    m_continuousId = DmTypedId<DmLineType>(m_continuous->getId());

    activate_direct(m_byLayer); // 与初始（第一个）一致
}

void DmLineTypeTable::notifyTableChanged() const
{
    docTouchTable(DmSymbolTableKind::LineType);
}

void DmLineTypeTable::onBeforeDestroyRecord(DmLineType* lineType)
{
    if (lineType == m_byLayer)
    {
        m_byLayer = nullptr;
        m_byLayerId = DmTypedId<DmLineType>{};
    }
    if (lineType == m_byBlock)
    {
        m_byBlock = nullptr;
        m_byBlockId = DmTypedId<DmLineType>{};
    }
    if (lineType == m_continuous)
    {
        m_continuous = nullptr;
        m_continuousId = DmTypedId<DmLineType>{};
    }
    notifyTableChanged();
}

bool DmLineTypeTable::isRecordReserved(const DmLineType* lineType) const
{
    return lineType && (lineType->isReserved()
                        || lineType == m_byLayer
                        || lineType == m_byBlock
                        || lineType == m_continuous);
}

bool DmLineTypeTable::isByLayer(DmTypedId<DmLineType> lineTypeId) noexcept
{
    DmDocument* doc = lineTypeId.document();
    return doc && doc->getLineTypeTable() && lineTypeId == doc->getLineTypeTable()->byLayerId();
}

bool DmLineTypeTable::isByBlock(DmTypedId<DmLineType> lineTypeId) noexcept
{
    DmDocument* doc = lineTypeId.document();
    return doc && doc->getLineTypeTable() && lineTypeId == doc->getLineTypeTable()->byBlockId();
}

bool DmLineTypeTable::isByLayer(const DmLineType* lineType)
{
    return lineType && isByLayer(DmTypedId<DmLineType>(lineType->getId()));
}

bool DmLineTypeTable::isByBlock(const DmLineType* lineType)
{
    return lineType && isByBlock(DmTypedId<DmLineType>(lineType->getId()));
}
