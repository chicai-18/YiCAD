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

/// @file GsGlyphCache.cpp
/// @brief GsGlyphCache 实现（共享端点压缩、解析紧致 bbox、双向 Band 降序索引）

#include "GsGlyphCache.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>

#include "GiGlyphOutline.h"
#include "GsTypes.h"
#include "IGiFont.h"

namespace
{

constexpr std::uint32_t kMinBands = 1u;
constexpr std::uint32_t kMaxBands = 16u;
constexpr float kFlatTol = 1.0e-7f;
constexpr float kMinSpanTol = 1.0e-6f;
constexpr float kMinBandEps = 1.0e-5f;
constexpr float kBandEpsFactor = 1.0e-4f;

float bitsToFloat(std::uint32_t bits) noexcept
{
    return std::bit_cast<float>(bits);
}

template <typename T>
std::vector<std::byte> toBytes(const std::vector<T>& data)
{
    std::vector<std::byte> out(data.size() * sizeof(T));
    if (!data.empty())
    {
        std::memcpy(out.data(), data.data(), out.size());
    }
    return out;
}

/// @brief 压缩后的单段曲线元数据（用于构建双向 Band）
struct PackedCurveMeta
{
    std::uint32_t localCurveIndex = 0;  ///< 在本字形 curve 数据中的 vec4 下标
    float p0x = 0.0f;
    float p0y = 0.0f;
    float p1x = 0.0f;
    float p1y = 0.0f;
    float p2x = 0.0f;
    float p2y = 0.0f;
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
};

/// @brief 在锁外构建完成的字形 CPU 打包数据
struct BuiltGlyph
{
    bool valid = false;
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
    std::uint32_t bandCountX = 1u;
    std::uint32_t bandCountY = 1u;
    std::vector<GsTexel> curves;             ///< 共享端点压缩后的 vec4 序列
    std::vector<std::uint32_t> bands;        ///< 前 2*(by+bx) 为头 {listOffset, count}，随后为索引列表
    std::vector<std::uint32_t> curveRefPos;  ///< bands 中需要加上 curveRange.offset 的元素下标
    std::uint32_t headerCount = 0;           ///< Band 头个数 (by + bx)
};

void expandBounds(float x, float y, float& minX, float& minY, float& maxX, float& maxY) noexcept
{
    minX = std::min(minX, x);
    minY = std::min(minY, y);
    maxX = std::max(maxX, x);
    maxY = std::max(maxY, y);
}

void expandQuadBounds(float p0x, float p0y, float p1x, float p1y, float p2x, float p2y,
                      float& minX, float& minY, float& maxX, float& maxY) noexcept
{
    expandBounds(p0x, p0y, minX, minY, maxX, maxY);
    expandBounds(p2x, p2y, minX, minY, maxX, maxY);

    const float dx = p0x - 2.0f * p1x + p2x;
    if (std::fabs(dx) > 1.0e-12f)
    {
        const float tx = (p0x - p1x) / dx;
        if (tx > 0.0f && tx < 1.0f)
        {
            const float u = 1.0f - tx;
            const float x = u * u * p0x + 2.0f * u * tx * p1x + tx * tx * p2x;
            const float y = u * u * p0y + 2.0f * u * tx * p1y + tx * tx * p2y;
            expandBounds(x, y, minX, minY, maxX, maxY);
        }
    }

    const float dy = p0y - 2.0f * p1y + p2y;
    if (std::fabs(dy) > 1.0e-12f)
    {
        const float ty = (p0y - p1y) / dy;
        if (ty > 0.0f && ty < 1.0f)
        {
            const float u = 1.0f - ty;
            const float x = u * u * p0x + 2.0f * u * ty * p1x + ty * ty * p2x;
            const float y = u * u * p0y + 2.0f * u * ty * p1y + ty * ty * p2y;
            expandBounds(x, y, minX, minY, maxX, maxY);
        }
    }
}

BuiltGlyph buildGlyphData(const GiGlyphOutline& outline)
{
    BuiltGlyph built;
    std::vector<PackedCurveMeta> metas;

    float minX = std::numeric_limits<float>::max();
    float minY = std::numeric_limits<float>::max();
    float maxX = -std::numeric_limits<float>::max();
    float maxY = -std::numeric_limits<float>::max();

    bool chainOpen = false;
    float prevP2x = 0.0f;
    float prevP2y = 0.0f;

    for (const GiQuadContour& contour : outline.contours)
    {
        for (const GiQuadBezier& c : contour.curves)
        {
            const float p0x = static_cast<float>(c.p0.x);
            const float p0y = static_cast<float>(c.p0.y);
            const float p1x = static_cast<float>(c.p1.x);
            const float p1y = static_cast<float>(c.p1.y);
            const float p2x = static_cast<float>(c.p2.x);
            const float p2y = static_cast<float>(c.p2.y);

            if (!std::isfinite(p0x) || !std::isfinite(p0y) || !std::isfinite(p1x) || !std::isfinite(p1y)
                || !std::isfinite(p2x) || !std::isfinite(p2y))
            {
                continue;
            }

            if (chainOpen && (p0x != prevP2x || p0y != prevP2y))
            {
                built.curves.push_back(GsTexel{prevP2x, prevP2y, 0.0f, 0.0f});
                chainOpen = false;
            }

            const std::uint32_t localIdx = static_cast<std::uint32_t>(built.curves.size());
            built.curves.push_back(GsTexel{p0x, p0y, p1x, p1y});
            chainOpen = true;
            prevP2x = p2x;
            prevP2y = p2y;

            PackedCurveMeta meta;
            meta.localCurveIndex = localIdx;
            meta.p0x = p0x;
            meta.p0y = p0y;
            meta.p1x = p1x;
            meta.p1y = p1y;
            meta.p2x = p2x;
            meta.p2y = p2y;
            meta.minX = std::min({p0x, p1x, p2x});
            meta.minY = std::min({p0y, p1y, p2y});
            meta.maxX = std::max({p0x, p1x, p2x});
            meta.maxY = std::max({p0y, p1y, p2y});
            metas.push_back(meta);

            expandQuadBounds(p0x, p0y, p1x, p1y, p2x, p2y, minX, minY, maxX, maxY);
        }

        if (chainOpen)
        {
            built.curves.push_back(GsTexel{prevP2x, prevP2y, 0.0f, 0.0f});
            chainOpen = false;
        }
    }

    if (chainOpen)
    {
        built.curves.push_back(GsTexel{prevP2x, prevP2y, 0.0f, 0.0f});
    }

    if (metas.empty() || !(maxX >= minX) || !(maxY >= minY))
    {
        return built;
    }

    built.valid = true;
    built.minX = minX;
    built.minY = minY;
    built.maxX = maxX;
    built.maxY = maxY;

    const std::uint32_t curveCount = static_cast<std::uint32_t>(metas.size());
    const std::uint32_t adaptive = std::clamp(
        static_cast<std::uint32_t>(std::floor(std::sqrt(static_cast<double>(curveCount)))),
        kMinBands, kMaxBands);

    const float spanX = maxX - minX;
    const float spanY = maxY - minY;
    const std::uint32_t bx = spanX < kMinSpanTol ? 1u : adaptive;
    const std::uint32_t by = spanY < kMinSpanTol ? 1u : adaptive;
    built.bandCountX = bx;
    built.bandCountY = by;
    built.headerCount = by + bx;

    std::vector<std::vector<std::uint32_t>> hBands(by);
    std::vector<std::vector<std::uint32_t>> vBands(bx);

    const float epsY = std::max(kMinBandEps, kBandEpsFactor * spanY);
    const float epsX = std::max(kMinBandEps, kBandEpsFactor * spanX);
    const float invSpanY = spanY > kMinSpanTol ? (static_cast<float>(by) / spanY) : 0.0f;
    const float invSpanX = spanX > kMinSpanTol ? (static_cast<float>(bx) / spanX) : 0.0f;

    for (std::uint32_t i = 0; i < curveCount; ++i)
    {
        const PackedCurveMeta& m = metas[i];

        // 水平 Band（沿 Y 划分）：跳过纯水平退化段
        if (std::fabs(m.p0y - m.p1y) >= kFlatTol || std::fabs(m.p1y - m.p2y) >= kFlatTol)
        {
            const int b0 = by == 1u ? 0 : std::clamp(static_cast<int>(std::floor((m.minY - epsY - minY) * invSpanY)),
                                                     0, static_cast<int>(by) - 1);
            const int b1 = by == 1u ? 0 : std::clamp(static_cast<int>(std::floor((m.maxY + epsY - minY) * invSpanY)),
                                                     0, static_cast<int>(by) - 1);
            for (int b = b0; b <= b1; ++b)
            {
                hBands[static_cast<std::size_t>(b)].push_back(i);
            }
        }

        // 垂直 Band（沿 X 划分）：跳过纯垂直退化段
        if (std::fabs(m.p0x - m.p1x) >= kFlatTol || std::fabs(m.p1x - m.p2x) >= kFlatTol)
        {
            const int b0 = bx == 1u ? 0 : std::clamp(static_cast<int>(std::floor((m.minX - epsX - minX) * invSpanX)),
                                                     0, static_cast<int>(bx) - 1);
            const int b1 = bx == 1u ? 0 : std::clamp(static_cast<int>(std::floor((m.maxX + epsX - minX) * invSpanX)),
                                                     0, static_cast<int>(bx) - 1);
            for (int b = b0; b <= b1; ++b)
            {
                vBands[static_cast<std::size_t>(b)].push_back(i);
            }
        }
    }

    // 水平 Band 按 maxX 降序（供 +x 射线早停）
    for (auto& list : hBands)
    {
        std::sort(list.begin(), list.end(), [&metas](std::uint32_t a, std::uint32_t b) {
            return metas[a].maxX > metas[b].maxX;
        });
    }
    // 垂直 Band 按 maxY 降序（供 +y 射线早停）
    for (auto& list : vBands)
    {
        std::sort(list.begin(), list.end(), [&metas](std::uint32_t a, std::uint32_t b) {
            return metas[a].maxY > metas[b].maxY;
        });
    }

    std::size_t totalIndices = 0;
    for (const auto& list : hBands)
    {
        totalIndices += list.size();
    }
    for (const auto& list : vBands)
    {
        totalIndices += list.size();
    }

    built.bands.resize(static_cast<std::size_t>(built.headerCount) * 2u + totalIndices, 0u);
    built.curveRefPos.reserve(totalIndices);

    std::uint32_t cursor = built.headerCount * 2u;
    std::uint32_t headerIdx = 0u;
    auto emitBand = [&](const std::vector<std::uint32_t>& list) {
        built.bands[headerIdx * 2u] = cursor;
        built.bands[headerIdx * 2u + 1u] = static_cast<std::uint32_t>(list.size());
        ++headerIdx;
        for (const std::uint32_t metaIdx : list)
        {
            built.bands[cursor] = metas[metaIdx].localCurveIndex;
            built.curveRefPos.push_back(cursor);
            ++cursor;
        }
    };

    for (const auto& list : hBands)
    {
        emitBand(list);
    }
    for (const auto& list : vBands)
    {
        emitBand(list);
    }

    return built;
}

}  // namespace

