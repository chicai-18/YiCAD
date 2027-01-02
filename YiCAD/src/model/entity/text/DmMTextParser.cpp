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

/// @file DmMTextParser.cpp
/// @brief 栈式嵌套 MText 控制串解析器与最小差异序列化器实现

#include "DmMTextParser.h"

#include <algorithm>
#include <cmath>

#include <QChar>
#include <QStringList>

namespace
{
constexpr double kMinWidthFactor = 1.0e-4;
constexpr double kMaxObliqueDeg = 85.0;
constexpr double kMinTrackingFactor = 0.1;
constexpr double kMaxTrackingFactor = 10.0;
constexpr double kEps = 1.0e-9;

bool nearEq(double a, double b) noexcept
{
    return std::fabs(a - b) <= kEps * (1.0 + std::max(std::fabs(a), std::fabs(b)));
}

bool optNearEq(const std::optional<double>& a, const std::optional<double>& b) noexcept
{
    if (a.has_value() != b.has_value())
    {
        return false;
    }
    return !a.has_value() || nearEq(*a, *b);
}

/// @brief 格式化浮点数（C locale，去冗余尾零）
QString formatNumber(double value)
{
    return QString::number(value, 'g', 10);
}

/// @brief 将段落对齐枚举转为紧凑控制码（不含分号）
QString paragraphAlignCode(DmMTextParagraphAlign align)
{
    switch (align)
    {
    case DmMTextParagraphAlign::Left:
        return QStringLiteral("\\pql");
    case DmMTextParagraphAlign::Center:
        return QStringLiteral("\\pqc");
    case DmMTextParagraphAlign::Right:
        return QStringLiteral("\\pqr");
    case DmMTextParagraphAlign::Justify:
        return QStringLiteral("\\pqj");
    case DmMTextParagraphAlign::Distribute:
        return QStringLiteral("\\pqd");
    case DmMTextParagraphAlign::Default:
    default:
        return QStringLiteral("\\pq*");
    }
}

/// @brief 将单段普通文本按 MText 规则转义
QString escapePlainText(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('\\'))
        {
            out += QStringLiteral("\\\\");
        }
        else if (ch == QLatin1Char('{'))
        {
            out += QStringLiteral("\\{");
        }
        else if (ch == QLatin1Char('}'))
        {
            out += QStringLiteral("\\}");
        }
        else if (ch.unicode() == 0x00A0u)
        {
            out += QStringLiteral("\\~");
        }
        else
        {
            out += ch;
        }
    }
    return out;
}

/// @brief 向当前段落追加普通文本（合并相邻同格式的非堆叠 span）
void appendText(DmMTextParagraphAst& para, const QString& text, const DmMTextFormat& fmt)
{
    if (text.isEmpty())
    {
        return;
    }
    if (!para.spans.empty() && !para.spans.back().isStack() && para.spans.back().format == fmt)
    {
        para.spans.back().text += text;
        return;
    }
    DmMTextSpan span;
    span.text = text;
    span.format = fmt;
    para.spans.push_back(std::move(span));
}

/// @brief 向当前段落追加堆叠节点
void appendStack(DmMTextParagraphAst& para, DmMTextStackData stackData, const DmMTextFormat& fmt)
{
    DmMTextSpan span;
    span.format = fmt;
    span.stack = std::move(stackData);
    para.spans.push_back(std::move(span));
}

/// @brief 向当前段落追加单字符（保留 UTF-16 代理对完整性）
void appendQChar(DmMTextParagraphAst& para, QChar ch, const DmMTextFormat& fmt)
{
    if (!para.spans.empty() && !para.spans.back().isStack() && para.spans.back().format == fmt)
    {
        para.spans.back().text += ch;
        return;
    }
    DmMTextSpan span;
    span.text = QString(ch);
    span.format = fmt;
    para.spans.push_back(std::move(span));
}

