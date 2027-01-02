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

/// @file DmShxFont.h
/// @brief SHX 矢量笔画字体（惰性加载、并发安全、纯值 DmGlyph 缓存）

#ifndef DMSHXFONT_H
#define DMSHXFONT_H

#include <atomic>
#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

#include <QByteArrayView>

#include "DmGlyph.h"
#include "DmShxParser.h"
#include "IDmFont.h"

/// @brief SHX 矢量笔画字体实现（支持 ASCII / Unifont / BigFont）
class DmShxFont final : public IDmFont
{
public:
    /// @brief 从轻量描述符构造（惰性加载，构造时不读盘）
    explicit DmShxFont(DmFontDescriptor descriptor);

    /// @brief 从内存 SHX 字节流直接构造并解析（供单元测试与内嵌字体使用）
    /// @param name 逻辑字体名
    /// @param bytes 完整 SHX 文件字节
    /// @return 解析成功返回实例；无效返回 nullptr
    static std::unique_ptr<DmShxFont> createFromMemory(const QString& name, QByteArrayView bytes);

    ~DmShxFont() override = default;

    // IGiFont
    std::uint64_t fontCacheId() const noexcept override { return m_cacheId; }
    GiFontKind fontKind() const noexcept override { return GiFontKind::Stroke; }
    const IGiDrawable* glyph(char32_t code) const override;
    const GiGlyphOutline* glyphOutline(char32_t code) const override;
    bool glyphExtent(char32_t code, double& minX, double& maxX) const override;

    // IDmFont
    const DmFontDescriptor& descriptor() const noexcept override { return m_descriptor; }
    const DmFontMetrics& metrics() const noexcept override { return m_metrics; }
    DmFontKind kind() const noexcept override { return m_descriptor.kind; }
    bool isLoaded() const noexcept override { return m_loaded.load(std::memory_order_acquire); }
    bool ensureLoaded() override;
    const DmGlyph* findGlyph(char32_t code) const override;
    bool hasGlyph(char32_t code) const override;

private:
    bool ensureLoadedLocked() const;

    std::uint64_t m_cacheId = 0;
    DmFontDescriptor m_descriptor;
    mutable DmFontMetrics m_metrics;
    mutable DmShxParser m_parser;
    mutable std::atomic<bool> m_loaded{false};
    mutable bool m_loadFailed = false;
    mutable std::shared_mutex m_mutex;
    mutable std::unordered_map<char32_t, std::unique_ptr<DmGlyph>> m_glyphs;
    mutable std::unordered_set<char32_t> m_missing;
};

#endif // DMSHXFONT_H
