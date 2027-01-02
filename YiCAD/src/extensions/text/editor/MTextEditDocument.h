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

/// @file MTextEditDocument.h
/// @brief 多行文字编辑期纯值富文本模型（仅在就地编辑期间构建，以安全值坐标 MTextPos 取代裸 DmChar*）

#ifndef MTEXTEDITDOCUMENT_H
#define MTEXTEDITDOCUMENT_H

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <QString>

#include "DmColor.h"
#include "DmMTextParser.h"
#include "DmObjectId.h"
#include "DmTextLayout.h"
#include "GePoint3d.h"
#include "TextConsts.h"

class DmLineType;
class DmMText;
class DmTextStyle;
class MTextData;

/// @brief 编辑文档内的安全值坐标（段落下标 + 段内字符偏移），无任何裸指针悬空风险
struct MTextPos
{
    int para = 0;
    int offset = 0;

    auto operator<=>(const MTextPos&) const = default;
};

/// @brief 字符格式字段修改掩码（支持局部属性修改而不误伤异构选区的其他属性）
enum MTextFormatMask : std::uint32_t
{
    MTextFmt_None          = 0u,
    MTextFmt_Font          = 1u << 0,
    MTextFmt_Bold          = 1u << 1,
    MTextFmt_Italic        = 1u << 2,
    MTextFmt_Color         = 1u << 3,
    MTextFmt_Height        = 1u << 4,
    MTextFmt_WidthFactor   = 1u << 5,
    MTextFmt_Oblique       = 1u << 6,
    MTextFmt_Underline     = 1u << 7,
    MTextFmt_Strikethrough = 1u << 8,
    MTextFmt_Overline      = 1u << 9,
    MTextFmt_Tracking      = 1u << 10,
    MTextFmt_VertAlign     = 1u << 11,
    MTextFmt_All           = 0xFFFFFFFFu
};

/// @brief 编辑期字符级完整格式（解析后的绝对值表示，单位：slashAngle 为弧度）
struct MTextCharFormat
{
    QString fontName;
    bool isShxFont = false;
    bool bold = false;
    bool italic = false;
    int charset = 0;
    int pitchAndFamily = 0;

    DmColor color = DmColor::byLayer();
    std::optional<int> aciColorIndex = 256; ///< 0=ByBlock, 1..255=ACI, 256=ByLayer; 真彩色为空

    double height = DEFAULT_TEXT_HEIGHT;
    double widthFactor = 1.0;
    double slashAngle = 0.0;     ///< 倾斜角（弧度），夹紧至 [-85°, +85°]
    double trackingFactor = 1.0; ///< 字距因子（\T）
    DmMTextVertAlign vertAlign = DmMTextVertAlign::Bottom;

    bool underline = false;
    bool strikethrough = false;
    bool overline = false;

    /// @brief 按 1e-9 浮点容差比较两份字符格式是否等价
    bool operator==(const MTextCharFormat& other) const noexcept
    {
        auto nearEq = [](double a, double b) noexcept {
            return std::fabs(a - b) <= 1.0e-9 * (1.0 + std::max(std::fabs(a), std::fabs(b)));
        };
        return fontName == other.fontName
            && isShxFont == other.isShxFont
            && bold == other.bold
            && italic == other.italic
            && charset == other.charset
            && pitchAndFamily == other.pitchAndFamily
            && color == other.color
            && aciColorIndex == other.aciColorIndex
            && nearEq(height, other.height)
            && nearEq(widthFactor, other.widthFactor)
            && nearEq(slashAngle, other.slashAngle)
            && nearEq(trackingFactor, other.trackingFactor)
            && vertAlign == other.vertAlign
            && underline == other.underline
            && strikethrough == other.strikethrough
            && overline == other.overline;
    }
};

/// @brief 编辑期单个字符（普通 Unicode 码点或堆叠节点）
struct MTextStyledChar
{
    char32_t code = 0;
    MTextCharFormat format;
    std::optional<DmMTextStackData> stack;

    bool isStack() const noexcept { return stack.has_value(); }
    bool isWhitespace() const noexcept
    {
        return !isStack() && (code == U' ' || code == U'\t' || code == U'\r' || code == U'\n');
    }
};

/// @brief 编辑期段落（纯值容器）
struct MTextEditParagraph
{
    DmMTextParagraphAlign align = DmMTextParagraphAlign::Default;
    std::vector<MTextStyledChar> chars;
};

/// @brief 对称 range 替换载荷与撤销快照
struct MTextDocFragment
{
    std::vector<MTextEditParagraph> paragraphs;
};

