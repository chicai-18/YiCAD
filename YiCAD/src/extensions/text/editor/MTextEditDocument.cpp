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

/// @file MTextEditDocument.cpp
/// @brief 多行文字编辑期纯值富文本模型实现

#include "MTextEditDocument.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <unordered_map>

#include <QChar>

#include "DmFontManager.h"
#include "DmMText.h"
#include "DmTextLayoutEngine.h"
#include "DmTextStyle.h"
#include "IDmFont.h"
#include "MTextData.h"

namespace
{
constexpr double kPi = 3.1415926535897932384626433832795;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;
constexpr double kMinWidthFactor = 1.0e-4;
constexpr double kMaxSlashAngleRad = 85.0 * kDegToRad;
constexpr double kEps = 1.0e-9;

bool nearEq(double a, double b) noexcept
{
    return std::fabs(a - b) <= kEps * (1.0 + std::max(std::fabs(a), std::fabs(b)));
}

double clampWidthFactor(double wf) noexcept
{
    if (!std::isfinite(wf) || wf < kMinWidthFactor)
    {
        return kMinWidthFactor;
    }
    return wf;
}

double clampSlashAngleRad(double rad) noexcept
{
    if (!std::isfinite(rad))
    {
        return 0.0;
    }
    return std::clamp(rad, -kMaxSlashAngleRad, kMaxSlashAngleRad);
}

/// @brief 获取系统字体描述符在 UI/控制串中的显示族名（优先本地化族名）
QString displayFamilyOf(const DmFontDescriptor& desc, const QString& fallback)
{
    if (!desc.localizedFamilyName.isEmpty())
    {
        return desc.localizedFamilyName;
    }
    if (!desc.familyName.isEmpty())
    {
        return desc.familyName;
    }
    return fallback;
}

/// @brief 构造供 DmMTextParser / DmMTextSerializer 使用的基准格式
DmMTextFormat makeParserBaseFormat()
{
    DmMTextFormat base;
    base.color = DmColor::byLayer();
    base.aciColorIndex = 256;
    return base;
}

/// @brief 将 DmMTextParser 解析出的格式转化为编辑期绝对格式
MTextCharFormat charFormatFromParser(const DmMTextFormat& pf, const MTextCharFormat& defFmt)
{
    MTextCharFormat cf = defFmt;
    if (!pf.fontName.isEmpty())
    {
        cf.fontName = pf.fontName;
        cf.isShxFont = pf.isShxFont;
        cf.bold = pf.bold;
        cf.italic = pf.italic;
        cf.charset = pf.charset;
        cf.pitchAndFamily = pf.pitchAndFamily;
    }
    if (pf.color.has_value())
    {
        cf.color = *pf.color;
        cf.aciColorIndex = pf.aciColorIndex;
    }
    if (pf.heightIsAbsolute && pf.height > 0.0)
    {
        cf.height = pf.height;
    }
    else if (pf.heightFactor > 0.0)
    {
        cf.height = defFmt.height * pf.heightFactor;
    }
    if (pf.widthFactorIsAbsolute)
    {
        cf.widthFactor = clampWidthFactor(pf.widthFactor);
    }
    else
    {
        cf.widthFactor = clampWidthFactor(defFmt.widthFactor * pf.widthFactor);
    }
    if (pf.obliqueDeg.has_value())
    {
        cf.slashAngle = clampSlashAngleRad(*pf.obliqueDeg * kDegToRad);
    }
    cf.trackingFactor = pf.trackingFactor;
    cf.vertAlign = pf.vertAlign;
    cf.underline = pf.underline;
    cf.strikethrough = pf.strikethrough;
    cf.overline = pf.overline;
    return cf;
}

/// @brief 将编辑期绝对格式转化为紧凑 DmMTextFormat（相对样式默认格式差异最小化）
DmMTextFormat parserFormatFromChar(const MTextCharFormat& cf,
                                   const MTextCharFormat& defFmt,
                                   const DmMTextFormat& parserBase)
{
    DmMTextFormat pf = parserBase;
    const bool sameFont = (cf.fontName == defFmt.fontName)
        && (cf.isShxFont == defFmt.isShxFont)
        && (cf.bold == defFmt.bold)
        && (cf.italic == defFmt.italic)
        && (cf.charset == defFmt.charset)
        && (cf.pitchAndFamily == defFmt.pitchAndFamily);
    if (!sameFont && !cf.fontName.isEmpty())
    {
        pf.fontName = cf.fontName;
        pf.isShxFont = cf.isShxFont;
        pf.bold = cf.bold;
        pf.italic = cf.italic;
        pf.charset = cf.charset;
        pf.pitchAndFamily = cf.pitchAndFamily;
    }

    if (cf.color != defFmt.color || cf.aciColorIndex != defFmt.aciColorIndex)
    {
        pf.color = cf.color;
        pf.aciColorIndex = cf.aciColorIndex;
    }

    if (!nearEq(cf.height, defFmt.height))
    {
        if (defFmt.height > 1.0e-12)
        {
            pf.heightIsAbsolute = false;
            pf.heightFactor = cf.height / defFmt.height;
        }
        else
        {
            pf.heightIsAbsolute = true;
            pf.height = cf.height;
        }
    }

    if (!nearEq(cf.widthFactor, defFmt.widthFactor))
    {
        pf.widthFactorIsAbsolute = true;
        pf.widthFactor = clampWidthFactor(cf.widthFactor);
    }

    if (!nearEq(cf.slashAngle, defFmt.slashAngle))
    {
        pf.obliqueDeg = std::clamp(cf.slashAngle * kRadToDeg, -85.0, 85.0);
    }

    pf.trackingFactor = cf.trackingFactor;
    pf.vertAlign = cf.vertAlign;
    pf.underline = cf.underline;
    pf.strikethrough = cf.strikethrough;
    pf.overline = cf.overline;
    return pf;
}

/// @brief 按掩码合并字符格式
void applyFormatWithMask(MTextCharFormat& dst, const MTextCharFormat& src, std::uint32_t mask) noexcept
{
    if (mask & MTextFmt_Font)
    {
        dst.fontName = src.fontName;
        dst.isShxFont = src.isShxFont;
        dst.charset = src.charset;
        dst.pitchAndFamily = src.pitchAndFamily;
    }
    if (mask & MTextFmt_Bold)
    {
        dst.bold = src.bold;
    }
    if (mask & MTextFmt_Italic)
    {
        dst.italic = src.italic;
    }
    if (mask & MTextFmt_Color)
    {
        dst.color = src.color;
        dst.aciColorIndex = src.aciColorIndex;
    }
    if (mask & MTextFmt_Height)
    {
        dst.height = std::max(1.0e-9, src.height);
    }
    if (mask & MTextFmt_WidthFactor)
    {
        dst.widthFactor = clampWidthFactor(src.widthFactor);
    }
    if (mask & MTextFmt_Oblique)
    {
        dst.slashAngle = clampSlashAngleRad(src.slashAngle);
    }
    if (mask & MTextFmt_Underline)
    {
        dst.underline = src.underline;
    }
    if (mask & MTextFmt_Strikethrough)
    {
        dst.strikethrough = src.strikethrough;
    }
    if (mask & MTextFmt_Overline)
    {
        dst.overline = src.overline;
    }
    if (mask & MTextFmt_Tracking)
    {
        dst.trackingFactor = src.trackingFactor;
    }
    if (mask & MTextFmt_VertAlign)
    {
        dst.vertAlign = src.vertAlign;
    }
}

/// @brief 向段落 AST 追加字符或堆叠节点，合并相邻同格式普通 span
void appendStyledCharToAstPara(DmMTextParagraphAst& para,
                               const MTextStyledChar& sc,
                               const MTextCharFormat& defFmt,
                               const DmMTextFormat& parserBase)
{
    const DmMTextFormat pf = parserFormatFromChar(sc.format, defFmt, parserBase);
    if (sc.isStack())
    {
        DmMTextSpan span;
        span.format = pf;
        span.stack = sc.stack;
        para.spans.push_back(std::move(span));
        return;
    }
    const QString text = QString::fromUcs4(&sc.code, 1);
    if (!para.spans.empty() && !para.spans.back().isStack() && para.spans.back().format == pf)
    {
        para.spans.back().text += text;
        return;
    }
    DmMTextSpan span;
    span.text = text;
    span.format = pf;
    para.spans.push_back(std::move(span));
}

/// @brief 解析单个 Unicode 码点数组并填充 MTextEditParagraph
void appendQStringToPara(MTextEditParagraph& para, const QString& text, const MTextCharFormat& fmt)
{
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
        MTextStyledChar sc;
        sc.code = cp;
        sc.format = fmt;
        para.chars.push_back(std::move(sc));
    }
}

