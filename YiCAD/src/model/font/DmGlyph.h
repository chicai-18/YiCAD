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

/// @file DmGlyph.h
/// @brief 纯值 POD 字形几何与度量（脱离 DmEntity/DmObject，支持 SHX 笔画与 TTF 二次贝塞尔轮廓）

#ifndef DMGLYPH_H
#define DMGLYPH_H

#include <memory>
#include <vector>

#include "GeBox3d.h"
#include "GePoint3d.h"
#include "GiGlyphOutline.h"
#include "GiTransform.h"
#include "IGiDrawable.h"

class DmEntity;

/// @brief 单个字形的归一化度量（em 空间，capHeight = 1.0）
struct DmGlyphMetrics
{
    double advanceX = 0.0;      ///< 水平前进宽
    double bearingX = 0.0;      ///< 左边距
    double bearingY = 0.0;      ///< 基线到顶边距离
    double width = 0.0;         ///< 墨水宽度
    double height = 0.0;        ///< 墨水高度
    double minX = 0.0;          ///< 紧致包围盒最小 X
    double minY = 0.0;          ///< 紧致包围盒最小 Y
    double maxX = 0.0;          ///< 紧致包围盒最大 X
    double maxY = 0.0;          ///< 紧致包围盒最大 Y
    bool isWhitespace = false;  ///< 是否为空白字形（无墨水几何）
};

/// @brief SHX 折线笔画（纯值点序列）
struct DmGlyphPolyline
{
    std::vector<GePoint3d> points;
    bool closed = false;
};

/// @brief SHX 圆弧笔画（sweepAngle > 0 为逆时针，< 0 为顺时针）
struct DmGlyphArc
{
    GePoint3d center;
    double radius = 0.0;
    double startAngle = 0.0;
    double sweepAngle = 0.0;
};

/// @brief SHX 整圆笔画
struct DmGlyphCircle
{
    GePoint3d center;
    double radius = 0.0;
};

/// @brief 单个字形的纯值几何与度量容器（零 DmEntity 存储依赖）
class DmGlyph
{
public:
    DmGlyph() noexcept = default;
    DmGlyph(const DmGlyph& other);
    DmGlyph& operator=(const DmGlyph& other);
    DmGlyph(DmGlyph&& other) noexcept;
    DmGlyph& operator=(DmGlyph&& other) noexcept;
    ~DmGlyph() = default;

    /// @brief 只读访问字形度量
    const DmGlyphMetrics& metrics() const noexcept { return m_metrics; }
    /// @brief 可写访问字形度量
    DmGlyphMetrics& metricsMut() noexcept { return m_metrics; }

    /// @brief 只读访问 SHX 折线笔画
    const std::vector<DmGlyphPolyline>& polylines() const noexcept { return m_polylines; }
    /// @brief 可写访问 SHX 折线笔画
    std::vector<DmGlyphPolyline>& polylinesMut() noexcept { return m_polylines; }

    /// @brief 只读访问 SHX 圆弧笔画
    const std::vector<DmGlyphArc>& arcs() const noexcept { return m_arcs; }
    /// @brief 可写访问 SHX 圆弧笔画
    std::vector<DmGlyphArc>& arcsMut() noexcept { return m_arcs; }

    /// @brief 只读访问 SHX 整圆笔画
    const std::vector<DmGlyphCircle>& circles() const noexcept { return m_circles; }
    /// @brief 可写访问 SHX 整圆笔画
    std::vector<DmGlyphCircle>& circlesMut() noexcept { return m_circles; }

    /// @brief 只读访问 TTF/OTF 二次贝塞尔轮廓
    const GiGlyphOutline& outline() const noexcept { return m_outline; }
    /// @brief 可写访问 TTF/OTF 二次贝塞尔轮廓
    GiGlyphOutline& outlineMut() noexcept { return m_outline; }

    /// @brief em 空间 2D 单调链凸包
    const std::vector<GePoint3d>& convexHull() const noexcept { return m_convexHull; }

