/// @file test_geometry_curve_split.cpp
/// @brief 6 种曲线实体的多态打断与几何替换原语单元测试

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <vector>

#include "ArcData.h"
#include "CircleData.h"
#include "CurveTrim.h"
#include "DmArc.h"
#include "DmCircle.h"
#include "DmCurve.h"
#include "DmDocument.h"
#include "DmEllipse.h"
#include "DmEntityGroup.h"
#include "DmLayer.h"
#include "DmLine.h"
#include "DmLineTypeTable.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmSpline.h"
#include "DmText.h"
#include <limits>

#include "GePoint3d.h"
#include "GeVector3d.h"
#include "EllipseData.h"
#include "GeometryMethods.h"
#include "LineData.h"
#include "PointData.h"
#include "PolylineData.h"
#include "SplineData.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;

GePoint3d invalidPoint()
{
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    return GePoint3d(kNaN, kNaN, kNaN);
}

/// @brief 断言三维点坐标在给定容差内接近期望值
void expectPointNear(const GePoint3d& got, const GePoint3d& expected, double tol = 1e-4)
{
    EXPECT_NEAR(got.x, expected.x, tol);
    EXPECT_NEAR(got.y, expected.y, tol);
}

void expectPointNear(const std::optional<GePoint3d>& got, const GePoint3d& expected, double tol = 1e-4)
{
    ASSERT_TRUE(got.has_value());
    expectPointNear(*got, expected, tol);
}

/// @brief 断言包围盒有效（min <= max 且不是未初始化的极值）
void expectValidBorders(const DmEntity& ent)
{
    EXPECT_LE(ent.getMin().x, ent.getMax().x);
    EXPECT_LE(ent.getMin().y, ent.getMax().y);
    EXPECT_LT(ent.getMin().x, 1e100);
    EXPECT_GT(ent.getMax().x, -1e100);
}

/// @brief 构造逆时针或顺时针圆弧
std::unique_ptr<DmArc> makeArc(const GePoint3d& center, double radius,
                               double startAngle, double endAngle,
                               bool clockwise = false)
{
    auto arc = std::make_unique<DmArc>(
        nullptr, ArcData(center, GeVector3d(0.0, 0.0, 1.0), radius, startAngle, endAngle));
    if (clockwise)
    {
        arc->setClockwise(true);
    }
    arc->calculateBorders();
    return arc;
}

/// @brief 构造椭圆或椭圆弧
std::unique_ptr<DmEllipse> makeEllipse(const GePoint3d& center, const GeVector3d& majorP,
                                       double ratio, bool closed,
                                       double startParam = 0.0, double endParam = 0.0)
{
    auto ell = std::make_unique<DmEllipse>(
        nullptr, EllipseData(center, majorP, GeVector3d(0.0, 0.0, 1.0), ratio, closed, startParam, endParam));
    ell->calculateBorders();
    return ell;
}

/// @brief 构造控制点 3 次样条曲线（开或闭合）
std::unique_ptr<DmSpline> makeCubicSpline(const std::vector<GePoint3d>& ctrlPts, bool closed)
{
    auto spline = std::make_unique<DmSpline>(nullptr, SplineData(3, closed, ESplineType::eControlPoints));
    DmSpline::setControlPointsKnotsByClose(spline.get(), closed, ctrlPts);
    return spline;
}

/// @brief 安全转换为 DmCurve 指针（非曲线测试断言用）
const DmCurve* asCurve(const std::unique_ptr<DmEntity>& e)
{
    return yicad_dynamic_cast<const DmCurve>(e.get());
}

/// @brief 计算分段结果总长度
double sumSegmentLength(const std::vector<std::unique_ptr<DmEntity>>& segments)
{
    double total = 0.0;
    for (const auto& seg : segments)
    {
        const DmCurve* curve = asCurve(seg);
        EXPECT_NE(curve, nullptr);
        if (curve)
        {
            total += curve->getLength();
        }
    }
    return total;
}

/// @brief 按子段圆弧/直线几何计算多段线真实弧长（规避 DmPolyline::getLength 跨 0° 角度差 Bug）
double truePolylineLength(const DmPolyline& poly)
{
    double total = 0.0;
    const int segCount = poly.getSegmentCount();
    for (int i = 0; i < segCount; ++i)
    {
        double bulge = 0.0;
        GePoint3d pt1;
        GePoint3d pt2;
        poly.getSegmentInfoAt(i, bulge, pt1, pt2);
        if (std::fabs(bulge) < 1e-5)
        {
            total += pt1.distanceTo(pt2);
        }
        else
        {
            GePoint3d center;
            GeVector3d normal;
            double radius = 0.0;
            double startAngle = 0.0;
            double endAngle = 0.0;
            GeometryMethods::getArcInfo(pt1, pt2, bulge, center, radius, startAngle, endAngle, normal);
            DmArc arc(nullptr, ArcData(center, normal, radius, startAngle, endAngle));
            total += arc.getLength();
        }
    }
    return total;
}

/// @brief 构造一段带线宽与凸度的多段线
std::unique_ptr<DmPolyline> makePolyline(const std::vector<GePoint3d>& vertices,
                                         const std::vector<double>& bulges,
                                         std::vector<double> weights,
                                         bool closed)
{
    auto poly = std::make_unique<DmPolyline>(nullptr, PolylineData(vertices, bulges, weights, closed));
    poly->update();
    return poly;
}

/// @brief 创建一个自定义图层并把随层画笔与该图层设置到实体上
DmLayer* attachCustomByLayerStyle(DmDocument& doc, DmEntity& ent, const QString& layerName)
{
    auto* layer = new DmLayer();
    layer->setDocument(&doc);
    layer->setData(DmLayerData(
        layerName,
        DmPen(DmColor(255, 0, 128), DM::Width05, doc.getLineTypeTable()->continuousId()),
        false, false));
    if (!doc.getLayerTable()->add_direct(layer))
    {
        delete layer;
        return nullptr;
    }

    DmPen byLayerPen(DmColor::byLayer(), DM::WidthByLayer, doc.getLineTypeTable()->getLineTypeByLayer());
    ent.setLayer(layer);
    ent.setPen(byLayerPen);
    return layer;
}

