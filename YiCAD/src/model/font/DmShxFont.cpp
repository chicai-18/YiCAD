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

/// @file DmShxFont.cpp
/// @brief SHX 矢量笔画字体实现

#include "DmShxFont.h"

#include <mutex>

DmShxFont::DmShxFont(DmFontDescriptor descriptor)
    : m_cacheId(IDmFont::nextCacheId())
    , m_descriptor(std::move(descriptor))
{
}

std::unique_ptr<DmShxFont> DmShxFont::createFromMemory(const QString& name, QByteArrayView bytes)
{
    DmFontDescriptor desc;
    desc.fileName = name;
    desc.familyName = name;
    desc.localizedFamilyName = name;
    desc.styleName = QStringLiteral("Regular");

    auto font = std::make_unique<DmShxFont>(std::move(desc));
    if (!font->m_parser.parseBytes(bytes, name))
    {
        return nullptr;
    }
    font->m_descriptor.kind = font->m_parser.kind();
    font->m_descriptor.valid = true;
    font->m_metrics = font->m_parser.metrics();
    font->m_loaded.store(true, std::memory_order_release);
    return font;
}

bool DmShxFont::ensureLoadedLocked() const
{
    if (m_loaded.load(std::memory_order_acquire))
    {
        return m_parser.isValid();
    }
    if (m_loadFailed)
    {
        return false;
    }
    if (m_descriptor.filePath.isEmpty() || !m_parser.parseFile(m_descriptor.filePath))
    {
        m_loadFailed = true;
        return false;
    }
    m_metrics = m_parser.metrics();
    m_loaded.store(true, std::memory_order_release);
    return true;
}

bool DmShxFont::ensureLoaded()
{
    if (m_loaded.load(std::memory_order_acquire))
    {
        return m_parser.isValid();
    }
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    return ensureLoadedLocked();
}

const DmGlyph* DmShxFont::findGlyph(char32_t code) const
{
    // 快速路径：共享锁查缓存
    {
        std::shared_lock<std::shared_mutex> readLock(m_mutex);
        if (m_loaded.load(std::memory_order_acquire))
        {
            if (const auto it = m_glyphs.find(code); it != m_glyphs.end())
            {
                return it->second.get();
            }
            if (m_missing.find(code) != m_missing.end())
            {
                return nullptr;
            }
        }
    }

    // 慢速路径：独占锁加载字体并构建字形
    std::unique_lock<std::shared_mutex> writeLock(m_mutex);
    if (!ensureLoadedLocked())
    {
        return nullptr;
    }
    if (const auto it = m_glyphs.find(code); it != m_glyphs.end())
    {
        return it->second.get();
    }
    if (m_missing.find(code) != m_missing.end())
    {
        return nullptr;
    }

    std::unique_ptr<DmGlyph> built = m_parser.buildGlyph(code, false);
    if (!built)
    {
        // SHX 未定义空格时合成空白字形，避免空格回退为 '?'
        if (code == U' ')
        {
            built = std::make_unique<DmGlyph>();
            built->metricsMut().advanceX = m_metrics.defaultSpaceWidth;
            built->metricsMut().isWhitespace = true;
        }
        else
        {
            m_missing.insert(code);
            return nullptr;
        }
    }
    DmGlyph* raw = built.get();
    m_glyphs.emplace(code, std::move(built));
    return raw;
}

bool DmShxFont::hasGlyph(char32_t code) const
{
    return findGlyph(code) != nullptr;
}

const IGiDrawable* DmShxFont::glyph(char32_t code) const
{
    const DmGlyph* g = findGlyph(code);
    return g ? g->asDrawable() : nullptr;
}

const GiGlyphOutline* DmShxFont::glyphOutline(char32_t code) const
{
    (void)code;
    return nullptr;
}

bool DmShxFont::glyphExtent(char32_t code, double& minX, double& maxX) const
{
    const DmGlyph* g = findGlyph(code);
    if (!g)
    {
        return false;
    }
    minX = g->metrics().minX;
    maxX = g->metrics().maxX;
    return true;
}
