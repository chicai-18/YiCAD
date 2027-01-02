/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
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

/// @file test_entity_transform.cpp
/// @brief 步骤 S5：统一 transformBy(const GeMatrix3d&)、非多态实体数据、OCS 法向/高程与 SpacialSearchTree GeBox3d 测试

#include <gtest/gtest.h>

#include <cmath>
#include <type_traits>
#include <vector>

#include "ArcData.h"
#include "AttributeData.h"
#include "AttributeDefinitionData.h"
#include "CircleData.h"
#include "DmArc.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmCircle.h"
#include "DmDimAligned.h"
#include "DmDimAngular.h"
#include "DmDimDiametric.h"
#include "DmDimLinear.h"
#include "DmDimRadial.h"
#include "DmDocument.h"
#include "DmEllipse.h"
#include "DmHatch.h"
#include "Math2d.h"
#include "DmImage.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmMText.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmProxyEntity.h"
#include "DmRay.h"
#include "DmRegion.h"
#include "DmSolid.h"
#include "DmSpline.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DmXline.h"
#include "EllipseData.h"
#include "GeMatrix3d.h"
#include "HatchData.h"
#include "ImageData.h"
#include "LineData.h"
#include "MTextData.h"
#include "PointData.h"
#include "PolylineData.h"
#include "RayData.h"
#include "RegionData.h"
#include "SolidData.h"
#include "SpacialSearchTree.h"
#include "SplineData.h"
#include "TextData.h"
#include "XLineData.h"

namespace
{
// 编译期校验全部 19 个无继承实体数据结构均为非多态类型
static_assert(!std::is_polymorphic_v<LineData>);
static_assert(!std::is_polymorphic_v<ArcData>);
static_assert(!std::is_polymorphic_v<CircleData>);
static_assert(!std::is_polymorphic_v<EllipseData>);
static_assert(!std::is_polymorphic_v<PointData>);
static_assert(!std::is_polymorphic_v<RayData>);
static_assert(!std::is_polymorphic_v<XLineData>);
static_assert(!std::is_polymorphic_v<SolidData>);
static_assert(!std::is_polymorphic_v<PolylineData>);
static_assert(!std::is_polymorphic_v<SplineData>);
static_assert(!std::is_polymorphic_v<HatchData>);
static_assert(!std::is_polymorphic_v<RegionData>);
static_assert(!std::is_polymorphic_v<ImageData>);
static_assert(!std::is_polymorphic_v<TextData>);
static_assert(!std::is_polymorphic_v<MTextData>);
static_assert(!std::is_polymorphic_v<AttributeData>);
static_assert(!std::is_polymorphic_v<AttributeDefinitionData>);

constexpr double kTol = 1.0e-6;

void expectPointNear(const GePoint3d& a, const GePoint3d& b, double tol = kTol)
{
    EXPECT_NEAR(a.x, b.x, tol);
    EXPECT_NEAR(a.y, b.y, tol);
    EXPECT_NEAR(a.z, b.z, tol);
}

void expectVecNear(const GeVector3d& a, const GeVector3d& b, double tol = kTol)
{
    EXPECT_NEAR(a.x, b.x, tol);
    EXPECT_NEAR(a.y, b.y, tol);
    EXPECT_NEAR(a.z, b.z, tol);
}

void expectGePtNear(const GePoint3d& a, const GePoint3d& b, double tol = kTol)
{
    EXPECT_NEAR(a.x, b.x, tol);
    EXPECT_NEAR(a.y, b.y, tol);
    EXPECT_NEAR(a.z, b.z, tol);
}

void expectGePtNear(const std::optional<GePoint3d>& a, const GePoint3d& b, double tol = kTol)
{
    ASSERT_TRUE(a.has_value());
    expectGePtNear(*a, b, tol);
}

GeMatrix3d makeSingularMatrix()
{
    return GeMatrix3d::scaling(1.0, 1.0, 0.0);
}

GeMatrix3d makeShearXY(double shx)
{
    GeMatrix3d m;
    m.entry[0][1] = shx;
    return m;
}
}  // namespace

