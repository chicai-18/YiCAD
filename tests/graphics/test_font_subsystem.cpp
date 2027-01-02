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

/// @file test_font_subsystem.cpp
/// @brief 新字体子系统（S1）单元测试：SHX 字节码 VM、TrueType/TTC 轮廓、Non-Zero 绕数、极端仿射包围盒/求距/炸开、并发 DmFontManager

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include <QByteArray>
#include <QFileInfo>
#include <QString>

#include "DmArc.h"
#include "DmCircle.h"
#include "DmEllipse.h"
#include "DmEntity.h"
#include "DmFontManager.h"
#include "DmGlyph.h"
#include "DmPolyline.h"
#include "DmShxFont.h"
#include "DmShxParser.h"
#include "DmSolid.h"
#include "DmTrueTypeFont.h"
#include "GiTransform.h"
#include "IGiDrawable.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"

namespace
{
constexpr double kPi = 3.1415926535897932384626433832795;

void appendU16LE(std::vector<std::uint8_t>& buf, std::uint16_t v)
{
    buf.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
}

void appendU32LE(std::vector<std::uint8_t>& buf, std::uint32_t v)
{
    buf.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 24u) & 0xFFu));
}

void appendStr(std::vector<std::uint8_t>& buf, const char* s)
{
    while (*s)
    {
        buf.push_back(static_cast<std::uint8_t>(*s++));
    }
}

/// @brief 构造最小 ASCII SHX 内存字节流
std::vector<std::uint8_t> buildAsciiShx(
    std::uint16_t minCode,
    const std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>>& entries)
{
    std::vector<std::uint8_t> out;
    appendStr(out, "AutoCAD-86 shapes 1.1\r\n");
    out.push_back(0x1Au);
    appendU16LE(out, minCode);
    std::uint16_t maxCode = minCode;
    for (const auto& [code, data] : entries)
    {
        (void)data;
        if (code > maxCode)
        {
            maxCode = code;
        }
    }
    appendU16LE(out, maxCode);
    appendU16LE(out, static_cast<std::uint16_t>(entries.size()));
    for (const auto& [code, data] : entries)
    {
        appendU16LE(out, code);
        appendU16LE(out, static_cast<std::uint16_t>(data.size()));
    }
    for (const auto& [code, data] : entries)
    {
        (void)code;
        out.insert(out.end(), data.begin(), data.end());
    }
    return out;
}

/// @brief 构造最小 Unifont SHX 内存字节流
std::vector<std::uint8_t> buildUnifontShx(
    const std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>>& entries)
{
    std::vector<std::uint8_t> out;
    appendStr(out, "AutoCAD-86 unifont 1.0\r\n");
    out.push_back(0x1Au);
    appendU16LE(out, static_cast<std::uint16_t>(entries.size()));
    for (const auto& [code, data] : entries)
    {
        appendU16LE(out, code);
        appendU16LE(out, static_cast<std::uint16_t>(data.size()));
        out.insert(out.end(), data.begin(), data.end());
    }
    return out;
}

/// @brief 构造最小 BigFont SHX 内存字节流（支持插入尾随空哈希槽）
std::vector<std::uint8_t> buildBigFontShx(
    const std::vector<std::pair<std::uint16_t, std::uint16_t>>& ranges,
    const std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>>& entries,
    bool appendEmptyZeroSlot = false)
{
    std::vector<std::uint8_t> out;
    appendStr(out, "AutoCAD-86 bigfont 1.0\r\n");
    out.push_back(0x1Au);
    appendU16LE(out, 8u);
    const std::uint16_t tableSlots = static_cast<std::uint16_t>(entries.size() + (appendEmptyZeroSlot ? 1u : 0u));
    appendU16LE(out, tableSlots);
    appendU16LE(out, static_cast<std::uint16_t>(ranges.size()));
    for (const auto& [lo, hi] : ranges)
    {
        appendU16LE(out, lo);
        appendU16LE(out, hi);
    }

    const std::size_t tableOffset = out.size();
    out.resize(tableOffset + static_cast<std::size_t>(tableSlots) * 8u, 0u);

    std::size_t slot = 0;
    for (const auto& [code, data] : entries)
    {
        const auto addr = static_cast<std::uint32_t>(out.size());
        out.insert(out.end(), data.begin(), data.end());
        const std::size_t rec = tableOffset + slot * 8u;
        out[rec + 0] = static_cast<std::uint8_t>(code & 0xFFu);
        out[rec + 1] = static_cast<std::uint8_t>((code >> 8u) & 0xFFu);
        out[rec + 2] = static_cast<std::uint8_t>(data.size() & 0xFFu);
        out[rec + 3] = static_cast<std::uint8_t>((data.size() >> 8u) & 0xFFu);
        out[rec + 4] = static_cast<std::uint8_t>(addr & 0xFFu);
        out[rec + 5] = static_cast<std::uint8_t>((addr >> 8u) & 0xFFu);
        out[rec + 6] = static_cast<std::uint8_t>((addr >> 16u) & 0xFFu);
        out[rec + 7] = static_cast<std::uint8_t>((addr >> 24u) & 0xFFu);
        ++slot;
    }
    // 尾随空槽 (code=0, len=0, addr=0) 已由 resize 填充为全 0
    return out;
}

