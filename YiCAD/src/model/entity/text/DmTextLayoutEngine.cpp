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

/// @file DmTextLayoutEngine.cpp
/// @brief 统一单行与多行文字排版引擎实现

#include "DmTextLayoutEngine.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <QChar>

#include "DmFont.h"
#include "DmFontManager.h"
#include "DmGlyph.h"
#include "DmMTextParser.h"
#include "DmTextStyle.h"
#include "IDmFont.h"
#include "MTextData.h"
#include "TextData.h"

namespace
{
constexpr double kPi = 3.1415926535897932384626433832795;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kMinWidthFactor = 1.0e-4;
constexpr double kMaxSlashAngleRad = 85.0 * kDegToRad;
constexpr double kSyntheticItalicRad = 12.0 * kDegToRad;
constexpr double kDefaultSpaceEm = 0.35;
constexpr double kTabSpaceMultiple = 4.0;
constexpr double kVerticalLetterGapEm = 0.2;
constexpr double kOverlineFactor = 1.15;
constexpr double kStrikethroughFactor = 0.40;
constexpr double kUnderlineFactor = -0.25;
constexpr double kStackScale = 0.7;
constexpr double kStackGapFactor = 0.1;

/// @brief 夹紧宽度因子，防止奇异变换
double clampWidthFactor(double wf) noexcept
{
    if (!std::isfinite(wf) || wf < kMinWidthFactor)
    {
        return kMinWidthFactor;
    }
    return wf;
}

/// @brief 夹紧倾斜角至 (-85°, +85°)，防止 tan(theta) 溢出
double clampSlashAngle(double rad) noexcept
{
    if (!std::isfinite(rad))
    {
        return 0.0;
    }
    return std::clamp(rad, -kMaxSlashAngleRad, kMaxSlashAngleRad);
}

/// @brief 构造单字形 D5 仿射矩阵：先横向缩放 widthFactor，再水平切变 totalSlashAngle
GiTransform makeCharTransform(double height, double widthFactor, double totalSlashAngle,
                              double x0, double y0) noexcept
{
    const double wf = clampWidthFactor(widthFactor);
    const double shear = std::tan(clampSlashAngle(totalSlashAngle));
    return GiTransform(height * wf, 0.0, height * shear, height, x0, y0);
}

/// @brief 将字符串按 UTF-16 代理对解码为 Unicode 码点列表（保留每个码点起始 QChar 偏移）
struct DecodedChar
{
    char32_t code = 0;
    std::uint32_t sourceOffset = 0;
    bool underline = false;
    bool overline = false;
    bool strikethrough = false;
};

/// @brief 安全的字形解析结果（若落到第 5 级 '?' 回退，resolvedCode 显式改为 U'?'）
struct ResolvedRenderGlyph
{
    const IDmFont* font = nullptr;
    const DmGlyph* glyph = nullptr;
    char32_t resolvedCode = 0;
    bool syntheticItalic = false;
};

ResolvedRenderGlyph resolveRenderGlyph(const DmFontManager& fm,
                                       char32_t code,
                                       IDmFont* primaryFont,
                                       IDmFont* bigFont)
{
    ResolvedRenderGlyph out;
    const DmFontManager::ResolvedGlyph r = fm.resolveGlyph(code, primaryFont, bigFont);
    if (!r.font || !r.glyph)
    {
        return out;
    }
    out.font = r.font;
    out.glyph = r.glyph;
    out.syntheticItalic = r.syntheticItalic;
    // 判断实际命中的字形是否来自原码点本身，避免回退到 '?' 时 GI 仍传递缺失码点
    if (r.font->findGlyph(code) == r.glyph)
    {
        out.resolvedCode = code;
    }
    else
    {
        out.resolvedCode = U'?';
    }
    return out;
}

/// @brief 获取字体空格前进宽（em 空间）
double getSpaceAdvanceEm(const IDmFont* font) noexcept
{
    if (font)
    {
        if (const DmGlyph* sp = font->findGlyph(U' '))
        {
            if (sp->metrics().advanceX > 0.0)
            {
                return sp->metrics().advanceX;
            }
        }
        if (font->metrics().defaultSpaceWidth > 0.0)
        {
            return font->metrics().defaultSpaceWidth;
        }
    }
    return kDefaultSpaceEm;
}

/// @brief 是否为 CJK 可逐字换行的宽字符
bool isCjkBreakable(char32_t cp) noexcept
{
    return (cp >= 0x4E00u && cp <= 0x9FFFu)
        || (cp >= 0x3400u && cp <= 0x4DBFu)
        || (cp >= 0xF900u && cp <= 0xFAFFu)
        || (cp >= 0x3000u && cp <= 0x303Fu)
        || (cp >= 0xFF00u && cp <= 0xFFEFu)
        || (cp >= 0x20000u && cp <= 0x2CEAFu);
}

/// @brief 是否为普通空格或制表符
bool isBreakableSpace(char32_t cp) noexcept
{
    return cp == U' ' || cp == U'\t';
}

/// @brief 追加或复用等价的 DmTextStyleRun，返回下标
std::uint32_t internStyleRun(std::vector<DmTextStyleRun>& runs, const DmTextStyleRun& candidate)
{
    if (!runs.empty() && runs.back().isEquivalentTo(candidate))
    {
        return static_cast<std::uint32_t>(runs.size() - 1);
    }
    runs.push_back(candidate);
    return static_cast<std::uint32_t>(runs.size() - 1);
}

/// @brief 解码单行文本中的 %% 序列与代理对，维护 %%u / %%o 开关状态
std::vector<DecodedChar> decodeSingleLineText(const QString& text)
{
    std::vector<DecodedChar> result;
    result.reserve(static_cast<std::size_t>(text.size()));
    bool underline = false;
    bool overline = false;

    const int n = text.size();
    int i = 0;
    while (i < n)
    {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('%'))
        {
            const DmPercentDecodeResult dec = DmMTextParser::decodePercentSequence(text, i);
            if (dec.matched)
            {
                if (dec.togglesUnderline)
                {
                    underline = !underline;
                }
                else if (dec.togglesOverline)
                {
                    overline = !overline;
                }
                else
                {
                    const auto ucs4 = dec.output.toUcs4();
                    for (char32_t cp : ucs4)
                    {
                        result.push_back(DecodedChar{cp, static_cast<std::uint32_t>(i), underline, overline, false});
                    }
                }
                i += dec.consumed;
                continue;
            }
        }

        if (ch.isHighSurrogate() && i + 1 < n && text.at(i + 1).isLowSurrogate())
        {
            const char32_t cp = QChar::surrogateToUcs4(ch, text.at(i + 1));
            result.push_back(DecodedChar{cp, static_cast<std::uint32_t>(i), underline, overline, false});
            i += 2;
        }
        else
        {
            result.push_back(DecodedChar{static_cast<char32_t>(ch.unicode()),
                                         static_cast<std::uint32_t>(i),
                                         underline, overline, false});
            ++i;
        }
    }
    return result;
}

/// @brief 合并单行装饰线（仅当开关、渲染属性、名义高度、倾斜角、基线 Y 全部一致时合并为 1 条）
struct PendingDecRun
{
    bool active = false;
    double xStart = 0.0;
    double xEnd = 0.0;
    double baselineY = 0.0;
    double height = 0.0;
    double slashAngle = 0.0;
    std::uint32_t styleRunIndex = 0;
    DmTextStyleRun key;
};