TEST(EntityTransform, 奇异矩阵被全部代表实体拒绝且保持状态不变)
{
    const GeMatrix3d singular = makeSingularMatrix();

    DmLine line(nullptr, LineData(GePoint3d(1.0, 2.0, 0.0), GePoint3d(5.0, 6.0, 0.0)));
    EXPECT_FALSE(line.transformBy(singular));
    expectPointNear(line.getData().startPoint(), GePoint3d(1.0, 2.0, 0.0));

    DmPoint pt(nullptr, PointData(GePoint3d(3.0, 4.0, 0.0)));
    EXPECT_FALSE(pt.transformBy(singular));
    expectPointNear(pt.getData().position(), GePoint3d(3.0, 4.0, 0.0));

    DmRay ray(nullptr, RayData(GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 0.0, 0.0)));
    EXPECT_FALSE(ray.transformBy(singular));
    expectPointNear(ray.getData().basePoint(), GePoint3d(0.0, 0.0, 0.0));

    DmXline xline(nullptr, XLineData(GePoint3d(0.0, 0.0, 0.0), GeVector3d(0.0, 1.0, 0.0)));
    EXPECT_FALSE(xline.transformBy(singular));
    expectVecNear(xline.getData().direction(), GeVector3d(0.0, 1.0, 0.0));

    DmCircle circle(nullptr, CircleData(GePoint3d(2.0, 3.0, 0.0), 5.0));
    EXPECT_FALSE(circle.transformBy(singular));
    EXPECT_NEAR(circle.getRadius(), 5.0, kTol);

    DmArc arc(nullptr, ArcData(GePoint3d(0.0, 0.0, 0.0), GeVector3d::kZAxis, 5.0, 0.0, kGeHalfPi));
    EXPECT_FALSE(arc.transformBy(singular));
    EXPECT_NEAR(arc.getRadius(), 5.0, kTol);

    DmEllipse ellipse(nullptr, EllipseData(GePoint3d(0.0, 0.0, 0.0), GeVector3d(4.0, 0.0, 0.0),
                                           GeVector3d::kZAxis, 0.5, true, 0.0, kGeTwoPi));
    EXPECT_FALSE(ellipse.transformBy(singular));
    expectVecNear(ellipse.getData().majorVector(), GeVector3d(4.0, 0.0, 0.0));

    std::vector<double> w{0.0, 0.0};
    DmPolyline poly(nullptr, PolylineData({GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0)}, {0.0}, w, false));
    EXPECT_FALSE(poly.transformBy(singular));
    expectGePtNear(poly.getVertexAt(1), GePoint3d(5.0, 0.0, 0.0));

    DmSolid solid(nullptr, SolidData({GePoint3d(0.0, 0.0, 0.0), GePoint3d(2.0, 0.0, 0.0), GePoint3d(2.0, 2.0, 0.0)}));
    EXPECT_FALSE(solid.transformBy(singular));
    expectGePtNear(solid.getCorner(1), GePoint3d(2.0, 0.0, 0.0));

    DmImage img(nullptr, ImageData(1, GePoint3d(1.0, 2.0, 0.0), GeVector3d(1.0, 0.0, 0.0), GeVector3d(0.0, 1.0, 0.0), GeVector3d(10.0, 20.0, 0.0), "", 50, 50, 0));
    EXPECT_FALSE(img.transformBy(singular));
    expectGePtNear(img.getInsertionPoint(), GePoint3d(1.0, 2.0, 0.0));

    DmProxyEntity proxy(QStringLiteral("ext.missing.Foo"), DmProxyFlags::Transform);
    EXPECT_FALSE(proxy.transformBy(singular));
    EXPECT_TRUE(proxy.transform().isIdentity());
}

