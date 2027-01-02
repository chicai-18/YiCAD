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


/// @file DmEntity.cpp
/// @brief 实体基类实现

#include "DmEntity.h"

#include <QPolygon>
#include <QString>
#include <cassert>
#include <cmath>
#include <iostream>
#include <utility>
#include "DmBlock.h"
#include "DmCircle.h"
#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmBlockReference.h"
#include "DmLayer.h"
#include "DmLine.h"
#include "DmLineTypeTable.h"
#include "DmMemento.h"
#include "DmVector.h"
#include "GeInterop.h"
#include "IGiSubEntityTraits.h"
#include "Information.h"
#include "Quadratic.h"

TYPESYSTEM_SOURCE_ABSTRACT(DmEntity, DmObject, 0)

namespace
{
struct DmEntityBaseMemento final : IDmMemento
{
    DmEntityBaseState base;

    explicit DmEntityBaseMemento(DmEntityBaseState b)
        : base(std::move(b))
    {
    }
};
}  // namespace

DmEntityBaseState DmEntity::captureEntityBase() const
{
    DmEntityBaseState state;
    state.objectBase = captureObjectBase();
    state.visible = m_visible;
    state.processed = m_processed;
    state.layerId = m_layerId;
    state.pen = pen;
    state.lineTypeScale = m_lineTypeScale;
    return state;
}

void DmEntity::swapEntityBase(DmEntityBaseState& state)
{
    swapObjectBase(state.objectBase);
    std::swap(m_visible, state.visible);
    std::swap(m_processed, state.processed);
    std::swap(m_layerId, state.layerId);
    std::swap(pen, state.pen);
    std::swap(m_lineTypeScale, state.lineTypeScale);
}

std::unique_ptr<IDmMemento> DmEntity::captureMemento() const
{
    return std::make_unique<DmEntityBaseMemento>(captureEntityBase());
}

void DmEntity::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmEntityBaseMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapEntityBase(m->base);
    bumpRevision();
}

DmEntity::DmEntity(DmEntity* parent)
{
    this->parent = parent;
    init();
}

void DmEntity::setAttributes(IGiSubEntityTraits& traits) const
{
    if (!pen.isValid())
    {
        traits.setColor(DmColor::byBlock());
        traits.setLineWeight(DM::WidthByBlock);
        traits.setLineType(DmTypedId<DmLineType>{});  // GI 里线型为空即随块
    }
    else
    {
        traits.setColor(pen.getColor());
        traits.setLineWeight(pen.getWidth());
        traits.setLineType(pen.lineTypeId());
    }
    traits.setLayer(m_layerId);
    if (m_lineTypeScale != 1.0)
    {
        traits.setLineTypeScale(m_lineTypeScale);
    }
}

void DmEntity::init()
{
    resetBorders();

    m_visible = true;
    m_processed = false;
    updateEnabled = true;
}

DM::EntityType DmEntity::getEntityType() const
{
    return DM::EntityUnknown;
}

double DmEntity::getLength() const
{
    return -1.0;
}

DmEntity* DmEntity::getParent() const
{
    return parent;
}

void DmEntity::setParent(DmEntity* p)
{
    parent = p;
}

// Resets the borders of this element.
void DmEntity::resetBorders()
{
    m_bounds.reset();
}

void DmEntity::moveBorders(const DmVector& offset)
{
    if (m_bounds.isEmpty() || !offset.valid)
    {
        return;
    }
    m_bounds.transformBy(GeMatrix3d::translation(toGeVector3d(offset)));
}

void DmEntity::scaleBorders(const DmVector& center, const DmVector& factor)
{
    if (m_bounds.isEmpty() || !center.valid || !factor.valid)
    {
        return;
    }
    double sz = factor.z;
    if (sz == 0.0)
    {
        sz = (std::fabs(std::fabs(factor.x) - std::fabs(factor.y)) <= 1.0e-12 && std::fabs(factor.x) > 0.0)
            ? std::fabs(factor.x)
            : 1.0;
    }
    m_bounds.transformBy(GeMatrix3d::scaling(factor.x, factor.y, sz, toGePoint3d(center)));
}