/// @brief 解析 \p...; 段落属性控制码
bool parseParagraphControl(const QString& payload, DmMTextParagraphAlign& outAlign)
{
    QString body = payload;
    if (body.startsWith(QLatin1Char('x')) || body.startsWith(QLatin1Char('X')))
    {
        body.remove(0, 1);
    }
    bool updated = false;
    const QStringList parts = body.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString& rawPart : parts)
    {
        const QString part = rawPart.trimmed().toLower();
        if (part == QLatin1String("ql"))
        {
            outAlign = DmMTextParagraphAlign::Left;
            updated = true;
        }
        else if (part == QLatin1String("qc"))
        {
            outAlign = DmMTextParagraphAlign::Center;
            updated = true;
        }
        else if (part == QLatin1String("qr"))
        {
            outAlign = DmMTextParagraphAlign::Right;
            updated = true;
        }
        else if (part == QLatin1String("qj") || part == QLatin1String("j"))
        {
            outAlign = DmMTextParagraphAlign::Justify;
            updated = true;
        }
        else if (part == QLatin1String("qd"))
        {
            outAlign = DmMTextParagraphAlign::Distribute;
            updated = true;
        }
        else if (part == QLatin1String("q*") || part == QLatin1String("*"))
        {
            outAlign = DmMTextParagraphAlign::Default;
            updated = true;
        }
    }
    return updated;
}

/// @brief 解析以分号结尾的控制码参数（返回分号后的下标；无分号返回 -1）
int findSemicolon(const QString& text, int from) noexcept
{
    for (int i = from; i < text.size(); ++i)
    {
        if (text.at(i) == QLatin1Char(';'))
        {
            return i;
        }
    }
    return -1;
}

/// @brief 判断目标格式是否将 active 中已覆盖的可选/绝对字段回退到 base（必须关闭 } 重开 {）
bool needsGroupReset(const DmMTextFormat& active, const DmMTextFormat& target, const DmMTextFormat& base) noexcept
{
    // 字体回退到空或回到 base 且 active 不同
    if (target.fontName != active.fontName
        || target.isShxFont != active.isShxFont
        || target.bold != active.bold
        || target.italic != active.italic
        || target.charset != active.charset
        || target.pitchAndFamily != active.pitchAndFamily)
    {
        if (target.fontName.isEmpty() && !active.fontName.isEmpty())
        {
            return true;
        }
    }
    // 颜色从显式回退到无覆盖
    if (active.color.has_value() && !target.color.has_value())
    {
        return true;
    }
    // 倾斜角从显式回退到无覆盖
    if (active.obliqueDeg.has_value() && !target.obliqueDeg.has_value())
    {
        return true;
    }
    // 绝对字高无法通过 \H 乘数回到相对态，且基值不同需重开组
    if (active.heightIsAbsolute && !target.heightIsAbsolute)
    {
        return true;
    }
    // 绝对宽度因子回退到相对态
    if (active.widthFactorIsAbsolute && !target.widthFactorIsAbsolute)
    {
        return true;
    }
    // 若 base 与 target 在字高比例上一致，直接重置组更紧凑准确
    if (!active.heightIsAbsolute && !target.heightIsAbsolute && !nearEq(active.heightFactor, target.heightFactor))
    {
        if (nearEq(target.heightFactor, base.heightFactor) && !base.heightIsAbsolute)
        {
            if (active.heightFactor == 0.0)
            {
                return true;
            }
        }
    }
    return false;
}

