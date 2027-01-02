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

/// @file SelectionSet.cpp
/// @brief 选择集的实现：并入了原 model/edit/Selection 的选择函数

#include "SelectionSet.h"

#include "DmDocument.h"
#include "DmEntity.h"
#include "DmLayer.h"
#include "EntityTable.h"
#include "GeInterop.h"
#include "ScopedTimer.h"

SelectionSet::ScopedSelectionReason::ScopedSelectionReason(SelectionSet* selection,
                                                            SelectionChangeReason reason) noexcept
    : m_selection(selection)
{
    if (m_selection)
    {
        m_previous = m_selection->m_currentReason;
        m_selection->m_currentReason = reason;
    }
}

SelectionSet::ScopedSelectionReason::ScopedSelectionReason(SelectionSet& selection,
                                                            SelectionChangeReason reason) noexcept
    : ScopedSelectionReason(&selection, reason)
{
}

SelectionSet::ScopedSelectionReason::~ScopedSelectionReason() noexcept
{
    if (m_selection)
    {
        m_selection->m_currentReason = m_previous;
    }
}

SelectionSet::BatchGuard::BatchGuard(SelectionSet* selection) noexcept
    : m_selection(selection)
{
    if (m_selection)
    {
        ++m_selection->m_batchDepth;
    }
}

SelectionSet::BatchGuard::BatchGuard(SelectionSet& selection) noexcept
    : BatchGuard(&selection)
{
}

SelectionSet::BatchGuard::BatchGuard(SelectionSet* selection, SelectionChangeReason reason) noexcept
    : m_selection(selection)
    , m_overrideReason(selection != nullptr)
{
    if (m_selection)
    {
        m_previousReason = m_selection->m_currentReason;
        m_selection->m_currentReason = reason;
        ++m_selection->m_batchDepth;
    }
}

SelectionSet::BatchGuard::BatchGuard(SelectionSet& selection, SelectionChangeReason reason) noexcept
    : BatchGuard(&selection, reason)
{
}

SelectionSet::BatchGuard::~BatchGuard()
{
    if (!m_selection)
    {
        return;
    }
    if (m_overrideReason)
    {
        m_selection->m_currentReason = m_previousReason;
    }
    --m_selection->m_batchDepth;
    if (m_selection->m_batchDepth == 0 && m_selection->m_batchDirty)
    {
        const SelectionChangeReason reason = m_selection->m_batchReason;
        m_selection->m_batchDirty = false;
        emit m_selection->changed(reason);
    }
}

SelectionSet::SelectionSet(DmDocument& document)
    : m_document(document)
{
    m_document.addListener(this);
}

SelectionSet::~SelectionSet()
{
    m_document.removeListener(this);
}

void SelectionSet::add(DmEntity* entity)
{
    if (canAdd(entity) && m_ids.insert(entity->getId()).second)
    {
        notifyChanged(m_currentReason);
    }
}

void SelectionSet::remove(DmEntity* entity)
{
    if (entity && m_ids.erase(entity->getId()) > 0)
    {
        notifyChanged(m_currentReason);
    }
}

void SelectionSet::toggle(DmEntity* entity)
{
    if (!entity || entity->isLocked())
    {
        return;
    }
    bool modified = false;
    if (contains(entity))
    {
        modified = m_ids.erase(entity->getId()) > 0;
    }
    else if (canAdd(entity))
    {
        modified = m_ids.insert(entity->getId()).second;
    }
    if (modified)
    {
        notifyChanged(m_currentReason);
    }
}

void SelectionSet::clear()
{
    if (m_ids.empty())
    {
        return;
    }
    m_ids.clear();
    notifyChanged(m_currentReason);
}

void SelectionSet::selectWindow(const DmVector& corner1, const DmVector& corner2, bool select, bool cross,
                                const std::list<DM::EntityType>& types)
{
    // 框选耗时埋点，默认关闭，见 ScopedTimer.h。
    YICAD_SCOPED_TIMER(yicad::counters::selectWindow());

    // 几何判断由实体表的矩形查询完成，命中的都是当前实体表里可见、未删除的实体
    EntityTable* table = m_document.activeSpace();
    const std::vector<DmEntity*> hits =
        cross ? table->entitiesCrossingRect(toGePoint3d(corner1), toGePoint3d(corner2), types)
              : table->entitiesInsideRect(toGePoint3d(corner1), toGePoint3d(corner2), types);
    bool modified = false;
    for (auto e : hits)
    {
        if (!select)
        {
            modified = (m_ids.erase(e->getId()) > 0) || modified;
        }
        else if (!e->isLocked())
        {
            modified = m_ids.insert(e->getId()).second || modified;
        }
    }
    if (modified)
    {
        notifyChanged(m_currentReason);
    }
}