/// @brief 检查输出子实体保留了随层画笔、原图层与空父实体
void expectInheritedByLayerAttributes(const std::vector<std::unique_ptr<DmEntity>>& segments,
                                      const DmLayer* expectedLayer)
{
    for (const auto& seg : segments)
    {
        ASSERT_NE(seg, nullptr);
        EXPECT_EQ(seg->getLayer(false), expectedLayer);
        EXPECT_TRUE(seg->getPen(false).getColor().isByLayer());
        EXPECT_EQ(seg->getPen(false).getWidth(), DM::WidthByLayer);
        EXPECT_TRUE(DmLineTypeTable::isByLayer(seg->getPen(false).getLineType()));
        EXPECT_EQ(seg->getPen(true).getColor().red(), 255);
        EXPECT_EQ(seg->getPen(true).getColor().blue(), 128);
        EXPECT_EQ(seg->getPen(true).getWidth(), DM::Width05);
        expectValidBorders(*seg);
    }
}
}  // namespace

TEST(CurveSplitTest, 实体打断能力查询与非曲线默认行为)
{
    DmPoint point(nullptr, PointData(GePoint3d(1.0, 2.0, 0.0)));
    DmText text;
    EXPECT_EQ(yicad_dynamic_cast<const DmCurve>(&point), nullptr);
    EXPECT_EQ(yicad_dynamic_cast<const DmCurve>(&text), nullptr);

    DmLine line(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    auto arc = makeArc(GePoint3d(0.0, 0.0, 0.0), 5.0, 0.0, kPi);
    DmCircle circle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 5.0));
    auto openEllipse = makeEllipse(GePoint3d(0.0, 0.0, 0.0), GeVector3d(10.0, 0.0, 0.0), 0.5, false, 0.0, kPi);
    auto closedEllipse = makeEllipse(GePoint3d(0.0, 0.0, 0.0), GeVector3d(10.0, 0.0, 0.0), 0.5, true);
    auto openPoly = makePolyline({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0) },
                                 { 0.0, 0.0 }, std::vector<double>(4, 0.0), false);
    auto closedPoly = makePolyline({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0) },
                                   { 0.0, 0.0, 0.0 }, std::vector<double>(6, 0.0), true);
    auto openSpline = makeCubicSpline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(3.0, 4.0, 0.0), GePoint3d(6.0, 4.0, 0.0), GePoint3d(9.0, 0.0, 0.0) }, false);
    auto closedSpline = makeCubicSpline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), GePoint3d(10.0, 10.0, 0.0), GePoint3d(0.0, 10.0, 0.0) }, true);

    EXPECT_TRUE(line.canSplit());
    EXPECT_TRUE(line.canSplitAtPoint());
    EXPECT_TRUE(arc->canSplit());
    EXPECT_TRUE(arc->canSplitAtPoint());
    EXPECT_TRUE(circle.canSplit());
    EXPECT_FALSE(circle.canSplitAtPoint());
    EXPECT_TRUE(openEllipse->canSplit());
    EXPECT_TRUE(openEllipse->canSplitAtPoint());
    EXPECT_TRUE(closedEllipse->canSplit());
    EXPECT_FALSE(closedEllipse->canSplitAtPoint());
    EXPECT_TRUE(openPoly->canSplit());
    EXPECT_TRUE(openPoly->canSplitAtPoint());
    EXPECT_TRUE(closedPoly->canSplit());
    EXPECT_TRUE(closedPoly->canSplitAtPoint());
    EXPECT_TRUE(openSpline->canSplit());
    EXPECT_TRUE(openSpline->canSplitAtPoint());
    EXPECT_TRUE(closedSpline->canSplit());
    EXPECT_FALSE(closedSpline->canSplitAtPoint());
}

