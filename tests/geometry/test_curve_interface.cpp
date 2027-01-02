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

/// @file test_curve_interface.cpp
/// @brief 参数化 3D 曲线基类 DmCurve 契约与继承层次单元测试（Model 架构重构 S6）

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <vector>

#include "ArcData.h"
#include "CircleData.h"
#include "DmArc.h"
#include "DmBlockReference.h"
#include "DmCircle.h"
#include "DmCurve.h"
#include "DmEllipse.h"
#include "DmHatch.h"
#include "DmImage.h"
#include "DmLine.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmRay.h"
#include "DmSolid.h"
#include "DmSpline.h"
#include "DmText.h"
#include "DmXline.h"
#include "EllipseData.h"
#include "GeInterop.h"
#include "GeMatrix3d.h"
#include "GePlane.h"
#include "LineData.h"
#include "PointData.h"
#include "PolylineData.h"
#include "RayData.h"
#include "SolidData.h"
#include "SplineData.h"
#include "XLineData.h"

namespace
{
constexpr double kTol = 1.0e-6;
constexpr double kDerivTol = 1.0e-4;

void expectPointNear(const GePoint3d& a, const GePoint3d& b, double tol = kTol)
{
    EXPECT_NEAR(a.x, b.x, tol);
    EXPECT_NEAR(a.y, b.y, tol);
    EXPECT_NEAR(a.z, b.z, tol);
}

void expectVecNear(const GeVector3d& a, const GeVector3d& b, double tol = kDerivTol)
{
    EXPECT_NEAR(a.x, b.x, tol);
    EXPECT_NEAR(a.y, b.y, tol);
    EXPECT_NEAR(a.z, b.z, tol);
}

void expectNumericDerivMatches(const DmCurve& curve, double t, double h = 1.0e-6)
{
    const GePoint3d pPlus = curve.pointAtParam(t + h);
    const GePoint3d pMinus = curve.pointAtParam(t - h);
    const GeVector3d numeric = (pPlus - pMinus) / (2.0 * h);
    const GeVector3d analytic = curve.firstDeriv(t);
    expectVecNear(analytic, numeric, kDerivTol);
}

void expectAllSampledPointsOnPlane(const DmCurve& curve, const GePlane& plane, double t0, double t1, int steps = 12)
{
    for (int i = 0; i <= steps; ++i)
    {
        const double t = t0 + (t1 - t0) * (static_cast<double>(i) / static_cast<double>(steps));
        EXPECT_NEAR(plane.distanceTo(curve.pointAtParam(t)), 0.0, kTol);
    }
}
}  // namespace

TEST(CurveInterfaceTest, 八个曲线派生自DmCurve且非曲线实体不派生自DmCurve)
{
    DmLine line(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0));
    DmArc arc(nullptr, ArcData(GePoint3d::kOrigin, GeVector3d::kZAxis, 5.0, 0.0, kGeHalfPi));
    DmCircle circle(nullptr, CircleData(GePoint3d::kOrigin, 5.0));
    DmEllipse ellipse(nullptr, EllipseData(GePoint3d::kOrigin, GeVector3d(5.0, 0.0, 0.0),
                                           GeVector3d::kZAxis, 0.5, true, 0.0, kGeTwoPi));
    DmRay ray(nullptr, RayData(GePoint3d::kOrigin, GeVector3d::kXAxis));
    DmXline xline(nullptr, XLineData(GePoint3d::kOrigin, GeVector3d::kYAxis));
    std::vector<double> weights{0.0, 0.0};
    DmPolyline poly(nullptr, PolylineData({GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0)}, {0.0}, weights, false));
    DmSpline spline(nullptr, SplineData(3, false, ESplineType::eControlPoints));

    const DmEntity* curves[] = {&line, &arc, &circle, &ellipse, &ray, &xline, &poly, &spline};
    for (const DmEntity* e : curves)
    {
        EXPECT_TRUE(e->isDerivedFrom(DmCurve::getClassTypeId())) << e->getTypeId().getName();
        EXPECT_EQ(e->getTypeId().getParent(), DmCurve::getClassTypeId()) << e->getTypeId().getName();
        EXPECT_NE(yicad_dynamic_cast<const DmCurve>(e), nullptr) << e->getTypeId().getName();
    }

    DmPoint pt(nullptr, PointData(GePoint3d::kOrigin));
    DmSolid solid(nullptr, SolidData({GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0), GePoint3d(0.0, 1.0, 0.0)}));
    DmImage image(nullptr, ImageData());
    DmText text;
    DmHatch hatch;
    DmBlockReference bref;

    const DmEntity* nonCurves[] = {&pt, &solid, &image, &text, &hatch, &bref};
    for (const DmEntity* e : nonCurves)
    {
        EXPECT_FALSE(e->isDerivedFrom(DmCurve::getClassTypeId())) << e->getTypeId().getName();
        EXPECT_EQ(yicad_dynamic_cast<const DmCurve>(e), nullptr) << e->getTypeId().getName();
    }

    EXPECT_EQ(DmPoint::getClassTypeId().getParent(), DmEntity::getClassTypeId());
    EXPECT_EQ(DmSolid::getClassTypeId().getParent(), DmEntity::getClassTypeId());
    EXPECT_EQ(DmImage::getClassTypeId().getParent(), DmEntity::getClassTypeId());
}

