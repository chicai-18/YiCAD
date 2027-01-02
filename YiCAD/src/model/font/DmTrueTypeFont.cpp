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

/// @file DmTrueTypeFont.cpp
/// @brief TrueType/OpenType 轮廓字体实现（栈局部轮廓构建器、自适应三次转二次贝塞尔、合成粗体）

#include "DmTrueTypeFont.h"

#include <algorithm>
#include <cmath>
#include <string>

#include <ft2build.h>
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H

#include <QByteArray>

namespace
{
/// @brief 三次转二次贝塞尔在归一化 em 空间内的最大偏差容差（1 / (18*sqrt(3))）
constexpr double kCubicToQuadTolEm = 5.0e-4;
constexpr double kCubicErrScale = 1.0 / (18.0 * 1.7320508075688772935);
constexpr int kMaxCubicSubdivDepth = 6;
constexpr double kCloseTolSq = 1.0e-16;

/// @brief 栈局部轮廓分解构建器（绝不挂在字体成员变量上，保证绝对可重入）
struct OutlineBuilder
{
    GiGlyphOutline* outline = nullptr;
    GiQuadContour current;
    GePoint3d curPt;
    double unitScale = 1.0;

    void finishCurrentContour()
    {
        if (current.curves.empty())
        {
            return;
        }
        const GePoint3d& firstPt = current.curves.front().p0;
        const GePoint3d& lastPt = current.curves.back().p2;
        if (lastPt.distance2dSqTo(firstPt) > kCloseTolSq)
        {
            const GePoint3d mid(0.5 * (lastPt.x + firstPt.x), 0.5 * (lastPt.y + firstPt.y), 0.0);
            current.curves.push_back(GiQuadBezier{lastPt, mid, firstPt});
        }
        else
        {
            // 精确首尾咬合，供 Slug 共享端点编码无缝衔接
            current.curves.back().p2 = firstPt;
        }
        outline->contours.push_back(std::move(current));
        current.curves.clear();
    }

    void addLineTo(const GePoint3d& p2)
    {
        if (curPt.distance2dSqTo(p2) <= kCloseTolSq)
        {
            return;
        }
        const GePoint3d mid(0.5 * (curPt.x + p2.x), 0.5 * (curPt.y + p2.y), 0.0);
        current.curves.push_back(GiQuadBezier{curPt, mid, p2});
        curPt = p2;
    }

    void addCubicRecursive(const GePoint3d& p0, const GePoint3d& p1,
                           const GePoint3d& p2, const GePoint3d& p3, int depth)
    {
        const double ex = p0.x - 3.0 * p1.x + 3.0 * p2.x - p3.x;
        const double ey = p0.y - 3.0 * p1.y + 3.0 * p2.y - p3.y;
        const double err = std::hypot(ex, ey) * kCubicErrScale;
        if (err <= kCubicToQuadTolEm || depth >= kMaxCubicSubdivDepth)
        {
            const GePoint3d q1(
                0.25 * (3.0 * (p1.x + p2.x) - (p0.x + p3.x)),
                0.25 * (3.0 * (p1.y + p2.y) - (p0.y + p3.y)),
                0.0);
            current.curves.push_back(GiQuadBezier{p0, q1, p3});
            return;
        }

        // De Casteljau 中点细分
        const GePoint3d p01 = p0.midPoint(p1);
        const GePoint3d p12 = p1.midPoint(p2);
        const GePoint3d p23 = p2.midPoint(p3);
        const GePoint3d p012 = p01.midPoint(p12);
        const GePoint3d p123 = p12.midPoint(p23);
        const GePoint3d mid = p012.midPoint(p123);

        addCubicRecursive(p0, p01, p012, mid, depth + 1);
        addCubicRecursive(mid, p123, p23, p3, depth + 1);
    }

