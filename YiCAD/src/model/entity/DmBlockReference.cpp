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


/// @file DmBlockReference.cpp
/// @brief 块参照类的实现，包括子实体管理、几何变换、捕捉计算和序列化

#include "DmBlockReference.h"
#include "DmAttribute.h"
#include "DmAttributeDefinition.h"

#include <iostream>
#include <cmath>

#include "IDmFiler.h"
#include "DmArc.h"
#include "DmCircle.h"
#include "DmEllipse.h"
#include "DmBlock.h"
#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmLayer.h"
#include "Math2d.h"
#include "Debug.h"
#include "DmSettings.h"
#include "DmMemento.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmBlockReference, DmEntity, 0);

namespace
{
struct DmBlockRefMemento final : IDmMemento
{
    DmEntityBaseState base;
    DmBlockReferenceData data;
    DmTypedId<DmBlock> blockId;
    std::vector<std::unique_ptr<IDmMemento>> attributes;

    DmBlockRefMemento(DmEntityBaseState b,
                      DmBlockReferenceData d,
                      DmTypedId<DmBlock> blkId,
                      std::vector<std::unique_ptr<IDmMemento>> attrs)
        : base(std::move(b))
        , data(std::move(d))
        , blockId(blkId)
        , attributes(std::move(attrs))
    {
    }

    std::size_t memoryBytes() const override
    {
        std::size_t total = sizeof(*this);
        for (const auto& attr : attributes)
        {
            if (attr)
            {
                total += attr->memoryBytes();
            }
        }
        return total;
    }
};
}  // namespace

std::unique_ptr<IDmMemento> DmBlockReference::captureMemento() const
{
    std::vector<std::unique_ptr<IDmMemento>> attrs;
    for (DmEntity* e : m_subEntities)
    {
        if (e && e->getTypeId() == DmAttribute::getClassTypeId())
        {
            attrs.push_back(e->captureMemento());
        }
    }
    return std::make_unique<DmBlockRefMemento>(captureEntityBase(), data, m_blockId, std::move(attrs));
}

void DmBlockReference::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmBlockRefMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }

    swapEntityBase(m->base);
    std::swap(data, m->data);
    std::swap(m_blockId, m->blockId);

    std::vector<std::unique_ptr<IDmMemento>> currentAttrs;
    for (DmEntity* e : m_subEntities)
    {
        if (e && e->getTypeId() == DmAttribute::getClassTypeId())
        {
            currentAttrs.push_back(e->captureMemento());
        }
    }

    qDeleteAll(m_subEntities);
    m_subEntities.clear();

    DmDocument* doc = getDocument();
    for (auto& attrMem : m->attributes)
    {
        if (!attrMem)
        {
            continue;
        }
        auto* attr = new DmAttribute();
        // DmEntity::setDocument(nullptr) 会解引用空指针，仅在有文档时调用
        if (doc)
        {
            attr->setDocument(doc);
        }
        attr->setOwnerInsert(this);
        attr->swapMemento(*attrMem);
        m_subEntities.append(attr);
    }

    m->attributes = std::move(currentAttrs);

    if (data.updateMode != DM::NoUpdate)
    {
        update();
    }
    else
    {
        forcedCalculateBorders();
        bumpRevision();
    }
}

DmBlockReferenceData::DmBlockReferenceData(const QString& _name, GePoint3d _insertionPoint, GeVector3d _scaleFactor, double _angle,
    int _cols, int _rows, GeVector3d _spacing, DmBlockTable* _blockSource, DM::UpdateMode _updateMode, QString _path)
    : name(_name)
    , insertionPoint(_insertionPoint)
    , scaleFactor(_scaleFactor)
    , angle(_angle)
    , cols(_cols)
    , rows(_rows)
    , spacing(_spacing)
    , blockSource(_blockSource)
    , updateMode(_updateMode)
    , path(_path)
{
}

/// @param parent 该块参照所属的父实体
DmBlockReference::DmBlockReference(DmEntity* /*parent*/, const DmBlockReferenceData& d)
    : DmEntity()
    , data(d)
{
    if (data.blockSource && !data.name.isEmpty())
    {
        if (DmBlock* found = data.blockSource->find(data.name))
        {
            m_blockId = DmTypedId<DmBlock>(found->getId());
        }
    }

    if (data.updateMode != DM::NoUpdate)
    {
        update();
    }
}

