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

/// @file DmEntityGroup.cpp
/// @brief 独立实体组合容器实现

#include "DmEntityGroup.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "DmCurve.h"
#include "DmHatch.h"
#include "DmImage.h"
#include "DmDocumentTransfer.h"
#include "DmEntity.h"
#include "DmLayer.h"
#include "DmLine.h"
#include "IGiGeometry.h"

static_assert(!std::is_base_of_v<DmEntity, DmEntityGroup>,
              "DmEntityGroup 必须是独立组合容器，不得继承 DmEntity");
static_assert(!std::is_base_of_v<DmObject, DmEntityGroup>,
              "DmEntityGroup 必须是独立组合容器，不得继承 DmObject");

namespace
{
/// @brief 校验仿射变换矩阵所有元素有限且非奇异
bool isValidGroupTransform(const GeMatrix3d& xform) noexcept
{
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            if (!std::isfinite(xform.entry[r][c]))
            {
                return false;
            }
        }
    }
    return xform.isAffine() && !xform.isSingular();
}
}  // namespace

DmEntityGroup::DmEntityGroup(bool owner) noexcept
    : m_owner(owner)
{
}

DmEntityGroup::~DmEntityGroup()
{
    if (m_owner)
    {
        for (DmEntity* e : m_entities)
        {
            delete e;
        }
    }
    m_entities.clear();
}

DmEntityGroup::DmEntityGroup(DmEntityGroup&& other) noexcept
    : m_entities(std::move(other.m_entities))
    , m_owner(other.m_owner)
    , m_bounds(other.m_bounds)
{
    other.m_entities.clear();
    other.m_bounds.reset();
}

DmEntityGroup& DmEntityGroup::operator=(DmEntityGroup&& other) noexcept
{
    if (this == &other)
    {
        return *this;
    }
    if (m_owner)
    {
        for (DmEntity* e : m_entities)
        {
            delete e;
        }
    }
    m_entities = std::move(other.m_entities);
    m_owner = other.m_owner;
    m_bounds = other.m_bounds;
    other.m_entities.clear();
    other.m_bounds.reset();
    return *this;
}

std::shared_ptr<DmEntityGroup> DmEntityGroup::clone() const
{
    auto copy = std::make_shared<DmEntityGroup>(m_owner);
    copy->m_entities.reserve(m_entities.size());
    for (DmEntity* e : m_entities)
    {
        if (!e)
        {
            continue;
        }
        copy->m_entities.push_back(m_owner ? e->clone() : e);
    }
    copy->m_bounds = m_bounds;
    return copy;
}

void DmEntityGroup::addOwned(std::unique_ptr<DmEntity> entity)
{
    if (!entity)
    {
        return;
    }
    addEntity(entity.release());
}

void DmEntityGroup::addEntity(DmEntity* entity)
{
    if (!entity)
    {
        return;
    }
    if (entity->getTypeId() == DmImage::getClassTypeId() || entity->getTypeId() == DmHatch::getClassTypeId())
    {
        m_entities.insert(m_entities.begin(), entity);
    }
    else
    {
        m_entities.push_back(entity);
    }
    adjustBorders(entity);
}

void DmEntityGroup::appendEntity(DmEntity* entity)
{
    if (!entity)
    {
        return;
    }
    m_entities.push_back(entity);
    adjustBorders(entity);
}

void DmEntityGroup::prependEntity(DmEntity* entity)
{
    if (!entity)
    {
        return;
    }
    m_entities.insert(m_entities.begin(), entity);
    adjustBorders(entity);
}

void DmEntityGroup::insertEntity(int index, DmEntity* entity)
{
    if (!entity)
    {
        return;
    }
    const int clamped = std::clamp(index, 0, static_cast<int>(m_entities.size()));
    m_entities.insert(m_entities.begin() + clamped, entity);
    adjustBorders(entity);
}

bool DmEntityGroup::removeEntity(DmEntity* entity)
{
    auto it = std::find(m_entities.begin(), m_entities.end(), entity);
    if (it == m_entities.end())
    {
        return false;
    }
    m_entities.erase(it);
    if (m_owner)
    {
        delete entity;
    }
    calculateBorders();
    return true;
}

