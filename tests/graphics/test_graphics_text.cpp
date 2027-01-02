/// @file test_graphics_text.cpp
/// @brief 文字的 worldDraw：字形串（glyphRun）与字形变换（RENDER_PLAN.md 第 4.2.1 节）
///
/// 验证单行与多行文字输出 Slug 二次贝塞尔轮廓（GiFontKind::Outline）、宽度因子与倾斜角合成矩阵、
/// 零 DmSolid 闭合轮廓炸开、零分配精确拾取与扁平排版缓存的值类型/克隆隔离语义。
/// 用系统的 Arial（默认文字样式 Standard 用它）；没有 Arial 时跳过。

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

#include "DmDocument.h"
#include "DmFontManager.h"
#include "DmGlyph.h"
#include "DmLine.h"
#include "DmMText.h"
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

/// @brief 收集字形串：嵌套绘制展开，其余图元忽略
class GlyphCollector final : public IGiWorldDraw, public IGiGeometry, public IGiSubEntityTraits
{
public:
    std::vector<GiGlyphRun> runs;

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
    void triangles(std::span<const GePoint3d>, std::span<const std::uint32_t>) override {}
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

}  // namespace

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

TEST(GiTextTest, 文字排版内部对象脱离DmEntity与DmObject且所有权清晰)
{
    static_assert(!std::is_polymorphic_v<DmGlyph>);
    static_assert(!std::is_base_of_v<DmEntity, DmGlyph>);
    static_assert(!std::is_base_of_v<DmObject, DmGlyph>);
    static_assert(!std::is_base_of_v<MetaType, DmGlyph>);
    static_assert(!std::is_polymorphic_v<DmGlyphMetrics>);
    static_assert(!std::is_polymorphic_v<GiGlyphOutline>);
    static_assert(!std::is_polymorphic_v<DmLayoutDecoration>);
    static_assert(!std::is_polymorphic_v<DmTextLayout>);
    static_assert(!std::is_polymorphic_v<DmLayoutGlyph>);
    static_assert(!std::is_polymorphic_v<DmTextStyleRun>);
    static_assert(!std::is_polymorphic_v<DmLayoutLine>);
    static_assert(!std::is_base_of_v<DmEntity, DmTextLayout>);
    static_assert(!std::is_base_of_v<DmObject, DmTextLayout>);
    static_assert(!std::is_base_of_v<MetaType, DmTextLayout>);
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

    // 克隆带下划线且旋转的单行文字时，副本独立、包含装饰线且 explode 零 DmSolid
    DmText text(nullptr, TextData(GePoint3d(1.0, 2.0, 0.0), 2.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                                  QStringLiteral("%%uHi"), style, 30.0 * kDeg));
    text.setDocument(&doc);
    text.update();
    ASSERT_EQ(text.layout().decorations().size(), 1u);
    std::unique_ptr<DmEntity> textCopy(text.clone());
    ASSERT_NE(textCopy, nullptr);
    EXPECT_NE(textCopy.get(), &text);
    auto* textCopyTyped = static_cast<DmText*>(textCopy.get());
    EXPECT_EQ(textCopyTyped->layout().decorations().size(), 1u);
    EXPECT_NE(textCopyTyped->layout().decorations().data(), text.layout().decorations().data());
    std::vector<std::unique_ptr<DmEntity>> origParts;
    std::vector<std::unique_ptr<DmEntity>> copyParts;
    text.explode(origParts);
    textCopy->explode(copyParts);
    EXPECT_EQ(origParts.size(), copyParts.size());
    int solidCount = 0;
    int lineCount = 0;
    for (const auto& part : origParts)
    {
        if (part->getTypeId() == DmSolid::getClassTypeId())
        {
            ++solidCount;
        }
        else if (part->getTypeId() == DmLine::getClassTypeId())
        {
            ++lineCount;
        }
    }
    EXPECT_EQ(solidCount, 0);
    EXPECT_EQ(lineCount, 1);
}
