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

/// @file DmTextLayout.h
/// @brief 扁平只读文字排版缓存（零 DmEntity/DmChar/DmMTextParagraph 依赖，支持零分配精确拾取与 GI 批处理）

#ifndef DMTEXTLAYOUT_H
#define DMTEXTLAYOUT_H

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "Datamodel.h"
#include "DmColor.h"
#include "DmObjectId.h"
#include "GeBox3d.h"
#include "GeMatrix3d.h"
#include "GePoint3d.h"
#include "GiTransform.h"

class DmEntity;
class DmLineType;
class IDmFont;
class IGiWorldDraw;

/// @brief 连续共享样式的字符属性（仅按样式切换点新增，通常每实体仅 1~数条）
struct DmTextStyleRun
{
    const IDmFont* font = nullptr;
    DmColor color = DmColor::byBlock();
    DM::LineWidth lineWeight = DM::Width00;
    DmTypedId<DmLineType> lineTypeId;
    double nominalHeight = 2.5;
    double widthFactor = 1.0;
    double slashAngle = 0.0; ///< 含合成斜体角度后的总倾斜角（弧度）
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;
    bool overline = false;

    /// @brief 判断两条样式段的 GI 渲染属性是否一致（用于批处理合并）
    bool hasSameRenderTraits(const DmTextStyleRun& other) const noexcept
    {
        return color == other.color
            && lineWeight == other.lineWeight
            && lineTypeId == other.lineTypeId;
    }

    /// @brief 判断两条样式段是否完全等价（数值按容差 1e-12 比较）
    bool isEquivalentTo(const DmTextStyleRun& other, double tol = 1.0e-12) const noexcept
    {
        return font == other.font
            && hasSameRenderTraits(other)
            && std::fabs(nominalHeight - other.nominalHeight) <= tol
            && std::fabs(widthFactor - other.widthFactor) <= tol
            && std::fabs(slashAngle - other.slashAngle) <= tol
            && bold == other.bold
            && italic == other.italic
            && underline == other.underline
            && strikethrough == other.strikethrough
            && overline == other.overline;
    }

    bool operator==(const DmTextStyleRun& other) const noexcept
    {
        return isEquivalentTo(other);
    }
};

/// @brief 扁平字形实例（连续数组存储，无虚表、无堆指针、无 DmLine）
struct DmLayoutGlyph
{
    const IDmFont* font = nullptr;
    char32_t code = 0;               ///< 可渲染的已解析码点（回退至 '?' 时存 U'?'）
    std::uint32_t styleRunIndex = 0; ///< 所属 DmTextStyleRun 下标
    std::uint32_t sourceOffset = 0;  ///< 对应源文本或编辑文档内的逻辑位置
    std::uint32_t paragraphIndex = 0;///< 所属逻辑段落下标
    GePoint3d baselinePos;           ///< 未乘实体整体变换前的局部基线起点
    double advance = 0.0;            ///< 局部前进宽（已乘 H * widthFactor * tracking，不含切变）
    GiTransform transform;           ///< 最终 em 空间 -> 实体坐标系 2x3 仿射变换
    bool isWhitespace = false;       ///< 空白/占位字形（不发 GI glyphRun 与 explodeStrokes）
    bool isLineBreak = false;        ///< 换行占位标记
};

/// @brief 合并后的装饰线（整段同样式下/上/删除线仅 1 条线段，已施加倾斜角偏移并经 M_text 变换）
struct DmLayoutDecoration
{
    GePoint3d p0;
    GePoint3d p1;
    std::uint32_t styleRunIndex = 0;
};

/// @brief 行度量（用于包围盒剪枝拾取与编辑光标导航）
struct DmLayoutLine
{
    std::uint32_t firstGlyph = 0;
    std::uint32_t glyphCount = 0;
    std::uint32_t paragraphIndex = 0;
    double baselineY = 0.0;
    double topY = 0.0;
    double bottomY = 0.0;
    double lineHeight = 0.0;
    double lineHeightWithSpace = 0.0;
    double startX = 0.0;
    double width = 0.0;
    GeBox3d bounds;
};

/// @brief 扁平只读文字排版缓存（纯值类型，无虚表，支持拷贝/移动）
class DmTextLayout
{
public:
    DmTextLayout() noexcept = default;

    /// @brief 清空全部排版结果与度量状态
    void clear() noexcept;

    /// @brief 是否不含任何字形与装饰线
    bool empty() const noexcept { return m_glyphs.empty() && m_decorations.empty(); }

    /// @brief 是否包含至少一个可见字形或装饰线
    bool hasVisibleGeometry() const noexcept;

