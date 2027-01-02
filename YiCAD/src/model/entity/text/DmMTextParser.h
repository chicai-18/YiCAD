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

/// @file DmMTextParser.h
/// @brief 栈式嵌套 MText 控制串解析器与最小差异序列化器（纯值 AST，零裸 new，共享 %% 解码）

#ifndef DMMTEXTPARSER_H
#define DMMTEXTPARSER_H

#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include <QString>

#include "DmColor.h"

/// @brief MText 段落水平对齐方式
enum class DmMTextParagraphAlign : std::uint8_t
{
    Default = 0, ///< 跟随实体对正方式
    Left,        ///< 左对齐（\pql;）
    Center,      ///< 居中对齐（\pqc;）
    Right,       ///< 右对齐（\pqr;）
    Justify,     ///< 两端对正（\pqj;）
    Distribute   ///< 分散对齐（\pqd;）
};

/// @brief MText 行内垂直对齐方式（\A0/1/2;）
enum class DmMTextVertAlign : std::uint8_t
{
    Bottom = 0, ///< 底部对齐（\A0;）
    Middle = 1, ///< 居中对齐（\A1;）
    Top = 2     ///< 顶部对齐（\A2;）
};

/// @brief MText 堆叠类型（\S...;）
enum class DmMTextStackType : std::uint8_t
{
    None = 0,
    Tolerance,  ///< 上下标公差（^）
    Horizontal, ///< 水平分数线（/）
    Diagonal    ///< 斜分数线（#）
};

/// @brief MText 堆叠节点载荷
struct DmMTextStackData
{
    DmMTextStackType type = DmMTextStackType::None;
    QString topText;
    QString bottomText;

    bool operator==(const DmMTextStackData&) const = default;
};

/// @brief MText 字符级格式值对象（支持嵌套 {...} 作用域继承与覆盖）
struct DmMTextFormat
{
    QString fontName;
    bool isShxFont = false;
    bool bold = false;
    bool italic = false;
    int charset = 0;
    int pitchAndFamily = 0;

    std::optional<DmColor> color;
    std::optional<int> aciColorIndex; ///< 0=ByBlock, 1..255=ACI, 256=ByLayer; 真彩色时为空

    bool heightIsAbsolute = false;
    double height = 0.0;
    double heightFactor = 1.0;

    bool widthFactorIsAbsolute = false;
    double widthFactor = 1.0;

    std::optional<double> obliqueDeg; ///< 倾斜角度（度），夹紧至 [-85, +85]
    double trackingFactor = 1.0;      ///< 字距因子（\T），夹紧至 [0.1, 10.0]
    DmMTextVertAlign vertAlign = DmMTextVertAlign::Bottom;

    bool underline = false;
    bool strikethrough = false;
    bool overline = false;

    /// @brief 按 1e-9 浮点容差比较两份格式是否等价
    bool operator==(const DmMTextFormat& other) const noexcept
    {
        auto nearEq = [](double a, double b) noexcept {
            return std::fabs(a - b) <= 1.0e-9 * (1.0 + std::max(std::fabs(a), std::fabs(b)));
        };
        auto optNearEq = [&](const std::optional<double>& a, const std::optional<double>& b) noexcept {
            if (a.has_value() != b.has_value())
            {
                return false;
            }
            return !a.has_value() || nearEq(*a, *b);
        };
        return fontName == other.fontName
            && isShxFont == other.isShxFont
            && bold == other.bold
            && italic == other.italic
            && charset == other.charset
            && pitchAndFamily == other.pitchAndFamily
            && color == other.color
            && aciColorIndex == other.aciColorIndex
            && heightIsAbsolute == other.heightIsAbsolute
            && nearEq(height, other.height)
            && nearEq(heightFactor, other.heightFactor)
            && widthFactorIsAbsolute == other.widthFactorIsAbsolute
            && nearEq(widthFactor, other.widthFactor)
            && optNearEq(obliqueDeg, other.obliqueDeg)
            && nearEq(trackingFactor, other.trackingFactor)
            && vertAlign == other.vertAlign
            && underline == other.underline
            && strikethrough == other.strikethrough
            && overline == other.overline;
    }
};

/// @brief MText AST 片段（普通文本或堆叠节点）
struct DmMTextSpan
{
    QString text;
    DmMTextFormat format;
    std::optional<DmMTextStackData> stack;

    bool isStack() const noexcept { return stack.has_value(); }
    bool empty() const noexcept { return !isStack() && text.isEmpty(); }

    bool operator==(const DmMTextSpan&) const = default;
};

/// @brief MText 段落 AST 节点
struct DmMTextParagraphAst
{
    DmMTextParagraphAlign align = DmMTextParagraphAlign::Default;
    std::vector<DmMTextSpan> spans;

    bool empty() const noexcept { return spans.empty(); }

    bool operator==(const DmMTextParagraphAst&) const = default;
};

/// @brief MText 完整纯值 AST
struct DmMTextAst
{
    std::vector<DmMTextParagraphAst> paragraphs;

    bool empty() const noexcept { return paragraphs.empty(); }

    /// @brief 提取去除格式控制码后的纯文本（段落间以 '\n' 分隔）
    QString plainText() const;

    bool operator==(const DmMTextAst&) const = default;
};

/// @brief %% 特殊控制序列解码结果
struct DmPercentDecodeResult
{
    bool matched = false;          ///< 是否命中 %% 序列
    bool togglesUnderline = false; ///< %%u / %%U
    bool togglesOverline = false;  ///< %%o / %%O
    QString output;                ///< 替换后的 Unicode 文本（可为代理对）
    int consumed = 0;              ///< 从起始 '%' 起消耗的 QChar 数量
};

/// @brief 栈式嵌套 MText 控制串解析器（支持任意深度 {...} 作用域与全部控制码）
class DmMTextParser
{
public:
    /// @brief 解析 MText 控制串为纯值 AST
    /// @param content 原始 MText 内容串
    /// @param baseFormat 外部文字样式的基础格式
    /// @return 解析后的纯值 AST
    static DmMTextAst parse(const QString& content, const DmMTextFormat& baseFormat = {});

    /// @brief 解码从 index 位置 '%' 开始的 %% 特殊序列（单行与多行共享）
    /// @param text 源文本
    /// @param index '%' 字符在 text 中的索引
    /// @return 解码结果；未匹配时 matched == false
    static DmPercentDecodeResult decodePercentSequence(const QString& text, int index);
};

/// @brief 最小差异 MText AST 序列化器
class DmMTextSerializer
{
public:
    /// @brief 将纯值 AST 序列化回紧凑 MText 控制串
    /// @param ast 待序列化 AST
    /// @param baseFormat 外部文字样式的基础格式
    /// @return 紧凑 MText 控制串
    static QString serialize(const DmMTextAst& ast, const DmMTextFormat& baseFormat = {});
};

#endif // DMMTEXTPARSER_H
