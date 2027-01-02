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

/// @file test_text_layout.cpp
/// @brief 统一文字排版缓存、栈式 MText 解析器/序列化器与排版引擎（S3）单元测试

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include <QByteArray>
#include <QString>

#include "DmEntity.h"
#include "DmFontManager.h"
#include "DmLine.h"
#include "DmMTextParser.h"
#include "DmPolyline.h"
#include "DmShxFont.h"
#include "DmSolid.h"
#include "DmTextLayout.h"
#include "DmTextLayoutEngine.h"
#include "GiTransform.h"
#include "IGiDrawable.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"
#include "MTextData.h"
#include "TextData.h"

namespace
{
constexpr double kPi = 3.1415926535897932384626433832795;
constexpr double kDeg = kPi / 180.0;

void appendU16LE(std::vector<std::uint8_t>& buf, std::uint16_t v)
{
    buf.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
}

void appendStr(std::vector<std::uint8_t>& buf, const char* s)
{
    while (*s)
    {
        buf.push_back(static_cast<std::uint8_t>(*s++));
    }
}

/// @brief 构造最小内存 ASCII SHX 字体（确定性度量，CI 零磁盘依赖）
std::unique_ptr<DmShxFont> makeTestShxFont()
{
    auto xy = [](std::int8_t dx, std::int8_t dy) -> std::vector<std::uint8_t> {
        return {0x08u, static_cast<std::uint8_t>(dx), static_cast<std::uint8_t>(dy)};
    };
    auto concat = [](std::initializer_list<std::vector<std::uint8_t>> parts) {
        std::vector<std::uint8_t> out;
        for (const auto& p : parts)
        {
            out.insert(out.end(), p.begin(), p.end());
        }
        return out;
    };

    // above=8, below=2 -> capHeight=8, descender=0.25
    const std::vector<std::uint8_t> infoDef = {'t', 'e', 's', 't', 0, 8, 2, 0, 0};
    // 'A': (0,0)->(0,8)->(4,8)->(4,0), penUp->(6,0) => advanceX = 6/8 = 0.75
    const std::vector<std::uint8_t> glyphA = concat({
        {'A', 0}, xy(0, 8), xy(4, 0), xy(0, -8), {0x02u}, xy(2, 0), {0x01u, 0x00u}
    });
    // 'B': 矩形 (0,0)-(4,8), advanceX = 6/8 = 0.75
    const std::vector<std::uint8_t> glyphB = concat({
        {'B', 0}, xy(0, 8), xy(4, 0), xy(0, -8), xy(-4, 0), {0x02u}, xy(6, 0), {0x01u, 0x00u}
    });
    // 'C': 左竖边 (0,0)-(0,8) + 上横边, advanceX = 6/8 = 0.75
    const std::vector<std::uint8_t> glyphC = concat({
        {'C', 0}, {0x02u}, xy(4, 8), {0x01u}, xy(-4, 0), xy(0, -8), xy(4, 0), {0x02u}, xy(2, 0), {0x01u, 0x00u}
    });
    // 'g': 含降部 y=-2..6, advanceX = 6/8 = 0.75
    const std::vector<std::uint8_t> glyphG = concat({
        {'g', 0}, {0x02u}, xy(0, -2), {0x01u}, xy(4, 0), xy(0, 8), xy(-4, 0), xy(0, -8), {0x02u}, xy(6, 2), {0x01u, 0x00u}
    });
    // ' ': 空白 advanceX = 4/8 = 0.5
    const std::vector<std::uint8_t> glyphSpace = concat({
        {' ', 0}, {0x02u}, xy(4, 0), {0x01u, 0x00u}
    });
    // '中': 全角方框 (0,0)-(8,8), advanceX = 8/8 = 1.0
    const std::vector<std::uint8_t> glyphHan = concat({
        {'H', 0}, xy(0, 8), xy(8, 0), xy(0, -8), xy(-8, 0), {0x02u}, xy(8, 0), {0x01u, 0x00u}
    });
    // 符号 'Ø' (0xD8)、'±' (0xB1)、'°' (0xB0)
    const std::vector<std::uint8_t> glyphDia = concat({
        {'D', 0}, xy(4, 8), {0x02u}, xy(2, -8), {0x01u, 0x00u}
    });
    const std::vector<std::uint8_t> glyphPm = concat({
        {'P', 0}, xy(4, 0), {0x02u}, xy(-2, 0), {0x01u}, xy(0, 6), {0x02u}, xy(4, -6), {0x01u, 0x00u}
    });
    const std::vector<std::uint8_t> glyphDeg = concat({
        {'d', 0}, {0x02u}, xy(0, 6), {0x01u}, xy(2, 0), xy(0, 2), xy(-2, 0), xy(0, -2), {0x02u}, xy(4, -6), {0x01u, 0x00u}
    });
    const std::vector<std::uint8_t> glyphPct = concat({
        {'%', 0}, xy(4, 8), {0x02u}, xy(2, -8), {0x01u, 0x00u}
    });
    const std::vector<std::uint8_t> glyphQ = concat({
        {'?', 0}, {0x02u}, xy(0, 6), {0x01u}, xy(4, 2), xy(0, -4), xy(-2, -4), {0x02u}, xy(4, 0), {0x01u, 0x00u}
    });
    // '?' 以外的常用小写/数字
    const std::vector<std::uint8_t> glyphSmall = concat({
        {'x', 0}, xy(0, 4), xy(4, 0), xy(0, -4), {0x02u}, xy(2, 0), {0x01u, 0x00u}
    });

    std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>> entries = {
        {0u, infoDef},
        {static_cast<std::uint16_t>(' '), glyphSpace},
        {static_cast<std::uint16_t>('%'), glyphPct},
        {static_cast<std::uint16_t>('?'), glyphQ},
        {static_cast<std::uint16_t>('A'), glyphA},
        {static_cast<std::uint16_t>('B'), glyphB},
        {static_cast<std::uint16_t>('C'), glyphC},
        {static_cast<std::uint16_t>('D'), glyphA},
        {static_cast<std::uint16_t>('E'), glyphB},
        {static_cast<std::uint16_t>('F'), glyphC},
        {static_cast<std::uint16_t>('g'), glyphG},
        {static_cast<std::uint16_t>('1'), glyphSmall},
        {static_cast<std::uint16_t>('2'), glyphSmall},
        {static_cast<std::uint16_t>(0x00B0u), glyphDeg},
        {static_cast<std::uint16_t>(0x00B1u), glyphPm},
        {static_cast<std::uint16_t>(0x00D8u), glyphDia},
        {static_cast<std::uint16_t>(0x4E2Du), glyphHan}, // '中'
        {static_cast<std::uint16_t>(0x6587u), glyphHan}, // '文'
        {static_cast<std::uint16_t>(0x6D4Bu), glyphHan}, // '测'
        {static_cast<std::uint16_t>(0x8BD5u), glyphHan}, // '试'
    };

    // Unifont 可直接索引包括 0x4E2D 在内的全部 BMP 码点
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
    return DmShxFont::createFromMemory(QStringLiteral("test_layout.shx"),
                                       QByteArrayView(reinterpret_cast<const char*>(out.data()), out.size()));
}

DmTextLayoutStyle styleForFont(IDmFont* font)
{
    DmTextLayoutStyle s;
    s.primaryFont = font;
    s.isSystemFont = font ? font->isSystemFont() : false;
    s.defaultHeight = 10.0;
    s.widthFactor = 1.0;
    s.slashAngle = 0.0;
    return s;
}

/// @brief 收集 DmTextLayout::draw() 的批处理输出
class LayoutDrawCollector final : public IGiWorldDraw, public IGiGeometry, public IGiSubEntityTraits
{
public:
    struct RecordedRun
    {
        const IGiFont* font = nullptr;
        std::size_t glyphCount = 0;
        DmColor color = DmColor::byBlock();
    };
    std::vector<RecordedRun> glyphRuns;
    std::size_t polylineCount = 0;
    std::size_t drawCallCount = 0;

