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

/// @file EntityTable.cpp
/// @brief 实体表实现

#include "EntityTable.h"
#include "DmBlockReference.h"
#include "DmCustomEntity.h"
#include "DmDimension.h"
#include "DmDocument.h"
#include "DmEntityGroup.h"
#include "DmGiExplode.h"
#include "DmHatch.h"
#include "DmImage.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmPolyline.h"
#include "DmSolid.h"
#include "DmText.h"
#include "DmXline.h"
#include "GeTriangle3d.h"
#include "ScopedTimer.h"
#include <algorithm>
#include <array>
#include <limits>
#include <unordered_set>

namespace
{
/// @brief 递归收集非拥有只读子实体供空间检索（不触发 clone/explode）
void collectSearchEntitiesRecursive(DmEntity* entity, std::vector<DmEntity*>& ents,
    std::unordered_set<DmEntity*>& visited)
{
    if (!entity || visited.find(entity) != visited.end())
    {
        return;
    }

    visited.insert(entity);

    const Type type = entity->getTypeId();
    if (type == DmPolyline::getClassTypeId())
    {
        const auto& segs = static_cast<DmPolyline*>(entity)->segments();
        if (!segs.empty())
        {
            for (DmEntity* sub : segs)
            {
                collectSearchEntitiesRecursive(sub, ents, visited);
            }
            return;
        }
    }
    else if (type == DmBlockReference::getClassTypeId())
    {
        const auto& subs = static_cast<DmBlockReference*>(entity)->getEntityList();
        if (!subs.empty())
        {
            for (DmEntity* sub : subs)
            {
                collectSearchEntitiesRecursive(sub, ents, visited);
            }
            return;
        }
    }
    else if (entity->isDerivedFrom(DmDimension::getClassTypeId()))
    {
        auto* dim = static_cast<DmDimension*>(entity);
        bool hasChild = false;
        for (DmEntity* sub : dim->entities())
        {
            hasChild = true;
            collectSearchEntitiesRecursive(sub, ents, visited);
        }
        for (DmEntity* sub : dim->textGroup())
        {
            hasChild = true;
            collectSearchEntitiesRecursive(sub, ents, visited);
        }
        if (hasChild)
        {
            return;
        }
    }
    else if (type == DmLeader::getClassTypeId())
    {
        auto* leader = static_cast<DmLeader*>(entity);
        if (!leader->entities().isEmpty())
        {
            for (DmEntity* sub : leader->entities())
            {
                collectSearchEntitiesRecursive(sub, ents, visited);
            }
            return;
        }
    }
    else if (type == DmHatch::getClassTypeId())
    {
        auto filled = static_cast<DmHatch*>(entity)->getFilledEntities();
        if (filled && !filled->isEmpty())
        {
            for (DmEntity* sub : *filled)
            {
                collectSearchEntitiesRecursive(sub, ents, visited);
            }
            return;
        }
    }
    else if (entity->isDerivedFrom(DmCustomEntity::getClassTypeId()))
    {
        const auto& items = static_cast<const DmCustomEntity*>(entity)->queryEntities();
        if (!items.empty())
        {
            for (const DmGiExplode::Item& item : items)
            {
                collectSearchEntitiesRecursive(item.entity.get(), ents, visited);
            }
            return;
        }
    }

    ents.emplace_back(entity);
}

/// @brief 判断二维点是否落在矩形闭区间内
bool pointInRect2D(double px, double py, double left, double right, double bottom, double top)
{
    return px >= left && px <= right && py >= bottom && py <= top;
}

/// @brief 二维叉积判断点是否在三角形内部或边界上
bool pointInTriangle2D(const GeTriangle3d& tri, double px, double py)
{
    const double c1 = (tri.b.x - tri.a.x) * (py - tri.a.y) - (tri.b.y - tri.a.y) * (px - tri.a.x);
    const double c2 = (tri.c.x - tri.b.x) * (py - tri.b.y) - (tri.c.y - tri.b.y) * (px - tri.b.x);
    const double c3 = (tri.a.x - tri.c.x) * (py - tri.c.y) - (tri.a.y - tri.c.y) * (px - tri.c.x);
    const double eps = DM_TOLERANCE;
    return (c1 >= -eps && c2 >= -eps && c3 >= -eps) || (c1 <= eps && c2 <= eps && c3 <= eps);
}

/// @brief 判断基本图元是否与窗口四条边相交或落在窗口内
bool primitiveIntersectsRect(const DmEntity* ent, const GePoint3d& v1, const GePoint3d& v2,
                             const std::array<DmLine, 4>& edges)
{
    if (!ent)
    {
        return false;
    }
    if (ent->isInWindow(v1, v2))
    {
        return true;
    }
    if (ent->getTypeId() == DmSolid::getClassTypeId())
    {
        return static_cast<const DmSolid*>(ent)->isInCrossWindow(v1, v2);
    }
    for (const DmLine& edge : edges)
    {
        const GeVectorSolutions sol = Information::getIntersection(ent, &edge, true);
        if (sol.hasValid())
        {
            return true;
        }
    }
    return false;
}

/// @brief 判断三角形网格面片是否与交叉选择窗口相交
bool triangleIntersectsRect(const GeTriangle3d& tri, const GePoint3d& v1, const GePoint3d& v2,
                            const std::array<DmLine, 4>& edges)
{
    const double left = std::min(v1.x, v2.x);
    const double right = std::max(v1.x, v2.x);
    const double bottom = std::min(v1.y, v2.y);
    const double top = std::max(v1.y, v2.y);

    // 1. 任意三角形顶点在矩形内
    if (pointInRect2D(tri.a.x, tri.a.y, left, right, bottom, top)
        || pointInRect2D(tri.b.x, tri.b.y, left, right, bottom, top)
        || pointInRect2D(tri.c.x, tri.c.y, left, right, bottom, top))
    {
        return true;
    }
    // 2. 任意矩形角点在三角形内
    if (pointInTriangle2D(tri, left, bottom)
        || pointInTriangle2D(tri, right, bottom)
        || pointInTriangle2D(tri, right, top)
        || pointInTriangle2D(tri, left, top))
    {
        return true;
    }
    // 3. 任意三角形边与矩形边相交
    const std::array<DmLine, 3> triEdges = {
        DmLine(GePoint3d(tri.a.x, tri.a.y, 0.0), GePoint3d(tri.b.x, tri.b.y, 0.0)),
        DmLine(GePoint3d(tri.b.x, tri.b.y, 0.0), GePoint3d(tri.c.x, tri.c.y, 0.0)),
        DmLine(GePoint3d(tri.c.x, tri.c.y, 0.0), GePoint3d(tri.a.x, tri.a.y, 0.0))
    };
    for (const DmLine& te : triEdges)
    {
        for (const DmLine& re : edges)
        {
            if (Information::getIntersection(&te, &re, true).hasValid())
            {
                return true;
            }
        }
    }
    return false;
}

/// @brief 交叉选（从右往左）时判断实体是否与窗口相交
/// @details 基本实体直接与窗口四条边求交；组合实体按各自只读子图元分派；
///          文字仅在顶层包围盒已与窗口重叠时通过 DmGiExplode 做查询展开。
bool crossesWindow(DmEntity* e, const GePoint3d& v1, const GePoint3d& v2)
{
    if (!e)
    {
        return false;
    }
    const std::array<DmLine, 4> rectEdges = {
        DmLine(v1, GePoint3d(v2.x, v1.y, 0.0)),
        DmLine(GePoint3d(v2.x, v1.y, 0.0), v2),
        DmLine(v2, GePoint3d(v1.x, v2.y, 0.0)),
        DmLine(GePoint3d(v1.x, v2.y, 0.0), v1)
    };

    auto checkEntityRecursive = [&](const DmEntity* cur, auto&& self) -> bool {
        if (!cur)
        {
            return false;
        }
        const Type type = cur->getTypeId();
        if (type == DmSolid::getClassTypeId())
        {
            return static_cast<const DmSolid*>(cur)->isInCrossWindow(v1, v2);
        }
        if (type == DmHatch::getClassTypeId())
        {
            const auto* hatch = static_cast<const DmHatch*>(cur);
            if (hatch->isSolid())
            {
                for (const GeTriangle3d& tri : hatch->solidTriangles())
                {
                    if (triangleIntersectsRect(tri, v1, v2, rectEdges))
                    {
                        return true;
                    }
                }
                return false;
            }
            if (const DmEntityGroupPtr filled = hatch->getFilledEntities())
            {
                for (const DmEntity* sub : *filled)
                {
                    if (primitiveIntersectsRect(sub, v1, v2, rectEdges))
                    {
                        return true;
                    }
                }
            }
            return false;
        }
        if (type == DmBlockReference::getClassTypeId())
        {
            for (const DmEntity* sub : static_cast<const DmBlockReference*>(cur)->getEntityList())
            {
                if (self(sub, self))
                {
                    return true;
                }
            }
            return false;
        }
        if (cur->isDerivedFrom(DmDimension::getClassTypeId()))
        {
            const auto* dim = static_cast<const DmDimension*>(cur);
            for (const DmEntity* sub : dim->entities())
            {
                if (self(sub, self))
                {
                    return true;
                }
            }
            for (const DmEntity* sub : dim->textGroup())
            {
                if (self(sub, self))
                {
                    return true;
                }
            }
            return false;
        }
        if (type == DmLeader::getClassTypeId())
        {
            for (const DmEntity* sub : static_cast<const DmLeader*>(cur)->entities())
            {
                if (self(sub, self))
                {
                    return true;
                }
            }
            return false;
        }
        if (type == DmPolyline::getClassTypeId())
        {
            const auto& segs = static_cast<const DmPolyline*>(cur)->segments();
            if (!segs.empty())
            {
                for (const DmEntity* sub : segs)
                {
                    if (primitiveIntersectsRect(sub, v1, v2, rectEdges))
                    {
                        return true;
                    }
                }
                return false;
            }
            return primitiveIntersectsRect(cur, v1, v2, rectEdges);
        }
        if (cur->isDerivedFrom(DmCustomEntity::getClassTypeId()))
        {
            for (const DmGiExplode::Item& item : static_cast<const DmCustomEntity*>(cur)->queryEntities())
            {
                if (self(item.entity.get(), self))
                {
                    return true;
                }
            }
            return false;
        }
        if (type == DmText::getClassTypeId() || type == DmMText::getClassTypeId())
        {
            const auto items = DmGiExplode::run(*cur, cur->getDocument(), DmGiExplode::Purpose::Query);
            for (const DmGiExplode::Item& item : items)
            {
                if (primitiveIntersectsRect(item.entity.get(), v1, v2, rectEdges))
                {
                    return true;
                }
            }
            return false;
        }
        return primitiveIntersectsRect(cur, v1, v2, rectEdges);
    };

    return checkEntityRecursive(e, checkEntityRecursive);
}
}