    GePoint3d toEm(const FT_Vector* v) const noexcept
    {
        return GePoint3d(static_cast<double>(v->x) * unitScale,
                         static_cast<double>(v->y) * unitScale,
                         0.0);
    }
};

int outlineMoveTo(const FT_Vector* to, void* user)
{
    auto* b = static_cast<OutlineBuilder*>(user);
    b->finishCurrentContour();
    b->curPt = b->toEm(to);
    return 0;
}

int outlineLineTo(const FT_Vector* to, void* user)
{
    auto* b = static_cast<OutlineBuilder*>(user);
    b->addLineTo(b->toEm(to));
    return 0;
}

int outlineConicTo(const FT_Vector* control, const FT_Vector* to, void* user)
{
    auto* b = static_cast<OutlineBuilder*>(user);
    const GePoint3d p1 = b->toEm(control);
    const GePoint3d p2 = b->toEm(to);
    b->current.curves.push_back(GiQuadBezier{b->curPt, p1, p2});
    b->curPt = p2;
    return 0;
}

int outlineCubicTo(const FT_Vector* control1, const FT_Vector* control2, const FT_Vector* to, void* user)
{
    auto* b = static_cast<OutlineBuilder*>(user);
    const GePoint3d p1 = b->toEm(control1);
    const GePoint3d p2 = b->toEm(control2);
    const GePoint3d p3 = b->toEm(to);
    b->addCubicRecursive(b->curPt, p1, p2, p3, 0);
    b->curPt = p3;
    return 0;
}

std::FILE* openFontFile(const QString& filePath)
{
#if defined(_WIN32)
    const std::wstring widePath = filePath.toStdWString();
    std::FILE* fp = nullptr;
    if (_wfopen_s(&fp, widePath.c_str(), L"rb") != 0)
    {
        return nullptr;
    }
    return fp;
#else
    const QByteArray utf8 = filePath.toUtf8();
    return std::fopen(utf8.constData(), "rb");
#endif
}

unsigned long getFileSizeBytes(std::FILE* fp)
{
    if (!fp)
    {
        return 0;
    }
#if defined(_WIN32)
    if (_fseeki64(fp, 0, SEEK_END) != 0)
    {
        return 0;
    }
    const __int64 len = _ftelli64(fp);
    _fseeki64(fp, 0, SEEK_SET);
    return len > 0 ? static_cast<unsigned long>(len) : 0;
#else
    if (std::fseek(fp, 0, SEEK_END) != 0)
    {
        return 0;
    }
    const long len = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    return len > 0 ? static_cast<unsigned long>(len) : 0;
#endif
}
} // namespace

DmTrueTypeFont::DmTrueTypeFont(DmFontDescriptor descriptor,
                               FT_Library ftLibrary,
                               std::mutex* ftLibraryMutex)
    : m_cacheId(IDmFont::nextCacheId())
    , m_descriptor(std::move(descriptor))
    , m_ftLibrary(ftLibrary)
    , m_ftLibraryMutex(ftLibraryMutex)
{
    m_descriptor.kind = DmFontKind::TrueType;
}

DmTrueTypeFont::~DmTrueTypeFont()
{
    if (m_face)
    {
        if (m_ftLibraryMutex)
        {
            std::lock_guard<std::mutex> ftLock(*m_ftLibraryMutex);
            FT_Done_Face(m_face);
        }
        else
        {
            FT_Done_Face(m_face);
        }
        m_face = nullptr;
    }
    if (m_file)
    {
        std::fclose(m_file);
        m_file = nullptr;
    }
}

unsigned long DmTrueTypeFont::ftStreamRead(FT_Stream stream, unsigned long offset,
                                           unsigned char* buffer, unsigned long count)
{
    auto* self = static_cast<DmTrueTypeFont*>(stream->descriptor.pointer);
    if (!self || !self->m_file)
    {
        return count == 0 ? 1UL : 0UL;
    }
#if defined(_WIN32)
    if (_fseeki64(self->m_file, static_cast<__int64>(offset), SEEK_SET) != 0)
    {
        return count == 0 ? 1UL : 0UL;
    }
#else
    if (std::fseek(self->m_file, static_cast<long>(offset), SEEK_SET) != 0)
    {
        return count == 0 ? 1UL : 0UL;
    }
#endif
    if (count == 0)
    {
        return 0;
    }
    return static_cast<unsigned long>(std::fread(buffer, 1, count, self->m_file));
}

void DmTrueTypeFont::ftStreamClose(FT_Stream stream)
{
    auto* self = static_cast<DmTrueTypeFont*>(stream->descriptor.pointer);
    if (self && self->m_file)
    {
        std::fclose(self->m_file);
        self->m_file = nullptr;
    }
}

