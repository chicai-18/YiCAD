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

/// @file test_render_slug.cpp
/// @brief Slug GPU 二次贝塞尔曲线渲染管线全链路像素验收测试（GL llvmpipe 与 Vulkan lavapipe 共用）

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

#include <QColor>
#include <QDir>
#include <QImage>
#include <QString>

#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmColor.h"
#include "DmCustomEntity.h"
#include "DmDocument.h"
#include "DmEntityGroup.h"
#include "DmFontManager.h"
#include "DmHatch.h"
#include "DmLine.h"
#include "DmPattern.h"
#include "DmRegion.h"
#include "DmSolid.h"
#include "EntityTable.h"
#include "GeBox3d.h"
#include "GePoint3d.h"
#include "GiGlyphOutline.h"
#include "GiTransform.h"
#include "GsModel.h"
#include "GsTypes.h"
#include "GuiDocumentView.h"
#include "GuiOverlayPrimitive.h"
#include "IDmFont.h"
#include "IGiFont.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"
#include "RenderHarness.h"
#include "Transaction.h"

namespace
{
using yicad_test::RenderRequest;
using yicad_test::RenderScene;

constexpr double kPi = 3.14159265358979323846;

void inTransaction(DmDocument& document, const std::function<void()>& change)
{
    Transaction t("slug_test", &document);
    t.start();
    change();
    t.commit();
}

void saveSlugOutput(const QString& name, const QImage& image)
{
    const QString path = QStringLiteral(YICAD_RENDER_OUTPUT_DIR "/slug_%1.png").arg(name);
    QDir().mkpath(QStringLiteral(YICAD_RENDER_OUTPUT_DIR));
    image.save(path);
}

int colorDelta(QRgb a, QRgb b)
{
    return std::max({std::abs(qRed(a) - qRed(b)),
                     std::abs(qGreen(a) - qGreen(b)),
                     std::abs(qBlue(a) - qBlue(b))});
}

/// @brief 像素颜色是否偏向目标色（通道差小于容差）
bool colorNear(QRgb actual, QRgb expected, int tol = 18)
{
    return colorDelta(actual, expected) <= tol;
}

/// @brief 像素与背景是否有明显差别
bool isDrawn(QRgb actual, QRgb background, int tol = 18)
{
    return colorDelta(actual, background) > tol;
}

/// @brief (cx, cy) 周围 radius 像素内是否存在与背景有明显差别的像素（兼容像素边界光栅化）
bool isDrawnNear(const QImage& img, int cx, int cy, int radius, QRgb background, int tol = 18)
{
    for (int dy = -radius; dy <= radius; ++dy)
    {
        for (int dx = -radius; dx <= radius; ++dx)
        {
            const int x = cx + dx;
            const int y = cy + dy;
            if (x >= 0 && y >= 0 && x < img.width() && y < img.height()
                && isDrawn(img.pixel(x, y), background, tol))
            {
                return true;
            }
        }
    }
    return false;
}

/// @brief 构造闭合矩形二次贝塞尔轮廓环（ccw = true 逆时针，false 顺时针）
GiQuadContour makeRectContour(double x0, double y0, double x1, double y1, bool ccw)
{
    const std::array<GePoint3d, 4> pts = ccw
        ? std::array<GePoint3d, 4>{GePoint3d(x0, y0), GePoint3d(x1, y0), GePoint3d(x1, y1), GePoint3d(x0, y1)}
        : std::array<GePoint3d, 4>{GePoint3d(x0, y0), GePoint3d(x0, y1), GePoint3d(x1, y1), GePoint3d(x1, y0)};
    GiQuadContour contour;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const GePoint3d& a = pts[i];
        const GePoint3d& b = pts[(i + 1) % 4];
        contour.curves.push_back(GiQuadBezier{a, a.midPoint(b), b});
    }
    return contour;
}

/// @brief 构造旋转矩形轮廓环（用于 45° 倾斜直边 xCov/yCov 同号强化测试）
GiQuadContour makeDiamondContour(double cx, double cy, double r, bool ccw)
{
    const std::array<GePoint3d, 4> pts = ccw
        ? std::array<GePoint3d, 4>{GePoint3d(cx, cy - r), GePoint3d(cx + r, cy), GePoint3d(cx, cy + r), GePoint3d(cx - r, cy)}
        : std::array<GePoint3d, 4>{GePoint3d(cx, cy - r), GePoint3d(cx - r, cy), GePoint3d(cx, cy + r), GePoint3d(cx + r, cy)};
    GiQuadContour contour;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const GePoint3d& a = pts[i];
        const GePoint3d& b = pts[(i + 1) % 4];
        contour.curves.push_back(GiQuadBezier{a, a.midPoint(b), b});
    }
    return contour;
}

/// @brief 构造 8 段有理近似的二次贝塞尔圆环轮廓
GiQuadContour makeCircleContour(double cx, double cy, double r, bool ccw)
{
    constexpr int kSegs = 8;
    const double step = (ccw ? 1.0 : -1.0) * (2.0 * kPi / kSegs);
    const double ctrlRadius = r / std::cos(0.5 * std::fabs(step));
    GiQuadContour contour;
    for (int i = 0; i < kSegs; ++i)
    {
        const double a0 = i * step;
        const double a1 = (i + 1) * step;
        const double am = 0.5 * (a0 + a1);
        const GePoint3d p0(cx + r * std::cos(a0), cy + r * std::sin(a0));
        const GePoint3d p1(cx + ctrlRadius * std::cos(am), cy + ctrlRadius * std::sin(am));
        const GePoint3d p2(cx + r * std::cos(a1), cy + r * std::sin(a1));
        contour.curves.push_back(GiQuadBezier{p0, p1, p2});
    }
    return contour;
}