EntityTable::EntityTable() = default;

EntityTable::~EntityTable()
{
    for (auto e : m_ents)
    {
        delete e;
    }
    m_ents.clear();
    m_entMap.clear();
}

/// @brief 直接添加实体
bool EntityTable::add_direct(DmEntity *e)
{
    if (!m_pDoc || !e)
        return false;
    DmObjectId id = e->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, e);
    }
    auto it = m_entMap.find(id);
    if (it != m_entMap.end())
        return false;
    e->setOwnerTable(this);
    m_entMap[id] = e;
    m_ents.emplace_back(e);
    if (!e->isErased())
    {
        m_searchTree.insert(e);
        ++m_liveCount;
    }
    touch(e, DmEntityChangeFlag::Added);
    return true;
}

/// @brief 搜索包围框与指定区域有重叠的实体
void EntityTable::searchEntities(const GePoint3d& min, const GePoint3d& max, std::vector<DmEntity*>& ents, bool onlyVisible, bool searchSubEnts)
{
    const GeBox3d queryBox(min, max);
    if (searchSubEnts)
    {
        std::vector<DmEntity*> found;
        m_searchTree.search(queryBox, found);

        std::unordered_set<DmEntity*> visited;
        std::vector<DmEntity*> expanded;
        expanded.reserve(found.size());
        for (auto e : found)
        {
            collectSearchEntitiesRecursive(e, expanded, visited);
        }
        ents = std::move(expanded);
    }
    else
    {
        // 空间搜索树中只存放顶层实体且每个实体唯一，可直接返回
        std::vector<DmEntity*> found;
        m_searchTree.search(queryBox, found);
        ents = std::move(found);
    }

    // 仅可见实体
    if (onlyVisible)
    {
        ents.erase(std::remove_if(ents.begin(), ents.end(),
            [](DmEntity* e) { return !e->isVisible() || e->isErased(); }), ents.end());
    }
}