TEST(EntityTransform, 基础WCS实体与射线move修复验证)
{
    DmRay ray(nullptr, RayData(GePoint3d(1.0, 2.0, 0.0), GeVector3d(1.0, 0.0, 0.0)));
    ray.move(GeVector3d(10.0, -5.0, 0.0));
    expectPointNear(ray.getData().basePoint(), GePoint3d(11.0, -3.0, 0.0));
    expectVecNear(ray.getData().direction(), GeVector3d(1.0, 0.0, 0.0));

    ray.rotate(GePoint3d(11.0, -3.0, 0.0), GeVector3d(0.0, 1.0, 0.0));
    expectVecNear(ray.getData().direction(), GeVector3d(0.0, 1.0, 0.0));

    DmLine line(nullptr, LineData(GePoint3d(1.0, 0.0, 0.0), GePoint3d(3.0, 0.0, 0.0)));
    // 使用 2D scale(center, factor) 验证 z=0 防奇异保护
    line.scale(GePoint3d(1.0, 0.0, 0.0), GeVector3d(2.0, 2.0, 1.0));
    expectPointNear(line.getData().startPoint(), GePoint3d(1.0, 0.0, 0.0));
    expectPointNear(line.getData().endPoint(), GePoint3d(5.0, 0.0, 0.0));
    expectPointNear(line.boundingBox().minPoint(), GePoint3d(1.0, 0.0, 0.0));
    expectPointNear(line.boundingBox().maxPoint(), GePoint3d(5.0, 0.0, 0.0));

    // 单参 rotate 不遮蔽基类双参 rotate
    line.rotate(kGeHalfPi);
    expectPointNear(line.getData().startPoint(), GePoint3d(0.0, 1.0, 0.0));
    expectPointNear(line.getData().endPoint(), GePoint3d(0.0, 5.0, 0.0));

    // 3D 变换
    SplineData sd(2, false, ESplineType::eControlPoints);
    sd.setControlPoints(std::vector<GePoint3d>{
        GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 2.0, 0.0), GePoint3d(3.0, 0.0, 0.0)});
    sd.setKnots({0.0, 0.0, 0.0, 1.0, 1.0, 1.0});
    DmSpline spline(nullptr, sd);
    EXPECT_TRUE(spline.transformBy(GeMatrix3d::translation(GeVector3d(2.0, 3.0, 4.0))));
    expectPointNear(spline.getData().controlPoints()[1], GePoint3d(3.0, 5.0, 4.0));
}

TEST(EntityTransform, 圆与圆弧支持相似变换拒绝平面非均匀缩放并维护OCS法向高程)
{
    DmCircle circle(nullptr, CircleData(GePoint3d(1.0, 0.0, 0.0), 3.0));
    EXPECT_FALSE(circle.transformBy(GeMatrix3d::scaling(2.0, 3.0, 1.0)));
    EXPECT_NEAR(circle.getRadius(), 3.0, kTol);
    expectPointNear(circle.getData().center(), GePoint3d(1.0, 0.0, 0.0));

    // 2D 镜像保持 normal = +Z
    EXPECT_TRUE(circle.transformBy(GeMatrix3d::mirroring(GePoint3d(0.0, 0.0, 0.0), GePoint3d(0.0, 1.0, 0.0))));
    expectPointNear(circle.getData().center(), GePoint3d(-1.0, 0.0, 0.0));
    expectVecNear(circle.getData().normal(), GeVector3d::kZAxis);
    EXPECT_NEAR(circle.getData().elevation(), 0.0, kTol);

    // 绕 X 轴旋转 90°：+Z -> (0, -1, 0)
    DmCircle circle3d(nullptr, CircleData(GePoint3d(0.0, 0.0, 2.0), 4.0, GeVector3d::kZAxis, 2.0));
    EXPECT_TRUE(circle3d.transformBy(GeMatrix3d::rotation(kGeHalfPi, GeVector3d::kXAxis)));
    expectVecNear(circle3d.getData().normal(), GeVector3d(0.0, -1.0, 0.0));
    expectPointNear(circle3d.getData().center(), GePoint3d(0.0, -2.0, 0.0));
    EXPECT_NEAR(circle3d.getData().elevation(), 2.0, kTol);

    // 圆弧
    DmArc arc(nullptr, ArcData(GePoint3d(0.0, 0.0, 0.0), GeVector3d::kZAxis, 5.0, 0.0, kGeHalfPi));
    const GePoint3d origStart = *arc.getStartpoint();
    const GePoint3d origEnd = *arc.getEndpoint();
    EXPECT_FALSE(arc.transformBy(GeMatrix3d::scaling(2.0, 1.5, 1.0)));
    expectGePtNear(arc.getStartpoint(), origStart);

    // 2D 关于 Y 轴镜像后 normal 保持 +Z，起终点互换为镜像点
    EXPECT_TRUE(arc.transformBy(GeMatrix3d::mirroring(GePoint3d(0.0, 0.0, 0.0), GePoint3d(0.0, 1.0, 0.0))));
    expectVecNear(arc.getDataConstRef().normal(), GeVector3d::kZAxis);
    expectGePtNear(arc.getStartpoint(), GePoint3d(origEnd.x * -1.0, origEnd.y, 0.0));
    expectGePtNear(arc.getEndpoint(), GePoint3d(origStart.x * -1.0, origStart.y, 0.0));

    // 3D 绕 X 轴旋转 90°
    DmArc arc3d(nullptr, ArcData(GePoint3d(0.0, 0.0, 1.0), GeVector3d::kZAxis, 3.0, 0.0, kGeHalfPi, 1.0));
    EXPECT_TRUE(arc3d.transformBy(GeMatrix3d::rotation(kGeHalfPi, GeVector3d::kXAxis)));
    expectVecNear(arc3d.getDataConstRef().normal(), GeVector3d(0.0, -1.0, 0.0));
    EXPECT_NEAR(arc3d.getDataConstRef().elevation(), 1.0, kTol);
}