bool canMergeDec(const PendingDecRun& run, double baselineY, double height, double slashAngle,
                 const DmTextStyleRun& cur) noexcept
{
    return run.active
        && std::fabs(run.baselineY - baselineY) <= 1.0e-9
        && std::fabs(run.height - height) <= 1.0e-9
        && std::fabs(run.slashAngle - slashAngle) <= 1.0e-9
        && run.key.hasSameRenderTraits(cur);
}

void flushDecoration(PendingDecRun& run,
                     double yFactor,
                     const GiTransform& textTransform,
                     std::vector<DmLayoutDecoration>& out)
{
    if (!run.active)
    {
        return;
    }
    if (run.xEnd > run.xStart + 1.0e-12)
    {
        const double yd = yFactor * run.height;
        const double dx = yd * std::tan(clampSlashAngle(run.slashAngle));
        const GePoint3d localP0(run.xStart + dx, run.baselineY + yd, 0.0);
        const GePoint3d localP1(run.xEnd + dx, run.baselineY + yd, 0.0);
        out.push_back(DmLayoutDecoration{
            textTransform.apply(localP0),
            textTransform.apply(localP1),
            run.styleRunIndex
        });
    }
    run.active = false;
}

/// @brief 从一行已排布字形中提取并合并上划线、删除线与下划线
void emitLineDecorations(const std::vector<DmLayoutGlyph>& glyphs,
                         std::size_t begin,
                         std::size_t end,
                         const std::vector<DmTextStyleRun>& styleRuns,
                         const GiTransform& textTransform,
                         std::vector<DmLayoutDecoration>& out)
{
    PendingDecRun over;
    PendingDecRun strike;
    PendingDecRun under;

    auto updateDec = [&](PendingDecRun& pending, bool enabled, double yFactor,
                         const DmLayoutGlyph& g, const DmTextStyleRun& sr) {
        if (!enabled)
        {
            flushDecoration(pending, yFactor, textTransform, out);
            return;
        }
        const double x0 = g.baselinePos.x;
        const double x1 = g.baselinePos.x + g.advance;
        if (canMergeDec(pending, g.baselinePos.y, sr.nominalHeight, sr.slashAngle, sr))
        {
            pending.xEnd = std::max(pending.xEnd, x1);
        }
        else
        {
            flushDecoration(pending, yFactor, textTransform, out);
            pending.active = true;
            pending.xStart = x0;
            pending.xEnd = x1;
            pending.baselineY = g.baselinePos.y;
            pending.height = sr.nominalHeight;
            pending.slashAngle = sr.slashAngle;
            pending.styleRunIndex = g.styleRunIndex;
            pending.key = sr;
        }
    };

    for (std::size_t i = begin; i < end; ++i)
    {
        const DmLayoutGlyph& g = glyphs[i];
        if (g.isLineBreak || g.styleRunIndex >= styleRuns.size())
        {
            flushDecoration(over, kOverlineFactor, textTransform, out);
            flushDecoration(strike, kStrikethroughFactor, textTransform, out);
            flushDecoration(under, kUnderlineFactor, textTransform, out);
            continue;
        }
        const DmTextStyleRun& sr = styleRuns[g.styleRunIndex];
        updateDec(over, sr.overline, kOverlineFactor, g, sr);
        updateDec(strike, sr.strikethrough, kStrikethroughFactor, g, sr);
        updateDec(under, sr.underline, kUnderlineFactor, g, sr);
    }

    flushDecoration(over, kOverlineFactor, textTransform, out);
    flushDecoration(strike, kStrikethroughFactor, textTransform, out);
    flushDecoration(under, kUnderlineFactor, textTransform, out);
}

/// @brief 通过旧 DmTextStyleData 的字体名在 DmFontManager 中解析新 IDmFont*（S3 过渡桥接）
IDmFont* bridgeOldFont(DmFontManager& fm, const DmFont* oldFont)
{
    if (!oldFont)
    {
        return nullptr;
    }
    const QString fileName = oldFont->getFileName();
    if (fileName.isEmpty())
    {
        return nullptr;
    }
    return fm.requestFontByFile(fileName, 0, false);
}

/// @brief 单行待排字形中间项
struct SingleLineItem
{
    const IDmFont* font = nullptr;
    const DmGlyph* glyph = nullptr;
    char32_t code = 0;
    std::uint32_t sourceOffset = 0;
    double advanceEm = 0.0;
    double slashAngle = 0.0;
    bool isWhitespace = false;
    bool underline = false;
    bool overline = false;
};

/// @brief 解析多行元素（普通字符或堆叠节点）
struct MTextItem
{
    bool isStack = false;
    bool isSpace = false;
    bool isTab = false;
    bool isNbs = false;
    bool isWhitespace = false;
    char32_t code = 0;
    std::uint32_t sourceOffset = 0;
    std::uint32_t styleRunIndex = 0;
    const IDmFont* font = nullptr;
    const DmGlyph* glyph = nullptr;
    double nominalHeight = 2.5;
    double widthFactor = 1.0;
    double totalSlashAngle = 0.0;
    double trackingFactor = 1.0;
    double ascender = 2.5;
    double descender = 0.625;
    double advance = 0.0;
    DmMTextVertAlign vertAlign = DmMTextVertAlign::Bottom;

    // 堆叠子项
    DmMTextStackType stackType = DmMTextStackType::None;
    std::vector<MTextItem> stackTop;
    std::vector<MTextItem> stackBottom;
    double stackTopWidth = 0.0;
    double stackBottomWidth = 0.0;
};

/// @brief 按 MTextFormat 解析当前段落/片段使用的主字体与大字体
void resolveMTextFonts(const DmMTextFormat& fmt,
                       const DmTextLayoutStyle& baseStyle,
                       DmFontManager& fm,
                       IDmFont*& outPrimary,
                       IDmFont*& outBig,
                       bool& outSynthItalic)
{
    outPrimary = baseStyle.primaryFont;
    outBig = baseStyle.bigFont;
    outSynthItalic = false;

    if (!fmt.fontName.isEmpty())
    {
        if (fmt.isShxFont)
        {
            QString fileName = fmt.fontName;
            if (!fileName.toLower().endsWith(QLatin1String(SHX_POST)))
            {
                fileName += QLatin1String(SHX_POST);
            }
            if (IDmFont* shx = fm.requestFontByFile(fileName, 0, false))
            {
                outPrimary = shx;
                outBig = nullptr;
                return;
            }
        }
        else
        {
            if (IDmFont* sys = fm.requestSystemFont(fmt.fontName, fmt.bold, fmt.italic, true))
            {
                outPrimary = sys;
                outBig = nullptr;
                outSynthItalic = sys->descriptor().syntheticItalic;
                return;
            }
            bool b = fmt.bold;
            bool it = fmt.italic;
            if (IDmFont* closest = fm.requestFontClosest(fmt.fontName, b, it))
            {
                outPrimary = closest;
                outBig = nullptr;
                outSynthItalic = closest->descriptor().syntheticItalic;
                return;
            }
        }
    }

    if (outPrimary && outPrimary->isSystemFont() && outPrimary->descriptor().syntheticItalic)
    {
        outSynthItalic = true;
    }
}