/// @brief 极简 GI 收集器，用于校验 DmGlyph::asDrawable()
class StrokeGiCollector final : public IGiWorldDraw, public IGiGeometry, public IGiSubEntityTraits
{
public:
    int polylines = 0;
    int arcs = 0;
    int circles = 0;

    IGiGeometry& geometry() override { return *this; }
    IGiSubEntityTraits& traits() override { return *this; }
    GiRegenType regenType() const override { return GiRegenType::Display; }
    double deviation() const override { return 1.0e-3; }
    bool isDragging() const override { return false; }

    void setColor(const DmColor&) override {}
    void setLayer(DmTypedId<DmLayer>) override {}
    void setLineType(DmTypedId<DmLineType>) override {}
    void setLineTypeScale(double) override {}
    void setLinePattern(const GiLinePattern&) override {}
    void setFill(const GiHatchPattern*) override {}
    void setLineWeight(DM::LineWidth) override {}
    void setTransparency(std::uint8_t) override {}
    void setSelectionMarker(std::int32_t) override {}
    void setScreenSpace(const GePoint3d*) override {}

    void polyline(std::span<const GePoint3d>, std::span<const double>, std::span<const GiSegmentWidth>,
                  GiPolylineFlags) override
    {
        ++polylines;
    }
    void circle(const GePoint3d&, double) override { ++circles; }
    void arc(const GePoint3d&, double, double, double) override { ++arcs; }
    void ellipseArc(const GePoint3d&, const GeVector3d&, double, double, double) override {}
    void nurbs(const GiNurbs&) override {}
    void fill(std::span<const GiLoop>, GiFillRule) override {}
    void triangles(std::span<const GePoint3d>, std::span<const std::uint32_t>) override {}
    void glyphRun(const GiGlyphRun&) override {}
    void image(const GiImage&) override {}
    void point(const GePoint3d&) override {}
    void ray(const GePoint3d&, const GeVector3d&) override {}
    void xline(const GePoint3d&, const GeVector3d&) override {}
    void draw(const IGiDrawable& drawable) override { drawable.worldDraw(*this); }
    void drawShared(const IGiDrawable&, const GiTransform&, const GiByBlockTraits&) override {}
    void pushTransform(const GiTransform&) override {}
    void popTransform() override {}
};

/// @brief 构造闭合二次贝塞尔矩形轮廓（直边用中点退化二次贝塞尔表达）
GiQuadContour makeRectContour(double x0, double y0, double x1, double y1, bool ccw)
{
    auto seg = [](double ax, double ay, double bx, double by) -> GiQuadBezier {
        const GePoint3d a(ax, ay, 0.0);
        const GePoint3d b(bx, by, 0.0);
        return GiQuadBezier{a, a.midPoint(b), b};
    };
    GiQuadContour c;
    if (ccw)
    {
        c.curves.push_back(seg(x0, y0, x1, y0));
        c.curves.push_back(seg(x1, y0, x1, y1));
        c.curves.push_back(seg(x1, y1, x0, y1));
        c.curves.push_back(seg(x0, y1, x0, y0));
    }
    else
    {
        c.curves.push_back(seg(x0, y0, x0, y1));
        c.curves.push_back(seg(x0, y1, x1, y1));
        c.curves.push_back(seg(x1, y1, x1, y0));
        c.curves.push_back(seg(x1, y0, x0, y0));
    }
    return c;
}