/// @brief 按顺序比较并规范化两个 MTextPos
std::pair<MTextPos, MTextPos> orderPositions(MTextPos a, MTextPos b) noexcept
{
    if (a <= b)
    {
        return {a, b};
    }
    return {b, a};
}
} // namespace

MTextEditDocument::MTextEditDocument()
{
    m_paragraphs.emplace_back();
}

void MTextEditDocument::ensureNonEmpty() noexcept
{
    if (m_paragraphs.empty())
    {
        m_paragraphs.emplace_back();
    }
}

MTextCharFormat MTextEditDocument::defaultCharFormat(const DmTextStyle* style, double baseCharHeight)
{
    MTextCharFormat fmt;
    fmt.color = DmColor::byLayer();
    fmt.aciColorIndex = 256;
    fmt.height = baseCharHeight > 0.0 ? baseCharHeight : DEFAULT_TEXT_HEIGHT;
    fmt.widthFactor = 1.0;
    fmt.slashAngle = 0.0;

    if (!style)
    {
        fmt.fontName = QString::fromLatin1(DEFAULT_FONT_FAMILY_NAME);
        fmt.isShxFont = false;
        return fmt;
    }

    const DmTextStyleData* d = style->getDataConstPtr();
    if (!d)
    {
        fmt.fontName = QString::fromLatin1(DEFAULT_FONT_FAMILY_NAME);
        fmt.isShxFont = false;
        return fmt;
    }

    if (baseCharHeight <= 0.0)
    {
        fmt.height = style->getValidDefaultHeight();
    }
    fmt.widthFactor = clampWidthFactor(d->widthFactor);
    fmt.slashAngle = clampSlashAngleRad(d->slashAngle);

    if (d->isSystemFont && d->invalidSysFontFamily.isEmpty())
    {
        fmt.isShxFont = false;
        fmt.bold = d->isSysFontBold;
        fmt.italic = d->isSysFontItalic;
        if (IDmFont* sys = style->resolveSystemFont())
        {
            fmt.fontName = displayFamilyOf(sys->descriptor(), d->sysFontFamily);
        }
        else if (!d->sysFontFamily.isEmpty())
        {
            fmt.fontName = d->sysFontFamily;
        }
        else
        {
            fmt.fontName = QString::fromLatin1(DEFAULT_FONT_FAMILY_NAME);
        }
    }
    else if (!d->isSystemFont && d->invalidAsciiFont.isEmpty() && !d->asciiFontFileName.isEmpty())
    {
        fmt.isShxFont = true;
        fmt.fontName = d->asciiFontFileName;
        fmt.bold = false;
        fmt.italic = false;
    }
    else
    {
        fmt.isShxFont = false;
        fmt.fontName = QString::fromLatin1(DEFAULT_FONT_FAMILY_NAME);
        fmt.bold = false;
        fmt.italic = false;
    }

    return fmt;
}