    IGiGeometry& geometry() override { return *this; }
    IGiSubEntityTraits& traits() override { return *this; }
    GiRegenType regenType() const override { return GiRegenType::Display; }
    double deviation() const override { return 1.0e-3; }
    bool isDragging() const override { return false; }

    void setColor(const DmColor& c) override { m_curColor = c; }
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
        ++polylineCount;
    }
    void circle(const GePoint3d&, double) override {}
    void arc(const GePoint3d&, double, double, double) override {}
    void ellipseArc(const GePoint3d&, const GeVector3d&, double, double, double) override {}
    void nurbs(const GiNurbs&) override {}
    void fill(std::span<const GiLoop>, GiFillRule) override {}
    void triangles(std::span<const GePoint3d>, std::span<const std::uint32_t>) override {}
    void glyphRun(const GiGlyphRun& run) override
    {
        glyphRuns.push_back(RecordedRun{run.font, run.glyphs.size(), m_curColor});
    }
    void image(const GiImage&) override {}
    void point(const GePoint3d&) override {}
    void ray(const GePoint3d&, const GeVector3d&) override {}
    void xline(const GePoint3d&, const GeVector3d&) override {}
    void draw(const IGiDrawable& drawable) override
    {
        ++drawCallCount;
        const DmColor saved = m_curColor;
        drawable.setAttributes(*this);
        drawable.worldDraw(*this);
        m_curColor = saved;
    }
    void drawShared(const IGiDrawable&, const GiTransform&, const GiByBlockTraits&) override {}
    void pushTransform(const GiTransform&) override {}
    void popTransform() override {}

private:
    DmColor m_curColor = DmColor::byBlock();
};
} // namespace