/// @brief 将轮廓集边界计算写入 outline
void finalizeOutlineBounds(GiGlyphOutline& outline)
{
    GeBox3d box;
    for (const GiQuadContour& contour : outline.contours)
    {
        for (const GiQuadBezier& c : contour.curves)
        {
            box.addPoint(c.p0);
            box.addPoint(c.p1);
            box.addPoint(c.p2);
        }
    }
    if (!box.isEmpty())
    {
        outline.minX = box.minPoint().x;
        outline.minY = box.minPoint().y;
        outline.maxX = box.maxPoint().x;
        outline.maxY = box.maxPoint().y;
    }
}

/// @brief 测试专用合成 Outline 字体（零外部商业字体依赖，严格可控几何轮廓）
class SyntheticOutlineFont final : public IGiFont
{
public:
    SyntheticOutlineFont()
        : m_cacheId(IDmFont::nextCacheId())
    {
    }

    std::uint64_t fontCacheId() const noexcept override { return m_cacheId; }
    GiFontKind fontKind() const noexcept override { return GiFontKind::Outline; }
    const IGiDrawable* glyph(char32_t) const override { return nullptr; }

    const GiGlyphOutline* glyphOutline(char32_t code) const override
    {
        auto it = m_outlines.find(code);
        return it == m_outlines.end() ? nullptr : &it->second;
    }

    bool glyphExtent(char32_t code, double& minX, double& maxX) const override
    {
        auto it = m_outlines.find(code);
        if (it == m_outlines.end() || it->second.empty())
        {
            return false;
        }
        minX = it->second.minX;
        maxX = it->second.maxX;
        return true;
    }

    void setGlyph(char32_t code, GiGlyphOutline outline)
    {
        finalizeOutlineBounds(outline);
        m_outlines[code] = std::move(outline);
    }

private:
    std::uint64_t m_cacheId = 0;
    std::unordered_map<char32_t, GiGlyphOutline> m_outlines;
};

/// @brief 测试专用 Slug 字形自定义实体（仅编入 test_render）
class SlugTestGlyphEntity final : public DmCustomEntity
{
    TYPESYSTEM_HEADER();

public:
    SlugTestGlyphEntity() = default;

    explicit SlugTestGlyphEntity(GiGlyphRun run, const DmColor& color = DmColor(255, 255, 255))
        : m_run(std::move(run))
    {
        setPen(DmPen(color, DM::Width00));
        update();
    }

    DmEntity* clone() const override
    {
        auto* copy = new SlugTestGlyphEntity(*this);
        copy->resetId();
        return copy;
    }

    void setRun(GiGlyphRun run)
    {
        m_run = std::move(run);
        update();
    }

    void worldDraw(IGiWorldDraw& wd) const override
    {
        wd.geometry().glyphRun(m_run);
    }

    void calculateBorders() override
    {
        m_bounds.reset();
        if (!m_run.font || m_run.glyphs.empty())
        {
            return;
        }
        for (const GiGlyph& g : m_run.glyphs)
        {
            if (const GiGlyphOutline* outline = m_run.font->glyphOutline(g.code))
            {
                if (!outline->empty())
                {
                    m_bounds.addPoint(g.transform.apply(GePoint3d(outline->minX, outline->minY)));
                    m_bounds.addPoint(g.transform.apply(GePoint3d(outline->maxX, outline->minY)));
                    m_bounds.addPoint(g.transform.apply(GePoint3d(outline->maxX, outline->maxY)));
                    m_bounds.addPoint(g.transform.apply(GePoint3d(outline->minX, outline->maxY)));
                    continue;
                }
            }
            m_bounds.addPoint(g.transform.apply(GePoint3d(0.0, 0.0)));
            m_bounds.addPoint(g.transform.apply(GePoint3d(1.0, 1.0)));
        }
    }

    bool transformBy(const GeMatrix3d& xform) override
    {
        if (!isValidTransform(xform))
        {
            return false;
        }
        const GiTransform tx = GiTransform::fromGeMatrix3d(xform);
        for (GiGlyph& g : m_run.glyphs)
        {
            g.transform = tx * g.transform;
        }
        update();
        return true;
    }

    void saveData(IDmFiler&) const override {}
    bool restoreData(IDmFiler&, std::uint32_t) override { return true; }

private:
    GiGlyphRun m_run;
};

TYPESYSTEM_SOURCE_NAMED(SlugTestGlyphEntity, DmCustomEntity, "ext.test.SlugGlyph", 1)

/// @brief 构造空白离屏测试场景（复用 colors.dxf 后清空全部实体）
struct SlugScene
{
    RenderScene scene{[] {
        RenderRequest r;
        r.drawing = QStringLiteral("colors.dxf");
        r.width = 512;
        r.height = 512;
        return r;
    }()};

    SlugScene()
    {
        DmDocument& doc = scene.document();
        std::vector<DmEntity*> all;
        for (DmEntity* e : *doc.activeSpace())
        {
            all.push_back(e);
        }
        inTransaction(doc, [&]() {
            for (DmEntity* e : all)
            {
                doc.activeSpace()->remove(e);
            }
        });
        scene.view().setGridOn(false);
        scene.view().setBackground(QColor(20, 20, 20));
    }

    template <typename T>
    T* add(T* entity)
    {
        // DmEntity::setDocument() 会将画笔重置为文档当前画笔，因此先保留并恢复调用方设置的画笔
        const DmPen savedPen = entity->getPen(false);
        entity->setDocument(&scene.document());
        if (savedPen.isValid())
        {
            entity->setPen(savedPen);
        }
        entity->update();
        inTransaction(scene.document(), [&]() { scene.document().activeSpace()->add(entity); });
        return entity;
    }

