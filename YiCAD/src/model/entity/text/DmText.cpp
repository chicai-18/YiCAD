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
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */


/// @file DmText.cpp
/// @brief 单行文字实体类实现（基于纯值 TextData 与扁平只读 DmTextLayout）

#include "DmText.h"

#include <algorithm>
#include <cassert>
#include <cmath>

#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmLineTypeTable.h"
#include "DmMemento.h"
#include "DmTextLayoutEngine.h"
#include "DmTextStyle.h"
#include "IDmFiler.h"
#include "Math2d.h"

TYPESYSTEM_SOURCE(DmText, DmEntity, 0);

namespace
{
using DmTextMemento = DmDataMemento<DmEntityBaseState, TextData>;

constexpr double kPi = 3.1415926535897932384626433832795;
constexpr double kMaxSlashAngleRad = 85.0 * kPi / 180.0;
constexpr double kMinWidthFactor = 1.0e-4;

/// @brief 查找所属文档的 Continuous 线型强类型 ID（脱离文档的标注文字回退查样式所属文档）
DmTypedId<DmLineType> findContinuousLineTypeId(const DmEntity* entity, const DmTextStyle* style)
{
    auto tryDoc = [](DmDocument* doc) -> DmTypedId<DmLineType> {
        if (doc)
        {
            if (DmLineTypeTable* table = doc->getLineTypeTable())
            {
                return table->continuousId();
            }
        }
        return DmTypedId<DmLineType>{};
    };

    if (entity)
    {
        if (const DmTypedId<DmLineType> id = tryDoc(entity->getDocument()); !id.isNull())
        {
            return id;
        }
    }
    if (style)
    {
        if (const DmTypedId<DmLineType> id = tryDoc(style->getDocument()); !id.isNull())
        {
            return id;
        }
        if (const DmTypedId<DmLineType> id = tryDoc(style->getId().document()); !id.isNull())
        {
            return id;
        }
    }
    if (entity)
    {
        const DmTypedId<DmLineType> penLt = entity->getPen(false).lineTypeId();
        if (!penLt.isNull() && !DmLineTypeTable::isByLayer(penLt) && !DmLineTypeTable::isByBlock(penLt))
        {
            return penLt;
        }
    }
    return DmTypedId<DmLineType>{};
}
}  // namespace

void DmText::captureTextState(TextData& outData) const
{
    outData = m_data;
}

void DmText::swapTextState(TextData& stateData)
{
    std::swap(m_data, stateData);
}

std::unique_ptr<IDmMemento> DmText::captureMemento() const
{
    TextData dataSnapshot;
    captureTextState(dataSnapshot);
    return std::make_unique<DmTextMemento>(
        captureEntityBase(), std::move(dataSnapshot));
}

void DmText::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmTextMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapEntityBase(m->base);
    swapTextState(m->data);
    if (m_data.getTextStyle())
    {
        update();
    }
    else
    {
        clear();
        resetBorders();
        bumpRevision();
    }
}

DmText::DmText() = default;

DmText::DmText(DmEntity* /*parent*/, const TextData& d)
    : DmEntity()
    , m_data(d)
{
}

DmText::DmText(const DmText& text)
    : DmEntity(text)
    , m_data(text.m_data)
    , m_layout(text.m_layout)
{
}

DmText::~DmText() = default;

DmEntity* DmText::clone() const
{
    auto* clonedText = new DmText(*this);
    clonedText->update();
    return clonedText;
}

void DmText::setText(const QString& t)
{
    m_data.setTextString(t);
}

QString DmText::getText() const
{
    return m_data.getTextString();
}

void DmText::setTextStyleId(DmTypedId<DmTextStyle> styleId)
{
    m_data.setTextStyleId(styleId);
}

DmTypedId<DmTextStyle> DmText::textStyleId() const noexcept
{
    return m_data.textStyleId();
}

DmTextStyle* DmText::textStyle() const
{
    return m_data.getTextStyle();
}