TEST(CurveInterfaceTest, 有限线段与射线及无限构造线参数化契约)
{
    DmLine line(nullptr, LineData(GePoint3d(1.0, 2.0, 3.0), GePoint3d(4.0, 6.0, 3.0)));
    EXPECT_FALSE(line.isClosed());
    EXPECT_FALSE(line.isPeriodic());
    EXPECT_TRUE(line.hasStartPoint());
    EXPECT_TRUE(line.hasEndPoint());
    EXPECT_DOUBLE_EQ(line.startParam(), 0.0);
    EXPECT_DOUBLE_EQ(line.endParam(), 1.0);
    EXPECT_NEAR(line.length(), 5.0, kTol);
    EXPECT_NEAR(line.getLength(), 5.0, kTol);
    expectPointNear(*line.startPoint(), GePoint3d(1.0, 2.0, 3.0));
    expectPointNear(*line.endPoint(), GePoint3d(4.0, 6.0, 3.0));
    const auto lineT = line.paramAtPoint(GePoint3d(2.5, 4.0, 3.0));
    ASSERT_TRUE(lineT.has_value());
    EXPECT_NEAR(*lineT, 0.5, kTol);
    EXPECT_FALSE(line.paramAtPoint(GePoint3d(2.5, 4.0, 4.0)).has_value());
    expectNumericDerivMatches(line, 0.3);
    GePlane linePlane;
    EXPECT_TRUE(line.isPlanar(linePlane));
    expectAllSampledPointsOnPlane(line, linePlane, 0.0, 1.0);

    DmRay ray(nullptr, RayData(GePoint3d(2.0, 1.0, 0.0), GeVector3d(3.0, 4.0, 0.0)));
    EXPECT_FALSE(ray.isClosed());
    EXPECT_TRUE(ray.hasStartPoint());
    EXPECT_FALSE(ray.hasEndPoint());
    EXPECT_TRUE(std::isinf(ray.length()));
    EXPECT_DOUBLE_EQ(ray.getLength(), -1.0);
    ASSERT_TRUE(ray.startPoint().has_value());
    expectPointNear(*ray.startPoint(), GePoint3d(2.0, 1.0, 0.0));
    EXPECT_FALSE(ray.endPoint().has_value());
    EXPECT_FALSE(ray.getEndpoint().has_value());
    const auto rayT = ray.paramAtPoint(GePoint3d(8.0, 9.0, 0.0));
    ASSERT_TRUE(rayT.has_value());
    EXPECT_NEAR(*rayT, 10.0, kTol);
    EXPECT_FALSE(ray.paramAtPoint(GePoint3d(-1.0, -3.0, 0.0)).has_value());
    expectNumericDerivMatches(ray, 2.5);
    GePlane rayPlane;
    EXPECT_TRUE(ray.isPlanar(rayPlane));
    expectAllSampledPointsOnPlane(ray, rayPlane, 0.0, 10.0);

    DmXline xline(nullptr, XLineData(GePoint3d(0.0, 5.0, 0.0), GeVector3d(1.0, 0.0, 0.0)));
    EXPECT_FALSE(xline.isClosed());
    EXPECT_FALSE(xline.hasStartPoint());
    EXPECT_FALSE(xline.hasEndPoint());
    EXPECT_TRUE(std::isinf(xline.length()));
    EXPECT_DOUBLE_EQ(xline.getLength(), -1.0);
    EXPECT_FALSE(xline.startPoint().has_value());
    EXPECT_FALSE(xline.endPoint().has_value());
    const auto xlT = xline.paramAtPoint(GePoint3d(-7.0, 5.0, 0.0));
    ASSERT_TRUE(xlT.has_value());
    EXPECT_NEAR(*xlT, -7.0, kTol);
    EXPECT_FALSE(xline.paramAtPoint(GePoint3d(-7.0, 6.0, 0.0)).has_value());
    expectNumericDerivMatches(xline, -3.0);
    GePlane xlPlane;
    EXPECT_TRUE(xline.isPlanar(xlPlane));
    expectAllSampledPointsOnPlane(xline, xlPlane, -10.0, 10.0);

    // 无限构造线支持多态偏移
    EXPECT_TRUE(xline.offset(GePoint3d(0.0, 10.0, 0.0), 3.0));
    EXPECT_NEAR(xline.getData().basePoint().y, 8.0, kTol);
}