MTextDocFragment MTextEditDocument::fragmentFromPlainText(const QString& text, const MTextCharFormat& fmt)
{
    MTextDocFragment frag;
    frag.paragraphs.emplace_back();
    const int n = text.size();
    int i = 0;
    while (i < n)
    {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('\r'))
        {
            if (i + 1 < n && text.at(i + 1) == QLatin1Char('\n'))
            {
                ++i;
            }
            frag.paragraphs.emplace_back();
            ++i;
            continue;
        }
        if (ch == QLatin1Char('\n'))
        {
            frag.paragraphs.emplace_back();
            ++i;
            continue;
        }
        if (ch.isHighSurrogate() && i + 1 < n && text.at(i + 1).isLowSurrogate())
        {
            MTextStyledChar sc;
            sc.code = QChar::surrogateToUcs4(ch, text.at(i + 1));
            sc.format = fmt;
            frag.paragraphs.back().chars.push_back(std::move(sc));
            i += 2;
        }
        else
        {
            MTextStyledChar sc;
            sc.code = static_cast<char32_t>(ch.unicode());
            sc.format = fmt;
            frag.paragraphs.back().chars.push_back(std::move(sc));
            ++i;
        }
    }
    return frag;
}

MTextDocFragment MTextEditDocument::fragmentFromMTextContent(const QString& content,
                                                             const DmTextStyle* style,
                                                             double baseCharHeight,
                                                             DmMTextParagraphAlign fallbackAlign)
{
    MTextDocFragment frag;
    const MTextCharFormat defFmt = defaultCharFormat(style, baseCharHeight);
    const DmMTextFormat parserBase = makeParserBaseFormat();
    const DmMTextAst ast = DmMTextParser::parse(content, parserBase);
    if (ast.paragraphs.empty())
    {
        MTextEditParagraph emptyPara;
        emptyPara.align = fallbackAlign;
        frag.paragraphs.push_back(std::move(emptyPara));
        return frag;
    }

    frag.paragraphs.reserve(ast.paragraphs.size());
    for (const DmMTextParagraphAst& pAst : ast.paragraphs)
    {
        MTextEditParagraph ep;
        ep.align = (pAst.align == DmMTextParagraphAlign::Default) ? fallbackAlign : pAst.align;
        for (const DmMTextSpan& span : pAst.spans)
        {
            const MTextCharFormat cf = charFormatFromParser(span.format, defFmt);
            if (span.isStack())
            {
                MTextStyledChar sc;
                sc.code = 0;
                sc.format = cf;
                sc.stack = span.stack;
                ep.chars.push_back(std::move(sc));
            }
            else
            {
                appendQStringToPara(ep, span.text, cf);
            }
        }
        frag.paragraphs.push_back(std::move(ep));
    }
    return frag;
}

void MTextEditDocument::reset(DmMTextParagraphAlign initialAlign)
{
    m_paragraphs.clear();
    MTextEditParagraph p;
    p.align = initialAlign;
    m_paragraphs.push_back(std::move(p));
    m_visualLines.clear();
    m_usedWidth = 0.0;
    m_usedHeight = 0.0;
}

void MTextEditDocument::loadFromContent(const QString& content, const DmTextStyle* style, double baseCharHeight)
{
    MTextDocFragment frag = fragmentFromMTextContent(content, style, baseCharHeight, DmMTextParagraphAlign::Default);
    m_paragraphs = std::move(frag.paragraphs);
    ensureNonEmpty();
    m_visualLines.clear();
}

void MTextEditDocument::loadFromMText(const DmMText& mtext)
{
    loadFromContent(mtext.getContent(), mtext.getStyle(), mtext.getCharHeight());
}

DmMTextAst MTextEditDocument::toAst(const DmTextStyle* style, double baseCharHeight) const
{
    DmMTextAst ast;
    const MTextCharFormat defFmt = defaultCharFormat(style, baseCharHeight);
    const DmMTextFormat parserBase = makeParserBaseFormat();
    ast.paragraphs.reserve(m_paragraphs.size());
    for (const MTextEditParagraph& ep : m_paragraphs)
    {
        DmMTextParagraphAst pAst;
        pAst.align = ep.align;
        for (const MTextStyledChar& sc : ep.chars)
        {
            appendStyledCharToAstPara(pAst, sc, defFmt, parserBase);
        }
        ast.paragraphs.push_back(std::move(pAst));
    }
    return ast;
}

DmMTextAst MTextEditDocument::toRangeAst(MTextPos a, MTextPos b,
                                         const DmTextStyle* style, double baseCharHeight) const
{
    DmMTextAst ast;
    auto [start, end] = orderPositions(clampPos(a), clampPos(b));
    if (start == end)
    {
        return ast;
    }
    const MTextCharFormat defFmt = defaultCharFormat(style, baseCharHeight);
    const DmMTextFormat parserBase = makeParserBaseFormat();

    for (int p = start.para; p <= end.para; ++p)
    {
        const MTextEditParagraph& ep = m_paragraphs[static_cast<std::size_t>(p)];
        const int colStart = (p == start.para) ? start.offset : 0;
        const int colEnd = (p == end.para) ? end.offset : static_cast<int>(ep.chars.size());
        DmMTextParagraphAst pAst;
        pAst.align = ep.align;
        for (int c = colStart; c < colEnd; ++c)
        {
            appendStyledCharToAstPara(pAst, ep.chars[static_cast<std::size_t>(c)], defFmt, parserBase);
        }
        ast.paragraphs.push_back(std::move(pAst));
    }
    return ast;
}