/// @brief 计算从 active 到 target 的最小格式控制码差异串
QString emitFormatDiff(const DmMTextFormat& active, const DmMTextFormat& target)
{
    QString out;

    // 字体：\fName|b0|i0|c0|p0; 或 \FName|c0;
    const bool fontDiff = active.fontName != target.fontName
        || active.isShxFont != target.isShxFont
        || active.bold != target.bold
        || active.italic != target.italic
        || active.charset != target.charset
        || active.pitchAndFamily != target.pitchAndFamily;
    if (fontDiff && !target.fontName.isEmpty())
    {
        if (target.isShxFont)
        {
            out += QStringLiteral("\\F%1|c%2;").arg(target.fontName).arg(target.charset);
        }
        else
        {
            out += QStringLiteral("\\f%1|b%2|i%3|c%4|p%5;")
                       .arg(target.fontName)
                       .arg(target.bold ? 1 : 0)
                       .arg(target.italic ? 1 : 0)
                       .arg(target.charset)
                       .arg(target.pitchAndFamily);
        }
    }

    // 颜色：\Cidx; 或 \cBGR;
    if (active.color != target.color || active.aciColorIndex != target.aciColorIndex)
    {
        if (target.aciColorIndex.has_value())
        {
            out += QStringLiteral("\\C%1;").arg(*target.aciColorIndex);
        }
        else if (target.color.has_value())
        {
            const DmColor& c = *target.color;
            if (c.isByLayer())
            {
                out += QStringLiteral("\\C256;");
            }
            else if (c.isByBlock())
            {
                out += QStringLiteral("\\C0;");
            }
            else
            {
                const int bgr = (static_cast<int>(c.blue()) << 16)
                    | (static_cast<int>(c.green()) << 8)
                    | static_cast<int>(c.red());
                out += QStringLiteral("\\c%1;").arg(bgr);
            }
        }
    }

    // 字高：\H<val>; 或 \H<ratio>x;
    if (target.heightIsAbsolute)
    {
        if (!active.heightIsAbsolute || !nearEq(active.height, target.height))
        {
            if (active.heightIsAbsolute && active.height > 0.0)
            {
                out += QStringLiteral("\\H%1;").arg(formatNumber(target.height));
            }
            else
            {
                out += QStringLiteral("\\H%1;").arg(formatNumber(target.height));
            }
        }
    }
    else if (!nearEq(active.heightFactor, target.heightFactor))
    {
        const double ratio = (active.heightFactor > 0.0)
            ? (target.heightFactor / active.heightFactor)
            : target.heightFactor;
        out += QStringLiteral("\\H%1x;").arg(formatNumber(ratio));
    }

    // 宽度因子：\W<val>; 或 \W<ratio>x;
    if (target.widthFactorIsAbsolute != active.widthFactorIsAbsolute
        || !nearEq(target.widthFactor, active.widthFactor))
    {
        if (target.widthFactorIsAbsolute)
        {
            out += QStringLiteral("\\W%1;").arg(formatNumber(target.widthFactor));
        }
        else
        {
            const double ratio = (active.widthFactor > 0.0)
                ? (target.widthFactor / active.widthFactor)
                : target.widthFactor;
            out += QStringLiteral("\\W%1x;").arg(formatNumber(ratio));
        }
    }

    // 倾斜角：\Q<deg>;
    if (!optNearEq(active.obliqueDeg, target.obliqueDeg) && target.obliqueDeg.has_value())
    {
        out += QStringLiteral("\\Q%1;").arg(formatNumber(*target.obliqueDeg));
    }

    // 字距因子：\T<val>;
    if (!nearEq(active.trackingFactor, target.trackingFactor))
    {
        out += QStringLiteral("\\T%1;").arg(formatNumber(target.trackingFactor));
    }

    // 垂直对齐：\A0/1/2;
    if (active.vertAlign != target.vertAlign)
    {
        out += QStringLiteral("\\A%1;").arg(static_cast<int>(target.vertAlign));
    }

    // 修饰开关
    if (active.underline != target.underline)
    {
        out += target.underline ? QStringLiteral("\\L") : QStringLiteral("\\l");
    }
    if (active.strikethrough != target.strikethrough)
    {
        out += target.strikethrough ? QStringLiteral("\\K") : QStringLiteral("\\k");
    }
    if (active.overline != target.overline)
    {
        out += target.overline ? QStringLiteral("\\O") : QStringLiteral("\\o");
    }

    return out;
}

/// @brief 序列化堆叠节点
QString serializeStack(const DmMTextStackData& stack)
{
    QChar sep = QLatin1Char('/');
    switch (stack.type)
    {
    case DmMTextStackType::Tolerance:
        sep = QLatin1Char('^');
        break;
    case DmMTextStackType::Diagonal:
        sep = QLatin1Char('#');
        break;
    case DmMTextStackType::Horizontal:
    default:
        sep = QLatin1Char('/');
        break;
    }
    return QStringLiteral("\\S%1%2%3;").arg(stack.topText, sep, stack.bottomText);
}
} // namespace