/// @param on True to set, false to reset.
void DmEntity::setProcessed(bool on)
{
    m_processed = on;
}

/// @return True if the processed flag is set.
bool DmEntity::isProcessed() const
{
    return m_processed;
}

void DmEntity::update()
{
    bumpRevision();
}

void DmEntity::setUpdateEnabled(bool on)
{
    updateEnabled = on;
}

DmVector DmEntity::getMin() const
{
    if (m_bounds.isEmpty())
    {
        return DmVector(DM_MAXDOUBLE, DM_MAXDOUBLE, DM_MAXDOUBLE);
    }
    return toDmVector(m_bounds.minPoint());
}

DmVector DmEntity::getMax() const
{
    if (m_bounds.isEmpty())
    {
        return DmVector(DM_MINDOUBLE, DM_MINDOUBLE, DM_MINDOUBLE);
    }
    return toDmVector(m_bounds.maxPoint());
}

/// @return True if the entity is in the given range.
bool DmEntity::isInWindow(DmVector v1, DmVector v2) const
{
    if (m_bounds.isEmpty())
    {
        return false;
    }
    const double right = std::max(v1.x, v2.x);
    const double left = std::min(v1.x, v2.x);
    const double top = std::max(v1.y, v2.y);
    const double bottom = std::min(v1.y, v2.y);

    const GePoint3d& mn = m_bounds.minPoint();
    const GePoint3d& mx = m_bounds.maxPoint();
    return (mn.x >= left && mx.x <= right && mn.y >= bottom && mx.y <= top);
}

bool DmEntity::hasEndpointsWithinWindow(const DmVector& /*v1*/, const DmVector& /*v2*/)
{
    return false;
}

bool DmEntity::isPointOnEntity(const DmVector& coord, double tolerance) const
{
    double dist = getDistanceToPoint(coord, nullptr, DM::ResolveNone);
    return dist <= tolerance;
}

bool DmEntity::offset(const DmVector& /*coord*/, const double& /*distance*/)
{
    return false;
}

std::vector<DmEntity*> DmEntity::offsetTwoSides(const double& /*distance*/) const
{
    return std::vector<DmEntity*>();
}

double DmEntity::getDistanceToPoint(const DmVector& coord, DmEntity** entity, DM::ResolveLevel /*level*/) const
{
    if (entity)
    {
        *entity = const_cast<DmEntity*>(this);
    }
    double dToEntity = DM_MAXDOUBLE;
    (void)getNearestPointOnEntity(coord, true, &dToEntity, entity);

    if (getCenter().valid)
    {
        double dToCenter = getCenter().distanceTo(coord);
        return std::min(dToEntity, dToCenter);
    }
    else
    {
        return dToEntity;
    }
}

bool DmEntity::isVisible() const
{
    if (!m_visible)
    {
        return false;
    }
    DmLayer* l = getLayer(true);
    return !l || !l->isFrozen();
}

void DmEntity::setVisible(bool v)
{
    m_visible = v;
}

DmVector DmEntity::getStartpoint() const
{
    return {};
}

DmVector DmEntity::getEndpoint() const
{
    return {};
}

double DmEntity::getDirection1() const
{
    return 0.;
}

double DmEntity::getDirection2() const
{
    return 0.;
}

DmVectorSolutions DmEntity::getTangentPoint(const DmVector& /*point*/) const
{
    return {};
}

DmVector DmEntity::getTangentDirection(const DmVector& /*point*/) const
{
    return {};
}

DmVector DmEntity::getMiddlePoint(void) const
{
    return DmVector(false);
}

DmVector DmEntity::getWidthHeight() const
{
    if (m_bounds.isEmpty())
    {
        return DmVector(0.0, 0.0, 0.0);
    }
    return toDmVector(m_bounds.size());
}

bool DmEntity::isLocked() const
{
    return getLayer(true) && getLayer()->isLocked();
}