void DmEntityGroup::clear()
{
    if (m_owner)
    {
        for (DmEntity* e : m_entities)
        {
            delete e;
        }
    }
    m_entities.clear();
    resetBorders();
}

void DmEntityGroup::addRectangle(const GePoint3d& v0, const GePoint3d& v1)
{
    addEntity(new DmLine(v0, GePoint3d(v1.x, v0.y, v0.z)));
    addEntity(new DmLine(GePoint3d(v1.x, v0.y, v0.z), v1));
    addEntity(new DmLine(v1, GePoint3d(v0.x, v1.y, v1.z)));
    addEntity(new DmLine(GePoint3d(v0.x, v1.y, v1.z), v0));
}

DmEntity* DmEntityGroup::entityAt(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_entities.size()))
    {
        return nullptr;
    }
    return m_entities[static_cast<std::size_t>(index)];
}

int DmEntityGroup::findEntity(const DmEntity* entity) const
{
    auto it = std::find(m_entities.begin(), m_entities.end(), entity);
    if (it == m_entities.end())
    {
        return -1;
    }
    return static_cast<int>(it - m_entities.begin());
}

void DmEntityGroup::resetBorders()
{
    m_bounds.reset();
}

void DmEntityGroup::adjustBorders(DmEntity* entity)
{
    if (entity)
    {
        m_bounds.merge(entity->boundingBox());
    }
}

void DmEntityGroup::adjustBorders()
{
    resetBorders();
    for (DmEntity* e : m_entities)
    {
        if (!e)
        {
            continue;
        }
        DmLayer* layer = e->getLayer();
        if (e->isVisible() && !(layer && layer->isFrozen()))
        {
            adjustBorders(e);
        }
    }
}

void DmEntityGroup::normalizeCalculatedBounds()
{
    // 兼容损坏数据（如 PLANS.dxf）将空盒或越界边界归一化到原点
    if (m_bounds.isEmpty())
    {
        m_bounds = GeBox3d(GePoint3d::kOrigin, GePoint3d::kOrigin);
        return;
    }
    GePoint3d mn = m_bounds.minPoint();
    GePoint3d mx = m_bounds.maxPoint();
    if (mn.x > mx.x || mn.x > DM_MAXDOUBLE || mx.x > DM_MAXDOUBLE || mn.x < DM_MINDOUBLE || mx.x < DM_MINDOUBLE)
    {
        mn.x = 0.0;
        mx.x = 0.0;
    }
    if (mn.y > mx.y || mn.y > DM_MAXDOUBLE || mx.y > DM_MAXDOUBLE || mn.y < DM_MINDOUBLE || mx.y < DM_MINDOUBLE)
    {
        mn.y = 0.0;
        mx.y = 0.0;
    }
    m_bounds = GeBox3d(mn, mx);
}

void DmEntityGroup::calculateBorders()
{
    resetBorders();
    for (DmEntity* e : m_entities)
    {
        if (!e)
        {
            continue;
        }
        DmLayer* layer = e->getLayer();
        if (e->isVisible() && !(layer && layer->isFrozen()))
        {
            e->calculateBorders();
            adjustBorders(e);
        }
    }
    normalizeCalculatedBounds();
}

void DmEntityGroup::forcedCalculateBorders()
{
    resetBorders();
    for (DmEntity* e : m_entities)
    {
        if (!e)
        {
            continue;
        }
        e->calculateBorders();
        adjustBorders(e);
    }
    normalizeCalculatedBounds();
}

GePoint3d DmEntityGroup::getMin() const
{
    if (m_bounds.isEmpty())
    {
        return GePoint3d(DM_MAXDOUBLE, DM_MAXDOUBLE, DM_MAXDOUBLE);
    }
    return m_bounds.minPoint();
}

