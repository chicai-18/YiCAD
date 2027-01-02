/// @file test_ge_kernel.cpp
/// @brief 3D 纯数学几何内核 Ge* 与 DmVector/DmRect 桥接的单元测试

#include <gtest/gtest.h>

#include <cmath>
#include <type_traits>
#include <vector>

#include "GeBox3d.h"
#include "GeCurve3d.h"
#include "GeInterop.h"
#include "GeIntersect.h"
#include "GeMatrix3d.h"
#include "GeOffset.h"
#include "GePlane.h"
#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"
#include "GeVectorSolutions.h"
#include "KDTree.h"

namespace
{
// 编译期纯值类型与非多态契约校验
static_assert(!std::is_polymorphic_v<GeTol> && std::is_trivially_copyable_v<GeTol>);
static_assert(!std::is_polymorphic_v<GePoint3d> && std::is_trivially_copyable_v<GePoint3d>);
static_assert(!std::is_polymorphic_v<GeVector3d> && std::is_trivially_copyable_v<GeVector3d>);
static_assert(!std::is_polymorphic_v<GePlane> && std::is_trivially_copyable_v<GePlane>);
static_assert(!std::is_polymorphic_v<GeMatrix3d> && std::is_trivially_copyable_v<GeMatrix3d>);
static_assert(!std::is_polymorphic_v<GeBox3d> && std::is_trivially_copyable_v<GeBox3d>);
static_assert(!std::is_polymorphic_v<GeLine3d> && std::is_trivially_copyable_v<GeLine3d>);
static_assert(!std::is_polymorphic_v<GeRay3d> && std::is_trivially_copyable_v<GeRay3d>);
static_assert(!std::is_polymorphic_v<GeLineSeg3d> && std::is_trivially_copyable_v<GeLineSeg3d>);
static_assert(!std::is_polymorphic_v<GeCircle3d> && std::is_trivially_copyable_v<GeCircle3d>);
static_assert(!std::is_polymorphic_v<GeCircArc3d> && std::is_trivially_copyable_v<GeCircArc3d>);
static_assert(!std::is_polymorphic_v<GeEllipse3d> && std::is_trivially_copyable_v<GeEllipse3d>);
static_assert(!std::is_polymorphic_v<GePolylineVertex> && std::is_trivially_copyable_v<GePolylineVertex>);
static_assert(!std::is_polymorphic_v<GePolyline2d>);
static_assert(!std::is_polymorphic_v<GeNurbsCurve3d>);
static_assert(!std::is_polymorphic_v<GeTriangle3d> && std::is_trivially_copyable_v<GeTriangle3d>);

static_assert(sizeof(GePoint3d) == 3 * sizeof(double));
static_assert(sizeof(GeVector3d) == 3 * sizeof(double));
static_assert(sizeof(GeMatrix3d) == 16 * sizeof(double));

bool hasHit(const GeIntersectResult& res, const GePoint3d& expected, double tol = 1.0e-5)
{
    for (const GeIntersectPoint& p : res.points)
    {
        if (p.point.distanceTo(expected) <= tol)
        {
            return true;
        }
    }
    return false;
}

void expectPointNear(const GePoint3d& a, const GePoint3d& b, double tol = 1.0e-7)
{
    EXPECT_NEAR(a.x, b.x, tol);
    EXPECT_NEAR(a.y, b.y, tol);
    EXPECT_NEAR(a.z, b.z, tol);
}

void expectVectorNear(const GeVector3d& a, const GeVector3d& b, double tol = 1.0e-7)
{
    EXPECT_NEAR(a.x, b.x, tol);
    EXPECT_NEAR(a.y, b.y, tol);
    EXPECT_NEAR(a.z, b.z, tol);
}
} // namespace

// ---------------------------------------------------------------------------
// 点、向量、任意轴算法
// ---------------------------------------------------------------------------

