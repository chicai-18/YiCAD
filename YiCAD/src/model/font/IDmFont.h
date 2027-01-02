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

/// @file IDmFont.h
/// @brief Model 层统一字体抽象接口（继承 IGiFont，统一 SHX 与 TrueType/OpenType）

#ifndef IDMFONT_H
#define IDMFONT_H

#include <atomic>
#include <cstdint>

#include "DmFontTypes.h"
#include "IGiFont.h"

class DmGlyph;

/// @brief 新字体子系统的统一字体接口
class IDmFont : public IGiFont
{
public:
    ~IDmFont() override = default;

    /// @brief 字体描述符
    virtual const DmFontDescriptor& descriptor() const noexcept = 0;

    /// @brief 归一化后的字体度量（capHeight = 1.0）
    virtual const DmFontMetrics& metrics() const noexcept = 0;

    /// @brief 字体格式类型
    virtual DmFontKind kind() const noexcept = 0;

    /// @brief 是否已完成底层字体文件加载
    virtual bool isLoaded() const noexcept = 0;

    /// @brief 惰性加载底层字体文件（线程安全，幂等）
    /// @return 加载成功返回 true
    virtual bool ensureLoaded() = 0;

    /// @brief 查找并惰性构建指定 Unicode 码点的字形
    /// @param code Unicode 码点（支持非 BMP）
    /// @return 字形指针（由字体对象持有）；不存在时返回 nullptr
    virtual const DmGlyph* findGlyph(char32_t code) const = 0;

    /// @brief 判断字体是否包含指定 Unicode 码点的字形
    virtual bool hasGlyph(char32_t code) const = 0;

    /// @brief 是否为 SHX 矢量字体
    bool isShx() const noexcept { return isShxFontKind(kind()); }

    /// @brief 是否为系统轮廓字体（TrueType / OpenType）
    bool isSystemFont() const noexcept { return isTrueTypeFontKind(kind()); }

    /// @brief 分配进程内唯一单调递增的字体缓存 ID
    static std::uint64_t nextCacheId() noexcept
    {
        static std::atomic<std::uint64_t> s_nextId{1};
        return s_nextId.fetch_add(1, std::memory_order_relaxed);
    }
};

#endif // IDMFONT_H