void DmBlockReference::setDocument(DmDocument* pDoc)
{
    DmEntity::setDocument(pDoc);
    if (m_blockId.isNull() && !data.name.isEmpty())
    {
        DmBlockTable* table = data.blockSource ? data.blockSource : (pDoc ? pDoc->getBlockTable() : nullptr);
        if (table)
        {
            if (DmBlock* found = table->find(data.name))
            {
                m_blockId = DmTypedId<DmBlock>(found->getId());
            }
        }
    }
}

DmBlockReference::~DmBlockReference()
{
    qDeleteAll(m_subEntities);
    m_subEntities.clear();
}

DmEntity* DmBlockReference::clone() const
{
    DmBlockReference* i = new DmBlockReference(*this);
    // 深拷贝子实体，保留 m_blockId
    i->m_subEntities.clear();
    for (auto e : m_subEntities)
    {
        DmEntity* ce = e->clone();
        if (ce->getTypeId() == DmAttribute::getClassTypeId())
        {
            static_cast<DmAttribute*>(ce)->setOwnerInsert(i);
        }
        i->m_subEntities.append(ce);
    }
    return i;
}

DmBlockReferenceData DmBlockReference::getData() const
{
    return data;
}

// 更新该块参照的子实体缓存。
// 当其依赖的块定义发生变化时，需要调用此方法。
void DmBlockReference::update()
{
    bumpRevision();

    // 把属性留下，其余踢掉
    std::list<DmEntity*> otherEnts;
    for (auto e : m_subEntities)
    {
        if (e->getTypeId() != DmAttribute::getClassTypeId())
        {
            otherEnts.emplace_back(e);
        }
    }
    for (auto e : otherEnts)
    {
        m_subEntities.removeOne(e);
        delete e;
    }

    DmBlock* blk = getBlockForInsert();
    if (m_blockId.isNull() && blk)
    {
        m_blockId = DmTypedId<DmBlock>(blk->getId());
    }
    if (!blk)
    {
        return;
    }

    constexpr double MIN_SCALE_EPSILON = 1.0e-6;
    if (fabs(data.scaleFactor.x) < MIN_SCALE_EPSILON || fabs(data.scaleFactor.y) < MIN_SCALE_EPSILON)
    {
        return;
    }

    const DmPen ownerPen = getPen(true);
    const GePoint3d basePoint = blk->getBasePoint();
    double sz = data.scaleFactor.z;
    if (sz == 0.0)
    {
        sz = (std::fabs(std::fabs(data.scaleFactor.x) - std::fabs(data.scaleFactor.y)) <= 1.0e-12 &&
              std::fabs(data.scaleFactor.x) > 0.0)
            ? std::fabs(data.scaleFactor.x)
            : 1.0;
    }
    const GeMatrix3d baseXf = GeMatrix3d::translation(-basePoint.asVector());
    const GeMatrix3d scaleXf = GeMatrix3d::scaling(data.scaleFactor.x, data.scaleFactor.y, sz);
    const GeMatrix3d placeXf = GeMatrix3d::translation(data.insertionPoint.asVector()) *
                               GeMatrix3d::rotationZ(data.angle);

    for (auto e : blk->getEntityTable())
    {
        for (int c = 0; c < data.cols; ++c)
        {
            for (int r = 0; r < data.rows; ++r)
            {
                if (e->getTypeId() == DmAttributeDefinition::getClassTypeId())
                {
                    continue;
                }
                // e 属于块定义实体表，不能在刷新外层块参照时原地 update()（会在活动事务外递增修订号并触发写屏障）；
                // 下方对克隆出的嵌套块参照 ne 已经无条件调用 ne->update()。
                DmEntity* ne = nullptr;
                constexpr double ARC_TO_ELLIPSE_EPSILON = 1.0e-6;
                if (std::fabs(std::fabs(data.scaleFactor.x) - std::fabs(data.scaleFactor.y)) > ARC_TO_ELLIPSE_EPSILON)
                {
                    if (e->getTypeId() == DmArc::getClassTypeId())
                    {
                        DmArc* a = static_cast<DmArc*>(e);
                        const GePoint3d c = a->getCenter().value_or(GePoint3d::kOrigin);
                        ne = new DmEllipse(nullptr, {c, GeVector3d(a->getRadius(), 0.0, 0.0), GeVector3d::kZAxis, 1, false, a->getStartAngleNormal(), a->getEndAngleNormal()});
                        if (DmDocument* doc = getDocument())
                        {
                            ne->setDocument(doc);
                        }
                        ne->setLayer(e->getLayer());
                        ne->setPen(e->getPen(false));
                    }
                    else if (e->getTypeId() == DmCircle::getClassTypeId())
                    {
                        DmCircle* a = static_cast<DmCircle*>(e);
                        const GePoint3d c = a->getCenter().value_or(GePoint3d::kOrigin);
                        ne = new DmEllipse(nullptr, {c, GeVector3d(a->getRadius(), 0.0, 0.0), GeVector3d::kZAxis, 1, true, 0., 2. * M_PI});
                        if (DmDocument* doc = getDocument())
                        {
                            ne->setDocument(doc);
                        }
                        ne->setLayer(e->getLayer());
                        ne->setPen(e->getPen(false));
                    }
                    else
                    {
                        ne = e->clone();
                    }
                }
                else
                {
                    ne = e->clone();
                }

                // 先解析 ByBlock 画笔与空图层，使嵌套块参照在单次变换展开时直接取得解析后的属性
                DmPen tmpPen = ne->getPen(false);
                if (!tmpPen.isValid())
                {
                    tmpPen = ownerPen;
                }
                else
                {
                    if (tmpPen.getColor().isByBlock())
                    {
                        tmpPen.setColor(ownerPen.getColor());
                    }
                    if (tmpPen.getWidth() == DM::WidthByBlock)
                    {
                        tmpPen.setWidth(ownerPen.getWidth());
                    }
                    if (DmLineTypeTable::isByBlock(tmpPen.lineTypeId()))
                    {
                        tmpPen.setLineTypeId(ownerPen.lineTypeId());
                    }
                }
                ne->setPen(tmpPen);
                if (ne->layerId().isNull())
                {
                    ne->setLayerId(m_layerId);
                }
                ne->setVisible(isVisibleSelf());

                const GeMatrix3d cellXf = GeMatrix3d::translation(
                    GeVector3d(data.spacing.x * c, data.spacing.y * r, 0.0));
                const GeMatrix3d xform = placeXf * cellXf * scaleXf * baseXf;
                (void)ne->transformBy(xform);

                if (data.updateMode != DM::PreviewUpdate || ne->getTypeId() == DmBlockReference::getClassTypeId())
                {
                    ne->update();
                }
                m_subEntities.append(ne);
            }
        }
    }
    calculateBorders();
}