/// @brief 寻找系统字体文件路径
QString findSystemFontFile(const QString& fileName)
{
    const QString winFonts = QStringLiteral("C:/Windows/Fonts/") + fileName;
    if (QFileInfo::exists(winFonts))
    {
        return winFonts;
    }
    return QString();
}
} // namespace

TEST(FontSubsystemTest, ShxAscii_AllOpcodesAndMetrics)
{
    // code 0: above=10, below=2, modes=2(支持竖排), 0
    std::vector<std::uint8_t> code0 = {'T', 'E', 'S', 'T', 0, 10, 2, 2, 0};

    // 子形 1: 上升 4 单位的竖线 + 递归调用保护测（不自递归）
    std::vector<std::uint8_t> sub1 = {'S', 0, 1, 8, 0, 4, 0};

    // 主字形 'A' (0x41): 覆盖 _1/_2/_3/_4/_5/_6/_7/_8/_9/_10(圆+弧)/_11/_12/_13/_14 与普通向量
    std::vector<std::uint8_t> glyphA = {
        'A', 0,
        5,                          // _5PushPosition (0, 0)
        1,                          // _1EnableDraw
        8, 2, 0,                    // _8Offset (2, 0)
        4, 2,                       // _4MultiplyLength *2
        8, 0, 5,                    // _8Offset (0, 10)
        3, 2,                       // _3DivideLength /2
        6,                          // _6PopPosition 回到 (0, 0)
        7, 1,                       // _7InsertSubShape 1 -> (0, 4)
        2,                          // _2DisableDraw
        8, 4, 0,                    // 抬笔移到 (4, 4)
        1,                          // 落笔
        9, 2, 0, 0, 2, 0, 0,        // _9Offsets 连续折线
        10, 2, 0x00,                // _10Arc 整圆 r=2
        10, 2, 0x02,                // _10Arc CCW 90 度弧
        11, 0, 11, 0, 3, 0x44,      // _11ArcComplex 分数弧
        12, 4, 0, 64,               // _12ArcBulge 单段凸度弧
        13, 2, 2, 32, 0, 0,         // _13ArcsBulge 连续凸度弧
        14, 8, 50, 50,              // _14OnlyForVertical（横排跳过）
        0x20,                       // 普通向量 len=2 dir=0 (+2, 0)
        0
    };

    // 自递归子形 2：调用自身，测试递归深度上限保护不崩溃
    std::vector<std::uint8_t> subSelf = {'R', 0, 7, 2, 0};

    const auto bytes = buildAsciiShx(0, {
        {0, code0},
        {1, sub1},
        {2, subSelf},
        {0x41, glyphA}
    });

    const QByteArray raw(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
    std::unique_ptr<DmShxFont> font = DmShxFont::createFromMemory(QStringLiteral("test_ascii.shx"), raw);
    ASSERT_NE(font, nullptr);
    EXPECT_EQ(font->kind(), DmFontKind::ShxAscii);
    EXPECT_EQ(font->fontKind(), GiFontKind::Stroke);
    EXPECT_TRUE(font->metrics().verticalSupported);
    EXPECT_DOUBLE_EQ(font->metrics().capHeight, 1.0);
    EXPECT_NEAR(font->metrics().descender, 0.2, 1.0e-12);

    const DmGlyph* gA = font->findGlyph(U'A');
    ASSERT_NE(gA, nullptr);
    EXPECT_TRUE(gA->hasStrokes());
    EXPECT_FALSE(gA->polylines().empty());
    EXPECT_EQ(gA->circles().size(), 1u);
    EXPECT_GE(gA->arcs().size(), 4u);
    // 横排下 _14OnlyForVertical 8,50,50 必须被跳过，不会把高度撑到 5+
    EXPECT_LT(gA->bounds().maxPoint().y, 3.0);
    EXPECT_GT(gA->metrics().advanceX, 0.0);

    // 验证 asDrawable() 零分配 GI 回调
    const IGiDrawable* drawable = font->glyph(U'A');
    ASSERT_NE(drawable, nullptr);
    StrokeGiCollector gi;
    drawable->worldDraw(gi);
    EXPECT_GT(gi.polylines, 0);
    EXPECT_EQ(gi.circles, 1);
    EXPECT_GE(gi.arcs, 4);

    // 验证竖排模式确实会执行 _14OnlyForVertical
    DmShxParser parser;
    ASSERT_TRUE(parser.parseBytes(raw));
    auto vertGlyph = parser.buildGlyph(U'A', true);
    ASSERT_NE(vertGlyph, nullptr);
    EXPECT_GT(vertGlyph->bounds().maxPoint().y, 4.0);

    // 递归自调用子形必须在深度上限内安全返回
    EXPECT_NO_THROW(font->findGlyph(2));
}

TEST(FontSubsystemTest, ShxUnifont_UnicodeAndTwoByteSubshape)
{
    std::vector<std::uint8_t> code0 = {'U', 'N', 'I', 0, 10, 2, 0, 0, 0, 0};
    // 2 字节大端副形 0x20AC：画一条长度 10 的横线
    std::vector<std::uint8_t> subEuro = {'E', 0, 1, 8, 10, 0, 0};
    // Unicode U+4E2D ('中') 直接查表，调用 2 字节副形 0x20AC
    std::vector<std::uint8_t> glyphZhong = {'Z', 0, 7, 0x20, 0xAC, 0};
    // U+0080 也引用 0x20AC
    std::vector<std::uint8_t> glyph80 = {0, 7, 0x20, 0xAC, 0};

    const auto bytes = buildUnifontShx({
        {0, code0},
        {0x0080, glyph80},
        {0x20AC, subEuro},
        {0x4E2D, glyphZhong}
    });
    const QByteArray raw(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));

    std::unique_ptr<DmShxFont> font = DmShxFont::createFromMemory(QStringLiteral("test_uni.shx"), raw);
    ASSERT_NE(font, nullptr);
    EXPECT_EQ(font->kind(), DmFontKind::ShxUnifont);

    const DmGlyph* gZhong = font->findGlyph(U'\u4E2D');
    ASSERT_NE(gZhong, nullptr);
    ASSERT_TRUE(gZhong->hasStrokes());
    EXPECT_NEAR(gZhong->metrics().advanceX, 1.0, 1.0e-9);
    EXPECT_NEAR(gZhong->bounds().maxPoint().x, 1.0, 1.0e-9);

    const DmGlyph* g80 = font->findGlyph(0x0080);
    ASSERT_NE(g80, nullptr);
    EXPECT_NEAR(g80->metrics().advanceX, 1.0, 1.0e-9);
}

