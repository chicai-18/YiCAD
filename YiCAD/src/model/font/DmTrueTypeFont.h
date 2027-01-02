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

/// @file DmTrueTypeFont.h
/// @brief TrueType/OpenType 轮廓字体（惰性加载、TTC faceIndex、二次贝塞尔提取与合成粗体）

#ifndef DMTRUETYPEFONT_H
#define DMTRUETYPEFONT_H

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

#include <ft2build.h>
#include FT_FREETYPE_H

#include "DmGlyph.h"
#include "IDmFont.h"

/// @brief TrueType / OpenType 字体实现（输出规范化二次贝塞尔轮廓供 Slug GPU 曲线渲染）
class DmTrueTypeFont final : public IDmFont
{
public:
    /// @brief 从轻量描述符构造（惰性加载，构造时不打开文件）
    /// @param descriptor 字体描述符（包含绝对路径与 TTC faceIndex）
    /// @param ftLibrary 共享 FT_Library 句柄（由调用方/DmFontManager 持有）
    /// @param ftLibraryMutex 保护 FT_Open_Face / FT_Done_Face 的互斥锁指针（可为空）
    DmTrueTypeFont(DmFontDescriptor descriptor,
                   FT_Library ftLibrary,
                   std::mutex* ftLibraryMutex = nullptr);

    ~DmTrueTypeFont() override;

    DmTrueTypeFont(const DmTrueTypeFont&) = delete;
    DmTrueTypeFont& operator=(const DmTrueTypeFont&) = delete;

    // IGiFont
    std::uint64_t fontCacheId() const noexcept override { return m_cacheId; }
    GiFontKind fontKind() const noexcept override { return GiFontKind::Outline; }
    const IGiDrawable* glyph(char32_t code) const override;
    const GiGlyphOutline* glyphOutline(char32_t code) const override;
    bool glyphExtent(char32_t code, double& minX, double& maxX) const override;

    // IDmFont
    const DmFontDescriptor& descriptor() const noexcept override { return m_descriptor; }
    const DmFontMetrics& metrics() const noexcept override { return m_metrics; }
    DmFontKind kind() const noexcept override { return DmFontKind::TrueType; }
    bool isLoaded() const noexcept override { return m_loaded.load(std::memory_order_acquire); }
    bool ensureLoaded() override;
    const DmGlyph* findGlyph(char32_t code) const override;
    bool hasGlyph(char32_t code) const override;

    /// @brief 归一化缩放因子（设计单位 -> em 空间，capHeight = 1.0）
    double unitScale() const noexcept { return m_unitScale; }

private:
    bool ensureLoadedLocked() const;
    double resolveCapHeightUnits() const;
    std::unique_ptr<DmGlyph> buildGlyphLocked(char32_t code) const;

    static unsigned long ftStreamRead(FT_Stream stream, unsigned long offset,
                                      unsigned char* buffer, unsigned long count);
    static void ftStreamClose(FT_Stream stream);

    std::uint64_t m_cacheId = 0;
    DmFontDescriptor m_descriptor;
    FT_Library m_ftLibrary = nullptr;
    std::mutex* m_ftLibraryMutex = nullptr;

    mutable FT_Face m_face = nullptr;
    mutable std::FILE* m_file = nullptr;
    mutable FT_StreamRec m_stream{};
    mutable double m_unitScale = 1.0;
    mutable DmFontMetrics m_metrics;
    mutable std::atomic<bool> m_loaded{false};
    mutable bool m_loadFailed = false;
    mutable std::shared_mutex m_mutex;
    mutable std::unordered_map<char32_t, std::unique_ptr<DmGlyph>> m_glyphs;
    mutable std::unordered_set<char32_t> m_missing;
};

#endif // DMTRUETYPEFONT_H