GsGlyphCache::GsGlyphCache()
    : m_glyphTableArena("gs glyph table", 2u * sizeof(GsTexel), RhiBufferUsage::Texel, RhiFormat::RGBA32Float)
    , m_curveArena("gs glyph curves", sizeof(GsTexel), RhiBufferUsage::Storage, RhiFormat::Undefined)
    , m_bandArena("gs glyph bands", sizeof(std::uint32_t), RhiBufferUsage::Storage, RhiFormat::Undefined)
{
}

GsGlyphCache::~GsGlyphCache()
{
    release();
}

void GsGlyphCache::release()
{
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_bindGroup.reset();
    m_pendingWrites.clear();
    m_entries.clear();
    m_glyphCount = 0;
    m_boundTableGen = ~0ull;
    m_boundCurveGen = ~0ull;
    m_boundBandGen = ~0ull;
    m_glyphTableArena = GsArena("gs glyph table", 2u * sizeof(GsTexel), RhiBufferUsage::Texel, RhiFormat::RGBA32Float);
    m_curveArena = GsArena("gs glyph curves", sizeof(GsTexel), RhiBufferUsage::Storage, RhiFormat::Undefined);
    m_bandArena = GsArena("gs glyph bands", sizeof(std::uint32_t), RhiBufferUsage::Storage, RhiFormat::Undefined);
}

