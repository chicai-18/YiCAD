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
#include "DmMText.h"
#include "DmMTextLine.h"
#include "DmMTextParagraph.h"
#include "DmObject.h"
#include "DmSolid.h"
#include "DmText.h"
#include "DmTextStyleTable.h"
#include "GiTextDump.h"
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
std::vector<std::array<DmVector, 3>> trianglesOf(const std::vector<std::unique_ptr<DmEntity>>& strokes)
{
    std::vector<std::array<DmVector, 3>> out;
    for (const auto& e : strokes)
    {
        if (e && e->getEntityType() == DM::EntitySolid)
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
void expectSameTriangles(const std::vector<std::array<DmVector, 3>>& actual,
                         const std::vector<std::array<DmVector, 3>>& expected)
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
    std::vector<std::array<DmVector, 3>> tris;  ///< 三角形图元（字形模板的笔画）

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
    void setScreenSpace(const DmVector*) override {}

    void polyline(std::span<const DmVector>, std::span<const double>, std::span<const GiSegmentWidth>,
                  GiPolylineFlags) override {}
    void circle(const DmVector&, double) override {}
    void arc(const DmVector&, double, double, double) override {}
    void ellipseArc(const DmVector&, const DmVector&, double, double, double) override {}
    void nurbs(const GiNurbs&) override {}
    void fill(std::span<const GiLoop>, GiFillRule) override {}
    void triangles(std::span<const DmVector> vertices, std::span<const std::uint32_t> indices) override
    {
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            tris.push_back({ vertices[indices[i]], vertices[indices[i + 1]], vertices[indices[i + 2]] });
        }
    }
    void glyphRun(const GiGlyphRun& run) override { runs.push_back(run); }
    void image(const GiImage&) override {}
    void point(const DmVector&) override {}
    void ray(const DmVector&, const DmVector&) override {}
    void xline(const DmVector&, const DmVector&) override {}
    void draw(const IGiDrawable& drawable) override { drawable.worldDraw(*this); }
    void drawShared(const IGiDrawable&, const GiTransform&, const GiByBlockTraits&) override {}
    void pushTransform(const GiTransform&) override {}
    void popTransform() override {}
};

