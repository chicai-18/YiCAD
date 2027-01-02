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

/// @file DmMText.cpp
/// @brief 多行文字纯数据库实体类实现（基于值成员 MTextData 与扁平只读 DmTextLayout）

#include "DmMText.h"

#include <cassert>
#include <cmath>

#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmLineTypeTable.h"
#include "DmMTextParser.h"
#include "DmMemento.h"
#include "DmTextLayoutEngine.h"
#include "DmTextStyle.h"
#include "IDmFiler.h"
#include "Math2d.h"

TYPESYSTEM_SOURCE(DmMText, DmEntity, 0);

namespace
{
using DmMTextMemento = DmDataMemento<DmEntityBaseState, MTextData>;

/// @brief 查找所属文档的 Continuous 线型强类型 ID（脱离文档的多行文字回退查样式所属文档）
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

std::unique_ptr<IDmMemento> DmMText::captureMemento() const
{
    MTextData snapshot = m_data;
    return std::make_unique<DmMTextMemento>(
        captureEntityBase(),
        std::move(snapshot));
}

void DmMText::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmMTextMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapEntityBase(m->base);
    std::swap(m_data, m->data);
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

DmMText::DmMText(DmEntity* /*parent*/)
    : DmEntity()
{
}

DmMText::DmMText(DmEntity* /*parent*/, const MTextData& d)
    : DmEntity()
    , m_data(d)
{
}

DmMText::DmMText(const DmMText& other)
    : DmEntity(other)
    , m_data(other.m_data)
    , m_layout(other.m_layout)
{
}

DmMText::~DmMText() = default;

MTextData DmMText::getData() const
{
    return m_data;
}

void DmMText::setData(const MTextData& data)
{
    m_data = data;
}

const MTextData* DmMText::getDataConstPtr() const noexcept
{
    return &m_data;
}

void DmMText::applyPreviewLayout(DmTextLayout layout)
{
    m_layout = std::move(layout);
    calculateBorders();
    bumpRevision();
}

DmEntity* DmMText::clone() const
{
    auto* clonedText = new DmMText(*this);
    clonedText->update();
    return clonedText;
}

bool DmMText::transformBy(const GeMatrix3d& xform)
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
    const GeVector3d newDir = xform.transformVector(oldDir);
    const double scaleFactor = newDir.length();
    if (scaleFactor <= GeTol::defaultTol().equalVector)
    {
        return false;
    }

    if (!m_layout.empty())
    {
        if (!m_layout.transformBy(xform))
        {
            return false;
        }
        if (std::fabs(scaleFactor - 1.0) > 1.0e-12)
        {
            m_layout.setUsedWidth(m_layout.usedWidth() * scaleFactor);
            m_layout.setUsedHeight(m_layout.usedHeight() * scaleFactor);
        }
    }

    m_data.setPosition(xform.transformPoint(oldPos));
    m_data.setAngle(Math2d::correctAngle(std::atan2(newDir.dot(newOcsY), newDir.dot(newOcsX))));
    if (std::fabs(scaleFactor - 1.0) > 1.0e-12)
    {
        m_data.setLineSpace(m_data.getLineSpace() * scaleFactor);
        m_data.setCharHeight(m_data.getCharHeight() * scaleFactor);
        m_data.setDefineWidth(m_data.getDefineWidth() * scaleFactor);
        m_data.setDefineHeight(m_data.getDefineHeight() * scaleFactor);
    }
    m_data.setNormal(newNormal);
    m_data.setElevation(newElevation);
    calculateBorders();
    bumpRevision();
    return true;
}

void DmMText::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    m_layout.explodeStrokes(out);
}

bool DmMText::isEmptyText() const
{
    const QString content = m_data.getTextString();
    if (content.isEmpty())
    {
        return true;
    }
    const DmMTextAst ast = DmMTextParser::parse(content);
    for (const DmMTextParagraphAst& para : ast.paragraphs)
    {
        for (const DmMTextSpan& span : para.spans)
        {
            if (span.isStack())
            {
                return false;
            }
            for (const QChar ch : span.text)
            {
                if (ch != QLatin1Char(' ') && ch != QLatin1Char('\t')
                    && ch != QLatin1Char('\r') && ch != QLatin1Char('\n'))
                {
                    return false;
                }
            }
        }
    }
    return true;
}