DmVector DmEntity::getCenter() const
{
    return DmVector{};
}

double DmEntity::getRadius() const
{
    return DM_MAXDOUBLE;
}

void DmEntity::setDocument(DmDocument* pDoc)
{
    m_pDocument = pDoc;

    // 初始化实体属性：当前图层、当前画笔与当前对象线型比例（CELTSCALE）
    this->setLayer(pDoc->getLayerTable()->getActive());
    this->setPen(pDoc->getActivePen());
    m_lineTypeScale = pDoc->getVariableDouble(QStringLiteral("$CELTSCALE"), 1.0);
}

void DmEntity::transferTo(DmDocumentTransfer& transfer)
{
    // 派生类先按原来的文档解析自己的引用（例如块参照经所属文档找块），再改所属文档
    transferReferences(transfer);
    m_pDocument = &transfer.target();
    m_layerId = transfer.layerId(m_layerId);
    pen.setLineTypeId(transfer.lineTypeId(pen.lineTypeId()));
    update();
}

void DmEntity::transferReferences(DmDocumentTransfer& /*transfer*/)
{
}

Quadratic DmEntity::getQuadratic() const
{
    return Quadratic{};
}

/// Returns a pointer to the layer this entity is on or nullptr.
/// @param resolve true: if the layer is ByBlock, the layer of the block this entity is in is returned.
/// false: the layer of the entity is returned.
/// @return pointer to the layer this entity is on. If the layer is set to nullptr the layer of the next parent that is not on
/// layer nullptr is returned. If all parents are on layer nullptr, nullptr is returned.
DmLayer* DmEntity::layer() const
{
    return m_layerId.get();
}

DmLayer* DmEntity::getLayer(bool resolve) const
{
    DmLayer* resolved = m_layerId.get();
    if (resolve && !resolved && parent)
    {
        return parent->getLayer(true);
    }
    return resolved;
}

// Sets the layer of this entity to the layer with the given name
void DmEntity::setLayer(const QString& name)
{
    if (m_pDocument)
    {
        setLayer(m_pDocument->getLayerTable()->find(name));
    }
    else
    {
        setLayerId(DmTypedId<DmLayer>{});
    }
}

// Sets the layer of this entity to the layer given.
void DmEntity::setLayer(DmLayer* l)
{
    setLayerId(l ? DmTypedId<DmLayer>(l->getId()) : DmTypedId<DmLayer>{});
}

void DmEntity::setLayerId(DmTypedId<DmLayer> id)
{
    m_layerId = id;
}

// Sets the layer of this entity to the current layer of the document this entity is in. If this entity (and none
// of its parents) are in a document the layer is set to nullptr.
void DmEntity::setLayerToActive()
{
    if (!m_pDocument)
    {
        return;
    }
    setLayer(m_pDocument->getLayerTable()->getActive());
}

DmPen DmEntity::getPen(bool resolve) const
{
    if (!resolve)
    {
        return pen;
    }
    else
    {
        DmPen p = pen;
        DmLayer* l = getLayer(true);

        // use parental attributes (e.g. vertex of a polyline, block
        // entities when they are drawn in block documents):
        if (parent)
        {
            // if pen is invalid gets all from parent
            if (!p.isValid())
            {
                p = parent->getPen();
            }
            // pen is valid, verify byBlock parts
            DmEntity* ep = parent;
            // If parent is byblock check parent.parent (nested blocks)
            while (p.getColor().isByBlock())
            {
                if (ep)
                {
                    p.setColor(parent->getPen().getColor());
                    ep = ep->parent;
                }
                else
                {
                    break;
                }
            }
            ep = parent;
            while (p.getWidth() == DM::WidthByBlock)
            {
                if (ep)
                {
                    p.setWidth(parent->getPen().getWidth());
                    ep = ep->parent;
                }
                else
                {
                    break;
                }
            }
            ep = parent;
            while (DmLineTypeTable::isByBlock(p.lineTypeId()))
            {
                if (ep)
                {
                    p.setLineTypeId(parent->getPen().lineTypeId());
                    ep = ep->parent;
                }
                else
                {
                    break;
                }
            }
        }
        // check byLayer attributes:
        if (l)
        {
            // use layer's color:
            if (p.getColor().isByLayer())
            {
                p.setColor(l->getPen().getColor());
            }

            // use layer's width:
            if (p.getWidth() == DM::WidthByLayer)
            {
                p.setWidth(l->getPen().getWidth());
            }

            // use layer's linetype:
            if (DmLineTypeTable::isByLayer(p.lineTypeId()))
            {
                p.setLineTypeId(l->getPen().lineTypeId());
            }
        }

        return p;
    }
}