/// @brief 完全落在矩形内的顶层实体（窗选）
std::vector<DmEntity*> EntityTable::entitiesInsideRect(const GePoint3d& corner1, const GePoint3d& corner2,
    const std::vector<Type>& types)
{
    return entitiesInRect(corner1, corner2, false, types);
}

/// @brief 落在矩形内或与矩形边界相交的顶层实体（交叉选）
std::vector<DmEntity*> EntityTable::entitiesCrossingRect(const GePoint3d& corner1, const GePoint3d& corner2,
    const std::vector<Type>& types)
{
    return entitiesInRect(corner1, corner2, true, types);
}

/// @brief 两个矩形查询的共同实现
std::vector<DmEntity*> EntityTable::entitiesInRect(const GePoint3d& corner1, const GePoint3d& corner2,
    bool crossing, const std::vector<Type>& types)
{
    const GePoint3d min(std::min(corner1.x, corner2.x), std::min(corner1.y, corner2.y), 0.0);
    const GePoint3d max(std::max(corner1.x, corner2.x), std::max(corner1.y, corner2.y), 0.0);

    std::vector<DmEntity*> hits;

    // 判断单个顶层实体是否命中
    auto collectIfHit = [&](DmEntity* e)
    {
        if (!types.empty()
            && std::none_of(types.begin(), types.end(), [e](const Type& t) { return !t.isBad() && e->isDerivedFrom(t); }))
        {
            return;
        }

        if (!e->isVisible() || e->isErased())
        {
            return;
        }

        // 先用顶层实体包围盒做一次粗过滤，避免全量跑几何相交判断。
        if (e->getMax().x < min.x || e->getMin().x > max.x
            || e->getMax().y < min.y || e->getMin().y > max.y)
        {
            return;
        }

        // 完全包含；交叉选时与矩形相交也算
        if (e->isInWindow(corner1, corner2) || (crossing && crossesWindow(e, corner1, corner2)))
        {
            hits.push_back(e);
        }
    };

    // 候选实体的取法（P10）：矩形盖住全部实体的包围框时每个实体都会命中，
    // 顺序遍历实体表最快；否则用空间搜索树只取包围盒与矩形重叠的顶层实体，
    // 取法与点选（Snapper::catchEntity 的 ResolveNone 分支）相同。两条路径对每个
    // 实体做同样的判断，结果一致，只是快慢不同。
    GePoint3d allMin, allMax;
    bool coversAll = getSearchBounds(allMin, allMax)
        && min.x <= allMin.x && min.y <= allMin.y && max.x >= allMax.x && max.y >= allMax.y;
    if (coversAll)
    {
        for (auto e : *this)
        {
            collectIfHit(e);
        }
    }
    else
    {
        // 可见性留给 collectIfHit 判断，不让 searchEntities 再过滤一遍
        std::vector<DmEntity*> candidates;
        searchEntities(min, max, candidates, false, false);
        for (auto e : candidates)
        {
            collectIfHit(e);
        }
    }
    return hits;
}