QString DmBlockReference::getName() const
{
    if (DmBlock* blk = m_blockId.get())
    {
        return blk->getName();
    }
    return data.name;
}

void DmBlockReference::setName(const QString& newName)
{
    data.name = newName;
    DmBlockTable* table = data.blockSource
        ? data.blockSource
        : (getDocument() ? getDocument()->getBlockTable() : nullptr);
    if (table)
    {
        DmBlock* found = table->find(newName);
        m_blockId = found ? DmTypedId<DmBlock>(found->getId()) : DmTypedId<DmBlock>{};
    }
    else
    {
        m_blockId = DmTypedId<DmBlock>{};
    }
    update();
}

GePoint3d DmBlockReference::getInsertionPoint() const
{
    return data.insertionPoint;
}

void DmBlockReference::setInsertionPoint(const GePoint3d& i)
{
    data.insertionPoint = i;
}

GeVector3d DmBlockReference::getScale() const
{
    return data.scaleFactor;
}

void DmBlockReference::setScale(const GeVector3d& s)
{
    data.scaleFactor = s;
}

double DmBlockReference::getAngle() const
{
    return data.angle;
}

void DmBlockReference::setAngle(double a)
{
    data.angle = a;
}

int DmBlockReference::getCols() const
{
    return data.cols;
}

void DmBlockReference::setCols(int c)
{
    data.cols = c;
}