void DmEntity::setPen(const DmPen& pen)
{
    this->pen = pen;
}

// Sets the pen of this entity to the current pen of the document this entity is in. If this entity (and none
// of its parents) are in a document the pen is not changed.
void DmEntity::setPenToActive()
{
    if (m_pDocument)
    {
        setPen(m_pDocument->getActivePen());
    }
}

/// return a line tangent to entity and orthogonal to the line (*normal)
DmVector DmEntity::getNearestOrthTan(const DmVector& /*coord*/, const DmLine& /*normal*/, bool /*onEntity = false*/) const
{
    return DmVector(false);
}

DmVectorSolutions DmEntity::getRefPoints() const
{
    return DmVectorSolutions();
}

DmVector DmEntity::getNearestEndpoint(const DmVector& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    DmVector ret(false);
    DmVector vp1(getStartpoint());
    DmVector vp2(getEndpoint());
    if (!vp1.valid || !vp2.valid)
    {
        if (dist)
        {
            *dist = minDist;
        }
        return ret;
    }

    double d1((coord - vp1).squared());
    double d2((coord - vp2).squared());
    if (d1 < d2)
    {
        ret = vp1;
        minDist = std::sqrt(d1);
    }
    else
    {
        ret = vp2;
        minDist = std::sqrt(d2);
    }
    if (dist)
    {
        *dist = minDist;
    }
    return ret;
}

bool DmEntity::isValidTransform(const GeMatrix3d& xform) noexcept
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

void DmEntity::transformOcsPlane(const GeMatrix3d& xform,
                                 GeVector3d& ioNormal,
                                 double& ioElevation,
                                 const GePoint3d* refPoint) noexcept
{
    const GeVector3d oldNormal = (ioNormal.lengthSq() > GeTol::defaultTol().equalVectorSq())
        ? ioNormal.normalized()
        : GeVector3d::kZAxis;
    const GePoint3d basePt = refPoint ? *refPoint : (GePoint3d::kOrigin + oldNormal * ioElevation);
    const GeVector3d newNormal = xform.transformNormal(oldNormal);
    ioNormal = (std::isfinite(newNormal.x) && std::isfinite(newNormal.y) && std::isfinite(newNormal.z)
                && newNormal.lengthSq() > GeTol::defaultTol().equalVectorSq())
        ? newNormal.normalized()
        : GeVector3d::kZAxis;
    const GePoint3d newPt = xform.transformPoint(basePt);
    ioElevation = newPt.asVector().dot(ioNormal);
}

void DmEntity::move(const DmVector& offset)
{
    if (!offset.valid)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::translation(toGeVector3d(offset)));
}

void DmEntity::rotateAngle(const DmVector& center, const double& angle)
{
    if (!center.valid)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::rotationZ(angle, toGePoint3d(center)));
}

void DmEntity::rotate(const DmVector& center, const DmVector& angleVector)
{
    if (!center.valid || !angleVector.valid)
    {
        return;
    }
    if (angleVector.squared() <= 1.0e-24)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::rotationZ(std::atan2(angleVector.y, angleVector.x), toGePoint3d(center)));
}