/// @brief 获得第一个未被删除的索引
int EntityTable::getFirstValidIndex() const
{
    int firstValidIdx = -1;
    int size = (int)m_ents.size();
    for (int i = 0; i < size; i++)
    {
        if (!m_ents.at(i)->isErased())
        {
            firstValidIdx = i;
            break;
        }
    }
    return firstValidIdx;
}

/// @brief 直接删除实体
bool EntityTable::remove_direct(DmEntity *obj)
{
    if (!obj)
        return false;
    const DmObjectId id = obj->getId();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().destroyEntity(obj, m_ownerBlock);
    }
    auto it2 = std::find(m_ents.begin(), m_ents.end(), obj);
    if (it2 != m_ents.end())
    {
        m_ents.erase(it2);
    }
    m_entMap.erase(id);
    if (!obj->isErased() && m_liveCount > 0)
    {
        --m_liveCount;
    }
    // 须在 detachDestroyed 之前从空间搜索树移除（移除逻辑依赖 entity->getId().isValid()）
    m_searchTree.remove(obj);
    if (m_pDoc)
    {
        m_pDoc->handleTable().detachDestroyed(id);
    }
    delete obj;
    return true;
}

/// @brief 直接清空所有实体
void EntityTable::clear_direct()
{
    for (auto obj : m_ents)
    {
        const DmObjectId id = obj->getId();
        if (m_pDoc)
        {
            m_pDoc->changeTracker().destroyEntity(obj, m_ownerBlock);
        }
        m_entMap.erase(id);
        // 须在 detachDestroyed 之前从空间搜索树移除
        m_searchTree.remove(obj);
        if (m_pDoc)
        {
            m_pDoc->handleTable().detachDestroyed(id);
        }
        delete obj;
    }
    m_ents.clear();
    m_liveCount = 0;
}