/// @brief 构建单个字符对应的 MTextItem（不含堆叠）
MTextItem makeMTextCharItem(char32_t cp,
                            std::uint32_t sourceOffset,
                            const DmMTextFormat& fmt,
                            double charHeight,
                            double widthFactor,
                            double baseSlashRad,
                            IDmFont* primaryFont,
                            IDmFont* bigFont,
                            bool styleSynthItalic,
                            DmTypedId<DmLineType> continuousLineTypeId,
                            DmFontManager& fm,
                            std::vector<DmTextStyleRun>& styleRuns)
{
    MTextItem item;
    item.code = cp;
    item.sourceOffset = sourceOffset;
    item.nominalHeight = charHeight;
    item.widthFactor = clampWidthFactor(widthFactor);
    item.trackingFactor = fmt.trackingFactor;
    item.vertAlign = fmt.vertAlign;
    item.isSpace = (cp == U' ');
    item.isTab = (cp == U'\t');
    item.isNbs = (cp == 0x00A0u);

    const char32_t lookupCode = item.isNbs ? U' ' : cp;
    const ResolvedRenderGlyph resolved = resolveRenderGlyph(fm, lookupCode, primaryFont, bigFont);
    const bool glyphSynthItalic = resolved.syntheticItalic || styleSynthItalic;
    const double totalSlash = clampSlashAngle(baseSlashRad + (glyphSynthItalic ? kSyntheticItalicRad : 0.0));
    item.totalSlashAngle = totalSlash;
    item.font = resolved.font;
    item.glyph = resolved.glyph;
    item.code = resolved.resolvedCode;

    if (item.isSpace || item.isTab || item.isNbs)
    {
        item.isWhitespace = true;
        const double spEm = getSpaceAdvanceEm(resolved.font ? resolved.font : primaryFont);
        item.advance = spEm * (item.isTab ? kTabSpaceMultiple : 1.0)
            * charHeight * item.widthFactor * item.trackingFactor;
    }
    else if (resolved.glyph)
    {
        item.isWhitespace = resolved.glyph->isEmpty();
        const double advEm = resolved.glyph->metrics().advanceX > 0.0
            ? resolved.glyph->metrics().advanceX
            : getSpaceAdvanceEm(resolved.font);
        item.advance = advEm * charHeight * item.widthFactor * item.trackingFactor;
    }
    else
    {
        item.isWhitespace = true;
        item.advance = getSpaceAdvanceEm(primaryFont) * charHeight * item.widthFactor * item.trackingFactor;
    }

    const IDmFont* metricFont = resolved.font ? resolved.font : primaryFont;
    if (metricFont)
    {
        item.ascender = std::max(charHeight, metricFont->metrics().ascender * charHeight);
        item.descender = std::max(0.0, metricFont->metrics().descender * charHeight);
    }
    else
    {
        item.ascender = charHeight;
        item.descender = 0.25 * charHeight;
    }

    DmTextStyleRun sr;
    sr.font = item.font;
    sr.color = fmt.color.value_or(DmColor::byLayer());
    sr.lineWeight = DM::Width00;
    sr.lineTypeId = continuousLineTypeId;
    sr.nominalHeight = charHeight;
    sr.widthFactor = item.widthFactor;
    sr.slashAngle = totalSlash;
    sr.bold = fmt.bold;
    sr.italic = fmt.italic || glyphSynthItalic;
    sr.underline = fmt.underline;
    sr.strikethrough = fmt.strikethrough;
    sr.overline = fmt.overline;
    item.styleRunIndex = internStyleRun(styleRuns, sr);
    return item;
}

/// @brief 估算单行堆叠子文本的字形序列与总宽度
std::vector<MTextItem> buildStackSubItems(const QString& text,
                                          const DmMTextFormat& fmt,
                                          double subHeight,
                                          double widthFactor,
                                          double baseSlashRad,
                                          IDmFont* primaryFont,
                                          IDmFont* bigFont,
                                          bool styleSynthItalic,
                                          DmTypedId<DmLineType> continuousLineTypeId,
                                          DmFontManager& fm,
                                          std::vector<DmTextStyleRun>& styleRuns,
                                          double& outWidth)
{
    std::vector<MTextItem> subItems;
    outWidth = 0.0;
    const int n = text.size();
    int i = 0;
    while (i < n)
    {
        char32_t cp = 0;
        const std::uint32_t offset = static_cast<std::uint32_t>(i);
        if (text.at(i).isHighSurrogate() && i + 1 < n && text.at(i + 1).isLowSurrogate())
        {
            cp = QChar::surrogateToUcs4(text.at(i), text.at(i + 1));
            i += 2;
        }
        else
        {
            cp = static_cast<char32_t>(text.at(i).unicode());
            ++i;
        }
        MTextItem sub = makeMTextCharItem(cp, offset, fmt, subHeight, widthFactor, baseSlashRad,
                                          primaryFont, bigFont, styleSynthItalic, continuousLineTypeId,
                                          fm, styleRuns);
        outWidth += sub.advance;
        subItems.push_back(std::move(sub));
    }
    return subItems;
}

/// @brief 从单行元素队列切分自动换行行范围 [start, end)
struct WrappedLineRange
{
    std::size_t begin = 0;
    std::size_t end = 0;
    std::size_t trimEnd = 0; ///< 去掉行尾自动换行处可断空格后的结束下标
};

std::vector<WrappedLineRange> wrapParagraphItems(const std::vector<MTextItem>& items, double defineWidth)
{
    std::vector<WrappedLineRange> lines;
    if (items.empty())
    {
        return lines;
    }

    // defineWidth <= 0 时禁用自动换行
    if (defineWidth <= 0.0)
    {
        lines.push_back(WrappedLineRange{0, items.size(), items.size()});
        return lines;
    }

    const std::size_t n = items.size();
    std::size_t lineStart = 0;
    while (lineStart < n)
    {
        double width = 0.0;
        std::size_t lastBreakPos = n; // 记录最近的可断行位置（空格后或 CJK 字符前/后）
        std::size_t i = lineStart;

        while (i < n)
        {
            const MTextItem& cur = items[i];
            if (i > lineStart && width + cur.advance > defineWidth)
            {
                break;
            }
            width += cur.advance;
            ++i;

            if (cur.isSpace || cur.isTab)
            {
                lastBreakPos = i;
            }
            else if (i < n && (isCjkBreakable(cur.code) || isCjkBreakable(items[i].code)))
            {
                lastBreakPos = i;
            }
        }

        std::size_t lineEnd = i;
        if (i < n)
        {
            // 未到段落结尾：优先在最近的空格/CJK 断点处换行，否则硬断字且至少 1 个元素防死循环
            if (lastBreakPos != n && lastBreakPos > lineStart)
            {
                lineEnd = lastBreakPos;
            }
            else if (lineEnd == lineStart)
            {
                lineEnd = lineStart + 1;
            }
        }

        std::size_t trimEnd = lineEnd;
        if (i < n)
        {
            while (trimEnd > lineStart && (items[trimEnd - 1].isSpace || items[trimEnd - 1].isTab))
            {
                --trimEnd;
            }
            if (trimEnd == lineStart)
            {
                trimEnd = lineEnd;
            }
        }

        lines.push_back(WrappedLineRange{lineStart, lineEnd, trimEnd});
        lineStart = lineEnd;
    }

    return lines;
}