TEST(EntityTransform, 椭圆构造函数透传法向并精确支持非均匀缩放错切与镜像)
{
    EllipseData customNormal(GePoint3d(0.0, 0.0, 0.0), GeVector3d(5.0, 0.0, 0.0), GeVector3d(0.0, 1.0, 0.0), 0.5, true, 0.0, kGeTwoPi);
    expectVecNear(customNormal.normal(), GeVector3d::kYAxis);

    DmEllipse ellipse(nullptr, EllipseData(GePoint3d(0.0, 0.0, 0.0), GeVector3d(4.0, 0.0, 0.0),
                                           GeVector3d::kZAxis, 0.5, true, 0.0, kGeTwoPi));
    EXPECT_TRUE(ellipse.transformBy(GeMatrix3d::scaling(1.0, 3.0, 1.0)));
    // 原 (4, 0) 与 (0, 2) 变为 (4, 0) 与 (0, 6)，新长半轴为 6，短长轴比 4/6
    EXPECT_NEAR(ellipse.getMajorRadius(), 6.0, kTol);
    EXPECT_NEAR(ellipse.getMinorRadius(), 4.0, kTol);

    // 错切变换
    EXPECT_TRUE(ellipse.transformBy(makeShearXY(0.5)));
    EXPECT_GT(ellipse.getMajorRadius(), 6.0);

    // 椭圆弧镜像后起终点精确匹配原起终点的镜像点
    DmEllipse eArc(nullptr, EllipseData(GePoint3d(0.0, 0.0, 0.0), GeVector3d(4.0, 0.0, 0.0),
                                        GeVector3d::kZAxis, 0.5, false, 0.2, 1.1));
    const GePoint3d s0 = *eArc.getStartpoint();
    const GePoint3d e0 = *eArc.getEndpoint();
    EXPECT_TRUE(eArc.transformBy(GeMatrix3d::mirroring(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0))));
    expectVecNear(eArc.getData().normal(), GeVector3d::kZAxis);
    // 镜像后参数反转，起终点对应原终点/起点的镜像点
    expectGePtNear(eArc.getStartpoint(), GePoint3d(e0.x, -e0.y, 0.0));
    expectGePtNear(eArc.getEndpoint(), GePoint3d(s0.x, -s0.y, 0.0));
}

TEST(EntityTransform, 多段线区分纯直线与带弧段并维护凸度与OCS)
{
    std::vector<double> wStraight{0.0, 0.0, 0.0, 0.0};
    DmPolyline straight(nullptr, PolylineData(
        {GePoint3d(0.0, 0.0, 0.0), GePoint3d(2.0, 0.0, 0.0), GePoint3d(2.0, 2.0, 0.0)}, {0.0, 0.0}, wStraight, false));
    // 纯直线多段线支持非均匀缩放与错切
    EXPECT_TRUE(straight.transformBy(GeMatrix3d::scaling(3.0, 1.0, 1.0)));
    expectGePtNear(straight.getVertexAt(1), GePoint3d(6.0, 0.0, 0.0));
    EXPECT_TRUE(straight.transformBy(makeShearXY(1.0)));
    expectGePtNear(straight.getVertexAt(2), GePoint3d(8.0, 2.0, 0.0));

    std::vector<double> wCurved{0.0, 0.0};
    DmPolyline curved(nullptr, PolylineData(
        {GePoint3d(0.0, 0.0, 0.0), GePoint3d(4.0, 0.0, 0.0)}, {0.5}, wCurved, false));
    // 带凸度多段线拒绝非相似缩放且保持原状
    EXPECT_FALSE(curved.transformBy(GeMatrix3d::scaling(2.0, 1.0, 1.0)));
    expectGePtNear(curved.getVertexAt(1), GePoint3d(4.0, 0.0, 0.0));
    EXPECT_NEAR(curved.getBulgeAt(0), 0.5, kTol);

    // 镜像时凸度取反且 normal 保持 +Z
    EXPECT_TRUE(curved.transformBy(GeMatrix3d::mirroring(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0))));
    EXPECT_NEAR(curved.getBulgeAt(0), -0.5, kTol);
    expectVecNear(curved.getDataConstRef().normal(), GeVector3d::kZAxis);

    // 3D 旋转更新 normal 与 elevation
    EXPECT_TRUE(curved.transformBy(GeMatrix3d::translation(GeVector3d(0.0, 0.0, 2.0))));
    EXPECT_TRUE(curved.transformBy(GeMatrix3d::rotation(kGeHalfPi, GeVector3d::kXAxis)));
    expectVecNear(curved.getDataConstRef().normal(), GeVector3d(0.0, -1.0, 0.0));
    EXPECT_NEAR(curved.getDataConstRef().elevation(), 2.0, kTol);
}