/// @brief 编辑期多行文字富文本模型（支持嵌套 {} 无损往返、对合式 Undo/Redo 与基于 DmTextLayoutEngine 的几何映射）
class MTextEditDocument
{
public:
    /// @brief 区间替换结果（用于严格对合式 Undo/Redo）
    struct ReplaceResult
    {
        MTextPos newEndPos;
        MTextDocFragment removed;
    };

    /// @brief 光标几何（基线起点与光标高度，世界坐标）
    struct CursorGeom
    {
        GePoint3d baselinePos;
        double height = DEFAULT_TEXT_HEIGHT;
    };

    /// @brief 构造函数（初始包含 1 个空段落）
    MTextEditDocument();

    /// @brief 从文字样式与基准字高生成默认字符格式
    static MTextCharFormat defaultCharFormat(const DmTextStyle* style, double baseCharHeight);

    /// @brief 从纯文本构建替换片段（识别 \r\n、\n、\r 与 UTF-16 代理对）
    static MTextDocFragment fragmentFromPlainText(const QString& text, const MTextCharFormat& fmt);

    /// @brief 从 MText 富文本控制串构建替换片段（支持任意深度嵌套 {} 作用域）
    static MTextDocFragment fragmentFromMTextContent(const QString& content,
                                                     const DmTextStyle* style,
                                                     double baseCharHeight,
                                                     DmMTextParagraphAlign fallbackAlign = DmMTextParagraphAlign::Default);

    /// @brief 清空为 1 个空段落
    void reset(DmMTextParagraphAlign initialAlign = DmMTextParagraphAlign::Default);

    /// @brief 从 MText 控制串加载（支持嵌套 {}）
    void loadFromContent(const QString& content, const DmTextStyle* style, double baseCharHeight);

    /// @brief 从 DmMText 实体加载
    void loadFromMText(const DmMText& mtext);

    /// @brief 导出为纯值 DmMTextAst（用于实时排版与紧凑序列化）
    DmMTextAst toAst(const DmTextStyle* style, double baseCharHeight) const;

    /// @brief 导出选区为纯值 DmMTextAst
    DmMTextAst toRangeAst(MTextPos a, MTextPos b, const DmTextStyle* style, double baseCharHeight) const;

    /// @brief 序列化为紧凑 MText 控制串
    QString serialize(const DmTextStyle* style, double baseCharHeight) const;

    /// @brief 序列化选区为紧凑 MText 控制串
    QString serializeRange(MTextPos a, MTextPos b, const DmTextStyle* style, double baseCharHeight) const;

    /// @brief 导出纯文本（段落间以 '\n' 分隔）
    QString plainText() const;

    /// @brief 导出选区纯文本
    QString plainTextRange(MTextPos a, MTextPos b) const;

    /// @brief 文档是否仅包含空白字符
    bool isEmptyText() const noexcept;

    /// @brief 只读访问段落列表
    const std::vector<MTextEditParagraph>& paragraphs() const noexcept { return m_paragraphs; }

    /// @brief 交换内部段落容器（供切换样式等整体撤销命令使用）
    void swapParagraphs(std::vector<MTextEditParagraph>& other) noexcept { m_paragraphs.swap(other); }

    /// @brief 段落数量（始终 >= 1）
    int paragraphCount() const noexcept { return static_cast<int>(m_paragraphs.size()); }

    /// @brief 获取指定段落对齐方式
    DmMTextParagraphAlign paragraphAlign(int paraIdx) const noexcept;

    /// @brief 将位置夹紧到当前文档合法范围
    MTextPos clampPos(MTextPos pos) const noexcept;

    /// @brief 文档起始位置 {0, 0}
    MTextPos startPos() const noexcept { return MTextPos{0, 0}; }

    /// @brief 文档末尾位置 {lastPara, lastLen}
    MTextPos endPos() const noexcept;

    /// @brief 逻辑坐标转线性字符下标（段落换行符计 1 个位置）
    int posToLinearIndex(MTextPos pos) const noexcept;

    /// @brief 线性字符下标转逻辑坐标
    MTextPos linearIndexToPos(int index) const noexcept;

    /// @brief 两位置间的字符数量（含换行符）
    int charCountBetween(MTextPos a, MTextPos b) const noexcept;

    /// @brief 查询光标插入应继承的字符格式（优先取左侧字符，其次右侧字符）
    std::optional<MTextCharFormat> formatAtCursor(MTextPos pos) const;

