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

/// @file TextData.cpp
/// @brief 单行文字数据类实现

#include "TextData.h"

#include <cmath>

#include "DmTextStyle.h"
#include "GeInterop.h"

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

TextData::TextData()
    : m_strTextString("")
    , m_textStyleId()
    , m_dAngle(0.0)
    , m_position(GePoint3d::origin())
    , m_alignment(GePoint3d::origin())
    , m_eTextHorzMode(ETextHorzMode::kTextLeft)
    , m_eTextVertMode(ETextVertMode::kTextTop)
    , m_dTextHeight(2.5)
    , m_updateMode(EUpdateMode::Update)
{
}

TextData::TextData(const DmVector& insertionPoint,
                   double height,
                   ETextVertMode valign,
                   ETextHorzMode halign,
                   const QString& text,
                   DmTypedId<DmTextStyle> styleId,
                   double angle,
                   EUpdateMode updateMode)
    : m_strTextString(text)
    , m_textStyleId(styleId)
    , m_dAngle(angle)
    , m_position(toGePoint3d(insertionPoint))
    , m_alignment(GePoint3d::origin())
    , m_elevation(insertionPoint.valid ? insertionPoint.z : 0.0)
    , m_eTextHorzMode(halign)
    , m_eTextVertMode(valign)
    , m_dTextHeight(height)
    , m_updateMode(updateMode)
{
}

TextData::TextData(const DmVector& insertionPoint,
                   double height,
                   ETextVertMode valign,
                   ETextHorzMode halign,
                   const QString& text,
                   DmTextStyle* style,
                   double angle,
                   EUpdateMode updateMode)
    : m_strTextString(text)
    , m_textStyleId(style ? DmTypedId<DmTextStyle>(style->getId()) : DmTypedId<DmTextStyle>{})
    , m_dAngle(angle)
    , m_position(toGePoint3d(insertionPoint))
    , m_alignment(GePoint3d::origin())
    , m_elevation(insertionPoint.valid ? insertionPoint.z : 0.0)
    , m_eTextHorzMode(halign)
    , m_eTextVertMode(valign)
    , m_dTextHeight(height)
    , m_updateMode(updateMode)
{
}

void TextData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}

QString TextData::getTextString() const
{
    return m_strTextString;
}

void TextData::setTextString(const QString& strTextString)
{
    m_strTextString = strTextString;
}

DmTypedId<DmTextStyle> TextData::textStyleId() const noexcept
{
    return m_textStyleId;
}

void TextData::setTextStyleId(DmTypedId<DmTextStyle> styleId) noexcept
{
    m_textStyleId = styleId;
}

DmTextStyle* TextData::getTextStyle() const
{
    return m_textStyleId.get();
}

void TextData::setTextStyle(DmTextStyle* pStyle)
{
    m_textStyleId = pStyle ? DmTypedId<DmTextStyle>(pStyle->getId()) : DmTypedId<DmTextStyle>{};
}

double TextData::getAngle() const
{
    return m_dAngle;
}

void TextData::setAngle(const double& dAngle)
{
    m_dAngle = dAngle;
}

DmVector TextData::getPosition() const
{
    return toDmVector(m_position);
}

void TextData::setPosition(const DmVector& pt)
{
    m_position = toGePoint3d(pt);
}

DmVector TextData::getAlignment() const
{
    return toDmVector(m_alignment);
}

void TextData::setAlignment(const DmVector& pt)
{
    m_alignment = toGePoint3d(pt);
}

ETextHorzMode TextData::getTextHorzMode() const
{
    return m_eTextHorzMode;
}

void TextData::setTextHorzMode(ETextHorzMode eTextHorzMode)
{
    m_eTextHorzMode = eTextHorzMode;
}

ETextVertMode TextData::getTextVertMode() const
{
    return m_eTextVertMode;
}

void TextData::setTextVertMode(ETextVertMode eTextVertMode)
{
    m_eTextVertMode = eTextVertMode;
}

double TextData::getTextHeight() const
{
    return m_dTextHeight;
}

void TextData::setTextHeight(const double& dHeight)
{
    m_dTextHeight = dHeight;
}

EUpdateMode TextData::getUpdateMode() const
{
    return m_updateMode;
}

void TextData::setUpdateMode(EUpdateMode updateMode)
{
    m_updateMode = updateMode;
}

bool TextData::getUpsideDown() const
{
    return m_bUpsideDown;
}

void TextData::setUpsideDown(const bool& upsideDown)
{
    m_bUpsideDown = upsideDown;
}

bool TextData::getReverseDirection() const
{
    return m_bReverseDirection;
}

void TextData::setReverseDirection(const bool& reverseDirection)
{
    m_bReverseDirection = reverseDirection;
}

double TextData::getWidthFactor() const
{
    return m_dWidthFactor;
}

void TextData::setWidthFactor(const double& widthFactor)
{
    m_dWidthFactor = widthFactor;
}

double TextData::getSlashAngle() const
{
    return m_dSlashAngle;
}

void TextData::setSlashAngle(const double& slashAngle)
{
    m_dSlashAngle = slashAngle;
}

ETextMode TextData::getTextMode() const
{
    return HVToAlignment(m_eTextHorzMode, m_eTextVertMode);
}

