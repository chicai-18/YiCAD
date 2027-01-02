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

#include <iostream>
#include <cmath>

#include "DmArc.h"
#include "DmCircle.h"
#include "DmEllipse.h"
#include "DmBlock.h"
#include "DmEntityContainer.h"
#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmLayer.h"
#include "Math2d.h"
#include "Debug.h"
#include "DmSettings.h"
#include "DmMemento.h"
#include "GeInterop.h"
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
        if (e && e->getEntityType() == DM::EntityAttribute)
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
        if (e && e->getEntityType() == DM::EntityAttribute)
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
        attr->setParent(this);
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

DmBlockReferenceData::DmBlockReferenceData(const QString& _name, DmVector _insertionPoint, DmVector _scaleFactor, double _angle,
    int _cols, int _rows, DmVector _spacing, DmBlockTable* _blockSource, DM::UpdateMode _updateMode, QString _path)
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
DmBlockReference::DmBlockReference(DmEntity* parent, const DmBlockReferenceData& d)
    : DmEntity(parent)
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
        ce->setParent(i);
        i->m_subEntities.append(ce);
    }
    return i;
}

DM::EntityType DmBlockReference::getEntityType() const
{
    return DM::EntityBlockReference;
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
    if (updateEnabled == false)
    {
        return;
    }

    // 把属性留下，其余踢掉
    std::list<DmEntity*> otherEnts;
    for (auto e : m_subEntities)
    {
        if (e->getEntityType() != DM::EntityAttribute)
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

    DmPen tmpPen;

    for (auto e : blk->getEntityTable())
    {
        for (int c = 0; c < data.cols; ++c)
        {
            for (int r = 0; r < data.rows; ++r)
            {
                if (e->getEntityType() == DM::EntityAttributeDefinition)
                {
                    continue;
                }
                // e 属于块定义实体表，不能在刷新外层块参照时原地 update()（会在活动事务外递增修订号并触发写屏障）；
                // 下方对克隆出的嵌套块参照 ne 已经无条件调用 ne->update()。
                DmEntity* ne = nullptr;
                // todo : 此处代码会导致椭圆绘制反向,后面确实不需要可以删掉
                constexpr double ARC_TO_ELLIPSE_EPSILON = 1.0e-6;
                if (std::fabs(std::fabs(data.scaleFactor.x) - std::fabs(data.scaleFactor.y)) > ARC_TO_ELLIPSE_EPSILON)
                {
                    if (e->getEntityType() == DM::EntityArc)
                    {
                        DmArc* a = static_cast<DmArc*>(e);
                        ne = new DmEllipse(this, {a->getCenter(), {a->getRadius(), 0.}, DmVector(0.0, 0.0, 1.0), 1, false, a->getStartAngleNormal(), a->getEndAngleNormal()});
                        ne->setLayer(e->getLayer());
                        ne->setPen(e->getPen(false));
                    }
                    else if (e->getEntityType() == DM::EntityCircle)
                    {
                        DmCircle* a = static_cast<DmCircle*>(e);
                        ne = new DmEllipse(this,{ a->getCenter(), {a->getRadius(), 0.}, DmVector(0.0,0.0,1.0), 1,true, 0., 2. * M_PI});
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
                ne->setUpdateEnabled(false);
                DmLayer* l = ne->getLayer(); // 特殊字体字符块可能没有图层
//              if (l && ne->getLayer()->getName() == "0")
//              {
//                  ne->setLayer(this->getLayer());
//              }
                ne->setParent(this);
                ne->setVisible(isVisibleSelf());
                if (fabs(data.scaleFactor.x) > MIN_SCALE_EPSILON && fabs(data.scaleFactor.y) > MIN_SCALE_EPSILON)
                {
                    ne->move(data.insertionPoint + DmVector(data.spacing.x / data.scaleFactor.x * c, data.spacing.y / data.scaleFactor.y * r));
                }
                else
                {
                    ne->move(data.insertionPoint);
                }
                const DmVector basePoint = blk->getBasePoint();
                if (basePoint.x != 0.0 || basePoint.y != 0.0)
                {
                    ne->move(basePoint * -1);
                }
                if (data.scaleFactor.x != 1.0 || data.scaleFactor.y != 1.0)
                {
                    ne->scale(data.insertionPoint, data.scaleFactor);
                }
                if (std::abs(data.angle) > DM_TOLERANCE)
                {
                    ne->rotateAngle(data.insertionPoint, data.angle);
                }
                tmpPen = ne->getPen(false);

                // setColor已删除。genPen时根据规则会获取自身或者父辈(祖辈)画笔颜色
                // 子实体画笔不应该根据父类去设置,应在绘制时根据规则拿取正确画笔

                // todo ：不应在此处修改线宽及线型
                // 处理来自块的线宽（独立存储）
                if (tmpPen.getWidth() == DM::WidthByBlock)
                {
                    tmpPen.setWidth(getPen().getWidth());
                }

                // 处理来自块的线型（独立存储）
                if (DmLineTypeTable::isByBlock(tmpPen.lineTypeId()))
                {
                    tmpPen.setLineTypeId(getPen().lineTypeId());
                }
                ne->setPen(tmpPen);

                ne->setUpdateEnabled(true);

                if (data.updateMode != DM::PreviewUpdate || ne->getEntityType() == DM::EntityBlockReference)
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

DmVector DmBlockReference::getInsertionPoint() const
{
    return data.insertionPoint;
}

void DmBlockReference::setInsertionPoint(const DmVector& i)
{
    data.insertionPoint = i;
}

DmVector DmBlockReference::getScale() const
{
    return data.scaleFactor;
}

void DmBlockReference::setScale(const DmVector& s)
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

DmVector DmBlockReference::getSpacing() const
{
    return data.spacing;
}

void DmBlockReference::setSpacing(const DmVector& s)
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

void DmBlockReference::getEntities(std::list<DmEntity*> ents, std::list<DmEntity*>& refEnts, std::list<DmEntity*>& specialEntities)
{
    for (auto subEnts : ents)
    {
        if (subEnts->getEntityType() == DM::EntityBlockReference)
        {
            auto listEnts = static_cast<DmBlockReference*>(subEnts)->getEntityList();
            auto sents = std::list<DmEntity*>(listEnts.begin(), listEnts.end());
            getEntities(sents, refEnts, specialEntities);
        }
        else if (subEnts->getEntityType() == DM::EntityHatch)
        {
            specialEntities.emplace_back(subEnts);
        }
        else if (subEnts->getEntityType() == DM::EntityText || subEnts->getEntityType() == DM::EntityMText)
        {
            specialEntities.emplace_back(subEnts);
        }
        else if (subEnts->getEntityType() == DM::EntitySolid)
        {
            specialEntities.emplace_back(subEnts);
        }
        else if (subEnts->getEntityType() == DM::EntityDimAligned || subEnts->getEntityType() == DM::EntityDimAngular ||
            subEnts->getEntityType() == DM::EntityDimDiametric || subEnts->getEntityType() == DM::EntityDimLeader ||
            subEnts->getEntityType() == DM::EntityDimLinear || subEnts->getEntityType() == DM::EntityDimRadial)
        {
            auto dimEnts = ((DmEntityContainer*)subEnts)->getEntityList();
            for (auto subEnt : dimEnts)
            {
                if (subEnt->getEntityType() == DM::EntityContainer)
                {
                    auto textEnts = ((DmEntityContainer*)subEnt)->getEntityList();
                    for (auto text : textEnts)
                    {
                        if (text->getEntityType() == DM::EntityMText || text->getEntityType() == DM::EntityText)
                        {
                            specialEntities.emplace_back(text);
                        }
                    }
                    continue;
                }
                else if (subEnt->getEntityType() == DM::EntityBlockReference)
                {
                    auto solidEnts = static_cast<DmBlockReference*>(subEnt)->getEntityList();
                    for (auto solid : solidEnts)
                    {
                        if (solid->getEntityType() == DM::EntitySolid)
                        {
                            specialEntities.emplace_back(solid);
                        }
                    }
                    continue;
                }

                // 绘制标注里除特殊实体以外的实体
                refEnts.emplace_back(subEnt);
            }
        }
        else
        {
            refEnts.emplace_back(subEnts);
        }
    }
}

std::list<DmEntity*> DmBlockReference::getSubEntities() const
{
    std::list<DmEntity*> subEnts = std::list<DmEntity*>();

    for (auto ent : m_subEntities)
    {
        auto entSub = ent->getSubEntities();
        if (entSub.size() > 0)
        {
            subEnts.splice(subEnts.end(), entSub);
        }
        else
        {
            subEnts.emplace_back(std::move(ent));
        }
    }
    return subEnts;
}

void DmBlockReference::addAttributes(const std::list<DmAttribute*>& attrs)
{
    for (auto& attr : attrs)
    {
        attr->setParent(this);
        m_subEntities.append(attr);
    }

    forcedCalculateBorders();
}

std::list<DmAttribute*> DmBlockReference::getAttributes() const
{
    std::list<DmAttribute*> attrs;
    for (auto e : m_subEntities)
    {
        if (e->getEntityType() == DM::EntityAttribute)
        {
            attrs.emplace_back(static_cast<DmAttribute*>(e));
        }
    }
    return attrs;
}

void DmBlockReference::setParent(DmEntityContainer* parent)
{
    DmEntity::setParent(parent);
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
        if (e->getEntityType() == DM::EntityAttribute)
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
        if (e->isContainer())
        {
            static_cast<DmEntityContainer*>(e)->forcedCalculateBorders();
        }
        else
        {
            e->calculateBorders();
        }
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

DmVectorSolutions DmBlockReference::getRefPoints() const
{
    return DmVectorSolutions{ data.insertionPoint };
}

DmVector DmBlockReference::getMiddlePoint(void) const
{
    return DmVector(false);
}

DmVector DmBlockReference::getNearestRef(const DmVector& coord, double* dist) const
{
    return getRefPoints().getClosest(coord, dist);
}

double DmBlockReference::getDistanceToPoint(const DmVector& coord, DmEntity** entity, DM::ResolveLevel level) const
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

DmVector DmBlockReference::getNearestPointOnEntity(const DmVector& coord, bool onEntity, double* dist, DmEntity** entity) const
{
    DmVector point(false);
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;

    for (auto en : m_subEntities)
    {
        if (en->isVisible())
        {
            point = en->getNearestPointOnEntity(coord, onEntity, &curDist, entity);
            if (point.valid && curDist < minDist)
            {
                minDist = curDist;
            }
            else if (!point.valid)
            {
                // 文字(DmText/DmMText)的getNearestPointOnEntity返回无效点，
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

DmVector DmBlockReference::getNearestEndpoint(const DmVector& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;
    DmVector closestPoint(false);
    DmVector point;

    for (auto en : m_subEntities)
    {
        if (en->isVisible())
        {
            point = en->getNearestEndpoint(coord, &curDist);
            if (point.valid && curDist < minDist)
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

DmVector DmBlockReference::getNearestCenter(const DmVector& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;
    DmVector closestPoint(false);
    DmVector point;

    for (auto en : m_subEntities)
    {
        if (en->isVisible())
        {
            point = en->getNearestCenter(coord, &curDist);
            if (point.valid && curDist < minDist)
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

DmVector DmBlockReference::getNearestMiddle(const DmVector& coord, double* dist, int middlePoints) const
{
    double minDist = DM_MAXDOUBLE;
    double curDist = DM_MAXDOUBLE;
    DmVector closestPoint(false);
    DmVector point;

    for (auto en : m_subEntities)
    {
        if (en->isVisible())
        {
            point = en->getNearestMiddle(coord, &curDist, middlePoints);
            if (point.valid && curDist < minDist)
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

    const GePoint3d oldIns = toGePoint3d(data.insertionPoint);
    const GePoint3d newIns = xform.transformPoint(oldIns);
    const GeVector3d newStepX = xform.transformVector(stepX);
    const GeVector3d newStepY = xform.transformVector(stepY);

    data.insertionPoint = toDmVector(newIns);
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

void DmBlockReference::moveRef(const DmVector& ref, const DmVector& offset)
{
    // 对块参照来说，移动锚点等于整体移动
    move(offset);
}

void DmBlockReference::saveStream(OutputStream& wrt) const
{
    DmEntity::saveStream(wrt);

    auto name = data.name.toStdString();
    auto insertionPoint = data.insertionPoint;
    auto scaleFactor = data.scaleFactor;
    DmVector sp = data.spacing;
    double angle = data.angle;

    // 属性
    std::list<DmAttribute*> attrs = getAttributes();

    wrt << name << (double)insertionPoint.x << (double)insertionPoint.y << (double)scaleFactor.x << (double)scaleFactor.y << (double)sp.x << (double)sp.y << (double)angle << (uint32_t)attrs.size();

    for (auto& att : attrs)
    {
        auto text_noConst = att->getData();

        DmVector position = text_noConst.getPosition();
        double height = text_noConst.getTextHeight();
        double angle = text_noConst.getAngle() * 180 / M_PI;
        DmTextStyle* ts = text_noConst.getTextStyle();
        std::string style = ts ? ts->getName().toStdString() : std::string();
        int textHorzMode = (int)text_noConst.getTextHorzMode();
        int textVertMode = (int)text_noConst.getTextVertMode();
        bool isMirrorInX = text_noConst.getUpsideDown();
        bool isMirrorInY = text_noConst.getReverseDirection();
        double widthFactor = text_noConst.getWidthFactor();
        double oblique = text_noConst.getSlashAngle();
        DmVector alignment = text_noConst.getAlignment();
        std::string textString = text_noConst.getTextString().toStdString();
        std::string tag = att->getTag().toStdString();
        DmLayer* attLayer = att->getLayer();
        std::string layerName = attLayer ? attLayer->getName().toStdString() : std::string();

        wrt << (double)position.x << (double)position.y << (double)height << (double)angle << style << (int)textHorzMode << (int)textVertMode << (bool)isMirrorInX << (bool)isMirrorInY << (double)widthFactor << (double)oblique << (double)alignment.x << (double)alignment.y << textString << tag << layerName;
    }
}

void DmBlockReference::restoreStream(InputStream& reader, const std::vector<PAIR>& revs)
{
    DmEntity::restoreStream(reader, revs);

    int fileRev = getRevisionId("DmBlockReference", revs);
    if (revId > fileRev)
    {
        // 老文件格式
        restoreStreamWithRev(reader, fileRev);
    }
    else
    {
        std::string name;
        DmVector insertionPoint(true), scaleFactor(true), sp(true);
        double angle = 0.0;
        uint32_t attrCount = 0;

        reader >> (std::string&)name >> (double&)insertionPoint.x >> (double&)insertionPoint.y >> (double&)scaleFactor.x >> (double&)scaleFactor.y >> (double&)sp.x >> (double&)sp.y >> (double&)angle >> (uint32_t&)attrCount;

        auto blockReference = getDocument()->getBlockTable()->find(QString::fromStdString(name));
        data.blockSource = getDocument()->getBlockTable();
        setParent(nullptr);
        setRows(1);
        setCols(1);
        setName(QString::fromStdString(name));
        if (blockReference)
        {
            setBlock(blockReference);
        }
        setInsertionPoint(insertionPoint);
        setScale(scaleFactor);
        setSpacing(sp);
        setAngle(angle);

        auto existingAttrs = getAttributes();
        for (auto attr : existingAttrs)
        {
            m_subEntities.removeOne(attr);
            delete attr;
        }

        auto attrs = std::list<DmAttribute*>();
        for (uint32_t i = 0; i < attrCount; i++)
        {
            DmVector position(true);
            double height = 0.0;
            double angle = 0.0;
            std::string style;
            int textHorzMode = 0;
            int textVertMode = 0;
            bool isMirrorInX = false;
            bool isMirrorInY = false;
            double widthFactor = 0.0;
            double oblique = 0.0;
            DmVector alignment(true);
            std::string textString;
            std::string tag;
            std::string layerName;

            reader >> (double&)position.x >> (double&)position.y >> (double&)height >> (double&)angle >> (std::string&)style >> (int&)textHorzMode >> (int&)textVertMode >> (bool&)isMirrorInX >> (bool&)isMirrorInY >> (double&)widthFactor >> (double&)oblique >> (double&)alignment.x >> (double&)alignment.y >> (std::string&)textString >> (std::string&)tag >> (std::string&)layerName;

            AttributeData attData = AttributeData(QString::fromStdString(tag));
            TextData textData;
            textData.setPosition(position);
            textData.setTextHeight(height);
            textData.setAngle(angle);
            QString sty = QString::fromStdString(style);
            DmTextStyleTable* textStyleTable = getDocument()->getTextStyleTable();
            QString textStr = QString::fromStdString(textString);
            // 使用当前图纸的默认文字样式
            if (sty.isEmpty())
            {
                sty = DEFAULT_TEXTSTYLE_NAME;
            }
            DmTextStyle* pStyle = textStyleTable->find(sty);
            textData.setTextStyle(pStyle);
            textData.setTextHorzMode((ETextHorzMode)textHorzMode);
            textData.setTextVertMode((ETextVertMode)textVertMode);
            textData.setUpsideDown(isMirrorInX);
            textData.setReverseDirection(isMirrorInY);
            textData.setWidthFactor(widthFactor);
            textData.setSlashAngle(oblique);
            textData.setAlignment(alignment);
            textData.setTextString(QString::fromStdString(textString));
            textData.setUpdateMode(EUpdateMode::NoUpdate);

            DmAttribute* att = new DmAttribute(nullptr, textData, attData);
            att->setParent(this);

            auto qStrLyaerName = QString::fromStdString(layerName);
            auto attLayer = getDocument()->getLayerTable()->find(qStrLyaerName);
            att->setLayer(attLayer);
            att->update();
            attrs.emplace_back(att);
        }
        addAttributes(attrs);
        update();
    }
}

void DmBlockReference::restoreStreamWithRev(InputStream& rdr, int rev)
{
    if (rev == 0)
    {
    }
    else // 发生较大版本变更，例如 DmBlockReference 的父类发生变化
    {
        // 第一步：逐项读取旧版本数据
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
        const GiTransform placement = GiTransform::translation(data.insertionPoint) * GiTransform::rotation(data.angle);
        const GiTransform local = GiTransform::scaling(data.scaleFactor) * GiTransform::translation(blk->getBasePoint() * -1.0);
        for (int c = 0; c < data.cols; ++c)
        {
            for (int r = 0; r < data.rows; ++r)
            {
                const GiTransform cell = GiTransform::translation(DmVector(data.spacing.x * c, data.spacing.y * r));
                wd.geometry().drawShared(*blk, placement * cell * local, byBlock);
            }
        }
    }
    // 属性由块参照自己持有，按各自的属性画
    for (const DmEntity* e : m_subEntities)
    {
        if (e->getEntityType() == DM::EntityAttribute)
        {
            wd.geometry().draw(*e);
        }
    }
}