    void remove(DmEntity* entity)
    {
        inTransaction(scene.document(), [&]() { scene.document().activeSpace()->remove(entity); });
    }

    /// @brief 世界坐标 -> 图像像素坐标（中心为 viewCenter）
    QPoint toPixel(const GePoint3d& world, const GePoint3d& center, double wpp)
    {
        const int x = static_cast<int>(std::lround(scene.view().width() * 0.5 + (world.x - center.x) / wpp));
        const int y = static_cast<int>(std::lround(scene.view().height() * 0.5 - (world.y - center.y) / wpp));
        return QPoint(x, y);
    }
};

/// @brief 构造仿射字形变换：先横向缩放 wf，再水平切变 theta（弧度），再缩放 H 并旋转/平移
GiTransform makeGlyphTransform(double height, double widthFactor, double slashAngleRad,
                               double rotAngleRad, double tx, double ty)
{
    const double a = height * widthFactor;
    const double c = height * std::tan(slashAngleRad);
    const double d = height;
    const GiTransform local(a, 0.0, c, d, 0.0, 0.0);
    const double cs = std::cos(rotAngleRad);
    const double sn = std::sin(rotAngleRad);
    const GiTransform rotMove(cs, sn, -sn, cs, tx, ty);
    return rotMove * local;
}

/// @brief 添加实心填充矩形（作为遮挡/被遮挡测试的 DmHatch）
DmHatch* addSolidHatchRect(SlugScene& s, double x0, double y0, double x1, double y1, const DmColor& color)
{
    auto boundary = std::make_shared<DmEntityGroup>(true);
    boundary->addEntity(new DmLine(GePoint3d(x0, y0, 0.0), GePoint3d(x1, y0, 0.0)));
    boundary->addEntity(new DmLine(GePoint3d(x1, y0, 0.0), GePoint3d(x1, y1, 0.0)));
    boundary->addEntity(new DmLine(GePoint3d(x1, y1, 0.0), GePoint3d(x0, y1, 0.0)));
    boundary->addEntity(new DmLine(GePoint3d(x0, y1, 0.0), GePoint3d(x0, y0, 0.0)));
    HatchData data(true, 1.0, 0.0, nullptr);
    data.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(boundary, {})));
    auto* hatch = new DmHatch(nullptr, data);
    hatch->setPen(DmPen(color, DM::Width00));
    return s.add(hatch);
}

/// @brief 尝试通过 DmFontManager 获取真实系统 TrueType 字体
IDmFont* findSystemFont(std::initializer_list<const char*> candidates)
{
    DmFontManager& fm = DmFontManager::instance();
    fm.initialize();
    for (const char* name : candidates)
    {
        if (IDmFont* f = fm.requestFontByFile(QString::fromUtf8(name), 0, false))
        {
            return f;
        }
        if (IDmFont* f = fm.requestSystemFont(QString::fromUtf8(name), false, false, false))
        {
            return f;
        }
    }
    return nullptr;
}

/// @brief 统计图像中某个矩形区域内非背景像素的半透明过渡像素数
int countAntiAliasedPixels(const QImage& img, QRgb bg, QRgb fg, int x0, int y0, int x1, int y1)
{
    int count = 0;
    const int cx0 = std::max(0, x0);
    const int cy0 = std::max(0, y0);
    const int cx1 = std::min(img.width(), x1);
    const int cy1 = std::min(img.height(), y1);
    for (int y = cy0; y < cy1; ++y)
    {
        for (int x = cx0; x < cx1; ++x)
        {
            const QRgb p = img.pixel(x, y);
            if (isDrawn(p, bg, 12) && !colorNear(p, fg, 12))
            {
                ++count;
            }
        }
    }
    return count;
}

}  // namespace

TEST(RenderSlugTest, 正常字号与100倍放大曲线光滑无折线)
{
    SyntheticOutlineFont font;
    GiGlyphOutline ring;
    ring.contours.push_back(makeCircleContour(0.5, 0.5, 0.45, true));
    ring.contours.push_back(makeCircleContour(0.5, 0.5, 0.25, false));
    font.setGlyph(U'O', ring);

    SlugScene s;
    ASSERT_TRUE(s.scene.error().isEmpty()) << s.scene.error().toStdString();

    GiGlyphRun run;
    run.font = &font;
    run.glyphs.push_back({U'O', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 0.0, 0.0)});
    s.add(new SlugTestGlyphEntity(run, DmColor(255, 255, 255)));

    // 1. 正常字号（字高 10 单位 -> 40 px，wpp = 0.25）
    const GePoint3d center(5.0, 5.0);
    s.scene.view().setView(center, 0.25);
    const QImage normal = s.scene.grab();
    saveSlugOutput(QStringLiteral("zoom_normal"), normal);
    const QRgb bg = normal.pixel(0, 0);
    const QRgb fg = qRgb(255, 255, 255);
    // 圆环正右中点着色、孔心为背景
    EXPECT_TRUE(colorNear(normal.pixel(s.toPixel(GePoint3d(8.5, 5.0), center, 0.25)), fg));
    EXPECT_FALSE(isDrawn(normal.pixel(s.toPixel(GePoint3d(5.0, 5.0), center, 0.25)), bg));

    // 2. 放大 100 倍（wpp = 0.0025，字高 4000 px），聚焦外环右上 45° 弧段
    const double arcAngle = kPi * 0.25;
    const GePoint3d arcPt(5.0 + 4.5 * std::cos(arcAngle), 5.0 + 4.5 * std::sin(arcAngle));
    s.scene.view().setView(arcPt, 0.0025);
    const QImage zoomed = s.scene.grab();
    saveSlugOutput(QStringLiteral("zoom_100x"), zoomed);
    const QPoint cPx(zoomed.width() / 2, zoomed.height() / 2);
    // 沿径向朝内偏 20 px 必全白，朝外偏 20 px 必为背景
    EXPECT_TRUE(colorNear(zoomed.pixel(cPx.x() - 20, cPx.y() + 20), fg));
    EXPECT_FALSE(isDrawn(zoomed.pixel(cPx.x() + 20, cPx.y() - 20), bg));
    // 曲边存在连续抗锯齿过渡像素
    EXPECT_GT(countAntiAliasedPixels(zoomed, bg, fg, 0, 0, zoomed.width(), zoomed.height()), 50);

    // 3. 若系统存在 Arial，进一步验证真实 TrueType 'O' 与 'S' 在 100x 放大下光滑无折线
    if (IDmFont* arial = findSystemFont({"arial.ttf", "Arial"}))
    {
        GiGlyphRun realRun;
        realRun.font = arial;
        realRun.glyphs.push_back({U'O', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 20.0, 0.0)});
        realRun.glyphs.push_back({U'S', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 32.0, 0.0)});
        s.add(new SlugTestGlyphEntity(realRun, DmColor(0, 255, 180)));
        s.scene.view().setView(GePoint3d(30.0, 5.0), 0.1);
        const QImage realImg = s.scene.grab();
        saveSlugOutput(QStringLiteral("real_arial_os"), realImg);
        EXPECT_GT(countAntiAliasedPixels(realImg, bg, qRgb(0, 255, 180), 0, 0, realImg.width(), realImg.height()), 100);
    }
}