/// @brief 判断 MTextJustification 的水平对齐分量
DmMTextParagraphAlign effectiveParagraphAlign(DmMTextParagraphAlign paraAlign, EMTextMode justify) noexcept
{
    if (paraAlign != DmMTextParagraphAlign::Default)
    {
        return paraAlign;
    }
    switch (justify)
    {
    case EMTextMode::kTextTopCenter:
    case EMTextMode::kTextMiddleCenter:
    case EMTextMode::kTextBottomCenter:
        return DmMTextParagraphAlign::Center;
    case EMTextMode::kTextTopRight:
    case EMTextMode::kTextMiddleRight:
    case EMTextMode::kTextBottomRight:
        return DmMTextParagraphAlign::Right;
    case EMTextMode::kTextTopLeft:
    case EMTextMode::kTextMiddleLeft:
    case EMTextMode::kTextBottomLeft:
    default:
        return DmMTextParagraphAlign::Left;
    }
}

/// @brief 按单行对齐模式计算垂直偏移
double computeSingleLineVertOffset(ETextVertMode vMode, double height, double descender,
                                   double inkMinY, double inkMaxY, bool hasInk) noexcept
{
    switch (vMode)
    {
    case ETextVertMode::kTextTop:
        return -height;
    case ETextVertMode::kTextVertMid:
        return hasInk ? -0.5 * (inkMinY + inkMaxY) * height : -0.5 * height;
    case ETextVertMode::kTextBottom:
        return descender * height;
    case ETextVertMode::kTextBase:
    default:
        return 0.0;
    }
}
} // namespace

DmTextLayoutStyle DmTextLayoutEngine::resolveStyle(const DmTextStyle* style, DmFontManager* fontManager)
{
    DmTextLayoutStyle out;
    if (!style)
    {
        return out;
    }
    const DmTextStyleData* d = style->getDataConstPtr();
    if (!d)
    {
        return out;
    }
    DmFontManager& fm = fontManager ? *fontManager : DmFontManager::instance();

    out.isSystemFont = d->isSystemFont;
    out.isVertical = d->isVertical;
    out.isUpsideDown = d->isUpsideDown;
    out.isReverseDirection = d->isReverseDirection;
    out.bold = d->isSysFontBold;
    out.italic = d->isSysFontItalic;
    out.defaultHeight = d->defaultHeight > 0.0 ? d->defaultHeight : DEFAULT_TEXT_HEIGHT;
    out.widthFactor = clampWidthFactor(d->widhFactor);
    out.slashAngle = clampSlashAngle(d->slashAngle);

    if (d->isSystemFont)
    {
        if (!d->sysFontFamily.isEmpty())
        {
            out.primaryFont = fm.requestSystemFont(d->sysFontFamily, d->isSysFontBold, d->isSysFontItalic, true);
        }
        if (!out.primaryFont && d->pSysFont)
        {
            out.primaryFont = bridgeOldFont(fm, d->pSysFont);
        }
    }
    else
    {
        if (d->pAsciiFont)
        {
            out.primaryFont = bridgeOldFont(fm, d->pAsciiFont);
        }
        if (d->isUseBigfont && d->pBigFont)
        {
            out.bigFont = bridgeOldFont(fm, d->pBigFont);
        }
    }

    return out;
}

DmTextLayout DmTextLayoutEngine::layoutSingleLine(const TextData& data,
                                                  const DmTextStyle* style,
                                                  DmTypedId<DmLineType> continuousLineTypeId,
                                                  DmFontManager* fontManager)
{
    const DmTextLayoutStyle resolved = resolveStyle(style, fontManager);
    return layoutSingleLine(data, resolved, continuousLineTypeId, fontManager);
}