TEST(TextLayoutTest, SingleLineAll15AlignmentsAndFitAligned)
{
    auto font = makeTestShxFont();
    ASSERT_NE(font, nullptr);
    const DmTextLayoutStyle style = styleForFont(font.get());
    DmFontManager fm;
    fm.initialize({});

    // "AB" -> advanceEm = 0.75 + 0.75 = 1.5; height = 10 -> rawWidth = 15.0
    const std::array<ETextMode, 15> allModes = {
        ETextMode::kTextLeft,
        ETextMode::kTextCenter,
        ETextMode::kTextRight,
        ETextMode::kTextAligned,
        ETextMode::kTextMiddle,
        ETextMode::kTextFit,
        ETextMode::kTextTopLeft,
        ETextMode::kTextTopCenter,
        ETextMode::kTextTopRight,
        ETextMode::kTextMiddleLeft,
        ETextMode::kTextMiddleCenter,
        ETextMode::kTextMiddleRight,
        ETextMode::kTextBottomLeft,
        ETextMode::kTextBottomCenter,
        ETextMode::kTextBottomRight
    };

    for (ETextMode mode : allModes)
    {
        TextData td;
        td.setTextString(QStringLiteral("AB"));
        td.setTextHeight(10.0);
        td.setWidthFactor(1.0);
        td.setTextMode(mode);
        td.setPosition(GePoint3d(10.0, 20.0, 0.0));
        td.setAlignment(mode == ETextMode::kTextFit || mode == ETextMode::kTextAligned
            ? GePoint3d(40.0, 20.0, 0.0)
            : GePoint3d(50.0, 60.0, 0.0));

        const DmTextLayout layout = DmTextLayoutEngine::layoutSingleLine(td, style, {}, &fm);
        ASSERT_EQ(layout.glyphs().size(), 2u);
        ASSERT_FALSE(layout.bounds().isEmpty());

        if (mode == ETextMode::kTextLeft)
        {
            EXPECT_NEAR(layout.glyphs()[0].transform.tx(), 10.0, 1.0e-9);
            EXPECT_NEAR(layout.glyphs()[0].transform.ty(), 20.0, 1.0e-9);
        }
        else if (mode == ETextMode::kTextCenter)
        {
            EXPECT_NEAR(layout.glyphs()[0].transform.tx(), 50.0 - 7.5, 1.0e-9);
            EXPECT_NEAR(layout.glyphs()[0].transform.ty(), 60.0, 1.0e-9);
        }
        else if (mode == ETextMode::kTextRight)
        {
            EXPECT_NEAR(layout.glyphs()[0].transform.tx(), 50.0 - 15.0, 1.0e-9);
            EXPECT_NEAR(layout.glyphs()[0].transform.ty(), 60.0, 1.0e-9);
        }
        else if (mode == ETextMode::kTextTopLeft)
        {
            EXPECT_NEAR(layout.glyphs()[0].transform.tx(), 50.0, 1.0e-9);
            EXPECT_NEAR(layout.glyphs()[0].transform.ty(), 50.0, 1.0e-9);
        }
        else if (mode == ETextMode::kTextMiddleCenter)
        {
            EXPECT_NEAR(layout.glyphs()[0].transform.tx(), 50.0 - 7.5, 1.0e-9);
            EXPECT_NEAR(layout.glyphs()[0].transform.ty(), 60.0 - 5.0, 1.0e-9);
        }
        else if (mode == ETextMode::kTextBottomRight)
        {
            EXPECT_NEAR(layout.glyphs()[0].transform.tx(), 50.0 - 15.0, 1.0e-9);
            EXPECT_NEAR(layout.glyphs()[0].transform.ty(), 60.0 + 2.5, 1.0e-9);
        }
        else if (mode == ETextMode::kTextFit)
        {
            // Fit 固定 H=10，将宽度因子缩放至 30 / (1.5 * 10) = 2.0
            EXPECT_NEAR(layout.effectiveHeight(), 10.0, 1.0e-9);
            EXPECT_NEAR(layout.effectiveWidthFactor(), 2.0, 1.0e-9);
            EXPECT_NEAR(layout.usedWidth(), 30.0, 1.0e-9);
        }
        else if (mode == ETextMode::kTextAligned)
        {
            // Aligned 固定 wf=1，将字高缩放至 30 / (1.5 * 1) = 20.0
            EXPECT_NEAR(layout.effectiveWidthFactor(), 1.0, 1.0e-9);
            EXPECT_NEAR(layout.effectiveHeight(), 20.0, 1.0e-9);
            EXPECT_NEAR(layout.usedWidth(), 30.0, 1.0e-9);
        }
    }

    // 旋转 30° 下的 Aligned
    TextData rotatedAligned;
    rotatedAligned.setTextString(QStringLiteral("AB"));
    rotatedAligned.setTextHeight(10.0);
    rotatedAligned.setTextMode(ETextMode::kTextAligned);
    rotatedAligned.setPosition(GePoint3d(0.0, 0.0, 0.0));
    rotatedAligned.setAlignment(GePoint3d(30.0 * std::cos(30.0 * kDeg), 30.0 * std::sin(30.0 * kDeg), 0.0));
    const DmTextLayout rotLayout = DmTextLayoutEngine::layoutSingleLine(rotatedAligned, style, {}, &fm);
    EXPECT_NEAR(rotLayout.effectiveAngle(), 30.0 * kDeg, 1.0e-9);
    EXPECT_NEAR(rotLayout.effectiveHeight(), 20.0, 1.0e-9);
}