TEST(RenderSlugTest, 绕数规则_CCW_CW_孔洞_自交十字与45度边同号强化)
{
    SyntheticOutlineFont font;

    // 1. CCW 矩形 vs CW 矩形
    GiGlyphOutline rectCCW;
    rectCCW.contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, true));
    font.setGlyph(U'1', rectCCW);

    GiGlyphOutline rectCW;
    rectCW.contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, false));
    font.setGlyph(U'2', rectCW);

    // 2. 外 CW + 内 CCW 带孔方环
    GiGlyphOutline holeRing;
    holeRing.contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, false));
    holeRing.contours.push_back(makeRectContour(0.3, 0.3, 0.7, 0.7, true));
    font.setGlyph(U'3', holeRing);

    // 3. 自交十字：两条同向 CCW 重叠矩形，中心交叉区绕数为 2（Non-Zero 应实心无白洞）
    GiGlyphOutline selfCross;
    selfCross.contours.push_back(makeRectContour(0.0, 0.35, 1.0, 0.65, true));
    selfCross.contours.push_back(makeRectContour(0.35, 0.0, 0.65, 1.0, true));
    font.setGlyph(U'4', selfCross);

    // 4. 45° 菱形（用于核查 xCov 与 yCov 在斜边上同号强化而非抵消）
    GiGlyphOutline diamond;
    diamond.contours.push_back(makeDiamondContour(0.5, 0.5, 0.45, true));
    font.setGlyph(U'5', diamond);

    SlugScene s;
    ASSERT_TRUE(s.scene.error().isEmpty()) << s.scene.error().toStdString();
    const GePoint3d center(5.0, 5.0);
    const double wpp = 0.05;
    const QRgb bg = qRgb(20, 20, 20);
    const QRgb fg = qRgb(255, 220, 40);

    // CCW 与 CW 闭合矩形逐像素一致
    GiGlyphRun rCCW;
    rCCW.font = &font;
    rCCW.glyphs.push_back({U'1', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 0.0, 0.0)});
    auto* eCCW = s.add(new SlugTestGlyphEntity(rCCW, DmColor(255, 220, 40)));
    s.scene.view().setView(center, wpp);
    const QImage imgCCW = s.scene.grab();
    EXPECT_TRUE(colorNear(imgCCW.pixel(s.toPixel(center, center, wpp)), fg));

    s.remove(eCCW);
    GiGlyphRun rCW;
    rCW.font = &font;
    rCW.glyphs.push_back({U'2', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 0.0, 0.0)});
    auto* eCW = s.add(new SlugTestGlyphEntity(rCW, DmColor(255, 220, 40)));
    const QImage imgCW = s.scene.grab();
    yicad_test::expectIdenticalImage(QStringLiteral("slug_ccw_cw_rect"), imgCCW, imgCW);

    // 带孔方环：边框着色，孔心为空
    s.remove(eCW);
    GiGlyphRun rHole;
    rHole.font = &font;
    rHole.glyphs.push_back({U'3', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 0.0, 0.0)});
    auto* eHole = s.add(new SlugTestGlyphEntity(rHole, DmColor(255, 220, 40)));
    const QImage imgHole = s.scene.grab();
    saveSlugOutput(QStringLiteral("hole_ring"), imgHole);
    EXPECT_TRUE(colorNear(imgHole.pixel(s.toPixel(GePoint3d(1.5, 5.0), center, wpp)), fg));
    EXPECT_FALSE(isDrawn(imgHole.pixel(s.toPixel(GePoint3d(5.0, 5.0), center, wpp)), bg));

    // 自交十字：中心交叉区绕数为 2，必须 100% 实心着色（绝无偶奇白洞）
    s.remove(eHole);
    GiGlyphRun rCross;
    rCross.font = &font;
    rCross.glyphs.push_back({U'4', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 0.0, 0.0)});
    auto* eCross = s.add(new SlugTestGlyphEntity(rCross, DmColor(255, 220, 40)));
    const QImage imgCross = s.scene.grab();
    saveSlugOutput(QStringLiteral("self_intersect_cross"), imgCross);
    EXPECT_TRUE(colorNear(imgCross.pixel(s.toPixel(GePoint3d(5.0, 5.0), center, wpp)), fg))
        << "自交十字正交中心绕数为 2，Non-Zero 必须实心填充";
    EXPECT_TRUE(colorNear(imgCross.pixel(s.toPixel(GePoint3d(1.5, 5.0), center, wpp)), fg));
    EXPECT_TRUE(colorNear(imgCross.pixel(s.toPixel(GePoint3d(5.0, 1.5), center, wpp)), fg));
    EXPECT_FALSE(isDrawn(imgCross.pixel(s.toPixel(GePoint3d(1.5, 1.5), center, wpp)), bg));

    // 45° 菱形斜边：验证 xCov 与 yCov 同号强化（斜边两侧抗锯齿亮度平滑，中心饱满）
    s.remove(eCross);
    GiGlyphRun rDia;
    rDia.font = &font;
    rDia.glyphs.push_back({U'5', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 0.0, 0.0)});
    s.add(new SlugTestGlyphEntity(rDia, DmColor(255, 220, 40)));
    const QImage imgDia = s.scene.grab();
    saveSlugOutput(QStringLiteral("diamond_45deg"), imgDia);
    EXPECT_TRUE(colorNear(imgDia.pixel(s.toPixel(GePoint3d(5.0, 5.0), center, wpp)), fg));
    EXPECT_GT(countAntiAliasedPixels(imgDia, bg, fg, 0, 0, imgDia.width(), imgDia.height()), 100);
    // 斜边上理论中点像素应达到约 50% 覆盖率（若 xCov/yCov 反号则会抵消成黑洞）
    const QPoint midEdge = s.toPixel(GePoint3d(7.25, 7.25), center, wpp);
    EXPECT_GT(qRed(imgDia.pixel(midEdge)), 90) << "45° 斜边中点 xCov/yCov 必须同号强化，不得抵消";
}