TEST(CurveInterfaceTest, 圆与圆弧及椭圆参数求值导数弧长与平面性)
{
    DmCircle circle(nullptr, CircleData(GePoint3d(1.0, -2.0, 0.0), 10.0));
    EXPECT_TRUE(circle.isClosed());
    EXPECT_TRUE(circle.isPeriodic());
    EXPECT_NEAR(circle.length(), kGeTwoPi * 10.0, kTol);
    expectPointNear(*circle.startPoint(), *circle.endPoint());
    EXPECT_FALSE(circle.getStartpoint().has_value());
    EXPECT_FALSE(circle.getEndpoint().has_value());
    const GePoint3d cPt = circle.pointAtParam(1.2);
    const auto cT = circle.paramAtPoint(cPt);
    ASSERT_TRUE(cT.has_value());
    EXPECT_NEAR(*cT, 1.2, kTol);
    expectNumericDerivMatches(circle, 1.2);
    GePlane circlePlane;
    EXPECT_TRUE(circle.isPlanar(circlePlane));
    expectAllSampledPointsOnPlane(circle, circlePlane, circle.startParam(), circle.endParam());

    // 跨 0° 圆弧
    DmArc arc(nullptr, ArcData(GePoint3d(0.0, 0.0, 0.0), GeVector3d::kZAxis, 4.0,
                               300.0 * kGePi / 180.0, 30.0 * kGePi / 180.0));
    EXPECT_FALSE(arc.isClosed());
    EXPECT_FALSE(arc.isPeriodic());
    EXPECT_NEAR(arc.length(), 4.0 * kGeHalfPi, kTol);
    expectPointNear(*arc.startPoint(), *arc.getStartpoint());
    expectPointNear(*arc.endPoint(), *arc.getEndpoint());
    const double midT = 0.5 * (arc.startParam() + arc.endParam());
    expectNumericDerivMatches(arc, midT);
    const auto arcT = arc.paramAtPoint(arc.pointAtParam(midT));
    ASSERT_TRUE(arcT.has_value());
    EXPECT_NEAR(*arcT, midT, kTol);
    GePlane arcPlane;
    EXPECT_TRUE(arc.isPlanar(arcPlane));
    expectAllSampledPointsOnPlane(arc, arcPlane, arc.startParam(), arc.endParam());

    // 闭合与开放椭圆
    DmEllipse closedEll(nullptr, EllipseData(GePoint3d(0.0, 0.0, 0.0), GeVector3d(6.0, 0.0, 0.0),
                                             GeVector3d::kZAxis, 0.5, true, 0.0, kGeTwoPi));
    EXPECT_TRUE(closedEll.isClosed());
    EXPECT_TRUE(closedEll.isPeriodic());
    expectPointNear(*closedEll.startPoint(), *closedEll.endPoint());
    expectNumericDerivMatches(closedEll, 0.75);
    EXPECT_NEAR(closedEll.getLength(), closedEll.length(), kTol);

    DmEllipse openEll(nullptr, EllipseData(GePoint3d(2.0, 1.0, 0.0), GeVector3d(5.0, 0.0, 0.0),
                                           GeVector3d::kZAxis, 0.6, false, 0.2, 2.1));
    EXPECT_FALSE(openEll.isClosed());
    EXPECT_FALSE(openEll.isPeriodic());
    expectPointNear(*openEll.startPoint(), *openEll.getStartpoint());
    expectPointNear(*openEll.endPoint(), *openEll.getEndpoint());
    const auto ellT = openEll.paramAtPoint(openEll.pointAtParam(1.1));
    ASSERT_TRUE(ellT.has_value());
    EXPECT_NEAR(*ellT, 1.1, kTol);
    expectNumericDerivMatches(openEll, 1.1);
    GePlane ellPlane;
    EXPECT_TRUE(openEll.isPlanar(ellPlane));
    expectAllSampledPointsOnPlane(openEll, ellPlane, openEll.startParam(), openEll.endParam());

    // 顺时针（normal = -Z）圆弧与椭圆弧参数化、起终点与切向一致性
    DmArc cwArc(nullptr, ArcData(GePoint3d(0.0, 0.0, 0.0), GeVector3d(0.0, 0.0, -1.0), 4.0,
                                 30.0 * kGePi / 180.0, 120.0 * kGePi / 180.0));
    expectPointNear(*cwArc.startPoint(), *cwArc.getStartpoint());
    expectPointNear(*cwArc.endPoint(), *cwArc.getEndpoint());
    const double cwArcMidT = 0.5 * (cwArc.startParam() + cwArc.endParam());
    expectNumericDerivMatches(cwArc, cwArcMidT);
    EXPECT_NEAR(cwArc.getDirection1(), cwArc.firstDeriv(cwArc.startParam()).angle2d(), kTol);
    EXPECT_NEAR(cwArc.getDirection2(), (-cwArc.firstDeriv(cwArc.endParam())).angle2d(), kTol);

    DmEllipse cwEll(nullptr, EllipseData(GePoint3d(1.0, -1.0, 0.0), GeVector3d(5.0, 0.0, 0.0),
                                         GeVector3d(0.0, 0.0, -1.0), 0.6, false, 0.3, 1.8));
    expectPointNear(*cwEll.startPoint(), *cwEll.getStartpoint());
    expectPointNear(*cwEll.endPoint(), *cwEll.getEndpoint());
    const double cwEllMidT = 0.5 * (cwEll.startParam() + cwEll.endParam());
    expectNumericDerivMatches(cwEll, cwEllMidT);
    EXPECT_NEAR(cwEll.getDirection1(), cwEll.firstDeriv(cwEll.startParam()).angle2d(), kTol);
    EXPECT_NEAR(cwEll.getDirection2(), (-cwEll.firstDeriv(cwEll.endParam())).angle2d(), kTol);
}

