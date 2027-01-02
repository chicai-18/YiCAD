/// @file test_graphics_text.cpp
/// @brief 文字的 worldDraw：字形串（glyphRun）与字形变换（RENDER_PLAN.md 第 4.2.1 节）
///
/// 字形串只给出字体、字符码与每个字符的变换，字形几何由字体给出。验证的核心是：字形模板的笔画经
/// 字符的变换，正好落在字符自己的笔画上（字符的笔画副本仍在，捕捉与选择在用）。
/// 用系统的 Arial（默认文字样式 Standard 用它，TrueType 字形是三角形）；没有 Arial 时跳过。

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

#include "DmCharTemplate.h"
#include "DmChar.h"
#include "DmDocument.h"
#include "DmFont.h"
#include "DmFontList.h"
#include "DmFontManager.h"
#include "DmMText.h"
#include "DmMTextLine.h"
#include "DmMTextParagraph.h"
#include "DmMTextParser.h"
#include "DmObject.h"
#include "DmPolyline.h"
#include "DmSolid.h"
#include "DmText.h"
#include "DmTextLayout.h"
#include "DmTextStyleTable.h"
#include "GiTextDump.h"
#include "IDmFont.h"
#include "IGiFont.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"

namespace
{

constexpr double kDeg = 3.14159265358979323846 / 180.0;

DmFont* arial()
{
    return DMFONTLIST->requestFont(QStringLiteral("arial.ttf"), false);
}

/// @brief 实体里的 3 顶点实心三角形笔画，按顺序
std::vector<std::array<GePoint3d, 3>> trianglesOf(const std::vector<std::unique_ptr<DmEntity>>& strokes)
{
    std::vector<std::array<GePoint3d, 3>> out;
    for (const auto& e : strokes)
    {
        if (e && e->getTypeId() == DmSolid::getClassTypeId())
        {
            const auto* solid = static_cast<const DmSolid*>(e.get());
            if (solid->getData().getCornerSize() == 3)
            {
                out.push_back({ solid->getCorner(0), solid->getCorner(1), solid->getCorner(2) });
            }
        }
    }
    return out;
}

/// @brief 两组三角形逐点相同（相对容差）
void expectSameTriangles(const std::vector<std::array<GePoint3d, 3>>& actual,
                         const std::vector<std::array<GePoint3d, 3>>& expected)
{
    ASSERT_EQ(actual.size(), expected.size());
    for (std::size_t i = 0; i < actual.size(); ++i)
    {
        for (int k = 0; k < 3; ++k)
        {
            const double tol = 1.0e-9 * (1.0 + std::abs(expected[i][k].x) + std::abs(expected[i][k].y));
            EXPECT_NEAR(actual[i][k].x, expected[i][k].x, tol) << "三角形 " << i << " 顶点 " << k;
            EXPECT_NEAR(actual[i][k].y, expected[i][k].y, tol) << "三角形 " << i << " 顶点 " << k;
        }
    }
}

/// @brief 收集字形串：嵌套绘制展开，其余图元忽略
class GlyphCollector final : public IGiWorldDraw, public IGiGeometry, public IGiSubEntityTraits
{
public:
    std::vector<GiGlyphRun> runs;
    std::vector<std::array<GePoint3d, 3>> tris;  ///< 三角形图元（字形模板的笔画）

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
                  GiPolylineFlags) override {}
    void circle(const GePoint3d&, double) override {}
    void arc(const GePoint3d&, double, double, double) override {}
    void ellipseArc(const GePoint3d&, const GeVector3d&, double, double, double) override {}
    void nurbs(const GiNurbs&) override {}
    void fill(std::span<const GiLoop>, GiFillRule) override {}
    void triangles(std::span<const GePoint3d> vertices, std::span<const std::uint32_t> indices) override
    {
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            tris.push_back({ vertices[indices[i]], vertices[indices[i + 1]], vertices[indices[i + 2]] });
        }
    }
    void glyphRun(const GiGlyphRun& run) override { runs.push_back(run); }
    void image(const GiImage&) override {}
    void point(const GePoint3d&) override {}
    void ray(const GePoint3d&, const GeVector3d&) override {}
    void xline(const GePoint3d&, const GeVector3d&) override {}
    void draw(const IGiDrawable& drawable) override { drawable.worldDraw(*this); }
    void drawShared(const IGiDrawable&, const GiTransform&, const GiByBlockTraits&) override {}
    void pushTransform(const GiTransform&) override {}
    void popTransform() override {}
};