QString MTextEditDocument::serialize(const DmTextStyle* style, double baseCharHeight) const
{
    const DmMTextAst ast = toAst(style, baseCharHeight);
    return DmMTextSerializer::serialize(ast, makeParserBaseFormat());
}

QString MTextEditDocument::serializeRange(MTextPos a, MTextPos b,
                                          const DmTextStyle* style, double baseCharHeight) const
{
    const DmMTextAst ast = toRangeAst(a, b, style, baseCharHeight);
    return DmMTextSerializer::serialize(ast, makeParserBaseFormat());
}

QString MTextEditDocument::plainText() const
{
    return plainTextRange(startPos(), endPos());
}

QString MTextEditDocument::plainTextRange(MTextPos a, MTextPos b) const
{
    auto [start, end] = orderPositions(clampPos(a), clampPos(b));
    if (start == end)
    {
        return QString();
    }
    QString out;
    for (int p = start.para; p <= end.para; ++p)
    {
        if (p > start.para)
        {
            out += QLatin1Char('\n');
        }
        const MTextEditParagraph& ep = m_paragraphs[static_cast<std::size_t>(p)];
        const int colStart = (p == start.para) ? start.offset : 0;
        const int colEnd = (p == end.para) ? end.offset : static_cast<int>(ep.chars.size());
        for (int c = colStart; c < colEnd; ++c)
        {
            const MTextStyledChar& sc = ep.chars[static_cast<std::size_t>(c)];
            if (sc.isStack())
            {
                const DmMTextStackData& st = *sc.stack;
                out += st.topText;
                if (st.type == DmMTextStackType::Horizontal)
                {
                    out += QLatin1Char('/');
                }
                else if (st.type == DmMTextStackType::Diagonal)
                {
                    out += QLatin1Char('#');
                }
                else
                {
                    out += QLatin1Char('^');
                }
                out += st.bottomText;
            }
            else
            {
                out += QString::fromUcs4(&sc.code, 1);
            }
        }
    }
    return out;
}

bool MTextEditDocument::isEmptyText() const noexcept
{
    for (const MTextEditParagraph& ep : m_paragraphs)
    {
        for (const MTextStyledChar& sc : ep.chars)
        {
            if (!sc.isWhitespace())
            {
                return false;
            }
        }
    }
    return true;
}

DmMTextParagraphAlign MTextEditDocument::paragraphAlign(int paraIdx) const noexcept
{
    if (paraIdx >= 0 && paraIdx < static_cast<int>(m_paragraphs.size()))
    {
        return m_paragraphs[static_cast<std::size_t>(paraIdx)].align;
    }
    return DmMTextParagraphAlign::Default;
}

MTextPos MTextEditDocument::clampPos(MTextPos pos) const noexcept
{
    if (m_paragraphs.empty())
    {
        return MTextPos{0, 0};
    }
    const int p = std::clamp(pos.para, 0, static_cast<int>(m_paragraphs.size()) - 1);
    const int len = static_cast<int>(m_paragraphs[static_cast<std::size_t>(p)].chars.size());
    const int off = std::clamp(pos.offset, 0, len);
    return MTextPos{p, off};
}

MTextPos MTextEditDocument::endPos() const noexcept
{
    if (m_paragraphs.empty())
    {
        return MTextPos{0, 0};
    }
    const int lastPara = static_cast<int>(m_paragraphs.size()) - 1;
    const int lastLen = static_cast<int>(m_paragraphs[static_cast<std::size_t>(lastPara)].chars.size());
    return MTextPos{lastPara, lastLen};
}

int MTextEditDocument::posToLinearIndex(MTextPos pos) const noexcept
{
    const MTextPos clamped = clampPos(pos);
    int idx = 0;
    for (int p = 0; p < clamped.para; ++p)
    {
        idx += static_cast<int>(m_paragraphs[static_cast<std::size_t>(p)].chars.size()) + 1;
    }
    return idx + clamped.offset;
}

MTextPos MTextEditDocument::linearIndexToPos(int index) const noexcept
{
    if (m_paragraphs.empty() || index <= 0)
    {
        return MTextPos{0, 0};
    }
    int remaining = index;
    for (int p = 0; p < static_cast<int>(m_paragraphs.size()); ++p)
    {
        const int len = static_cast<int>(m_paragraphs[static_cast<std::size_t>(p)].chars.size());
        if (remaining <= len)
        {
            return MTextPos{p, remaining};
        }
        remaining -= (len + 1);
    }
    return endPos();
}

int MTextEditDocument::charCountBetween(MTextPos a, MTextPos b) const noexcept
{
    const int ia = posToLinearIndex(a);
    const int ib = posToLinearIndex(b);
    return std::abs(ib - ia);
}

std::optional<MTextCharFormat> MTextEditDocument::formatAtCursor(MTextPos pos) const
{
    const MTextPos p = clampPos(pos);
    if (m_paragraphs.empty())
    {
        return std::nullopt;
    }
    const MTextEditParagraph& ep = m_paragraphs[static_cast<std::size_t>(p.para)];
    if (p.offset > 0 && p.offset <= static_cast<int>(ep.chars.size()))
    {
        return ep.chars[static_cast<std::size_t>(p.offset - 1)].format;
    }
    if (p.offset < static_cast<int>(ep.chars.size()))
    {
        return ep.chars[static_cast<std::size_t>(p.offset)].format;
    }
    return std::nullopt;
}

std::optional<MTextCharFormat> MTextEditDocument::formatOfRangeStart(MTextPos a, MTextPos b) const
{
    auto [start, end] = orderPositions(clampPos(a), clampPos(b));
    if (start == end)
    {
        return formatAtCursor(start);
    }
    for (int p = start.para; p <= end.para; ++p)
    {
        const MTextEditParagraph& ep = m_paragraphs[static_cast<std::size_t>(p)];
        const int colStart = (p == start.para) ? start.offset : 0;
        const int colEnd = (p == end.para) ? end.offset : static_cast<int>(ep.chars.size());
        if (colStart < colEnd)
        {
            return ep.chars[static_cast<std::size_t>(colStart)].format;
        }
    }
    return formatAtCursor(start);
}