std::uint32_t GsGlyphCache::glyphCount() const
{
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    return m_glyphCount;
}

bool GsGlyphCache::acquire(const IGiFont& font, char32_t code, std::uint32_t& outGlyphId,
                           double& outMinX, double& outMaxX)
{
    const GsGlyphKey key{font.fontCacheId(), code};
    {
        std::shared_lock<std::shared_mutex> readLock(m_mutex);
        auto it = m_entries.find(key);
        if (it != m_entries.end())
        {
            if (!it->second.valid)
            {
                return false;
            }
            outGlyphId = it->second.glyphId;
            outMinX = static_cast<double>(it->second.minX);
            outMaxX = static_cast<double>(it->second.maxX);
            return true;
        }
    }

    // 锁外提取轮廓并完成 CPU 端压缩与双向 Band 构建
    const GiGlyphOutline* outline = font.glyphOutline(code);
    BuiltGlyph built;
    if (outline && !outline->empty())
    {
        built = buildGlyphData(*outline);
    }

    std::unique_lock<std::shared_mutex> writeLock(m_mutex);
    auto existing = m_entries.find(key);
    if (existing != m_entries.end())
    {
        if (!existing->second.valid)
        {
            return false;
        }
        outGlyphId = existing->second.glyphId;
        outMinX = static_cast<double>(existing->second.minX);
        outMaxX = static_cast<double>(existing->second.maxX);
        return true;
    }

    if (!built.valid)
    {
        m_entries.emplace(key, CachedEntry{});
        return false;
    }

    const GsRange curveRange = m_curveArena.allocate(static_cast<std::uint32_t>(built.curves.size()));
    const GsRange bandRange = m_bandArena.allocate(static_cast<std::uint32_t>(built.bands.size()));
    const GsRange tableRange = m_glyphTableArena.allocate(1u);

    // 将相对索引转换为各自 Arena 中的绝对下标，片元着色器直接寻址
    for (std::uint32_t h = 0u; h < built.headerCount; ++h)
    {
        built.bands[h * 2u] += bandRange.offset;
    }
    for (const std::uint32_t pos : built.curveRefPos)
    {
        built.bands[pos] += curveRange.offset;
    }

    const std::uint32_t packedBands = built.bandCountX | (built.bandCountY << 16u);
    const std::vector<GsTexel> tableTexels = {
        GsTexel{built.minX, built.minY, built.maxX, built.maxY},
        GsTexel{bitsToFloat(bandRange.offset), bitsToFloat(packedBands), 0.0f, 0.0f},
    };

    m_pendingWrites.push_back({&m_curveArena, curveRange, toBytes(built.curves)});
    m_pendingWrites.push_back({&m_bandArena, bandRange, toBytes(built.bands)});
    m_pendingWrites.push_back({&m_glyphTableArena, tableRange, toBytes(tableTexels)});

    CachedEntry entry;
    entry.valid = true;
    entry.glyphId = tableRange.offset;
    entry.minX = built.minX;
    entry.minY = built.minY;
    entry.maxX = built.maxX;
    entry.maxY = built.maxY;
    m_entries.emplace(key, entry);
    ++m_glyphCount;

    outGlyphId = entry.glyphId;
    outMinX = static_cast<double>(entry.minX);
    outMaxX = static_cast<double>(entry.maxX);
    return true;
}