TEST(CurveInterfaceTest, 多段线跨零度圆弧长度修复与参数求值及打断)
{
    // bulge = 1 表示 CCW 180° 半圆；从 (5, 0) 到 (-5, 0) 经过 (0, 5)，半径 5，弧长 5π
    std::vector<double> weights{0.0, 0.0, 0.0, 0.0};
    DmPolyline poly(nullptr, PolylineData(
        {GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0), GePoint3d(-5.0, 0.0, 0.0)},
        {0.0, 1.0}, weights, false));
    EXPECT_FALSE(poly.isClosed());
    EXPECT_NEAR(poly.startParam(), 0.0, kTol);
    EXPECT_NEAR(poly.endParam(), 2.0, kTol);
    EXPECT_NEAR(poly.length(), 5.0 + 5.0 * kGePi, kTol);
    EXPECT_NEAR(poly.getLength(), poly.length(), kTol);
    expectPointNear(*poly.startPoint(), GePoint3d(0.0, 0.0, 0.0));
    expectPointNear(*poly.endPoint(), GePoint3d(-5.0, 0.0, 0.0));
    expectPointNear(poly.pointAtParam(1.5), GePoint3d(0.0, 5.0, 0.0));
    expectNumericDerivMatches(poly, 0.5);
    expectNumericDerivMatches(poly, 1.5);
    const auto polyT = poly.paramAtPoint(GePoint3d(0.0, 5.0, 0.0));
    ASSERT_TRUE(polyT.has_value());
    EXPECT_NEAR(*polyT, 1.5, kTol);
    GePlane polyPlane;
    EXPECT_TRUE(poly.isPlanar(polyPlane));
    expectAllSampledPointsOnPlane(poly, polyPlane, 0.0, 2.0);

    // 经 DmCurve 多态指针打断多段线
    DmCurve& curveRef = poly;
    std::vector<std::unique_ptr<DmEntity>> segs;
    ASSERT_TRUE(curveRef.splitAt(GePoint3d(2.5, 0.0, 0.0), segs));
    EXPECT_EQ(segs.size(), 2u);
}