/// @brief 模板的三角形笔画（经模板自己的 worldDraw 取得）经变换
std::vector<std::array<GePoint3d, 3>> transformed(const DmCharTemplate& templ, const GiTransform& xf)
{
    GlyphCollector collector;
    templ.worldDraw(collector);
    std::vector<std::array<GePoint3d, 3>> out = collector.tris;
    for (auto& tri : out)
    {
        for (GePoint3d& p : tri)
        {
            p = xf.apply(p);
        }
    }
    return out;
}

/// @brief 字形串里的字符，连成一个字符串
QString codesOf(const std::vector<GiGlyphRun>& runs)
{
    QString s;
    for (const GiGlyphRun& run : runs)
    {
        for (const GiGlyph& g : run.glyphs)
        {
            s += QString::fromUcs4(&g.code, 1);
        }
    }
    return s;
}

/// @brief 字形串的字形经各自的变换，与实体的三角形笔画逐一对应
void expectGlyphsMatchStrokes(const DmEntity& text)
{
    GlyphCollector collector;
    text.worldDraw(collector);
    std::vector<std::array<GePoint3d, 3>> fromGlyphs;
    for (const GiGlyphRun& run : collector.runs)
    {
        ASSERT_NE(run.font, nullptr);
        for (const GiGlyph& g : run.glyphs)
        {
            const auto* templ = dynamic_cast<const DmCharTemplate*>(run.font->glyph(g.code));
            ASSERT_NE(templ, nullptr);
            for (const auto& tri : transformed(*templ, g.transform))
            {
                fromGlyphs.push_back(tri);
            }
        }
    }
    std::vector<std::unique_ptr<DmEntity>> exploded;
    text.explode(exploded);
    const auto strokes = trianglesOf(exploded);
    ASSERT_FALSE(strokes.empty());
    expectSameTriangles(fromGlyphs, strokes);
}

}  // namespace

TEST(GiTextTest, 字形变换把模板笔画映射到字符的笔画上)
{
    DmFont* font = arial();
    if (!font)
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    DmCharTemplate* templ = font->findLetter(QStringLiteral("A"));
    ASSERT_NE(templ, nullptr);

    // 不倾斜、宽度系数 1：模板原样复制；倾斜 15°、宽度系数 0.7：模板经切变
    for (const auto& [widthFactor, slash] : { std::pair{ 1.0, 0.0 }, std::pair{ 0.7, 15.0 * kDeg } })
    {
        std::unique_ptr<DmChar> c(templ->generateChar(widthFactor, slash));
        c->scale(GePoint3d::kOrigin, GeVector3d(2.5, 2.5, 1.0));
        c->rotate(GePoint3d(1.0, 1.0, 0.0), GeVector3d::polar(1.0, 30.0 * kDeg));
        c->mirror(GePoint3d::kOrigin, GePoint3d(1.0, 2.0, 0.0));
        c->move(GeVector3d(5.0, -3.0, 0.0));
        std::vector<std::unique_ptr<DmEntity>> exploded;
        c->explode(exploded);
        expectSameTriangles(transformed(*templ, c->getGlyphTransform()), trianglesOf(exploded));

        const IGiFont* glyphFont = nullptr;
        char32_t code = 0;
        ASSERT_TRUE(c->getGlyph(glyphFont, code));
        EXPECT_EQ(glyphFont, font);
        EXPECT_EQ(code, U'A');
        // 复制的字符带着变换
        std::unique_ptr<DmChar> copy = c->clone();
        EXPECT_EQ(copy->getGlyphTransform(), c->getGlyphTransform());
    }
}