    /// @brief 只读/可写访问样式段列表
    const std::vector<DmTextStyleRun>& styleRuns() const noexcept { return m_styleRuns; }
    std::vector<DmTextStyleRun>& styleRunsMut() noexcept { return m_styleRuns; }

    /// @brief 只读/可写访问扁平字形列表
    const std::vector<DmLayoutGlyph>& glyphs() const noexcept { return m_glyphs; }
    std::vector<DmLayoutGlyph>& glyphsMut() noexcept { return m_glyphs; }

    /// @brief 只读/可写访问合并装饰线列表
    const std::vector<DmLayoutDecoration>& decorations() const noexcept { return m_decorations; }
    std::vector<DmLayoutDecoration>& decorationsMut() noexcept { return m_decorations; }

    /// @brief 只读/可写访问行度量列表
    const std::vector<DmLayoutLine>& lines() const noexcept { return m_lines; }
    std::vector<DmLayoutLine>& linesMut() noexcept { return m_lines; }

    /// @brief 实体坐标系紧致包围盒
    const GeBox3d& bounds() const noexcept { return m_bounds; }

    /// @brief 排版实际占用宽度
    double usedWidth() const noexcept { return m_usedWidth; }
    void setUsedWidth(double w) noexcept { m_usedWidth = w; }

    /// @brief 排版实际占用高度
    double usedHeight() const noexcept { return m_usedHeight; }
    void setUsedHeight(double h) noexcept { m_usedHeight = h; }

    /// @brief 单行 Aligned 等模式计算出的有效字高
    double effectiveHeight() const noexcept { return m_effectiveHeight; }
    void setEffectiveHeight(double h) noexcept { m_effectiveHeight = h; }

    /// @brief 单行 Fit 等模式计算出的有效宽度因子
    double effectiveWidthFactor() const noexcept { return m_effectiveWidthFactor; }
    void setEffectiveWidthFactor(double wf) noexcept { m_effectiveWidthFactor = wf; }

    /// @brief 单行 Fit/Aligned 等模式计算出的有效旋转角（弧度）
    double effectiveAngle() const noexcept { return m_effectiveAngle; }
    void setEffectiveAngle(double a) noexcept { m_effectiveAngle = a; }

    /// @brief 非 Left 对齐反推的插入基点
    const GePoint3d& computedPosition() const noexcept { return m_computedPosition; }
    void setComputedPosition(const GePoint3d& pt) noexcept
    {
        m_computedPosition = pt;
        m_hasComputedPosition = true;
    }
    bool hasComputedPosition() const noexcept { return m_hasComputedPosition; }

    /// @brief 重新计算每行及整体紧致包围盒（含全部可见字形与装饰线）
    void recomputeBounds();

    /// @brief 通过 GI 输出批处理字形串与合并装饰线
    /// @param wd GI 绘制上下文
    void draw(IGiWorldDraw& wd) const;

    /// @brief 零堆分配精确计算点到排版几何的最近距离（三级包围盒分支定界剪枝）
    /// @param worldPt 查询点（实体/世界坐标系）
    /// @param maxSearchDist 最大搜索距离（超过即剪枝）
    /// @param outNearest 非空时写入最近点
    /// @return 最近距离；无命中或超过 maxSearchDist 时返回 DM_MAXDOUBLE
    double distanceToPoint(const GePoint3d& worldPt,
                           double maxSearchDist = DM_MAXDOUBLE,
                           GePoint3d* outNearest = nullptr) const noexcept;

    /// @brief 将可见字形与装饰线炸开为基本实体（SHX 产出折线/圆/圆弧/椭圆，TTF 产出闭合轮廓 DmPolyline，零 DmSolid）
    /// @param out 输出实体列表（所有权归调用方）
    void explodeStrokes(std::vector<std::unique_ptr<DmEntity>>& out) const;

    /// @brief 对已排版几何施加仿射变换并重算包围盒
    /// @param xform 有限、仿射且非奇异的 4x4 矩阵
    /// @return 变换有效返回 true；奇异或非法返回 false
    bool transformBy(const GeMatrix3d& xform);

private:
    std::vector<DmTextStyleRun> m_styleRuns;
    std::vector<DmLayoutGlyph> m_glyphs;
    std::vector<DmLayoutDecoration> m_decorations;
    std::vector<DmLayoutLine> m_lines;
    GeBox3d m_bounds;
    double m_usedWidth = 0.0;
    double m_usedHeight = 0.0;
    double m_effectiveHeight = 0.0;
    double m_effectiveWidthFactor = 1.0;
    double m_effectiveAngle = 0.0;
    GePoint3d m_computedPosition;
    bool m_hasComputedPosition = false;
};

#endif // DMTEXTLAYOUT_H