bool DmMText::isJustifyAlignHLeft() const
{
    const EMTextMode justify = getJustification();
    return justify == EMTextMode::kTextTopLeft
        || justify == EMTextMode::kTextMiddleLeft
        || justify == EMTextMode::kTextBottomLeft;
}

bool DmMText::isJustifyAlignHCenter() const
{
    const EMTextMode justify = getJustification();
    return justify == EMTextMode::kTextTopCenter
        || justify == EMTextMode::kTextMiddleCenter
        || justify == EMTextMode::kTextBottomCenter;
}

bool DmMText::isJustifyAlignHRight() const
{
    const EMTextMode justify = getJustification();
    return justify == EMTextMode::kTextTopRight
        || justify == EMTextMode::kTextMiddleRight
        || justify == EMTextMode::kTextBottomRight;
}

bool DmMText::isJustifyAlignVTop() const
{
    const EMTextMode justify = getJustification();
    return justify == EMTextMode::kTextTopLeft
        || justify == EMTextMode::kTextTopCenter
        || justify == EMTextMode::kTextTopRight;
}

bool DmMText::isJustifyAlignVMid() const
{
    const EMTextMode justify = getJustification();
    return justify == EMTextMode::kTextMiddleLeft
        || justify == EMTextMode::kTextMiddleCenter
        || justify == EMTextMode::kTextMiddleRight;
}

bool DmMText::isJustifyAlignVBottom() const
{
    const EMTextMode justify = getJustification();
    return justify == EMTextMode::kTextBottomLeft
        || justify == EMTextMode::kTextBottomCenter
        || justify == EMTextMode::kTextBottomRight;
}

GePoint3d DmMText::getPosition() const
{
    return m_data.position();
}

void DmMText::setPosition(const GePoint3d& pos)
{
    m_data.setPosition(pos);
}

double DmMText::getWidth() const
{
    return m_data.getDefineWidth();
}

void DmMText::setWidth(double width)
{
    m_data.setDefineWidth(width);
}

double DmMText::calculateWidth() const
{
    return m_layout.usedWidth();
}

double DmMText::getHeight() const
{
    return m_data.getDefineHeight();
}

void DmMText::setHeight(double height)
{
    m_data.setDefineHeight(height);
}

double DmMText::calculateHeight() const
{
    return m_layout.usedHeight();
}

double DmMText::getCharHeight() const
{
    return m_data.getCharHeight();
}

void DmMText::setCharHeight(double height)
{
    m_data.setCharHeight(height);
}

EMTextMode DmMText::getJustification() const
{
    return m_data.getJustification();
}

void DmMText::setJustification(EMTextMode justification)
{
    m_data.setJustification(justification);
}

DmTypedId<DmTextStyle> DmMText::textStyleId() const noexcept
{
    return m_data.textStyleId();
}

void DmMText::setTextStyleId(DmTypedId<DmTextStyle> styleId)
{
    m_data.setTextStyleId(styleId);
}

DmTextStyle* DmMText::textStyle() const
{
    return m_data.getTextStyle();
}

DmTextStyle* DmMText::getTextStyle() const
{
    return m_data.getTextStyle();
}

void DmMText::setTextStyle(DmTextStyle* style)
{
    m_data.setTextStyle(style);
}

void DmMText::transferReferences(DmDocumentTransfer& transfer)
{
    m_data.setTextStyleId(transfer.textStyleId(m_data.textStyleId()));
}

double DmMText::getLineSpacingFactor() const
{
    return m_data.getLineSpacingFactor();
}

void DmMText::setLineSpacingFactor(double factor)
{
    m_data.setLineSpacingFactor(factor);
}

double DmMText::getAngle() const
{
    return m_data.getAngle();
}

void DmMText::setAngle(double angle)
{
    m_data.setAngle(angle);
}

double DmMText::getLineSpace() const
{
    return m_data.getLineSpace();
}

void DmMText::setLineSpace(double lineSpace)
{
    m_data.setLineSpace(lineSpace);
}

QString DmMText::getContent() const
{
    return m_data.getTextString();
}

void DmMText::setContent(const QString& content)
{
    m_data.setTextString(content);
    update();
}

void DmMText::setStyle(DmTextStyle* pStyle)
{
    m_data.setTextStyle(pStyle);
}