void EntityTable::setObjectErased(DmObject* obj, bool erased)
{
    auto* e = static_cast<DmEntity*>(obj);
    if (!e || e->isErased() == erased)
    {
        return;
    }
    e->setErased(erased);
    if (erased)
    {
        m_searchTree.remove(e);
        if (m_liveCount > 0)
        {
            --m_liveCount;
        }
    }
    else
    {
        m_searchTree.insert(e);
        ++m_liveCount;
    }
    touch(e, erased ? DmEntityChangeFlag::Erased : DmEntityChangeFlag::UnErased);
}

void EntityTable::onObjectModified(DmObject* obj)
{
    auto* e = static_cast<DmEntity*>(obj);
    if (!e)
    {
        return;
    }
    e->update();
    if (!e->isErased())
    {
        m_searchTree.update(e);
    }
    touch(e);
}

void EntityTable::destroyObject(DmObject* obj)
{
    remove_direct(static_cast<DmEntity*>(obj));
}

/// @brief 添加实体
void EntityTable::add(DmEntity *e)
{
    if (!m_pDoc || !e)
    {
        return;
    }
    DmObjectId id = e->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, e);
    }
    if (find(id) != nullptr)
    {
        return;
    }
    // 先登记 AddObjectOp，再 add_direct 避免写屏障误报
    m_pDoc->undoManager().recordAdd(this, e);
    add_direct(e);
}

/// @brief 通过 id 移除实体
void EntityTable::remove(DmObjectId id)
{
    if (!m_pDoc)
    {
        return;
    }
    auto it = m_entMap.find(id);
    if (it == m_entMap.end())
    {
        return;
    }
    m_pDoc->undoManager().recordRemove(this, it->second);
}

