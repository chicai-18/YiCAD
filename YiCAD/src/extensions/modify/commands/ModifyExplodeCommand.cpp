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

#include <algorithm>
#include <cmath>

#include "DmArc.h"
#include "DmBlockReference.h"
#include "DmCustomEntity.h"
#include "DmDocument.h"
#include "DmFontManager.h"
#include "DmLine.h"
#include "DmMText.h"
#include "DmPolyline.h"
#include "DmProxyEntity.h"
#include "DmText.h"
#include "DmTextLayout.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "EntityTable.h"
#include "GeometryMethods.h"
#include "HostUiService.h"
#include "IDmFont.h"
#include "ProxyPermissions.h"
#include "SelectionSet.h"
#include "TextConsts.h"
#include "Transaction.h"

namespace
{
    /// @brief 多行文字分解时创建新文字样式的名称前缀
    const QString MTEXT_EXPLODE_STYLE_PREFIX = "MTX_";

    /// @brief 新文字样式起始编号
    constexpr int MTEXT_EXPLODE_STYLE_START_NUM = 2;

    /// @brief 合成斜体角度（与 DmTextLayoutEngine 决策 D6 保持一致）
    constexpr double kSyntheticItalicRad = 12.0 * 3.1415926535897932384626433832795 / 180.0;