GePoint3d DmEntityGroup::getMax() const
{
    if (m_bounds.isEmpty())
    {
        return GePoint3d(DM_MINDOUBLE, DM_MINDOUBLE, DM_MINDOUBLE);
    }
    return m_bounds.maxPoint();
}

GeVector3d DmEntityGroup::getWidthHeight() const
{
    if (m_bounds.isEmpty())
    {
        return GeVector3d::zero();
    }
    return m_bounds.size();
}

void DmEntityGroup::update()
{
    for (DmEntity* e : m_entities)
    {
        if (e)
        {
            e->update();
        }
    }
    adjustBorders();
}

void DmEntityGroup::setVisible(bool v)
{
    for (DmEntity* e : m_entities)
    {
        if (e)
        {
            e->setVisible(v);
        }
    }
}

bool DmEntityGroup::transformBy(const GeMatrix3d& xform)
{
    if (!isValidGroupTransform(xform))
    {
        return false;
    }
    bool ok = true;
    for (DmEntity* e : m_entities)
    {
        if (e && !e->transformBy(xform))
        {
            ok = false;
        }
    }
    adjustBorders();
    return ok;
}

void DmEntityGroup::move(const GeVector3d& offset)
{
    (void)transformBy(GeMatrix3d::translation(offset));
}

void DmEntityGroup::rotateAngle(const GePoint3d& center, double angle)
{
    (void)transformBy(GeMatrix3d::rotationZ(angle, center));
}

void DmEntityGroup::rotate(const GePoint3d& center, const GeVector3d& angleVector)
{
    if (angleVector.length2dSq() <= 1.0e-24)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::rotationZ(std::atan2(angleVector.y, angleVector.x), center));
}

void DmEntityGroup::scale(const GePoint3d& center, const GeVector3d& factor)
{
    // 2D 缩放因子默认 z = 0；直接构造缩放矩阵会导致 det = 0 奇异
    double sz = factor.z;
    if (sz == 0.0)
    {
        sz = (std::fabs(std::fabs(factor.x) - std::fabs(factor.y)) <= 1.0e-12 && std::fabs(factor.x) > 0.0)
            ? std::fabs(factor.x)
            : 1.0;
    }
    (void)transformBy(GeMatrix3d::scaling(factor.x, factor.y, sz, center));
}

void DmEntityGroup::scale(const GePoint3d& center, double factor)
{
    (void)transformBy(GeMatrix3d::scaling(factor, center));
}

void DmEntityGroup::scale(const GeVector3d& factor)
{
    scale(GePoint3d::kOrigin, factor);
}

void DmEntityGroup::mirror(const GePoint3d& axisPoint1, const GePoint3d& axisPoint2)
{
    if (axisPoint1.distanceTo(axisPoint2) <= GeTol::defaultTol().equalPoint)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::mirroring(axisPoint1, axisPoint2));
}

void DmEntityGroup::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
    for (DmEntity* e : m_entities)
    {
        if (e)
        {
            e->moveRef(ref, offset);
        }
    }
    adjustBorders();
}

void DmEntityGroup::transferTo(DmDocumentTransfer& transfer)
{
    for (DmEntity* e : m_entities)
    {
        if (e)
        {
            e->transferTo(transfer);
        }
    }
}

double DmEntityGroup::getLength() const
{
    double ret = 0.0;
    for (DmEntity* e : m_entities)
    {
        if (!e || !e->isVisible())
        {
            continue;
        }
        double l = -1.0;
        if (const auto* curve = yicad_dynamic_cast<const DmCurve>(e))
        {
            l = curve->getLength();
        }
        if (l < 0.0)
        {
            return -1.0;
        }
        ret += l;
    }
    return ret;
}