double DmTrueTypeFont::resolveCapHeightUnits() const
{
    // 1. 优先读取 OS/2 表 sCapHeight
    if (const auto* os2 = static_cast<const TT_OS2*>(FT_Get_Sfnt_Table(m_face, FT_SFNT_OS2)))
    {
        if (os2->version >= 2 && os2->sCapHeight > 0)
        {
            return static_cast<double>(os2->sCapHeight);
        }
    }

    // 2. 次选 'H' 或 'A' 轮廓原始边界高度
    const char32_t probeChars[2] = {U'H', U'A'};
    for (const char32_t ch : probeChars)
    {
        const FT_UInt idx = FT_Get_Char_Index(m_face, static_cast<FT_ULong>(ch));
        if (idx == 0)
        {
            continue;
        }
        if (FT_Load_Glyph(m_face, idx, FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP) == 0
            && m_face->glyph->format == FT_GLYPH_FORMAT_OUTLINE
            && m_face->glyph->outline.n_points > 0)
        {
            FT_BBox cbox{};
            FT_Outline_Get_CBox(&m_face->glyph->outline, &cbox);
            if (cbox.yMax > cbox.yMin)
            {
                return static_cast<double>(cbox.yMax - cbox.yMin);
            }
        }
    }

    // 3. 回退 ascender 或 units_per_EM
    if (m_face->ascender > 0)
    {
        return static_cast<double>(m_face->ascender);
    }
    return m_face->units_per_EM > 0 ? static_cast<double>(m_face->units_per_EM) : 1000.0;
}

bool DmTrueTypeFont::ensureLoadedLocked() const
{
    if (m_loaded.load(std::memory_order_acquire))
    {
        return m_face != nullptr;
    }
    if (m_loadFailed)
    {
        return false;
    }
    if (!m_ftLibrary || m_descriptor.filePath.isEmpty())
    {
        m_loadFailed = true;
        return false;
    }

    std::FILE* fp = openFontFile(m_descriptor.filePath);
    if (!fp)
    {
        m_loadFailed = true;
        return false;
    }
    const unsigned long fileSize = getFileSizeBytes(fp);
    if (fileSize == 0)
    {
        std::fclose(fp);
        m_loadFailed = true;
        return false;
    }

    m_file = fp;
    m_stream = FT_StreamRec{};
    m_stream.size = fileSize;
    m_stream.descriptor.pointer = const_cast<DmTrueTypeFont*>(this);
    m_stream.read = &DmTrueTypeFont::ftStreamRead;
    m_stream.close = &DmTrueTypeFont::ftStreamClose;

    FT_Open_Args args{};
    args.flags = FT_OPEN_STREAM;
    args.stream = &m_stream;

    FT_Error err = 0;
    if (m_ftLibraryMutex)
    {
        std::lock_guard<std::mutex> ftLock(*m_ftLibraryMutex);
        err = FT_Open_Face(m_ftLibrary, &args, m_descriptor.faceIndex, &m_face);
    }
    else
    {
        err = FT_Open_Face(m_ftLibrary, &args, m_descriptor.faceIndex, &m_face);
    }

    if (err != 0 || !m_face)
    {
        m_face = nullptr;
        if (m_file)
        {
            std::fclose(m_file);
            m_file = nullptr;
        }
        m_loadFailed = true;
        return false;
    }

    // 显式选择 Unicode charmap（若存在）
    FT_Select_Charmap(m_face, FT_ENCODING_UNICODE);

    const double uCap = resolveCapHeightUnits();
    m_unitScale = uCap > 0.0 ? (1.0 / uCap) : 1.0;

    m_metrics.capHeight = 1.0;
    m_metrics.ascender = m_face->ascender > 0 ? static_cast<double>(m_face->ascender) * m_unitScale : 1.0;
    m_metrics.descender = m_face->descender < 0 ? static_cast<double>(-m_face->descender) * m_unitScale : 0.25;
    m_metrics.lineHeight = (m_face->height > 0)
        ? static_cast<double>(m_face->height) * m_unitScale
        : (5.0 / 3.0);
    m_metrics.verticalSupported = FT_HAS_VERTICAL(m_face) != 0;

    // 探测真实空格前进宽
    const FT_UInt spaceIdx = FT_Get_Char_Index(m_face, static_cast<FT_ULong>(U' '));
    if (spaceIdx != 0 && FT_Load_Glyph(m_face, spaceIdx, FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP) == 0)
    {
        const double adv = static_cast<double>(m_face->glyph->metrics.horiAdvance) * m_unitScale;
        if (adv > 0.0)
        {
            m_metrics.defaultSpaceWidth = adv;
        }
    }

    m_loaded.store(true, std::memory_order_release);
    return true;
}