    /// @brief 在文档文字样式表中匹配或创建包含指定字体的文字样式
    DmTextStyle* findOrCreateStyleForFont(DmTextStyleTable* textStyleTable,
                                          DmTextStyle* preferredStyle,
                                          const IDmFont* font)
    {
        if (!textStyleTable || !font)
        {
            return preferredStyle;
        }
        DmFontManager& fm = DmFontManager::instance();
        if (preferredStyle)
        {
            if (preferredStyle->resolvePrimaryFont(&fm) == font
                || preferredStyle->resolveBigFont(&fm) == font)
            {
                return preferredStyle;
            }
        }
        for (DmTextStyle* style : *textStyleTable)
        {
            if (!style)
            {
                continue;
            }
            if (style->resolvePrimaryFont(&fm) == font || style->resolveBigFont(&fm) == font)
            {
                return style;
            }
        }

        int num = MTEXT_EXPLODE_STYLE_START_NUM;
        QString newStyleName;
        do
        {
            ++num;
            newStyleName = QString("%1%2").arg(MTEXT_EXPLODE_STYLE_PREFIX).arg(num);
        }
        while (textStyleTable->find(newStyleName) != nullptr);

        auto* newStyle = new DmTextStyle(newStyleName);
        DmTextStyleData newData = newStyle->getData();
        const DmFontDescriptor& desc = font->descriptor();
        if (font->isSystemFont())
        {
            newData.isSystemFont = true;
            newData.isUseBigfont = false;
            newData.sysFontFamily = !desc.localizedFamilyName.isEmpty()
                ? desc.localizedFamilyName
                : desc.familyName;
            newData.sysFontFileName = desc.fileName;
            newData.sysFontFaceIndex = desc.faceIndex;
            newData.isSysFontBold = desc.bold;
            newData.isSysFontItalic = desc.italic;
            newData.asciiFontFileName.clear();
            newData.bigFontFileName.clear();
        }
        else if (desc.kind == DmFontKind::ShxBigFont)
        {
            newData.isSystemFont = false;
            newData.isUseBigfont = true;
            newData.sysFontFamily.clear();
            newData.sysFontFileName.clear();
            newData.sysFontFaceIndex = 0;
            newData.bigFontFileName = desc.fileName;
            newData.asciiFontFileName.clear();
            for (const DmFontDescriptor& cand : fm.availableFonts())
            {
                if (cand.kind == DmFontKind::ShxAscii || cand.kind == DmFontKind::ShxUnifont)
                {
                    newData.asciiFontFileName = cand.fileName;
                    break;
                }
            }
        }
        else
        {
            newData.isSystemFont = false;
            newData.isUseBigfont = false;
            newData.sysFontFamily.clear();
            newData.sysFontFileName.clear();
            newData.sysFontFaceIndex = 0;
            newData.asciiFontFileName = desc.fileName;
            newData.bigFontFileName.clear();
        }
        newStyle->setData(newData);
        textStyleTable->add(newStyle);
        return newStyle;
    }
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

/// @brief 将多行文字分解为按连续同样式聚合的单行文字（保留宽度因子、倾斜角、字高、旋转角与修饰）
/// @param [in] text 多行文字实体指针
/// @param [out] addList 分解后产生的单行文字实体列表
/// @return 分解成功返回true，否则返回false
bool ModifyExplodeCommand::explodeMTextIntoLetters(DmMText* text, std::vector<DmEntity*>& addList)
{
    if (!text || text->isLocked() || !text->isVisible())
    {
        return false;
    }

    const DmTextLayout& layout = text->layout();
    const auto& glyphs = layout.glyphs();
    const auto& styleRuns = layout.styleRuns();
    const auto& lines = layout.lines();
    if (glyphs.empty() || styleRuns.empty())
    {
        return false;
    }

    DmDocument* doc = document();
    DmTextStyleTable* textStyleTable = doc ? doc->getTextStyleTable() : nullptr;
    DmTextStyle* origStyle = text->getStyle();
    const MTextData mtextData = text->getData();
    const double angle = mtextData.getAngle();
    const double posZ = mtextData.position().z;

    auto emitRun = [&](std::size_t runBegin, std::size_t runEnd)
    {
        // 剔除段首与段尾无装饰的空白字符
        while (runBegin < runEnd)
        {
            const DmLayoutGlyph& g = glyphs[runBegin];
            const DmTextStyleRun& sr = styleRuns[g.styleRunIndex];
            if (!g.isWhitespace || sr.underline || sr.overline)
            {
                break;
            }
            ++runBegin;
        }
        while (runEnd > runBegin)
        {
            const DmLayoutGlyph& g = glyphs[runEnd - 1];
            const DmTextStyleRun& sr = styleRuns[g.styleRunIndex];
            if (!g.isWhitespace || sr.underline || sr.overline)
            {
                break;
            }
            --runEnd;
        }
        if (runBegin >= runEnd)
        {
            return;
        }

        const DmLayoutGlyph& firstGlyph = glyphs[runBegin];
        const DmTextStyleRun& sr = styleRuns[firstGlyph.styleRunIndex];
        DmTextStyle* targetStyle = findOrCreateStyleForFont(textStyleTable, origStyle, sr.font);

        QString segmentText;
        for (std::size_t i = runBegin; i < runEnd; ++i)
        {
            const char32_t cp = glyphs[i].code;
            if (cp != 0)
            {
                segmentText += QString::fromUcs4(&cp, 1);
            }
        }
        if (segmentText.isEmpty())
        {
            return;
        }
        if (sr.underline)
        {
            segmentText = QStringLiteral("%%u") + segmentText + QStringLiteral("%%u");
        }
        if (sr.overline)
        {
            segmentText = QStringLiteral("%%o") + segmentText + QStringLiteral("%%o");
        }

        // 若目标样式解析出的字体与源字形均带有合成斜体，减去 +12° 防止 DmText 重复叠加
        double textSlashAngle = sr.slashAngle;
        if (sr.font && sr.font->descriptor().syntheticItalic)
        {
            textSlashAngle -= kSyntheticItalicRad;
        }

        const GePoint3d insertPt(firstGlyph.transform.tx(), firstGlyph.transform.ty(), posZ);
        TextData td(insertPt, sr.nominalHeight, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                    segmentText, targetStyle, angle, EUpdateMode::Update);
        td.setWidthFactor(sr.widthFactor);
        td.setSlashAngle(textSlashAngle);
        td.setNormal(mtextData.normal());
        td.setElevation(mtextData.elevation());

        auto* newText = new DmText(nullptr, td);
        newText->setDocument(doc);
        newText->setLayer(text->getLayer(false));
        newText->setPen(DmPen(sr.color, sr.lineWeight, sr.lineTypeId));
        newText->update();
        addList.push_back(newText);
    };

    auto processRange = [&](std::size_t begin, std::size_t end)
    {
        std::size_t idx = begin;
        while (idx < end)
        {
            if (glyphs[idx].isLineBreak || glyphs[idx].styleRunIndex >= styleRuns.size())
            {
                ++idx;
                continue;
            }
            const std::size_t runBegin = idx;
            const std::uint32_t runStyle = glyphs[idx].styleRunIndex;
            const double runBaseY = glyphs[idx].baselinePos.y;
            double prevEndX = glyphs[idx].baselinePos.x + glyphs[idx].advance;
            ++idx;
            while (idx < end)
            {
                const DmLayoutGlyph& cur = glyphs[idx];
                if (cur.isLineBreak || cur.styleRunIndex != runStyle
                    || std::fabs(cur.baselinePos.y - runBaseY) > 1.0e-6)
                {
                    break;
                }
                const DmTextStyleRun& sr = styleRuns[runStyle];
                const double maxGap = std::max(1.0e-4, sr.nominalHeight * sr.widthFactor * 2.5);
                if (cur.baselinePos.x - prevEndX > maxGap)
                {
                    break;
                }
                prevEndX = cur.baselinePos.x + cur.advance;
                ++idx;
            }
            emitRun(runBegin, idx);
        }
    };

    if (!lines.empty())
    {
        for (const DmLayoutLine& line : lines)
        {
            const std::size_t b = std::min<std::size_t>(line.firstGlyph, glyphs.size());
            const std::size_t e = std::min<std::size_t>(b + line.glyphCount, glyphs.size());
            processRange(b, e);
        }
    }
    else
    {
        processRange(0, glyphs.size());
    }

    return true;
}

ExclusiveCommandFactory ModifyCommands::explode()
{
    return exclusiveCommandFactory<ModifyExplodeCommand>();
}