TEST(RenderSlugTest, 极端宽度因子与倾斜角组合_镜像与旋转)
{
    SyntheticOutlineFont font;
    GiGlyphOutline box;
    box.contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, true));
    font.setGlyph(U'R', box);

    struct Case
    {
        double widthFactor;
        double slashDeg;
        double rotDeg;
        bool mirrorX;
    };
    const std::vector<Case> cases = {
        {0.3, -60.0, 0.0, false},
        {0.3, 45.0, 0.0, false},
        {2.5, -60.0, 0.0, false},
        {2.5, 45.0, 0.0, false},
        {1.0, 30.0, 37.0, false},
        {1.5, -25.0, 0.0, true},
    };

    const QRgb bg = qRgb(20, 20, 20);
    const QRgb fg = qRgb(80, 220, 255);

    for (std::size_t i = 0; i < cases.size(); ++i)
    {
        const Case& c = cases[i];
        SlugScene s;
        ASSERT_TRUE(s.scene.error().isEmpty()) << s.scene.error().toStdString();

        const double H = 10.0;
        const double wf = c.mirrorX ? -c.widthFactor : c.widthFactor;
        const double slashRad = c.slashDeg * kPi / 180.0;
        const double rotRad = c.rotDeg * kPi / 180.0;
        const GiTransform xf = makeGlyphTransform(H, wf, slashRad, rotRad, 0.0, 0.0);

        GiGlyphRun run;
        run.font = &font;
        run.glyphs.push_back({U'R', xf});
        s.add(new SlugTestGlyphEntity(run, DmColor(80, 220, 255)));

        const GePoint3d pCenter = xf.apply(GePoint3d(0.5, 0.5));
        const GePoint3d pOutLeft = xf.apply(GePoint3d(-0.35, 0.5));
        const GePoint3d pOutRight = xf.apply(GePoint3d(1.35, 0.5));
        const GePoint3d pOutTop = xf.apply(GePoint3d(0.5, 1.35));

        const double wpp = 0.12;
        s.scene.view().setView(pCenter, wpp);
        const QImage img = s.scene.grab();
        saveSlugOutput(QStringLiteral("affine_%1").arg(i), img);

        EXPECT_TRUE(colorNear(img.pixel(s.toPixel(pCenter, pCenter, wpp)), fg))
            << "case " << i << " wf=" << c.widthFactor << " slash=" << c.slashDeg;
        EXPECT_FALSE(isDrawn(img.pixel(s.toPixel(pOutLeft, pCenter, wpp)), bg)) << "case " << i;
        EXPECT_FALSE(isDrawn(img.pixel(s.toPixel(pOutRight, pCenter, wpp)), bg)) << "case " << i;
        EXPECT_FALSE(isDrawn(img.pixel(s.toPixel(pOutTop, pCenter, wpp)), bg)) << "case " << i;
    }
}