void SelectionSet::selectLayer(const QString& layerName, bool select)
{
    bool modified = false;
    for (auto e : *m_document.activeSpace())
    {
        if (!e->isVisible() || e->isLocked())
        {
            continue;
        }
        DmLayer* layer = e->getLayer(true);
        if (layer && layer->getName() == layerName)
        {
            if (select)
            {
                modified = m_ids.insert(e->getId()).second || modified;
            }
            else
            {
                modified = (m_ids.erase(e->getId()) > 0) || modified;
            }
        }
    }
    if (modified)
    {
        notifyChanged(m_currentReason);
    }
}

void SelectionSet::selectAll()
{
    bool modified = false;
    for (auto e : *m_document.activeSpace())
    {
        if (e->isVisible() && !e->isLocked())
        {
            modified = m_ids.insert(e->getId()).second || modified;
        }
    }
    if (modified)
    {
        notifyChanged(m_currentReason);
    }
}

bool SelectionSet::contains(const DmEntity* entity) const
{
    // 集合为空是常态，先判断，画布重建缓存时对每个实体都要问一次
    return entity && !m_ids.empty() && entity->isVisible() && !entity->isErased()
           && m_ids.find(entity->getId()) != m_ids.end();
}

int SelectionSet::count() const
{
    int n = 0;
    for (DmObjectId id : m_ids)
    {
        if (findVisible(id))
        {
            ++n;
        }
    }
    return n;
}

bool SelectionSet::isEmpty() const
{
    for (DmObjectId id : m_ids)
    {
        if (findVisible(id))
        {
            return false;
        }
    }
    return true;
}

std::vector<DmEntity*> SelectionSet::entities() const
{
    std::vector<DmEntity*> selected;
    if (m_ids.empty())
    {
        return selected;
    }
    // 实体表的迭代跳过已删除的实体
    for (auto e : *m_document.activeSpace())
    {
        if (e->isVisible() && m_ids.find(e->getId()) != m_ids.end())
        {
            selected.push_back(e);
        }
    }
    return selected;
}

DmVector SelectionSet::nearestRef(const DmVector& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    DmVector closest(false);
    // 按实体表的顺序，距离相等时取在前的实体的夹点，与原 EntityTable::getNearestSelectedRef 相同
    const GePoint3d query = toGePoint3d(coord);
    for (auto e : entities())
    {
        double curDist = DM_MAXDOUBLE;
        const std::optional<GePoint3d> point = e->getNearestRef(query, &curDist);
        if (point.has_value() && curDist < minDist)
        {
            closest = toDmVector(*point);
            minDist = curDist;
            if (dist)
            {
                *dist = minDist;
            }
        }
    }
    return closest;
}

bool SelectionSet::isSelected(const DmEntity& entity) const
{
    return contains(&entity);
}

std::vector<DmEntity*> SelectionSet::selectedEntities() const
{
    std::vector<DmEntity*> selected;
    selected.reserve(m_ids.size());
    for (DmObjectId id : m_ids)
    {
        if (DmEntity* e = findVisible(id))
        {
            selected.push_back(e);
        }
    }
    return selected;
}

bool SelectionSet::hasMoreThan(std::size_t count) const
{
    if (m_ids.size() <= count)
    {
        return false;
    }
    std::size_t n = 0;
    for (DmObjectId id : m_ids)
    {
        if (findVisible(id) && ++n > count)
        {
            return true;
        }
    }
    return false;
}

void SelectionSet::notifyChanged(SelectionChangeReason reason)
{
    if (m_batchDepth > 0)
    {
        m_batchDirty = true;
        m_batchReason = reason;
        return;
    }
    emit changed(reason);
}

void SelectionSet::documentModified()
{
    EntityTable* table = m_document.activeSpace();
    const size_t before = m_ids.size();
    for (auto it = m_ids.begin(); it != m_ids.end();)
    {
        const DmEntity* e = table->find(*it);
        if (!e || e->isErased())
        {
            it = m_ids.erase(it);
        }
        else
        {
            ++it;
        }
    }
    if (m_ids.size() != before)
    {
        notifyChanged(SelectionChangeReason::DocumentSync);
    }
}

void SelectionSet::activeSpaceChanged(DmBlock* /*editingBlock*/)
{
    if (m_ids.empty())
    {
        return;
    }
    m_ids.clear();
    notifyChanged(SelectionChangeReason::SpaceChanged);
}

bool SelectionSet::canAdd(const DmEntity* entity) const
{
    if (!entity || entity->isErased() || entity->isLocked())
    {
        return false;
    }
    // 预览里的实体、克隆出来还没加入实体表的实体 id 都无效，不能记录，否则它们会彼此算作选中
    const DmObjectId id = entity->getId();
    return id.isValid() && m_document.activeSpace()->find(id) == entity;
}

DmEntity* SelectionSet::findVisible(DmObjectId id) const
{
    DmEntity* e = m_document.activeSpace()->find(id);
    return (e && !e->isErased() && e->isVisible()) ? e : nullptr;
}
