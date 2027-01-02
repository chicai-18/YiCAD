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


/// @file DmTextStyle.cpp
/// @brief 文字样式类实现，定义文字的字体、高度、宽度因子等属性

#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DmFontManager.h"
#include "DmFontList.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "DmSettings.h"
#include "DmText.h"
#include "DmMemento.h"
#include "IDmFiler.h"
#include "IDmFont.h"
#include <cassert>
#include <ostream>

TYPESYSTEM_SOURCE(DmTextStyle, DmSymbolTableRecord, 0)

namespace
{
using DmTextStyleMemento = DmDataMemento<DmObjectBaseState, DmTextStyleData>;
}  // namespace

std::unique_ptr<IDmMemento> DmTextStyle::captureMemento() const
{
    return std::make_unique<DmTextStyleMemento>(
        captureObjectBase(),
        m_data ? *m_data : DmTextStyleData());
}

void DmTextStyle::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmTextStyleMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    if (!m_data)
    {
        m_data = std::make_shared<DmTextStyleData>();
    }
    swapObjectBase(m->base);
    std::swap(*m_data, m->data);
    notifyOwnerNameChanged();
    bumpRevision();
}

DmTextStyle::DmTextStyle()
{
    m_data = std::shared_ptr<DmTextStyleData>(new DmTextStyleData());
}

DmTextStyle::DmTextStyle(const DmTextStyleData& data)
{
    m_data = std::shared_ptr<DmTextStyleData>(new DmTextStyleData(data));
}

DmTextStyle::DmTextStyle(const DmTextStyle& temp, const QString name)
    : DmSymbolTableRecord(temp)
{
    auto data = new DmTextStyleData(*temp.m_data);
    m_data = std::shared_ptr<DmTextStyleData>(data);
    resetId();
    m_data->name = name;
}

DmTextStyle::DmTextStyle(const QString& name)
{
    m_data = std::shared_ptr<DmTextStyleData>(new DmTextStyleData());
    m_data->defaultHeight = DEFAULT_TEXT_HEIGHT;
    m_data->isReverseDirection = false;
    m_data->isSystemFont = true;
    m_data->isUpsideDown = false;
    m_data->isUseBigfont = false;
    m_data->isVertical = false;
    m_data->name = name;
    m_data->slashAngle = DEFAULT_SLASH_ANGLE;
    m_data->sysFontFamily = DEFAULT_FONT_FAMILY_NAME;
    m_data->isSysFontBold = DEFAULT_FONT_FAMILY_BOLD;
    m_data->isSysFontItalic = DEFAULT_FONT_FAMILY_ITALIC;
    m_data->widthFactor = DEFAULT_WIDTH_FACTOR;

    if (IDmFont* font = DmFontManager::instance().requestSystemFont(
            DEFAULT_FONT_FAMILY_NAME, DEFAULT_FONT_FAMILY_BOLD, DEFAULT_FONT_FAMILY_ITALIC, true))
    {
        m_data->sysFontFileName = font->descriptor().fileName;
        m_data->sysFontFaceIndex = font->descriptor().faceIndex;
    }
    else
    {
        m_data->invalidSysFontFamily = DEFAULT_FONT_FAMILY_NAME;
    }
}

DmTextStyle* DmTextStyle::clone() const
{
    auto cloned = new DmTextStyle(*this);
    cloned->m_data = std::shared_ptr<DmTextStyleData>(new DmTextStyleData(*m_data));
    return cloned;
}

IDmFont* DmTextStyle::resolvePrimaryFont(DmFontManager* fontManager) const
{
    if (!m_data)
    {
        return nullptr;
    }
    return m_data->isSystemFont ? resolveSystemFont(fontManager) : resolveAsciiFont(fontManager);
}