void DmText::setStyle(DmTextStyle* style)
{
    m_data.setTextStyle(style);
}

void DmText::transferReferences(DmDocumentTransfer& transfer)
{
    m_data.setTextStyleId(transfer.textStyleId(m_data.textStyleId()));
}

void DmText::updateWithStyle(DmTextStyle* style)
{
    bumpRevision();
    clear();
    addEntitiesOfText(m_data.getTextString(), style);
}

DmTextStyle* DmText::getStyle() const
{
    return m_data.getTextStyle();
}

void DmText::setAngle(double a)
{
    m_data.setAngle(a);
}

double DmText::getAngle() const
{
    return m_data.getAngle();
}

bool DmText::getUpsideDown() const
{
    return m_data.getUpsideDown();
}

void DmText::setUpsideDown(const bool& upsideDown)
{
    m_data.setUpsideDown(upsideDown);
}

bool DmText::getReverseDirection() const
{
    return m_data.getReverseDirection();
}

void DmText::setReverseDirection(const bool& reverseDirection)
{
    m_data.setReverseDirection(reverseDirection);
}

double DmText::getWidthFactor() const
{
    return m_data.getWidthFactor();
}

void DmText::setWidthFactor(const double& widthFactor)
{
    m_data.setWidthFactor(widthFactor);
}

double DmText::getSlashAngle() const
{
    return m_data.getSlashAngle();
}

void DmText::setSlashAngle(const double& slashAngle)
{
    m_data.setSlashAngle(slashAngle);
}

double DmText::getUsedTextWidth() const
{
    return m_layout.usedWidth();
}

double DmText::getUsedTextHeight() const
{
    return m_layout.usedHeight();
}

ETextVertMode DmText::getVAlign() const
{
    return m_data.getTextVertMode();
}

void DmText::setVAlign(ETextVertMode va)
{
    m_data.setTextVertMode(va);
}

ETextHorzMode DmText::getHAlign() const
{
    return m_data.getTextHorzMode();
}

void DmText::setHAlign(ETextHorzMode ha)
{
    m_data.setTextHorzMode(ha);
}

GePoint3d DmText::getPosition() const
{
    return m_data.position();
}

GePoint3d DmText::getAlignment() const
{
    return m_data.alignment();
}

void DmText::setAlignment(const GePoint3d& pt)
{
    m_data.setAlignment(pt);
}

double DmText::getHeight() const
{
    return m_data.getTextHeight();
}

void DmText::setHeight(double h)
{
    m_data.setTextHeight(h);
}

TextData DmText::getData() const
{
    return m_data;
}

const TextData* DmText::getDataConstPtr() const
{
    return &m_data;
}

void DmText::update()
{
    bumpRevision();
    clear();
    const QString text = m_data.getTextString();
    if (text.isEmpty())
    {
        resetBorders();
        return;
    }

    addEntitiesOfText(text);
}

void DmText::calculateBorders()
{
    m_bounds = m_layout.bounds();
}

double DmText::getDistanceToPoint(const GePoint3d& coord, DmEntity** entity, DM::ResolveLevel /*level*/) const
{
    const double dist = m_layout.distanceToPoint(coord);
    if (entity && dist < DM_MAXDOUBLE)
    {
        *entity = const_cast<DmText*>(this);
    }
    return dist;
}

std::optional<GePoint3d> DmText::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
    const GePoint3d pos = m_data.position();
    if (dist)
    {
        *dist = pos.distanceTo(coord);
    }
    return pos;
}

std::optional<GePoint3d> DmText::getNearestPointOnEntity(const GePoint3d& /*coord*/, bool /*onEntity*/, double* dist, DmEntity** /*entity*/) const
{
    if (dist)
    {
        *dist = DM_MAXDOUBLE;
    }
    return std::nullopt;
}

std::optional<GePoint3d> DmText::getNearestCenter(const GePoint3d& /*coord*/, double* dist) const
{
    if (dist)
    {
        *dist = DM_MAXDOUBLE;
    }
    return std::nullopt;
}