TEST(FontSubsystemTest, ShxBigFont_RangesEmptySlotAndGbkMapping)
{
    std::vector<std::uint8_t> code0 = {'G', 'B', 'K', 0, 10, 0, 2, 0};
    std::vector<std::uint8_t> sub8E = {'I', 0, 1, 0};
    // GBK '中' = 0xD6D0：调用子形 0x8E 后画 10x10 框并推进 10
    std::vector<std::uint8_t> glyphD6D0 = {
        0xD6, 0xD0, 0,
        7, 0x8E,
        8, 10, 0,
        8, 0, 10,
        8, static_cast<std::uint8_t>(-10), 0,
        8, 0, static_cast<std::uint8_t>(-10),
        2, 8, 10, 0,
        0
    };

    // 追加尾随空哈希槽 (code=0, len=0, addr=0)，回归验证不覆盖有效 code 0
    const auto bytes = buildBigFontShx(
        {{0xA1u, 0xFEu}},
        {{0u, code0}, {0x008Eu, sub8E}, {0xD6D0u, glyphD6D0}},
        true);
    const QByteArray raw(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));

    std::unique_ptr<DmShxFont> font = DmShxFont::createFromMemory(QStringLiteral("test_big.shx"), raw);
    ASSERT_NE(font, nullptr);
    EXPECT_EQ(font->kind(), DmFontKind::ShxBigFont);