TEST(TextLayoutTest, SingleLineVerticalAndFlipModes)
{
    auto font = makeTestShxFont();
    ASSERT_NE(font, nullptr);
    DmTextLayoutStyle style = styleForFont(font.get());
    style.isVertical = true;
    DmFontManager fm;
    fm.initialize({});

    TextData td;
    td.setTextString(QStringLiteral("AB"));
    td.setTextHeight(10.0);
    td.setTextMode(ETextMode::kTextTopLeft);
    td.setPosition(GePoint3d::kOrigin);
    td.setAlignment(GePoint3d(5.0, 100.0, 0.0));

    const DmTextLayout layout = DmTextLayoutEngine::layoutSingleLine(td, style, {}, &fm);
    ASSERT_EQ(layout.glyphs().size(), 2u);
    // 竖排第二个字符应位于第一个字符正下方
    EXPECT_NEAR(layout.glyphs()[0].transform.tx(), layout.glyphs()[1].transform.tx(), 1.0e-9);
    EXPECT_LT(layout.glyphs()[1].transform.ty(), layout.glyphs()[0].transform.ty());

    // 颠倒与反向（水平文字）
    style.isVertical = false;
    TextData flipped;
    flipped.setTextString(QStringLiteral("AB"));
    flipped.setTextHeight(10.0);
    flipped.setTextMode(ETextMode::kTextLeft);
    flipped.setUpsideDown(true);
    flipped.setReverseDirection(true);
    flipped.setPosition(GePoint3d::kOrigin);
    const DmTextLayout flipLayout = DmTextLayoutEngine::layoutSingleLine(flipped, style, {}, &fm);
    ASSERT_EQ(flipLayout.glyphs().size(), 2u);
    EXPECT_LT(flipLayout.glyphs()[0].transform.a(), 0.0);
    EXPECT_LT(flipLayout.glyphs()[0].transform.d(), 0.0);
    EXPECT_LT(flipLayout.glyphs()[1].transform.tx(), flipLayout.glyphs()[0].transform.tx());
}

TEST(TextLayoutTest, SingleLinePercentSequencesAndMergedDecorations)
{
    auto font = makeTestShxFont();
    ASSERT_NE(font, nullptr);
    const DmTextLayoutStyle style = styleForFont(font.get());
    DmFontManager fm;
    fm.initialize({});

    TextData td;
    td.setTextString(QStringLiteral("%%c%%p%%d%%% %%176 %%uAB%%u %%oC%%o"));
    td.setTextHeight(10.0);
    td.setTextMode(ETextMode::kTextLeft);
    td.setPosition(GePoint3d::kOrigin);

    const DmTextLayout layout = DmTextLayoutEngine::layoutSingleLine(td, style, {}, &fm);
    // 特殊符号解码: Ø ± ° % ' ' ° ' ' A B ' ' C
    ASSERT_EQ(layout.glyphs().size(), 11u);
    EXPECT_EQ(layout.glyphs()[0].code, static_cast<char32_t>(0x00D8u));
    EXPECT_EQ(layout.glyphs()[1].code, static_cast<char32_t>(0x00B1u));
    EXPECT_EQ(layout.glyphs()[2].code, static_cast<char32_t>(0x00B0u));
    EXPECT_EQ(layout.glyphs()[3].code, U'%');
    EXPECT_EQ(layout.glyphs()[5].code, static_cast<char32_t>(0x00B0u));
    // "AB" 合并为 1 条下划线，"C" 产生 1 条上划线
    ASSERT_EQ(layout.decorations().size(), 2u);
    EXPECT_NEAR(layout.decorations()[0].p0.y, -2.5, 1.0e-9);
    EXPECT_NEAR(layout.decorations()[1].p0.y, 11.5, 1.0e-9);
    EXPECT_NEAR(layout.decorations()[0].p1.x - layout.decorations()[0].p0.x, 15.0, 1.0e-9);
}

