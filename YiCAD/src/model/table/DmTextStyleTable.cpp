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

/// @file DmTextStyleTable.cpp
/// @brief 文字样式表实现

#include "DmTextStyleTable.h"

#include "DmChangeSet.h"
#include "DmFont.h"
#include "DmFontList.h"
#include "TextConsts.h"

std::unique_ptr<DmTextStyle> DmTextStyleTable::g_defaultStyle;
bool DmTextStyleTable::g_defaultStyleInit = false;

void DmTextStyleTable::setDocument(DmDocument* pDoc)
{
    DmSymbolTable<DmTextStyle>::setDocument(pDoc);
    addMissingDefaults();
}

void DmTextStyleTable::notifyTableChanged() const
{
    docTouchTable(DmSymbolTableKind::TextStyle);
}

void DmTextStyleTable::addMissingDefaults()
{
    DmTextStyle* pStandardStyle = find(DEFAULT_TEXTSTYLE_NAME);
    if (!pStandardStyle)
    {
        pStandardStyle = new DmTextStyle(DEFAULT_TEXTSTYLE_NAME);
        pStandardStyle->setDocument(m_pDoc);
        pStandardStyle->setReserved(true);
        add_direct(pStandardStyle);
    }
    else
    {
        pStandardStyle->setReserved(true);
    }
    if (!getActive())
    {
        activate_direct(pStandardStyle);
    }
}

DmTextStyle* DmTextStyleTable::getDefaultStyle()
{
    initDefaultStyle();
    return g_defaultStyle.get();
}

void DmTextStyleTable::initDefaultStyle()
{
    if (isDefaultStyleInit())
    {
        return;
    }
    g_defaultStyleInit = true;
    DmTextStyleData styleData;
    styleData.pSysFont = DMFONTLIST->requestSysFont(
        DEFAULT_FONT_FAMILY_NAME, DEFAULT_FONT_FAMILY_BOLD, DEFAULT_FONT_FAMILY_ITALIC);
    if (styleData.pSysFont == nullptr)
    {
        return;
    }
    styleData.defaultHeight = DEFAULT_TEXT_HEIGHT;
    styleData.isReverseDirection = false;
    styleData.isSystemFont = false;
    styleData.isUpsideDown = false;
    styleData.isUseBigfont = false;
    styleData.isVertical = false;
    styleData.name = QStringLiteral("defaultTextStyle");
    styleData.pBigFont = nullptr;
    styleData.pSysFont = nullptr;
    styleData.slashAngle = DEFAULT_SLASH_ANGLE;
    styleData.sysFontFamily = DEFAULT_FONT_FAMILY_NAME;
    styleData.isSysFontBold = DEFAULT_FONT_FAMILY_BOLD;
    styleData.isSysFontItalic = DEFAULT_FONT_FAMILY_ITALIC;
    styleData.widhFactor = DEFAULT_WIDTH_FACTOR;

    g_defaultStyle = std::make_unique<DmTextStyle>(styleData);
}

bool DmTextStyleTable::isDefaultStyleInit()
{
    return g_defaultStyleInit;
}