QString DmMTextAst::plainText() const
{
    QString out;
    for (std::size_t pi = 0; pi < paragraphs.size(); ++pi)
    {
        if (pi > 0)
        {
            out += QLatin1Char('\n');
        }
        for (const DmMTextSpan& span : paragraphs[pi].spans)
        {
            if (span.isStack())
            {
                const DmMTextStackData& st = *span.stack;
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
                out += span.text;
            }
        }
    }
    return out;
}

DmPercentDecodeResult DmMTextParser::decodePercentSequence(const QString& text, int index)
{
    DmPercentDecodeResult res;
    if (index < 0 || index + 2 >= text.size())
    {
        return res;
    }
    if (text.at(index) != QLatin1Char('%') || text.at(index + 1) != QLatin1Char('%'))
    {
        return res;
    }

    const QChar tag = text.at(index + 2);
    const QChar lower = tag.toLower();
    if (lower == QLatin1Char('c'))
    {
        res.matched = true;
        res.output = QString(QChar(0x00D8)); // 直径符号 Ø
        res.consumed = 3;
        return res;
    }
    if (lower == QLatin1Char('p'))
    {
        res.matched = true;
        res.output = QString(QChar(0x00B1)); // 正负号 ±
        res.consumed = 3;
        return res;
    }
    if (lower == QLatin1Char('d'))
    {
        res.matched = true;
        res.output = QString(QChar(0x00B0)); // 度符号 °
        res.consumed = 3;
        return res;
    }
    if (tag == QLatin1Char('%'))
    {
        res.matched = true;
        res.output = QString(QLatin1Char('%'));
        res.consumed = 3;
        return res;
    }
    if (lower == QLatin1Char('u'))
    {
        res.matched = true;
        res.togglesUnderline = true;
        res.consumed = 3;
        return res;
    }
    if (lower == QLatin1Char('o'))
    {
        res.matched = true;
        res.togglesOverline = true;
        res.consumed = 3;
        return res;
    }

    if (tag.isDigit())
    {
        int end = index + 2;
        int digits = 0;
        while (end < text.size() && digits < 3 && text.at(end).isDigit())
        {
            ++end;
            ++digits;
        }
        bool ok = false;
        const uint code = text.mid(index + 2, digits).toUInt(&ok);
        if (ok && code > 0u)
        {
            const char32_t cp = static_cast<char32_t>(code);
            res.matched = true;
            res.output = QString::fromUcs4(&cp, 1);
            res.consumed = end - index;
            return res;
        }
    }
    return res;
}