double DmEntityGroup::getDistanceToPoint(const GePoint3d& coord, DmEntity** entity, DM::ResolveLevel level) const
{
    double minDist = DM_MAXDOUBLE;
    DmEntity* closestEntity = nullptr;
    DmEntity* subEntity = nullptr;

    for (DmEntity* e : m_entities)
    {
        if (!e || !e->isVisible())
        {
            continue;
        }
        if (level == DM::ResolveAllButTextImage && e->getTypeId() == DmImage::getClassTypeId())
        {
            continue;
        }
        subEntity = nullptr;
        const double curDist = e->getDistanceToPoint(coord, &subEntity, level);
        if (curDist <= minDist)
        {
            if (level == DM::ResolveAll || level == DM::ResolveAllButTextImage)
            {
                closestEntity = subEntity;
            }
            else
            {
                closestEntity = e;
            }
            minDist = curDist;
        }
    }

    if (entity)
    {
        *entity = closestEntity;
    }
    return minDist;
}

DmEntity* DmEntityGroup::getNearestEntity(const GePoint3d& coord, double* dist, DM::ResolveLevel level) const
{
    DmEntity* e = nullptr;
    const double d = getDistanceToPoint(coord, &e, level);
    if (dist)
    {
        *dist = d;
    }
    return e;
}

std::optional<GePoint3d> DmEntityGroup::getNearestPointOnEntity(const GePoint3d& coord, bool onEntity,
                                                                double* dist, DmEntity** entity) const
{
    std::optional<GePoint3d> point;
    DmEntity* en = getNearestEntity(coord, dist, DM::ResolveNone);
    if (en && en->isVisible())
    {
        point = en->getNearestPointOnEntity(coord, onEntity, dist, entity);
        if (!point)
        {
            // DmText/DmMText 等实体的 getNearestPointOnEntity 返回空值，回退到 getDistanceToPoint
            const double curDist = en->getDistanceToPoint(coord);
            if (dist)
            {
                *dist = curDist;
            }
            point = coord;
        }
    }
    return point;
}

std::optional<GePoint3d> DmEntityGroup::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = 0.0;
    std::optional<GePoint3d> closestPoint;

    for (DmEntity* en : m_entities)
    {
        if (!en || !en->isVisible())
        {
            continue;
        }
        const std::optional<GePoint3d> point = en->getNearestEndpoint(coord, &curDist);
        if (point && curDist < minDist)
        {
            closestPoint = point;
            minDist = curDist;
            if (dist)
            {
                *dist = minDist;
            }
        }
    }
    return closestPoint;
}

std::optional<GePoint3d> DmEntityGroup::getNearestCenter(const GePoint3d& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> closestPoint;

    for (DmEntity* en : m_entities)
    {
        if (!en || !en->isVisible())
        {
            continue;
        }
        const std::optional<GePoint3d> point = en->getNearestCenter(coord, &curDist);
        if (point && curDist < minDist)
        {
            closestPoint = point;
            minDist = curDist;
        }
    }
    if (dist)
    {
        *dist = minDist;
    }
    return closestPoint;
}

std::optional<GePoint3d> DmEntityGroup::getNearestMiddle(const GePoint3d& coord, double* dist, int middlePoints) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> closestPoint;

    for (DmEntity* en : m_entities)
    {
        if (!en || !en->isVisible())
        {
            continue;
        }
        const std::optional<GePoint3d> point = en->getNearestMiddle(coord, &curDist, middlePoints);
        if (point && curDist < minDist)
        {
            closestPoint = point;
            minDist = curDist;
        }
    }
    if (dist)
    {
        *dist = minDist;
    }
    return closestPoint;
}

std::optional<GePoint3d> DmEntityGroup::getNearestRef(const GePoint3d& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = 0.0;
    std::optional<GePoint3d> closestPoint;

    for (DmEntity* en : m_entities)
    {
        if (!en || !en->isVisible())
        {
            continue;
        }
        const std::optional<GePoint3d> point = en->getNearestRef(coord, &curDist);
        if (point && curDist < minDist)
        {
            closestPoint = point;
            minDist = curDist;
            if (dist)
            {
                *dist = minDist;
            }
        }
    }
    return closestPoint;
}

void DmEntityGroup::worldDraw(IGiWorldDraw& wd) const
{
    for (const DmEntity* e : m_entities)
    {
        if (e)
        {
            wd.geometry().draw(*e);
        }
    }
}