TEST(GiTextTest, 单行文字是一个字形串)
{
    if (!DmFontManager::instance().requestFontByFile(QStringLiteral("arial.ttf"), 0, false))
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    DmDocument doc;
    DmText text(nullptr, TextData(GePoint3d(10.0, 5.0, 0.0), 2.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                                  QStringLiteral("AB C"), doc.getTextStyleTable()->getActive(), 20.0 * kDeg));
    text.setDocument(&doc);
    text.update();

    const std::string dump = giDumpGeometry(text);
    // 字符的画笔：颜色 ByBlock（取文字）、线宽 0、实线；空格没有字形
    EXPECT_EQ(dump.rfind("draw {\n"
                         "  color ByBlock\n"
                         "  lineweight 0\n"
                         "  linetype Continuous\n"
                         "  layer -\n"
                         "  ---\n"
                         "  glyphRun font=yes A@",
                         0),
              0u)
        << dump;
    GlyphCollector collector;
    text.worldDraw(collector);
    ASSERT_EQ(collector.runs.size(), 1u);
    EXPECT_EQ(codesOf(collector.runs), QStringLiteral("ABC"));
    ASSERT_NE(collector.runs[0].font, nullptr);
    EXPECT_EQ(collector.runs[0].font->fontKind(), GiFontKind::Outline);
    for (const GiGlyph& g : collector.runs[0].glyphs)
    {
        EXPECT_NE(collector.runs[0].font->glyphOutline(g.code), nullptr);
    }

    // 炸开 TrueType 单行文字仅输出闭合轮廓 DmPolyline，零 DmSolid（决策 D13）
    std::vector<std::unique_ptr<DmEntity>> exploded;
    text.explode(exploded);
    ASSERT_FALSE(exploded.empty());
    GeBox3d explodedBounds;
    int solidCount = 0;
    int polylineCount = 0;
    for (const auto& part : exploded)
    {
        ASSERT_NE(part, nullptr);
        if (part->getTypeId() == DmSolid::getClassTypeId())
        {
            ++solidCount;
        }
        else if (part->getTypeId() == DmPolyline::getClassTypeId())
        {
            ++polylineCount;
            EXPECT_TRUE(static_cast<const DmPolyline*>(part.get())->isClosed());
        }
        explodedBounds.merge(part->boundingBox());
    }
    EXPECT_EQ(solidCount, 0);
    EXPECT_GT(polylineCount, 0);
    EXPECT_NEAR(explodedBounds.minPoint().x, text.getMin().x, 1.0e-2);
    EXPECT_NEAR(explodedBounds.minPoint().y, text.getMin().y, 1.0e-2);
    EXPECT_NEAR(explodedBounds.maxPoint().x, text.getMax().x, 1.0e-2);
    EXPECT_NEAR(explodedBounds.maxPoint().y, text.getMax().y, 1.0e-2);

    // 零分配精确拾取：命中笔画内部返回 0，远离文字返回正有限距离或 DM_MAXDOUBLE
    const GePoint3d strokeSample = static_cast<const DmPolyline*>(exploded.front().get())->getVertexAt(0);
    EXPECT_LE(text.getDistanceToPoint(strokeSample), 1.0e-3);
    EXPECT_GT(text.getDistanceToPoint(text.getMax() + GeVector3d(10.0, 10.0, 0.0)), 1.0);
}