std::optional<GePoint3d> DmText::getNearestMiddle(const GePoint3d& /*coord*/, double* dist, int /*middlePoints*/) const
{
    if (dist)
    {
        *dist = DM_MAXDOUBLE;
    }
    return std::nullopt;
}

void DmText::clear()
{
    m_layout.clear();
}

std::optional<GePoint3d> DmText::getNearestRef(const GePoint3d& coord, double* dist) const
{
    return DmEntity::getNearestRef(coord, dist);
}

GeVectorSolutions DmText::getRefPoints() const
{
    if (m_data.getTextMode() == ETextMode::kTextLeft)
    {
        // 左对齐的对齐点始终为0，不予显示
        return GeVectorSolutions({ m_data.position() });
    }
    return GeVectorSolutions({ m_data.alignment(), m_data.position() });
}

bool DmText::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }

    const GeVector3d oldNormal = m_data.normal();
    GeVector3d ocsX;
    GeVector3d ocsY;
    GeVector3d ocsZ;
    GeVector3d::arbitraryAxisBasis(oldNormal, ocsX, ocsY, ocsZ);

    const GePoint3d oldPos = m_data.position();
    GeVector3d newNormal = oldNormal;
    double newElevation = m_data.elevation();
    transformOcsPlane(xform, newNormal, newElevation, &oldPos);

    GeVector3d newOcsX;
    GeVector3d newOcsY;
    GeVector3d newOcsZ;
    GeVector3d::arbitraryAxisBasis(newNormal, newOcsX, newOcsY, newOcsZ);

    const double oldAngle = m_data.getAngle();
    const GeVector3d oldDir = ocsX * std::cos(oldAngle) + ocsY * std::sin(oldAngle);
    const GeVector3d oldPerp = ocsX * (-std::sin(oldAngle)) + ocsY * std::cos(oldAngle);
    const GeVector3d newDir = xform.transformVector(oldDir);
    const GeVector3d newPerp = xform.transformVector(oldPerp);

    const double ux = newDir.dot(newOcsX);
    const double uy = newDir.dot(newOcsY);
    const double vx = newPerp.dot(newOcsX);
    const double vy = newPerp.dot(newOcsY);
    const double r00 = std::hypot(ux, uy);
    const double scaleV = std::hypot(vx, vy);
    const double det2d = ux * vy - uy * vx;

    if (r00 <= GeTol::defaultTol().equalVector
        || scaleV <= GeTol::defaultTol().equalVector
        || std::fabs(det2d) <= 1.0e-12 * r00 * scaleV)
    {
        return false;
    }

    const double newAngleRaw = std::atan2(uy, ux);

    // 镜像分支（det < 0）：遵循 MIRRTEXT=0 保持文字角度可读（D14）
    if (det2d < 0.0)
    {
        const bool readable = Math2d::isAngleReadable(oldAngle);
        bool corr = false;
        const double finalAngle = Math2d::makeAngleReadable(geNormalizeAngle(newAngleRaw), readable, &corr);
        m_data.setAngle(finalAngle);

        if (corr)
        {
            m_data.setAlignment(xform.transformPoint(m_data.alignment()));
            m_data.setPosition(xform.transformPoint(oldPos));
            if (m_data.getTextHorzMode() == ETextHorzMode::kTextLeft)
            {
                m_data.setTextHorzMode(ETextHorzMode::kTextRight);
            }
            else if (m_data.getTextHorzMode() == ETextHorzMode::kTextRight)
            {
                m_data.setTextHorzMode(ETextHorzMode::kTextLeft);
                m_data.setAlignment(GePoint3d::kOrigin);
            }
        }
        else
        {
            const GePoint3d oldMin = getMin();
            GePoint3d minP(oldMin.x, getMax().y, oldMin.z);
            minP.transformBy(xform);
            const GeVector3d imgX = xform.transformVector(ocsX);
            const double mirrAngle = std::atan2(imgX.dot(newOcsY), imgX.dot(newOcsX));
            if (m_data.getTextMode() != ETextMode::kTextLeft)
            {
                GePoint3d aligned = getAlignment() + (minP - oldMin);
                aligned.rotateBy(mirrAngle, GeVector3d::kZAxis, minP);
                m_data.setAlignment(aligned);
            }
            GePoint3d movedPos = getPosition() + (minP - oldMin);
            movedPos.rotateBy(mirrAngle, GeVector3d::kZAxis, minP);
            m_data.setPosition(movedPos);
        }

        if (std::fabs(r00 - 1.0) > 1.0e-12)
        {
            m_data.setTextHeight(m_data.getTextHeight() * r00);
        }
        m_data.setNormal(newNormal);
        m_data.setElevation(newElevation);
        update();
        return true;
    }

    // 保向分支（det > 0）：更新位置、角度与 OCS，并对非等比缩放/切变做 2x2 QR 分解
    if (m_data.getTextMode() != ETextMode::kTextLeft)
    {
        m_data.setAlignment(xform.transformPoint(m_data.alignment()));
    }
    m_data.setPosition(xform.transformPoint(oldPos));
    m_data.setAngle(Math2d::correctAngle(newAngleRaw));
    m_data.setNormal(newNormal);
    m_data.setElevation(newElevation);

    const double uHatX = ux / r00;
    const double uHatY = uy / r00;
    const double r01 = vx * uHatX + vy * uHatY;
    const double r11 = det2d / r00;

    const bool isRigid2d = oldNormal.isEqualTo(newNormal)
        && std::fabs(r00 - 1.0) <= 1.0e-12
        && std::fabs(r11 - 1.0) <= 1.0e-12
        && std::fabs(r01) <= 1.0e-9;
    if (isRigid2d)
    {
        (void)m_layout.transformBy(xform);
        calculateBorders();
        bumpRevision();
        return true;
    }

    const double oldH = m_data.getTextHeight();
    const double oldWf = m_data.getWidthFactor();
    const double oldSlash = m_data.getSlashAngle();
    const double flipSign = (m_data.getReverseDirection() ^ m_data.getUpsideDown()) ? -1.0 : 1.0;

    const double l00 = r00 * oldH * oldWf;
    const double l01 = r00 * oldH * std::tan(oldSlash) + flipSign * r01 * oldH;
    const double l11 = r11 * oldH;

    const double newH = std::fabs(l11);
    const double newWf = l00 / l11;
    const double newSlash = std::atan(l01 / l11);

    if (std::isfinite(newH) && newH > 1.0e-12
        && std::isfinite(newWf) && newWf > kMinWidthFactor
        && std::isfinite(newSlash) && std::fabs(newSlash) <= kMaxSlashAngleRad)
    {
        m_data.setTextHeight(newH);
        m_data.setWidthFactor(newWf);
        m_data.setSlashAngle(newSlash);
    }
    else
    {
        m_data.setTextHeight(std::max(1.0e-12, oldH * r11));
    }

    update();
    return true;
}

