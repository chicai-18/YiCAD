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

/// @file DmTextLayout.cpp
/// @brief 扁平只读文字排版缓存实现

#include "DmTextLayout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>

#include "DmEntity.h"
#include "DmGlyph.h"
#include "DmLine.h"
#include "DmPen.h"
#include "GeMatrix3d.h"
#include "IDmFont.h"
#include "IGiDrawable.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"

namespace
{
/// @brief 校验文字排版变换矩阵元素全部有限、为仿射矩阵且非奇异
bool isValidTextLayoutTransform(const GeMatrix3d& xform) noexcept
{
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            if (!std::isfinite(xform.entry[r][c]))
            {
                return false;
            }
        }
    }
    return xform.isAffine() && !xform.isSingular();
}

/// @brief 计算点到二维 AABB 的最小距离平方（盒内返回 0）
double distSqPointToBox2D(const GePoint3d& pt, const GeBox3d& box) noexcept
{
    if (box.isEmpty())
    {
        return std::numeric_limits<double>::max();
    }
    const GePoint3d& lo = box.minPoint();
    const GePoint3d& hi = box.maxPoint();
    double dx = 0.0;
    if (pt.x < lo.x)
    {
        dx = lo.x - pt.x;
    }
    else if (pt.x > hi.x)
    {
        dx = pt.x - hi.x;
    }
    double dy = 0.0;
    if (pt.y < lo.y)
    {
        dy = lo.y - pt.y;
    }
    else if (pt.y > hi.y)
    {
        dy = pt.y - hi.y;
    }
    return dx * dx + dy * dy;
}

/// @brief 栈上零分配计算字形变换后的粗 AABB 到查询点的最小距离平方
double distSqPointToGlyphApproxBox(const GePoint3d& pt, const GeBox3d& emBox, const GiTransform& xf) noexcept
{
    if (emBox.isEmpty())
    {
        return std::numeric_limits<double>::max();
    }
    const GePoint3d& lo = emBox.minPoint();
    const GePoint3d& hi = emBox.maxPoint();
    const std::array<GePoint3d, 4> corners = {
        xf.apply(GePoint3d(lo.x, lo.y, 0.0)),
        xf.apply(GePoint3d(hi.x, lo.y, 0.0)),
        xf.apply(GePoint3d(hi.x, hi.y, 0.0)),
        xf.apply(GePoint3d(lo.x, hi.y, 0.0))
    };
    double minX = corners[0].x;
    double maxX = corners[0].x;
    double minY = corners[0].y;
    double maxY = corners[0].y;
    for (std::size_t i = 1; i < 4; ++i)
    {
        minX = std::min(minX, corners[i].x);
        maxX = std::max(maxX, corners[i].x);
        minY = std::min(minY, corners[i].y);
        maxY = std::max(maxY, corners[i].y);
    }
    double dx = 0.0;
    if (pt.x < minX)
    {
        dx = minX - pt.x;
    }
    else if (pt.x > maxX)
    {
        dx = pt.x - maxX;
    }
    double dy = 0.0;
    if (pt.y < minY)
    {
        dy = minY - pt.y;
    }
    else if (pt.y > maxY)
    {
        dy = pt.y - maxY;
    }
    return dx * dx + dy * dy;
}

/// @brief 零分配计算点 pt 到线段 (a, b) 的距离平方与最近点
double distSqPointToSegment2D(const GePoint3d& pt, const GePoint3d& a, const GePoint3d& b,
                              GePoint3d& outNearest) noexcept
{
    const double vx = b.x - a.x;
    const double vy = b.y - a.y;
    const double lenSq = vx * vx + vy * vy;
    double t = 0.0;
    if (lenSq > 1.0e-30)
    {
        t = std::clamp(((pt.x - a.x) * vx + (pt.y - a.y) * vy) / lenSq, 0.0, 1.0);
    }
    outNearest = GePoint3d(a.x + t * vx, a.y + t * vy, 0.0);
    const double dx = pt.x - outNearest.x;
    const double dy = pt.y - outNearest.y;
    return dx * dx + dy * dy;
}

/// @brief 安全获取样式段引用（越界时回退到默认 ByBlock 属性）
DmTextStyleRun safeStyleRun(const std::vector<DmTextStyleRun>& runs, std::uint32_t index) noexcept
{
    if (index < runs.size())
    {
        return runs[index];
    }
    return DmTextStyleRun{};
}