TEST(GiTextTest, 单行文字的宽度系数与倾斜角经字形变换表达)
{
    if (!DmFontManager::instance().requestFontByFile(QStringLiteral("arial.ttf"), 0, false))
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    constexpr double kHeight = 1.5;
    constexpr double kAngle = -35.0 * kDeg;
    constexpr double kWidthFactor = 0.6;
    constexpr double kSlash = 12.0 * kDeg;

    DmDocument doc;
    DmText text(nullptr, TextData(GePoint3d::kOrigin, kHeight, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                                  QStringLiteral("Wx"), doc.getTextStyleTable()->getActive(), kAngle));
    text.setDocument(&doc);
    text.setWidthFactor(kWidthFactor);
    text.setSlashAngle(kSlash);
    text.update();

    GlyphCollector collector;
    text.worldDraw(collector);
    ASSERT_EQ(collector.runs.size(), 1u);
    ASSERT_EQ(collector.runs[0].glyphs.size(), 2u);

    // 校验 D5 合成线性矩阵：R(kAngle) * [[H*wf, H*tan(slash)], [0, H]]
    const double ca = std::cos(kAngle);
    const double sa = std::sin(kAngle);
    const double sh = std::tan(kSlash);
    const double expA = ca * (kHeight * kWidthFactor);
    const double expB = sa * (kHeight * kWidthFactor);
    const double expC = ca * (kHeight * sh) - sa * kHeight;
    const double expD = sa * (kHeight * sh) + ca * kHeight;
    for (const GiGlyph& g : collector.runs[0].glyphs)
    {
        EXPECT_NEAR(g.transform.a(), expA, 1.0e-12);
        EXPECT_NEAR(g.transform.b(), expB, 1.0e-12);
        EXPECT_NEAR(g.transform.c(), expC, 1.0e-12);
        EXPECT_NEAR(g.transform.d(), expD, 1.0e-12);
    }

    // 炸开结果不含 DmSolid，且全部为闭合轮廓 DmPolyline
    std::vector<std::unique_ptr<DmEntity>> exploded;
    text.explode(exploded);
    ASSERT_FALSE(exploded.empty());
    for (const auto& part : exploded)
    {
        EXPECT_EQ(part->getTypeId(), DmPolyline::getClassTypeId());
        EXPECT_TRUE(static_cast<const DmPolyline*>(part.get())->isClosed());
    }
}