    /// @brief em 空间紧致包围盒
    const GeBox3d& bounds() const noexcept { return m_bounds; }

    /// @brief 是否存在 SHX 笔画几何
    bool hasStrokes() const noexcept
    {
        return !m_polylines.empty() || !m_arcs.empty() || !m_circles.empty();
    }

    /// @brief 是否存在 TTF/OTF 轮廓几何
    bool hasOutline() const noexcept { return !m_outline.empty(); }

    /// @brief 是否为空字形（无任何墨水几何）
    bool isEmpty() const noexcept { return !hasStrokes() && !hasOutline(); }

    /// @brief 获取供 IGiFont::glyph() 返回的轻量绘制适配器（零堆分配；仅 Stroke 字体有效）
    const IGiDrawable* asDrawable() const noexcept;

    /// @brief 计算精确 em 空间包围盒、度量极值与 2D 单调链凸包
    void finalize();

    /// @brief 将字形经仿射变换 xf 后的紧致包围盒合并进 ioBounds
    /// @param xf em 空间到目标坐标系的仿射变换
    /// @param ioBounds 待扩充的世界/局部包围盒
    void expandTransformedBounds(const GiTransform& xf, GeBox3d& ioBounds) const;

    /// @brief 精确 Non-Zero 绕数判定点是否在字形轮廓内部（与 Slug calcRootCode 完全一致，零堆分配）
    /// @param emPt 字形 em 空间测试点
    /// @return 绕数非零返回 true（仅对 Outline 字形有效）
    bool containsPointEm(const GePoint3d& emPt) const noexcept;

    /// @brief 在 em 空间零堆分配计算点到字形的精确最近距离
    /// @param emPt 字形 em 空间测试点
    /// @param outNearestEm 非空时输出最近点
    /// @return 精确距离（轮廓内部返回 0.0；空字形返回 max double）
    double distanceToPointEm(const GePoint3d& emPt, GePoint3d* outNearestEm = nullptr) const noexcept;

    /// @brief 在世界空间零堆分配计算点到变换后字形的精确最近距离
    /// @param xf em 空间到世界坐标系的仿射变换
    /// @param worldPt 世界空间测试点
    /// @param outNearestWorld 非空时输出世界空间最近点
    /// @return 精确距离（轮廓内部返回 0.0；空字形返回 max double）
    double distanceToPoint(const GiTransform& xf, const GePoint3d& worldPt,
                           GePoint3d* outNearestWorld = nullptr) const noexcept;

    /// @brief 将字形炸开为基本实体（SHX -> DmPolyline/DmCircle/DmArc/DmEllipse；TTF -> 闭合轮廓 DmPolyline，零 DmSolid）
    /// @param xf em 空间到目标坐标系的仿射变换
    /// @param out 输出实体列表（所有权归调用方）
    void explodeToEntities(const GiTransform& xf, std::vector<std::unique_ptr<DmEntity>>& out) const;

private:
    /// @brief 零堆分配 SHX 笔画 GI 绘制适配器
    class StrokeDrawable final : public IGiDrawable
    {
    public:
        explicit StrokeDrawable(const DmGlyph* owner) noexcept
            : m_owner(owner)
        {
        }

        void setOwner(const DmGlyph* owner) noexcept { m_owner = owner; }
        void setAttributes(IGiSubEntityTraits& traits) const override;
        void worldDraw(IGiWorldDraw& wd) const override;

    private:
        const DmGlyph* m_owner = nullptr;
    };

    DmGlyphMetrics m_metrics;
    std::vector<DmGlyphPolyline> m_polylines;
    std::vector<DmGlyphArc> m_arcs;
    std::vector<DmGlyphCircle> m_circles;
    GiGlyphOutline m_outline;
    std::vector<GePoint3d> m_convexHull;
    GeBox3d m_bounds;
    StrokeDrawable m_strokeDrawable{this};
};

#endif // DMGLYPH_H