MTextEditDocument::ReplaceResult MTextEditDocument::replaceRange(MTextPos rawStart,
                                                                 MTextPos rawEnd,
                                                                 const MTextDocFragment& replacement)
{
    ensureNonEmpty();
    auto [start, end] = orderPositions(clampPos(rawStart), clampPos(rawEnd));

    // 确保替换片段至少有 1 个段落
    std::vector<MTextEditParagraph> replParas = replacement.paragraphs;
    if (replParas.empty())
    {
        MTextEditParagraph emptyP;
        emptyP.align = m_paragraphs[static_cast<std::size_t>(start.para)].align;
        replParas.push_back(std::move(emptyP));
    }

    // 1. 提取被删除片段（保留 start.para 原对齐方式与跨段末段对齐方式，满足严格对合性）
    ReplaceResult result;
    result.removed.paragraphs.reserve(static_cast<std::size_t>(end.para - start.para + 1));

    if (start.para == end.para)
    {
        MTextEditParagraph& p = m_paragraphs[static_cast<std::size_t>(start.para)];
        MTextEditParagraph rem;
        rem.align = p.align;
        if (end.offset > start.offset)
        {
            rem.chars.assign(p.chars.begin() + start.offset, p.chars.begin() + end.offset);
        }
        result.removed.paragraphs.push_back(std::move(rem));

        // 切出前缀与后缀
        std::vector<MTextStyledChar> prefix(p.chars.begin(), p.chars.begin() + start.offset);
        std::vector<MTextStyledChar> suffix(p.chars.begin() + end.offset, p.chars.end());

        if (replParas.size() == 1)
        {
            p.align = replParas[0].align;
            p.chars = std::move(prefix);
            const int newOff = static_cast<int>(p.chars.size() + replParas[0].chars.size());
            p.chars.insert(p.chars.end(), replParas[0].chars.begin(), replParas[0].chars.end());
            p.chars.insert(p.chars.end(), suffix.begin(), suffix.end());
            result.newEndPos = MTextPos{start.para, newOff};
        }
        else
        {
            const int lastReplIdx = static_cast<int>(replParas.size()) - 1;
            const int newOff = static_cast<int>(replParas[static_cast<std::size_t>(lastReplIdx)].chars.size());

            p.align = replParas[0].align;
            p.chars = std::move(prefix);
            p.chars.insert(p.chars.end(), replParas[0].chars.begin(), replParas[0].chars.end());

            std::vector<MTextEditParagraph> inserted;
            inserted.reserve(replParas.size() - 1);
            for (std::size_t i = 1; i < replParas.size(); ++i)
            {
                inserted.push_back(std::move(replParas[i]));
            }
            inserted.back().chars.insert(inserted.back().chars.end(), suffix.begin(), suffix.end());

            m_paragraphs.insert(m_paragraphs.begin() + start.para + 1,
                                std::make_move_iterator(inserted.begin()),
                                std::make_move_iterator(inserted.end()));
            result.newEndPos = MTextPos{start.para + lastReplIdx, newOff};
        }
    }
    else
    {
        MTextEditParagraph& firstP = m_paragraphs[static_cast<std::size_t>(start.para)];
        MTextEditParagraph& lastP = m_paragraphs[static_cast<std::size_t>(end.para)];

        // 收集被删除片段
        {
            MTextEditParagraph remFirst;
            remFirst.align = firstP.align;
            remFirst.chars.assign(firstP.chars.begin() + start.offset, firstP.chars.end());
            result.removed.paragraphs.push_back(std::move(remFirst));

            for (int pi = start.para + 1; pi < end.para; ++pi)
            {
                result.removed.paragraphs.push_back(m_paragraphs[static_cast<std::size_t>(pi)]);
            }

            MTextEditParagraph remLast;
            remLast.align = lastP.align;
            remLast.chars.assign(lastP.chars.begin(), lastP.chars.begin() + end.offset);
            result.removed.paragraphs.push_back(std::move(remLast));
        }

        std::vector<MTextStyledChar> prefix(firstP.chars.begin(), firstP.chars.begin() + start.offset);
        std::vector<MTextStyledChar> suffix(lastP.chars.begin() + end.offset, lastP.chars.end());

        // 删除中间与末段（start.para + 1 .. end.para）
        m_paragraphs.erase(m_paragraphs.begin() + start.para + 1,
                           m_paragraphs.begin() + end.para + 1);

        MTextEditParagraph& mergedFirst = m_paragraphs[static_cast<std::size_t>(start.para)];
        if (replParas.size() == 1)
        {
            mergedFirst.align = replParas[0].align;
            mergedFirst.chars = std::move(prefix);
            const int newOff = static_cast<int>(mergedFirst.chars.size() + replParas[0].chars.size());
            mergedFirst.chars.insert(mergedFirst.chars.end(),
                                     replParas[0].chars.begin(), replParas[0].chars.end());
            mergedFirst.chars.insert(mergedFirst.chars.end(), suffix.begin(), suffix.end());
            result.newEndPos = MTextPos{start.para, newOff};
        }
        else
        {
            const int lastReplIdx = static_cast<int>(replParas.size()) - 1;
            const int newOff = static_cast<int>(replParas[static_cast<std::size_t>(lastReplIdx)].chars.size());

            mergedFirst.align = replParas[0].align;
            mergedFirst.chars = std::move(prefix);
            mergedFirst.chars.insert(mergedFirst.chars.end(),
                                     replParas[0].chars.begin(), replParas[0].chars.end());

            std::vector<MTextEditParagraph> inserted;
            inserted.reserve(replParas.size() - 1);
            for (std::size_t i = 1; i < replParas.size(); ++i)
            {
                inserted.push_back(std::move(replParas[i]));
            }
            inserted.back().chars.insert(inserted.back().chars.end(), suffix.begin(), suffix.end());

            m_paragraphs.insert(m_paragraphs.begin() + start.para + 1,
                                std::make_move_iterator(inserted.begin()),
                                std::make_move_iterator(inserted.end()));
            result.newEndPos = MTextPos{start.para + lastReplIdx, newOff};
        }
    }

    ensureNonEmpty();
    return result;
}