TEST(TextLayoutTest, MTextParserNestedScopesAllCodesAndRoundTrip)
{
    DmMTextFormat base;
    base.color = DmColor::byLayer();
    base.aciColorIndex = 256;

    // 任意深度嵌套 {...} 作用域与控制码
    const QString nested = QStringLiteral(
        "\\pqc;A{\\C1;\\H2x;\\W0.8;\\Q15;\\L\\O\\K\\T1.5;\\A1;B{\\c255;\\H0.5x;C}D}E"
        "\\P\\pql;\\Ftxt|c134;\\S1/2;\\~\\\\\\{\\}%%c%%uU%%u%%oO%%o");
    const DmMTextAst ast = DmMTextParser::parse(nested, base);
    ASSERT_EQ(ast.paragraphs.size(), 2u);
    EXPECT_EQ(ast.paragraphs[0].align, DmMTextParagraphAlign::Center);
    EXPECT_EQ(ast.paragraphs[1].align, DmMTextParagraphAlign::Left);

    // 验证作用域恢复：E 回到 base 格式，C 在双层嵌套内生效 heightFactor = 2 * 0.5 = 1.0 且 TrueColor 红
    ASSERT_GE(ast.paragraphs[0].spans.size(), 5u);
    EXPECT_EQ(ast.paragraphs[0].spans[0].text, QStringLiteral("A"));
    EXPECT_EQ(ast.paragraphs[0].spans[0].format, base);
    EXPECT_EQ(ast.paragraphs[0].spans[1].text, QStringLiteral("B"));
    EXPECT_EQ(ast.paragraphs[0].spans[1].format.aciColorIndex, 1);
    EXPECT_NEAR(ast.paragraphs[0].spans[1].format.heightFactor, 2.0, 1.0e-9);
    EXPECT_NEAR(ast.paragraphs[0].spans[1].format.widthFactor, 0.8, 1.0e-9);
    EXPECT_NEAR(*ast.paragraphs[0].spans[1].format.obliqueDeg, 15.0, 1.0e-9);
    EXPECT_TRUE(ast.paragraphs[0].spans[1].format.underline);
    EXPECT_TRUE(ast.paragraphs[0].spans[1].format.overline);
    EXPECT_TRUE(ast.paragraphs[0].spans[1].format.strikethrough);
    EXPECT_NEAR(ast.paragraphs[0].spans[1].format.trackingFactor, 1.5, 1.0e-9);
    EXPECT_EQ(ast.paragraphs[0].spans[1].format.vertAlign, DmMTextVertAlign::Middle);

    EXPECT_EQ(ast.paragraphs[0].spans[2].text, QStringLiteral("C"));
    EXPECT_FALSE(ast.paragraphs[0].spans[2].format.aciColorIndex.has_value());
    EXPECT_EQ(*ast.paragraphs[0].spans[2].format.color, DmColor(255, 0, 0));
    EXPECT_NEAR(ast.paragraphs[0].spans[2].format.heightFactor, 1.0, 1.0e-9);

    EXPECT_EQ(ast.paragraphs[0].spans[3].text, QStringLiteral("D"));
    EXPECT_EQ(ast.paragraphs[0].spans[3].format, ast.paragraphs[0].spans[1].format);
    EXPECT_EQ(ast.paragraphs[0].spans[4].text, QStringLiteral("E"));
    EXPECT_EQ(ast.paragraphs[0].spans[4].format, base);

    // 堆叠与转义与 %% 序列
    bool foundStack = false;
    bool foundEscapes = false;
    for (const DmMTextSpan& sp : ast.paragraphs[1].spans)
    {
        if (sp.isStack())
        {
            foundStack = true;
            EXPECT_EQ(sp.stack->type, DmMTextStackType::Horizontal);
            EXPECT_EQ(sp.stack->topText, QStringLiteral("1"));
            EXPECT_EQ(sp.stack->bottomText, QStringLiteral("2"));
        }
        else if (sp.text.contains(QStringLiteral("\\{}")) && sp.text.contains(QChar(0x00D8)))
        {
            foundEscapes = true;
            EXPECT_TRUE(sp.text.contains(QChar(0x00A0)));
        }
    }
    EXPECT_TRUE(foundStack);
    EXPECT_TRUE(foundEscapes);

    // 序列化往返一致性
    const QString serialized = DmMTextSerializer::serialize(ast, base);
    const DmMTextAst reparsed = DmMTextParser::parse(serialized, base);
    EXPECT_EQ(reparsed, ast) << "serialized=" << serialized.toStdString();

    // 复合 \px...; 与非 BMP 代理对与畸形输入健壮性
    const char32_t emojiCp = 0x1F600u;
    const QString nonBmp = QString::fromUcs4(&emojiCp, 1);
    const DmMTextAst complexAst = DmMTextParser::parse(
        QStringLiteral("\\pxi-3,l3,qr;X") + nonBmp + QStringLiteral("\\S1^2;\\S1#2;\\Zbad;\\H-5;\\C999;\\fUnclosed"),
        base);
    ASSERT_EQ(complexAst.paragraphs.size(), 1u);
    EXPECT_EQ(complexAst.paragraphs[0].align, DmMTextParagraphAlign::Right);
    EXPECT_TRUE(complexAst.plainText().contains(nonBmp));
    const QString complexSer = DmMTextSerializer::serialize(complexAst, base);
    EXPECT_EQ(DmMTextParser::parse(complexSer, base), complexAst);
}