/// @brief 移除实体
void EntityTable::remove(DmEntity *e)
{
    if (!e)
    {
        return;
    }
    remove(e->getId());
}

/// @brief 通过 id 查找实体
DmEntity *EntityTable::find(DmObjectId id)
{
    auto it = m_entMap.find(id);
    if (it == m_entMap.end())
        return nullptr;
    return it->second;
}

/// @brief 开始修改实体
void EntityTable::startModify(DmObject *e)
{
    if (!m_pDoc || !e)
    {
        return;
    }
    DmEntity* ent = static_cast<DmEntity*>(e);
    m_pDoc->undoManager().recordModify(this, ent);
    touch(ent);
}

void EntityTable::notifyEntityModified(DmEntity* e)
{
    m_searchTree.update(e);
    touch(e);
}

void EntityTable::touch(DmEntity* e, DmEntityChangeFlag flags)
{
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchEntity(e, m_ownerBlock, flags);
    }
}

EntityTable::iterator EntityTable::begin()
{
    return EntityTable::iterator(m_ents.begin(), m_ents.end());
}

EntityTable::iterator EntityTable::end()
{
    return EntityTable::iterator(m_ents.end());
}

EntityTable::const_iterator EntityTable::begin() const
{
    return EntityTable::const_iterator(m_ents.begin(), m_ents.end());
}

EntityTable::const_iterator EntityTable::end() const
{
    return EntityTable::const_iterator(m_ents.end());
}

/// @brief 获得实体数（不含已删除）
int EntityTable::count() const
{
    return static_cast<int>(m_liveCount);
}

/// @brief 查找从指定坐标沿指定角度方向延伸的虚拟构造线与最近实体的交点
/// @param [in] coord 起始坐标
/// @param [in] angle 射线角度（弧度）
/// @param [out] dist 返回最近交点的距离（可为 nullptr）
/// @return 最近的虚拟交点；若无交点或最近实体不存在，则返回 coord 本身
std::optional<GePoint3d> EntityTable::getNearestVirtualIntersection(const GePoint3d& coord, const double& angle, double* dist)
{
    // 虚拟交点捕捉耗时埋点，默认关闭，见 ScopedTimer.h。
    YICAD_SCOPED_TIMER(yicad::counters::nearestVirtualIntersection());

    // 查找离起始坐标最近的实体，不限距离，跳过不可见实体与顶层图片实体，
    // 取解析到的子实体——与原先对渲染容器调用
    // getNearestEntity(coord, nullptr, DM::ResolveAllButTextImage) 的语义一致，
    // 改为在空间搜索树上做最近邻查询，不再遍历全部实体（P10）。
    const DmEntity* nearest = m_searchTree.nearest(coord, [&coord](DmEntity* e)
    {
        if (e->isErased() || !e->isVisible() || e->getTypeId() == DmImage::getClassTypeId())
        {
            return std::numeric_limits<double>::infinity();
        }
        DmEntity* subEntity = nullptr;
        return e->getDistanceToPoint(coord, &subEntity, DM::ResolveAllButTextImage);
    });
    DmEntity* closestEntity = nullptr;
    if (nearest)
    {
        nearest->getDistanceToPoint(coord, &closestEntity, DM::ResolveAllButTextImage);
    }

    if (closestEntity)
    {
        // 创建一条通过起始坐标、方向为指定角度的临时构造线（无限直线）
        const GeVector3d direction(std::cos(angle), std::sin(angle), 0.0);
        XLineData data(coord, direction);
        DmXline line(nullptr, data);

        // 计算构造线与最近实体的几何交点
        GeVectorSolutions sol = Information::getIntersection(closestEntity, &line, true);
        if (sol.empty())
        {
            // 无交点，返回原始坐标
            return coord;
        }
        else
        {
            // 返回离起始坐标最近的交点
            return sol.getClosest(coord, dist, nullptr);
        }
    }
    else
    {
        // 附近无实体，返回原始坐标
        return coord;
    }
}