int DmBlockReference::getRows() const
{
    return data.rows;
}

void DmBlockReference::setRows(int r)
{
    data.rows = r;
}

GeVector3d DmBlockReference::getSpacing() const
{
    return data.spacing;
}

void DmBlockReference::setSpacing(const GeVector3d& s)
{
    data.spacing = s;
}

QString DmBlockReference::getPath() const
{
    return data.path;
}

void DmBlockReference::setPath(const QString path)
{
    data.path = path;
}

void DmBlockReference::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    for (DmEntity* ent : m_subEntities)
    {
        if (!ent)
        {
            continue;
        }
        std::unique_ptr<DmEntity> copy(ent->clone());
        copy->resetId();
        out.push_back(std::move(copy));
    }
}

void DmBlockReference::addAttributes(const std::list<DmAttribute*>& attrs)
{
    for (auto& attr : attrs)
    {
        attr->setOwnerInsert(this);
        m_subEntities.append(attr);
    }

    forcedCalculateBorders();
}

std::list<DmAttribute*> DmBlockReference::getAttributes() const
{
    std::list<DmAttribute*> attrs;
    for (auto e : m_subEntities)
    {
        if (e->getTypeId() == DmAttribute::getClassTypeId())
        {
            attrs.emplace_back(static_cast<DmAttribute*>(e));
        }
    }
    return attrs;
}

void DmBlockReference::setBlockId(DmTypedId<DmBlock> id)
{
    m_blockId = id;
    if (DmBlock* blk = m_blockId.get())
    {
        data.name = blk->getName();
    }
}

/// @return 返回与该块参照关联的块定义指针（严格纯只读，无并发写）；
///         优先通过 m_blockId 解析；为空或失效时回退按名称在 blockSource 或所属文档块表中查找。
DmBlock* DmBlockReference::getBlockForInsert() const
{
    if (DmBlock* blk = m_blockId.get())
    {
        return blk;
    }

    DmBlockTable* blockTable = data.blockSource
        ? data.blockSource
        : (getDocument() ? getDocument()->getBlockTable() : nullptr);
    return blockTable ? blockTable->find(data.name) : nullptr;
}

void DmBlockReference::setBlock(DmBlock* blc)
{
    setBlockId(blc ? DmTypedId<DmBlock>(blc->getId()) : DmTypedId<DmBlock>{});
}

void DmBlockReference::transferReferences(DmDocumentTransfer& transfer)
{
    for (DmEntity* e : m_subEntities)
    {
        if (e->getTypeId() == DmAttribute::getClassTypeId())
        {
            e->transferTo(transfer);
        }
    }
    // 这时仍属于原来的文档，先取原块 ID（为空则按当前文档查找）
    DmTypedId<DmBlock> srcId = m_blockId;
    if (srcId.isNull())
    {
        if (DmBlock* current = getBlockForInsert())
        {
            srcId = DmTypedId<DmBlock>(current->getId());
        }
    }
    m_blockId = transfer.blockId(srcId);
    DmBlock* target = m_blockId.get();
    if (target)
    {
        data.name = target->getName();
    }
    // 目标文档没有这个块且不复制时（粘贴预览），target 仍是原来的块，从它所在的块表取
    DmDocument* blockDoc = target ? target->getDocument() : nullptr;
    data.blockSource = blockDoc ? blockDoc->getBlockTable() : nullptr;
}

QList<DmEntity*>& DmBlockReference::getEntityList()
{
    return m_subEntities;
}

const QList<DmEntity*>& DmBlockReference::getEntityList() const
{
    return m_subEntities;
}

void DmBlockReference::calculateBorders()
{
    m_bounds.reset();
    for (DmEntity* e : m_subEntities)
    {
        DmLayer* layer = e->getLayer();
        if (e->isVisible() && !(layer && layer->isFrozen()))
        {
            e->calculateBorders();
            m_bounds.merge(e->boundingBox());
        }
    }
}

void DmBlockReference::forcedCalculateBorders()
{
    m_bounds.reset();
    for (DmEntity* e : m_subEntities)
    {
        e->calculateBorders();
        m_bounds.merge(e->boundingBox());
    }
}