TEST(EntityTransform, 块参照支持阵列镜像错切拒绝与非均匀缩放圆转椭圆)
{
    DmDocument doc;
    doc.initDoc();
    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("B_TEST"), GePoint3d(0.0, 0.0, 0.0), false));
    blk->getEntityTable().add_direct(new DmCircle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 2.0)));
    doc.getBlockTable()->add_direct(blk);

    // sx < sy（如 2, 3）也应把块内圆转换为椭圆
    DmBlockReferenceData refData(QStringLiteral("B_TEST"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(2.0, 3.0, 1.0),
                                 0.0, 2, 2, GeVector3d(10.0, 20.0, 0.0), doc.getBlockTable());
    DmBlockReference blkRef(nullptr, refData);
    blkRef.setDocument(&doc);
    blkRef.update();
    ASSERT_FALSE(blkRef.getEntityList().isEmpty());
    EXPECT_EQ(blkRef.getEntityList().first()->getTypeId(), DmEllipse::getClassTypeId());

    // 拒绝错切
    EXPECT_FALSE(blkRef.transformBy(makeShearXY(0.3)));

    // 等比缩放与镜像
    DmBlockReferenceData refData2(QStringLiteral("B_TEST"), GePoint3d(1.0, 2.0, 0.0), GeVector3d(1.0, 1.0, 1.0),
                                  0.0, 2, 1, GeVector3d(10.0, 0.0, 0.0), doc.getBlockTable());
    DmBlockReference blkRef2(nullptr, refData2);
    blkRef2.setDocument(&doc);
    blkRef2.update();
    EXPECT_TRUE(blkRef2.transformBy(GeMatrix3d::mirroring(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0))));
    expectGePtNear(blkRef2.getInsertionPoint(), GePoint3d(1.0, -2.0, 0.0));
    EXPECT_NEAR(blkRef2.getScale().x, -1.0, kTol);
    EXPECT_NEAR(blkRef2.getScale().y, 1.0, kTol);
    expectVecNear(blkRef2.normal(), GeVector3d::kZAxis);
    // 二次镜像恢复
    EXPECT_TRUE(blkRef2.transformBy(GeMatrix3d::mirroring(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0))));
    expectGePtNear(blkRef2.getInsertionPoint(), GePoint3d(1.0, 2.0, 0.0));
    EXPECT_NEAR(blkRef2.getScale().x, 1.0, kTol);
    EXPECT_NEAR(blkRef2.getScale().y, 1.0, kTol);
    EXPECT_NEAR(blkRef2.getAngle(), 0.0, kTol);
}

