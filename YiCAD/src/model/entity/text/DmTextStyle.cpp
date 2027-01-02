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
#include "DmFont.h"
#include "DmCharTemplate.h"
#include "DmChar.h"
#include "DmPolyline.h"
#include "DmCircle.h"
#include "DmEllipse.h"
#include "DmFontList.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "DmSettings.h"
#include "DmText.h"
#include "DmMemento.h"
#include "IDmFiler.h"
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
    m_data->pAsciiFont = nullptr;
    m_data->pBigFont = nullptr;
    m_data->pSysFont = DMFONTLIST->requestSysFont(DEFAULT_FONT_FAMILY_NAME, DEFAULT_FONT_FAMILY_BOLD, DEFAULT_FONT_FAMILY_ITALIC);
    m_data->slashAngle = DEFAULT_SLASH_ANGLE;
    m_data->sysFontFamily = DEFAULT_FONT_FAMILY_NAME;
    m_data->isSysFontBold = false;
    m_data->isSysFontItalic = false;
    m_data->widhFactor = DEFAULT_WIDTH_FACTOR;
    if (!m_data->pSysFont)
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

DmCharTemplate* DmTextStyle::findLetterTemplate(QString& letter, bool getDefaultIfNotFound)
{
    DmCharTemplate* charTemplate = nullptr;
    // 根据文字样式的字体查找文字模板
    if (m_data->isSystemFont)
    {
        if (m_data->pSysFont != nullptr)
        {
            charTemplate = m_data->pSysFont->findLetter(letter);
        }
    }
    else
    {
        if (m_data->pAsciiFont != nullptr)
        {
            charTemplate = m_data->pAsciiFont->findLetter(letter);
            if (m_data->isUseBigfont && charTemplate == nullptr)
            {
                if (m_data->pBigFont != nullptr)
                {
                    charTemplate = m_data->pBigFont->findLetter(letter);
                }
            }
        }
    }

    if (charTemplate != nullptr)
    {
        return charTemplate;
    }

    // 上面的方法没有获得文字，查找配置的字体文件
    if (getDefaultIfNotFound)
    {
        QString fontName = DmFont::getPredefineFontNameOfLetter(letter);
        if (fontName.isEmpty()) // 没有配置该语言的文字，一般不会发生，生成问号
        {
            auto defStyle = DmTextStyleTable::getDefaultStyle();
            if (defStyle != nullptr)
            {
                letter = QChar(0x003F); // "?"字符
                return defStyle->findLetterTemplate(letter, false);
            }
        }
        else
        {
            DmFont* font = DMFONTLIST->requestFont(fontName);
            if (font != nullptr)
            {
                return font->findLetter(letter);
            }
        }
    }

    return nullptr;
}

std::unique_ptr<DmChar> DmTextStyle::findOrCreateLetter(QString& letter, const double& widthFactor, const bool& getDefaultIfNotFound)
{
    DmCharTemplate* charTemplate = findLetterTemplate(letter, getDefaultIfNotFound);
    if (charTemplate != nullptr)
    {
        return charTemplate->generateChar(widthFactor, getDataConstPtr()->slashAngle);
    }
    return nullptr;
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
    TextData data(GePoint3d::kOrigin, 1.0, ETextVertMode::kTextVertMid, ETextHorzMode::kTextCenter, QString::fromLocal8Bit("abc测试"), const_cast<DmTextStyle*>(this), 0.0);
    data.setUpsideDown(m_data->isUpsideDown);
    data.setReverseDirection(m_data->isReverseDirection);
    data.setWidthFactor(m_data->widhFactor);
    data.setSlashAngle(m_data->slashAngle);
    DmText* text = new DmText(nullptr, data);
    text->updateWithStyle(const_cast<DmTextStyle*>(this));
    previewContainer->addEntity(text);
}

void DmTextStyle::filerOut(IDmFiler& filer) const
{
    DmSymbolTableRecord::filerOut(filer);

    const DmTextStyleData data = this->getData();
    QString bigFontFileName;
    QString asciiFontFileName;
    QString sysFontFileName;
    QString sysFontName;
    bool sysFontBold = data.isSysFontBold;
    bool sysFontItalic = data.isSysFontItalic;

    if (data.pBigFont != nullptr)
    {
        bigFontFileName = data.pBigFont->getFileName();
    }
    if (data.pAsciiFont != nullptr)
    {
        asciiFontFileName = data.pAsciiFont->getFileName();
    }
    if (data.pSysFont != nullptr)
    {
        sysFontFileName = data.pSysFont->getFileName();
        sysFontName = data.sysFontFamily;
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
    filer.writeDouble(data.widhFactor);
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
    styleData.pAsciiFont = nullptr;
    styleData.pBigFont = nullptr;
    styleData.pSysFont = nullptr;
    styleData.invalidAsciiFont.clear();
    styleData.invalidBigFont.clear();
    styleData.invalidSysFontFamily.clear();
    styleData.isSystemFont = isSystemFont;
    styleData.isUseBigfont = isUseBigfont;
    styleData.isSysFontBold = sysFontBold;
    styleData.isSysFontItalic = sysFontItalic;
    styleData.sysFontFamily = fontName;

    if (!bigFontName.isEmpty())
    {
        if (!bigFontName.toLower().endsWith(SHX_POST))
        {
            bigFontName.append(SHX_POST);
        }
        if (DmFont* pBigFont = DMFONTLIST->requestFont(bigFontName, false))
        {
            styleData.pBigFont = pBigFont;
        }
        else
        {
            styleData.invalidBigFont = bigFontName;
        }
    }

    if (isSystemFont && !fontName.isEmpty())
    {
        const QString fontLower = fontName.toLower();
        static const std::map<QString, QString> kConvertMap{
            {QStringLiteral("simsun"), QStringLiteral("宋体")},
            {QStringLiteral("simhei"), QStringLiteral("黑体")},
            {QStringLiteral("nsimsun"), QStringLiteral("新宋体")}
        };
        const auto it = kConvertMap.find(fontLower);
        if (it != kConvertMap.end())
        {
            fontName = it->second;
            styleData.sysFontFamily = fontName;
        }
        if (DmFont* pFont = DMFONTLIST->requestSysFont(fontName, sysFontBold, sysFontItalic))
        {
            styleData.pSysFont = pFont;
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
        if (DmFont* asciiFont = DMFONTLIST->requestFont(asciiFontFileName))
        {
            styleData.pAsciiFont = asciiFont;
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
    styleData.widhFactor = widthFactor;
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