/// @brief 该块参照是否可见（重写自 DmEntity）
/// @return 仅当实体本身、所属块以及所在图层都可见时返回 true。
///         图层为 nullptr 时忽略图层可见性；块为 nullptr 时忽略块可见性。
bool DmBlockReference::isVisible() const
{
    DmBlock* blk = getBlockForInsert();
    if (blk)
    {
        if (blk->isFrozen())
        {
            return false;
        }
    }

    return DmEntity::isVisible();
}

GeVectorSolutions DmBlockReference::getRefPoints() const
{
    return GeVectorSolutions{ data.insertionPoint };
}

std::optional<GePoint3d> DmBlockReference::getMiddlePoint(void) const
{
    return std::nullopt;
}

std::optional<GePoint3d> DmBlockReference::getNearestRef(const GePoint3d& coord, double* dist) const
{
    return getRefPoints().getClosest(coord, dist);
}

double DmBlockReference::getDistanceToPoint(const GePoint3d& coord, DmEntity** entity, DM::ResolveLevel level) const
{
    if (entity)
    {
        *entity = const_cast<DmBlockReference*>(this);
    }
    // 计算到子实体几何图形的最近距离，使块参照能被整体选中
    double dist = DM_MAXDOUBLE;
    getNearestPointOnEntity(coord, true, &dist, nullptr);
    return dist;
}

std::optional<GePoint3d> DmBlockReference::getNearestPointOnEntity(const GePoint3d& coord, bool onEntity, double* dist, DmEntity** entity) const
{
    std::optional<GePoint3d> point;
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;

    for (auto en : m_subEntities)
    {
        if (en->isVisible())
        {
            const std::optional<GePoint3d> p = en->getNearestPointOnEntity(coord, onEntity, &curDist, entity);
            if (p && curDist < minDist)
            {
                minDist = curDist;
                point = p;
            }
            else if (!p)
            {
                // 文字(DmText/DmMText)的getNearestPointOnEntity返回空值，
                // 回退到getDistanceToPoint以正确计算到文字的距离
                curDist = en->getDistanceToPoint(coord);
                if (curDist < minDist)
                {
                    minDist = curDist;
                    point = coord;
                }
            }
        }
    }
    if (dist)
    {
        *dist = minDist;
    }

    return point;
}

std::optional<GePoint3d> DmBlockReference::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> closestPoint;

    for (auto en : m_subEntities)
    {
        if (en->isVisible())
        {
            const std::optional<GePoint3d> point = en->getNearestEndpoint(coord, &curDist);
            if (point && curDist < minDist)
            {
                closestPoint = point;
                minDist = curDist;
            }
        }
    }
    if (dist)
    {
        *dist = minDist;
    }

    return closestPoint;
}

std::optional<GePoint3d> DmBlockReference::getNearestCenter(const GePoint3d& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> closestPoint;

    for (auto en : m_subEntities)
    {
        if (en->isVisible())
        {
            const std::optional<GePoint3d> point = en->getNearestCenter(coord, &curDist);
            if (point && curDist < minDist)
            {
                closestPoint = point;
                minDist = curDist;
            }
        }
    }
    if (dist)
    {
        *dist = minDist;
    }

    return closestPoint;
}

std::optional<GePoint3d> DmBlockReference::getNearestMiddle(const GePoint3d& coord, double* dist, int middlePoints) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> closestPoint;

    for (auto en : m_subEntities)
    {
        if (en->isVisible())
        {
            const std::optional<GePoint3d> point = en->getNearestMiddle(coord, &curDist, middlePoints);
            if (point && curDist < minDist)
            {
                closestPoint = point;
                minDist = curDist;
            }
        }
    }
    if (dist)
    {
        *dist = minDist;
    }

    return closestPoint;
}

void DmBlockReference::setNormal(const GeVector3d& n) noexcept
{
    data.normal = (std::isfinite(n.x) && std::isfinite(n.y) && std::isfinite(n.z)
                   && n.lengthSq() > GeTol::defaultTol().equalVectorSq())
        ? n.normalized()
        : GeVector3d::kZAxis;
}