TEST(CurveInterfaceTest, 样条平面性判定含非共面三维样条与参数求值)
{
    DmSpline planar(nullptr, SplineData(3, false, ESplineType::eControlPoints));
    DmSpline::setControlPointsKnotsByClose(
        &planar, false, {GePoint3d(0.0, 0.0, 0.0), GePoint3d(3.0, 4.0, 0.0), GePoint3d(6.0, 4.0, 0.0), GePoint3d(9.0, 0.0, 0.0)});
    EXPECT_FALSE(planar.isClosed());
    EXPECT_TRUE(planar.hasStartPoint());
    EXPECT_TRUE(planar.hasEndPoint());
    const double tMid = 0.5 * (planar.startParam() + planar.endParam());
    const GePoint3d spPt = planar.pointAtParam(tMid);
    const auto spT = planar.paramAtPoint(spPt);
    ASSERT_TRUE(spT.has_value());
    EXPECT_NEAR(*spT, tMid, 1.0e-5);
    expectNumericDerivMatches(planar, tMid);
    EXPECT_GT(planar.length(), 9.0);
    GePlane spPlane;
    EXPECT_TRUE(planar.isPlanar(spPlane));
    expectAllSampledPointsOnPlane(planar, spPlane, planar.startParam(), planar.endParam());

    // 绕斜轴旋转 3D 变换后仍共面
    ASSERT_TRUE(planar.transformBy(GeMatrix3d::rotation(0.6, GeVector3d(1.0, 1.0, 0.0))));
    GePlane tiltedPlane;
    EXPECT_TRUE(planar.isPlanar(tiltedPlane));
    expectAllSampledPointsOnPlane(planar, tiltedPlane, planar.startParam(), planar.endParam());

    // 构造真正非共面的 3D 样条
    SplineData sd3d(3, false, ESplineType::eControlPoints);
    sd3d.setControlPoints(std::vector<GePoint3d>{
        GePoint3d(0.0, 0.0, 0.0),
        GePoint3d(2.0, 0.0, 1.0),
        GePoint3d(2.0, 3.0, 2.0),
        GePoint3d(0.0, 4.0, 4.0),
    });
    sd3d.setKnots({0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0});
    DmSpline nonPlanar(nullptr, sd3d);
    GePlane outPlane;
    EXPECT_FALSE(nonPlanar.isPlanar(outPlane));
}