DmMTextAst DmMTextParser::parse(const QString& content, const DmMTextFormat& baseFormat)
{
    DmMTextAst ast;
    if (content.isEmpty())
    {
        return ast;
    }

    ast.paragraphs.emplace_back();
    std::vector<DmMTextFormat> stack;
    stack.reserve(8);
    stack.push_back(baseFormat);
    DmMTextParagraphAlign currentParaAlign = DmMTextParagraphAlign::Default;

    const int n = content.size();
    int i = 0;
    while (i < n)
    {
        const QChar ch = content.at(i);

        // 嵌套作用域开启
        if (ch == QLatin1Char('{'))
        {
            stack.push_back(stack.back());
            ++i;
            continue;
        }
        // 嵌套作用域结束（栈底始终保留 baseFormat）
        if (ch == QLatin1Char('}'))
        {
            if (stack.size() > 1)
            {
                stack.pop_back();
            }
            ++i;
            continue;
        }
        // 字面换行符归一化为新段落
        if (ch == QLatin1Char('\r'))
        {
            if (i + 1 < n && content.at(i + 1) == QLatin1Char('\n'))
            {
                ++i;
            }
            DmMTextParagraphAst nextPara;
            nextPara.align = currentParaAlign;
            ast.paragraphs.push_back(std::move(nextPara));
            ++i;
            continue;
        }
        if (ch == QLatin1Char('\n'))
        {
            DmMTextParagraphAst nextPara;
            nextPara.align = currentParaAlign;
            ast.paragraphs.push_back(std::move(nextPara));
            ++i;
            continue;
        }

        // %% 特殊序列
        if (ch == QLatin1Char('%'))
        {
            const DmPercentDecodeResult dec = decodePercentSequence(content, i);
            if (dec.matched)
            {
                if (dec.togglesUnderline)
                {
                    stack.back().underline = !stack.back().underline;
                }
                else if (dec.togglesOverline)
                {
                    stack.back().overline = !stack.back().overline;
                }
                else
                {
                    appendText(ast.paragraphs.back(), dec.output, stack.back());
                }
                i += dec.consumed;
                continue;
            }
        }

        // 非转义普通字符（完整保留 UTF-16 代理对）
        if (ch != QLatin1Char('\\'))
        {
            if (ch.isHighSurrogate() && i + 1 < n && content.at(i + 1).isLowSurrogate())
            {
                appendText(ast.paragraphs.back(), content.mid(i, 2), stack.back());
                i += 2;
            }
            else
            {
                appendQChar(ast.paragraphs.back(), ch, stack.back());
                ++i;
            }
            continue;
        }

        // 控制码前缀 '\'
        if (i + 1 >= n)
        {
            break;
        }
        const QChar code = content.at(i + 1);
        const ushort u = code.unicode();

        // 单字符转义与开关指令
        switch (u)
        {
        case '\\':
            appendQChar(ast.paragraphs.back(), QLatin1Char('\\'), stack.back());
            i += 2;
            continue;
        case '{':
            appendQChar(ast.paragraphs.back(), QLatin1Char('{'), stack.back());
            i += 2;
            continue;
        case '}':
            appendQChar(ast.paragraphs.back(), QLatin1Char('}'), stack.back());
            i += 2;
            continue;
        case 'P':
        {
            DmMTextParagraphAst nextPara;
            nextPara.align = currentParaAlign;
            ast.paragraphs.push_back(std::move(nextPara));
            i += 2;
            continue;
        }
        case '~':
            appendQChar(ast.paragraphs.back(), QChar(0x00A0), stack.back());
            i += 2;
            continue;
        case 'L':
            stack.back().underline = true;
            i += 2;
            continue;
        case 'l':
            stack.back().underline = false;
            i += 2;
            continue;
        case 'O':
            stack.back().overline = true;
            i += 2;
            continue;
        case 'o':
            stack.back().overline = false;
            i += 2;
            continue;
        case 'K':
            stack.back().strikethrough = true;
            i += 2;
            continue;
        case 'k':
            stack.back().strikethrough = false;
            i += 2;
            continue;
        default:
            break;
        }

        // 以下均为以分号结尾的参数化控制码
        const int semi = findSemicolon(content, i + 2);
        if (semi < 0)
        {
            // 缺分号截断控制码：安全丢弃至字符串末尾，避免泄漏半截参数或越界
            break;
        }
        const QString payload = content.mid(i + 2, semi - (i + 2));
        i = semi + 1;

        switch (u)
        {
        case 'f': // \fName|b0|i1|c134|p2;
        case 'F': // \FName|c134;
        {
            const bool isShx = (u == 'F');
            const QStringList parts = payload.split(QLatin1Char('|'));
            if (parts.isEmpty() || parts.first().isEmpty())
            {
                break;
            }
            DmMTextFormat& fmt = stack.back();
            fmt.fontName = parts.first();
            fmt.isShxFont = isShx;
            fmt.bold = false;
            fmt.italic = false;
            fmt.charset = 0;
            fmt.pitchAndFamily = 0;
            for (int pi = 1; pi < parts.size(); ++pi)
            {
                const QString& seg = parts.at(pi);
                if (seg.size() < 2)
                {
                    continue;
                }
                const QChar key = seg.at(0).toLower();
                const QString valStr = seg.mid(1);
                bool ok = false;
                const int val = valStr.toInt(&ok);
                if (!ok)
                {
                    continue;
                }
                if (key == QLatin1Char('b') && !isShx)
                {
                    fmt.bold = (val != 0);
                }
                else if (key == QLatin1Char('i') && !isShx)
                {
                    fmt.italic = (val != 0);
                }
                else if (key == QLatin1Char('c'))
                {
                    fmt.charset = val;
                }
                else if (key == QLatin1Char('p') && !isShx)
                {
                    fmt.pitchAndFamily = val;
                }
            }
            break;
        }
        case 'C': // \C<idx>;
        {
            bool ok = false;
            const int idx = payload.toInt(&ok);
            if (!ok || idx < 0 || idx > 256)
            {
                break;
            }
            DmMTextFormat& fmt = stack.back();
            fmt.aciColorIndex = idx;
            if (idx == 0)
            {
                fmt.color = DmColor::byBlock();
            }
            else if (idx == 256)
            {
                fmt.color = DmColor::byLayer();
            }
            else
            {
                fmt.color = DM::indexColors[idx];
            }
            break;
        }
        case 'c': // \c<BGR>;
        {
            bool ok = false;
            const uint raw = payload.toUInt(&ok);
            if (!ok)
            {
                break;
            }
            const int r = static_cast<int>(raw & 0xFFu);
            const int g = static_cast<int>((raw >> 8u) & 0xFFu);
            const int b = static_cast<int>((raw >> 16u) & 0xFFu);
            DmMTextFormat& fmt = stack.back();
            fmt.color = DmColor(r, g, b);
            fmt.aciColorIndex.reset();
            break;
        }
        case 'H': // \H<val>; 或 \H<val>x;
        {
            const bool isFactor = payload.endsWith(QLatin1Char('x')) || payload.endsWith(QLatin1Char('X'));
            const QString numStr = isFactor ? payload.left(payload.size() - 1) : payload;
            bool ok = false;
            const double val = numStr.toDouble(&ok);
            if (!ok || !std::isfinite(val) || val <= 0.0)
            {
                break;
            }
            DmMTextFormat& fmt = stack.back();
            if (isFactor)
            {
                if (fmt.heightIsAbsolute)
                {
                    fmt.height *= val;
                }
                else
                {
                    fmt.heightFactor *= val;
                }
            }
            else
            {
                fmt.heightIsAbsolute = true;
                fmt.height = val;
                fmt.heightFactor = 1.0;
            }
            break;
        }
        case 'W': // \W<val>; 或 \W<val>x;
        {
            const bool isFactor = payload.endsWith(QLatin1Char('x')) || payload.endsWith(QLatin1Char('X'));
            const QString numStr = isFactor ? payload.left(payload.size() - 1) : payload;
            bool ok = false;
            const double val = numStr.toDouble(&ok);
            if (!ok || !std::isfinite(val) || val <= 0.0)
            {
                break;
            }
            DmMTextFormat& fmt = stack.back();
            if (isFactor)
            {
                fmt.widthFactor = std::max(kMinWidthFactor, fmt.widthFactor * val);
            }
            else
            {
                fmt.widthFactorIsAbsolute = true;
                fmt.widthFactor = std::max(kMinWidthFactor, val);
            }
            break;
        }
        case 'Q': // \Q<deg>;
        {
            bool ok = false;
            const double deg = payload.toDouble(&ok);
            if (!ok || !std::isfinite(deg))
            {
                break;
            }
            stack.back().obliqueDeg = std::clamp(deg, -kMaxObliqueDeg, kMaxObliqueDeg);
            break;
        }
        case 'T': // \T<val>; 或 \T<val>x;
        {
            const bool isFactor = payload.endsWith(QLatin1Char('x')) || payload.endsWith(QLatin1Char('X'));
            const QString numStr = isFactor ? payload.left(payload.size() - 1) : payload;
            bool ok = false;
            const double val = numStr.toDouble(&ok);
            if (!ok || !std::isfinite(val) || val <= 0.0)
            {
                break;
            }
            DmMTextFormat& fmt = stack.back();
            const double next = isFactor ? (fmt.trackingFactor * val) : val;
            fmt.trackingFactor = std::clamp(next, kMinTrackingFactor, kMaxTrackingFactor);
            break;
        }
        case 'A': // \A0/1/2;
        {
            bool ok = false;
            const int val = payload.toInt(&ok);
            if (!ok)
            {
                break;
            }
            if (val == 0)
            {
                stack.back().vertAlign = DmMTextVertAlign::Bottom;
            }
            else if (val == 1)
            {
                stack.back().vertAlign = DmMTextVertAlign::Middle;
            }
            else if (val == 2)
            {
                stack.back().vertAlign = DmMTextVertAlign::Top;
            }
            break;
        }
        case 'p': // \p...;
        {
            DmMTextParagraphAlign parsedAlign = currentParaAlign;
            if (parseParagraphControl(payload, parsedAlign))
            {
                currentParaAlign = parsedAlign;
                ast.paragraphs.back().align = parsedAlign;
            }
            break;
        }
        case 'S': // \S<top><sep><bottom>;
        {
            int sepIdx = -1;
            DmMTextStackType stackType = DmMTextStackType::None;
            for (int si = 0; si < payload.size(); ++si)
            {
                const QChar sc = payload.at(si);
                if (sc == QLatin1Char('^'))
                {
                    sepIdx = si;
                    stackType = DmMTextStackType::Tolerance;
                    break;
                }
                if (sc == QLatin1Char('/'))
                {
                    sepIdx = si;
                    stackType = DmMTextStackType::Horizontal;
                    break;
                }
                if (sc == QLatin1Char('#'))
                {
                    sepIdx = si;
                    stackType = DmMTextStackType::Diagonal;
                    break;
                }
            }
            if (sepIdx >= 0)
            {
                DmMTextStackData st;
                st.type = stackType;
                st.topText = payload.left(sepIdx);
                st.bottomText = payload.mid(sepIdx + 1);
                appendStack(ast.paragraphs.back(), std::move(st), stack.back());
            }
            break;
        }
        default:
            // 未知控制码静默跳过
            break;
        }
    }

    return ast;
}