TEST(RenderSlugTest, 与Hatch和Line互相遮挡的深度与同分块绘图次序)
{
    SyntheticOutlineFont font;
    GiGlyphOutline rect;
    rect.contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, true));
    font.setGlyph(U'B', rect);

    SlugScene s;
    ASSERT_TRUE(s.scene.error().isEmpty()) << s.scene.error().toStdString();

    // 添加顺序决定绘图次序：Hatch(红,低) < TextA(绿,中低) < TextB(蓝,中高) < HatchTop(黄,高)
    addSolidHatchRect(s, 0.0, 0.0, 40.0, 40.0, DmColor(220, 40, 40));

    GiGlyphRun runA;
    runA.font = &font;
    runA.glyphs.push_back({U'B', makeGlyphTransform(20.0, 1.0, 0.0, 0.0, 5.0, 10.0)});
    s.add(new SlugTestGlyphEntity(runA, DmColor(40, 220, 40)));

    GiGlyphRun runB;
    runB.font = &font;
    runB.glyphs.push_back({U'B', makeGlyphTransform(20.0, 1.0, 0.0, 0.0, 15.0, 10.0)});
    s.add(new SlugTestGlyphEntity(runB, DmColor(40, 100, 255)));

    addSolidHatchRect(s, 22.0, 0.0, 40.0, 40.0, DmColor(240, 220, 40));

    // 再添加一条高次序斜线横贯整个区域
    auto* topLine = new DmLine(nullptr, GePoint3d(0.0, 20.0), GePoint3d(40.0, 20.0));
    topLine->setPen(DmPen(DmColor(255, 255, 255), DM::Width00));
    s.add(topLine);

    const GePoint3d center(20.0, 20.0);
    const double wpp = 0.1;
    s.scene.view().setView(center, wpp);
    const QImage img = s.scene.grab();
    saveSlugOutput(QStringLiteral("depth_order"), img);

    // 仅底图红填充区域
    EXPECT_TRUE(colorNear(img.pixel(s.toPixel(GePoint3d(2.0, 5.0), center, wpp)), qRgb(220, 40, 40)));
    // TextA(绿) 盖住低次序 Hatch(红)
    EXPECT_TRUE(colorNear(img.pixel(s.toPixel(GePoint3d(10.0, 15.0), center, wpp)), qRgb(40, 220, 40)));
    // TextB(蓝) 盖住同分块内低次序 TextA(绿)
    EXPECT_TRUE(colorNear(img.pixel(s.toPixel(GePoint3d(18.0, 15.0), center, wpp)), qRgb(40, 100, 255)));
    // 高次序 HatchTop(黄) 严格遮挡低次序 TextB(蓝)
    EXPECT_TRUE(colorNear(img.pixel(s.toPixel(GePoint3d(28.0, 15.0), center, wpp)), qRgb(240, 220, 40)));
    // 高次序白线遮挡 TextA(绿)：默认 hairline 在 4× MSAA 下对 1px 水平线覆盖约 2/4 子采样，
    // 在 (40,220,40) 上叠加 (255,255,255) 混合为 (148,238,148) 或全白 (255,255,255)
    const QPoint linePt = s.toPixel(GePoint3d(10.0, 20.0), center, wpp);
    bool hitWhiteLine = false;
    for (int dy = -1; dy <= 1; ++dy)
    {
        const QRgb p = img.pixel(linePt.x(), linePt.y() + dy);
        if (qRed(p) >= 130 && qBlue(p) >= 130 && qGreen(p) >= 225)
        {
            hitWhiteLine = true;
            break;
        }
    }
    EXPECT_TRUE(hitWhiteLine) << "高次序白线必须遮挡低次序 TextA";
}

TEST(RenderSlugTest, 嵌套非等比块参照内Slug字形实例化)
{
    SyntheticOutlineFont font;
    GiGlyphOutline rect;
    rect.contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, true));
    font.setGlyph(U'K', rect);

    SlugScene s;
    ASSERT_TRUE(s.scene.error().isEmpty()) << s.scene.error().toStdString();
    DmDocument& doc = s.scene.document();

    // 块 A：包含一个 Slug 字形实体
    DmBlock* blockA = new DmBlock(&doc, DmBlockData(QStringLiteral("SlugBlockA"), GePoint3d::kOrigin, false));
    GiGlyphRun run;
    run.font = &font;
    run.glyphs.push_back({U'K', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 0.0, 0.0)});
    auto* glyphInA = new SlugTestGlyphEntity(run, DmColor(255, 140, 0));
    glyphInA->setDocument(&doc);
    glyphInA->setPen(DmPen(DmColor(255, 140, 0), DM::Width00));
    glyphInA->update();
    inTransaction(doc, [&]() {
        doc.getBlockTable()->add(blockA);
        blockA->getEntityTable().add(glyphInA);
    });

    // 块 B：嵌套参照块 A（平移 + 等比）
    DmBlock* blockB = new DmBlock(&doc, DmBlockData(QStringLiteral("SlugBlockB"), GePoint3d::kOrigin, false));
    DmBlockReferenceData refAData(QStringLiteral("SlugBlockA"), GePoint3d(5.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0,
                                  1, 1, GeVector3d::zero());
    auto* refA = new DmBlockReference(nullptr, refAData);
    refA->setDocument(&doc);
    refA->setBlock(blockA);
    refA->update();
    inTransaction(doc, [&]() {
        doc.getBlockTable()->add(blockB);
        blockB->getEntityTable().add(refA);
    });

    // 顶层插入块 B：非等比缩放 (2.0, 0.5)
    DmBlockReferenceData refBData(QStringLiteral("SlugBlockB"), GePoint3d(0.0, 0.0), GeVector3d(2.0, 0.5, 1.0), 0.0,
                                  1, 1, GeVector3d::zero());
    auto* refB = new DmBlockReference(nullptr, refBData);
    refB->setDocument(&doc);
    refB->setBlock(blockB);
    s.add(refB);

    // 预期覆盖区域：[10, 30] x [0, 5]
    const GePoint3d center(20.0, 2.5);
    const double wpp = 0.1;
    s.scene.view().setView(center, wpp);
    const QImage img = s.scene.grab();
    saveSlugOutput(QStringLiteral("nested_block"), img);

    const QRgb bg = qRgb(20, 20, 20);
    const QRgb fg = qRgb(255, 140, 0);
    EXPECT_TRUE(colorNear(img.pixel(s.toPixel(GePoint3d(20.0, 2.5), center, wpp)), fg));
    EXPECT_FALSE(isDrawn(img.pixel(s.toPixel(GePoint3d(5.0, 2.5), center, wpp)), bg));
    EXPECT_FALSE(isDrawn(img.pixel(s.toPixel(GePoint3d(20.0, 8.0), center, wpp)), bg));
}

