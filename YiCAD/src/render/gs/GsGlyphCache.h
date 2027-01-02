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

/// @file GsGlyphCache.h
/// @brief 进程共享的 Slug GPU 字形缓存（GlyphTable 纹素缓冲 + Curves/Bands 存储缓冲）

#ifndef GSGLYPHCACHE_H
#define GSGLYPHCACHE_H

#include <cstddef>
#include <cstdint>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

#include "GsArena.h"
#include "RhiDevice.h"

class IGiFont;

/// @brief 进程共享字形缓存键（以 fontCacheId 防字体重载后的裸指针地址 ABA 冲突）
struct GsGlyphKey
{
    std::uint64_t fontCacheId = 0;
    char32_t code = 0;

    bool operator==(const GsGlyphKey&) const = default;
};

/// @brief GsGlyphKey 哈希函数
struct GsGlyphKeyHash
{
    std::size_t operator()(const GsGlyphKey& key) const noexcept
    {
        std::uint64_t h = key.fontCacheId ^ (static_cast<std::uint64_t>(key.code) * 0x9E3779B97F4A7C15ull);
        h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ull;
        h = (h ^ (h >> 27)) * 0x94D049BB133111EBull;
        return static_cast<std::size_t>(h ^ (h >> 31));
    }
};

/// @brief 归属 GsDevice 的 Slug 二次贝塞尔字形 GPU 缓存（append-only）
/// @details acquire() 支持多线程并发调用（shared_mutex 保护）；
///          GPU 缓冲扩容、上传与绑定组重建仅在渲染线程调用 sync() 时执行。
class GsGlyphCache
{
public:
    GsGlyphCache();
    ~GsGlyphCache();
    GsGlyphCache(const GsGlyphCache&) = delete;
    GsGlyphCache& operator=(const GsGlyphCache&) = delete;

    /// @brief 线程安全查询或构建一个 Outline 字体的 Slug 字形条目
    /// @param font 字体接口（应为 GiFontKind::Outline）
    /// @param code Unicode 码点
    /// @param outGlyphId 输出字形在 GlyphTable 中的下标
    /// @param outMinX 输出 em 空间紧致包围盒最小 X
    /// @param outMaxX 输出 em 空间紧致包围盒最大 X
    /// @return 字形有效且包含至少一条曲线时返回 true；空白或缺失返回 false
    bool acquire(const IGiFont& font, char32_t code, std::uint32_t& outGlyphId,
                 double& outMinX, double& outMaxX);

    /// @brief 在渲染线程同步待上传数据到 GPU，并按需重建第 3 组 GlyphCache 绑定组
    /// @param rhi RHI 设备
    /// @param layout GsLayout::GlyphCache 对应的绑定组布局
    void sync(RhiDevice& rhi, const RhiBindGroupLayoutPtr& layout);

    /// @brief 第 3 组 GlyphCache 绑定组（尚未上传任何字形时为空）
    const RhiBindGroup* bindGroup() const noexcept { return m_bindGroup.get(); }

    /// @brief 释放全部 GPU 资源（须在 RhiDevice 析构与 waitIdle() 之前调用）
    void release();

    /// @brief 当前已缓存的有效字形数量（测试与诊断用）
    std::uint32_t glyphCount() const;

private:
    struct CachedEntry
    {
        bool valid = false;
        std::uint32_t glyphId = 0;
        float minX = 0.0f;
        float minY = 0.0f;
        float maxX = 0.0f;
        float maxY = 0.0f;
    };

    struct PendingWrite
    {
        GsArena* arena = nullptr;
        GsRange range;
        std::vector<std::byte> bytes;
    };

    mutable std::shared_mutex m_mutex;
    std::unordered_map<GsGlyphKey, CachedEntry, GsGlyphKeyHash> m_entries;
    std::uint32_t m_glyphCount = 0;

    GsArena m_glyphTableArena;
    GsArena m_curveArena;
    GsArena m_bandArena;
    std::vector<PendingWrite> m_pendingWrites;

    RhiBindGroupPtr m_bindGroup;
    std::uint64_t m_boundTableGen = ~0ull;
    std::uint64_t m_boundCurveGen = ~0ull;
    std::uint64_t m_boundBandGen = ~0ull;
};

#endif // GSGLYPHCACHE_H