void DmEntity::scale(const DmVector& center, const DmVector& factor)
{
    if (!center.valid || !factor.valid)
    {
        return;
    }
    // 2D DmVector(sx, sy) 默认 z = 0；直接构造缩放矩阵会导致 det = 0 奇异
    double sz = factor.z;
    if (sz == 0.0)
    {
        sz = (std::fabs(std::fabs(factor.x) - std::fabs(factor.y)) <= 1.0e-12 && std::fabs(factor.x) > 0.0)
            ? std::fabs(factor.x)
            : 1.0;
    }
    (void)transformBy(GeMatrix3d::scaling(factor.x, factor.y, sz, toGePoint3d(center)));
}

void DmEntity::scale(const DmVector& center, const double& factor)
{
    if (!center.valid)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::scaling(factor, toGePoint3d(center)));
}

void DmEntity::scale(const DmVector& factor)
{
    scale(DmVector(0., 0.), factor);
}

void DmEntity::mirror(const DmVector& axisPoint1, const DmVector& axisPoint2)
{
    if (!axisPoint1.valid || !axisPoint2.valid)
    {
        return;
    }
    const GePoint3d p1 = toGePoint3d(axisPoint1);
    const GePoint3d p2 = toGePoint3d(axisPoint2);
    if (p1.distanceTo(p2) <= GeTol::defaultTol().equalPoint)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::mirroring(p1, p2));
}

void DmEntity::moveRef(const DmVector& /*ref*/, const DmVector& /*offset*/)
{
    return;
}

bool DmEntity::canSplit() const
{
    return false;
}

bool DmEntity::canSplitAtPoint() const
{
    return canSplit();
}

bool DmEntity::splitAt(const DmVector& /*cutCoord*/,
                       std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    return false;
}

bool DmEntity::validateSplitAtPoint(const DmVector& cutCoord) const
{
    if (!cutCoord.valid || !canSplitAtPoint())
    {
        return false;
    }
    if (cutCoord.distanceTo(getStartpoint()) < DM_TOLERANCE ||
        cutCoord.distanceTo(getEndpoint()) < DM_TOLERANCE)
    {
        return false;
    }
    return isPointOnEntity(cutCoord);
}

bool DmEntity::validateSplitBetweenPoints(const DmVector& firstCoord, const DmVector& secondCoord) const
{
    if (!firstCoord.valid || !secondCoord.valid)
    {
        return false;
    }
    if (firstCoord.distanceTo(secondCoord) < DM_TOLERANCE)
    {
        return false;
    }
    if (!canSplit())
    {
        return false;
    }
    return isPointOnEntity(firstCoord) && isPointOnEntity(secondCoord);
}

void DmEntity::applySplitSegmentAttributes(DmEntity& seg) const
{
    seg.setPen(getPen(false));
    seg.setLayer(getLayer(false));
    seg.update();
}

bool DmEntity::splitBetween(const DmVector& firstCoord,
                            const DmVector& secondCoord,
                            std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    if (!validateSplitBetweenPoints(firstCoord, secondCoord))
    {
        return false;
    }

    std::vector<std::unique_ptr<DmEntity>> firstPass;
    if (splitAt(firstCoord, firstPass) && !firstPass.empty())
    {
        for (std::size_t i = 0; i < firstPass.size(); ++i)
        {
            if (!firstPass[i])
            {
                continue;
            }
            std::vector<std::unique_ptr<DmEntity>> secondPass;
            if (firstPass[i]->splitAt(secondCoord, secondPass) && !secondPass.empty())
            {
                for (std::size_t j = 0; j < firstPass.size(); ++j)
                {
                    if (j != i && firstPass[j])
                    {
                        outSegments.push_back(std::move(firstPass[j]));
                    }
                }
                for (auto& seg : secondPass)
                {
                    if (seg)
                    {
                        outSegments.push_back(std::move(seg));
                    }
                }
                return !outSegments.empty();
            }
        }
        for (auto& seg : firstPass)
        {
            if (seg)
            {
                outSegments.push_back(std::move(seg));
            }
        }
        return !outSegments.empty();
    }

    // 首次单点打断失败（如 firstCoord 恰在开曲线端点上，单交点修剪必走此路），回退到 secondCoord
    return splitAt(secondCoord, outSegments);
}