std::vector<MTextCharFormat> MTextEditDocument::applyFormatRange(MTextPos a, MTextPos b,
                                                                 const MTextCharFormat& target,
                                                                 std::uint32_t mask)
{
    auto [start, end] = orderPositions(clampPos(a), clampPos(b));
    std::vector<MTextCharFormat> saved;
    if (start == end)
    {
        return saved;
    }
    for (int p = start.para; p <= end.para; ++p)
    {
        MTextEditParagraph& ep = m_paragraphs[static_cast<std::size_t>(p)];
        const int colStart = (p == start.para) ? start.offset : 0;
        const int colEnd = (p == end.para) ? end.offset : static_cast<int>(ep.chars.size());
        for (int c = colStart; c < colEnd; ++c)
        {
            MTextCharFormat& cf = ep.chars[static_cast<std::size_t>(c)].format;
            saved.push_back(cf);
            applyFormatWithMask(cf, target, mask);
        }
    }
    return saved;
}

void MTextEditDocument::restoreFormatRange(MTextPos a, MTextPos b,
                                           const std::vector<MTextCharFormat>& saved)
{
    auto [start, end] = orderPositions(clampPos(a), clampPos(b));
    if (start == end)
    {
        return;
    }
    std::size_t idx = 0;
    for (int p = start.para; p <= end.para; ++p)
    {
        MTextEditParagraph& ep = m_paragraphs[static_cast<std::size_t>(p)];
        const int colStart = (p == start.para) ? start.offset : 0;
        const int colEnd = (p == end.para) ? end.offset : static_cast<int>(ep.chars.size());
        for (int c = colStart; c < colEnd && idx < saved.size(); ++c)
        {
            ep.chars[static_cast<std::size_t>(c)].format = saved[idx++];
        }
    }
}

std::vector<DmMTextParagraphAlign> MTextEditDocument::setParagraphAlignments(int startPara, int endPara,
                                                                             DmMTextParagraphAlign align)
{
    ensureNonEmpty();
    const int p0 = std::clamp(std::min(startPara, endPara), 0, static_cast<int>(m_paragraphs.size()) - 1);
    const int p1 = std::clamp(std::max(startPara, endPara), 0, static_cast<int>(m_paragraphs.size()) - 1);
    std::vector<DmMTextParagraphAlign> saved;
    saved.reserve(static_cast<std::size_t>(p1 - p0 + 1));
    for (int p = p0; p <= p1; ++p)
    {
        saved.push_back(m_paragraphs[static_cast<std::size_t>(p)].align);
        m_paragraphs[static_cast<std::size_t>(p)].align = align;
    }
    return saved;
}

void MTextEditDocument::restoreParagraphAlignments(int startPara,
                                                   const std::vector<DmMTextParagraphAlign>& saved)
{
    for (std::size_t i = 0; i < saved.size(); ++i)
    {
        const int p = startPara + static_cast<int>(i);
        if (p >= 0 && p < static_cast<int>(m_paragraphs.size()))
        {
            m_paragraphs[static_cast<std::size_t>(p)].align = saved[i];
        }
    }
}