IDmFont* DmTextStyle::resolveSystemFont(DmFontManager* fontManager) const
{
    if (!m_data || !m_data->isSystemFont || !m_data->invalidSysFontFamily.isEmpty())
    {
        return nullptr;
    }
    DmFontManager& fm = fontManager ? *fontManager : DmFontManager::instance();
    if (!m_data->sysFontFamily.isEmpty())
    {
        if (IDmFont* font = fm.requestSystemFont(
                m_data->sysFontFamily, m_data->isSysFontBold, m_data->isSysFontItalic, true))
        {
            return font;
        }
    }
    if (!m_data->sysFontFileName.isEmpty())
    {
        return fm.requestFontByFile(m_data->sysFontFileName, m_data->sysFontFaceIndex, false);
    }
    return nullptr;
}

IDmFont* DmTextStyle::resolveAsciiFont(DmFontManager* fontManager) const
{
    if (!m_data || m_data->isSystemFont || !m_data->invalidAsciiFont.isEmpty() || m_data->asciiFontFileName.isEmpty())
    {
        return nullptr;
    }
    DmFontManager& fm = fontManager ? *fontManager : DmFontManager::instance();
    return fm.requestFontByFile(m_data->asciiFontFileName, 0, false);
}

IDmFont* DmTextStyle::resolveBigFont(DmFontManager* fontManager) const
{
    if (!m_data || m_data->isSystemFont || !m_data->isUseBigfont
        || !m_data->invalidBigFont.isEmpty() || m_data->bigFontFileName.isEmpty())
    {
        return nullptr;
    }
    DmFontManager& fm = fontManager ? *fontManager : DmFontManager::instance();
    return fm.requestFontByFile(m_data->bigFontFileName, 0, false);
}

QString DmTextStyle::resolvedPrimaryFontFileName(DmFontManager* fontManager) const
{
    if (!m_data)
    {
        return QString();
    }
    if (m_data->isSystemFont)
    {
        if (!m_data->invalidSysFontFamily.isEmpty())
        {
            return m_data->invalidSysFontFamily;
        }
        if (!m_data->sysFontFileName.isEmpty())
        {
            return m_data->sysFontFileName;
        }
        if (IDmFont* font = resolveSystemFont(fontManager))
        {
            return font->descriptor().fileName;
        }
        return QString();
    }
    return !m_data->invalidAsciiFont.isEmpty() ? m_data->invalidAsciiFont : m_data->asciiFontFileName;
}

QString DmTextStyle::resolvedBigFontFileName() const
{
    if (!m_data)
    {
        return QString();
    }
    return !m_data->invalidBigFont.isEmpty() ? m_data->invalidBigFont : m_data->bigFontFileName;
}

DmFont* DmTextStyle::legacySysFont() const
{
    if (!m_data || !m_data->isSystemFont || !m_data->invalidSysFontFamily.isEmpty())
    {
        return nullptr;
    }
    if (!m_data->sysFontFileName.isEmpty())
    {
        if (DmFont* font = DMFONTLIST->requestFont(m_data->sysFontFileName, false))
        {
            return font;
        }
    }
    if (IDmFont* resolved = resolveSystemFont())
    {
        const QString fileName = resolved->descriptor().fileName;
        if (!fileName.isEmpty())
        {
            if (DmFont* font = DMFONTLIST->requestFont(fileName, false))
            {
                return font;
            }
        }
    }
    if (!m_data->sysFontFamily.isEmpty())
    {
        return DMFONTLIST->requestSysFont(m_data->sysFontFamily, m_data->isSysFontBold, m_data->isSysFontItalic);
    }
    return nullptr;
}

DmFont* DmTextStyle::legacyAsciiFont() const
{
    if (!m_data || m_data->isSystemFont || !m_data->invalidAsciiFont.isEmpty() || m_data->asciiFontFileName.isEmpty())
    {
        return nullptr;
    }
    return DMFONTLIST->requestFont(m_data->asciiFontFileName, false);
}

DmFont* DmTextStyle::legacyBigFont() const
{
    if (!m_data || m_data->isSystemFont || !m_data->isUseBigfont
        || !m_data->invalidBigFont.isEmpty() || m_data->bigFontFileName.isEmpty())
    {
        return nullptr;
    }
    return DMFONTLIST->requestFont(m_data->bigFontFileName, false);
}

