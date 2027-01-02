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

DmLineTypeTable::~DmLineTypeTable()
{
    // 派生类析构期内显式调用 clear_direct()，确保 onBeforeDestroyRecord 虚分发有效
    clear_direct();
}

void DmLineTypeTable::setDocument(DmDocument* pDoc)
{
    DmSymbolTable<DmLineType>::setDocument(pDoc);
    ensureReservedRecords();
}

void DmLineTypeTable::ensureReservedRecords()
{
    if (!m_pDoc)
    {
        return;
    }
    // ByLayer、ByBlock 只有名字（同 AutoCAD/ODA），外观只给线型下拉框显示一条实线；Continuous 是没有图案的实线
    auto ensureOne = [&](const QString& name, const QString& desp, const QString& outward,
                         DmLineType*& ptr, DmTypedId<DmLineType>& idCache)
    {
        DmLineType* lt = ptr ? ptr : find(name);
        if (!lt)
        {
            lt = new DmLineType(DmLineTypeData(name, desp, outward, {}));
            lt->setReserved(true);
            add_direct(lt);
        }
        else
        {
            lt->setReserved(true);
        }
        ptr = lt;
        idCache = DmTypedId<DmLineType>(lt->getId());
    };

    ensureOne(LineType::ByLayer, QString(), QStringLiteral("__________"), m_byLayer, m_byLayerId);
    ensureOne(LineType::ByBlock, QString(), QStringLiteral("__________"), m_byBlock, m_byBlockId);
    ensureOne(LineType::Continuous, QStringLiteral("Continuous __________"), QStringLiteral("__________"), m_continuous, m_continuousId);

    if (!getActive())
    {
        activate_direct(m_byLayer);
    }
}

void DmLineTypeTable::bindReservedRecords(DmLineType* byLayer, DmLineType* byBlock, DmLineType* continuous)
{
    if (!byLayer)
    {
        byLayer = find(LineType::ByLayer);
    }
    if (!byBlock)
    {
        byBlock = find(LineType::ByBlock);
    }
    if (!continuous)
    {
        continuous = find(LineType::Continuous);
    }
    m_byLayer = byLayer;
    m_byLayerId = byLayer ? DmTypedId<DmLineType>(byLayer->getId()) : DmTypedId<DmLineType>{};
    m_byBlock = byBlock;
    m_byBlockId = byBlock ? DmTypedId<DmLineType>(byBlock->getId()) : DmTypedId<DmLineType>{};
    m_continuous = continuous;
    m_continuousId = continuous ? DmTypedId<DmLineType>(continuous->getId()) : DmTypedId<DmLineType>{};
    if (m_byLayer)
    {
        m_byLayer->setReserved(true);
    }
    if (m_byBlock)
    {
        m_byBlock->setReserved(true);
    }
    if (m_continuous)
    {
        m_continuous->setReserved(true);
    }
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
