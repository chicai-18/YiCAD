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

/// @file IGiFont.h
/// @brief GI 的字体句柄：按字符码给出字形

#ifndef IGIFONT_H
#define IGIFONT_H

#include <cstdint>

#include "GiGlyphOutline.h"

class IGiDrawable;

/// @brief 字体。glyphRun 经它取每个字形的几何，GS 按 (fontCacheId, 字符码) 缓存字形（第 4.3.3 节）
class IGiFont
{
public:
    virtual ~IGiFont() = default;

    /// @brief 进程内唯一单调递增的字体缓存 ID（防字体重载裸指针地址 ABA 冲突）
    virtual std::uint64_t fontCacheId() const noexcept = 0;

    /// @brief 字体几何表达类型（Stroke 表示 SHX 矢量笔画字体，Outline 表示 TrueType/OpenType 轮廓字体）
    virtual GiFontKind fontKind() const noexcept = 0;

    /// @brief 字符码对应的矢量字形，在字形坐标系里（Stroke 字体使用；Outline 字体可返回 nullptr）
    /// @details 字形的 ByBlock 属性取 glyphRun 当时的属性。首次取某个字形可能要生成它，调用方负责串行化
    virtual const IGiDrawable* glyph(char32_t code) const = 0;

    /// @brief 字符码对应的二次贝塞尔轮廓（Outline 字体使用；Stroke 字体返回 nullptr）
    virtual const GiGlyphOutline* glyphOutline(char32_t code) const = 0;

    /// @brief 字形在 em 空间的横向范围（小字细条 LOD 与宽度估算用）
    /// @param code Unicode 码点
    /// @param minX 输出最小 X 坐标
    /// @param maxX 输出最大 X 坐标
    /// @return 找到字形且存在有效范围时返回 true
    virtual bool glyphExtent(char32_t code, double& minX, double& maxX) const = 0;
};

#endif // IGIFONT_H