bool DmBlockReference::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }

    const GeVector3d oldNormal = (data.normal.lengthSq() > GeTol::defaultTol().equalVectorSq())
        ? data.normal.normalized()
        : GeVector3d::kZAxis;
    GeVector3d ocsX;
    GeVector3d ocsY;
    GeVector3d ocsZ;
    GeVector3d::arbitraryAxisBasis(oldNormal, ocsX, ocsY, ocsZ);

    const double cosA = std::cos(data.angle);
    const double sinA = std::sin(data.angle);
    const GeVector3d u0 = ocsX * cosA + ocsY * sinA;
    const GeVector3d v0 = ocsX * (-sinA) + ocsY * cosA;
    const GeVector3d eX = u0 * data.scaleFactor.x;
    const GeVector3d eY = v0 * data.scaleFactor.y;
    const GeVector3d stepX = u0 * data.spacing.x;
    const GeVector3d stepY = v0 * data.spacing.y;

    GeVector3d newNormal = xform.transformNormal(oldNormal);
    if (newNormal.lengthSq() <= GeTol::defaultTol().equalVectorSq())
    {
        return false;
    }
    newNormal.normalize();

    const GeVector3d newEX = xform.transformVector(eX);
    const GeVector3d newEY = xform.transformVector(eY);
    const double lenX = newEX.length();
    const double lenY = newEY.length();
    if (lenX <= GeTol::defaultTol().equalVector || lenY <= GeTol::defaultTol().equalVector)
    {
        return false;
    }
    // 拒绝错切变换（局部 X、Y 轴必须保持正交）
    if (std::fabs(newEX.dot(newEY)) > 1.0e-6 * lenX * lenY)
    {
        return false;
    }

    const bool flipped = newEX.cross(newEY).dot(newNormal) < 0.0;
    const GeVector3d newU = flipped ? (-newEX / lenX) : (newEX / lenX);
    const GeVector3d newV = newEY / lenY;
    const double newScaleX = flipped ? -lenX : lenX;
    const double newScaleY = lenY;

    GeVector3d newOcsX;
    GeVector3d newOcsY;
    GeVector3d newOcsZ;
    GeVector3d::arbitraryAxisBasis(newNormal, newOcsX, newOcsY, newOcsZ);
    const double newAngle = geNormalizeAngle(std::atan2(newU.dot(newOcsY), newU.dot(newOcsX)));

    const GePoint3d oldIns = data.insertionPoint;
    const GePoint3d newIns = xform.transformPoint(oldIns);
    const GeVector3d newStepX = xform.transformVector(stepX);
    const GeVector3d newStepY = xform.transformVector(stepY);

    data.insertionPoint = newIns;
    data.angle = newAngle;
    data.scaleFactor.x = newScaleX;
    data.scaleFactor.y = newScaleY;
    data.spacing.x = newStepX.dot(newU);
    data.spacing.y = newStepY.dot(newV);
    data.normal = newNormal;
    data.elevation = newIns.asVector().dot(newNormal);

    auto attrs = getAttributes();
    for (auto attr : attrs)
    {
        (void)attr->transformBy(xform);
    }
    update();
    return true;
}

void DmBlockReference::moveRef(const GePoint3d& /*ref*/, const GeVector3d& offset)
{
    // 对块参照来说，移动锚点等于整体移动
    move(offset);
}

void DmBlockReference::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);

    DmTypedId<DmBlock> blkId = m_blockId;
    if (blkId.isNull())
    {
        if (DmBlock* blk = getBlockForInsert())
        {
            blkId = DmTypedId<DmBlock>(blk->getId());
        }
    }
    filer.writeHardPointerId(blkId);
    filer.writeQString(data.name);
    filer.writePoint3d(data.insertionPoint);
    filer.writeVector3d(data.scaleFactor);
    filer.writeDouble(data.angle);
    filer.writeInt32(data.cols);
    filer.writeInt32(data.rows);
    filer.writeVector3d(data.spacing);
    filer.writeQString(data.path);
    filer.writeVector3d(data.normal);
    filer.writeDouble(data.elevation);

    const std::list<DmAttribute*> attrs = getAttributes();
    filer.writeUInt32(static_cast<std::uint32_t>(attrs.size()));
    for (DmAttribute* att : attrs)
    {
        att->filerOut(filer);
    }
}