TEST(TextLayoutTest, MultiLineWrappingJustificationsAndParagraphAlignments)
{
    auto font = makeTestShxFont();
    ASSERT_NE(font, nullptr);
    const DmTextLayoutStyle style = styleForFont(font.get());
    DmFontManager fm;
    fm.initialize({});

    // 1. 英文按空格断词：'A','B' 宽 15，空格宽 5，整句 "AB AB" 宽 35；定义宽 25 -> 拆 2 行
    MTextData wrapData;
    wrapData.setPosition(GePoint3d::kOrigin);
    wrapData.setCharHeight(10.0);
    wrapData.setDefineWidth(25.0);
    wrapData.setDefineHeight(0.0);
    wrapData.setJustification(EMTextMode::kTextTopLeft);
    wrapData.setTextString(QStringLiteral("AB AB"));
    const DmTextLayout wrapLayout = DmTextLayoutEngine::layoutMultiLineString(wrapData, style, {}, &fm);
    ASSERT_EQ(wrapLayout.lines().size(), 2u);
    EXPECT_LT(wrapLayout.lines()[1].baselineY, wrapLayout.lines()[0].baselineY);

    // 2. defineWidth == 0 禁用自动换行
    wrapData.setDefineWidth(0.0);
    const DmTextLayout noWrapLayout = DmTextLayoutEngine::layoutMultiLineString(wrapData, style, {}, &fm);
    EXPECT_EQ(noWrapLayout.lines().size(), 1u);

    // 3. CJK 逐字换行（每汉字宽 10，定义宽 25 -> "中文测试" 拆 2 行）
    wrapData.setDefineWidth(25.0);
    wrapData.setTextString(QStringLiteral("中文测试"));
    const DmTextLayout cjkLayout = DmTextLayoutEngine::layoutMultiLineString(wrapData, style, {}, &fm);
    EXPECT_EQ(cjkLayout.lines().size(), 2u);

    // 4. 空段保留（"A\P\PB" -> 3 行）
    wrapData.setDefineWidth(100.0);
    wrapData.setTextString(QStringLiteral("A\\P\\PB"));
    const DmTextLayout emptyParaLayout = DmTextLayoutEngine::layoutMultiLineString(wrapData, style, {}, &fm);
    ASSERT_EQ(emptyParaLayout.lines().size(), 3u);
    EXPECT_GT(emptyParaLayout.lines()[0].baselineY, emptyParaLayout.lines()[1].baselineY);
    EXPECT_GT(emptyParaLayout.lines()[1].baselineY, emptyParaLayout.lines()[2].baselineY);

    // 5. Justify 末行左对齐 vs Distribute 全行拉宽
    MTextData jData;
    jData.setPosition(GePoint3d::kOrigin);
    jData.setCharHeight(10.0);
    jData.setDefineWidth(40.0);
    jData.setTextString(QStringLiteral("\\pqj;AB AB AB\\PAB"));
    const DmTextLayout jLayout = DmTextLayoutEngine::layoutMultiLineString(jData, style, {}, &fm);
    ASSERT_GE(jLayout.lines().size(), 2u);
    // Justify 末行 'A','B' 左对齐，首字 x=0
    const DmLayoutLine& jLast = jLayout.lines().back();
    EXPECT_NEAR(jLayout.glyphs()[jLast.firstGlyph].transform.tx(), 0.0, 1.0e-9);
    EXPECT_NEAR(jLayout.glyphs()[jLast.firstGlyph + 1].transform.tx(), 7.5, 1.0e-9);

    jData.setTextString(QStringLiteral("\\pqd;AB"));
    const DmTextLayout dLayout = DmTextLayoutEngine::layoutMultiLineString(jData, style, {}, &fm);
    ASSERT_EQ(dLayout.glyphs().size(), 2u);
    // Distribute 即使单行末行也均匀拉宽至 defineWidth=40
    EXPECT_NEAR(dLayout.glyphs()[0].transform.tx(), 0.0, 1.0e-9);
    EXPECT_NEAR(dLayout.glyphs()[1].transform.tx() + 7.5, 40.0, 1.0e-9);

    // 6. 9 种 EMTextMode 对正（defineHeight > 0）
    MTextData justData;
    justData.setPosition(GePoint3d(10.0, 50.0, 0.0));
    justData.setCharHeight(10.0);
    justData.setDefineWidth(50.0);
    justData.setDefineHeight(40.0);
    justData.setTextString(QStringLiteral("AB"));
    const std::array<EMTextMode, 9> nineModes = {
        EMTextMode::kTextTopLeft, EMTextMode::kTextTopCenter, EMTextMode::kTextTopRight,
        EMTextMode::kTextMiddleLeft, EMTextMode::kTextMiddleCenter, EMTextMode::kTextMiddleRight,
        EMTextMode::kTextBottomLeft, EMTextMode::kTextBottomCenter, EMTextMode::kTextBottomRight
    };
    for (int i = 0; i < 9; ++i)
    {
        justData.setJustification(nineModes[static_cast<std::size_t>(i)]);
        const DmTextLayout l = DmTextLayoutEngine::layoutMultiLineString(justData, style, {}, &fm);
        ASSERT_EQ(l.glyphs().size(), 2u);
        const int col = i % 3;
        if (col == 0)
        {
            EXPECT_NEAR(l.glyphs()[0].transform.tx(), 10.0, 1.0e-9);
        }
        else if (col == 1)
        {
            EXPECT_NEAR(l.glyphs()[0].transform.tx(), 10.0 + (50.0 - 15.0) * 0.5, 1.0e-9);
        }
        else
        {
            EXPECT_NEAR(l.glyphs()[0].transform.tx(), 10.0 + (50.0 - 15.0), 1.0e-9);
        }
    }
}