TEST(EntityTransform, 线性标注单次旋转无双倍累加且无文档安全变换)
{
    DmDimensionData dd(GePoint3d(0.0, 5.0, 0.0), GePoint3d(5.0, 5.0, 0.0),
                       EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter,
                       1.0, QStringLiteral("<>"), 0.0, DmTypedId<DmDimensionStyle>{});
    DmDimLinear linear(nullptr, dd, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    EXPECT_TRUE(linear.transformBy(GeMatrix3d::rotationZ(kGeHalfPi)));
    EXPECT_NEAR(linear.getAngle(), kGeHalfPi, kTol);
    expectGePtNear(linear.getExtensionPoint2(), GePoint3d(0.0, 10.0, 0.0));

    DmDimAligned aligned(nullptr, dd, DmDimAlignedData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    EXPECT_TRUE(aligned.transformBy(GeMatrix3d::translation(GeVector3d(3.0, 4.0, 0.0))));
    expectGePtNear(aligned.getExtensionPoint1(), GePoint3d(3.0, 4.0, 0.0));

    DmDimAngular angular(nullptr, dd, DmDimAngularData(
        GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), GePoint3d(0.0, 0.0, 0.0), GePoint3d(0.0, 10.0, 0.0), GePoint3d(5.0, 5.0, 0.0)));
    EXPECT_TRUE(angular.transformBy(GeMatrix3d::translation(GeVector3d(1.0, 2.0, 0.0))));
    expectGePtNear(angular.getEData().ptOnArc, GePoint3d(6.0, 7.0, 0.0));

    DmDimRadial radial(nullptr, dd, DmDimRadialData(GePoint3d(5.0, 0.0, 0.0), 2.0));
    EXPECT_TRUE(radial.transformBy(GeMatrix3d::scaling(3.0)));
    EXPECT_NEAR(radial.getLeader(), 6.0, kTol);

    DmDimDiametric diametric(nullptr, dd, DmDimDiametricData(GePoint3d(8.0, 0.0, 0.0), -2.0));
    EXPECT_TRUE(diametric.transformBy(GeMatrix3d::scaling(2.5)));
    EXPECT_NEAR(diametric.getLeader(), -5.0, kTol);

    DmLeader leader(nullptr, DmLeaderData(DmTypedId<DmDimensionStyle>{}, {GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0)}));
    EXPECT_TRUE(leader.transformBy(GeMatrix3d::translation(GeVector3d(2.0, 3.0, 0.0))));
    expectGePtNear(leader.getData().vertextes[1], GePoint3d(7.0, 8.0, 0.0));
}