DmTextLayout MTextEditDocument::relayout(const MTextData& data,
                                         const DmTextStyle* style,
                                         DmTypedId<DmLineType> continuousLineTypeId)
{
    m_origin = data.position();
    const DmMTextAst ast = toAst(style, data.getCharHeight());
    DmTextLayout layout = DmTextLayoutEngine::layoutMultiLine(data, ast, style, continuousLineTypeId);
    m_usedWidth = layout.usedWidth();
    m_usedHeight = layout.usedHeight();

    // 预计算每段起始的全局线性偏移，用于将 DmLayoutGlyph::sourceOffset 精准反查为段内偏移
    std::vector<int> paraBaseLinear(m_paragraphs.size(), 0);
    int running = 0;
    for (std::size_t pi = 0; pi < m_paragraphs.size(); ++pi)
    {
        paraBaseLinear[pi] = running;
        running += static_cast<int>(m_paragraphs[pi].chars.size()) + 1;
    }

    m_visualLines.clear();
    const auto& lines = layout.lines();
    const auto& glyphs = layout.glyphs();
    const auto& styleRuns = layout.styleRuns();
    m_visualLines.reserve(lines.size());

    for (std::size_t li = 0; li < lines.size(); ++li)
    {
        const DmLayoutLine& lm = lines[li];
        const int pIdx = std::clamp(static_cast<int>(lm.paragraphIndex), 0,
                                    static_cast<int>(m_paragraphs.size()) - 1);
        const int baseLin = paraBaseLinear[static_cast<std::size_t>(pIdx)];
        const int paraLen = static_cast<int>(m_paragraphs[static_cast<std::size_t>(pIdx)].chars.size());

        VisualLine vl;
        vl.para = pIdx;
        vl.startX = m_origin.x + lm.startX;
        vl.topY = m_origin.y + lm.topY;
        vl.bottomY = m_origin.y + lm.bottomY;
        vl.baselineY = m_origin.y + lm.baselineY;
        vl.lineHeight = lm.lineHeight;
        vl.lineHeightWithSpace = lm.lineHeightWithSpace;

        const std::size_t gBegin = std::min<std::size_t>(lm.firstGlyph, glyphs.size());
        const std::size_t gEnd = std::min<std::size_t>(gBegin + lm.glyphCount, glyphs.size());

        // 按 sourceOffset 聚合同一个字符/堆叠节点的水平范围
        for (std::size_t gi = gBegin; gi < gEnd; ++gi)
        {
            const DmLayoutGlyph& g = glyphs[gi];
            const int localOff = std::clamp(static_cast<int>(g.sourceOffset) - baseLin, 0,
                                            std::max(0, paraLen - 1));
            const double gx0 = m_origin.x + g.baselinePos.x;
            const double gx1 = gx0 + g.advance;
            double gh = lm.lineHeight;
            if (g.styleRunIndex < styleRuns.size())
            {
                gh = styleRuns[g.styleRunIndex].nominalHeight;
            }
            if (!vl.charSlots.empty() && vl.charSlots.back().offset == localOff)
            {
                VisualSlot& back = vl.charSlots.back();
                back.leftX = std::min(back.leftX, gx0);
                back.rightX = std::max(back.rightX, gx1);
                back.height = std::max(back.height, gh);
            }
            else
            {
                vl.charSlots.push_back(VisualSlot{localOff, gx0, gx1, gh});
            }
        }

        if (!vl.charSlots.empty())
        {
            vl.startOffset = vl.charSlots.front().offset;
            vl.endOffset = std::min(paraLen, vl.charSlots.back().offset + 1);
            vl.isWrappedEnd = (li + 1 < lines.size()
                               && static_cast<int>(lines[li + 1].paragraphIndex) == pIdx);
        }
        else
        {
            vl.startOffset = 0;
            vl.endOffset = 0;
            vl.isWrappedEnd = false;
        }
        m_visualLines.push_back(std::move(vl));
    }

    // 兜底：若空文档未生成可视行，构造一行供光标定位
    if (m_visualLines.empty())
    {
        const double h = data.getCharHeight() > 0.0 ? data.getCharHeight() : DEFAULT_TEXT_HEIGHT;
        VisualLine vl;
        vl.para = 0;
        vl.startOffset = 0;
        vl.endOffset = 0;
        vl.startX = m_origin.x;
        vl.topY = m_origin.y;
        vl.baselineY = m_origin.y - h;
        vl.bottomY = m_origin.y - h * 1.25;
        vl.lineHeight = h;
        vl.lineHeightWithSpace = h * LINE_HEIGHT_PER_CHAR_HEIGHT * std::max(0.1, data.getLineSpacingFactor());
        m_visualLines.push_back(std::move(vl));
    }

    return layout;
}

double MTextEditDocument::slotEdgeX(const VisualLine& vl, int offset) const noexcept
{
    if (vl.charSlots.empty())
    {
        return vl.startX;
    }
    if (offset <= vl.charSlots.front().offset)
    {
        return vl.charSlots.front().leftX;
    }
    for (const VisualSlot& s : vl.charSlots)
    {
        if (offset == s.offset)
        {
            return s.leftX;
        }
        if (offset < s.offset)
        {
            return s.leftX;
        }
    }
    return vl.charSlots.back().rightX;
}

int MTextEditDocument::findVisualLineIndex(MTextPos pos, bool preferWrappedLineEnd) const noexcept
{
    if (m_visualLines.empty())
    {
        return -1;
    }
    const MTextPos p = clampPos(pos);
    int lastMatchInPara = -1;
    for (int i = 0; i < static_cast<int>(m_visualLines.size()); ++i)
    {
        const VisualLine& vl = m_visualLines[static_cast<std::size_t>(i)];
        if (vl.para != p.para)
        {
            continue;
        }
        lastMatchInPara = i;
        if (p.offset >= vl.startOffset && p.offset < vl.endOffset)
        {
            return i;
        }
        if (p.offset == vl.endOffset)
        {
            if (!vl.isWrappedEnd || preferWrappedLineEnd)
            {
                return i;
            }
        }
    }
    return lastMatchInPara >= 0 ? lastMatchInPara : 0;
}

MTextPos MTextEditDocument::hitTest(const GePoint3d& worldPos, bool* outAtWrappedLineEnd) const
{
    if (outAtWrappedLineEnd)
    {
        *outAtWrappedLineEnd = false;
    }
    if (m_visualLines.empty())
    {
        return MTextPos{0, 0};
    }

    int lineIdx = 0;
    if (worldPos.y >= m_visualLines.front().topY)
    {
        lineIdx = 0;
    }
    else if (worldPos.y <= m_visualLines.back().topY - m_visualLines.back().lineHeightWithSpace)
    {
        lineIdx = static_cast<int>(m_visualLines.size()) - 1;
    }
    else
    {
        double bestDy = std::numeric_limits<double>::max();
        for (int i = 0; i < static_cast<int>(m_visualLines.size()); ++i)
        {
            const VisualLine& vl = m_visualLines[static_cast<std::size_t>(i)];
            const double lineBot = vl.topY - vl.lineHeightWithSpace;
            if (worldPos.y <= vl.topY && worldPos.y >= lineBot)
            {
                lineIdx = i;
                break;
            }
            const double dy = std::min(std::fabs(worldPos.y - vl.topY), std::fabs(worldPos.y - lineBot));
            if (dy < bestDy)
            {
                bestDy = dy;
                lineIdx = i;
            }
        }
    }

    const VisualLine& vl = m_visualLines[static_cast<std::size_t>(lineIdx)];
    if (vl.charSlots.empty())
    {
        return clampPos(MTextPos{vl.para, vl.startOffset});
    }
    for (const VisualSlot& s : vl.charSlots)
    {
        const double mid = 0.5 * (s.leftX + s.rightX);
        if (worldPos.x < mid)
        {
            return clampPos(MTextPos{vl.para, s.offset});
        }
    }
    if (outAtWrappedLineEnd && vl.isWrappedEnd)
    {
        *outAtWrappedLineEnd = true;
    }
    return clampPos(MTextPos{vl.para, vl.endOffset});
}