TEST(TextLayoutTest, WidthFactorSlashAngleShearAndSlantedDecorations)
{
    auto font = makeTestShxFont();
    ASSERT_NE(font, nullptr);
    const DmTextLayoutStyle style = styleForFont(font.get());
    DmFontManager fm;
    fm.initialize({});

    const std::array<double, 3> widths = {0.3, 1.0, 2.5};
    const std::array<double, 3> anglesDeg = {-60.0, 0.0, 45.0};

    for (double wf : widths)
    {
        double expectedAdv = -1.0;
        for (double deg : anglesDeg)
        {
            const double rad = deg * kDeg;
            TextData td;
            td.setTextString(QStringLiteral("%%u%%oAB%%o%%u"));
            td.setTextHeight(10.0);
            td.setWidthFactor(wf);
            td.setSlashAngle(rad);
            td.setTextMode(ETextMode::kTextLeft);
            td.setPosition(GePoint3d::kOrigin);

            const DmTextLayout layout = DmTextLayoutEngine::layoutSingleLine(td, style, {}, &fm);
            ASSERT_EQ(layout.glyphs().size(), 2u);

            const double adv = layout.glyphs()[0].advance;
            EXPECT_NEAR(adv, 0.75 * 10.0 * wf, 1.0e-9);
            if (expectedAdv < 0.0)
            {
                expectedAdv = adv;
            }
            else
            {
                // 前进宽严格不随倾斜角变化（决策 D5）
                EXPECT_NEAR(adv, expectedAdv, 1.0e-9);
            }

            // 竖直笔画倾角严格等于 slashAngle（不受 widthFactor 扭曲）
            const GiTransform& xf = layout.glyphs()[0].transform;
            EXPECT_NEAR(xf.a(), 10.0 * wf, 1.0e-9);
            EXPECT_NEAR(xf.c(), 10.0 * std::tan(rad), 1.0e-9);
            EXPECT_NEAR(xf.d(), 10.0, 1.0e-9);

            // 合并为 1 条上划线与 1 条下划线，且端点精确偏移 y_d * tan(theta)
            ASSERT_EQ(layout.decorations().size(), 2u);
            const DmLayoutDecoration& over = layout.decorations()[0];
            const DmLayoutDecoration& under = layout.decorations()[1];
            EXPECT_NEAR(over.p0.y, 11.5, 1.0e-9);
            EXPECT_NEAR(over.p0.x, 11.5 * std::tan(rad), 1.0e-9);
            EXPECT_NEAR(over.p1.x - over.p0.x, 2.0 * adv, 1.0e-9);
            EXPECT_NEAR(under.p0.y, -2.5, 1.0e-9);
            EXPECT_NEAR(under.p0.x, -2.5 * std::tan(rad), 1.0e-9);
            EXPECT_NEAR(under.p1.x - under.p0.x, 2.0 * adv, 1.0e-9);
        }
    }
}