TEST(CurveSplitTest, 直线单点与两点打断及端点回退)
{
    DmLine line(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    line.calculateBorders();

    std::vector<std::unique_ptr<DmEntity>> segs;
    ASSERT_TRUE(line.splitAt(GePoint3d(4.0, 0.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectPointNear(asCurve(segs[0])->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    expectPointNear(asCurve(segs[0])->getEndpoint(), GePoint3d(4.0, 0.0, 0.0));
    expectPointNear(asCurve(segs[1])->getStartpoint(), GePoint3d(4.0, 0.0, 0.0));
    expectPointNear(asCurve(segs[1])->getEndpoint(), GePoint3d(10.0, 0.0, 0.0));
    EXPECT_NEAR(sumSegmentLength(segs), line.getLength(), 1e-6);

    // 两内点打断 -> 3 段
    ASSERT_TRUE(line.splitBetween(GePoint3d(3.0, 0.0, 0.0), GePoint3d(7.0, 0.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 3u);
    EXPECT_NEAR(sumSegmentLength(segs), line.getLength(), 1e-6);

    // 关键回归：第一点恰在起点上时回退按第二点切出 2 段
    ASSERT_TRUE(line.splitBetween(GePoint3d(0.0, 0.0, 0.0), GePoint3d(6.0, 0.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectPointNear(asCurve(segs[0])->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    expectPointNear(asCurve(segs[0])->getEndpoint(), GePoint3d(6.0, 0.0, 0.0));
    expectPointNear(asCurve(segs[1])->getStartpoint(), GePoint3d(6.0, 0.0, 0.0));
    expectPointNear(asCurve(segs[1])->getEndpoint(), GePoint3d(10.0, 0.0, 0.0));

    // 第二点恰在终点上时仍返回 2 段
    ASSERT_TRUE(line.splitBetween(GePoint3d(6.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_NEAR(sumSegmentLength(segs), line.getLength(), 1e-6);

    // 两点分别在起终点时不能切出分段
    EXPECT_FALSE(line.splitBetween(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());
}

TEST(CurveSplitTest, 逆时针与顺时针圆弧打断)
{
    auto ccwArc = makeArc(GePoint3d(0.0, 0.0, 0.0), 10.0, 0.0, kPi, false);
    const GePoint3d midPt(0.0, 10.0, 0.0);
    std::vector<std::unique_ptr<DmEntity>> segs;

    ASSERT_TRUE(ccwArc->splitAt(midPt, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_NEAR(sumSegmentLength(segs), ccwArc->getLength(), 1e-5);
    expectPointNear(asCurve(segs[0])->getStartpoint(), *ccwArc->getStartpoint());
    expectPointNear(asCurve(segs[0])->getEndpoint(), midPt);
    expectPointNear(asCurve(segs[1])->getStartpoint(), midPt);
    expectPointNear(asCurve(segs[1])->getEndpoint(), *ccwArc->getEndpoint());

    auto* arc0 = static_cast<DmArc*>(segs[0].get());
    auto* arc1 = static_cast<DmArc*>(segs[1].get());
    EXPECT_FALSE(arc0->isClockwise());
    EXPECT_FALSE(arc1->isClockwise());

    // 顺时针圆弧单点打断保持顺时针属性与总弧长
    auto cwArc = makeArc(GePoint3d(0.0, 0.0, 0.0), 10.0, 0.0, kPi, true);
    ASSERT_TRUE(cwArc->splitAt(midPt, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_NEAR(sumSegmentLength(segs), cwArc->getLength(), 1e-5);
    EXPECT_TRUE(static_cast<DmArc*>(segs[0].get())->isClockwise());
    EXPECT_TRUE(static_cast<DmArc*>(segs[1].get())->isClockwise());
    expectValidBorders(*segs[0]);
    expectValidBorders(*segs[1]);

    // 两内点打断与端点回退
    const GePoint3d p1(10.0 * std::cos(kPi / 3.0), 10.0 * std::sin(kPi / 3.0), 0.0);
    const GePoint3d p2(10.0 * std::cos(2.0 * kPi / 3.0), 10.0 * std::sin(2.0 * kPi / 3.0), 0.0);
    ASSERT_TRUE(ccwArc->splitBetween(p1, p2, segs));
    ASSERT_EQ(segs.size(), 3u);
    EXPECT_NEAR(sumSegmentLength(segs), ccwArc->getLength(), 1e-5);

    ASSERT_TRUE(ccwArc->splitBetween(*ccwArc->getStartpoint(), p2, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_NEAR(sumSegmentLength(segs), ccwArc->getLength(), 1e-5);
}

TEST(CurveSplitTest, 开椭圆弧打断与端点回退)
{
    auto ell = makeEllipse(GePoint3d(0.0, 0.0, 0.0), GeVector3d(10.0, 0.0, 0.0), 0.5, false, 0.0, kPi);
    const GePoint3d cutPt = ell->getEllipsePoint(kPi / 2.0);
    std::vector<std::unique_ptr<DmEntity>> segs;

    ASSERT_TRUE(ell->splitAt(cutPt, segs));
    ASSERT_EQ(segs.size(), 2u);
    auto* e0 = static_cast<DmEllipse*>(segs[0].get());
    auto* e1 = static_cast<DmEllipse*>(segs[1].get());
    EXPECT_FALSE(e0->isClosed());
    EXPECT_FALSE(e1->isClosed());
    expectPointNear(e0->getStartpoint(), *ell->getStartpoint());
    expectPointNear(e0->getEndpoint(), cutPt);
    expectPointNear(e1->getStartpoint(), cutPt);
    expectPointNear(e1->getEndpoint(), *ell->getEndpoint());

    const GePoint3d p1 = ell->getEllipsePoint(kPi / 3.0);
    const GePoint3d p2 = ell->getEllipsePoint(2.0 * kPi / 3.0);
    ASSERT_TRUE(ell->splitBetween(p1, p2, segs));
    ASSERT_EQ(segs.size(), 3u);

    ASSERT_TRUE(ell->splitBetween(*ell->getStartpoint(), p2, segs));
    ASSERT_EQ(segs.size(), 2u);
}

TEST(CurveSplitTest, 多段线顶点与直线圆弧段及闭合段打断)
{
    std::vector<std::unique_ptr<DmEntity>> segs;

    // 1. 开多段线顶点打断
    auto openVertexPoly = makePolyline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), GePoint3d(10.0, 10.0, 0.0) },
        { 0.0, 0.0 },
        { 0.0, 0.0, 0.0, 0.0 },
        false);
    ASSERT_TRUE(openVertexPoly->splitAt(GePoint3d(10.0, 0.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectPointNear(asCurve(segs[0])->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    expectPointNear(asCurve(segs[0])->getEndpoint(), GePoint3d(10.0, 0.0, 0.0));
    expectPointNear(asCurve(segs[1])->getStartpoint(), GePoint3d(10.0, 0.0, 0.0));
    expectPointNear(asCurve(segs[1])->getEndpoint(), GePoint3d(10.0, 10.0, 0.0));

    // 2. 闭合多段线非首顶点打断 -> 2 段开多段线，第二段末点补回首顶点
    auto closedPoly = makePolyline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), GePoint3d(10.0, 10.0, 0.0), GePoint3d(0.0, 10.0, 0.0) },
        { 0.0, 0.0, 0.0, 0.0 },
        { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 0.0, 2.0 },
        true);
    ASSERT_TRUE(closedPoly->splitAt(GePoint3d(10.0, 10.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    auto* cp0 = static_cast<DmPolyline*>(segs[0].get());
    auto* cp1 = static_cast<DmPolyline*>(segs[1].get());
    EXPECT_FALSE(cp0->isClosed());
    EXPECT_FALSE(cp1->isClosed());
    expectPointNear(cp1->getEndpoint(), GePoint3d(0.0, 0.0, 0.0));

    // 3. 直线段非顶点打断与线宽插值
    auto taperedLinePoly = makePolyline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0) },
        { 0.0 },
        { 1.0, 5.0 },
        false);
    ASSERT_TRUE(taperedLinePoly->splitAt(GePoint3d(2.5, 0.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    auto* lp0 = static_cast<DmPolyline*>(segs[0].get());
    auto* lp1 = static_cast<DmPolyline*>(segs[1].get());
    double wStart = 0.0;
    double wEnd = 0.0;
    lp0->getDataConstRef().getLineWeightsAt(0, wStart, wEnd);
    EXPECT_NEAR(wStart, 1.0, 1e-6);
    EXPECT_NEAR(wEnd, 2.0, 1e-6);
    lp1->getDataConstRef().getLineWeightsAt(0, wStart, wEnd);
    EXPECT_NEAR(wStart, 2.0, 1e-6);
    EXPECT_NEAR(wEnd, 5.0, 1e-6);

    // 4. 正凸度（逆时针）半圆弧段打断与线宽插值
    auto ccwBulgePoly = makePolyline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0) },
        { 1.0 },
        { 0.0, 4.0 },
        false);
    ASSERT_TRUE(ccwBulgePoly->splitAt(GePoint3d(5.0, -5.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    auto* bp0 = static_cast<DmPolyline*>(segs[0].get());
    auto* bp1 = static_cast<DmPolyline*>(segs[1].get());
    EXPECT_NEAR(bp0->getBulgeAt(0), std::tan(kPi / 8.0), 1e-5);
    EXPECT_NEAR(bp1->getBulgeAt(0), std::tan(kPi / 8.0), 1e-5);
    bp0->getDataConstRef().getLineWeightsAt(0, wStart, wEnd);
    EXPECT_NEAR(wEnd, 2.0, 1e-4);
    bp1->getDataConstRef().getLineWeightsAt(0, wStart, wEnd);
    EXPECT_NEAR(wStart, 2.0, 1e-4);
    // DmPolyline::getLength() 在圆弧跨越 0° 时误用 fabs(endAngle - startAngle)，此处按子段圆弧真实弧长校验
    EXPECT_NEAR(truePolylineLength(*bp0) + truePolylineLength(*bp1),
                truePolylineLength(*ccwBulgePoly), 1e-3);

    // 5. 负凸度（顺时针）半圆弧段打断与线宽插值
    auto cwBulgePoly = makePolyline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0) },
        { -1.0 },
        { 2.0, 6.0 },
        false);
    ASSERT_TRUE(cwBulgePoly->splitAt(GePoint3d(5.0, 5.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    auto* cwp0 = static_cast<DmPolyline*>(segs[0].get());
    auto* cwp1 = static_cast<DmPolyline*>(segs[1].get());
    EXPECT_NEAR(cwp0->getBulgeAt(0), -std::tan(kPi / 8.0), 1e-5);
    EXPECT_NEAR(cwp1->getBulgeAt(0), -std::tan(kPi / 8.0), 1e-5);
    cwp0->getDataConstRef().getLineWeightsAt(0, wStart, wEnd);
    EXPECT_NEAR(wEnd, 4.0, 1e-4);
    cwp1->getDataConstRef().getLineWeightsAt(0, wStart, wEnd);
    EXPECT_NEAR(wStart, 4.0, 1e-4);
    EXPECT_NEAR(truePolylineLength(*cwp0) + truePolylineLength(*cwp1),
                truePolylineLength(*cwBulgePoly), 1e-3);

    // 6. 闭合多段线闭合末段内部打断（含线宽插值）
    ASSERT_TRUE(closedPoly->splitAt(GePoint3d(0.0, 5.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    auto* lastSegP0 = static_cast<DmPolyline*>(segs[0].get());
    auto* lastSegP1 = static_cast<DmPolyline*>(segs[1].get());
    EXPECT_FALSE(lastSegP0->isClosed());
    EXPECT_FALSE(lastSegP1->isClosed());
    lastSegP0->getDataConstRef().getLineWeightsAt(3, wStart, wEnd);
    EXPECT_NEAR(wStart, 0.0, 1e-6);
    EXPECT_NEAR(wEnd, 1.0, 1e-4);
    lastSegP1->getDataConstRef().getLineWeightsAt(0, wStart, wEnd);
    EXPECT_NEAR(wStart, 1.0, 1e-4);
    EXPECT_NEAR(wEnd, 2.0, 1e-6);
    expectPointNear(lastSegP1->getEndpoint(), GePoint3d(0.0, 0.0, 0.0));

    // 7. 开多段线两点打断与端点回退
    ASSERT_TRUE(openVertexPoly->splitBetween(GePoint3d(3.0, 0.0, 0.0), GePoint3d(7.0, 0.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 3u);
    ASSERT_TRUE(openVertexPoly->splitBetween(GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
}

TEST(CurveSplitTest, 开样条曲线单点与两点打断及端点回退)
{
    auto spline = makeCubicSpline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(4.0, 6.0, 0.0), GePoint3d(8.0, 6.0, 0.0), GePoint3d(12.0, 0.0, 0.0) }, false);
    ASSERT_TRUE(spline->isValid());

    double t1 = 0.0;
    double t2 = 0.0;
    spline->getDomainOfDefinition(t1, t2);
    const auto pMidOpt = spline->evaluate(t1 + (t2 - t1) * 0.5);
    const auto pAOpt = spline->evaluate(t1 + (t2 - t1) * 0.3);
    const auto pBOpt = spline->evaluate(t1 + (t2 - t1) * 0.7);
    ASSERT_TRUE(pMidOpt.has_value() && pAOpt.has_value() && pBOpt.has_value());
    const GePoint3d pMid = *pMidOpt;
    const GePoint3d pA = *pAOpt;
    const GePoint3d pB = *pBOpt;

    std::vector<std::unique_ptr<DmEntity>> segs;
    ASSERT_TRUE(spline->splitAt(pMid, segs));
    ASSERT_EQ(segs.size(), 2u);
    expectPointNear(asCurve(segs[0])->getStartpoint(), *spline->getStartpoint());
    expectPointNear(asCurve(segs[0])->getEndpoint(), pMid);
    expectPointNear(asCurve(segs[1])->getStartpoint(), pMid);
    expectPointNear(asCurve(segs[1])->getEndpoint(), *spline->getEndpoint());

    ASSERT_TRUE(spline->splitBetween(pA, pB, segs));
    ASSERT_EQ(segs.size(), 3u);

    ASSERT_TRUE(spline->splitBetween(*spline->getStartpoint(), pB, segs));
    ASSERT_EQ(segs.size(), 2u);
}

TEST(CurveSplitTest, 闭合曲线单点拒绝且两点打断输出约定顺序)
{
    std::vector<std::unique_ptr<DmEntity>> segs;

    // 1. 圆
    DmCircle circle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 10.0));
    circle.calculateBorders();
    EXPECT_FALSE(circle.splitAt(GePoint3d(10.0, 0.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());

    const GePoint3d c1(10.0, 0.0, 0.0);
    const GePoint3d c2(0.0, 10.0, 0.0);
    ASSERT_TRUE(circle.splitBetween(c1, c2, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_EQ(segs[0]->getTypeId(), DmArc::getClassTypeId());
    EXPECT_EQ(segs[1]->getTypeId(), DmArc::getClassTypeId());
    expectPointNear(asCurve(segs[0])->getStartpoint(), c1);
    expectPointNear(asCurve(segs[0])->getEndpoint(), c2);
    expectPointNear(asCurve(segs[1])->getStartpoint(), c2);
    expectPointNear(asCurve(segs[1])->getEndpoint(), c1);
    EXPECT_NEAR(sumSegmentLength(segs), circle.getLength(), 1e-5);

    // 2. 闭合椭圆
    auto closedEllipse = makeEllipse(GePoint3d(0.0, 0.0, 0.0), GeVector3d(10.0, 0.0, 0.0), 0.5, true);
    EXPECT_FALSE(closedEllipse->splitAt(GePoint3d(10.0, 0.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());

    const GePoint3d e1 = closedEllipse->getEllipsePoint(0.0);
    const GePoint3d e2 = closedEllipse->getEllipsePoint(kPi / 2.0);
    ASSERT_TRUE(closedEllipse->splitBetween(e1, e2, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_EQ(segs[0]->getTypeId(), DmEllipse::getClassTypeId());
    EXPECT_EQ(segs[1]->getTypeId(), DmEllipse::getClassTypeId());
    EXPECT_FALSE(static_cast<DmEllipse*>(segs[0].get())->isClosed());
    EXPECT_FALSE(static_cast<DmEllipse*>(segs[1].get())->isClosed());
    expectPointNear(asCurve(segs[0])->getStartpoint(), e1);
    expectPointNear(asCurve(segs[0])->getEndpoint(), e2);
    expectPointNear(asCurve(segs[1])->getStartpoint(), e2);
    expectPointNear(asCurve(segs[1])->getEndpoint(), e1);

    // 3. 闭合样条
    auto closedSpline = makeCubicSpline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), GePoint3d(10.0, 10.0, 0.0), GePoint3d(0.0, 10.0, 0.0) }, true);
    ASSERT_TRUE(closedSpline->isValid());
    double t1 = 0.0;
    double t2 = 0.0;
    closedSpline->getDomainOfDefinition(t1, t2);
    const auto s1Opt = closedSpline->evaluate(t1 + (t2 - t1) * 0.2);
    const auto s2Opt = closedSpline->evaluate(t1 + (t2 - t1) * 0.6);
    ASSERT_TRUE(s1Opt.has_value() && s2Opt.has_value());
    const GePoint3d s1 = *s1Opt;
    const GePoint3d s2 = *s2Opt;

    EXPECT_FALSE(closedSpline->splitAt(s1, segs));
    EXPECT_TRUE(segs.empty());

    ASSERT_TRUE(closedSpline->splitBetween(s1, s2, segs));
    ASSERT_EQ(segs.size(), 2u);
    for (const auto& seg : segs)
    {
        EXPECT_EQ(seg->getTypeId(), DmSpline::getClassTypeId());
        auto* sp = static_cast<DmSpline*>(seg.get());
        EXPECT_FALSE(sp->isClosed());
        EXPECT_TRUE(sp->isValid());
        EXPECT_TRUE(sp->getStartpoint()->distanceTo(s1) < 1e-3 || sp->getStartpoint()->distanceTo(s2) < 1e-3);
        EXPECT_TRUE(sp->getEndpoint()->distanceTo(s1) < 1e-3 || sp->getEndpoint()->distanceTo(s2) < 1e-3);
    }
}

TEST(CurveSplitTest, 子段保留随层画笔与图层并清空父指针)
{
    DmDocument doc;
    doc.initDoc();

    DmLine line(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    DmLayer* layer = attachCustomByLayerStyle(doc, line, QStringLiteral("SplitLayerLine"));
    ASSERT_NE(layer, nullptr);
    std::vector<std::unique_ptr<DmEntity>> segs;
    ASSERT_TRUE(line.splitAt(GePoint3d(5.0, 0.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectInheritedByLayerAttributes(segs, layer);

    DmCircle circle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 10.0));
    circle.setLayer(layer);
    circle.setPen(line.getPen(false));
    ASSERT_TRUE(circle.splitBetween(GePoint3d(10.0, 0.0, 0.0), GePoint3d(0.0, 10.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectInheritedByLayerAttributes(segs, layer);
}

TEST(CurveSplitTest, 失败用例清空输出列表)
{
    DmLine line(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    DmCircle circle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 10.0));
    std::vector<std::unique_ptr<DmEntity>> segs;

    segs.push_back(std::make_unique<DmLine>(GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0)));
    EXPECT_FALSE(line.splitAt(invalidPoint(), segs));
    EXPECT_TRUE(segs.empty());

    segs.push_back(std::make_unique<DmLine>(GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0)));
    EXPECT_FALSE(line.splitAt(GePoint3d(5.0, 5.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());

    segs.push_back(std::make_unique<DmLine>(GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0)));
    EXPECT_FALSE(line.splitAt(GePoint3d(0.0, 0.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());

    segs.push_back(std::make_unique<DmLine>(GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0)));
    EXPECT_FALSE(line.splitBetween(GePoint3d(5.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());

    segs.push_back(std::make_unique<DmLine>(GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0)));
    EXPECT_FALSE(circle.splitBetween(GePoint3d(20.0, 0.0, 0.0), GePoint3d(0.0, 20.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());
}

TEST(CurveSplitTest, 六种曲线copyGeometryFrom更新几何与包围盒并拒绝异类)
{
    // 直线
    DmLine dstLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0));
    const DmObjectId lineId = dstLine.getId();
    DmLine srcLine(GePoint3d(10.0, 20.0, 0.0), GePoint3d(30.0, 40.0, 0.0));
    ASSERT_TRUE(dstLine.copyGeometryFrom(srcLine));
    EXPECT_EQ(dstLine.getId(), lineId);
    expectPointNear(dstLine.getStartpoint(), GePoint3d(10.0, 20.0, 0.0));
    expectPointNear(dstLine.getEndpoint(), GePoint3d(30.0, 40.0, 0.0));
    expectPointNear(dstLine.getMin(), GePoint3d(10.0, 20.0, 0.0));
    expectPointNear(dstLine.getMax(), GePoint3d(30.0, 40.0, 0.0));

    // 圆弧
    auto dstArc = makeArc(GePoint3d(0.0, 0.0, 0.0), 1.0, 0.0, kPi / 2.0);
    auto srcArc = makeArc(GePoint3d(5.0, 6.0, 0.0), 10.0, 0.0, kPi);
    ASSERT_TRUE(dstArc->copyGeometryFrom(*srcArc));
    expectPointNear(dstArc->getCenter(), GePoint3d(5.0, 6.0, 0.0));
    EXPECT_NEAR(dstArc->getRadius(), 10.0, 1e-6);
    expectPointNear(dstArc->getMin(), GePoint3d(-5.0, 6.0, 0.0));
    expectPointNear(dstArc->getMax(), GePoint3d(15.0, 16.0, 0.0));

    // 圆
    DmCircle dstCircle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 1.0));
    dstCircle.calculateBorders();
    DmCircle srcCircle(nullptr, CircleData(GePoint3d(4.0, 5.0, 0.0), 8.0));
    ASSERT_TRUE(dstCircle.copyGeometryFrom(srcCircle));
    expectPointNear(dstCircle.getCenter(), GePoint3d(4.0, 5.0, 0.0));
    EXPECT_NEAR(dstCircle.getRadius(), 8.0, 1e-6);
    expectPointNear(dstCircle.getMin(), GePoint3d(-4.0, -3.0, 0.0));
    expectPointNear(dstCircle.getMax(), GePoint3d(12.0, 13.0, 0.0));

    // 椭圆
    auto dstEllipse = makeEllipse(GePoint3d(0.0, 0.0, 0.0), GeVector3d(2.0, 0.0, 0.0), 0.5, true);
    auto srcEllipse = makeEllipse(GePoint3d(10.0, 20.0, 0.0), GeVector3d(6.0, 0.0, 0.0), 0.5, true);
    ASSERT_TRUE(dstEllipse->copyGeometryFrom(*srcEllipse));
    expectPointNear(dstEllipse->getCenter(), GePoint3d(10.0, 20.0, 0.0));
    expectPointNear(dstEllipse->getMin(), srcEllipse->getMin());
    expectPointNear(dstEllipse->getMax(), srcEllipse->getMax());

    // 多段线
    auto dstPoly = makePolyline({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0) },
                                { 0.0 }, std::vector<double>(2, 0.0), false);
    auto srcPoly = makePolyline({ GePoint3d(2.0, 3.0, 0.0), GePoint3d(12.0, 3.0, 0.0), GePoint3d(12.0, 15.0, 0.0) },
                                { 0.0, 0.0 }, std::vector<double>(4, 0.0), false);
    ASSERT_TRUE(dstPoly->copyGeometryFrom(*srcPoly));
    expectPointNear(dstPoly->getStartpoint(), GePoint3d(2.0, 3.0, 0.0));
    expectPointNear(dstPoly->getEndpoint(), GePoint3d(12.0, 15.0, 0.0));
    expectPointNear(dstPoly->getMin(), GePoint3d(2.0, 3.0, 0.0));
    expectPointNear(dstPoly->getMax(), GePoint3d(12.0, 15.0, 0.0));

    // 样条
    auto dstSpline = makeCubicSpline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 1.0, 0.0), GePoint3d(3.0, 0.0, 0.0) }, false);
    auto srcSpline = makeCubicSpline(
        { GePoint3d(10.0, 10.0, 0.0), GePoint3d(15.0, 20.0, 0.0), GePoint3d(20.0, 20.0, 0.0), GePoint3d(25.0, 10.0, 0.0) }, false);
    ASSERT_TRUE(dstSpline->copyGeometryFrom(*srcSpline));
    expectPointNear(dstSpline->getStartpoint(), GePoint3d(10.0, 10.0, 0.0));
    expectPointNear(dstSpline->getEndpoint(), GePoint3d(25.0, 10.0, 0.0));
    expectPointNear(dstSpline->getMin(), srcSpline->getMin());
    expectPointNear(dstSpline->getMax(), srcSpline->getMax());

    // 异类拷贝一律拒绝且不改动目标
    const GePoint3d circleCenterBefore = *dstCircle.getCenter();
    const double circleRadiusBefore = dstCircle.getRadius();
    EXPECT_FALSE(dstCircle.copyGeometryFrom(*srcArc));
    expectPointNear(dstCircle.getCenter(), circleCenterBefore);
    EXPECT_NEAR(dstCircle.getRadius(), circleRadiusBefore, 1e-6);

    EXPECT_FALSE(dstLine.copyGeometryFrom(*srcArc));
    EXPECT_FALSE(dstArc->copyGeometryFrom(srcLine));
    EXPECT_FALSE(dstEllipse->copyGeometryFrom(srcCircle));
    EXPECT_FALSE(dstPoly->copyGeometryFrom(srcLine));
    EXPECT_FALSE(dstSpline->copyGeometryFrom(srcLine));
}

TEST(CurveTrimTest, 单交点与多交点修剪保持未删侧完整并处理端点回退)
{
    // 1. 单交点修剪直线
    DmLine singleTarget(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    DmLine singleCut(GePoint3d(4.0, -5.0, 0.0), GePoint3d(4.0, 5.0, 0.0));
    std::vector<DmEntity*> singleBounds{ &singleCut };
    CurveTrimResult result;
    ASSERT_TRUE(CurveTrim::trim(singleBounds, &singleTarget, GePoint3d(2.0, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), GePoint3d(4.0, 0.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), GePoint3d(4.0, 0.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), GePoint3d(10.0, 0.0, 0.0));

    // 2. 多交点修剪直线：拾取 (3.5, 0)，未删侧 [5, 10] 不被 x=8 切碎
    DmLine multiTarget(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    DmLine b2(GePoint3d(2.0, -5.0, 0.0), GePoint3d(2.0, 5.0, 0.0));
    DmLine b5(GePoint3d(5.0, -5.0, 0.0), GePoint3d(5.0, 5.0, 0.0));
    DmLine b8(GePoint3d(8.0, -5.0, 0.0), GePoint3d(8.0, 5.0, 0.0));
    std::vector<DmEntity*> multiBounds{ &b2, &b5, &b8 };
    ASSERT_TRUE(CurveTrim::trim(multiBounds, &multiTarget, GePoint3d(3.5, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 2u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), GePoint3d(2.0, 0.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), GePoint3d(5.0, 0.0, 0.0));
    EXPECT_NEAR(asCurve(result.removed)->getLength() + sumSegmentLength(result.remaining),
                multiTarget.getLength(), 1e-6);
    bool foundLeft = false;
    bool foundRightWhole = false;
    for (const auto& seg : result.remaining)
    {
        if (asCurve(seg)->getStartpoint()->distanceTo(GePoint3d(0.0, 0.0, 0.0)) < 1e-4 &&
            asCurve(seg)->getEndpoint()->distanceTo(GePoint3d(2.0, 0.0, 0.0)) < 1e-4)
        {
            foundLeft = true;
        }
        if (asCurve(seg)->getStartpoint()->distanceTo(GePoint3d(5.0, 0.0, 0.0)) < 1e-4 &&
            asCurve(seg)->getEndpoint()->distanceTo(GePoint3d(10.0, 0.0, 0.0)) < 1e-4)
        {
            foundRightWhole = true;
        }
    }
    EXPECT_TRUE(foundLeft);
    EXPECT_TRUE(foundRightWhole);

    // 3. 多交点修剪圆：3 个交点，未删侧保持为 1 段完整圆弧
    DmCircle circle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 10.0));
    circle.calculateBorders();
    DmLine ray0(GePoint3d(0.0, 0.0, 0.0), GePoint3d(15.0, 0.0, 0.0));
    DmLine ray90(GePoint3d(0.0, 0.0, 0.0), GePoint3d(0.0, 15.0, 0.0));
    DmLine ray180(GePoint3d(0.0, 0.0, 0.0), GePoint3d(-15.0, 0.0, 0.0));
    std::vector<DmEntity*> circleBounds{ &ray0, &ray90, &ray180 };
    const GePoint3d pickArc(10.0 * std::cos(kPi / 4.0), 10.0 * std::sin(kPi / 4.0), 0.0);
    ASSERT_TRUE(CurveTrim::trim(circleBounds, &circle, pickArc, result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    EXPECT_EQ(result.removed->getTypeId(), DmArc::getClassTypeId());
    EXPECT_EQ(result.remaining[0]->getTypeId(), DmArc::getClassTypeId());
    EXPECT_NEAR(asCurve(result.removed)->getLength() + asCurve(result.remaining[0])->getLength(),
                circle.getLength(), 1e-4);

    // 4. 边界同时含目标起终点与 1 个内部交点：验证回退逻辑不受 distinct() 排序影响
    DmLine end0(GePoint3d(0.0, -5.0, 0.0), GePoint3d(0.0, 5.0, 0.0));
    DmLine end10(GePoint3d(10.0, -5.0, 0.0), GePoint3d(10.0, 5.0, 0.0));
    DmLine mid5(GePoint3d(5.0, -5.0, 0.0), GePoint3d(5.0, 5.0, 0.0));
    std::vector<DmEntity*> endpointBounds{ &end0, &end10, &mid5 };
    ASSERT_TRUE(CurveTrim::trim(endpointBounds, &multiTarget, GePoint3d(2.5, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), GePoint3d(5.0, 0.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), GePoint3d(5.0, 0.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), GePoint3d(10.0, 0.0, 0.0));
}

TEST(CurveTrimTest, 边界列表含目标自身与空指针)
{
    DmLine target(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    DmLine b1(GePoint3d(3.0, -5.0, 0.0), GePoint3d(3.0, 5.0, 0.0));
    DmLine b2(GePoint3d(7.0, -5.0, 0.0), GePoint3d(7.0, 5.0, 0.0));

    std::vector<DmEntity*> boundaries{ nullptr, &target, &b1, &b2 };
    CurveTrimResult result;
    ASSERT_TRUE(CurveTrim::trim(boundaries, &target, GePoint3d(5.0, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 2u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), GePoint3d(3.0, 0.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), GePoint3d(7.0, 0.0, 0.0));
    EXPECT_NEAR(asCurve(result.removed)->getLength() + sumSegmentLength(result.remaining),
                target.getLength(), 1e-6);
}

TEST(CurveTrimTest, 修剪保留随层画笔与显式颜色且不上预览灰)
{
    DmDocument doc;
    doc.initDoc();

    // 随层画笔保留 ByLayer（修复旧 tryTrim 展开 ByLayer 的缺陷）
    DmLine byLayerLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    DmLayer* layer = attachCustomByLayerStyle(doc, byLayerLine, QStringLiteral("TrimByLayer"));
    ASSERT_NE(layer, nullptr);
    DmLine cutter(GePoint3d(5.0, -5.0, 0.0), GePoint3d(5.0, 5.0, 0.0));
    std::vector<DmEntity*> bounds{ &cutter };
    CurveTrimResult result;
    ASSERT_TRUE(CurveTrim::trim(bounds, &byLayerLine, GePoint3d(2.0, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectInheritedByLayerAttributes(result.remaining, layer);
    EXPECT_EQ(result.removed->getLayer(false), layer);
    EXPECT_TRUE(result.removed->getPen(false).getColor().isByLayer());
    EXPECT_EQ(result.removed->getPen(false).getWidth(), DM::WidthByLayer);
    EXPECT_TRUE(DmLineTypeTable::isByLayer(result.removed->getPen(false).getLineType()));

    // 显式颜色不被改成预览灰 (70, 70, 70)
    DmLine coloredLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    coloredLine.setPen(DmPen(DmColor(200, 10, 20), DM::Width05, DmTypedId<DmLineType>{}));
    ASSERT_TRUE(CurveTrim::trim(bounds, &coloredLine, GePoint3d(2.0, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    EXPECT_EQ(result.removed->getPen(false).getColor().red(), 200);
    EXPECT_EQ(result.removed->getPen(false).getColor().green(), 10);
    EXPECT_EQ(result.removed->getPen(false).getColor().blue(), 20);
}

TEST(CurveTrimTest, 修剪拒绝锁定隐藏冻结及无效输入并清空输出)
{
    auto resetDirtyResult = [](CurveTrimResult& res) {
        res.remaining.clear();
        res.remaining.push_back(std::make_unique<DmLine>(GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0)));
        res.removed = std::make_unique<DmLine>(GePoint3d(3.0, 3.0, 0.0), GePoint3d(4.0, 4.0, 0.0));
    };

    DmDocument doc;
    doc.initDoc();
    auto* stateLayer = new DmLayer();
    stateLayer->setDocument(&doc);
    stateLayer->setData(DmLayerData(
        QStringLiteral("TrimStateLayer"),
        DmPen(DmColor(255, 255, 255), DM::Width05, doc.getLineTypeTable()->continuousId()),
        false, false));
    ASSERT_TRUE(doc.getLayerTable()->add_direct(stateLayer));

    DmLine target(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    target.setLayer(stateLayer);
    DmLine cutter(GePoint3d(5.0, -5.0, 0.0), GePoint3d(5.0, 5.0, 0.0));
    DmLine disjoint(GePoint3d(20.0, -5.0, 0.0), GePoint3d(20.0, 5.0, 0.0));
    std::vector<DmEntity*> bounds{ &cutter };
    std::vector<DmEntity*> disjointBounds{ &disjoint };
    CurveTrimResult result;

    // 锁定图层
    stateLayer->lock(true);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &target, GePoint3d(2.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    stateLayer->lock(false);

    // 冻结图层
    stateLayer->freeze(true);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &target, GePoint3d(2.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    stateLayer->freeze(false);

    // 隐藏实体
    target.setVisible(false);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &target, GePoint3d(2.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    target.setVisible(true);

    // 不可打断实体
    DmPoint point(nullptr, PointData(GePoint3d(5.0, 0.0, 0.0)));
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &point, GePoint3d(5.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    // 无交点
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(disjointBounds, &target, GePoint3d(2.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    // 无效拾取点
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &target, invalidPoint(), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
}

TEST(CurveTrimTest, 两点打断支持开曲线与闭合曲线并保留原画笔)
{
    DmDocument doc;
    doc.initDoc();

    // 1. 开直线正序/反序两内点打断 -> 2 段保留 + 1 段移除
    DmLine line(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    DmLayer* layer = attachCustomByLayerStyle(doc, line, QStringLiteral("BreakByLayer"));
    ASSERT_NE(layer, nullptr);
    CurveTrimResult result;
    ASSERT_TRUE(CurveTrim::breakBetween(&line, GePoint3d(3.0, 0.0, 0.0), GePoint3d(7.0, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 2u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), GePoint3d(3.0, 0.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), GePoint3d(7.0, 0.0, 0.0));
    expectInheritedByLayerAttributes(result.remaining, layer);
    EXPECT_TRUE(result.removed->getPen(false).getColor().isByLayer());

    ASSERT_TRUE(CurveTrim::breakBetween(&line, GePoint3d(7.0, 0.0, 0.0), GePoint3d(3.0, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 2u);
    EXPECT_NEAR(asCurve(result.removed)->getLength(), 4.0, 1e-6);
    EXPECT_NEAR(sumSegmentLength(result.remaining), 6.0, 1e-6);

    // 端点 + 内点打断 -> 1 段保留 + 1 段移除
    ASSERT_TRUE(CurveTrim::breakBetween(&line, GePoint3d(0.0, 0.0, 0.0), GePoint3d(4.0, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), GePoint3d(4.0, 0.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), GePoint3d(4.0, 0.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), GePoint3d(10.0, 0.0, 0.0));

    // 显式颜色 removed 不改为预览灰
    DmLine colored(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    colored.setPen(DmPen(DmColor(10, 200, 30), DM::Width05, DmTypedId<DmLineType>{}));
    ASSERT_TRUE(CurveTrim::breakBetween(&colored, GePoint3d(2.0, 0.0, 0.0), GePoint3d(6.0, 0.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    EXPECT_EQ(result.removed->getPen(false).getColor().red(), 10);
    EXPECT_EQ(result.removed->getPen(false).getColor().green(), 200);
    EXPECT_EQ(result.removed->getPen(false).getColor().blue(), 30);

    // 2. 闭合圆 -> removed 为 first->second，remaining[0] 为补弧，均为 DmArc
    DmCircle circle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 10.0));
    circle.calculateBorders();
    const GePoint3d c1(10.0, 0.0, 0.0);
    const GePoint3d c2(0.0, 10.0, 0.0);
    ASSERT_TRUE(CurveTrim::breakBetween(&circle, c1, c2, result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    EXPECT_EQ(result.removed->getTypeId(), DmArc::getClassTypeId());
    EXPECT_EQ(result.remaining[0]->getTypeId(), DmArc::getClassTypeId());
    expectPointNear(asCurve(result.removed)->getStartpoint(), c1);
    expectPointNear(asCurve(result.removed)->getEndpoint(), c2);
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), c2);
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), c1);

    // 3. 闭合椭圆 -> removed 为 first->second，remaining[0] 为补段
    auto closedEllipse = makeEllipse(GePoint3d(0.0, 0.0, 0.0), GeVector3d(10.0, 0.0, 0.0), 0.5, true);
    const GePoint3d e1 = closedEllipse->getEllipsePoint(0.0);
    const GePoint3d e2 = closedEllipse->getEllipsePoint(kPi / 2.0);
    ASSERT_TRUE(CurveTrim::breakBetween(closedEllipse.get(), e1, e2, result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), e1);
    expectPointNear(asCurve(result.removed)->getEndpoint(), e2);
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), e2);
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), e1);

    // 4. 闭合样条 -> removed 与 remaining[0] 符合 splitBetween 约定顺序
    auto closedSpline = makeCubicSpline(
        { GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), GePoint3d(10.0, 10.0, 0.0), GePoint3d(0.0, 10.0, 0.0) }, true);
    ASSERT_TRUE(closedSpline->isValid());
    double t1 = 0.0;
    double t2 = 0.0;
    closedSpline->getDomainOfDefinition(t1, t2);
    const auto s1Opt = closedSpline->evaluate(t1 + (t2 - t1) * 0.2);
    const auto s2Opt = closedSpline->evaluate(t1 + (t2 - t1) * 0.6);
    ASSERT_TRUE(s1Opt.has_value() && s2Opt.has_value());
    const GePoint3d s1 = *s1Opt;
    const GePoint3d s2 = *s2Opt;
    std::vector<std::unique_ptr<DmEntity>> rawPieces;
    ASSERT_TRUE(closedSpline->splitBetween(s1, s2, rawPieces));
    ASSERT_EQ(rawPieces.size(), 2u);
    ASSERT_TRUE(CurveTrim::breakBetween(closedSpline.get(), s1, s2, result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), *asCurve(rawPieces[0])->getStartpoint());
    expectPointNear(asCurve(result.removed)->getEndpoint(), *asCurve(rawPieces[0])->getEndpoint());
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), *asCurve(rawPieces[1])->getStartpoint());
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), *asCurve(rawPieces[1])->getEndpoint());

    // 5. 拒绝锁定、隐藏、非曲线、无效点、两点重合与离曲线点并清空输出
    auto resetDirtyResult = [](CurveTrimResult& res) {
        res.remaining.clear();
        res.remaining.push_back(std::make_unique<DmLine>(GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0)));
        res.removed = std::make_unique<DmLine>(GePoint3d(3.0, 3.0, 0.0), GePoint3d(4.0, 4.0, 0.0));
    };

    layer->lock(true);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, GePoint3d(2.0, 0.0, 0.0), GePoint3d(6.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    layer->lock(false);

    line.setVisible(false);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, GePoint3d(2.0, 0.0, 0.0), GePoint3d(6.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    line.setVisible(true);

    DmPoint point(nullptr, PointData(GePoint3d(5.0, 0.0, 0.0)));
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&point, GePoint3d(5.0, 0.0, 0.0), GePoint3d(6.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, invalidPoint(), GePoint3d(6.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, GePoint3d(4.0, 0.0, 0.0), GePoint3d(4.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, GePoint3d(2.0, 5.0, 0.0), GePoint3d(6.0, 0.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
}