void DmText::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
    const ETextMode alignMode = m_data.getTextMode();
    if (alignMode == ETextMode::kTextAligned || alignMode == ETextMode::kTextFit)
    {
        const GePoint3d alignPt = m_data.alignment();
        const GePoint3d pos = m_data.position();
        if (pos.distanceTo(ref) < 1e-4)
        {
            m_data.setPosition(pos + offset);
            update();
        }
        else if (alignPt.distanceTo(ref) < 1e-4)
        {
            m_data.setAlignment(alignPt + offset);
            update();
        }
    }
    else
    {
        move(offset);
    }
}

bool DmText::hasEndpointsWithinWindow(const GePoint3d& /*v1*/, const GePoint3d& /*v2*/)
{
    return false;
}

void DmText::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    m_layout.explodeStrokes(out);
}

void DmText::addEntitiesOfText(const QString& text, DmTextStyle* overrideStyle)
{
    m_layout.clear();

    DmTextStyle* pStyle = overrideStyle ? overrideStyle : getStyle();
    if (!pStyle || text.isEmpty())
    {
        resetBorders();
        return;
    }

    TextData layoutData = m_data;
    if (layoutData.getTextString() != text)
    {
        layoutData.setTextString(text);
    }

    m_layout = DmTextLayoutEngine::layoutSingleLine(
        layoutData, pStyle, findContinuousLineTypeId(this, pStyle));

    const ETextMode alignMode = m_data.getTextMode();
    const bool isVertical = pStyle->getDataConstPtr() && pStyle->getDataConstPtr()->isVertical;
    if (alignMode == ETextMode::kTextLeft)
    {
        m_data.setAlignment(GePoint3d::kOrigin);
    }
    else if (alignMode == ETextMode::kTextFit)
    {
        m_data.setWidthFactor(m_layout.effectiveWidthFactor());
        m_data.setAngle(m_layout.effectiveAngle());
        if (isVertical)
        {
            m_data.setTextHeight(m_layout.effectiveHeight());
        }
    }
    else if (alignMode == ETextMode::kTextAligned)
    {
        m_data.setTextHeight(m_layout.effectiveHeight());
        m_data.setAngle(m_layout.effectiveAngle());
    }
    else if (m_layout.hasComputedPosition())
    {
        m_data.setPosition(m_layout.computedPosition());
    }

    calculateBorders();
}