/// @brief GI 批处理字形串适配器（同字体、同渲染属性连续字形合并为单次 draw）
class LayoutGlyphRunDrawable final : public IGiDrawable
{
public:
    LayoutGlyphRunDrawable(const IDmFont* font,
                           const DmTextStyleRun& style,
                           std::vector<GiGlyph> glyphs) noexcept
        : m_font(font)
        , m_style(style)
        , m_glyphs(std::move(glyphs))
    {
    }

    void setAttributes(IGiSubEntityTraits& traits) const override
    {
        traits.setColor(m_style.color);
        traits.setLineWeight(m_style.lineWeight);
        traits.setLineType(m_style.lineTypeId);
        traits.setLayer(DmTypedId<DmLayer>{});
    }

    void worldDraw(IGiWorldDraw& wd) const override
    {
        if (!m_font || m_glyphs.empty())
        {
            return;
        }
        GiGlyphRun run;
        run.font = m_font;
        run.glyphs = m_glyphs;
        wd.geometry().glyphRun(run);
    }

private:
    const IDmFont* m_font = nullptr;
    DmTextStyleRun m_style;
    std::vector<GiGlyph> m_glyphs;
};

/// @brief GI 批处理装饰线适配器（同渲染属性连续装饰线合并为单次 draw）
class LayoutDecorationRunDrawable final : public IGiDrawable
{
public:
    LayoutDecorationRunDrawable(const DmTextStyleRun& style,
                                std::span<const DmLayoutDecoration> decorations) noexcept
        : m_style(style)
        , m_decorations(decorations)
    {
    }

    void setAttributes(IGiSubEntityTraits& traits) const override
    {
        traits.setColor(m_style.color);
        traits.setLineWeight(m_style.lineWeight);
        traits.setLineType(m_style.lineTypeId);
        traits.setLayer(DmTypedId<DmLayer>{});
    }

    void worldDraw(IGiWorldDraw& wd) const override
    {
        IGiGeometry& geom = wd.geometry();
        for (const DmLayoutDecoration& dec : m_decorations)
        {
            const std::array<GePoint3d, 2> pts = {dec.p0, dec.p1};
            geom.polyline(pts, {}, {}, GiPolylineFlags::None);
        }
    }

private:
    DmTextStyleRun m_style;
    std::span<const DmLayoutDecoration> m_decorations;
};
} // namespace

void DmTextLayout::clear() noexcept
{
    m_styleRuns.clear();
    m_glyphs.clear();
    m_decorations.clear();
    m_lines.clear();
    m_bounds.reset();
    m_usedWidth = 0.0;
    m_usedHeight = 0.0;
    m_effectiveHeight = 0.0;
    m_effectiveWidthFactor = 1.0;
    m_effectiveAngle = 0.0;
    m_computedPosition = GePoint3d::kOrigin;
    m_hasComputedPosition = false;
}

bool DmTextLayout::hasVisibleGeometry() const noexcept
{
    if (!m_decorations.empty())
    {
        return true;
    }
    for (const DmLayoutGlyph& g : m_glyphs)
    {
        if (!g.isWhitespace && g.font != nullptr)
        {
            return true;
        }
    }
    return false;
}

void DmTextLayout::recomputeBounds()
{
    m_bounds.reset();

    if (!m_lines.empty())
    {
        const std::size_t totalGlyphs = m_glyphs.size();
        for (DmLayoutLine& line : m_lines)
        {
            line.bounds.reset();
            const std::size_t begin = std::min<std::size_t>(line.firstGlyph, totalGlyphs);
            const std::size_t end = std::min<std::size_t>(begin + line.glyphCount, totalGlyphs);
            for (std::size_t i = begin; i < end; ++i)
            {
                const DmLayoutGlyph& g = m_glyphs[i];
                if (g.isWhitespace || !g.font)
                {
                    continue;
                }
                if (const DmGlyph* dg = g.font->findGlyph(g.code))
                {
                    dg->expandTransformedBounds(g.transform, line.bounds);
                }
            }
            m_bounds.merge(line.bounds);
        }
    }
    else
    {
        for (const DmLayoutGlyph& g : m_glyphs)
        {
            if (g.isWhitespace || !g.font)
            {
                continue;
            }
            if (const DmGlyph* dg = g.font->findGlyph(g.code))
            {
                dg->expandTransformedBounds(g.transform, m_bounds);
            }
        }
    }

    for (const DmLayoutDecoration& dec : m_decorations)
    {
        m_bounds.addPoint(dec.p0);
        m_bounds.addPoint(dec.p1);
    }
}