TEST(RenderSlugTest, 小字细条LOD_高亮与四层半透明叠色)
{
    SyntheticOutlineFont font;
    GiGlyphOutline bar;
    bar.contours.push_back(makeRectContour(0.0, 0.0, 0.3, 1.0, true));
    font.setGlyph(U'I', bar);

    SlugScene s;
    ASSERT_TRUE(s.scene.error().isEmpty()) << s.scene.error().toStdString();

    // 两端各一个 'I'，中间留空 8 个字高（挪离原点，避免原点标记叠加在画面中心）
    GiGlyphRun run;
    run.font = &font;
    run.glyphs.push_back({U'I', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 200.0, 200.0)});
    run.glyphs.push_back({U'I', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 280.0, 200.0)});
    auto* ent = s.add(new SlugTestGlyphEntity(run, DmColor(255, 255, 255)));

    const GePoint3d mid(241.5, 205.0);
    const QRgb bg = qRgb(20, 20, 20);

    // 1. 字高 1.5px -> 开启 LOD 中间应有细条
    s.scene.view().setLevelOfDetail(true);
    s.scene.view().setView(mid, 10.0 / 1.5);
    const QImage lodOnSmall = s.scene.grab();
    EXPECT_TRUE(isDrawnNear(lodOnSmall, lodOnSmall.width() / 2, lodOnSmall.height() / 2, 1, bg))
        << "字高 1.5px 时应由细条连通中间空档";

    // 2. 字高 4.0px -> 开启 LOD 中间应为空
    s.scene.view().setView(mid, 10.0 / 4.0);
    const QImage lodOnNormal = s.scene.grab();
    EXPECT_FALSE(isDrawnNear(lodOnNormal, lodOnNormal.width() / 2, lodOnNormal.height() / 2, 1, bg))
        << "字高 4.0px 时画 Slug 字形，中间是空档";

    // 3. 关闭 LOD，字高 1.5px -> 中间应为空
    s.scene.view().setLevelOfDetail(false);
    s.scene.view().setView(mid, 10.0 / 1.5);
    const QImage lodOffSmall = s.scene.grab();
    EXPECT_FALSE(isDrawnNear(lodOffSmall, lodOffSmall.width() / 2, lodOffSmall.height() / 2, 1, bg))
        << "关闭 LOD 时不画细条";
    s.scene.view().setLevelOfDetail(true);

    // 4. 高亮叠加测试
    s.scene.view().setHighlightColor(QColor(0, 255, 255));
    s.scene.highlight().entities = {ent};
    s.scene.view().specifyHighlightChanged();
    s.scene.view().setView(GePoint3d(201.5, 205.0), 0.1);
    const QImage highlighted = s.scene.grab();
    const QRgb hiPx = highlighted.pixel(highlighted.width() / 2, highlighted.height() / 2);
    // kPrimFlagFill 高亮为 mix(white, cyan, 0.5) -> (128, 255, 255)
    EXPECT_LT(qRed(hiPx), 180);
    EXPECT_GT(qGreen(hiPx), 220);
    EXPECT_GT(qBlue(hiPx), 220);
    s.scene.highlight().entities.clear();
    s.scene.view().specifyHighlightChanged();

    // 5. 四层半透明叠色（场景红填充 + Underlay 半透明蓝 + 借用预览绿 Slug 文字 + Overlay 半透明黄框）
    s.remove(ent);
    addSolidHatchRect(s, 180.0, 180.0, 220.0, 220.0, DmColor(200, 0, 0));

    GiGlyphOutline sq;
    sq.contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, true));
    font.setGlyph(U'X', sq);
    GiGlyphRun pRun;
    pRun.font = &font;
    pRun.glyphs.push_back({U'X', makeGlyphTransform(10.0, 1.0, 0.0, 0.0, 195.0, 195.0)});
    auto preview = std::make_unique<SlugTestGlyphEntity>(pRun, DmColor(0, 220, 0));
    preview->setDocument(&s.scene.document());
    preview->setPen(DmPen(DmColor(0, 220, 0), DM::Width00));
    preview->update();

    s.scene.view().setBorrowedPreviewEntity(preview.get());
    std::vector<GuiOverlayItem> overlays;
    overlays.push_back({GuiOverlayLayer::Underlay, GuiOverlayKind::FillRect,
                        GePoint3d(185.0, 185.0), GePoint3d(215.0, 215.0), QColor(0, 0, 255, 128)});
    overlays.push_back({GuiOverlayLayer::Overlay, GuiOverlayKind::FillRect,
                        GePoint3d(198.0, 198.0), GePoint3d(202.0, 202.0), QColor(255, 255, 0, 128)});
    s.scene.view().setToolOverlays(std::move(overlays));
    s.scene.view().setView(GePoint3d(200.0, 200.0), 0.1);
    const QImage layered = s.scene.grab();
    saveSlugOutput(QStringLiteral("four_layers"), layered);

    // 中心点叠加了全部 4 层：绿预览字形压在 Underlay 上，再被半透明黄 Overlay 覆盖 -> 绿通道显著高于红蓝通道
    const QRgb c4 = layered.pixel(layered.width() / 2, layered.height() / 2);
    EXPECT_GT(qGreen(c4), 190);
    EXPECT_GT(qRed(c4), 90);
    EXPECT_LT(qBlue(c4), 80);

    // 外圈 (208, 208)：只有红底 + Underlay 半透明蓝
    const QPoint pOuter = s.toPixel(GePoint3d(208.0, 208.0), GePoint3d(200.0, 200.0), 0.1);
    const QRgb c2 = layered.pixel(pOuter);
    EXPECT_GT(qRed(c2), 70);
    EXPECT_GT(qBlue(c2), 90);
    EXPECT_LT(qGreen(c2), 30);

    s.scene.view().clearBorrowedPreview();
    s.scene.view().clearToolOverlays();
}