TEST(GiTextTest, 多行文字各段的字符连成字形串)
{
    if (!DmFontManager::instance().requestFontByFile(QStringLiteral("arial.ttf"), 0, false))
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    DmDocument doc;
    DmMText text(nullptr, MTextData(GePoint3d(10.0, 20.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                                    2.5 * 1.6, 50.0, QStringLiteral("AB\\PCD"), doc.getTextStyleTable()->getActive(),
                                    0.0));
    text.setDocument(&doc);
    text.update();

    GlyphCollector collector;
    text.worldDraw(collector);
    ASSERT_FALSE(collector.runs.empty());
    EXPECT_EQ(codesOf(collector.runs), QStringLiteral("ABCD"));
    for (const GiGlyphRun& run : collector.runs)
    {
        ASSERT_NE(run.font, nullptr);
        EXPECT_EQ(run.font->fontKind(), GiFontKind::Outline);
        for (const GiGlyph& g : run.glyphs)
        {
            EXPECT_NE(run.font->glyphOutline(g.code), nullptr);
        }
    }

    // 炸开 TrueType 多行文字仅输出闭合轮廓 DmPolyline，零 DmSolid（决策 D13）
    std::vector<std::unique_ptr<DmEntity>> exploded;
    text.explode(exploded);
    ASSERT_FALSE(exploded.empty());
    int solidCount = 0;
    int polylineCount = 0;
    for (const auto& part : exploded)
    {
        ASSERT_NE(part, nullptr);
        if (part->getTypeId() == DmSolid::getClassTypeId())
        {
            ++solidCount;
        }
        else if (part->getTypeId() == DmPolyline::getClassTypeId())
        {
            ++polylineCount;
            EXPECT_TRUE(static_cast<const DmPolyline*>(part.get())->isClosed());
        }
    }
    EXPECT_EQ(solidCount, 0);
    EXPECT_GT(polylineCount, 0);

    // 零分配精确拾取与插入点端点捕捉（修复 B9）
    const GePoint3d strokeSample = static_cast<const DmPolyline*>(exploded.front().get())->getVertexAt(0);
    EXPECT_LE(text.getDistanceToPoint(strokeSample), 1.0e-3);
    EXPECT_GT(text.getDistanceToPoint(text.getMax() + GeVector3d(10.0, 10.0, 0.0)), 1.0);
    double epDist = 0.0;
    const auto ep = text.getNearestEndpoint(GePoint3d(10.0, 20.0, 0.0), &epDist);
    ASSERT_TRUE(ep.has_value());
    EXPECT_NEAR(ep->x, 10.0, 1.0e-9);
    EXPECT_NEAR(ep->y, 20.0, 1.0e-9);
    EXPECT_NEAR(epDist, 0.0, 1.0e-9);
}

TEST(GiTextTest, 字符笔画惰性物化保持包围框装饰线克隆与拾取一致)
{
    DmFont* font = arial();
    if (!font)
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    DmCharTemplate* templ = font->findLetter(QStringLiteral("B"));
    ASSERT_NE(templ, nullptr);

    std::unique_ptr<DmChar> ch(templ->generateChar(0.8, 10.0 * kDeg));
    ch->addUnderline();
    ch->scale(GePoint3d::kOrigin, GeVector3d(2.0, 2.0, 1.0));
    ch->rotate(GePoint3d::kOrigin, GeVector3d::polar(1.0, 25.0 * kDeg));
    ch->move(GeVector3d(12.0, -4.0, 0.0));

    // 未调用 explode 前已有有效包围框
    const GePoint3d minBefore = ch->getMin();
    const GePoint3d maxBefore = ch->getMax();
    EXPECT_LE(minBefore.x, maxBefore.x);
    EXPECT_LE(minBefore.y, maxBefore.y);

    // 克隆后仍保留变换与装饰线，独立于原对象释放
    std::unique_ptr<DmChar> cloned = ch->clone();
    ASSERT_NE(cloned, nullptr);
    EXPECT_EQ(cloned->getGlyphTransform(), ch->getGlyphTransform());
    EXPECT_NE(cloned->getUnderline(), nullptr);
    EXPECT_NE(cloned->getUnderline(), ch->getUnderline());

    // 拾取（包围框中心附近）会按需物化笔画并返回有限距离
    const GePoint3d center = minBefore.midPoint(maxBefore);
    EXPECT_LT(ch->getDistanceToPoint(center), DM_MAXDOUBLE);

    // explode 产出的 3 顶点 DmSolid 笔画与模板经字形变换结果逐点一致，且包含装饰线
    std::vector<std::unique_ptr<DmEntity>> chParts;
    ch->explode(chParts);
    std::vector<std::unique_ptr<DmEntity>> clonedParts;
    cloned->explode(clonedParts);
    const auto strokes = trianglesOf(chParts);
    ASSERT_FALSE(strokes.empty());
    expectSameTriangles(transformed(*templ, ch->getGlyphTransform()), strokes);
    expectSameTriangles(transformed(*templ, cloned->getGlyphTransform()), trianglesOf(clonedParts));
    EXPECT_EQ(clonedParts.size(), chParts.size());

    // 旋转字符未物化时的包围框须与 explode 后子实体精确包围框一致
    std::unique_ptr<DmChar> rotated(templ->generateChar(1.0, 0.0));
    rotated->rotate(GePoint3d::kOrigin, GeVector3d::polar(1.0, 45.0 * kDeg));
    const GePoint3d rotMin = rotated->getMin();
    const GePoint3d rotMax = rotated->getMax();
    GeBox3d exactBox;
    std::vector<std::unique_ptr<DmEntity>> rotParts;
    rotated->explode(rotParts);
    for (const auto& sub : rotParts)
    {
        exactBox.merge(sub->boundingBox());
    }
    ASSERT_FALSE(exactBox.isEmpty());
    EXPECT_NEAR(rotMin.x, exactBox.minPoint().x, 1.0e-9);
    EXPECT_NEAR(rotMin.y, exactBox.minPoint().y, 1.0e-9);
    EXPECT_NEAR(rotMax.x, exactBox.maxPoint().x, 1.0e-9);
    EXPECT_NEAR(rotMax.y, exactBox.maxPoint().y, 1.0e-9);
}

TEST(GiTextTest, 文字排版内部对象脱离DmEntity与DmObject且所有权清晰)
{
    static_assert(std::is_base_of_v<IGiDrawable, DmCharTemplate>);
    static_assert(!std::is_base_of_v<DmEntity, DmCharTemplate>);
    static_assert(!std::is_base_of_v<DmObject, DmCharTemplate>);
    static_assert(!std::is_base_of_v<MetaType, DmCharTemplate>);

    static_assert(!std::is_polymorphic_v<DmChar>);
    static_assert(!std::is_base_of_v<DmEntity, DmChar>);
    static_assert(!std::is_base_of_v<DmObject, DmChar>);
    static_assert(!std::is_base_of_v<MetaType, DmChar>);
    static_assert(!std::is_base_of_v<IGiDrawable, DmChar>);

    static_assert(!std::is_polymorphic_v<DmMTextLine>);
    static_assert(!std::is_base_of_v<DmEntity, DmMTextLine>);
    static_assert(!std::is_base_of_v<DmObject, DmMTextLine>);
    static_assert(!std::is_base_of_v<MetaType, DmMTextLine>);
    static_assert(!std::is_base_of_v<IGiDrawable, DmMTextLine>);

    static_assert(!std::is_polymorphic_v<DmMTextParagraph>);
    static_assert(!std::is_base_of_v<DmEntity, DmMTextParagraph>);
    static_assert(!std::is_base_of_v<DmObject, DmMTextParagraph>);
    static_assert(!std::is_base_of_v<MetaType, DmMTextParagraph>);
    static_assert(!std::is_base_of_v<IGiDrawable, DmMTextParagraph>);

    static_assert(!std::is_polymorphic_v<DmTextLayout>);
    static_assert(!std::is_polymorphic_v<DmLayoutGlyph>);
    static_assert(!std::is_polymorphic_v<DmTextStyleRun>);
    static_assert(!std::is_polymorphic_v<DmLayoutLine>);
    static_assert(!std::is_base_of_v<DmEntity, DmTextLayout>);
    static_assert(!std::is_base_of_v<DmObject, DmTextLayout>);
    static_assert(!std::is_base_of_v<DmEntity, DmMTextAst>);

    if (!DmFontManager::instance().requestFontByFile(QStringLiteral("arial.ttf"), 0, false))
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    DmDocument doc;
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);

    // 验证多行文字扁平排版缓存与克隆隔离
    DmMText mtext(nullptr, MTextData(GePoint3d::kOrigin, 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                                     2.5 * 1.6, 50.0, QStringLiteral("AB\\PCD"), style, 0.0));
    mtext.setDocument(&doc);
    mtext.update();
    ASSERT_EQ(mtext.layout().lines().size(), 2u);
    ASSERT_EQ(mtext.layout().glyphs().size(), 4u);
    EXPECT_EQ(mtext.layout().glyphs()[0].paragraphIndex, 0u);
    EXPECT_EQ(mtext.layout().glyphs()[2].paragraphIndex, 1u);

    std::unique_ptr<DmEntity> mtextCopy(mtext.clone());
    ASSERT_NE(mtextCopy, nullptr);
    EXPECT_NE(mtextCopy.get(), &mtext);
    auto* mtextCopyTyped = static_cast<DmMText*>(mtextCopy.get());
    EXPECT_EQ(mtextCopyTyped->layout().glyphs().size(), mtext.layout().glyphs().size());
    EXPECT_NE(mtextCopyTyped->layout().glyphs().data(), mtext.layout().glyphs().data());

    // 独立验证尚未在 S6 删除的 DmCharStyle 值属性读写
    if (DmFont* font = arial())
    {
        if (DmCharTemplate* templ = font->findLetter(QStringLiteral("A")))
        {
            std::unique_ptr<DmChar> ch0(templ->generateChar(1.0, 0.0));
            const DmColor red(255, 0, 0);
            ch0->setColor(red);
            ch0->setLineWeight(DM::Width18);
            EXPECT_EQ(ch0->color(), red);
            EXPECT_EQ(ch0->lineWeight(), DM::Width18);
            EXPECT_EQ(ch0->style().color, red);
            EXPECT_EQ(ch0->style().lineWeight, DM::Width18);
        }
    }

    // 克隆单行文字时，副本独立且 explode 一致
    DmText text(nullptr, TextData(GePoint3d(1.0, 2.0, 0.0), 2.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                                  QStringLiteral("Hi"), style, 0.0));
    text.setDocument(&doc);
    text.update();
    std::unique_ptr<DmEntity> textCopy(text.clone());
    ASSERT_NE(textCopy, nullptr);
    EXPECT_NE(textCopy.get(), &text);
    std::vector<std::unique_ptr<DmEntity>> origParts;
    std::vector<std::unique_ptr<DmEntity>> copyParts;
    text.explode(origParts);
    textCopy->explode(copyParts);
    EXPECT_EQ(origParts.size(), copyParts.size());
}