void DmTextLayout::draw(IGiWorldDraw& wd) const
{
    // 1. 连续同字体、同渲染属性的可见字形合批输出 GiGlyphRun
    std::size_t idx = 0;
    const std::size_t glyphCount = m_glyphs.size();
    while (idx < glyphCount)
    {
        const DmLayoutGlyph& first = m_glyphs[idx];
        if (first.isWhitespace || !first.font)
        {
            ++idx;
            continue;
        }
        const DmTextStyleRun firstStyle = safeStyleRun(m_styleRuns, first.styleRunIndex);
        std::vector<GiGlyph> batch;
        batch.push_back(GiGlyph{first.code, first.transform});

        std::size_t next = idx + 1;
        while (next < glyphCount)
        {
            const DmLayoutGlyph& cur = m_glyphs[next];
            if (cur.isWhitespace || !cur.font)
            {
                // 空白字符不拆散同一字体同属性的字形串
                ++next;
                continue;
            }
            const DmTextStyleRun curStyle = safeStyleRun(m_styleRuns, cur.styleRunIndex);
            if (cur.font != first.font || !curStyle.hasSameRenderTraits(firstStyle))
            {
                break;
            }
            batch.push_back(GiGlyph{cur.code, cur.transform});
            ++next;
        }

        const LayoutGlyphRunDrawable runDrawable(first.font, firstStyle, std::move(batch));
        wd.geometry().draw(runDrawable);
        idx = next;
    }

    // 2. 连续同渲染属性的合并装饰线批量输出
    std::size_t decIdx = 0;
    const std::size_t decCount = m_decorations.size();
    while (decIdx < decCount)
    {
        const DmTextStyleRun firstStyle = safeStyleRun(m_styleRuns, m_decorations[decIdx].styleRunIndex);
        std::size_t decEnd = decIdx + 1;
        while (decEnd < decCount)
        {
            const DmTextStyleRun curStyle = safeStyleRun(m_styleRuns, m_decorations[decEnd].styleRunIndex);
            if (!curStyle.hasSameRenderTraits(firstStyle))
            {
                break;
            }
            ++decEnd;
        }
        const std::span<const DmLayoutDecoration> span(m_decorations.data() + decIdx, decEnd - decIdx);
        const LayoutDecorationRunDrawable decDrawable(firstStyle, span);
        wd.geometry().draw(decDrawable);
        decIdx = decEnd;
    }
}