bool DmEntity::copyGeometryFrom(const DmEntity& /*other*/)
{
    return false;
}

DmVector DmEntity::getNearestRef(const DmVector& coord, double* dist) const
{
    DmVectorSolutions const&& s = getRefPoints();
    return s.getClosest(coord, dist);
}

void DmEntity::saveStream(OutputStream& wrt) const
{
    DmObject::saveStream(wrt);
    auto d_layer = getLayer(false);
    if (d_layer == NULL)
    {
        bool bhaveLayer = false;
        wrt << (bool)bhaveLayer;
    }
    else
    {
        bool bhaveLayer = true;
        wrt << (bool)bhaveLayer;
        std::string layerName = d_layer->getName().toStdString();
        wrt << (std::string)layerName;
    }

    auto pen = getPen(false);
    bool byBlock = pen.getColor().isByBlock();
    bool byLayer = pen.getColor().isByLayer();
    int color_r = pen.getColor().red();
    int color_g = pen.getColor().green();
    int color_b = pen.getColor().blue();
    DmLineType* lt = pen.getLineType();
    auto lineTypeName = lt ? lt->getLineTypeName().toStdString() : LineType::Continuous.toStdString();
    int lineWidth = (int)pen.getWidth();

    wrt << (bool)byBlock << (bool)byLayer << (int)color_r << (int)color_g << (int)color_b << (std::string)lineTypeName << (int)lineWidth;
    wrt << (double)m_lineTypeScale;
    wrt << (bool)m_visible;
}

void DmEntity::restoreStream(InputStream& reader, const std::vector<PAIR>& revs)
{
    int fileRev = getRevisionId("DmEntity", revs);
    if (revId > fileRev)
    {
        DmObject::restoreStream(reader, revs);
        // 老文件格式
        restoreStreamWithRev(reader, fileRev);
    }
    else
    {
        restoreStream(reader);
    }
}

void DmEntity::restoreStreamWithRev(InputStream& rdr, int rev)
{
    if (rev == 0)
    {
        // legacy rev 0 format
    }
    else //big change, e.g. change supper class of DmEntity
    {
        //step1.
        // read all legacy data one by one
    }
}

void DmEntity::restoreStream(InputStream& reader)
{
    DmObject::restoreStream(reader);
    // 为了支持跨平台，必须采用(uint32_t&)layerId，其他类型数据同理
    bool bhaveLayer = false;
    reader >> (bool&)bhaveLayer;
    DmDocument* doc = getDocument();
    if (bhaveLayer)
    {
        std::string layerName;
        reader >> (std::string&)layerName;

        DmLayer* pLayer = nullptr;
        if (doc)
        {
            pLayer = doc->getLayerTable()->find(QString::fromStdString(layerName));
        }
        this->setLayer(pLayer);
    }
    else
    {
        this->setLayer(nullptr);
    }

    bool byBlock = false, byLayer = false;
    int color_r = 0, color_g = 0, color_b = 0;
    std::string lineTypeName;
    int lineWidth = 0;

    reader >> (bool&)byBlock >> (bool&)byLayer >> (int&)color_r >> (int&)color_g >> (int&)color_b >> (std::string&)lineTypeName >> (int&)lineWidth;

    DmColor color = DmColor(color_r, color_g, color_b);
    if (byLayer)
    {
        color = DmColor::byLayer();
    }
    else if (byBlock)
    {
        color = DmColor::byBlock();
    }
    DmTypedId<DmLineType> lineTypeId;
    if (doc && doc->getLineTypeTable())
    {
        DmLineType* found = doc->getLineTypeTable()->find(QString::fromStdString(lineTypeName));
        lineTypeId = found ? DmTypedId<DmLineType>(found->getId()) : doc->getLineTypeTable()->continuousId();
    }
    auto pen = DmPen(color, (DM::LineWidth)lineWidth, lineTypeId);
    this->setPen(std::move(pen));
    reader >> (double&)m_lineTypeScale;
    reader >> (bool&)m_visible;
}