bool DmTrueTypeFont::ensureLoaded()
{
    if (m_loaded.load(std::memory_order_acquire))
    {
        return m_face != nullptr;
    }
    std::unique_lock<std::shared_mutex> writeLock(m_mutex);
    return ensureLoadedLocked();
}

std::unique_ptr<DmGlyph> DmTrueTypeFont::buildGlyphLocked(char32_t code) const
{
    if (!m_face)
    {
        return nullptr;
    }
    const FT_UInt glyphIndex = FT_Get_Char_Index(m_face, static_cast<FT_ULong>(code));
    if (glyphIndex == 0)
    {
        return nullptr;
    }
    if (FT_Load_Glyph(m_face, glyphIndex, FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP) != 0)
    {
        return nullptr;
    }

    FT_GlyphSlot slot = m_face->glyph;
    double extraAdvance = 0.0;

    if (m_descriptor.syntheticBold && slot->format == FT_GLYPH_FORMAT_OUTLINE && slot->outline.n_points > 0)
    {
        const FT_Pos strength = std::max<FT_Pos>(1, m_face->units_per_EM / 48);
        if (FT_Outline_Embolden(&slot->outline, strength) == 0)
        {
            extraAdvance = static_cast<double>(strength) * m_unitScale;
        }
    }

    auto glyph = std::make_unique<DmGlyph>();
    if (slot->format == FT_GLYPH_FORMAT_OUTLINE && slot->outline.n_points > 0)
    {
        OutlineBuilder builder;
        builder.outline = &glyph->outlineMut();
        builder.unitScale = m_unitScale;

        FT_Outline_Funcs funcs{};
        funcs.move_to = &outlineMoveTo;
        funcs.line_to = &outlineLineTo;
        funcs.conic_to = &outlineConicTo;
        funcs.cubic_to = &outlineCubicTo;
        funcs.shift = 0;
        funcs.delta = 0;

        if (FT_Outline_Decompose(&slot->outline, &funcs, &builder) == 0)
        {
            builder.finishCurrentContour();
        }
        else
        {
            glyph->outlineMut().contours.clear();
        }
    }

    glyph->finalize();
    const double rawAdvance = static_cast<double>(slot->metrics.horiAdvance) * m_unitScale + extraAdvance;
    glyph->metricsMut().advanceX = std::max(0.0, rawAdvance);
    if (glyph->isEmpty())
    {
        glyph->metricsMut().isWhitespace = true;
    }
    return glyph;
}

const DmGlyph* DmTrueTypeFont::findGlyph(char32_t code) const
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

    // 慢速路径：独占锁访问 FT_Face（FT_Face 本身非线程安全）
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

    std::unique_ptr<DmGlyph> built = buildGlyphLocked(code);
    if (!built)
    {
        m_missing.insert(code);
        return nullptr;
    }
    DmGlyph* raw = built.get();
    m_glyphs.emplace(code, std::move(built));
    return raw;
}

bool DmTrueTypeFont::hasGlyph(char32_t code) const
{
    return findGlyph(code) != nullptr;
}

const IGiDrawable* DmTrueTypeFont::glyph(char32_t code) const
{
    (void)code;
    return nullptr;
}

const GiGlyphOutline* DmTrueTypeFont::glyphOutline(char32_t code) const
{
    const DmGlyph* g = findGlyph(code);
    return (g && g->hasOutline()) ? &g->outline() : nullptr;
}

bool DmTrueTypeFont::glyphExtent(char32_t code, double& minX, double& maxX) const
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