TEST(GeKernel, 点与向量代数律与三维旋转)
{
    const GePoint3d p1(1.0, 2.0, 3.0);
    const GePoint3d p2(4.0, 6.0, 3.0);
    const GeVector3d v = p2 - p1;
    expectVectorNear(v, GeVector3d(3.0, 4.0, 0.0));
    EXPECT_NEAR(v.length(), 5.0, 1.0e-12);
    expectPointNear(p1 + v, p2);
    expectPointNear(v + p1, p2);
    expectPointNear(p2 - v, p1);

    EXPECT_TRUE(GeVector3d::kXAxis.isPerpendicularTo(GeVector3d::kYAxis));
    EXPECT_TRUE(GeVector3d::kXAxis.isParallelTo(GeVector3d(-3.0, 0.0, 0.0)));
    EXPECT_FALSE(GeVector3d::kXAxis.isCodirectionalTo(GeVector3d(-3.0, 0.0, 0.0)));
    EXPECT_TRUE(GeVector3d::kXAxis.isCodirectionalTo(GeVector3d(5.0, 0.0, 0.0)));

    // Rodrigues 绕任意轴旋转 180°
    const GeVector3d axis(1.0, 1.0, 0.0);
    const GeVector3d rotated = GeVector3d::kXAxis.rotateBy(kGePi, axis);
    expectVectorNear(rotated, GeVector3d::kYAxis, 1.0e-10);

    EXPECT_NEAR(GeVector3d::kXAxis.signedAngleTo(GeVector3d::kYAxis, GeVector3d::kZAxis), kGeHalfPi, 1.0e-12);
    EXPECT_NEAR(GeVector3d::kYAxis.signedAngleTo(GeVector3d::kXAxis, GeVector3d::kZAxis), -kGeHalfPi, 1.0e-12);
    EXPECT_NEAR(GeVector3d::kYAxis.ccwAngleTo(GeVector3d::kXAxis, GeVector3d::kZAxis), 1.5 * kGePi, 1.0e-12);
}

TEST(GeKernel, 任意轴算法在边界法向下保持右手单位正交基)
{
    const std::vector<GeVector3d> normals = {
        GeVector3d::kZAxis,
        -GeVector3d::kZAxis,
        GeVector3d::kXAxis,
        GeVector3d::kYAxis,
        GeVector3d(1.0, 2.0, 3.0),
        GeVector3d(1.0 / 64.0 * 0.9, 0.0, 1.0), // 低于阈值
        GeVector3d(1.0 / 64.0 * 1.1, 0.0, 1.0), // 高于阈值
    };
    for (const GeVector3d& n : normals)
    {
        GeVector3d x, y, z;
        GeVector3d::arbitraryAxisBasis(n, x, y, z);
        EXPECT_TRUE(x.isUnitLength());
        EXPECT_TRUE(y.isUnitLength());
        EXPECT_TRUE(z.isUnitLength());
        EXPECT_TRUE(x.isPerpendicularTo(y));
        EXPECT_TRUE(y.isPerpendicularTo(z));
        EXPECT_TRUE(z.isPerpendicularTo(x));
        expectVectorNear(x.cross(y), z, 1.0e-12);
    }
}

// ---------------------------------------------------------------------------
// 平面与矩阵
// ---------------------------------------------------------------------------

TEST(GeKernel, 矩阵旋转镜像求逆与OCS往返)
{
    const GeMatrix3d rot = GeMatrix3d::rotation(kGeHalfPi, GeVector3d(0.0, 1.0, 0.0), GePoint3d(1.0, 0.0, 0.0));
    const auto invRot = rot.tryInverse();
    ASSERT_TRUE(invRot.has_value());
    EXPECT_TRUE((rot * (*invRot)).isIdentity(GeTol{1.0e-10, 1.0e-10, 1.0e-8}));

    const GePlane mirrorPlane(GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 0.0));
    const GeMatrix3d mir = GeMatrix3d::mirroring(mirrorPlane);
    expectPointNear(mir.transformPoint(GePoint3d(3.0, 1.0, 5.0)), GePoint3d(-1.0, -3.0, 5.0), 1.0e-10);
    EXPECT_TRUE(mir.hasMirroring());

    // OCS <-> WCS 往返（向量版与平面版）
    const GeVector3d tiltedN(1.0, -2.0, 3.0);
    const GeMatrix3d p2w = GeMatrix3d::planeToWorld(tiltedN);
    const GeMatrix3d w2p = GeMatrix3d::worldToPlane(tiltedN);
    EXPECT_TRUE((p2w * w2p).isIdentity(GeTol{1.0e-10, 1.0e-10, 1.0e-8}));

    const GePlane plane(GePoint3d(10.0, -5.0, 7.0), tiltedN);
    const GePoint3d sample(13.0, 2.0, -1.0);
    expectPointNear(GeMatrix3d::planeToWorld(plane).transformPoint(GeMatrix3d::worldToPlane(plane).transformPoint(sample)),
                    sample, 1.0e-10);
}

