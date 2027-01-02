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
#include "DmEntityContainer.h"
#include "DmLayer.h"
#include "DmLine.h"
#include "DmLineTypeTable.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmSpline.h"
#include "DmText.h"
#include "DmVector.h"
#include "EllipseData.h"
#include "GeometryMethods.h"
#include "LineData.h"
#include "PointData.h"
#include "PolylineData.h"
#include "SplineData.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;

/// @brief 断言二维点坐标在给定容差内接近期望值
void expectPointNear(const DmVector& got, const DmVector& expected, double tol = 1e-4)
{
    ASSERT_TRUE(got.valid);
    EXPECT_NEAR(got.x, expected.x, tol);
    EXPECT_NEAR(got.y, expected.y, tol);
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
std::unique_ptr<DmArc> makeArc(const DmVector& center, double radius,
                               double startAngle, double endAngle,
                               bool clockwise = false)
{
    auto arc = std::make_unique<DmArc>(
        nullptr, ArcData(center, DmVector(0.0, 0.0, 1.0), radius, startAngle, endAngle));
    if (clockwise)
    {
        arc->setClockwise(true);
    }
    arc->calculateBorders();
    return arc;
}

/// @brief 构造椭圆或椭圆弧
std::unique_ptr<DmEllipse> makeEllipse(const DmVector& center, const DmVector& majorP,
                                       double ratio, bool closed,
                                       double startParam = 0.0, double endParam = 0.0)
{
    auto ell = std::make_unique<DmEllipse>(
        nullptr, EllipseData(center, majorP, DmVector(0.0, 0.0, 1.0), ratio, closed, startParam, endParam));
    ell->calculateBorders();
    return ell;
}

/// @brief 构造控制点 3 次样条曲线（开或闭合）
std::unique_ptr<DmSpline> makeCubicSpline(const std::vector<DmVector>& ctrlPts, bool closed)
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
        DmVector pt1;
        DmVector pt2;
        poly.getSegmentInfoAt(i, bulge, pt1, pt2);
        if (std::fabs(bulge) < 1e-5)
        {
            total += pt1.distanceTo(pt2);
        }
        else
        {
            DmVector center;
            DmVector normal;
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
std::unique_ptr<DmPolyline> makePolyline(const std::vector<DmVector>& vertices,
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
        EXPECT_EQ(seg->getParent(), nullptr);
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
    DmPoint point(nullptr, PointData(DmVector(1.0, 2.0)));
    DmText text;
    EXPECT_EQ(yicad_dynamic_cast<const DmCurve>(&point), nullptr);
    EXPECT_EQ(yicad_dynamic_cast<const DmCurve>(&text), nullptr);

    DmLine line(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    auto arc = makeArc(DmVector(0.0, 0.0), 5.0, 0.0, kPi);
    DmCircle circle(nullptr, CircleData(DmVector(0.0, 0.0), 5.0));
    auto openEllipse = makeEllipse(DmVector(0.0, 0.0), DmVector(10.0, 0.0), 0.5, false, 0.0, kPi);
    auto closedEllipse = makeEllipse(DmVector(0.0, 0.0), DmVector(10.0, 0.0), 0.5, true);
    auto openPoly = makePolyline({ DmVector(0.0, 0.0), DmVector(5.0, 0.0), DmVector(5.0, 5.0) },
                                 { 0.0, 0.0 }, std::vector<double>(4, 0.0), false);
    auto closedPoly = makePolyline({ DmVector(0.0, 0.0), DmVector(5.0, 0.0), DmVector(5.0, 5.0) },
                                   { 0.0, 0.0, 0.0 }, std::vector<double>(6, 0.0), true);
    auto openSpline = makeCubicSpline(
        { DmVector(0.0, 0.0), DmVector(3.0, 4.0), DmVector(6.0, 4.0), DmVector(9.0, 0.0) }, false);
    auto closedSpline = makeCubicSpline(
        { DmVector(0.0, 0.0), DmVector(10.0, 0.0), DmVector(10.0, 10.0), DmVector(0.0, 10.0) }, true);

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
    DmLine line(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    line.calculateBorders();

    std::vector<std::unique_ptr<DmEntity>> segs;
    ASSERT_TRUE(line.splitAt(DmVector(4.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectPointNear(asCurve(segs[0])->getStartpoint(), DmVector(0.0, 0.0));
    expectPointNear(asCurve(segs[0])->getEndpoint(), DmVector(4.0, 0.0));
    expectPointNear(asCurve(segs[1])->getStartpoint(), DmVector(4.0, 0.0));
    expectPointNear(asCurve(segs[1])->getEndpoint(), DmVector(10.0, 0.0));
    EXPECT_NEAR(sumSegmentLength(segs), line.getLength(), 1e-6);

    // 两内点打断 -> 3 段
    ASSERT_TRUE(line.splitBetween(DmVector(3.0, 0.0), DmVector(7.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 3u);
    EXPECT_NEAR(sumSegmentLength(segs), line.getLength(), 1e-6);

    // 关键回归：第一点恰在起点上时回退按第二点切出 2 段
    ASSERT_TRUE(line.splitBetween(DmVector(0.0, 0.0), DmVector(6.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectPointNear(asCurve(segs[0])->getStartpoint(), DmVector(0.0, 0.0));
    expectPointNear(asCurve(segs[0])->getEndpoint(), DmVector(6.0, 0.0));
    expectPointNear(asCurve(segs[1])->getStartpoint(), DmVector(6.0, 0.0));
    expectPointNear(asCurve(segs[1])->getEndpoint(), DmVector(10.0, 0.0));

    // 第二点恰在终点上时仍返回 2 段
    ASSERT_TRUE(line.splitBetween(DmVector(6.0, 0.0), DmVector(10.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_NEAR(sumSegmentLength(segs), line.getLength(), 1e-6);

    // 两点分别在起终点时不能切出分段
    EXPECT_FALSE(line.splitBetween(DmVector(0.0, 0.0), DmVector(10.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());
}

TEST(CurveSplitTest, 逆时针与顺时针圆弧打断)
{
    auto ccwArc = makeArc(DmVector(0.0, 0.0), 10.0, 0.0, kPi, false);
    const DmVector midPt(0.0, 10.0);
    std::vector<std::unique_ptr<DmEntity>> segs;

    ASSERT_TRUE(ccwArc->splitAt(midPt, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_NEAR(sumSegmentLength(segs), ccwArc->getLength(), 1e-5);
    expectPointNear(asCurve(segs[0])->getStartpoint(), ccwArc->getStartpoint());
    expectPointNear(asCurve(segs[0])->getEndpoint(), midPt);
    expectPointNear(asCurve(segs[1])->getStartpoint(), midPt);
    expectPointNear(asCurve(segs[1])->getEndpoint(), ccwArc->getEndpoint());

    auto* arc0 = static_cast<DmArc*>(segs[0].get());
    auto* arc1 = static_cast<DmArc*>(segs[1].get());
    EXPECT_FALSE(arc0->isClockwise());
    EXPECT_FALSE(arc1->isClockwise());

    // 顺时针圆弧单点打断保持顺时针属性与总弧长
    auto cwArc = makeArc(DmVector(0.0, 0.0), 10.0, 0.0, kPi, true);
    ASSERT_TRUE(cwArc->splitAt(midPt, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_NEAR(sumSegmentLength(segs), cwArc->getLength(), 1e-5);
    EXPECT_TRUE(static_cast<DmArc*>(segs[0].get())->isClockwise());
    EXPECT_TRUE(static_cast<DmArc*>(segs[1].get())->isClockwise());
    expectValidBorders(*segs[0]);
    expectValidBorders(*segs[1]);

    // 两内点打断与端点回退
    const DmVector p1(10.0 * std::cos(kPi / 3.0), 10.0 * std::sin(kPi / 3.0));
    const DmVector p2(10.0 * std::cos(2.0 * kPi / 3.0), 10.0 * std::sin(2.0 * kPi / 3.0));
    ASSERT_TRUE(ccwArc->splitBetween(p1, p2, segs));
    ASSERT_EQ(segs.size(), 3u);
    EXPECT_NEAR(sumSegmentLength(segs), ccwArc->getLength(), 1e-5);

    ASSERT_TRUE(ccwArc->splitBetween(ccwArc->getStartpoint(), p2, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_NEAR(sumSegmentLength(segs), ccwArc->getLength(), 1e-5);
}

TEST(CurveSplitTest, 开椭圆弧打断与端点回退)
{
    auto ell = makeEllipse(DmVector(0.0, 0.0), DmVector(10.0, 0.0), 0.5, false, 0.0, kPi);
    const DmVector cutPt = ell->getEllipsePoint(kPi / 2.0);
    std::vector<std::unique_ptr<DmEntity>> segs;

    ASSERT_TRUE(ell->splitAt(cutPt, segs));
    ASSERT_EQ(segs.size(), 2u);
    auto* e0 = static_cast<DmEllipse*>(segs[0].get());
    auto* e1 = static_cast<DmEllipse*>(segs[1].get());
    EXPECT_FALSE(e0->isClosed());
    EXPECT_FALSE(e1->isClosed());
    expectPointNear(e0->getStartpoint(), ell->getStartpoint());
    expectPointNear(e0->getEndpoint(), cutPt);
    expectPointNear(e1->getStartpoint(), cutPt);
    expectPointNear(e1->getEndpoint(), ell->getEndpoint());

    const DmVector p1 = ell->getEllipsePoint(kPi / 3.0);
    const DmVector p2 = ell->getEllipsePoint(2.0 * kPi / 3.0);
    ASSERT_TRUE(ell->splitBetween(p1, p2, segs));
    ASSERT_EQ(segs.size(), 3u);

    ASSERT_TRUE(ell->splitBetween(ell->getStartpoint(), p2, segs));
    ASSERT_EQ(segs.size(), 2u);
}

TEST(CurveSplitTest, 多段线顶点与直线圆弧段及闭合段打断)
{
    std::vector<std::unique_ptr<DmEntity>> segs;

    // 1. 开多段线顶点打断
    auto openVertexPoly = makePolyline(
        { DmVector(0.0, 0.0), DmVector(10.0, 0.0), DmVector(10.0, 10.0) },
        { 0.0, 0.0 },
        { 0.0, 0.0, 0.0, 0.0 },
        false);
    ASSERT_TRUE(openVertexPoly->splitAt(DmVector(10.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectPointNear(asCurve(segs[0])->getStartpoint(), DmVector(0.0, 0.0));
    expectPointNear(asCurve(segs[0])->getEndpoint(), DmVector(10.0, 0.0));
    expectPointNear(asCurve(segs[1])->getStartpoint(), DmVector(10.0, 0.0));
    expectPointNear(asCurve(segs[1])->getEndpoint(), DmVector(10.0, 10.0));

    // 2. 闭合多段线非首顶点打断 -> 2 段开多段线，第二段末点补回首顶点
    auto closedPoly = makePolyline(
        { DmVector(0.0, 0.0), DmVector(10.0, 0.0), DmVector(10.0, 10.0), DmVector(0.0, 10.0) },
        { 0.0, 0.0, 0.0, 0.0 },
        { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 0.0, 2.0 },
        true);
    ASSERT_TRUE(closedPoly->splitAt(DmVector(10.0, 10.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    auto* cp0 = static_cast<DmPolyline*>(segs[0].get());
    auto* cp1 = static_cast<DmPolyline*>(segs[1].get());
    EXPECT_FALSE(cp0->isClosed());
    EXPECT_FALSE(cp1->isClosed());
    expectPointNear(cp1->getEndpoint(), DmVector(0.0, 0.0));

    // 3. 直线段非顶点打断与线宽插值
    auto taperedLinePoly = makePolyline(
        { DmVector(0.0, 0.0), DmVector(10.0, 0.0) },
        { 0.0 },
        { 1.0, 5.0 },
        false);
    ASSERT_TRUE(taperedLinePoly->splitAt(DmVector(2.5, 0.0), segs));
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
        { DmVector(0.0, 0.0), DmVector(10.0, 0.0) },
        { 1.0 },
        { 0.0, 4.0 },
        false);
    ASSERT_TRUE(ccwBulgePoly->splitAt(DmVector(5.0, -5.0), segs));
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
        { DmVector(0.0, 0.0), DmVector(10.0, 0.0) },
        { -1.0 },
        { 2.0, 6.0 },
        false);
    ASSERT_TRUE(cwBulgePoly->splitAt(DmVector(5.0, 5.0), segs));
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
    ASSERT_TRUE(closedPoly->splitAt(DmVector(0.0, 5.0), segs));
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
    expectPointNear(lastSegP1->getEndpoint(), DmVector(0.0, 0.0));

    // 7. 开多段线两点打断与端点回退
    ASSERT_TRUE(openVertexPoly->splitBetween(DmVector(3.0, 0.0), DmVector(7.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 3u);
    ASSERT_TRUE(openVertexPoly->splitBetween(DmVector(0.0, 0.0), DmVector(5.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
}

TEST(CurveSplitTest, 开样条曲线单点与两点打断及端点回退)
{
    auto spline = makeCubicSpline(
        { DmVector(0.0, 0.0), DmVector(4.0, 6.0), DmVector(8.0, 6.0), DmVector(12.0, 0.0) }, false);
    ASSERT_TRUE(spline->isValid());

    double t1 = 0.0;
    double t2 = 0.0;
    spline->getDomainOfDefinition(t1, t2);
    const DmVector pMid = spline->evaluate(t1 + (t2 - t1) * 0.5);
    const DmVector pA = spline->evaluate(t1 + (t2 - t1) * 0.3);
    const DmVector pB = spline->evaluate(t1 + (t2 - t1) * 0.7);

    std::vector<std::unique_ptr<DmEntity>> segs;
    ASSERT_TRUE(spline->splitAt(pMid, segs));
    ASSERT_EQ(segs.size(), 2u);
    expectPointNear(asCurve(segs[0])->getStartpoint(), spline->getStartpoint());
    expectPointNear(asCurve(segs[0])->getEndpoint(), pMid);
    expectPointNear(asCurve(segs[1])->getStartpoint(), pMid);
    expectPointNear(asCurve(segs[1])->getEndpoint(), spline->getEndpoint());

    ASSERT_TRUE(spline->splitBetween(pA, pB, segs));
    ASSERT_EQ(segs.size(), 3u);

    ASSERT_TRUE(spline->splitBetween(spline->getStartpoint(), pB, segs));
    ASSERT_EQ(segs.size(), 2u);
}

TEST(CurveSplitTest, 闭合曲线单点拒绝且两点打断输出约定顺序)
{
    std::vector<std::unique_ptr<DmEntity>> segs;

    // 1. 圆
    DmCircle circle(nullptr, CircleData(DmVector(0.0, 0.0), 10.0));
    circle.calculateBorders();
    EXPECT_FALSE(circle.splitAt(DmVector(10.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());

    const DmVector c1(10.0, 0.0);
    const DmVector c2(0.0, 10.0);
    ASSERT_TRUE(circle.splitBetween(c1, c2, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_EQ(segs[0]->getEntityType(), DM::EntityArc);
    EXPECT_EQ(segs[1]->getEntityType(), DM::EntityArc);
    expectPointNear(asCurve(segs[0])->getStartpoint(), c1);
    expectPointNear(asCurve(segs[0])->getEndpoint(), c2);
    expectPointNear(asCurve(segs[1])->getStartpoint(), c2);
    expectPointNear(asCurve(segs[1])->getEndpoint(), c1);
    EXPECT_NEAR(sumSegmentLength(segs), circle.getLength(), 1e-5);

    // 2. 闭合椭圆
    auto closedEllipse = makeEllipse(DmVector(0.0, 0.0), DmVector(10.0, 0.0), 0.5, true);
    EXPECT_FALSE(closedEllipse->splitAt(DmVector(10.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());

    const DmVector e1 = closedEllipse->getEllipsePoint(0.0);
    const DmVector e2 = closedEllipse->getEllipsePoint(kPi / 2.0);
    ASSERT_TRUE(closedEllipse->splitBetween(e1, e2, segs));
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_EQ(segs[0]->getEntityType(), DM::EntityEllipse);
    EXPECT_EQ(segs[1]->getEntityType(), DM::EntityEllipse);
    EXPECT_FALSE(static_cast<DmEllipse*>(segs[0].get())->isClosed());
    EXPECT_FALSE(static_cast<DmEllipse*>(segs[1].get())->isClosed());
    expectPointNear(asCurve(segs[0])->getStartpoint(), e1);
    expectPointNear(asCurve(segs[0])->getEndpoint(), e2);
    expectPointNear(asCurve(segs[1])->getStartpoint(), e2);
    expectPointNear(asCurve(segs[1])->getEndpoint(), e1);

    // 3. 闭合样条
    auto closedSpline = makeCubicSpline(
        { DmVector(0.0, 0.0), DmVector(10.0, 0.0), DmVector(10.0, 10.0), DmVector(0.0, 10.0) }, true);
    ASSERT_TRUE(closedSpline->isValid());
    double t1 = 0.0;
    double t2 = 0.0;
    closedSpline->getDomainOfDefinition(t1, t2);
    const DmVector s1 = closedSpline->evaluate(t1 + (t2 - t1) * 0.2);
    const DmVector s2 = closedSpline->evaluate(t1 + (t2 - t1) * 0.6);

    EXPECT_FALSE(closedSpline->splitAt(s1, segs));
    EXPECT_TRUE(segs.empty());

    ASSERT_TRUE(closedSpline->splitBetween(s1, s2, segs));
    ASSERT_EQ(segs.size(), 2u);
    for (const auto& seg : segs)
    {
        EXPECT_EQ(seg->getEntityType(), DM::EntitySpline);
        auto* sp = static_cast<DmSpline*>(seg.get());
        EXPECT_FALSE(sp->isClosed());
        EXPECT_TRUE(sp->isValid());
        EXPECT_TRUE(sp->getStartpoint().distanceTo(s1) < 1e-3 || sp->getStartpoint().distanceTo(s2) < 1e-3);
        EXPECT_TRUE(sp->getEndpoint().distanceTo(s1) < 1e-3 || sp->getEndpoint().distanceTo(s2) < 1e-3);
    }
}

TEST(CurveSplitTest, 子段保留随层画笔与图层并清空父指针)
{
    DmDocument doc;
    doc.initDoc();

    DmLine line(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    DmLayer* layer = attachCustomByLayerStyle(doc, line, QStringLiteral("SplitLayerLine"));
    ASSERT_NE(layer, nullptr);
    std::vector<std::unique_ptr<DmEntity>> segs;
    ASSERT_TRUE(line.splitAt(DmVector(5.0, 0.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectInheritedByLayerAttributes(segs, layer);

    DmCircle circle(nullptr, CircleData(DmVector(0.0, 0.0), 10.0));
    circle.setLayer(layer);
    circle.setPen(line.getPen(false));
    ASSERT_TRUE(circle.splitBetween(DmVector(10.0, 0.0), DmVector(0.0, 10.0), segs));
    ASSERT_EQ(segs.size(), 2u);
    expectInheritedByLayerAttributes(segs, layer);
}

TEST(CurveSplitTest, 失败用例清空输出列表)
{
    DmLine line(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    DmCircle circle(nullptr, CircleData(DmVector(0.0, 0.0), 10.0));
    std::vector<std::unique_ptr<DmEntity>> segs;

    segs.push_back(std::make_unique<DmLine>(DmVector(1.0, 1.0), DmVector(2.0, 2.0)));
    EXPECT_FALSE(line.splitAt(DmVector(false), segs));
    EXPECT_TRUE(segs.empty());

    segs.push_back(std::make_unique<DmLine>(DmVector(1.0, 1.0), DmVector(2.0, 2.0)));
    EXPECT_FALSE(line.splitAt(DmVector(5.0, 5.0), segs));
    EXPECT_TRUE(segs.empty());

    segs.push_back(std::make_unique<DmLine>(DmVector(1.0, 1.0), DmVector(2.0, 2.0)));
    EXPECT_FALSE(line.splitAt(DmVector(0.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());

    segs.push_back(std::make_unique<DmLine>(DmVector(1.0, 1.0), DmVector(2.0, 2.0)));
    EXPECT_FALSE(line.splitBetween(DmVector(5.0, 0.0), DmVector(5.0, 0.0), segs));
    EXPECT_TRUE(segs.empty());

    segs.push_back(std::make_unique<DmLine>(DmVector(1.0, 1.0), DmVector(2.0, 2.0)));
    EXPECT_FALSE(circle.splitBetween(DmVector(20.0, 0.0), DmVector(0.0, 20.0), segs));
    EXPECT_TRUE(segs.empty());
}

TEST(CurveSplitTest, 六种曲线copyGeometryFrom更新几何与包围盒并拒绝异类)
{
    // 直线
    DmLine dstLine(DmVector(0.0, 0.0), DmVector(1.0, 0.0));
    const DmObjectId lineId = dstLine.getId();
    DmLine srcLine(DmVector(10.0, 20.0), DmVector(30.0, 40.0));
    ASSERT_TRUE(dstLine.copyGeometryFrom(srcLine));
    EXPECT_EQ(dstLine.getId(), lineId);
    expectPointNear(dstLine.getStartpoint(), DmVector(10.0, 20.0));
    expectPointNear(dstLine.getEndpoint(), DmVector(30.0, 40.0));
    expectPointNear(dstLine.getMin(), DmVector(10.0, 20.0));
    expectPointNear(dstLine.getMax(), DmVector(30.0, 40.0));

    // 圆弧
    auto dstArc = makeArc(DmVector(0.0, 0.0), 1.0, 0.0, kPi / 2.0);
    auto srcArc = makeArc(DmVector(5.0, 6.0), 10.0, 0.0, kPi);
    ASSERT_TRUE(dstArc->copyGeometryFrom(*srcArc));
    expectPointNear(dstArc->getCenter(), DmVector(5.0, 6.0));
    EXPECT_NEAR(dstArc->getRadius(), 10.0, 1e-6);
    expectPointNear(dstArc->getMin(), DmVector(-5.0, 6.0));
    expectPointNear(dstArc->getMax(), DmVector(15.0, 16.0));

    // 圆
    DmCircle dstCircle(nullptr, CircleData(DmVector(0.0, 0.0), 1.0));
    dstCircle.calculateBorders();
    DmCircle srcCircle(nullptr, CircleData(DmVector(4.0, 5.0), 8.0));
    ASSERT_TRUE(dstCircle.copyGeometryFrom(srcCircle));
    expectPointNear(dstCircle.getCenter(), DmVector(4.0, 5.0));
    EXPECT_NEAR(dstCircle.getRadius(), 8.0, 1e-6);
    expectPointNear(dstCircle.getMin(), DmVector(-4.0, -3.0));
    expectPointNear(dstCircle.getMax(), DmVector(12.0, 13.0));

    // 椭圆
    auto dstEllipse = makeEllipse(DmVector(0.0, 0.0), DmVector(2.0, 0.0), 0.5, true);
    auto srcEllipse = makeEllipse(DmVector(10.0, 20.0), DmVector(6.0, 0.0), 0.5, true);
    ASSERT_TRUE(dstEllipse->copyGeometryFrom(*srcEllipse));
    expectPointNear(dstEllipse->getCenter(), DmVector(10.0, 20.0));
    expectPointNear(dstEllipse->getMin(), srcEllipse->getMin());
    expectPointNear(dstEllipse->getMax(), srcEllipse->getMax());

    // 多段线
    auto dstPoly = makePolyline({ DmVector(0.0, 0.0), DmVector(1.0, 0.0) },
                                { 0.0 }, std::vector<double>(2, 0.0), false);
    auto srcPoly = makePolyline({ DmVector(2.0, 3.0), DmVector(12.0, 3.0), DmVector(12.0, 15.0) },
                                { 0.0, 0.0 }, std::vector<double>(4, 0.0), false);
    ASSERT_TRUE(dstPoly->copyGeometryFrom(*srcPoly));
    expectPointNear(dstPoly->getStartpoint(), DmVector(2.0, 3.0));
    expectPointNear(dstPoly->getEndpoint(), DmVector(12.0, 15.0));
    expectPointNear(dstPoly->getMin(), DmVector(2.0, 3.0));
    expectPointNear(dstPoly->getMax(), DmVector(12.0, 15.0));

    // 样条
    auto dstSpline = makeCubicSpline(
        { DmVector(0.0, 0.0), DmVector(1.0, 1.0), DmVector(2.0, 1.0), DmVector(3.0, 0.0) }, false);
    auto srcSpline = makeCubicSpline(
        { DmVector(10.0, 10.0), DmVector(15.0, 20.0), DmVector(20.0, 20.0), DmVector(25.0, 10.0) }, false);
    ASSERT_TRUE(dstSpline->copyGeometryFrom(*srcSpline));
    expectPointNear(dstSpline->getStartpoint(), DmVector(10.0, 10.0));
    expectPointNear(dstSpline->getEndpoint(), DmVector(25.0, 10.0));
    expectPointNear(dstSpline->getMin(), srcSpline->getMin());
    expectPointNear(dstSpline->getMax(), srcSpline->getMax());

    // 异类拷贝一律拒绝且不改动目标
    const DmVector circleCenterBefore = dstCircle.getCenter();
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
    DmLine singleTarget(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    DmLine singleCut(DmVector(4.0, -5.0), DmVector(4.0, 5.0));
    std::vector<DmEntity*> singleBounds{ &singleCut };
    CurveTrimResult result;
    ASSERT_TRUE(CurveTrim::trim(singleBounds, &singleTarget, DmVector(2.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), DmVector(0.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), DmVector(4.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), DmVector(4.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), DmVector(10.0, 0.0));

    // 2. 多交点修剪直线：拾取 (3.5, 0)，未删侧 [5, 10] 不被 x=8 切碎
    DmLine multiTarget(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    DmLine b2(DmVector(2.0, -5.0), DmVector(2.0, 5.0));
    DmLine b5(DmVector(5.0, -5.0), DmVector(5.0, 5.0));
    DmLine b8(DmVector(8.0, -5.0), DmVector(8.0, 5.0));
    std::vector<DmEntity*> multiBounds{ &b2, &b5, &b8 };
    ASSERT_TRUE(CurveTrim::trim(multiBounds, &multiTarget, DmVector(3.5, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 2u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), DmVector(2.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), DmVector(5.0, 0.0));
    EXPECT_NEAR(asCurve(result.removed)->getLength() + sumSegmentLength(result.remaining),
                multiTarget.getLength(), 1e-6);
    bool foundLeft = false;
    bool foundRightWhole = false;
    for (const auto& seg : result.remaining)
    {
        if (asCurve(seg)->getStartpoint().distanceTo(DmVector(0.0, 0.0)) < 1e-4 &&
            asCurve(seg)->getEndpoint().distanceTo(DmVector(2.0, 0.0)) < 1e-4)
        {
            foundLeft = true;
        }
        if (asCurve(seg)->getStartpoint().distanceTo(DmVector(5.0, 0.0)) < 1e-4 &&
            asCurve(seg)->getEndpoint().distanceTo(DmVector(10.0, 0.0)) < 1e-4)
        {
            foundRightWhole = true;
        }
    }
    EXPECT_TRUE(foundLeft);
    EXPECT_TRUE(foundRightWhole);

    // 3. 多交点修剪圆：3 个交点，未删侧保持为 1 段完整圆弧
    DmCircle circle(nullptr, CircleData(DmVector(0.0, 0.0), 10.0));
    circle.calculateBorders();
    DmLine ray0(DmVector(0.0, 0.0), DmVector(15.0, 0.0));
    DmLine ray90(DmVector(0.0, 0.0), DmVector(0.0, 15.0));
    DmLine ray180(DmVector(0.0, 0.0), DmVector(-15.0, 0.0));
    std::vector<DmEntity*> circleBounds{ &ray0, &ray90, &ray180 };
    const DmVector pickArc(10.0 * std::cos(kPi / 4.0), 10.0 * std::sin(kPi / 4.0));
    ASSERT_TRUE(CurveTrim::trim(circleBounds, &circle, pickArc, result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    EXPECT_EQ(result.removed->getEntityType(), DM::EntityArc);
    EXPECT_EQ(result.remaining[0]->getEntityType(), DM::EntityArc);
    EXPECT_NEAR(asCurve(result.removed)->getLength() + asCurve(result.remaining[0])->getLength(),
                circle.getLength(), 1e-4);

    // 4. 边界同时含目标起终点与 1 个内部交点：验证回退逻辑不受 distinct() 排序影响
    DmLine end0(DmVector(0.0, -5.0), DmVector(0.0, 5.0));
    DmLine end10(DmVector(10.0, -5.0), DmVector(10.0, 5.0));
    DmLine mid5(DmVector(5.0, -5.0), DmVector(5.0, 5.0));
    std::vector<DmEntity*> endpointBounds{ &end0, &end10, &mid5 };
    ASSERT_TRUE(CurveTrim::trim(endpointBounds, &multiTarget, DmVector(2.5, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), DmVector(0.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), DmVector(5.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), DmVector(5.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), DmVector(10.0, 0.0));
}

TEST(CurveTrimTest, 容器边界及边界列表含目标自身与空指针)
{
    DmLine target(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    DmEntityContainer container(nullptr, true);
    container.addEntity(new DmLine(DmVector(3.0, -5.0), DmVector(3.0, 5.0)));
    container.addEntity(new DmLine(DmVector(7.0, -5.0), DmVector(7.0, 5.0)));

    std::vector<DmEntity*> boundaries{ nullptr, &target, &container };
    CurveTrimResult result;
    ASSERT_TRUE(CurveTrim::trim(boundaries, &target, DmVector(5.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 2u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), DmVector(3.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), DmVector(7.0, 0.0));
    EXPECT_NEAR(asCurve(result.removed)->getLength() + sumSegmentLength(result.remaining),
                target.getLength(), 1e-6);
}

TEST(CurveTrimTest, 修剪保留随层画笔与显式颜色且不上预览灰)
{
    DmDocument doc;
    doc.initDoc();

    // 随层画笔保留 ByLayer（修复旧 tryTrim 展开 ByLayer 的缺陷）
    DmLine byLayerLine(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    DmLayer* layer = attachCustomByLayerStyle(doc, byLayerLine, QStringLiteral("TrimByLayer"));
    ASSERT_NE(layer, nullptr);
    DmLine cutter(DmVector(5.0, -5.0), DmVector(5.0, 5.0));
    std::vector<DmEntity*> bounds{ &cutter };
    CurveTrimResult result;
    ASSERT_TRUE(CurveTrim::trim(bounds, &byLayerLine, DmVector(2.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectInheritedByLayerAttributes(result.remaining, layer);
    EXPECT_EQ(result.removed->getLayer(false), layer);
    EXPECT_TRUE(result.removed->getPen(false).getColor().isByLayer());
    EXPECT_EQ(result.removed->getPen(false).getWidth(), DM::WidthByLayer);
    EXPECT_TRUE(DmLineTypeTable::isByLayer(result.removed->getPen(false).getLineType()));

    // 显式颜色不被改成预览灰 (70, 70, 70)
    DmLine coloredLine(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    coloredLine.setPen(DmPen(DmColor(200, 10, 20), DM::Width05, DmTypedId<DmLineType>{}));
    ASSERT_TRUE(CurveTrim::trim(bounds, &coloredLine, DmVector(2.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    EXPECT_EQ(result.removed->getPen(false).getColor().red(), 200);
    EXPECT_EQ(result.removed->getPen(false).getColor().green(), 10);
    EXPECT_EQ(result.removed->getPen(false).getColor().blue(), 20);
}

TEST(CurveTrimTest, 修剪拒绝锁定隐藏冻结及无效输入并清空输出)
{
    auto resetDirtyResult = [](CurveTrimResult& res) {
        res.remaining.clear();
        res.remaining.push_back(std::make_unique<DmLine>(DmVector(1.0, 1.0), DmVector(2.0, 2.0)));
        res.removed = std::make_unique<DmLine>(DmVector(3.0, 3.0), DmVector(4.0, 4.0));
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

    DmLine target(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    target.setLayer(stateLayer);
    DmLine cutter(DmVector(5.0, -5.0), DmVector(5.0, 5.0));
    DmLine disjoint(DmVector(20.0, -5.0), DmVector(20.0, 5.0));
    std::vector<DmEntity*> bounds{ &cutter };
    std::vector<DmEntity*> disjointBounds{ &disjoint };
    CurveTrimResult result;

    // 锁定图层
    stateLayer->lock(true);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &target, DmVector(2.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    stateLayer->lock(false);

    // 冻结图层
    stateLayer->freeze(true);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &target, DmVector(2.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    stateLayer->freeze(false);

    // 隐藏实体
    target.setVisible(false);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &target, DmVector(2.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    target.setVisible(true);

    // 不可打断实体
    DmPoint point(nullptr, PointData(DmVector(5.0, 0.0)));
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &point, DmVector(5.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    // 无交点
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(disjointBounds, &target, DmVector(2.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    // 无效拾取点
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::trim(bounds, &target, DmVector(false), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
}

TEST(CurveTrimTest, 两点打断支持开曲线与闭合曲线并保留原画笔)
{
    DmDocument doc;
    doc.initDoc();

    // 1. 开直线正序/反序两内点打断 -> 2 段保留 + 1 段移除
    DmLine line(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    DmLayer* layer = attachCustomByLayerStyle(doc, line, QStringLiteral("BreakByLayer"));
    ASSERT_NE(layer, nullptr);
    CurveTrimResult result;
    ASSERT_TRUE(CurveTrim::breakBetween(&line, DmVector(3.0, 0.0), DmVector(7.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 2u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), DmVector(3.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), DmVector(7.0, 0.0));
    expectInheritedByLayerAttributes(result.remaining, layer);
    EXPECT_TRUE(result.removed->getPen(false).getColor().isByLayer());

    ASSERT_TRUE(CurveTrim::breakBetween(&line, DmVector(7.0, 0.0), DmVector(3.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 2u);
    EXPECT_NEAR(asCurve(result.removed)->getLength(), 4.0, 1e-6);
    EXPECT_NEAR(sumSegmentLength(result.remaining), 6.0, 1e-6);

    // 端点 + 内点打断 -> 1 段保留 + 1 段移除
    ASSERT_TRUE(CurveTrim::breakBetween(&line, DmVector(0.0, 0.0), DmVector(4.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), DmVector(0.0, 0.0));
    expectPointNear(asCurve(result.removed)->getEndpoint(), DmVector(4.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), DmVector(4.0, 0.0));
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), DmVector(10.0, 0.0));

    // 显式颜色 removed 不改为预览灰
    DmLine colored(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    colored.setPen(DmPen(DmColor(10, 200, 30), DM::Width05, DmTypedId<DmLineType>{}));
    ASSERT_TRUE(CurveTrim::breakBetween(&colored, DmVector(2.0, 0.0), DmVector(6.0, 0.0), result));
    ASSERT_NE(result.removed, nullptr);
    EXPECT_EQ(result.removed->getPen(false).getColor().red(), 10);
    EXPECT_EQ(result.removed->getPen(false).getColor().green(), 200);
    EXPECT_EQ(result.removed->getPen(false).getColor().blue(), 30);

    // 2. 闭合圆 -> removed 为 first->second，remaining[0] 为补弧，均为 DmArc
    DmCircle circle(nullptr, CircleData(DmVector(0.0, 0.0), 10.0));
    circle.calculateBorders();
    const DmVector c1(10.0, 0.0);
    const DmVector c2(0.0, 10.0);
    ASSERT_TRUE(CurveTrim::breakBetween(&circle, c1, c2, result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    EXPECT_EQ(result.removed->getEntityType(), DM::EntityArc);
    EXPECT_EQ(result.remaining[0]->getEntityType(), DM::EntityArc);
    expectPointNear(asCurve(result.removed)->getStartpoint(), c1);
    expectPointNear(asCurve(result.removed)->getEndpoint(), c2);
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), c2);
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), c1);

    // 3. 闭合椭圆 -> removed 为 first->second，remaining[0] 为补段
    auto closedEllipse = makeEllipse(DmVector(0.0, 0.0), DmVector(10.0, 0.0), 0.5, true);
    const DmVector e1 = closedEllipse->getEllipsePoint(0.0);
    const DmVector e2 = closedEllipse->getEllipsePoint(kPi / 2.0);
    ASSERT_TRUE(CurveTrim::breakBetween(closedEllipse.get(), e1, e2, result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), e1);
    expectPointNear(asCurve(result.removed)->getEndpoint(), e2);
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), e2);
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), e1);

    // 4. 闭合样条 -> removed 与 remaining[0] 符合 splitBetween 约定顺序
    auto closedSpline = makeCubicSpline(
        { DmVector(0.0, 0.0), DmVector(10.0, 0.0), DmVector(10.0, 10.0), DmVector(0.0, 10.0) }, true);
    ASSERT_TRUE(closedSpline->isValid());
    double t1 = 0.0;
    double t2 = 0.0;
    closedSpline->getDomainOfDefinition(t1, t2);
    const DmVector s1 = closedSpline->evaluate(t1 + (t2 - t1) * 0.2);
    const DmVector s2 = closedSpline->evaluate(t1 + (t2 - t1) * 0.6);
    std::vector<std::unique_ptr<DmEntity>> rawPieces;
    ASSERT_TRUE(closedSpline->splitBetween(s1, s2, rawPieces));
    ASSERT_EQ(rawPieces.size(), 2u);
    ASSERT_TRUE(CurveTrim::breakBetween(closedSpline.get(), s1, s2, result));
    ASSERT_NE(result.removed, nullptr);
    ASSERT_EQ(result.remaining.size(), 1u);
    expectPointNear(asCurve(result.removed)->getStartpoint(), asCurve(rawPieces[0])->getStartpoint());
    expectPointNear(asCurve(result.removed)->getEndpoint(), asCurve(rawPieces[0])->getEndpoint());
    expectPointNear(asCurve(result.remaining[0])->getStartpoint(), asCurve(rawPieces[1])->getStartpoint());
    expectPointNear(asCurve(result.remaining[0])->getEndpoint(), asCurve(rawPieces[1])->getEndpoint());

    // 5. 拒绝锁定、隐藏、非曲线、无效点、两点重合与离曲线点并清空输出
    auto resetDirtyResult = [](CurveTrimResult& res) {
        res.remaining.clear();
        res.remaining.push_back(std::make_unique<DmLine>(DmVector(1.0, 1.0), DmVector(2.0, 2.0)));
        res.removed = std::make_unique<DmLine>(DmVector(3.0, 3.0), DmVector(4.0, 4.0));
    };

    layer->lock(true);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, DmVector(2.0, 0.0), DmVector(6.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    layer->lock(false);

    line.setVisible(false);
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, DmVector(2.0, 0.0), DmVector(6.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
    line.setVisible(true);

    DmPoint point(nullptr, PointData(DmVector(5.0, 0.0)));
    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&point, DmVector(5.0, 0.0), DmVector(6.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, DmVector(false), DmVector(6.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, DmVector(4.0, 0.0), DmVector(4.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);

    resetDirtyResult(result);
    EXPECT_FALSE(CurveTrim::breakBetween(&line, DmVector(2.0, 5.0), DmVector(6.0, 0.0), result));
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_EQ(result.removed, nullptr);
}
