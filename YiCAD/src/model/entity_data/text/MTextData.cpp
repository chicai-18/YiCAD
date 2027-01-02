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

/// @file MTextData.cpp
/// @brief 多行文字数据类实现

#include "MTextData.h"

#include <cmath>

#include "DmTextStyle.h"
#include "GeInterop.h"
#include "TextConsts.h"

namespace
{
GeVector3d normalizeOrZ(const GeVector3d& n) noexcept
{
    return (std::isfinite(n.x) && std::isfinite(n.y) && std::isfinite(n.z)
            && n.lengthSq() > GeTol::defaultTol().equalVectorSq())
        ? n.normalized()
        : GeVector3d::kZAxis;
}
}  // namespace

MTextData::MTextData()
    : m_strTextString("")
    , m_textStyleId()
    , m_dAngle(0.0)
    , m_position(GePoint3d::origin())
    , m_eTextHorzMode(EMTextHorzMode::kTextLeft)
    , m_eTextVertMode(EMTextVertMode::kTextBottom)
    , m_dLineSpacingFactor(1.0)
    , m_dLineSpace(3.5)
    , m_dCharHeight(2.5)
    , m_eJustification(EMTextMode::kTextTopLeft)
    , m_dDefineWidth(1.0)
    , m_dDefineHeight(0.0)
    , m_updateMode(EUpdateMode::Update)
{
}

MTextData::MTextData(const DmVector& insertionPoint,
                     double charHeight,
                     EMTextVertMode valign,
                     EMTextHorzMode halign,
                     double lineSpace,
                     double defineWidth,
                     const QString& text,
                     DmTypedId<DmTextStyle> styleId,
                     double angle,
                     EUpdateMode updateMode)
    : m_strTextString(text)
    , m_textStyleId(styleId)
    , m_dAngle(angle)
    , m_position(toGePoint3d(insertionPoint))
    , m_elevation(insertionPoint.valid ? insertionPoint.z : 0.0)
    , m_eTextHorzMode(halign)
    , m_eTextVertMode(valign)
    , m_dLineSpacingFactor(1.0)
    , m_dLineSpace(lineSpace)
    , m_dCharHeight(charHeight)
    , m_eJustification(EMTextMode::kTextTopLeft)
    , m_dDefineWidth(defineWidth)
    , m_dDefineHeight(0.0)
    , m_updateMode(updateMode)
{
}

MTextData::MTextData(const DmVector& insertionPoint,
                     double charHeight,
                     EMTextVertMode valign,
                     EMTextHorzMode halign,
                     double lineSpace,
                     double defineWidth,
                     const QString& text,
                     DmTextStyle* style,
                     double angle,
                     EUpdateMode updateMode)
    : m_strTextString(text)
    , m_textStyleId(style ? DmTypedId<DmTextStyle>(style->getId()) : DmTypedId<DmTextStyle>{})
    , m_dAngle(angle)
    , m_position(toGePoint3d(insertionPoint))
    , m_elevation(insertionPoint.valid ? insertionPoint.z : 0.0)
    , m_eTextHorzMode(halign)
    , m_eTextVertMode(valign)
    , m_dLineSpacingFactor(1.0)
    , m_dLineSpace(lineSpace)
    , m_dCharHeight(charHeight)
    , m_eJustification(EMTextMode::kTextTopLeft)
    , m_dDefineWidth(defineWidth)
    , m_dDefineHeight(0.0)
    , m_updateMode(updateMode)
{
}

void MTextData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}

QString MTextData::getTextString() const
{
    return m_strTextString;
}

void MTextData::setTextString(const QString& strTextString)
{
    m_strTextString = strTextString;
}

DmTypedId<DmTextStyle> MTextData::textStyleId() const noexcept
{
    return m_textStyleId;
}

void MTextData::setTextStyleId(DmTypedId<DmTextStyle> styleId) noexcept
{
    m_textStyleId = styleId;
}

DmTextStyle* MTextData::getTextStyle() const
{
    return m_textStyleId.get();
}

void MTextData::setTextStyle(DmTextStyle* pStyle)
{
    m_textStyleId = pStyle ? DmTypedId<DmTextStyle>(pStyle->getId()) : DmTypedId<DmTextStyle>{};
}

double MTextData::getAngle() const
{
    return m_dAngle;
}

void MTextData::setAngle(const double& dAngle)
{
    m_dAngle = dAngle;
}

DmVector MTextData::getPosition() const
{
    return toDmVector(m_position);
}

void MTextData::setPosition(const DmVector& pt)
{
    m_position = toGePoint3d(pt);
}

EMTextHorzMode MTextData::getTextHorzMode() const
{
    return m_eTextHorzMode;
}

void MTextData::setTextHorzMode(EMTextHorzMode eTextHorzMode)
{
    m_eTextHorzMode = eTextHorzMode;
}

EMTextVertMode MTextData::getTextVertMode() const
{
    return m_eTextVertMode;
}

void MTextData::setTextVertMode(EMTextVertMode eTextVertMode)
{
    m_eTextVertMode = eTextVertMode;
}

double MTextData::getLineSpacingFactor() const
{
    return m_dLineSpacingFactor;
}

void MTextData::setLineSpacingFactor(const double& dLineSpacingFactor)
{
    m_dLineSpacingFactor = dLineSpacingFactor;
    m_dLineSpace = m_dLineSpacingFactor * m_dCharHeight * LINE_HEIGHT_PER_CHAR_HEIGHT;
}

double MTextData::getLineSpace() const
{
    return m_dLineSpace;
}

void MTextData::setLineSpace(const double& dLineSpace)
{
    m_dLineSpace = dLineSpace;
    m_dLineSpacingFactor = m_dLineSpace / (m_dCharHeight * LINE_HEIGHT_PER_CHAR_HEIGHT);
}

double MTextData::getCharHeight() const
{
    return m_dCharHeight;
}

void MTextData::setCharHeight(double height)
{
    m_dCharHeight = height;
    m_dLineSpace = m_dLineSpacingFactor * m_dCharHeight * LINE_HEIGHT_PER_CHAR_HEIGHT;
}

EMTextMode MTextData::getJustification() const
{
    return m_eJustification;
}

void MTextData::setJustification(EMTextMode justification)
{
    m_eJustification = justification;
}

double MTextData::getDefineWidth() const
{
    return m_dDefineWidth;
}

void MTextData::setDefineWidth(double width)
{
    m_dDefineWidth = width;
}

double MTextData::getDefineHeight() const
{
    return m_dDefineHeight;
}

void MTextData::setDefineHeight(double height)
{
    m_dDefineHeight = height;
}

EUpdateMode MTextData::getUpdateMode() const
{
    return m_updateMode;
}

void MTextData::setUpdateMode(EUpdateMode updateMode)
{
    m_updateMode = updateMode;
}