#if defined(_WIN32)
    const DmGlyph* gZhong = font->findGlyph(U'\u4E2D');
    ASSERT_NE(gZhong, nullptr);
    EXPECT_TRUE(gZhong->hasStrokes());
    EXPECT_NEAR(gZhong->metrics().advanceX, 1.0, 1.0e-9);
    EXPECT_NEAR(gZhong->bounds().maxPoint().y, 1.0, 1.0e-9);
#endif
}

TEST(FontSubsystemTest, ShxShapeFile_RejectedAsInvalid)
{
    std::vector<std::uint8_t> code1 = {'S', 0, 1, 8, 1, 0, 0};
    const auto bytes = buildAsciiShx(1, {{1, code1}});
    const QByteArray raw(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));

    EXPECT_EQ(DmShxParser::probeShxHeader(raw), DmFontKind::Invalid);
    EXPECT_EQ(DmShxFont::createFromMemory(QStringLiteral("shape.shx"), raw), nullptr);
}

TEST(FontSubsystemTest, TrueType_LazyLoadCapHeightAndAdvance)
{
    const QString arialPath = findSystemFontFile(QStringLiteral("arial.ttf"));
    if (arialPath.isEmpty())
    {
        GTEST_SKIP() << "系统缺少 arial.ttf";
    }

    FT_Library lib = nullptr;
    ASSERT_EQ(FT_Init_FreeType(&lib), 0);

    DmFontDescriptor desc;
    desc.filePath = arialPath;
    desc.fileName = QStringLiteral("arial.ttf");
    desc.familyName = QStringLiteral("Arial");
    desc.localizedFamilyName = QStringLiteral("Arial");
    desc.styleName = QStringLiteral("Regular");
    desc.kind = DmFontKind::TrueType;
    desc.valid = true;

    {
        DmTrueTypeFont font(desc, lib, nullptr);
        EXPECT_FALSE(font.isLoaded());
        EXPECT_EQ(font.fontKind(), GiFontKind::Outline);
        EXPECT_EQ(font.glyph(U'H'), nullptr);

        const DmGlyph* gH = font.findGlyph(U'H');
        EXPECT_TRUE(font.isLoaded());
        ASSERT_NE(gH, nullptr);
        EXPECT_TRUE(gH->hasOutline());
        EXPECT_NEAR(gH->bounds().height(), 1.0, 0.05);

        const DmGlyph* gi = font.findGlyph(U'i');
        const DmGlyph* gW = font.findGlyph(U'W');
        ASSERT_NE(gi, nullptr);
        ASSERT_NE(gW, nullptr);
        EXPECT_LT(gi->metrics().advanceX * 2.0, gW->metrics().advanceX);

        double minX = 0.0;
        double maxX = 0.0;
        EXPECT_TRUE(font.glyphExtent(U'H', minX, maxX));
        EXPECT_GT(maxX, minX);
        EXPECT_NE(font.glyphOutline(U'H'), nullptr);
    }

    FT_Done_FreeType(lib);
}

TEST(FontSubsystemTest, TrueType_TtcMultiFaceAndDistinctCacheId)
{
    const QString simsunPath = findSystemFontFile(QStringLiteral("simsun.ttc"));
    if (simsunPath.isEmpty())
    {
        GTEST_SKIP() << "系统缺少 simsun.ttc";
    }

    DmFontManager mgr;
    DmFontDescriptor d0;
    d0.filePath = simsunPath;
    d0.fileName = QStringLiteral("simsun.ttc");
    d0.familyName = QStringLiteral("SimSun");
    d0.localizedFamilyName = QStringLiteral("宋体");
    d0.faceIndex = 0;
    d0.kind = DmFontKind::TrueType;
    d0.valid = true;

    DmFontDescriptor d1 = d0;
    d1.familyName = QStringLiteral("NSimSun");
    d1.localizedFamilyName = QStringLiteral("新宋体");
    d1.faceIndex = 1;

    mgr.initialize({d0, d1});

    IDmFont* f0 = mgr.requestFontByFile(QStringLiteral("simsun.ttc"), 0, false);
    IDmFont* f1 = mgr.requestFontByFile(QStringLiteral("simsun.ttc"), 1, false);
    ASSERT_NE(f0, nullptr);
    ASSERT_NE(f1, nullptr);
    EXPECT_NE(f0->fontCacheId(), f1->fontCacheId());

    EXPECT_NE(f0->findGlyph(U'中'), nullptr);
    EXPECT_NE(f1->findGlyph(U'中'), nullptr);
    mgr.shutdown();
}