TEST(GeKernel, 矩阵相似判定仿射分解与法向变换)
{
    double scale = 0.0;
    const GeMatrix3d sim = GeMatrix3d::translation(GeVector3d(4.0, -2.0, 1.0))
                         * GeMatrix3d::rotation(0.7, GeVector3d(1.0, 2.0, 3.0))
                         * GeMatrix3d::scaling(2.5)
                         * GeMatrix3d::mirroring(GePlane::kYZPlane);
    EXPECT_TRUE(sim.isSimilarity(&scale));
    EXPECT_NEAR(scale, 2.5, 1.0e-10);

    const GeMatrix3d nonUniXY = GeMatrix3d::scaling(2.0, 3.0, 1.0);
    EXPECT_FALSE(nonUniXY.isSimilarity());
    EXPECT_FALSE(nonUniXY.isPlanarSimilarity(GeVector3d::kZAxis));

    const GeMatrix3d nonUniZ = GeMatrix3d::scaling(2.0, 2.0, 5.0);
    EXPECT_FALSE(nonUniZ.isSimilarity());
    EXPECT_TRUE(nonUniZ.isPlanarSimilarity(GeVector3d::kZAxis, &scale));
    EXPECT_NEAR(scale, 2.0, 1.0e-10);

    // 含旋转 + 错切 + 非均匀缩放 + 镜像 + 平移的复合矩阵分解重构
    GeMatrix3d shear;
    shear.entry[0][1] = 0.35;
    shear.entry[0][2] = -0.2;
    shear.entry[1][2] = 0.15;
    const GeMatrix3d complex = GeMatrix3d::translation(GeVector3d(5.0, -3.0, 2.0))
                             * GeMatrix3d::rotation(0.4, GeVector3d(1.0, -1.0, 2.0))
                             * shear
                             * GeMatrix3d::scaling(-1.5, 2.0, 0.8);
    const auto decomp = complex.decomposeAffine();
    ASSERT_TRUE(decomp.has_value());
    EXPECT_TRUE(decomp->hasReflection);
    EXPECT_TRUE(decomp->hasShear);
    EXPECT_TRUE(decomp->toMatrix().isEqualTo(complex, GeTol{1.0e-9, 1.0e-9, 1.0e-8}));

    // transformNormal 在非均匀缩放下保持法向与变换后切向正交
    const GeVector3d t(1.0, 1.0, 0.0);
    const GeVector3d n(-1.0, 1.0, 0.0);
    const GeVector3d tt = nonUniXY.transformVector(t);
    const GeVector3d tn = nonUniXY.transformNormal(n);
    EXPECT_TRUE(tn.isUnitLength());
    EXPECT_NEAR(tt.dot(tn), 0.0, 1.0e-12);
}

// ---------------------------------------------------------------------------
// 包围盒
// ---------------------------------------------------------------------------

TEST(GeKernel, 包围盒空盒语义与旋转变换)
{
    GeBox3d empty;
    EXPECT_TRUE(empty.isEmpty());
    EXPECT_FALSE(empty.contains(GePoint3d::kOrigin));
    EXPECT_FALSE(empty.intersects(GeBox3d(GePoint3d(-1, -1, -1), GePoint3d(1, 1, 1))));
    empty.transformBy(GeMatrix3d::translation(GeVector3d(10, 20, 30)));
    EXPECT_TRUE(empty.isEmpty());

    GeBox3d unit(GePoint3d(-1.0, -1.0, 0.0), GePoint3d(1.0, 1.0, 2.0));
    empty.merge(unit);
    EXPECT_FALSE(empty.isEmpty());
    EXPECT_TRUE(empty.isEqualTo(unit));

    unit.transformBy(GeMatrix3d::rotationZ(kGePi * 0.25));
    EXPECT_NEAR(unit.width(), 2.0 * std::sqrt(2.0), 1.0e-10);
    EXPECT_NEAR(unit.height(), 2.0 * std::sqrt(2.0), 1.0e-10);
    EXPECT_NEAR(unit.depth(), 2.0, 1.0e-10);
}

// ---------------------------------------------------------------------------
// 直线、射线、线段、圆、圆弧
// ---------------------------------------------------------------------------