DmTextStyle* DmMText::getStyle() const
{
    return m_data.getTextStyle();
}

void DmMText::clear()
{
    m_layout.clear();
}

void DmMText::update()
{
    bumpRevision();
    clear();

    DmTextStyle* pStyle = getStyle();
    if (!pStyle || m_data.getTextString().isEmpty())
    {
        resetBorders();
        return;
    }

    m_layout = DmTextLayoutEngine::layoutMultiLineString(
        m_data, pStyle, findContinuousLineTypeId(this, pStyle));
    calculateBorders();
}

void DmMText::calculateBorders()
{
    m_bounds = m_layout.bounds();
}

double DmMText::getDistanceToPoint(const GePoint3d& coord, DmEntity** entity, DM::ResolveLevel /*level*/) const
{
    const double dist = m_layout.distanceToPoint(coord);
    if (entity && dist < DM_MAXDOUBLE)
    {
        *entity = const_cast<DmMText*>(this);
    }
    return dist;
}

std::optional<GePoint3d> DmMText::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
    const GePoint3d pos = m_data.position();
    if (dist)
    {
        *dist = pos.distanceTo(coord);
    }
    return pos;
}

std::optional<GePoint3d> DmMText::getNearestPointOnEntity(const GePoint3d& /*coord*/, bool /*onEntity*/,
    double* dist, DmEntity** /*entity*/) const
{
    if (dist)
    {
        *dist = DM_MAXDOUBLE;
    }
    return std::nullopt;
}

std::optional<GePoint3d> DmMText::getNearestCenter(const GePoint3d& /*coord*/, double* dist) const
{
    if (dist)
    {
        *dist = DM_MAXDOUBLE;
    }
    return std::nullopt;
}

std::optional<GePoint3d> DmMText::getNearestMiddle(const GePoint3d& /*coord*/, double* dist,
    int /*middlePoints*/) const
{
    if (dist)
    {
        *dist = DM_MAXDOUBLE;
    }
    return std::nullopt;
}

void DmMText::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);

    filer.writeQString(m_data.getTextString());
    filer.writeHardPointerId(m_data.textStyleId());
    filer.writeDouble(m_data.getAngle());
    filer.writePoint3d(m_data.position());
    filer.writeVector3d(m_data.normal());
    filer.writeDouble(m_data.elevation());
    filer.writeInt32(static_cast<std::int32_t>(m_data.getTextHorzMode()));
    filer.writeInt32(static_cast<std::int32_t>(m_data.getTextVertMode()));
    filer.writeDouble(m_data.getLineSpacingFactor());
    filer.writeDouble(m_data.getLineSpace());
    filer.writeDouble(m_data.getCharHeight());
    filer.writeInt32(static_cast<std::int32_t>(m_data.getJustification()));
    filer.writeDouble(m_data.getDefineWidth());
    filer.writeDouble(m_data.getDefineHeight());
    filer.writeInt32(static_cast<std::int32_t>(m_data.getUpdateMode()));
}

void DmMText::filerIn(IDmFiler& filer)
{
    DmEntity::filerIn(filer);

    m_data = MTextData{};
    m_data.setTextString(filer.readQString());
    m_data.setTextStyleId(filer.readHardPointerTypedId<DmTextStyle>());
    m_data.setAngle(filer.readDouble());
    m_data.setPosition(filer.readPoint3d());
    m_data.setNormal(filer.readVector3d());
    m_data.setElevation(filer.readDouble());
    m_data.setTextHorzMode(static_cast<EMTextHorzMode>(filer.readInt32()));
    m_data.setTextVertMode(static_cast<EMTextVertMode>(filer.readInt32()));
    m_data.setLineSpacingFactor(filer.readDouble());
    m_data.setLineSpace(filer.readDouble());
    m_data.setCharHeight(filer.readDouble());
    m_data.setJustification(static_cast<EMTextMode>(filer.readInt32()));
    m_data.setDefineWidth(filer.readDouble());
    m_data.setDefineHeight(filer.readDouble());
    m_data.setUpdateMode(static_cast<EUpdateMode>(filer.readInt32()));

    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmMText::postLoadFinalize()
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

void DmMText::worldDraw(IGiWorldDraw& wd) const
{
    m_layout.draw(wd);
}