TEST(EntityTransform, 文字与多行文字变换与缺陷修复验证)
{
    DmDocument doc;
    doc.initDoc();
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);

    TextData td(GePoint3d(2.0, 3.0, 0.0), 5.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                QStringLiteral("AB"), style, 0.0);
    DmText text(nullptr, td);
    text.setDocument(&doc);
    text.update();
    EXPECT_TRUE(text.transformBy(GeMatrix3d::translation(GeVector3d(10.0, -3.0, 0.0))));
    expectGePtNear(text.getPosition(), GePoint3d(12.0, 0.0, 0.0));
    expectVecNear(text.getDataConstPtr()->normal(), GeVector3d::kZAxis);

    EXPECT_TRUE(text.transformBy(GeMatrix3d::mirroring(GePoint3d(0.0, 0.0, 0.0), GePoint3d(0.0, 1.0, 0.0))));
    EXPECT_TRUE(Math2d::isAngleReadable(text.getAngle()));

    // 非等比缩放（水平文字）：高度不变、宽度因子翻倍、倾斜角仍为 0
    {
        TextData sData(GePoint3d(0.0, 0.0, 0.0), 4.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                       QStringLiteral("AB"), style, 0.0);
        DmText st(nullptr, sData);
        st.setDocument(&doc);
        st.update();
        ASSERT_TRUE(st.transformBy(GeMatrix3d::scaling(2.0, 1.0, 1.0)));
        EXPECT_NEAR(st.getHeight(), 4.0, kTol);
        EXPECT_NEAR(st.getWidthFactor(), 2.0, kTol);
        EXPECT_NEAR(st.getSlashAngle(), 0.0, kTol);
        EXPECT_NEAR(st.getAngle(), 0.0, kTol);
    }

    // 非等比缩放（旋转 45° 文字）：QR 分解还原出的 (angle, height, widthFactor, slashAngle) 与矩阵乘法一致
    {
        const double h0 = 3.0;
        const double wf0 = 0.8;
        const double sh0 = 0.2;
        const double a0 = kGeHalfPi * 0.5;
        TextData rData(GePoint3d(1.0, 2.0, 0.0), h0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                       QStringLiteral("AB"), style, a0);
        rData.setWidthFactor(wf0);
        rData.setSlashAngle(sh0);
        DmText rt(nullptr, rData);
        rt.setDocument(&doc);
        rt.update();
        const GeMatrix3d sx = GeMatrix3d::scaling(2.0, 1.0, 1.0);
        ASSERT_TRUE(rt.transformBy(sx));

        // 原始局部线性列向量经 sx 变换
        const double ca0 = std::cos(a0);
        const double sa0 = std::sin(a0);
        const double l0c0x = ca0 * h0 * wf0;
        const double l0c0y = sa0 * h0 * wf0;
        const double l0c1x = ca0 * h0 * std::tan(sh0) - sa0 * h0;
        const double l0c1y = sa0 * h0 * std::tan(sh0) + ca0 * h0;
        const double expC0x = 2.0 * l0c0x;
        const double expC0y = 1.0 * l0c0y;
        const double expC1x = 2.0 * l0c1x;
        const double expC1y = 1.0 * l0c1y;

        const double ca1 = std::cos(rt.getAngle());
        const double sa1 = std::sin(rt.getAngle());
        const double h1 = rt.getHeight();
        const double wf1 = rt.getWidthFactor();
        const double sh1 = rt.getSlashAngle();
        EXPECT_NEAR(ca1 * h1 * wf1, expC0x, 1.0e-8);
        EXPECT_NEAR(sa1 * h1 * wf1, expC0y, 1.0e-8);
        EXPECT_NEAR(ca1 * h1 * std::tan(sh1) - sa1 * h1, expC1x, 1.0e-8);
        EXPECT_NEAR(sa1 * h1 * std::tan(sh1) + ca1 * h1, expC1y, 1.0e-8);
    }

    // 纯水平切变：高度与宽度因子不变，slashAngle = atan(0.5)
    {
        TextData shData(GePoint3d(0.0, 0.0, 0.0), 5.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                        QStringLiteral("AB"), style, 0.0);
        DmText sht(nullptr, shData);
        sht.setDocument(&doc);
        sht.update();
        GeMatrix3d shear;
        shear.entry[0][1] = 0.5;
        ASSERT_TRUE(sht.transformBy(shear));
        EXPECT_NEAR(sht.getHeight(), 5.0, kTol);
        EXPECT_NEAR(sht.getWidthFactor(), 1.0, kTol);
        EXPECT_NEAR(sht.getSlashAngle(), std::atan(0.5), 1.0e-9);
    }

    // 带缩放镜像：仍保持角度可读（D14）
    {
        TextData mData(GePoint3d(0.0, 0.0, 0.0), 3.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                       QStringLiteral("AB"), style, 0.3);
        DmText mt(nullptr, mData);
        mt.setDocument(&doc);
        mt.update();
        const GeMatrix3d scaledMirror = GeMatrix3d::scaling(2.0) * GeMatrix3d::mirroring(GePoint3d::kOrigin, GePoint3d(0.0, 1.0, 0.0));
        ASSERT_TRUE(mt.transformBy(scaledMirror));
        EXPECT_TRUE(Math2d::isAngleReadable(mt.getAngle()));
    }

    // MText 旋转与缩放不再受旧 Bug 影响
    MTextData mtd(GePoint3d(10.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                  3.5, 20.0, QStringLiteral("Hello"), style, 0.0);
    DmMText mtext(nullptr, mtd);
    mtext.setDocument(&doc);
    mtext.update();
    EXPECT_TRUE(mtext.transformBy(GeMatrix3d::rotationZ(kGeHalfPi)));
    EXPECT_NEAR(mtext.getAngle(), kGeHalfPi, kTol);
    expectGePtNear(mtext.getPosition(), GePoint3d(0.0, 10.0, 0.0));

    EXPECT_TRUE(mtext.transformBy(GeMatrix3d::scaling(2.0)));
    EXPECT_NEAR(mtext.getAngle(), kGeHalfPi, kTol);
    EXPECT_NEAR(mtext.getCharHeight(), 5.0, kTol);
    EXPECT_NEAR(mtext.getWidth(), 40.0, kTol);
}