TEST(GeKernel, 线性曲线与圆弧求值包围盒和变换)
{
    const GeLineSeg3d seg(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    expectPointNear(seg.closestPointTo(GePoint3d(15.0, 3.0, 4.0), true), GePoint3d(10.0, 0.0, 0.0));
    expectPointNear(seg.closestPointTo(GePoint3d(15.0, 3.0, 4.0), false), GePoint3d(15.0, 0.0, 0.0));
    EXPECT_FALSE(seg.paramAtPoint(GePoint3d(12.0, 0.0, 0.0)).has_value());
    EXPECT_NEAR(seg.paramAtPoint(GePoint3d(2.5, 0.0, 0.0)).value(), 0.25, 1.0e-12);

    // 3D 倾斜圆的精确包围盒
    const GeCircle3d c3d(GePoint3d(1.0, 2.0, 3.0), 5.0, GeVector3d(1.0, 1.0, 1.0));
    const GeBox3d cb = c3d.boundingBox();
    const double expectedSpan = 5.0 * std::sqrt(2.0 / 3.0);
    EXPECT_NEAR(cb.minPoint().x, 1.0 - expectedSpan, 1.0e-10);
    EXPECT_NEAR(cb.maxPoint().x, 1.0 + expectedSpan, 1.0e-10);
    EXPECT_NEAR(cb.maxPoint().z, 3.0 + expectedSpan, 1.0e-10);

    // 圆/圆弧在非等比缩放下返回 std::nullopt，在镜像下保持端点映射
    EXPECT_FALSE(c3d.transformBy(GeMatrix3d::scaling(2.0, 3.0, 1.0)).has_value());

    const auto arcOpt = GeCircArc3d::fromStartEndBulge(GePoint3d(1.0, 0.0, 0.0), GePoint3d(-1.0, 0.0, 0.0), 1.0);
    ASSERT_TRUE(arcOpt.has_value());
    EXPECT_NEAR(arcOpt->radius, 1.0, 1.0e-10);
    expectPointNear(arcOpt->midPoint(), GePoint3d(0.0, 1.0, 0.0), 1.0e-10);

    const GeMatrix3d mirrorX = GeMatrix3d::mirroring(GePoint3d(0, 0, 0), GePoint3d(1, 0, 0));
    const auto mirroredArc = arcOpt->transformBy(mirrorX);
    ASSERT_TRUE(mirroredArc.has_value());
    expectPointNear(mirroredArc->midPoint(), GePoint3d(0.0, -1.0, 0.0), 1.0e-10);
    expectPointNear(mirroredArc->startPoint(), GePoint3d(1.0, 0.0, 0.0), 1.0e-10);
    expectPointNear(mirroredArc->endPoint(), GePoint3d(-1.0, 0.0, 0.0), 1.0e-10);
}

// ---------------------------------------------------------------------------
// 椭圆
// ---------------------------------------------------------------------------

TEST(GeKernel, 椭圆积分弧长渐屈线最近点与任意仿射变换)
{
    const GeEllipse3d circleAsEllipse(GePoint3d::kOrigin, GeVector3d::kXAxis, GeVector3d::kZAxis, 5.0, 5.0);
    EXPECT_NEAR(circleAsEllipse.length(), kGeTwoPi * 5.0, 1.0e-11);

    // Ramanujan 高精度参考值：a=10, b=6 => 周长约 51.05399773...
    const GeEllipse3d e(GePoint3d(2.0, -1.0, 0.0), GeVector3d::kXAxis, GeVector3d::kZAxis, 10.0, 6.0);
    EXPECT_NEAR(e.length(), 51.0539977308, 1.0e-7);

    // 导数数值差分验证
    const double tTest = 0.85;
    const double h = 1.0e-6;
    const GeVector3d numD1 = (e.pointAtParam(tTest + h) - e.pointAtParam(tTest - h)) / (2.0 * h);
    expectVectorNear(e.firstDeriv(tTest), numD1, 1.0e-6);

    // 渐屈线内部点最近点（容易落入局部极小的困难测试点）
    // 同时验证一阶正交条件与密集采样全局最优性
    const GeEllipse3d eLocal(GePoint3d::kOrigin, GeVector3d::kXAxis, GeVector3d::kZAxis, 10.0, 3.0);
    const GePoint3d inside(1.0, 0.1, 0.0);
    double cpParam = 0.0;
    const GePoint3d cp = eLocal.closestPointTo(inside, true, &cpParam);
    const double cpDist = cp.distanceTo(inside);
    EXPECT_TRUE(eLocal.isOn(cp, GeTol{1.0e-7, 1.0e-7, 1.0e-6}));
    EXPECT_NEAR((cp - inside).dot(eLocal.firstDeriv(cpParam)), 0.0, 1.0e-9);
    for (int i = 0; i < 3600; ++i)
    {
        const double t = kGeTwoPi * (static_cast<double>(i) / 3600.0);
        EXPECT_LE(cpDist, eLocal.pointAtParam(t).distanceTo(inside) + 1.0e-9);
    }

    // 椭圆弧经非等比缩放 + 错切 + 镜像 + 3D 旋转后与逐点变换完全一致
    const GeEllipse3d arc(GePoint3d(1.0, 2.0, 0.0), GeVector3d::kXAxis, GeVector3d::kZAxis, 8.0, 4.0, 0.2, 2.1);
    GeMatrix3d shear;
    shear.entry[0][1] = 0.4;
    const GeMatrix3d xform = GeMatrix3d::translation(GeVector3d(-3.0, 5.0, 2.0))
                           * GeMatrix3d::rotation(0.6, GeVector3d(1.0, 1.0, 0.0))
                           * shear
                           * GeMatrix3d::scaling(1.5, -0.7, 1.2);
    const auto transformed = arc.transformBy(xform);
    ASSERT_TRUE(transformed.has_value());
    expectPointNear(transformed->startPoint(), xform.transformPoint(arc.startPoint()), 1.0e-9);
    expectPointNear(transformed->midPoint(), xform.transformPoint(arc.midPoint()), 1.0e-9);
    expectPointNear(transformed->endPoint(), xform.transformPoint(arc.endPoint()), 1.0e-9);
}

// ---------------------------------------------------------------------------
// 多段线、NURBS、三角形
// ---------------------------------------------------------------------------

TEST(GeKernel, 多段线OCS凸度面积与镜像凸度翻转)
{
    // 单位半圆 + 底部直线构成闭合半圆盘，面积 = π * r^2 / 2
    GePolyline2d semi({
        {0.0, 0.0, 0.0},
        {2.0, 0.0, 1.0}, // 半圆逆时针回到 (0, 0)
    }, true);
    EXPECT_NEAR(semi.signedArea(), 0.5 * kGePi, 1.0e-10);
    EXPECT_NEAR(semi.length(), 2.0 + kGePi, 1.0e-10);

    // 镜像后法向仍为 +Z，凸度应自动翻转为 -1，且半圆弧顶点落在 y = -1
    const GeMatrix3d mirrorX = GeMatrix3d::mirroring(GePoint3d(0, 0, 0), GePoint3d(1, 0, 0));
    const auto mirrored = semi.transformBy(mirrorX);
    ASSERT_TRUE(mirrored.has_value());
    EXPECT_NEAR(mirrored->vertexAt(1).bulge, -1.0, 1.0e-10);
    expectPointNear(mirrored->pointAtParam(1.5), GePoint3d(1.0, -1.0, 0.0), 1.0e-10);

    // 带倾斜 OCS 法向与高程
    GePolyline2d tilted({{0.0, 0.0, 0.0}, {3.0, 0.0, 0.0}, {3.0, 4.0, 0.0}}, false, GeVector3d(0.0, 1.0, 1.0), 5.0);
    EXPECT_NEAR(tilted.length(), 7.0, 1.0e-10);
    EXPECT_TRUE(tilted.plane().contains(tilted.vertexPoint3d(0)));
    EXPECT_TRUE(tilted.plane().contains(tilted.vertexPoint3d(2)));
}

TEST(GeKernel, 有理NURBS四分之一圆求值导数弧长与最近点)
{
    const double w = std::sqrt(0.5);
    const GeNurbsCurve3d qcircle(
        2,
        {GePoint3d(1.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0), GePoint3d(0.0, 1.0, 0.0)},
        {0.0, 0.0, 0.0, 1.0, 1.0, 1.0},
        {1.0, w, 1.0});
    ASSERT_TRUE(qcircle.isValid());
    EXPECT_TRUE(qcircle.isRational());
    EXPECT_NEAR(qcircle.pointAtParam(0.5).distanceTo(GePoint3d::kOrigin), 1.0, 1.0e-12);
    EXPECT_NEAR(qcircle.length(), kGeHalfPi, 1.0e-10);

    const double h = 1.0e-6;
    const GeVector3d numD1 = (qcircle.pointAtParam(0.3 + h) - qcircle.pointAtParam(0.3 - h)) / (2.0 * h);
    expectVectorNear(qcircle.firstDeriv(0.3), numD1, 1.0e-6);

    const GePoint3d cp = qcircle.closestPointTo(GePoint3d(2.0, 2.0, 0.0));
    expectPointNear(cp, GePoint3d(w, w, 0.0), 1.0e-9);

    std::vector<GePoint3d> pts;
    qcircle.sample(pts, 1.0e-3);
    EXPECT_GT(pts.size(), 4u);
    expectPointNear(pts.front(), GePoint3d(1.0, 0.0, 0.0), 1.0e-12);
    expectPointNear(pts.back(), GePoint3d(0.0, 1.0, 0.0), 1.0e-12);
}

TEST(GeKernel, 三角形重心面积与Voronoi最近点)
{
    const GeTriangle3d tri(GePoint3d(0.0, 0.0, 0.0), GePoint3d(4.0, 0.0, 0.0), GePoint3d(0.0, 3.0, 0.0));
    EXPECT_NEAR(tri.area(), 6.0, 1.0e-12);
    expectVectorNear(tri.normal(), GeVector3d::kZAxis);
    EXPECT_TRUE(tri.contains(GePoint3d(1.0, 1.0, 0.0)));
    EXPECT_FALSE(tri.contains(GePoint3d(3.0, 3.0, 0.0)));
    expectPointNear(tri.closestPointTo(GePoint3d(1.0, 1.0, 5.0)), GePoint3d(1.0, 1.0, 0.0));
    expectPointNear(tri.closestPointTo(GePoint3d(-2.0, -3.0, 1.0)), GePoint3d(0.0, 0.0, 0.0));
}

// ---------------------------------------------------------------------------
// 求交 GeIntersect
// ---------------------------------------------------------------------------

TEST(GeKernel, 线性与平面求交)
{
    const GeLineSeg3d s1(GePoint3d(-5, 0, 0), GePoint3d(5, 0, 0));
    const GeLineSeg3d s2(GePoint3d(0, -5, 0), GePoint3d(0, 5, 0));
    const auto r1 = GeIntersect::intersect(s1, s2);
    ASSERT_EQ(r1.size(), 1u);
    expectPointNear(r1.points[0].point, GePoint3d::kOrigin);

    const GeLineSeg3d col1(GePoint3d(0, 0, 0), GePoint3d(4, 0, 0));
    const GeLineSeg3d col2(GePoint3d(2, 0, 0), GePoint3d(6, 0, 0));
    EXPECT_TRUE(GeIntersect::intersect(col1, col2).isOverlap);

    const auto planeLine = GeIntersect::intersect(GePlane::kXYPlane, GePlane::kYZPlane);
    ASSERT_TRUE(planeLine.has_value());
    EXPECT_TRUE(planeLine->direction.isParallelTo(GeVector3d::kYAxis));
}

TEST(GeKernel, 线圆与圆圆精确相切和三维非共面求交)
{
    const GeCircle3d c(GePoint3d::kOrigin, 5.0);
    const GeLine3d tangent(GePoint3d(-10.0, 5.0, 0.0), GeVector3d::kXAxis);
    const auto lt = GeIntersect::intersect(tangent, c);
    ASSERT_EQ(lt.size(), 1u);
    EXPECT_TRUE(lt.hasTangent());
    expectPointNear(lt.points[0].point, GePoint3d(0.0, 5.0, 0.0));

    // 圆圆外切与内切
    const GeCircle3d cOuter(GePoint3d(8.0, 0.0, 0.0), 3.0);
    const auto ccOut = GeIntersect::intersect(c, cOuter);
    ASSERT_EQ(ccOut.size(), 1u);
    EXPECT_TRUE(ccOut.hasTangent());
    expectPointNear(ccOut.points[0].point, GePoint3d(5.0, 0.0, 0.0));

    const GeCircle3d cInner(GePoint3d(2.0, 0.0, 0.0), 3.0);
    const auto ccIn = GeIntersect::intersect(c, cInner);
    ASSERT_EQ(ccIn.size(), 1u);
    EXPECT_TRUE(ccIn.hasTangent());
    expectPointNear(ccIn.points[0].point, GePoint3d(5.0, 0.0, 0.0));

    // 非共面两圆相交（XY 平面半径 5 与 XZ 平面半径 5，交于 (±5, 0, 0)）
    const GeCircle3d cXZ(GePoint3d::kOrigin, 5.0, GeVector3d::kYAxis);
    const auto cc3d = GeIntersect::intersect(c, cXZ);
    ASSERT_EQ(cc3d.size(), 2u);
    EXPECT_TRUE(hasHit(cc3d, GePoint3d(5.0, 0.0, 0.0)));
    EXPECT_TRUE(hasHit(cc3d, GePoint3d(-5.0, 0.0, 0.0)));
}

TEST(GeKernel, 椭圆求交含相切重合与多段线求交)
{
    const GeEllipse3d e1(GePoint3d::kOrigin, GeVector3d::kXAxis, GeVector3d::kZAxis, 5.0, 3.0);
    const GeLine3d tangent(GePoint3d(-10.0, 3.0, 0.0), GeVector3d::kXAxis);
    const auto le = GeIntersect::intersect(tangent, e1);
    ASSERT_EQ(le.size(), 1u);
    EXPECT_TRUE(le.hasTangent());
    expectPointNear(le.points[0].point, GePoint3d(0.0, 3.0, 0.0));

    // 圆与椭圆内切于 (0, ±3, 0)
    const GeCircle3d cIn(GePoint3d::kOrigin, 3.0);
    const auto ce = GeIntersect::intersect(cIn, e1);
    ASSERT_EQ(ce.size(), 2u);
    EXPECT_TRUE(ce.hasTangent());
    EXPECT_TRUE(hasHit(ce, GePoint3d(0.0, 3.0, 0.0)));
    EXPECT_TRUE(hasHit(ce, GePoint3d(0.0, -3.0, 0.0)));

    // 十字正交两椭圆 4 交点 + 精确重合
    const GeEllipse3d e2(GePoint3d::kOrigin, GeVector3d::kYAxis, GeVector3d::kZAxis, 5.0, 3.0);
    const auto ee = GeIntersect::intersect(e1, e2);
    EXPECT_EQ(ee.size(), 4u);
    EXPECT_TRUE(GeIntersect::intersect(e1, e1).isOverlap);

    // 椭圆外切于 (5, 0, 0)
    const GeEllipse3d eTan(GePoint3d(8.0, 0.0, 0.0), GeVector3d::kXAxis, GeVector3d::kZAxis, 3.0, 2.0);
    const auto eeTan = GeIntersect::intersect(e1, eTan);
    ASSERT_EQ(eeTan.size(), 1u);
    EXPECT_TRUE(eeTan.hasTangent());
    expectPointNear(eeTan.points[0].point, GePoint3d(5.0, 0.0, 0.0), 1.0e-5);

    // 含圆弧凸度的多段线与直线求交
    GePolyline2d poly({{0.0, 0.0, 0.0}, {4.0, 0.0, 1.0}}, true);
    const GeLine3d midLine(GePoint3d(2.0, -5.0, 0.0), GeVector3d::kYAxis);
    const auto pl = GeIntersect::intersect(poly, midLine);
    ASSERT_EQ(pl.size(), 2u);
    EXPECT_TRUE(hasHit(pl, GePoint3d(2.0, 0.0, 0.0)));
    EXPECT_TRUE(hasHit(pl, GePoint3d(2.0, 2.0, 0.0)));
}

// ---------------------------------------------------------------------------
// 偏移 GeOffset 与桥接 GeInterop
// ---------------------------------------------------------------------------

TEST(GeKernel, 曲线偏移符号约定与椭圆平行曲线)
{
    const GeCircle3d c(GePoint3d::kOrigin, 5.0);
    const auto cOut = GeOffset::offset(c, 2.0);
    ASSERT_TRUE(cOut.has_value());
    EXPECT_NEAR(cOut->radius, 7.0, 1.0e-12);
    EXPECT_FALSE(GeOffset::offset(c, -6.0).has_value());

    const auto cTowardIn = GeOffset::offsetToward(c, GePoint3d(1.0, 0.0, 0.0), 2.0);
    ASSERT_TRUE(cTowardIn.has_value());
    EXPECT_NEAR(cTowardIn->radius, 3.0, 1.0e-12);

    // 沿 +X 方向直线，T × (+Z) = -Y
    const GeLine3d line(GePoint3d::kOrigin, GeVector3d::kXAxis);
    const auto lOff = GeOffset::offset(line, 3.0);
    ASSERT_TRUE(lOff.has_value());
    expectPointNear(lOff->origin, GePoint3d(0.0, -3.0, 0.0));

    // 椭圆精确等距平行曲线采样点到原椭圆距离恒等于 |distance|
    const GeEllipse3d e(GePoint3d::kOrigin, GeVector3d::kXAxis, GeVector3d::kZAxis, 10.0, 6.0);
    const auto parallel = GeOffset::offsetParallelPoints(e, 1.5, 32);
    ASSERT_EQ(parallel.size(), 32u);
    for (const GePoint3d& p : parallel)
    {
        EXPECT_NEAR(e.distanceTo(p), 1.5, 1.0e-5);
    }

    // 闭合矩形（CCW）正向偏移应向外扩张（正值面积变大，负值面积变小）
    const GePolyline2d rect({{0, 0, 0}, {10, 0, 0}, {10, 6, 0}, {0, 6, 0}}, true);
    const auto rectOut = GeOffset::offset(rect, 1.0);
    ASSERT_TRUE(rectOut.has_value());
    EXPECT_NEAR(rectOut->area(), 12.0 * 8.0, 1.0e-9);
    const auto rectIn = GeOffset::offset(rect, -1.0);
    ASSERT_TRUE(rectIn.has_value());
    EXPECT_NEAR(rectIn->area(), 8.0 * 4.0, 1.0e-9);
}

TEST(GeKernel, GeInterop与DmVector和DmRect无损桥接往返)
{
    const DmVector valid(1.25, -2.5, 3.75);
    const auto gp = tryToGePoint3d(valid);
    ASSERT_TRUE(gp.has_value());
    expectPointNear(*gp, GePoint3d(1.25, -2.5, 3.75));
    const DmVector roundTrip = toDmVector(*gp);
    EXPECT_TRUE(roundTrip.valid);
    EXPECT_DOUBLE_EQ(roundTrip.x, 1.25);
    EXPECT_DOUBLE_EQ(roundTrip.y, -2.5);
    EXPECT_DOUBLE_EQ(roundTrip.z, 3.75);

    const DmVector invalid(false);
    EXPECT_FALSE(tryToGePoint3d(invalid).has_value());
    EXPECT_FALSE(tryToGeVector3d(invalid).has_value());
    EXPECT_FALSE(toDmVector(std::optional<GePoint3d>{}).valid);

    const DmRect r(DmVector(-1.0, -2.0, 0.0), DmVector(3.0, 4.0, 0.0));
    const GeBox3d box = toGeBox3d(r);
    EXPECT_FALSE(box.isEmpty());
    const DmRect rBack = toDmRect(box);
    EXPECT_DOUBLE_EQ(rBack.minP().x, -1.0);
    EXPECT_DOUBLE_EQ(rBack.maxP().y, 4.0);
}

TEST(GeKernel, GeVectorSolutions增删变换与最近点查询)
{
    GeVectorSolutions sol;
    EXPECT_TRUE(sol.empty());
    EXPECT_FALSE(sol.get(0).has_value());

    sol.push_back(GePoint3d(1.0, 0.0, 0.0));
    sol.push_back(GePoint3d(4.0, 0.0, 0.0));
    sol.setTangent(true);
    EXPECT_EQ(sol.size(), 2u);
    EXPECT_TRUE(sol.isTangent());

    const auto closest = sol.getClosest(GePoint3d(3.5, 0.2, 0.0));
    ASSERT_TRUE(closest.has_value());
    expectPointNear(*closest, GePoint3d(4.0, 0.0, 0.0));

    sol.move(GeVector3d(0.0, 2.0, 0.0));
    expectPointNear(sol[0], GePoint3d(1.0, 2.0, 0.0));
    sol.rotate(GePoint3d(0.0, 2.0, 0.0), kGeHalfPi);
    expectPointNear(sol[0], GePoint3d(0.0, 3.0, 0.0), 1.0e-10);
    sol.scale(GePoint3d::kOrigin, GeVector3d(2.0, 2.0, 1.0));
    expectPointNear(sol[0], GePoint3d(0.0, 6.0, 0.0), 1.0e-10);

    GeVectorSolutions other;
    other.push_back(sol[0]);
    other.push_back(sol[1]);
    other.setTangent(true);
    EXPECT_EQ(sol, other);
}

TEST(GeKernel, KDTree支持GePoint3d范围查询与最小维度查询)
{
    const std::vector<GePoint3d> pts = {
        GePoint3d(0.0, 0.0, 0.0),
        GePoint3d(1.0, 0.0, 0.0),
        GePoint3d(5.0, 5.0, 0.0),
        GePoint3d(10.0, -2.0, 0.0),
    };
    KDTree<GePoint3d> tree(pts);
    EXPECT_EQ(tree.findMin(0), 0u);
    EXPECT_EQ(tree.findMin(1), 3u);

    const std::vector<size_t> inCube = tree.getPointsWithinCube(GePoint3d(0.5, 0.0, 0.0), 0.75);
    ASSERT_EQ(inCube.size(), 2u);
    EXPECT_TRUE(std::find(inCube.begin(), inCube.end(), 0u) != inCube.end());
    EXPECT_TRUE(std::find(inCube.begin(), inCube.end(), 1u) != inCube.end());

    tree.insertPoint(GePoint3d(-3.0, 0.2, 0.0));
    EXPECT_EQ(tree.findMin(0), 4u);
}

TEST(GeKernel, 二维辅助函数dot2d与distance2dSqTo与contains2d)
{
    const GeVector3d v1(3.0, 4.0, 100.0);
    const GeVector3d v2(-2.0, 5.0, -50.0);
    EXPECT_DOUBLE_EQ(v1.dot2d(v2), 14.0);

    const GePoint3d p1(1.0, 2.0, 99.0);
    const GePoint3d p2(4.0, 6.0, -17.0);
    EXPECT_DOUBLE_EQ(p1.distance2dSqTo(p2), 25.0);

    const GeBox3d outer(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 10.0, 1.0));
    const GeBox3d inner(GePoint3d(2.0, 3.0, 50.0), GePoint3d(8.0, 7.0, 60.0));
    const GeBox3d outside(GePoint3d(2.0, 3.0, 0.0), GePoint3d(10.5, 7.0, 1.0));
    EXPECT_TRUE(outer.contains2d(inner));
    EXPECT_FALSE(outer.contains2d(outside));
    EXPECT_TRUE(outer.contains2d(outside, 0.6));
    EXPECT_FALSE(outer.contains2d(GeBox3d{}));
}