void GsGlyphCache::sync(RhiDevice& rhi, const RhiBindGroupLayoutPtr& layout)
{
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    if (m_glyphCount == 0 || !layout)
    {
        return;
    }
    if (m_pendingWrites.empty() && m_bindGroup != nullptr)
    {
        return;
    }

    const bool needCopy = m_glyphTableArena.needsCopy() || m_curveArena.needsCopy() || m_bandArena.needsCopy();
    RhiCommandList* copies = needCopy ? &rhi.beginOffscreenFrame() : nullptr;
    m_glyphTableArena.sync(rhi, copies);
    m_curveArena.sync(rhi, copies);
    m_bandArena.sync(rhi, copies);
    if (copies)
    {
        rhi.endFrame();
    }

    for (PendingWrite& w : m_pendingWrites)
    {
        w.arena->write(rhi, w.range, w.bytes);
    }
    m_pendingWrites.clear();

    if (!m_glyphTableArena.buffer() || !m_curveArena.buffer() || !m_bandArena.buffer())
    {
        return;
    }

    const bool genChanged = m_glyphTableArena.generation() != m_boundTableGen
                         || m_curveArena.generation() != m_boundCurveGen
                         || m_bandArena.generation() != m_boundBandGen;
    if (!m_bindGroup || genChanged)
    {
        RhiBindGroupEntry tableEntry;
        tableEntry.binding = 0;
        tableEntry.buffer = m_glyphTableArena.buffer();
        tableEntry.texelFormat = RhiFormat::RGBA32Float;

        RhiBindGroupEntry curveEntry;
        curveEntry.binding = 1;
        curveEntry.buffer = m_curveArena.buffer();

        RhiBindGroupEntry bandEntry;
        bandEntry.binding = 2;
        bandEntry.buffer = m_bandArena.buffer();

        RhiBindGroupDesc desc;
        desc.layout = layout;
        desc.entries = {tableEntry, curveEntry, bandEntry};
        desc.debugName = "gs glyph cache";
        m_bindGroup = rhi.createBindGroup(desc);
        if (m_bindGroup)
        {
            m_boundTableGen = m_glyphTableArena.generation();
            m_boundCurveGen = m_curveArena.generation();
            m_boundBandGen = m_bandArena.generation();
        }
    }
}