double DmTextStyle::getValidDefaultHeight() const
{
    if (m_data->defaultHeight == 0.0)
    {
        return DEFAULT_TEXT_HEIGHT;
    }
    return m_data->defaultHeight;
}

QString DmTextStyle::name() const
{
    return m_data ? m_data->name : QString();
}

DmTextStyleData DmTextStyle::getData() const
{
    return *m_data;
}

void DmTextStyle::setData(const DmTextStyleData& data)
{
    m_data.reset(new DmTextStyleData(data));
    notifyOwnerNameChanged();
}

const DmTextStyleData* DmTextStyle::getDataConstPtr() const
{
    return m_data.get();
}

bool DmTextStyle::isStandard() const
{
    return DEFAULT_TEXTSTYLE_NAME == name();
}

bool DmTextStyle::isValid() const
{
    if (m_data->isSystemFont)
    {
        return m_data->invalidSysFontFamily.isEmpty();
    }
    else if (m_data->isUseBigfont)
    {
        return m_data->invalidAsciiFont.isEmpty() && m_data->invalidBigFont.isEmpty();
    }
    else
    {
        return m_data->invalidAsciiFont.isEmpty();
    }
}

void DmTextStyle::getPreview(DmEntityGroup* previewContainer) const
{
    previewContainer->clear();
    TextData data(GePoint3d::kOrigin, 1.0, ETextVertMode::kTextVertMid, ETextHorzMode::kTextCenter, QStringLiteral("abc测试"), const_cast<DmTextStyle*>(this), 0.0);
    data.setUpsideDown(m_data->isUpsideDown);
    data.setReverseDirection(m_data->isReverseDirection);
    data.setWidthFactor(m_data->widthFactor);
    data.setSlashAngle(m_data->slashAngle);
    DmText* text = new DmText(nullptr, data);
    text->updateWithStyle(const_cast<DmTextStyle*>(this));
    previewContainer->addEntity(text);
}

void DmTextStyle::filerOut(IDmFiler& filer) const
{
    DmSymbolTableRecord::filerOut(filer);

    const DmTextStyleData data = this->getData();
    QString bigFontFileName = data.bigFontFileName;
    QString asciiFontFileName = data.asciiFontFileName;
    QString sysFontFileName = data.isSystemFont ? data.sysFontFileName : QString();
    QString sysFontName = data.isSystemFont ? data.sysFontFamily : QString();
    const bool sysFontBold = data.isSysFontBold;
    const bool sysFontItalic = data.isSysFontItalic;

    if (data.isSystemFont && sysFontFileName.isEmpty() && data.invalidSysFontFamily.isEmpty())
    {
        if (IDmFont* resolved = resolveSystemFont())
        {
            sysFontFileName = resolved->descriptor().fileName;
        }
    }

    if (!data.invalidAsciiFont.isEmpty())
    {
        asciiFontFileName = data.invalidAsciiFont;
    }
    if (!data.invalidBigFont.isEmpty())
    {
        bigFontFileName = data.invalidBigFont;
    }
    if (!data.invalidSysFontFamily.isEmpty())
    {
        sysFontFileName = data.invalidSysFontFamily;
        sysFontName = data.sysFontFamily;
    }

    filer.writeBool(data.isSystemFont);
    filer.writeBool(data.isUseBigfont);
    filer.writeQString(asciiFontFileName);
    filer.writeQString(bigFontFileName);
    filer.writeQString(sysFontFileName);
    filer.writeQString(sysFontName);
    filer.writeBool(sysFontBold);
    filer.writeBool(sysFontItalic);
    filer.writeBool(data.isReverseDirection);
    filer.writeBool(data.isUpsideDown);
    filer.writeBool(data.isVertical);
    filer.writeDouble(data.slashAngle);
    filer.writeDouble(data.defaultHeight);
    filer.writeDouble(data.widthFactor);
}

