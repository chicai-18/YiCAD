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

/// @file GiGlyphOutline.h
/// @brief GI 字体表达类型与规范化二次贝塞尔轮廓（供 Slug GPU 曲线渲染使用）

#ifndef GIGLYPHOUTLINE_H
#define GIGLYPHOUTLINE_H

#include <cstdint>
#include <vector>

#include "GePoint3d.h"

/// @brief 字体几何表达类型（决定 GS 编译分流）
enum class GiFontKind : std::uint8_t
{
    Stroke,   ///< 矢量笔画字体（SHX），走 GsClass::Segment/Arc 共享几何实例化
    Outline   ///< 闭合轮廓字体（TTF/OTF），走 Slug GPU 曲线渲染（GsClass::Glyph）
};

/// @brief 单段二次贝塞尔曲线（字形规范化 em 空间）
struct GiQuadBezier
{
    GePoint3d p0;  ///< 起点
    GePoint3d p1;  ///< 控制点
    GePoint3d p2;  ///< 终点
};

/// @brief 一条闭合二次贝塞尔轮廓环（相邻段首尾相连，末段 p2 回到首段 p0）
struct GiQuadContour
{
    std::vector<GiQuadBezier> curves;
};

/// @brief 单个字形的规范化二次贝塞尔轮廓集（Non-Zero Winding 语义）
struct GiGlyphOutline
{
    std::vector<GiQuadContour> contours;
    double minX = 0.0;
    double minY = 0.0;
    double maxX = 0.0;
    double maxY = 0.0;

    /// @brief 判断轮廓集合是否为空
    bool empty() const noexcept { return contours.empty(); }
};

#endif // GIGLYPHOUTLINE_H