DmTextLayout DmTextLayoutEngine::layoutSingleLine(const TextData& data,
                                                  const DmTextLayoutStyle& style,
                                                  DmTypedId<DmLineType> continuousLineTypeId,
                                                  DmFontManager* fontManager)
{
    DmTextLayout layout;
    DmFontManager& fm = fontManager ? *fontManager : DmFontManager::instance();

    const QString text = data.getTextString();
    const double rawHeight = data.getTextHeight() > 0.0 ? data.getTextHeight() : style.defaultHeight;
    const double baseHeight = rawHeight > 0.0 ? rawHeight : DEFAULT_TEXT_HEIGHT;
    const double baseWf = clampWidthFactor(data.getWidthFactor());
    const double baseSlash = clampSlashAngle(data.getSlashAngle());
    const ETextMode alignMode = data.getTextMode();
    const ETextHorzMode hMode = data.getTextHorzMode();
    const ETextVertMode vMode = data.getTextVertMode();

    layout.setEffectiveHeight(baseHeight);
    layout.setEffectiveWidthFactor(baseWf);
    layout.setEffectiveAngle(data.getAngle());

    if (text.isEmpty())
    {
        return layout;
    }

    const std::vector<DecodedChar> decoded = decodeSingleLineText(text);
    if (decoded.empty())
    {
        return layout;
    }

    // 1. 逐字解析字形与 em 空间度量
    std::vector<SingleLineItem> items;
    items.reserve(decoded.size());
    double totalEmWidth = 0.0;
    double totalEmHeightVert = 0.0;
    double inkMinY = 0.0;
    double inkMaxY = 0.0;
    double inkMinX = 0.0;
    double inkMaxX = 0.0;
    bool hasInk = false;
    double maxDescenderEm = 0.25;
    if (style.primaryFont)
    {
        maxDescenderEm = std::max(0.0, style.primaryFont->metrics().descender);
    }

    for (const DecodedChar& dc : decoded)
    {
        SingleLineItem it;
        it.sourceOffset = dc.sourceOffset;
        it.underline = dc.underline;
        it.overline = dc.overline;

        const bool isSpace = (dc.code == U' ');
        const bool isTab = (dc.code == U'\t');
        const ResolvedRenderGlyph resolved = resolveRenderGlyph(fm, dc.code, style.primaryFont, style.bigFont);
        it.font = resolved.font;
        it.glyph = resolved.glyph;
        it.code = resolved.resolvedCode;
        it.slashAngle = clampSlashAngle(baseSlash + (resolved.syntheticItalic ? kSyntheticItalicRad : 0.0));

        if (isSpace || isTab)
        {
            it.isWhitespace = true;
            const double spEm = getSpaceAdvanceEm(resolved.font ? resolved.font : style.primaryFont);
            it.advanceEm = isTab ? (spEm * kTabSpaceMultiple) : spEm;
        }
        else if (resolved.glyph)
        {
            it.isWhitespace = resolved.glyph->isEmpty();
            const double adv = resolved.glyph->metrics().advanceX;
            it.advanceEm = adv > 0.0 ? adv : getSpaceAdvanceEm(resolved.font);
            if (!it.isWhitespace)
            {
                if (!hasInk)
                {
                    inkMinY = resolved.glyph->metrics().minY;
                    inkMaxY = resolved.glyph->metrics().maxY;
                    inkMinX = resolved.glyph->metrics().minX;
                    inkMaxX = resolved.glyph->metrics().maxX;
                    hasInk = true;
                }
                else
                {
                    inkMinY = std::min(inkMinY, resolved.glyph->metrics().minY);
                    inkMaxY = std::max(inkMaxY, resolved.glyph->metrics().maxY);
                    inkMinX = std::min(inkMinX, resolved.glyph->metrics().minX);
                    inkMaxX = std::max(inkMaxX, resolved.glyph->metrics().maxX);
                }
                if (resolved.glyph->metrics().minY < 0.0)
                {
                    maxDescenderEm = std::max(maxDescenderEm, -resolved.glyph->metrics().minY);
                }
            }
        }
        else
        {
            it.isWhitespace = true;
            it.advanceEm = getSpaceAdvanceEm(style.primaryFont);
        }

        totalEmWidth += it.advanceEm;
        if (style.isVertical)
        {
            const double charH = (it.glyph && !it.isWhitespace && it.glyph->metrics().height > 0.0)
                ? it.glyph->metrics().height
                : 1.0;
            totalEmHeightVert += charH + kVerticalLetterGapEm;
        }
        items.push_back(it);
    }

    if (style.isVertical && totalEmHeightVert > kVerticalLetterGapEm)
    {
        totalEmHeightVert -= kVerticalLetterGapEm;
    }

    // 2. 处理 Fit / Aligned 模式下的有效高度、有效宽度因子与旋转角
    double effHeight = baseHeight;
    double effWf = baseWf;
    double effAngle = data.getAngle();
    const bool isFitOrAligned = (alignMode == ETextMode::kTextFit || alignMode == ETextMode::kTextAligned);
    const GeVector3d spanVec = data.alignment() - data.position();
    const double spanLen = spanVec.length2d();

    if (isFitOrAligned && spanLen > 1.0e-12)
    {
        if (!style.isVertical)
        {
            if (totalEmWidth > 1.0e-12)
            {
                if (alignMode == ETextMode::kTextFit)
                {
                    effWf = clampWidthFactor(spanLen / (totalEmWidth * effHeight));
                }
                else
                {
                    effHeight = std::max(1.0e-9, spanLen / (totalEmWidth * effWf));
                }
            }
            effAngle = std::atan2(spanVec.y, spanVec.x);
        }
        else
        {
            if (totalEmHeightVert > 1.0e-12)
            {
                if (alignMode == ETextMode::kTextFit)
                {
                    const double scale = spanLen / (totalEmHeightVert * effHeight);
                    effHeight = std::max(1.0e-9, effHeight * scale);
                    effWf = clampWidthFactor(effWf / std::max(scale, 1.0e-9));
                }
                else
                {
                    effHeight = std::max(1.0e-9, spanLen / totalEmHeightVert);
                }
            }
            effAngle = std::atan2(spanVec.y, spanVec.x) + 0.5 * kPi;
        }
    }

    layout.setEffectiveHeight(effHeight);
    layout.setEffectiveWidthFactor(effWf);
    layout.setEffectiveAngle(effAngle);

    // 3. 构造局部排版字形（水平沿 +X，竖排沿 -Y）
    const double rawWidth = totalEmWidth * effHeight * effWf;
    const double rawVertHeight = totalEmHeightVert * effHeight;
    double cursorX = 0.0;
    double cursorY = 0.0;
    std::vector<DmLayoutGlyph> localGlyphs;
    localGlyphs.reserve(items.size());

    for (const SingleLineItem& it : items)
    {
        double gx = cursorX;
        double gy = cursorY;
        double advance = 0.0;
        if (style.isVertical)
        {
            const double charH = (it.glyph && !it.isWhitespace && it.glyph->metrics().height > 0.0)
                ? it.glyph->metrics().height
                : 1.0;
            gy -= charH * effHeight;
            advance = it.advanceEm * effHeight * effWf;
            cursorY = gy - kVerticalLetterGapEm * effHeight;
        }
        else
        {
            advance = it.advanceEm * effHeight * effWf;
            cursorX += advance;
        }

        DmTextStyleRun sr;
        sr.font = it.font;
        sr.color = DmColor::byBlock();
        sr.lineWeight = DM::Width00;
        sr.lineTypeId = continuousLineTypeId;
        sr.nominalHeight = effHeight;
        sr.widthFactor = effWf;
        sr.slashAngle = it.slashAngle;
        sr.bold = style.bold;
        sr.italic = style.italic || (it.font && it.font->descriptor().syntheticItalic);
        sr.underline = it.underline;
        sr.overline = it.overline;

        DmLayoutGlyph g;
        g.font = it.font;
        g.code = it.code;
        g.styleRunIndex = internStyleRun(layout.styleRunsMut(), sr);
        g.sourceOffset = it.sourceOffset;
        g.paragraphIndex = 0;
        g.baselinePos = GePoint3d(gx, gy, 0.0);
        g.advance = advance;
        g.isWhitespace = it.isWhitespace;
        localGlyphs.push_back(g);
    }

    // 4. 计算对齐偏移与一次性文字合成矩阵 M_text
    GeVector3d alignOffset = GeVector3d::kZero;
    if (!isFitOrAligned)
    {
        if (!style.isVertical)
        {
            const double vOff = (hMode == ETextHorzMode::kTextMid && vMode == ETextVertMode::kTextBase)
                ? (hasInk ? -0.5 * (inkMinY + inkMaxY) * effHeight : -0.5 * effHeight)
                : computeSingleLineVertOffset(vMode, effHeight, maxDescenderEm, inkMinY, inkMaxY, hasInk);
            double hOff = 0.0;
            switch (hMode)
            {
            case ETextHorzMode::kTextCenter:
            case ETextHorzMode::kTextMid:
                hOff = -0.5 * rawWidth;
                break;
            case ETextHorzMode::kTextRight:
                hOff = -rawWidth;
                break;
            case ETextHorzMode::kTextLeft:
            default:
                break;
            }
            alignOffset = GeVector3d(hOff, vOff, 0.0);
        }
        else
        {
            const double vertWidth = (hasInk ? (inkMaxX - inkMinX) : 0.5) * effHeight * effWf;
            double vOff = 0.0;
            switch (vMode)
            {
            case ETextVertMode::kTextTop:
                vOff = 0.0;
                break;
            case ETextVertMode::kTextVertMid:
                vOff = 0.5 * rawVertHeight;
                break;
            case ETextVertMode::kTextBottom:
            case ETextVertMode::kTextBase:
            default:
                vOff = rawVertHeight;
                break;
            }
            double hOff = 0.0;
            switch (hMode)
            {
            case ETextHorzMode::kTextMid:
                vOff -= 0.5 * rawVertHeight;
                hOff = -0.5 * vertWidth;
                break;
            case ETextHorzMode::kTextCenter:
                hOff = -0.5 * vertWidth;
                break;
            case ETextHorzMode::kTextRight:
                hOff = -vertWidth;
                break;
            case ETextHorzMode::kTextLeft:
            default:
                break;
            }
            alignOffset = GeVector3d(hOff, vOff, 0.0);
        }
    }

    const GeVector3d flipScale(
        data.getReverseDirection() ? -1.0 : 1.0,
        data.getUpsideDown() ? -1.0 : 1.0,
        1.0);
    const GiTransform flipXf = isFitOrAligned
        ? (GiTransform::translation(GeVector3d(0.5 * rawWidth, 0.0, 0.0))
           * GiTransform::scaling(flipScale)
           * GiTransform::translation(GeVector3d(-0.5 * rawWidth, 0.0, 0.0)))
        : GiTransform::scaling(flipScale);

    const GePoint3d anchor = (alignMode == ETextMode::kTextLeft || isFitOrAligned)
        ? data.position()
        : data.alignment();
    const GiTransform textTransform =
        GiTransform::translation(anchor.asVector())
        * GiTransform::rotation(effAngle)
        * flipXf
        * GiTransform::translation(alignOffset);

    if (alignMode == ETextMode::kTextLeft || isFitOrAligned)
    {
        layout.setComputedPosition(data.position());
    }
    else
    {
        layout.setComputedPosition(textTransform.apply(GePoint3d::kOrigin));
    }

    // 5. 一次性合成每个字形的最终变换 T_glyph = M_text * M_char
    layout.glyphsMut().reserve(localGlyphs.size());
    for (DmLayoutGlyph g : localGlyphs)
    {
        const DmTextStyleRun& sr = layout.styleRuns()[g.styleRunIndex];
        const GiTransform charXf = makeCharTransform(sr.nominalHeight, sr.widthFactor, sr.slashAngle,
                                                     g.baselinePos.x, g.baselinePos.y);
        g.transform = textTransform * charXf;
        layout.glyphsMut().push_back(g);
    }

    // 6. 合并倾斜装饰线（仅水平单行文字）
    if (!style.isVertical)
    {
        emitLineDecorations(layout.glyphs(), 0, layout.glyphs().size(),
                            layout.styleRuns(), textTransform, layout.decorationsMut());
    }

    // 7. 写出单行度量并计算紧致包围盒
    DmLayoutLine line;
    line.firstGlyph = 0;
    line.glyphCount = static_cast<std::uint32_t>(layout.glyphs().size());
    line.paragraphIndex = 0;
    line.baselineY = 0.0;
    line.topY = effHeight;
    line.bottomY = -maxDescenderEm * effHeight;
    line.lineHeight = style.isVertical ? rawVertHeight : effHeight;
    line.lineHeightWithSpace = line.lineHeight * LINE_HEIGHT_PER_CHAR_HEIGHT;
    line.width = style.isVertical ? (effHeight * 0.5 * effWf) : rawWidth;
    layout.linesMut().push_back(line);

    layout.setUsedWidth(line.width);
    layout.setUsedHeight(line.lineHeight);
    layout.recomputeBounds();
    return layout;
}

