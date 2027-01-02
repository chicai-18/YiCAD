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

/// @file ModifyExplodeCommand.cpp
/// @brief 分解命令的实现；分解逻辑原样来自 ActionModifyExplode

#include "ModifyExplodeCommand.h"

#include "ModifyCommands.h"

#include "DmArc.h"
#include "DmBlockReference.h"
#include "DmChar.h"
#include "DmCharTemplate.h"
#include "DmCustomEntity.h"
#include "DmDocument.h"
#include "DmFont.h"
#include "DmFontList.h"
#include "DmLine.h"
#include "DmMText.h"
#include "DmMTextLine.h"
#include "DmMTextParagraph.h"
#include "DmPolyline.h"
#include "DmProxyEntity.h"
#include "DmText.h"
#include "EntityTable.h"
#include "GeometryMethods.h"
#include "HostUiService.h"
#include "ProxyPermissions.h"
#include "SelectionSet.h"
#include "Transaction.h"

namespace
{
    /// @brief 多行文字分解时创建新文字样式的名称前缀
    const QString MTEXT_EXPLODE_STYLE_PREFIX = "MTX_";

    /// @brief 新文字样式起始编号
    constexpr int MTEXT_EXPLODE_STYLE_START_NUM = 2;
}

bool ModifyExplodeCommand::onSelectionReady()
{
    explode(true);
    finish();
    return true;
}

/// @brief 执行分解操作
/// @param [in] remove 是否在分解后删除原实体
/// @return 分解成功返回true，否则返回false
bool ModifyExplodeCommand::explode(const bool remove)
{
    auto entTable = document()->activeSpace();

    std::vector<DmEntity*> toExplode;
    for (auto e : selection()->entities())
    {
        if (e->isLocked())
            continue;
        toExplode.emplace_back(e);
    }

    if (toExplode.empty())
    {
        HOSTUISERVICE->updateMouseWidget(tr("No entity explode."), tr("Back"));
        return false;
    }

    Transaction t(tr("Explode").toStdString(), document());
    t.start();

    std::vector<DmEntity*> entsToRemove;
    std::vector<DmEntity*> subEntities;
    int keptProxies = 0;    ///< 炸开了、但不允许删除而留着的代理

    for (auto e : toExplode)
    {
        DmLayer* layer = e->getLayer();
        DmPen pen = e->getPen(false);
        const Type eType = e->getTypeId();

        // 自定义实体、块参照与多段线统一通过 explode() 产出独占所有权的子实体
        if (e->isDerivedFrom(DmCustomEntity::getClassTypeId()))
        {
            std::vector<std::unique_ptr<DmEntity>> parts;
            e->explode(parts);
            for (auto& part : parts)
            {
                subEntities.emplace_back(part.release());
            }
            if (DmProxyEntity::allows(e, DmProxyFlags::Erase))
            {
                entsToRemove.emplace_back(e);
            }
            else
            {
                ++keptProxies;
            }
        }
        // 分解块参照为子实体
        else if (eType == DmBlockReference::getClassTypeId())
        {
            std::vector<std::unique_ptr<DmEntity>> parts;
            e->explode(parts);
            for (auto& part : parts)
            {
                part->setLayer(layer);
                part->setPen(pen);
                subEntities.emplace_back(part.release());
            }
            entsToRemove.emplace_back(e);
        }
        // 分解多段线为直线/圆弧段
        else if (eType == DmPolyline::getClassTypeId())
        {
            std::vector<std::unique_ptr<DmEntity>> parts;
            e->explode(parts);
            for (auto& part : parts)
            {
                part->setLayer(layer);
                part->setPen(pen);
                subEntities.emplace_back(part.release());
            }
            entsToRemove.emplace_back(e);
        }
        // 分解多行文字为单行文字
        else if (eType == DmMText::getClassTypeId())
        {
            DmMText* text = static_cast<DmMText*>(e);
            explodeMTextIntoLetters(text, subEntities);
            entsToRemove.emplace_back(e);
        }
        // 标注和其他类型暂不支持分解
    }

    const std::size_t explodedCount = entsToRemove.size() + static_cast<std::size_t>(keptProxies);
    if (explodedCount == 0)
    {
        t.rollback();
        HOSTUISERVICE->updateMouseWidget(tr("No entity explode."), tr("Back"));
        return false;
    }

    if (remove)
    {
        for (auto e : entsToRemove)
        {
            entTable->remove(e);
        }
    }
    for (auto e : subEntities)
    {
        entTable->add(e);
    }

    t.commit();

    HOSTUISERVICE->updateMouseWidget(
        tr("Explode success, %1 entities exploded.").arg(explodedCount), tr("Back"));
    reportSkippedProxies(keptProxies);
    return true;
}