TEST(RenderSlugTest, 大段多字种中文仅产生1条IndirectDraw)
{
    SyntheticOutlineFont synthFont;
    for (std::uint32_t i = 0; i < 220; ++i)
    {
        GiGlyphOutline g;
        g.contours.push_back(makeRectContour(0.05, 0.05, 0.95, 0.95, true));
        // 每个字形加不同位置的内孔确保各自唯一
        const double hx = 0.2 + 0.002 * static_cast<double>(i % 100);
        g.contours.push_back(makeRectContour(hx, 0.25, hx + 0.35, 0.75, false));
        synthFont.setGlyph(static_cast<char32_t>(0x4E00u + i), g);
    }

    IGiFont* activeFont = &synthFont;
    if (IDmFont* cjk = findSystemFont({"simsun.ttc", "msyh.ttc", "SimSun", "Microsoft YaHei"}))
    {
        activeFont = cjk;
    }

    SlugScene s;
    ASSERT_TRUE(s.scene.error().isEmpty()) << s.scene.error().toStdString();

    GiGlyphRun run;
    run.font = activeFont;
    std::uint32_t expectedGlyphs = 0u;
    for (std::uint32_t i = 0; i < 220; ++i)
    {
        const char32_t code = static_cast<char32_t>(0x4E00u + i);
        const GiGlyphOutline* outline = activeFont->glyphOutline(code);
        if (!outline || outline->empty())
        {
            continue;
        }
        const double x = static_cast<double>(i % 20) * 1.2;
        const double y = static_cast<double>(i / 20) * 1.2;
        run.glyphs.push_back({code, makeGlyphTransform(1.0, 1.0, 0.0, 0.0, x, y)});
        ++expectedGlyphs;
    }
    ASSERT_GE(expectedGlyphs, 200u);
    s.add(new SlugTestGlyphEntity(run, DmColor(255, 255, 255)));

    s.scene.view().setView(GePoint3d(12.0, 6.0), 0.08);
    const QImage img = s.scene.grab();
    saveSlugOutput(QStringLiteral("cjk_batch_220"), img);

    GsDrawList drawList;
    s.scene.view().graphicsModel()->collectVisible(
        GePoint3d(-100.0, -100.0), GePoint3d(100.0, 100.0), GsLod{}, drawList);
    const auto& glyphCmds = drawList.commands[static_cast<std::size_t>(GsClass::Glyph)];
    ASSERT_EQ(glyphCmds.size(), 1u) << "同一分块内 200+ 个不同字形必须合并为 1 条 RhiDrawIndirectArgs";
    EXPECT_EQ(glyphCmds[0].vertexCount, expectedGlyphs * 6u);
    EXPECT_EQ(glyphCmds[0].instanceCount, 1u);
}

TEST(RenderSlugTest, 渐进绘制分多帧完成与单帧逐像素一致)
{
    SyntheticOutlineFont font;
    GiGlyphOutline rect;
    rect.contours.push_back(makeRectContour(0.0, 0.0, 1.0, 1.0, true));
    font.setGlyph(U'T', rect);

    SlugScene s;
    ASSERT_TRUE(s.scene.error().isEmpty()) << s.scene.error().toStdString();
    DmDocument& doc = s.scene.document();

    // 在 (0,0)-(600,300) 内添加足够多的不透明线段触发多级四叉树分块
    inTransaction(doc, [&]() {
        for (int i = 0; i < 16000; ++i)
        {
            const double x = static_cast<double>(i % 200) * 3.0;
            const double y = static_cast<double>(i / 200) * 3.5;
            auto* line = new DmLine(nullptr, GePoint3d(x, y), GePoint3d(x + 2.0, y + 1.5));
            line->setDocument(&doc);
            line->update();
            doc.activeSpace()->add(line);
        }
    });

    // 先添加低次序大块 Slug 文字（位于浅层分块）
    GiGlyphRun lowText;
    lowText.font = &font;
    lowText.glyphs.push_back({U'T', makeGlyphTransform(120.0, 1.0, 0.0, 0.0, 100.0, 80.0)});
    s.add(new SlugTestGlyphEntity(lowText, DmColor(40, 220, 40)));

    // 后添加高次序不透明填充（位于深层分块），覆盖低次序文字右半部分
    addSolidHatchRect(s, 160.0, 60.0, 260.0, 220.0, DmColor(220, 60, 60));

    // 再添加高次序小块 Slug 文字，压盖高次序不透明填充
    GiGlyphRun highText;
    highText.font = &font;
    highText.glyphs.push_back({U'T', makeGlyphTransform(30.0, 1.0, 0.0, 0.0, 180.0, 120.0)});
    s.add(new SlugTestGlyphEntity(highText, DmColor(60, 160, 255)));

    s.scene.view().setView(GePoint3d(180.0, 140.0), 0.7);
    const QImage whole = s.scene.grab();
    ASSERT_TRUE(s.scene.view().isSceneComplete());

    // 限制每帧顶点数，强制分 >= 3 帧渐进完成（不透明分块全部完成后再绘尾部 Glyph 分块）
    s.scene.view().setSceneBudget(10000);
    s.scene.view().graphicsModel()->invalidate();
    QImage last = s.scene.grab();
    int frames = 1;
    while (!s.scene.view().isSceneComplete() && frames < 500)
    {
        last = s.scene.grab();
        ++frames;
    }
    EXPECT_TRUE(s.scene.view().isSceneComplete());
    EXPECT_GE(frames, 3) << "应分成多帧完成渐进绘制";
    yicad_test::expectIdenticalImage(QStringLiteral("slug_progressive"), whole, last);
}