void DmTextStyle::filerIn(IDmFiler& filer)
{
    if (!m_data)
    {
        m_data = std::make_shared<DmTextStyleData>();
    }
    DmSymbolTableRecord::filerIn(filer);

    const bool isSystemFont = filer.readBool();
    const bool isUseBigfont = filer.readBool();
    QString asciiFontFileName = filer.readQString();
    QString bigFontName = filer.readQString();
    QString sysFontFileName = filer.readQString();
    QString fontName = filer.readQString();
    const bool sysFontBold = filer.readBool();
    const bool sysFontItalic = filer.readBool();
    const bool isBackward = filer.readBool();
    const bool isUpsidedown = filer.readBool();
    const bool isVertical = filer.readBool();
    const double obliquingAngle = filer.readDouble();
    const double textSize = filer.readDouble();
    const double widthFactor = filer.readDouble();

    DmTextStyleData styleData = getData();
    styleData.sysFontFileName.clear();
    styleData.sysFontFaceIndex = 0;
    styleData.asciiFontFileName.clear();
    styleData.bigFontFileName.clear();
    styleData.invalidAsciiFont.clear();
    styleData.invalidBigFont.clear();
    styleData.invalidSysFontFamily.clear();
    styleData.isSystemFont = isSystemFont;
    styleData.isUseBigfont = isUseBigfont;
    styleData.isSysFontBold = sysFontBold;
    styleData.isSysFontItalic = sysFontItalic;
    styleData.sysFontFamily = fontName;

    DmFontManager& fm = DmFontManager::instance();

    if (!bigFontName.isEmpty())
    {
        if (!bigFontName.toLower().endsWith(SHX_POST))
        {
            bigFontName.append(SHX_POST);
        }
        if (IDmFont* pBigFont = fm.requestFontByFile(bigFontName, 0, false))
        {
            styleData.bigFontFileName = pBigFont->descriptor().fileName;
        }
        else
        {
            styleData.invalidBigFont = bigFontName;
        }
    }

    if (isSystemFont && (!fontName.isEmpty() || !sysFontFileName.isEmpty()))
    {
        IDmFont* pFont = nullptr;
        if (!fontName.isEmpty())
        {
            pFont = fm.requestSystemFont(fontName, sysFontBold, sysFontItalic, true);
        }
        if (!pFont && !sysFontFileName.isEmpty())
        {
            pFont = fm.requestFontByFile(sysFontFileName, 0, false);
        }
        if (pFont)
        {
            styleData.sysFontFileName = pFont->descriptor().fileName;
            styleData.sysFontFaceIndex = pFont->descriptor().faceIndex;
            if (styleData.sysFontFamily.isEmpty())
            {
                styleData.sysFontFamily = pFont->descriptor().familyName;
            }
        }
        else
        {
            styleData.invalidSysFontFamily = sysFontFileName.isEmpty() ? fontName : sysFontFileName;
        }
    }
    else if (!asciiFontFileName.isEmpty())
    {
        if (!asciiFontFileName.toLower().endsWith(SHX_POST))
        {
            asciiFontFileName += SHX_POST;
        }
        if (IDmFont* asciiFont = fm.requestFontByFile(asciiFontFileName, 0, false))
        {
            styleData.asciiFontFileName = asciiFont->descriptor().fileName;
        }
        else
        {
            styleData.invalidAsciiFont = asciiFontFileName;
        }
    }

    styleData.isReverseDirection = isBackward;
    styleData.isUpsideDown = isUpsidedown;
    styleData.isVertical = isVertical;
    styleData.slashAngle = obliquingAngle;
    styleData.defaultHeight = textSize;
    styleData.widthFactor = widthFactor;
    this->setData(styleData);
}

void DmTextStyle::setName(const QString& name)
{
    if (!m_data)
    {
        m_data = std::make_shared<DmTextStyleData>();
    }
    m_data->name = name;
    notifyOwnerNameChanged();
}