TEST(FontSubsystemTest, TrueType_SyntheticBoldAndNonZeroWinding)
{
    // 1. 合成几何 Non-Zero 绕数检验：CCW / CW / 环形孔洞 / 自交十字（绕数 ±2 != 0 无白洞）
    DmGlyph ccwBox;
    ccwBox.outlineMut().contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, true));
    ccwBox.finalize();
    EXPECT_TRUE(ccwBox.containsPointEm(GePoint3d(0.5, 0.5, 0.0)));
    EXPECT_FALSE(ccwBox.containsPointEm(GePoint3d(1.5, 0.5, 0.0)));

    DmGlyph cwBox;
    cwBox.outlineMut().contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, false));
    cwBox.finalize();
    EXPECT_TRUE(cwBox.containsPointEm(GePoint3d(0.5, 0.5, 0.0)));
    EXPECT_FALSE(cwBox.containsPointEm(GePoint3d(-0.5, 0.5, 0.0)));

    DmGlyph ring;
    ring.outlineMut().contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, true));
    ring.outlineMut().contours.push_back(makeRectContour(0.25, 0.25, 0.75, 0.75, false));
    ring.finalize();
    EXPECT_TRUE(ring.containsPointEm(GePoint3d(0.1, 0.5, 0.0)));
    EXPECT_FALSE(ring.containsPointEm(GePoint3d(0.5, 0.5, 0.0)));

    DmGlyph selfIntersectCross;
    // 同向 CCW 叠加的十字臂：交叠中心绕数为 +2 != 0，必须判定为内部无白洞
    selfIntersectCross.outlineMut().contours.push_back(makeRectContour(0.3, 0.0, 0.7, 1.0, true));
    selfIntersectCross.outlineMut().contours.push_back(makeRectContour(0.0, 0.3, 1.0, 0.7, true));
    selfIntersectCross.finalize();
    EXPECT_TRUE(selfIntersectCross.containsPointEm(GePoint3d(0.5, 0.5, 0.0)));
    EXPECT_TRUE(selfIntersectCross.containsPointEm(GePoint3d(0.1, 0.5, 0.0)));
    EXPECT_FALSE(selfIntersectCross.containsPointEm(GePoint3d(0.1, 0.1, 0.0)));

    // 2. 真实字体合成粗体与 'O' 孔洞检验
    const QString arialPath = findSystemFontFile(QStringLiteral("arial.ttf"));
    if (arialPath.isEmpty())
    {
        GTEST_SKIP() << "系统缺少 arial.ttf";
    }

    FT_Library lib = nullptr;
    ASSERT_EQ(FT_Init_FreeType(&lib), 0);

    DmFontDescriptor regDesc;
    regDesc.filePath = arialPath;
    regDesc.fileName = QStringLiteral("arial.ttf");
    regDesc.familyName = QStringLiteral("Arial");
    regDesc.kind = DmFontKind::TrueType;
    regDesc.valid = true;

    DmFontDescriptor synthBoldDesc = regDesc;
    synthBoldDesc.syntheticBold = true;

    {
        DmTrueTypeFont regFont(regDesc, lib, nullptr);
        DmTrueTypeFont boldFont(synthBoldDesc, lib, nullptr);
        EXPECT_NE(regFont.fontCacheId(), boldFont.fontCacheId());

        const DmGlyph* gReg = regFont.findGlyph(U'O');
        const DmGlyph* gBold = boldFont.findGlyph(U'O');
        ASSERT_NE(gReg, nullptr);
        ASSERT_NE(gBold, nullptr);
        EXPECT_GT(gBold->bounds().width(), gReg->bounds().width());
        EXPECT_GT(gBold->bounds().height(), gReg->bounds().height());

        const GePoint3d center = gReg->bounds().center();
        EXPECT_FALSE(gReg->containsPointEm(center));
    }

    FT_Done_FreeType(lib);
}