DmTextLayout DmTextLayoutEngine::layoutMultiLine(const MTextData& data,
                                                 const DmMTextAst& ast,
                                                 const DmTextStyle* style,
                                                 DmTypedId<DmLineType> continuousLineTypeId,
                                                 DmFontManager* fontManager)
{
    const DmTextLayoutStyle resolved = resolveStyle(style, fontManager);
    return layoutMultiLine(data, ast, resolved, continuousLineTypeId, fontManager);
}

DmTextLayout DmTextLayoutEngine::layoutMultiLine(const MTextData& data,
                                                 const DmMTextAst& ast,
                                                 const DmTextLayoutStyle& style,
                                                 DmTypedId<DmLineType> continuousLineTypeId,
                                                 DmFontManager* fontManager)
{
    DmTextLayout layout;
    if (ast.paragraphs.empty())
    {
        return layout;
    }

    DmFontManager& fm = fontManager ? *fontManager : DmFontManager::instance();
    const double baseCharHeight = data.getCharHeight() > 0.0 ? data.getCharHeight() : style.defaultHeight;
    const double baseHeight = baseCharHeight > 0.0 ? baseCharHeight : DEFAULT_TEXT_HEIGHT;
    const double defineWidth = data.getDefineWidth();
    const double defineHeight = data.getDefineHeight();
    const double lineSpacingFactor = data.getLineSpacingFactor() > 0.0 ? data.getLineSpacingFactor() : 1.0;
    const EMTextMode justification = data.getJustification();
    const double baseWidthFactor = clampWidthFactor(style.widthFactor);
    const double baseSlashRad = clampSlashAngle(style.slashAngle);

    struct BuiltLine
    {
        std::uint32_t paragraphIndex = 0;
        DmMTextParagraphAlign align = DmMTextParagraphAlign::Default;
        bool isLastLineOfParagraph = false;
        std::vector<MTextItem> items;
        std::size_t trimCount = 0;
        double trimmedWidth = 0.0;
        double lineHeight = 0.0;
        double lineDescender = 0.0;
        double lineHeightWithSpace = 0.0;
    };

    std::vector<BuiltLine> builtLines;
    std::uint32_t globalSourceOffset = 0;

    // 1. 展开段落 AST -> 自动换行行序列
    for (std::size_t pi = 0; pi < ast.paragraphs.size(); ++pi)
    {
        const DmMTextParagraphAst& para = ast.paragraphs[pi];
        std::vector<MTextItem> paraItems;

        for (const DmMTextSpan& span : para.spans)
        {
            const DmMTextFormat& fmt = span.format;
            const double charHeight = fmt.heightIsAbsolute
                ? std::max(1.0e-9, fmt.height)
                : std::max(1.0e-9, baseHeight * fmt.heightFactor);
            const double widthFactor = fmt.widthFactorIsAbsolute
                ? clampWidthFactor(fmt.widthFactor)
                : clampWidthFactor(baseWidthFactor * fmt.widthFactor);
            const double slashRad = fmt.obliqueDeg.has_value()
                ? clampSlashAngle(*fmt.obliqueDeg * kDegToRad)
                : baseSlashRad;

            IDmFont* primaryFont = nullptr;
            IDmFont* bigFont = nullptr;
            bool styleSynthItalic = false;
            resolveMTextFonts(fmt, style, fm, primaryFont, bigFont, styleSynthItalic);

            if (span.isStack())
            {
                const DmMTextStackData& st = *span.stack;
                MTextItem item;
                item.isStack = true;
                item.stackType = st.type;
                item.sourceOffset = globalSourceOffset++;
                item.nominalHeight = charHeight;
                item.widthFactor = widthFactor;
                item.totalSlashAngle = clampSlashAngle(slashRad + (styleSynthItalic ? kSyntheticItalicRad : 0.0));
                item.trackingFactor = fmt.trackingFactor;
                item.vertAlign = fmt.vertAlign;

                const double subH = charHeight * kStackScale;
                item.stackTop = buildStackSubItems(st.topText, fmt, subH, widthFactor, slashRad,
                                                   primaryFont, bigFont, styleSynthItalic,
                                                   continuousLineTypeId, fm, layout.styleRunsMut(),
                                                   item.stackTopWidth);
                item.stackBottom = buildStackSubItems(st.bottomText, fmt, subH, widthFactor, slashRad,
                                                      primaryFont, bigFont, styleSynthItalic,
                                                      continuousLineTypeId, fm, layout.styleRunsMut(),
                                                      item.stackBottomWidth);
                item.advance = std::max(item.stackTopWidth, item.stackBottomWidth);
                item.ascender = std::max(charHeight, subH * 1.4);
                item.descender = std::max(0.25 * charHeight, subH * 0.25);

                DmTextStyleRun sr;
                sr.font = primaryFont;
                sr.color = fmt.color.value_or(DmColor::byLayer());
                sr.lineWeight = DM::Width00;
                sr.lineTypeId = continuousLineTypeId;
                sr.nominalHeight = charHeight;
                sr.widthFactor = widthFactor;
                sr.slashAngle = item.totalSlashAngle;
                sr.bold = fmt.bold;
                sr.italic = fmt.italic || styleSynthItalic;
                sr.underline = fmt.underline;
                sr.strikethrough = fmt.strikethrough;
                sr.overline = fmt.overline;
                item.styleRunIndex = internStyleRun(layout.styleRunsMut(), sr);
                paraItems.push_back(std::move(item));
                continue;
            }

            const QString& text = span.text;
            const int n = text.size();
            int i = 0;
            while (i < n)
            {
                char32_t cp = 0;
                if (text.at(i).isHighSurrogate() && i + 1 < n && text.at(i + 1).isLowSurrogate())
                {
                    cp = QChar::surrogateToUcs4(text.at(i), text.at(i + 1));
                    i += 2;
                }
                else
                {
                    cp = static_cast<char32_t>(text.at(i).unicode());
                    ++i;
                }
                paraItems.push_back(makeMTextCharItem(cp, globalSourceOffset++, fmt, charHeight, widthFactor,
                                                      slashRad, primaryFont, bigFont, styleSynthItalic,
                                                      continuousLineTypeId, fm, layout.styleRunsMut()));
            }
        }

        if (paraItems.empty())
        {
            BuiltLine emptyLine;
            emptyLine.paragraphIndex = static_cast<std::uint32_t>(pi);
            emptyLine.align = para.align;
            emptyLine.isLastLineOfParagraph = true;
            emptyLine.lineHeight = baseHeight;
            emptyLine.lineDescender = style.primaryFont
                ? std::max(0.0, style.primaryFont->metrics().descender * baseHeight)
                : 0.25 * baseHeight;
            emptyLine.lineHeightWithSpace = emptyLine.lineHeight * LINE_HEIGHT_PER_CHAR_HEIGHT * lineSpacingFactor;
            builtLines.push_back(std::move(emptyLine));
            continue;
        }

        const std::vector<WrappedLineRange> wrapped = wrapParagraphItems(paraItems, defineWidth);
        for (std::size_t li = 0; li < wrapped.size(); ++li)
        {
            const WrappedLineRange& range = wrapped[li];
            BuiltLine bl;
            bl.paragraphIndex = static_cast<std::uint32_t>(pi);
            bl.align = para.align;
            bl.isLastLineOfParagraph = (li + 1 == wrapped.size());
            bl.trimCount = range.trimEnd - range.begin;
            bl.items.reserve(range.end - range.begin);
            double maxH = 0.0;
            double maxDesc = 0.0;
            for (std::size_t k = range.begin; k < range.end; ++k)
            {
                const MTextItem& src = paraItems[k];
                if (k < range.trimEnd)
                {
                    bl.trimmedWidth += src.advance;
                }
                maxH = std::max(maxH, src.ascender);
                maxDesc = std::max(maxDesc, src.descender);
                bl.items.push_back(src);
            }
            bl.lineHeight = maxH > 0.0 ? maxH : baseHeight;
            bl.lineDescender = maxDesc;
            bl.lineHeightWithSpace = bl.lineHeight * LINE_HEIGHT_PER_CHAR_HEIGHT * lineSpacingFactor;
            builtLines.push_back(std::move(bl));
        }

        // 段落间逻辑偏移（代表换行符）
        if (pi + 1 < ast.paragraphs.size())
        {
            ++globalSourceOffset;
        }
    }

    if (builtLines.empty())
    {
        return layout;
    }

    // 2. 计算总内容宽高与整体垂直对正偏移
    double totalContentHeight = 0.0;
    double maxContentWidth = 0.0;
    for (std::size_t li = 0; li < builtLines.size(); ++li)
    {
        const BuiltLine& bl = builtLines[li];
        maxContentWidth = std::max(maxContentWidth, bl.trimmedWidth);
        if (li + 1 == builtLines.size())
        {
            totalContentHeight += bl.lineHeight + bl.lineDescender;
        }
        else
        {
            totalContentHeight += bl.lineHeightWithSpace;
        }
    }

    const double alignRefWidth = defineWidth > 0.0 ? defineWidth : maxContentWidth;
    double vOffset = 0.0;
    const bool isVMid = (justification == EMTextMode::kTextMiddleLeft
                         || justification == EMTextMode::kTextMiddleCenter
                         || justification == EMTextMode::kTextMiddleRight);
    const bool isVBot = (justification == EMTextMode::kTextBottomLeft
                         || justification == EMTextMode::kTextBottomCenter
                         || justification == EMTextMode::kTextBottomRight);
    if (isVMid)
    {
        vOffset = (defineHeight > 0.0)
            ? -0.5 * (defineHeight - totalContentHeight)
            : 0.5 * totalContentHeight;
    }
    else if (isVBot)
    {
        vOffset = (defineHeight > 0.0)
            ? -(defineHeight - totalContentHeight)
            : totalContentHeight;
    }

    // 3. 一次性构造文字旋转平移矩阵 M_text
    const double angle = data.getAngle();
    const GiTransform textTransform =
        GiTransform::translation(data.position().asVector())
        * GiTransform::rotation(angle);

    // 4. 逐行定位字形与堆叠子项、应用 6 种段落对齐、合并倾斜装饰线
    double cursorTopY = vOffset;
    for (std::size_t li = 0; li < builtLines.size(); ++li)
    {
        const BuiltLine& bl = builtLines[li];
        const double baselineY = cursorTopY - bl.lineHeight;
        const DmMTextParagraphAlign effAlign = effectiveParagraphAlign(bl.align, justification);
        const std::size_t activeCount = std::min(bl.trimCount, bl.items.size());

        double startX = 0.0;
        double extraSpaceGap = 0.0;
        double extraCharGap = 0.0;
        const double freeSpace = alignRefWidth - bl.trimmedWidth;

        if (effAlign == DmMTextParagraphAlign::Center)
        {
            startX = 0.5 * (alignRefWidth - bl.trimmedWidth);
        }
        else if (effAlign == DmMTextParagraphAlign::Right)
        {
            startX = alignRefWidth - bl.trimmedWidth;
        }
        else if (effAlign == DmMTextParagraphAlign::Justify && !bl.isLastLineOfParagraph
                 && freeSpace > 0.0 && activeCount > 1)
        {
            std::size_t spaceCount = 0;
            for (std::size_t k = 0; k < activeCount; ++k)
            {
                if (bl.items[k].isSpace || bl.items[k].isTab)
                {
                    ++spaceCount;
                }
            }
            if (spaceCount > 0)
            {
                extraSpaceGap = freeSpace / static_cast<double>(spaceCount);
            }
            else
            {
                extraCharGap = freeSpace / static_cast<double>(activeCount - 1);
            }
        }
        else if (effAlign == DmMTextParagraphAlign::Distribute && activeCount > 0)
        {
            if (activeCount == 1)
            {
                startX = 0.5 * (alignRefWidth - bl.trimmedWidth);
            }
            else
            {
                extraCharGap = freeSpace / static_cast<double>(activeCount - 1);
            }
        }

        const std::size_t firstGlyphIdx = layout.glyphs().size();
        double x = startX;
        double lineVisualWidth = bl.trimmedWidth;
        if (effAlign == DmMTextParagraphAlign::Distribute && activeCount > 1)
        {
            lineVisualWidth = alignRefWidth;
        }
        else if (effAlign == DmMTextParagraphAlign::Justify && !bl.isLastLineOfParagraph
                 && freeSpace > 0.0 && activeCount > 1)
        {
            lineVisualWidth = alignRefWidth;
        }

        for (std::size_t k = 0; k < bl.items.size(); ++k)
        {
            const MTextItem& item = bl.items[k];
            double itemY = baselineY;
            if (item.vertAlign == DmMTextVertAlign::Middle)
            {
                itemY = baselineY + 0.5 * (bl.lineHeight - item.nominalHeight);
            }
            else if (item.vertAlign == DmMTextVertAlign::Top)
            {
                itemY = cursorTopY - item.nominalHeight;
            }

            if (item.isStack)
            {
                const double boxW = std::max(item.stackTopWidth, item.stackBottomWidth);
                const double topX = x + 0.5 * (boxW - item.stackTopWidth);
                const double botX = x + 0.5 * (boxW - item.stackBottomWidth);
                const double midY = itemY + 0.5 * item.nominalHeight;
                const double topY = midY + kStackGapFactor * item.nominalHeight;
                const double botY = midY - (kStackScale + kStackGapFactor) * item.nominalHeight;

                double sx = topX;
                for (const MTextItem& sub : item.stackTop)
                {
                    DmLayoutGlyph g;
                    g.font = sub.font;
                    g.code = sub.code;
                    g.styleRunIndex = sub.styleRunIndex;
                    g.sourceOffset = item.sourceOffset;
                    g.paragraphIndex = bl.paragraphIndex;
                    g.baselinePos = GePoint3d(sx, topY, 0.0);
                    g.advance = sub.advance;
                    g.isWhitespace = sub.isWhitespace;
                    g.transform = textTransform * makeCharTransform(
                        sub.nominalHeight, sub.widthFactor, sub.totalSlashAngle, sx, topY);
                    layout.glyphsMut().push_back(g);
                    sx += sub.advance;
                }

                sx = botX;
                for (const MTextItem& sub : item.stackBottom)
                {
                    DmLayoutGlyph g;
                    g.font = sub.font;
                    g.code = sub.code;
                    g.styleRunIndex = sub.styleRunIndex;
                    g.sourceOffset = item.sourceOffset;
                    g.paragraphIndex = bl.paragraphIndex;
                    g.baselinePos = GePoint3d(sx, botY, 0.0);
                    g.advance = sub.advance;
                    g.isWhitespace = sub.isWhitespace;
                    g.transform = textTransform * makeCharTransform(
                        sub.nominalHeight, sub.widthFactor, sub.totalSlashAngle, sx, botY);
                    layout.glyphsMut().push_back(g);
                    sx += sub.advance;
                }

                if (item.stackType == DmMTextStackType::Horizontal)
                {
                    const double dx = (midY - baselineY) * std::tan(clampSlashAngle(item.totalSlashAngle));
                    layout.decorationsMut().push_back(DmLayoutDecoration{
                        textTransform.apply(GePoint3d(x + dx, midY, 0.0)),
                        textTransform.apply(GePoint3d(x + boxW + dx, midY, 0.0)),
                        item.styleRunIndex
                    });
                }
            }
            else
            {
                DmLayoutGlyph g;
                g.font = item.font;
                g.code = item.code;
                g.styleRunIndex = item.styleRunIndex;
                g.sourceOffset = item.sourceOffset;
                g.paragraphIndex = bl.paragraphIndex;
                g.baselinePos = GePoint3d(x, itemY, 0.0);
                g.advance = item.advance;
                g.isWhitespace = item.isWhitespace;
                g.transform = textTransform * makeCharTransform(
                    item.nominalHeight, item.widthFactor, item.totalSlashAngle, x, itemY);
                layout.glyphsMut().push_back(g);
            }

            x += item.advance;
            if (k + 1 < activeCount)
            {
                if (extraSpaceGap > 0.0 && (item.isSpace || item.isTab))
                {
                    x += extraSpaceGap;
                }
                else if (extraCharGap != 0.0)
                {
                    x += extraCharGap;
                }
            }
        }

        const std::size_t endGlyphIdx = layout.glyphs().size();
        emitLineDecorations(layout.glyphs(), firstGlyphIdx, endGlyphIdx,
                            layout.styleRuns(), textTransform, layout.decorationsMut());

        DmLayoutLine lineMeta;
        lineMeta.firstGlyph = static_cast<std::uint32_t>(firstGlyphIdx);
        lineMeta.glyphCount = static_cast<std::uint32_t>(endGlyphIdx - firstGlyphIdx);
        lineMeta.paragraphIndex = bl.paragraphIndex;
        lineMeta.baselineY = baselineY;
        lineMeta.topY = cursorTopY;
        lineMeta.bottomY = baselineY - bl.lineDescender;
        lineMeta.lineHeight = bl.lineHeight;
        lineMeta.lineHeightWithSpace = bl.lineHeightWithSpace;
        lineMeta.width = lineVisualWidth;
        layout.linesMut().push_back(lineMeta);

        cursorTopY -= bl.lineHeightWithSpace;
    }

    layout.setUsedWidth(defineWidth > 0.0 ? std::min(maxContentWidth, defineWidth) : maxContentWidth);
    layout.setUsedHeight(totalContentHeight);
    layout.setEffectiveHeight(baseHeight);
    layout.setEffectiveWidthFactor(baseWidthFactor);
    layout.setEffectiveAngle(angle);
    layout.setComputedPosition(data.position());
    layout.recomputeBounds();
    return layout;
}

DmTextLayout DmTextLayoutEngine::layoutMultiLineString(const MTextData& data,
                                                       const DmTextStyle* style,
                                                       DmTypedId<DmLineType> continuousLineTypeId,
                                                       DmFontManager* fontManager)
{
    const DmTextLayoutStyle resolved = resolveStyle(style, fontManager);
    return layoutMultiLineString(data, resolved, continuousLineTypeId, fontManager);
}

DmTextLayout DmTextLayoutEngine::layoutMultiLineString(const MTextData& data,
                                                       const DmTextLayoutStyle& style,
                                                       DmTypedId<DmLineType> continuousLineTypeId,
                                                       DmFontManager* fontManager)
{
    DmMTextFormat baseFormat;
    baseFormat.color = DmColor::byLayer();
    baseFormat.aciColorIndex = 256;
    const DmMTextAst ast = DmMTextParser::parse(data.getTextString(), baseFormat);
    return layoutMultiLine(data, ast, style, continuousLineTypeId, fontManager);
}