    /// @brief 获取选区内第一个字符的格式
    std::optional<MTextCharFormat> formatOfRangeStart(MTextPos a, MTextPos b) const;

    /// @brief 对合式区间替换（执行后再以 (start, result.newEndPos, result.removed) 调用必无损还原）
    ReplaceResult replaceRange(MTextPos start, MTextPos end, const MTextDocFragment& replacement);

    /// @brief 按掩码修改选区字符格式，返回原格式快照供撤销恢复
    std::vector<MTextCharFormat> applyFormatRange(MTextPos start, MTextPos end,
                                                  const MTextCharFormat& target, std::uint32_t mask);

    /// @brief 恢复选区字符格式快照
    void restoreFormatRange(MTextPos start, MTextPos end, const std::vector<MTextCharFormat>& saved);

    /// @brief 修改段落区间 [startPara, endPara] 的对齐方式，返回原对齐方式快照
    std::vector<DmMTextParagraphAlign> setParagraphAlignments(int startPara, int endPara,
                                                              DmMTextParagraphAlign align);

    /// @brief 恢复段落对齐方式快照
    void restoreParagraphAlignments(int startPara, const std::vector<DmMTextParagraphAlign>& saved);

    /// @brief 调用 DmTextLayoutEngine 实时重排并缓存可视行与字符槽位映射
    DmTextLayout relayout(const MTextData& data,
                          const DmTextStyle* style,
                          DmTypedId<DmLineType> continuousLineTypeId);

    /// @brief 世界坐标命中测试（返回最近字符缝隙）
    MTextPos hitTest(const GePoint3d& worldPos, bool* outAtWrappedLineEnd = nullptr) const;

    /// @brief 查询逻辑位置对应的光标基线与高度
    CursorGeom cursorGeometry(MTextPos pos, double fallbackHeight, bool preferWrappedLineEnd = false) const;

    /// @brief 左移一个逻辑字符
    MTextPos moveLeft(MTextPos pos) const noexcept;

    /// @brief 右移一个逻辑字符
    MTextPos moveRight(MTextPos pos) const noexcept;

    /// @brief 移至上一可视行最接近 targetX 的位置
    MTextPos moveUp(MTextPos pos, double targetX, bool preferWrappedLineEnd = false) const;

    /// @brief 移至下一可视行最接近 targetX 的位置
    MTextPos moveDown(MTextPos pos, double targetX, bool preferWrappedLineEnd = false) const;

    /// @brief 计算选区遮罩矩形列表（每项为左下角与右上角世界坐标）
    std::vector<std::pair<GePoint3d, GePoint3d>> selectionRects(MTextPos anchor, MTextPos active) const;

    /// @brief 最近一次排版内容宽度
    double usedWidth() const noexcept { return m_usedWidth; }

    /// @brief 最近一次排版内容高度
    double usedHeight() const noexcept { return m_usedHeight; }

private:
    /// @brief 可视行内单个逻辑字符槽位（聚合同 sourceOffset 的堆叠子字形）
    struct VisualSlot
    {
        int offset = 0;         ///< 段内字符偏移
        double leftX = 0.0;     ///< 世界坐标左边界 X
        double rightX = 0.0;    ///< 世界坐标右边界 X
        double height = 0.0;    ///< 名义字高
    };

    /// @brief 缓存的可视行度量（世界坐标，供零重建点击/光标/选区计算）
    struct VisualLine
    {
        int para = 0;
        int startOffset = 0;
        int endOffset = 0;       ///< 开区间（等于下一软换行行首，或段尾 chars.size()）
        double startX = 0.0;     ///< 行首世界 X
        double topY = 0.0;       ///< 行顶世界 Y
        double bottomY = 0.0;    ///< 行底世界 Y（含降部）
        double baselineY = 0.0;  ///< 基线世界 Y
        double lineHeight = 0.0; ///< 行高（不含行间距）
        double lineHeightWithSpace = 0.0;
        bool isWrappedEnd = false; ///< 行尾为自动软换行断点（非段落末尾）
        std::vector<VisualSlot> charSlots;
    };

    void ensureNonEmpty() noexcept;
    int findVisualLineIndex(MTextPos pos, bool preferWrappedLineEnd) const noexcept;
    double slotEdgeX(const VisualLine& vl, int offset) const noexcept;

    std::vector<MTextEditParagraph> m_paragraphs;
    std::vector<VisualLine> m_visualLines;
    GePoint3d m_origin = GePoint3d::kOrigin;
    double m_usedWidth = 0.0;
    double m_usedHeight = 0.0;
};

#endif // MTEXTEDITDOCUMENT_H