TEST(FontSubsystemTest, Glyph_ExtremeAffineBoundsDistanceAndExplode)
{
    DmGlyph outlineBox;
    outlineBox.outlineMut().contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, true));
    outlineBox.finalize();

    const double wfs[] = {0.3, 2.5};
    const double anglesDeg[] = {-60.0, 45.0};
    for (const double wf : wfs)
    {
        for (const double deg : anglesDeg)
        {
            const double rad = deg * kPi / 180.0;
            const double t = std::tan(rad);
            const GiTransform xf(wf, 0.0, t, 1.0, 10.0, -5.0);

            GeBox3d actualBox;
            outlineBox.expandTransformedBounds(xf, actualBox);

            // 验证紧致 AABB 精确覆盖变换后 4 个角点
            GeBox3d expectedBox;
            expectedBox.addPoint(xf.apply(GePoint3d(0.0, 0.0, 0.0)));
            expectedBox.addPoint(xf.apply(GePoint3d(1.0, 0.0, 0.0)));
            expectedBox.addPoint(xf.apply(GePoint3d(1.0, 1.0, 0.0)));
            expectedBox.addPoint(xf.apply(GePoint3d(0.0, 1.0, 0.0)));

            EXPECT_NEAR(actualBox.minPoint().x, expectedBox.minPoint().x, 1.0e-9);
            EXPECT_NEAR(actualBox.minPoint().y, expectedBox.minPoint().y, 1.0e-9);
            EXPECT_NEAR(actualBox.maxPoint().x, expectedBox.maxPoint().x, 1.0e-9);
            EXPECT_NEAR(actualBox.maxPoint().y, expectedBox.maxPoint().y, 1.0e-9);

            // 内部点距离必须为 0
            const GePoint3d insideWorld = xf.apply(GePoint3d(0.5, 0.5, 0.0));
            EXPECT_DOUBLE_EQ(outlineBox.distanceToPoint(xf, insideWorld), 0.0);

            // 底边外 0.75 世界单位的点，精确欧氏距离应为 0.75
            const GePoint3d outsideWorld = xf.apply(GePoint3d(0.5, 0.0, 0.0)) + GeVector3d(0.0, -0.75, 0.0);
            EXPECT_NEAR(outlineBox.distanceToPoint(xf, outsideWorld), 0.75, 1.0e-9);

            // 炸开 TTF 轮廓只允许输出闭合 DmPolyline，零 DmSolid
            std::vector<std::unique_ptr<DmEntity>> exploded;
            outlineBox.explodeToEntities(xf, exploded);
            ASSERT_EQ(exploded.size(), 1u);
            EXPECT_EQ(exploded[0]->getTypeId(), DmPolyline::getClassTypeId());
            EXPECT_TRUE(static_cast<const DmPolyline*>(exploded[0].get())->isClosed());
            for (const auto& e : exploded)
            {
                EXPECT_NE(e->getTypeId(), DmSolid::getClassTypeId());
            }
        }
    }

    // SHX 圆形笔画在切变下炸开应输出 DmEllipse，而非错误圆
    DmGlyph shxCircle;
    shxCircle.circlesMut().push_back(DmGlyphCircle{GePoint3d(0.5, 0.5, 0.0), 0.4});
    shxCircle.finalize();
    const GiTransform shearXf(2.0, 0.0, std::tan(30.0 * kPi / 180.0), 1.0, 0.0, 0.0);
    std::vector<std::unique_ptr<DmEntity>> shxExploded;
    shxCircle.explodeToEntities(shearXf, shxExploded);
    ASSERT_EQ(shxExploded.size(), 1u);
    EXPECT_EQ(shxExploded[0]->getTypeId(), DmEllipse::getClassTypeId());

    // 验证相似镜像变换下求距精度
    const GiTransform mirrorXf = GiTransform::mirroring(GePoint3d::kOrigin, GePoint3d(0.0, 1.0, 0.0));
    EXPECT_DOUBLE_EQ(outlineBox.distanceToPoint(mirrorXf, GePoint3d(-0.5, 0.5, 0.0)), 0.0);
    EXPECT_NEAR(outlineBox.distanceToPoint(mirrorXf, GePoint3d(-1.25, 0.5, 0.0)), 0.25, 1.0e-9);
}