void DmBlockReference::filerIn(IDmFiler& filer)
{
    DmEntity::filerIn(filer);

    m_blockId = filer.readHardPointerTypedId<DmBlock>();
    data.name = filer.readQString();
    data.insertionPoint = filer.readPoint3d();
    data.scaleFactor = filer.readVector3d();
    data.angle = filer.readDouble();
    data.cols = filer.readInt32();
    data.rows = filer.readInt32();
    data.spacing = filer.readVector3d();
    data.path = filer.readQString();
    data.normal = filer.readVector3d();
    if (data.normal.lengthSq() < 1.0e-24)
    {
        data.normal = GeVector3d::kZAxis;
    }
    else
    {
        data.normal = data.normal.normalized();
    }
    data.elevation = filer.readDouble();
    data.blockSource = getDocument() ? getDocument()->getBlockTable() : nullptr;

    const auto existingAttrs = getAttributes();
    for (DmAttribute* attr : existingAttrs)
    {
        m_subEntities.removeOne(attr);
        delete attr;
    }

    const std::uint32_t attrCount = filer.readUInt32();
    std::list<DmAttribute*> attrs;
    DmDocument* doc = filer.document() ? filer.document() : getDocument();
    for (std::uint32_t i = 0; i < attrCount; ++i)
    {
        auto* att = new DmAttribute();
        if (doc)
        {
            att->setDocument(doc);
        }
        att->setOwnerInsert(this);
        att->filerIn(filer);
        attrs.emplace_back(att);
    }
    addAttributes(attrs);

    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmBlockReference::postLoadFinalize()
{
    if (DmDocument* doc = getDocument())
    {
        data.blockSource = doc->getBlockTable();
    }
    for (DmAttribute* attr : getAttributes())
    {
        if (attr)
        {
            attr->postLoadFinalize();
        }
    }
    if (getDocument())
    {
        update();
    }
    else
    {
        forcedCalculateBorders();
    }
}

void DmBlockReference::setAttributes(IGiSubEntityTraits& traits) const
{
    DmEntity::setAttributes(traits);
    // AutoCAD 里块参照自身的线型比例对块里的内容不起作用：显式线型、随块线型的实体都只按各自的线型比例画，
    // 属性也一样。块参照自己不画别的图元，所以这里恢复初值 1，GS 就不会把它乘进块的内容
    traits.setLineTypeScale(1.0);
}

void DmBlockReference::worldDraw(IGiWorldDraw& wd) const
{
    DmBlock* blk = getBlockForInsert();
    constexpr double MIN_SCALE_EPSILON = 1.0e-6;
    if (blk && std::abs(data.scaleFactor.x) >= MIN_SCALE_EPSILON && std::abs(data.scaleFactor.y) >= MIN_SCALE_EPSILON)
    {
        // 块里 ByBlock 的属性取块参照自己的属性；无效画笔表示三项都取外层（GiByBlockTraits 的初值即全随块，线型为空）
        GiByBlockTraits byBlock;
        if (pen.isValid())
        {
            byBlock.color = pen.getColor();
            byBlock.lineWeight = pen.getWidth();
            byBlock.lineTypeId = pen.lineTypeId();
        }
        // 块坐标 p 到世界：插入点 + 旋转(缩放(p - 基点) + 阵列偏移)，与原先生成子实体时的顺序相同
        const GiTransform placement = GiTransform::translation(data.insertionPoint.asVector()) * GiTransform::rotation(data.angle);
        const GiTransform local = GiTransform::scaling(data.scaleFactor) * GiTransform::translation(-blk->getBasePoint().asVector());
        for (int c = 0; c < data.cols; ++c)
        {
            for (int r = 0; r < data.rows; ++r)
            {
                const GiTransform cell = GiTransform::translation(GeVector3d(data.spacing.x * c, data.spacing.y * r, 0.0));
                wd.geometry().drawShared(*blk, placement * cell * local, byBlock);
            }
        }
    }
    // 属性由块参照自己持有，按各自的属性画
    for (const DmEntity* e : m_subEntities)
    {
        if (e->getTypeId() == DmAttribute::getClassTypeId())
        {
            wd.geometry().draw(*e);
        }
    }
}