/// @brief 将多行文字分解为单行文字
/// @param [in] text 多行文字实体指针
/// @param [out] addList 分解后产生的单行文字实体列表
/// @return 分解成功返回true，否则返回false
bool ModifyExplodeCommand::explodeMTextIntoLetters(DmMText* text, std::vector<DmEntity*>& addList)
{
    if (!text)
    {
        return false;
    }

    if (text->isLocked() || !text->isVisible())
    {
        return false;
    }

    // 收集单个文字
    std::vector<DmChar*> chs;
    for (DmMTextParagraph* para : *text)
    {
        if (!para)
        {
            break;
        }
        for (DmMTextLine* line : *para)
        {
            if (!line)
            {
                continue;
            }
            for (DmChar* c : *line)
            {
                if (!c || c->isWriteSpace())
                {
                    continue;
                }
                chs.emplace_back(c);
            }
        }
    }

    // 生成单行文字
    std::vector<DmFont*> asciiFonts;
    for (auto& font : *DMFONTLIST)
    {
        if (font->getFontType() == FontType::ShxASCII || font->getFontType() == FontType::ShxUnifont)
        {
            asciiFonts.emplace_back(font);
        }
    }
    DmTextStyleTable* textStyleTable = document()->getTextStyleTable();
    for (DmChar* c : chs)
    {
        // 查找已有文字样式是否包含字体
        DmFont* f = c->getCharTemplate()->getOwner()->getFont();
        DmTextStyle* theStyle = nullptr;
        for (DmTextStyle* style : *textStyleTable)
        {
            auto styleData = style->getDataConstPtr();
            if (f == style->legacyAsciiFont() || f == style->legacyBigFont() || f == style->legacySysFont())
            {
                theStyle = style;
                break;
            }
        }

        // 没有文字样式则创建
        if (nullptr == theStyle)
        {
            int num = MTEXT_EXPLODE_STYLE_START_NUM;
            QString newStyleName;
            do
            {
                num++;
                newStyleName = QString("%1%2").arg(MTEXT_EXPLODE_STYLE_PREFIX).arg(num);
            }
            while (textStyleTable->find(newStyleName) != nullptr);
            DmTextStyle* newStyle = new DmTextStyle(newStyleName);
            auto newData = newStyle->getData();
            if (f->isSystemFont())
            {
                newData.isSystemFont = true;
                newData.isUseBigfont = false;
                newData.sysFontFamily = DMFONTLIST->getFontFamilyName(f, newData.isSysFontBold, newData.isSysFontItalic);
                newData.sysFontFileName = f->getFileName();
                newData.asciiFontFileName.clear();
                newData.bigFontFileName.clear();
            }
            else if (f->getFontType() == FontType::ShxBigFont)
            {
                newData.isSystemFont = false;
                newData.isUseBigfont = true;
                newData.sysFontFamily = "";
                newData.sysFontFileName.clear();
                newData.asciiFontFileName = asciiFonts.empty() ? QString() : asciiFonts.front()->getFileName();
                newData.bigFontFileName = f->getFileName();
            }
            else if (f->getFontType() == FontType::ShxASCII || f->getFontType() == FontType::ShxUnifont)
            {
                newData.isSystemFont = false;
                newData.isUseBigfont = false;
                newData.sysFontFamily = "";
                newData.sysFontFileName.clear();
                newData.asciiFontFileName = f->getFileName();
                newData.bigFontFileName.clear();
            }
            else
            {
                // 未知字体类型，默认使用系统字体配置
                newData.isSystemFont = false;
                newData.isUseBigfont = false;
                newData.sysFontFamily = "";
                newData.sysFontFileName.clear();
                newData.asciiFontFileName.clear();
                newData.bigFontFileName.clear();
            }
            newStyle->setData(newData);
            textStyleTable->add(newStyle);
            theStyle = newStyle;
        }

        // 由文字样式创建单行文字
        DmText* newText = new DmText(
            nullptr,
            TextData(c->getPosition(), c->getNominalHeight(), ETextVertMode::kTextBase,
                ETextHorzMode::kTextLeft, c->getName(), theStyle, text->getDataConstPtr()->getAngle(), EUpdateMode::Update));
        newText->setLayer(text->getLayer(false));
        newText->setPen(DmPen(c->color(), c->lineWeight(), c->lineTypeId()));
        newText->update();
        addList.push_back(newText);
    }

    return true;
}

ExclusiveCommandFactory ModifyCommands::explode()
{
    return exclusiveCommandFactory<ModifyExplodeCommand>();
}