TEST(FontSubsystemTest, FontManager_DualKeySyntheticFallbackAndConcurrency)
{
    const QString arialPath = findSystemFontFile(QStringLiteral("arial.ttf"));
    const QString simsunPath = findSystemFontFile(QStringLiteral("simsun.ttc"));
    if (arialPath.isEmpty() || simsunPath.isEmpty())
    {
        GTEST_SKIP() << "系统缺少 arial.ttf 或 simsun.ttc";
    }

    DmFontManager mgr;

    DmFontDescriptor arialReg;
    arialReg.filePath = arialPath;
    arialReg.fileName = QStringLiteral("arial.ttf");
    arialReg.familyName = QStringLiteral("Arial");
    arialReg.localizedFamilyName = QStringLiteral("Arial");
    arialReg.styleName = QStringLiteral("Regular");
    arialReg.kind = DmFontKind::TrueType;
    arialReg.valid = true;

    DmFontDescriptor simsunReg;
    simsunReg.filePath = simsunPath;
    simsunReg.fileName = QStringLiteral("simsun.ttc");
    simsunReg.familyName = QStringLiteral("SimSun");
    simsunReg.localizedFamilyName = QStringLiteral("宋体");
    simsunReg.styleName = QStringLiteral("Regular");
    simsunReg.faceIndex = 0;
    simsunReg.kind = DmFontKind::TrueType;
    simsunReg.valid = true;

    mgr.initialize({arialReg, simsunReg});

    // 双键查找（英文/中文不区分大小写）
    IDmFont* byEn = mgr.requestSystemFont(QStringLiteral("simsun"), false, false);
    IDmFont* byZh = mgr.requestSystemFont(QStringLiteral("宋体"), false, false);
    ASSERT_NE(byEn, nullptr);
    EXPECT_EQ(byEn, byZh);

    // 缺子族时启用合成粗斜体
    IDmFont* synthBI = mgr.requestSystemFont(QStringLiteral("宋体"), true, true, true);
    ASSERT_NE(synthBI, nullptr);
    EXPECT_TRUE(synthBI->descriptor().syntheticBold);
    EXPECT_TRUE(synthBI->descriptor().syntheticItalic);
    EXPECT_NE(synthBI->fontCacheId(), byEn->fontCacheId());

    // 5 级回退：空主字体解析中文应命中 simsun.ttc，解析未知码点回退到有效 '?'
    mgr.setAltFontFile(QStringLiteral("arial.ttf"));
    const DmFontManager::ResolvedGlyph rCjk = mgr.resolveGlyph(U'中', nullptr, nullptr);
    ASSERT_NE(rCjk.font, nullptr);
    ASSERT_NE(rCjk.glyph, nullptr);
    EXPECT_EQ(rCjk.font->descriptor().fileName.toLower(), QStringLiteral("simsun.ttc"));

    const DmFontManager::ResolvedGlyph rFallback = mgr.resolveGlyph(0x10FFFDu, byEn, nullptr);
    ASSERT_NE(rFallback.font, nullptr);
    ASSERT_NE(rFallback.glyph, nullptr);

    // 8 线程并发压力测试
    std::atomic<int> successCount{0};
    std::vector<std::thread> threads;
    threads.reserve(8);
    for (int t = 0; t < 8; ++t)
    {
        threads.emplace_back([&mgr, &successCount, t]() {
            const char32_t samples[] = {U'A', U'中', U'国', U'0', U'O', U'i', U'W'};
            for (int i = 0; i < 20; ++i)
            {
                IDmFont* f = mgr.requestSystemFont((t % 2 == 0) ? QStringLiteral("Arial") : QStringLiteral("宋体"),
                                                   (i % 3 == 0), (i % 5 == 0), true);
                if (!f)
                {
                    continue;
                }
                const auto res = mgr.resolveGlyph(samples[(t + i) % 7], f, nullptr);
                if (res.glyph != nullptr)
                {
                    successCount.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }
    for (auto& th : threads)
    {
        th.join();
    }
    EXPECT_EQ(successCount.load(), 8 * 20);

    mgr.shutdown();
}