double DmTextLayout::distanceToPoint(const GePoint3d& worldPt,
                                     double maxSearchDist,
                                     GePoint3d* outNearest) const noexcept
{
    if (m_bounds.isEmpty() || maxSearchDist < 0.0)
    {
        return DM_MAXDOUBLE;
    }

    const double capDist = std::min(maxSearchDist, DM_MAXDOUBLE);
    double bestDistSq = (capDist < std::numeric_limits<double>::max() * 0.5)
        ? capDist * capDist
        : std::numeric_limits<double>::max();
    if (distSqPointToBox2D(worldPt, m_bounds) > bestDistSq)
    {
        return DM_MAXDOUBLE;
    }

    bool found = false;
    GePoint3d bestPt;
    GePoint3d candPt;

    // 1. 优先检测装饰线（数量通常极少，命中即收紧剪枝上界）
    for (const DmLayoutDecoration& dec : m_decorations)
    {
        const double dSq = distSqPointToSegment2D(worldPt, dec.p0, dec.p1, candPt);
        if (!found || dSq < bestDistSq)
        {
            if (dSq <= bestDistSq)
            {
                bestDistSq = dSq;
                bestPt = candPt;
                found = true;
                if (bestDistSq == 0.0)
                {
                    if (outNearest)
                    {
                        *outNearest = bestPt;
                    }
                    return 0.0;
                }
            }
        }
    }

    auto testGlyph = [&](const DmLayoutGlyph& g) noexcept -> bool {
        if (g.isWhitespace || !g.font)
        {
            return false;
        }
        const DmGlyph* dg = g.font->findGlyph(g.code);
        if (!dg || dg->isEmpty())
        {
            return false;
        }
        if (found && distSqPointToGlyphApproxBox(worldPt, dg->bounds(), g.transform) > bestDistSq)
        {
            return false;
        }
        if (!found && distSqPointToGlyphApproxBox(worldPt, dg->bounds(), g.transform) > bestDistSq)
        {
            return false;
        }
        const double d = dg->distanceToPoint(g.transform, worldPt, &candPt);
        if (d >= std::numeric_limits<double>::max() * 0.5)
        {
            return false;
        }
        const double dSq = d * d;
        if (!found || dSq < bestDistSq)
        {
            if (dSq <= bestDistSq)
            {
                bestDistSq = dSq;
                bestPt = candPt;
                found = true;
                return bestDistSq == 0.0;
            }
        }
        return false;
    };

    // 2. 三级包围盒分支定界：实体 -> 行 -> 字形
    if (!m_lines.empty())
    {
        const std::size_t totalGlyphs = m_glyphs.size();
        for (const DmLayoutLine& line : m_lines)
        {
            if (line.bounds.isEmpty())
            {
                continue;
            }
            if (distSqPointToBox2D(worldPt, line.bounds) > bestDistSq)
            {
                continue;
            }
            const std::size_t begin = std::min<std::size_t>(line.firstGlyph, totalGlyphs);
            const std::size_t end = std::min<std::size_t>(begin + line.glyphCount, totalGlyphs);
            for (std::size_t i = begin; i < end; ++i)
            {
                if (testGlyph(m_glyphs[i]))
                {
                    if (outNearest)
                    {
                        *outNearest = bestPt;
                    }
                    return 0.0;
                }
            }
        }
    }
    else
    {
        for (const DmLayoutGlyph& g : m_glyphs)
        {
            if (testGlyph(g))
            {
                if (outNearest)
                {
                    *outNearest = bestPt;
                }
                return 0.0;
            }
        }
    }

    if (!found)
    {
        return DM_MAXDOUBLE;
    }
    const double bestDist = std::sqrt(bestDistSq);
    if (bestDist > capDist)
    {
        return DM_MAXDOUBLE;
    }
    if (outNearest)
    {
        *outNearest = bestPt;
    }
    return bestDist;
}

void DmTextLayout::explodeStrokes(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    for (const DmLayoutGlyph& g : m_glyphs)
    {
        if (g.isWhitespace || !g.font)
        {
            continue;
        }
        const DmGlyph* dg = g.font->findGlyph(g.code);
        if (!dg || dg->isEmpty())
        {
            continue;
        }
        const std::size_t prevSize = out.size();
        dg->explodeToEntities(g.transform, out);
        const DmTextStyleRun style = safeStyleRun(m_styleRuns, g.styleRunIndex);
        const DmPen pen(style.color, style.lineWeight, style.lineTypeId);
        for (std::size_t i = prevSize; i < out.size(); ++i)
        {
            if (out[i])
            {
                out[i]->setPen(pen);
                out[i]->setLayer(nullptr);
            }
        }
    }

    for (const DmLayoutDecoration& dec : m_decorations)
    {
        const DmTextStyleRun style = safeStyleRun(m_styleRuns, dec.styleRunIndex);
        const DmPen pen(style.color, style.lineWeight, style.lineTypeId);
        auto line = std::make_unique<DmLine>(nullptr, dec.p0, dec.p1);
        line->setPen(pen);
        line->setLayer(nullptr);
        line->update();
        line->calculateBorders();
        out.push_back(std::move(line));
    }
}

bool DmTextLayout::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTextLayoutTransform(xform))
    {
        return false;
    }
    const GiTransform giXform = GiTransform::fromGeMatrix3d(xform);
    for (DmLayoutGlyph& g : m_glyphs)
    {
        g.transform = giXform * g.transform;
    }
    for (DmLayoutDecoration& dec : m_decorations)
    {
        dec.p0 = xform.transformPoint(dec.p0);
        dec.p1 = xform.transformPoint(dec.p1);
    }
    recomputeBounds();
    return true;
}