void DmText::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);

    filer.writePoint3d(m_data.position());
    filer.writePoint3d(m_data.alignment());
    filer.writeVector3d(m_data.normal());
    filer.writeDouble(m_data.elevation());
    filer.writeDouble(m_data.getTextHeight());
    filer.writeDouble(m_data.getAngle());
    filer.writeHardPointerId(m_data.textStyleId());
    filer.writeInt32(static_cast<std::int32_t>(m_data.getTextHorzMode()));
    filer.writeInt32(static_cast<std::int32_t>(m_data.getTextVertMode()));
    filer.writeBool(m_data.getUpsideDown());
    filer.writeBool(m_data.getReverseDirection());
    filer.writeDouble(m_data.getWidthFactor());
    filer.writeDouble(m_data.getSlashAngle());
    filer.writeQString(m_data.getTextString());
    filer.writeInt32(static_cast<std::int32_t>(m_data.getUpdateMode()));
}

void DmText::filerIn(IDmFiler& filer)
{
    DmEntity::filerIn(filer);

    m_data = TextData{};
    m_data.setPosition(filer.readPoint3d());
    m_data.setAlignment(filer.readPoint3d());
    m_data.setNormal(filer.readVector3d());
    m_data.setElevation(filer.readDouble());
    m_data.setTextHeight(filer.readDouble());
    m_data.setAngle(filer.readDouble());
    m_data.setTextStyleId(filer.readHardPointerTypedId<DmTextStyle>());
    m_data.setTextHorzMode(static_cast<ETextHorzMode>(filer.readInt32()));
    m_data.setTextVertMode(static_cast<ETextVertMode>(filer.readInt32()));
    m_data.setUpsideDown(filer.readBool());
    m_data.setReverseDirection(filer.readBool());
    m_data.setWidthFactor(filer.readDouble());
    m_data.setSlashAngle(filer.readDouble());
    m_data.setTextString(filer.readQString());
    m_data.setUpdateMode(static_cast<EUpdateMode>(filer.readInt32()));

    if (!filer.deferPostLoad() && getTypeId() == DmText::getClassTypeId())
    {
        postLoadFinalize();
    }
}

void DmText::postLoadFinalize()
{
    if (m_data.getTextStyle())
    {
        update();
    }
    else
    {
        clear();
        resetBorders();
    }
}

void DmText::worldDraw(IGiWorldDraw& wd) const
{
    m_layout.draw(wd);
}