MTextEditDocument::CursorGeom MTextEditDocument::cursorGeometry(MTextPos pos,
                                                                double fallbackHeight,
                                                                bool preferWrappedLineEnd) const
{
    CursorGeom geom;
    geom.height = fallbackHeight > 0.0 ? fallbackHeight : DEFAULT_TEXT_HEIGHT;
    geom.baselinePos = m_origin + GeVector3d(0.0, -geom.height, 0.0);

    const int li = findVisualLineIndex(pos, preferWrappedLineEnd);
    if (li < 0)
    {
        return geom;
    }
    const VisualLine& vl = m_visualLines[static_cast<std::size_t>(li)];
    const MTextPos p = clampPos(pos);
    geom.baselinePos = GePoint3d(slotEdgeX(vl, p.offset), vl.baselineY, 0.0);
    if (const auto fmt = formatAtCursor(p); fmt.has_value() && fmt->height > 0.0)
    {
        geom.height = fmt->height;
    }
    else if (vl.lineHeight > 0.0)
    {
        geom.height = vl.lineHeight;
    }
    return geom;
}

MTextPos MTextEditDocument::moveLeft(MTextPos pos) const noexcept
{
    const MTextPos p = clampPos(pos);
    if (p.offset > 0)
    {
        return MTextPos{p.para, p.offset - 1};
    }
    if (p.para > 0)
    {
        const int prevLen = static_cast<int>(m_paragraphs[static_cast<std::size_t>(p.para - 1)].chars.size());
        return MTextPos{p.para - 1, prevLen};
    }
    return p;
}

MTextPos MTextEditDocument::moveRight(MTextPos pos) const noexcept
{
    const MTextPos p = clampPos(pos);
    const int len = static_cast<int>(m_paragraphs[static_cast<std::size_t>(p.para)].chars.size());
    if (p.offset < len)
    {
        return MTextPos{p.para, p.offset + 1};
    }
    if (p.para + 1 < static_cast<int>(m_paragraphs.size()))
    {
        return MTextPos{p.para + 1, 0};
    }
    return p;
}

MTextPos MTextEditDocument::moveUp(MTextPos pos, double targetX, bool preferWrappedLineEnd) const
{
    const int li = findVisualLineIndex(pos, preferWrappedLineEnd);
    if (li <= 0)
    {
        return clampPos(pos);
    }
    const VisualLine& prev = m_visualLines[static_cast<std::size_t>(li - 1)];
    if (prev.charSlots.empty())
    {
        return clampPos(MTextPos{prev.para, prev.startOffset});
    }
    for (const VisualSlot& s : prev.charSlots)
    {
        if (targetX < 0.5 * (s.leftX + s.rightX))
        {
            return clampPos(MTextPos{prev.para, s.offset});
        }
    }
    return clampPos(MTextPos{prev.para, prev.endOffset});
}

MTextPos MTextEditDocument::moveDown(MTextPos pos, double targetX, bool preferWrappedLineEnd) const
{
    const int li = findVisualLineIndex(pos, preferWrappedLineEnd);
    if (li < 0 || li + 1 >= static_cast<int>(m_visualLines.size()))
    {
        return clampPos(pos);
    }
    const VisualLine& next = m_visualLines[static_cast<std::size_t>(li + 1)];
    if (next.charSlots.empty())
    {
        return clampPos(MTextPos{next.para, next.startOffset});
    }
    for (const VisualSlot& s : next.charSlots)
    {
        if (targetX < 0.5 * (s.leftX + s.rightX))
        {
            return clampPos(MTextPos{next.para, s.offset});
        }
    }
    return clampPos(MTextPos{next.para, next.endOffset});
}

std::vector<std::pair<GePoint3d, GePoint3d>> MTextEditDocument::selectionRects(MTextPos anchor,
                                                                               MTextPos active) const
{
    std::vector<std::pair<GePoint3d, GePoint3d>> rects;
    auto [start, end] = orderPositions(clampPos(anchor), clampPos(active));
    if (start == end || m_visualLines.empty())
    {
        return rects;
    }

    for (const VisualLine& vl : m_visualLines)
    {
        if (vl.para < start.para || vl.para > end.para)
        {
            continue;
        }
        const int selStart = (vl.para == start.para) ? start.offset : vl.startOffset;
        const int selEnd = (vl.para == end.para) ? end.offset : vl.endOffset;

        // 空段落被跨段选中时绘制窄宽度高亮提示块
        if (vl.charSlots.empty())
        {
            if (start.para < end.para && (vl.para > start.para || vl.para < end.para))
            {
                const double w = std::max(0.25 * vl.lineHeight, 0.25);
                rects.emplace_back(GePoint3d(vl.startX, vl.bottomY, 0.0),
                                   GePoint3d(vl.startX + w, vl.topY, 0.0));
            }
            continue;
        }

        const int c0 = std::max(selStart, vl.startOffset);
        const int c1 = std::min(selEnd, vl.endOffset);
        if (c1 <= c0)
        {
            continue;
        }
        const double x0 = slotEdgeX(vl, c0);
        const double x1 = slotEdgeX(vl, c1);
        if (x1 > x0 + 1.0e-12)
        {
            rects.emplace_back(GePoint3d(x0, vl.bottomY, 0.0), GePoint3d(x1, vl.topY, 0.0));
        }
    }
    return rects;
}