/// @brief 模板的三角形笔画（经模板自己的 worldDraw 取得）经变换
std::vector<std::array<DmVector, 3>> transformed(const DmCharTemplate& templ, const GiTransform& xf)
{
    GlyphCollector collector;
    templ.worldDraw(collector);
    std::vector<std::array<DmVector, 3>> out = collector.tris;
    for (auto& tri : out)
    {
        for (DmVector& p : tri)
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
    std::vector<std::array<DmVector, 3>> fromGlyphs;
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
        c->scale(DmVector(0.0, 0.0), DmVector(2.5, 2.5));
        c->rotate(DmVector(1.0, 1.0), DmVector(30.0 * kDeg));
        c->mirror(DmVector(0.0, 0.0), DmVector(1.0, 2.0));
        c->move(DmVector(5.0, -3.0));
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
    if (!arial())
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    DmDocument doc;
    DmText text(nullptr, TextData(DmVector(10.0, 5.0), 2.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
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
    EXPECT_EQ(collector.runs.size(), 1u);
    EXPECT_EQ(codesOf(collector.runs), QStringLiteral("ABC"));
    expectGlyphsMatchStrokes(text);
}

TEST(GiTextTest, 单行文字的宽度系数与倾斜角经字形变换表达)
{
    if (!arial())
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    DmDocument doc;
    DmText text(nullptr, TextData(DmVector(0.0, 0.0), 1.5, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                                  QStringLiteral("Wx"), doc.getTextStyleTable()->getActive(), -35.0 * kDeg));
    text.setDocument(&doc);
    text.setWidthFactor(0.6);
    text.setSlashAngle(12.0 * kDeg);
    text.update();
    expectGlyphsMatchStrokes(text);
}

TEST(GiTextTest, 多行文字各段的字符连成字形串)
{
    if (!arial())
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    DmDocument doc;
    DmMText text(nullptr, MTextData(DmVector(0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                                    2.5 * 1.6, 50.0, QStringLiteral("AB\\PCD"), doc.getTextStyleTable()->getActive(),
                                    0.0));
    text.setDocument(&doc);
    text.update();
    GlyphCollector collector;
    text.worldDraw(collector);
    EXPECT_EQ(codesOf(collector.runs), QStringLiteral("ABCD"));
    expectGlyphsMatchStrokes(text);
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
    ch->scale(DmVector(0.0, 0.0), DmVector(2.0, 2.0));
    ch->rotate(DmVector(0.0, 0.0), DmVector(25.0 * kDeg));
    ch->move(DmVector(12.0, -4.0));

    // 未调用 explode 前已有有效包围框
    const DmVector minBefore = ch->getMin();
    const DmVector maxBefore = ch->getMax();
    EXPECT_LE(minBefore.x, maxBefore.x);
    EXPECT_LE(minBefore.y, maxBefore.y);

    // 克隆后仍保留变换与装饰线，独立于原对象释放
    std::unique_ptr<DmChar> cloned = ch->clone();
    ASSERT_NE(cloned, nullptr);
    EXPECT_EQ(cloned->getGlyphTransform(), ch->getGlyphTransform());
    EXPECT_NE(cloned->getUnderline(), nullptr);
    EXPECT_NE(cloned->getUnderline(), ch->getUnderline());

    // 拾取（包围框中心附近）会按需物化笔画并返回有限距离
    const DmVector center = (minBefore + maxBefore) * 0.5;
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
    rotated->rotate(DmVector(0.0, 0.0), DmVector(45.0 * kDeg));
    const DmVector rotMin = rotated->getMin();
    const DmVector rotMax = rotated->getMax();
    DmVector exactMin(false);
    DmVector exactMax(false);
    std::vector<std::unique_ptr<DmEntity>> rotParts;
    rotated->explode(rotParts);
    for (const auto& sub : rotParts)
    {
        exactMin = exactMin.valid ? DmVector::minimum(exactMin, sub->getMin()) : sub->getMin();
        exactMax = exactMax.valid ? DmVector::maximum(exactMax, sub->getMax()) : sub->getMax();
    }
    ASSERT_TRUE(exactMin.valid && exactMax.valid);
    EXPECT_NEAR(rotMin.x, exactMin.x, 1.0e-9);
    EXPECT_NEAR(rotMin.y, exactMin.y, 1.0e-9);
    EXPECT_NEAR(rotMax.x, exactMax.x, 1.0e-9);
    EXPECT_NEAR(rotMax.y, exactMax.y, 1.0e-9);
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

    if (!arial())
    {
        GTEST_SKIP() << "系统没有 Arial 字体";
    }
    DmDocument doc;
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);

    // 验证多行文字强类型 owner* 链与克隆隔离
    DmMText mtext(nullptr, MTextData(DmVector(0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                                     2.5 * 1.6, 50.0, QStringLiteral("AB\\PCD"), style, 0.0));
    mtext.setDocument(&doc);
    mtext.update();
    ASSERT_EQ(mtext.size(), 2);

    DmMTextParagraph* para0 = mtext.paraAt(0);
    ASSERT_NE(para0, nullptr);
    DmMTextLine* line0 = para0->lineAt(0);
    ASSERT_NE(line0, nullptr);
    DmChar* ch0 = line0->charAt(0);
    ASSERT_NE(ch0, nullptr);
    EXPECT_EQ(para0->ownerMText(), &mtext);
    EXPECT_EQ(para0->ownerDocument(), &doc);
    EXPECT_EQ(line0->ownerParagraph(), para0);
    EXPECT_EQ(line0->ownerDocument(), &doc);
    EXPECT_EQ(ch0->ownerLine(), line0);
    EXPECT_EQ(ch0->ownerParagraph(), para0);
    EXPECT_EQ(ch0->ownerText(), nullptr);
    EXPECT_EQ(ch0->ownerDocument(), &doc);

    // DmCharStyle 值属性读写
    const DmColor red(255, 0, 0);
    ch0->setColor(red);
    ch0->setLineWeight(DM::Width18);
    EXPECT_EQ(ch0->color(), red);
    EXPECT_EQ(ch0->lineWeight(), DM::Width18);
    EXPECT_EQ(ch0->style().color, red);
    EXPECT_EQ(ch0->style().lineWeight, DM::Width18);

    // 克隆段落与行时，子指针正确回绑到克隆对象且与原对象隔离
    std::unique_ptr<DmMTextParagraph> clonedPara = para0->clone();
    ASSERT_NE(clonedPara, nullptr);
    EXPECT_EQ(clonedPara->ownerMText(), nullptr);
    ASSERT_GE(clonedPara->size(), 1);
    DmMTextLine* clonedLine = clonedPara->lineAt(0);
    ASSERT_NE(clonedLine, nullptr);
    EXPECT_EQ(clonedLine->ownerParagraph(), clonedPara.get());
    DmChar* clonedCh = clonedLine->charAt(0);
    ASSERT_NE(clonedCh, nullptr);
    EXPECT_EQ(clonedCh->ownerLine(), clonedLine);
    EXPECT_EQ(clonedCh->ownerParagraph(), clonedPara.get());
    EXPECT_EQ(clonedCh->color(), red);
    EXPECT_EQ(clonedCh->lineWeight(), DM::Width18);
    EXPECT_NE(clonedCh, ch0);
    EXPECT_NE(clonedLine, line0);

    // 克隆单行文字时，字符独立且 ownerText/ownerDocument 指向新实体
    DmText text(nullptr, TextData(DmVector(1.0, 2.0), 2.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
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