QString DmMTextSerializer::serialize(const DmMTextAst& ast, const DmMTextFormat& baseFormat)
{
    if (ast.paragraphs.empty())
    {
        return QString();
    }

    QString out;
    DmMTextParagraphAlign currentAlign = DmMTextParagraphAlign::Default;
    DmMTextFormat active = baseFormat;
    bool inGroup = false;

    auto closeGroup = [&]() {
        if (inGroup)
        {
            out += QLatin1Char('}');
            inGroup = false;
            active = baseFormat;
        }
    };

    for (std::size_t pi = 0; pi < ast.paragraphs.size(); ++pi)
    {
        const DmMTextParagraphAst& para = ast.paragraphs[pi];
        if (pi > 0)
        {
            if (para.align != currentAlign)
            {
                closeGroup();
            }
            out += QStringLiteral("\\P");
        }
        if (para.align != currentAlign)
        {
            closeGroup();
            out += paragraphAlignCode(para.align);
            out += QLatin1Char(';');
            currentAlign = para.align;
        }

        for (const DmMTextSpan& span : para.spans)
        {
            if (span.empty())
            {
                continue;
            }
            if (span.format == baseFormat)
            {
                closeGroup();
            }
            else
            {
                if (inGroup && needsGroupReset(active, span.format, baseFormat))
                {
                    closeGroup();
                }
                if (!inGroup)
                {
                    out += QLatin1Char('{');
                    inGroup = true;
                    active = baseFormat;
                }
                const QString diff = emitFormatDiff(active, span.format);
                out += diff;
                active = span.format;
            }

            if (span.isStack())
            {
                out += serializeStack(*span.stack);
            }
            else
            {
                out += escapePlainText(span.text);
            }
        }
    }

    closeGroup();
    return out;
}