void TextData::setTextMode(const ETextMode& align)
{
    ETextHorzMode hAlign;
    ETextVertMode vAlign;
    AlignmentToHV(align, hAlign, vAlign);
    setTextHorzMode(hAlign);
    setTextVertMode(vAlign);
}

ETextMode TextData::HVToAlignment(ETextHorzMode hAlign, ETextVertMode vAlign)
{
    ETextMode align = ETextMode::kTextLeft;
    if (vAlign == ETextVertMode::kTextBase)
    {
        if (hAlign == ETextHorzMode::kTextLeft)
        {
            align = ETextMode::kTextLeft;
        }
        else if (hAlign == ETextHorzMode::kTextCenter)
        {
            align = ETextMode::kTextCenter;
        }
        else if (hAlign == ETextHorzMode::kTextRight)
        {
            align = ETextMode::kTextRight;
        }
        else if (hAlign == ETextHorzMode::kTextAlign)
        {
            align = ETextMode::kTextAligned;
        }
        else if (hAlign == ETextHorzMode::kTextMid)
        {
            align = ETextMode::kTextMiddle;
        }
        else if (hAlign == ETextHorzMode::kTextFit)
        {
            align = ETextMode::kTextFit;
        }
    }
    else if (vAlign == ETextVertMode::kTextTop)
    {
        if (hAlign == ETextHorzMode::kTextLeft)
        {
            align = ETextMode::kTextTopLeft;
        }
        else if (hAlign == ETextHorzMode::kTextCenter)
        {
            align = ETextMode::kTextTopCenter;
        }
        else if (hAlign == ETextHorzMode::kTextRight)
        {
            align = ETextMode::kTextTopRight;
        }
    }
    else if (vAlign == ETextVertMode::kTextVertMid)
    {
        if (hAlign == ETextHorzMode::kTextLeft)
        {
            align = ETextMode::kTextMiddleLeft;
        }
        else if (hAlign == ETextHorzMode::kTextCenter)
        {
            align = ETextMode::kTextMiddleCenter;
        }
        else if (hAlign == ETextHorzMode::kTextRight)
        {
            align = ETextMode::kTextMiddleRight;
        }
    }
    else if (vAlign == ETextVertMode::kTextBottom)
    {
        if (hAlign == ETextHorzMode::kTextLeft)
        {
            align = ETextMode::kTextBottomLeft;
        }
        else if (hAlign == ETextHorzMode::kTextCenter)
        {
            align = ETextMode::kTextBottomCenter;
        }
        else if (hAlign == ETextHorzMode::kTextRight)
        {
            align = ETextMode::kTextBottomRight;
        }
    }
    return align;
}

void TextData::AlignmentToHV(ETextMode align, ETextHorzMode& hAlign, ETextVertMode& vAlign)
{
    hAlign = ETextHorzMode::kTextLeft;
    vAlign = ETextVertMode::kTextBase;
    switch (align)
    {
    case ETextMode::kTextLeft:
        hAlign = ETextHorzMode::kTextLeft;
        vAlign = ETextVertMode::kTextBase;
        break;
    case ETextMode::kTextCenter:
        hAlign = ETextHorzMode::kTextCenter;
        vAlign = ETextVertMode::kTextBase;
        break;
    case ETextMode::kTextRight:
        hAlign = ETextHorzMode::kTextRight;
        vAlign = ETextVertMode::kTextBase;
        break;
    case ETextMode::kTextAligned:
        hAlign = ETextHorzMode::kTextAlign;
        vAlign = ETextVertMode::kTextBase;
        break;
    case ETextMode::kTextMiddle:
        hAlign = ETextHorzMode::kTextMid;
        vAlign = ETextVertMode::kTextBase;
        break;
    case ETextMode::kTextFit:
        hAlign = ETextHorzMode::kTextFit;
        vAlign = ETextVertMode::kTextBase;
        break;
    case ETextMode::kTextTopLeft:
        hAlign = ETextHorzMode::kTextLeft;
        vAlign = ETextVertMode::kTextTop;
        break;
    case ETextMode::kTextTopCenter:
        hAlign = ETextHorzMode::kTextCenter;
        vAlign = ETextVertMode::kTextTop;
        break;
    case ETextMode::kTextTopRight:
        hAlign = ETextHorzMode::kTextRight;
        vAlign = ETextVertMode::kTextTop;
        break;
    case ETextMode::kTextMiddleLeft:
        hAlign = ETextHorzMode::kTextLeft;
        vAlign = ETextVertMode::kTextVertMid;
        break;
    case ETextMode::kTextMiddleCenter:
        hAlign = ETextHorzMode::kTextCenter;
        vAlign = ETextVertMode::kTextVertMid;
        break;
    case ETextMode::kTextMiddleRight:
        hAlign = ETextHorzMode::kTextRight;
        vAlign = ETextVertMode::kTextVertMid;
        break;
    case ETextMode::kTextBottomLeft:
        hAlign = ETextHorzMode::kTextLeft;
        vAlign = ETextVertMode::kTextBottom;
        break;
    case ETextMode::kTextBottomCenter:
        hAlign = ETextHorzMode::kTextCenter;
        vAlign = ETextVertMode::kTextBottom;
        break;
    case ETextMode::kTextBottomRight:
        hAlign = ETextHorzMode::kTextRight;
        vAlign = ETextVertMode::kTextBottom;
        break;
    default:
        break;
    }
}
