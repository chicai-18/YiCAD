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

/// @file DmDependencyPropagator.cpp
/// @brief 统一文档依赖传播器实现

#include "DmDependencyPropagator.h"

#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <QString>

#include "DmAttribute.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmDimension.h"
#include "DmDimensionStyle.h"
#include "DmDocument.h"
#include "DmLeader.h"
#include "DmMText.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "EntityTable.h"
#include "YiCadLog.h"

namespace
{
/// @brief 过滤掉空指针与已逻辑删除的样式对象
template <typename StyleT>
void eraseInvalidStyles(std::unordered_set<StyleT*>& styles)
{
    for (auto it = styles.begin(); it != styles.end(); )
    {
        if (!*it || (*it)->isErased())
        {
            it = styles.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

/// @brief 若实体位于某个块定义的实体表中，则把该块并入待传播块集合
void markOwnerBlockDirty(const EntityTable& table, std::unordered_set<DmBlock*>& dirtyBlocks)
{
    if (const DmBlock* owner = table.ownerBlock())
    {
        dirtyBlocks.insert(const_cast<DmBlock*>(owner));
    }
}

/// @brief 判断是否为标注实体类型（不含引线）
bool isDimensionEntityType(DM::EntityType type)
{
    return type == DM::EntityDimAligned
        || type == DM::EntityDimLinear
        || type == DM::EntityDimRadial
        || type == DM::EntityDimDiametric
        || type == DM::EntityDimAngular;
}
}  // namespace

void DmDependencyPropagator::propagate(DmDocument& doc, DmDependencyDirty dirty)
{
    if (dirty.empty())
    {
        return;
    }

    eraseInvalidStyles(dirty.textStyles);
    eraseInvalidStyles(dirty.dimStyles);
    dirty.blocks.erase(nullptr);

    if (dirty.empty())
    {
        return;
    }

    // Pass 1：全空间传播 TextStyle 与 DimStyle，使用 updated 去重避免重复重建
    if (!dirty.textStyles.empty() || !dirty.dimStyles.empty())
    {
        std::unordered_set<DmEntity*> updated;
        doc.forEachEntityTable([&](EntityTable& table)
        {
            for (DmEntity* e : table)
            {
                if (!e || e->isErased() || updated.count(e) > 0)
                {
                    continue;
                }

                const DM::EntityType type = e->getEntityType();
                bool matched = false;

                if (type == DM::EntityText
                    || type == DM::EntityAttribute
                    || type == DM::EntityAttributeDefinition)
                {
                    if (!dirty.textStyles.empty())
                    {
                        auto* text = static_cast<DmText*>(e);
                        matched = dirty.textStyles.count(text->getStyle()) > 0;
                    }
                }
                else if (type == DM::EntityMText)
                {
                    if (!dirty.textStyles.empty())
                    {
                        auto* mtext = static_cast<DmMText*>(e);
                        matched = dirty.textStyles.count(mtext->getStyle()) > 0;
                    }
                }
                else if (isDimensionEntityType(type))
                {
                    auto* dim = static_cast<DmDimension*>(e);
                    DmDimensionStyle* ds = dim->getStyle();
                    matched = dirty.dimStyles.count(ds) > 0
                        || dirty.textStyles.count(dim->getDataRef().textStyle()) > 0
                        || (ds && dirty.textStyles.count(ds->getDataConstRef().textStyle()) > 0);
                }
                else if (type == DM::EntityDimLeader)
                {
                    auto* leader = static_cast<DmLeader*>(e);
                    DmDimensionStyle* ds = leader->dimStyle();
                    matched = dirty.dimStyles.count(ds) > 0
                        || dirty.textStyles.count(leader->getDataRef().textStyle()) > 0
                        || (ds && dirty.textStyles.count(ds->getDataConstRef().textStyle()) > 0);
                }
                else if (type == DM::EntityBlockReference)
                {
                    if (!dirty.textStyles.empty())
                    {
                        auto* ref = static_cast<DmBlockReference*>(e);
                        bool attrUpdated = false;
                        for (DmAttribute* attr : ref->getAttributes())
                        {
                            if (attr && !attr->isErased() && dirty.textStyles.count(attr->getStyle()) > 0)
                            {
                                attr->update();
                                attrUpdated = true;
                            }
                        }
                        if (attrUpdated)
                        {
                            ref->forcedCalculateBorders();
                            table.notifyEntityModified(ref);
                            updated.insert(ref);
                            markOwnerBlockDirty(table, dirty.blocks);
                        }
                    }
                    continue;
                }

                if (matched)
                {
                    table.onObjectModified(e);
                    updated.insert(e);
                    markOwnerBlockDirty(table, dirty.blocks);
                }
            }
        });
    }

    // Pass 2：块依赖传播（逆向传递闭包 + 环检测 + 自底向上拓扑更新）
    if (dirty.blocks.empty())
    {
        return;
    }

    DmBlockTable* blockTable = doc.getBlockTable();
    std::unordered_set<DmBlock*> affectedBlocks = dirty.blocks;
    std::unordered_set<DmBlock*> cyclicBlocks;
    std::unordered_set<QString> affectedNames;

    for (DmBlock* blk : affectedBlocks)
    {
        if (blk)
        {
            affectedNames.insert(blk->getName());
        }
    }

    if (blockTable)
    {
        std::vector<DmBlock*> liveBlocks;
        for (DmBlock* blk : *blockTable)
        {
            if (blk && !blk->isErased())
            {
                liveBlocks.push_back(blk);
            }
        }

        // 建立双向依赖图：child -> parents（dependents），parent -> children（dependencies）
        std::unordered_map<DmBlock*, std::unordered_set<DmBlock*>> dependents;
        std::unordered_map<DmBlock*, std::unordered_set<DmBlock*>> dependencies;
        std::unordered_set<DmBlock*> selfCyclicBlocks;

        for (DmBlock* parent : liveBlocks)
        {
            for (DmEntity* e : parent->getEntityTable())
            {
                if (!e || e->isErased() || e->getEntityType() != DM::EntityBlockReference)
                {
                    continue;
                }
                auto* ref = static_cast<DmBlockReference*>(e);
                DmBlock* child = ref->blockId().get();
                if (!child)
                {
                    child = blockTable->find(ref->getName());
                }
                if (!child)
                {
                    DmBlock* cached = ref->getBlockForInsert();
                    if (cached && dirty.blocks.count(cached) > 0)
                    {
                        child = cached;
                    }
                }
                if (!child)
                {
                    continue;
                }
                if (child == parent)
                {
                    selfCyclicBlocks.insert(parent);
                }
                else
                {
                    dependents[child].insert(parent);
                    dependencies[parent].insert(child);
                }
            }
        }

        // 逆向传递闭包（BFS，visited 集合天然防死循环）
        std::queue<DmBlock*> bfsQueue;
        for (DmBlock* blk : dirty.blocks)
        {
            bfsQueue.push(blk);
        }
        while (!bfsQueue.empty())
        {
            DmBlock* current = bfsQueue.front();
            bfsQueue.pop();
            auto it = dependents.find(current);
            if (it == dependents.end())
            {
                continue;
            }
            for (DmBlock* parent : it->second)
            {
                if (affectedBlocks.insert(parent).second)
                {
                    affectedNames.insert(parent->getName());
                    bfsQueue.push(parent);
                }
            }
        }

        // Kahn 自底向上拓扑排序（只处理 affectedBlocks 子图）
        std::unordered_map<DmBlock*, std::size_t> inDegree;
        for (DmBlock* blk : affectedBlocks)
        {
            std::size_t degree = 0;
            auto it = dependencies.find(blk);
            if (it != dependencies.end())
            {
                for (DmBlock* child : it->second)
                {
                    if (child != blk && affectedBlocks.count(child) > 0)
                    {
                        ++degree;
                    }
                }
            }
            inDegree[blk] = degree;
        }

        std::queue<DmBlock*> topoQueue;
        for (DmBlock* blk : liveBlocks)
        {
            auto it = inDegree.find(blk);
            if (it != inDegree.end() && it->second == 0 && selfCyclicBlocks.count(blk) == 0)
            {
                topoQueue.push(blk);
            }
        }
        // 已擦除/不在 liveBlocks 的根块也须推进出度，以免依赖它们的父块入度无法归零
        for (DmBlock* blk : affectedBlocks)
        {
            if (blk && blk->isErased() && inDegree[blk] == 0)
            {
                topoQueue.push(blk);
            }
        }

        std::vector<DmBlock*> orderedBlocks;
        orderedBlocks.reserve(affectedBlocks.size());
        while (!topoQueue.empty())
        {
            DmBlock* current = topoQueue.front();
            topoQueue.pop();
            orderedBlocks.push_back(current);

            auto depIt = dependents.find(current);
            if (depIt == dependents.end())
            {
                continue;
            }
            for (DmBlock* parent : depIt->second)
            {
                if (affectedBlocks.count(parent) == 0 || selfCyclicBlocks.count(parent) > 0)
                {
                    continue;
                }
                auto degIt = inDegree.find(parent);
                if (degIt != inDegree.end() && degIt->second > 0)
                {
                    --degIt->second;
                    if (degIt->second == 0)
                    {
                        topoQueue.push(parent);
                    }
                }
            }
        }

        std::unordered_set<DmBlock*> orderedSet(orderedBlocks.begin(), orderedBlocks.end());
        for (DmBlock* blk : affectedBlocks)
        {
            if (blk && (selfCyclicBlocks.count(blk) > 0 || orderedSet.count(blk) == 0))
            {
                cyclicBlocks.insert(blk);
                YICAD_LOG(yicad::log::model(), yicad::LogLevel::Warning)
                    << "检测到循环嵌套块引用，跳过递归更新: " << blk->getName().toStdString();
            }
        }

        auto matchesBlockRef = [&](DmBlockReference* ref, DmBlock** outTarget) -> bool
        {
            DmBlock* byId = ref->blockId().get();
            DmBlock* target = byId ? byId : blockTable->find(ref->getName());
            if (outTarget)
            {
                *outTarget = target;
            }
            if (target && affectedBlocks.count(target) > 0)
            {
                return true;
            }
            if (affectedNames.count(ref->getName()) > 0)
            {
                return true;
            }
            DmBlock* cached = ref->getBlockForInsert();
            if (cached && affectedBlocks.count(cached) > 0)
            {
                if (outTarget && !*outTarget)
                {
                    *outTarget = cached;
                }
                return true;
            }
            return false;
        };

        // 按自底向上顺序更新受影响块内部的块参照
        for (DmBlock* blk : orderedBlocks)
        {
            if (!blk || blk->isErased())
            {
                continue;
            }
            doc.changeTracker().touchBlock(blk);
            for (DmEntity* e : blk->getEntityTable())
            {
                if (!e || e->isErased() || e->getEntityType() != DM::EntityBlockReference)
                {
                    continue;
                }
                auto* ref = static_cast<DmBlockReference*>(e);
                DmBlock* target = nullptr;
                if (!matchesBlockRef(ref, &target))
                {
                    continue;
                }
                if (target && (target == blk || cyclicBlocks.count(target) > 0))
                {
                    continue;
                }
                if (ref->blockId().isNull() && target && !target->isErased())
                {
                    ref->setBlock(target);
                }
                blk->getEntityTable().onObjectModified(ref);
            }
        }

        for (DmBlock* blk : cyclicBlocks)
        {
            if (blk && !blk->isErased())
            {
                doc.changeTracker().touchBlock(blk);
            }
        }
    }

    // 更新模型空间中的匹配块参照
    EntityTable* model = doc.modelSpace();
    if (!model)
    {
        return;
    }
    for (DmEntity* e : *model)
    {
        if (!e || e->isErased() || e->getEntityType() != DM::EntityBlockReference)
        {
            continue;
        }
        auto* ref = static_cast<DmBlockReference*>(e);
        DmBlock* byId = ref->blockId().get();
        DmBlock* target = byId ? byId : (blockTable ? blockTable->find(ref->getName()) : nullptr);
        bool matched = false;
        if (target && affectedBlocks.count(target) > 0)
        {
            matched = true;
        }
        else if (affectedNames.count(ref->getName()) > 0)
        {
            matched = true;
        }
        else
        {
            DmBlock* cached = ref->getBlockForInsert();
            if (cached && affectedBlocks.count(cached) > 0)
            {
                matched = true;
                if (!target)
                {
                    target = cached;
                }
            }
        }
        if (!matched)
        {
            continue;
        }
        if (target && cyclicBlocks.count(target) > 0)
        {
            continue;
        }
        if (ref->blockId().isNull() && target && !target->isErased())
        {
            ref->setBlock(target);
        }
        model->onObjectModified(ref);
    }
}