TEST(EntityTransform, 填充面域与代理实体变换)
{
    auto boundary = std::make_shared<DmEntityGroup>(true);
    boundary->addEntity(new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    boundary->addEntity(new DmLine(nullptr, GePoint3d(10.0, 0.0, 0.0), GePoint3d(10.0, 10.0, 0.0)));
    boundary->addEntity(new DmLine(nullptr, GePoint3d(10.0, 10.0, 0.0), GePoint3d(0.0, 10.0, 0.0)));
    boundary->addEntity(new DmLine(nullptr, GePoint3d(0.0, 10.0, 0.0), GePoint3d(0.0, 0.0, 0.0)));
    auto region = std::make_shared<DmRegion>(nullptr, RegionData(boundary, {}));
    region->update();

    HatchData hd(true, 1.0, 0.0, L"SOLID");
    hd.setBoundary(region);
    DmHatch hatch(nullptr, hd);
    hatch.update();
    EXPECT_TRUE(hatch.transformBy(GeMatrix3d::translation(GeVector3d(5.0, 5.0, 0.0))));
    expectPointNear(hatch.boundingBox().minPoint(), GePoint3d(5.0, 5.0, 0.0));
    expectPointNear(hatch.boundingBox().maxPoint(), GePoint3d(15.0, 15.0, 0.0));

    // 带圆边界的填充拒绝非相似缩放且保持原状
    auto circleBoundary = std::make_shared<DmEntityGroup>(true);
    circleBoundary->addEntity(new DmCircle(nullptr, CircleData(GePoint3d(0, 0, 0), 5.0)));
    auto circleRegion = std::make_shared<DmRegion>(nullptr, RegionData(circleBoundary, {}));
    circleRegion->update();
    EXPECT_FALSE(circleRegion->transformBy(GeMatrix3d::scaling(2.0, 1.0, 1.0)));
    expectPointNear(circleRegion->boundingBox().maxPoint(), GePoint3d(5.0, 5.0, 0.0));

    // 代理实体按权限决定是否累计变换
    DmProxyEntity lockedProxy(QStringLiteral("ext.missing.Locked"), DmProxyFlags::Erase);
    EXPECT_FALSE(lockedProxy.transformBy(GeMatrix3d::translation(GeVector3d(1.0, 2.0, 0.0))));
    EXPECT_TRUE(lockedProxy.transform().isIdentity());

    DmProxyEntity movableProxy(QStringLiteral("ext.missing.Movable"), DmProxyFlags::Transform);
    EXPECT_TRUE(movableProxy.transformBy(GeMatrix3d::translation(GeVector3d(3.0, 4.0, 0.0))));
    EXPECT_NEAR(movableProxy.transform().tx(), 3.0, kTol);
    EXPECT_NEAR(movableProxy.transform().ty(), 4.0, kTol);
}

TEST(EntityTransform, 空间搜索树GeBox3d与GePoint3d新重载)
{
    DmDocument doc;
    doc.initDoc();
    auto* l1 = new DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(4.0, 4.0, 0.0)));
    auto* l2 = new DmLine(nullptr, LineData(GePoint3d(20.0, 20.0, 0.0), GePoint3d(25.0, 25.0, 0.0)));
    auto* emptyEnt = new DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0)));
    emptyEnt->resetBorders();

    ASSERT_TRUE(doc.modelSpace()->add_direct(l1));
    ASSERT_TRUE(doc.modelSpace()->add_direct(l2));
    ASSERT_TRUE(doc.modelSpace()->add_direct(emptyEnt));

    SpacialSearchTree tree;
    EXPECT_FALSE(tree.bounds().has_value());
    tree.insert(l1);
    tree.insert(l2);
    tree.insert(emptyEnt);

    const std::optional<GeBox3d> total = tree.bounds();
    ASSERT_TRUE(total.has_value());
    expectPointNear(total->minPoint(), GePoint3d(0.0, 0.0, 0.0));
    expectPointNear(total->maxPoint(), GePoint3d(25.0, 25.0, 0.0));

    std::vector<DmEntity*> hits;
    tree.search(GeBox3d(GePoint3d(-1.0, -1.0, 0.0), GePoint3d(5.0, 5.0, 0.0)), hits);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits.front(), l1);

    double dist = 0.0;
    DmEntity* nearest = tree.nearest(
        GePoint3d(22.0, 22.0, 0.0),
        [](DmEntity* e) { return e->getDistanceToPoint(GePoint3d(22.0, 22.0, 0.0)); },
        &dist);
    EXPECT_EQ(nearest, l2);
    EXPECT_NEAR(dist, 0.0, kTol);

    // 变换后更新树
    EXPECT_TRUE(l1->transformBy(GeMatrix3d::translation(GeVector3d(100.0, 0.0, 0.0))));
    tree.update(l1);
    hits.clear();
    tree.search(GeBox3d(GePoint3d(99.0, -1.0, 0.0), GePoint3d(105.0, 5.0, 0.0)), hits);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits.front(), l1);
}