TEST(TextLayoutTest, ZeroAllocPickBatchDrawTransformAndExplode)
{
    auto font = makeTestShxFont();
    ASSERT_NE(font, nullptr);
    const DmTextLayoutStyle style = styleForFont(font.get());
    DmFontManager fm;
    fm.initialize({});

    TextData td;
    td.setTextString(QStringLiteral("%%uA B%%u"));
    td.setTextHeight(10.0);
    td.setSlashAngle(20.0 * kDeg);
    td.setTextMode(ETextMode::kTextLeft);
    td.setPosition(GePoint3d(5.0, 3.0, 0.0));

    DmTextLayout layout = DmTextLayoutEngine::layoutSingleLine(td, style, {}, &fm);
    ASSERT_EQ(layout.glyphs().size(), 3u);
    ASSERT_EQ(layout.decorations().size(), 1u);

    // 1. 装饰线中点与字形笔画上距离应接近 0
    const GePoint3d decMid = layout.decorations()[0].p0.midPoint(layout.decorations()[0].p1);
    EXPECT_NEAR(layout.distanceToPoint(decMid), 0.0, 1.0e-9);

    const GePoint3d strokeMid = layout.glyphs()[0].transform.apply(GePoint3d(0.0, 0.5, 0.0));
    EXPECT_NEAR(layout.distanceToPoint(strokeMid), 0.0, 1.0e-9);

    // 超过 maxSearchDist 应剪枝返回 DM_MAXDOUBLE
    EXPECT_EQ(layout.distanceToPoint(GePoint3d(1000.0, 1000.0, 0.0), 5.0), DM_MAXDOUBLE);

    // 2. GI 批处理：A、空格、B 合并为 1 个 GiGlyphRun（仅 2 个可见字形），装饰线 1 个 draw
    LayoutDrawCollector collector;
    layout.draw(collector);
    ASSERT_EQ(collector.glyphRuns.size(), 1u);
    EXPECT_EQ(collector.glyphRuns[0].glyphCount, 2u);
    EXPECT_EQ(collector.polylineCount, 1u);
    EXPECT_EQ(collector.drawCallCount, 2u);

    // 3. transformBy 保持包围盒与拾取一致
    ASSERT_TRUE(layout.transformBy(GeMatrix3d::translation(GeVector3d(10.0, 20.0, 0.0))));
    const GePoint3d movedDecMid = decMid + GeVector3d(10.0, 20.0, 0.0);
    EXPECT_NEAR(layout.distanceToPoint(movedDecMid), 0.0, 1.0e-9);

    // 4. explodeStrokes：SHX 产出折线与装饰线，零 DmSolid
    std::vector<std::unique_ptr<DmEntity>> exploded;
    layout.explodeStrokes(exploded);
    EXPECT_FALSE(exploded.empty());
    int lineCount = 0;
    int solidCount = 0;
    for (const auto& e : exploded)
    {
        if (e->getTypeId() == DmLine::getClassTypeId())
        {
            ++lineCount;
        }
        if (e->getTypeId() == DmSolid::getClassTypeId())
        {
            ++solidCount;
        }
    }
    EXPECT_EQ(solidCount, 0);
    EXPECT_EQ(lineCount, 1);
}

TEST(TextLayoutTest, TrueTypeOutlinePickAndExplodeZeroSolids)
{
    DmFontManager fm;
    fm.initialize();
    IDmFont* arial = fm.requestFontByFile(QStringLiteral("arial.ttf"), 0, false);
    if (!arial)
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }

    DmTextLayoutStyle style = styleForFont(arial);
    TextData td;
    td.setTextString(QStringLiteral("AB"));
    td.setTextHeight(10.0);
    td.setTextMode(ETextMode::kTextLeft);
    td.setPosition(GePoint3d::kOrigin);

    const DmTextLayout layout = DmTextLayoutEngine::layoutSingleLine(td, style, {}, &fm);
    ASSERT_EQ(layout.glyphs().size(), 2u);
    ASSERT_FALSE(layout.bounds().isEmpty());

    // explodeStrokes 对 TTF 仅输出闭合轮廓 DmPolyline，绝不生成 DmSolid
    std::vector<std::unique_ptr<DmEntity>> exploded;
    layout.explodeStrokes(exploded);
    ASSERT_FALSE(exploded.empty());
    int polyCount = 0;
    int solidCount = 0;
    for (const auto& e : exploded)
    {
        if (e->getTypeId() == DmPolyline::getClassTypeId())
        {
            ++polyCount;
        }
        else if (e->getTypeId() == DmSolid::getClassTypeId())
        {
            ++solidCount;
        }
    }
    EXPECT_GT(polyCount, 0);
    EXPECT_EQ(solidCount, 0);

    // 精确轮廓内部点距离为 0.0
    const DmGlyph* glyphB = arial->findGlyph(U'B');
    ASSERT_NE(glyphB, nullptr);
    const GePoint3d hitWorld = layout.glyphs()[1].transform.apply(
        GePoint3d(glyphB->metrics().minX + 0.08 * glyphB->metrics().width,
                  0.5 * (glyphB->metrics().minY + glyphB->metrics().maxY),
                  0.0));
    EXPECT_EQ(layout.distanceToPoint(hitWorld), 0.0);
}
