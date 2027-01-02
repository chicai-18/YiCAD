/// @file test_graphics_entities.cpp
/// @brief 各内置实体的 worldDraw 输出（RENDER_PLAN.md 2.2 步）
///
/// 简单实体逐行比对 GiTextDump 写出的文本；复合实体（填充、块参照、标注、引线）比对结构：
/// 哪些部分嵌套绘制、属性从哪里来、块参照的变换。最后用样本文档（tests/support/OcdSampleDocument.h）
/// 检查每个实体都画出了东西，且经 GI 流记录再重放与直接绘制一致。文字见 test_graphics_text.cpp。

#include <gtest/gtest.h>

#include <QImage>

#include "DmLeader.h"
#include "DmDimRadial.h"
#include "DmDimLinear.h"
#include "DmDimDiametric.h"
#include "DmDimAngular.h"
#include "DmDimAligned.h"
#include "DmArc.h"
#include "DmAttributeDefinition.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmCircle.h"
#include "DmDocument.h"
#include "DmEllipse.h"
#include "DmEntityGroup.h"
#include "DmHatch.h"
#include "DmImage.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "DmPattern.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmRay.h"
#include "DmRegion.h"
#include "DmSolid.h"
#include "DmSpline.h"
#include "DmXline.h"
#include "GiStream.h"
#include "GiTextDump.h"
#include "HatchPatternClipper.h"
#include "support/OcdSampleDocument.h"

namespace
{

constexpr double kDeg = 3.14159265358979323846 / 180.0;

/// @brief 文本里 needle 出现的次数
int count(const std::string& text, const std::string& needle)
{
    int n = 0;
    for (std::size_t pos = text.find(needle); pos != std::string::npos; pos = text.find(needle, pos + needle.size()))
    {
        ++n;
    }
    return n;
}

}  // namespace

// ---------------------------------------------------------------------------
// 属性
// ---------------------------------------------------------------------------

TEST(GiEntityTest, 属性按实体自身的画笔与图层给出)
{
    DmDocument doc;
    DmLayer* layer0 = doc.getLayerTable()->find(QStringLiteral("0"));
    ASSERT_NE(layer0, nullptr);
    DmPoint p(nullptr, PointData(GePoint3d::kOrigin));
    p.setLayer(layer0);
    p.setPen(DmPen(DmColor::byLayer(), DM::WidthByLayer, doc.getLineTypeTable()->getLineTypeByLayer()));
    EXPECT_EQ(giDump(p), "color ByLayer\n"
                         "lineweight ByLayer\n"
                         "linetype ByLayer\n"
                         "layer 0\n"
                         "---\n"
                         "point (0,0)\n");

    p.setPen(DmPen(DmColor(10, 20, 30), DM::Width07, doc.getLineTypeTable()->continuousId()));
    p.setLayer(static_cast<DmLayer*>(nullptr));
    EXPECT_EQ(giDump(p), "color rgb(10,20,30)\n"
                         "lineweight 25\n"
                         "linetype Continuous\n"
                         "layer -\n"
                         "---\n"
                         "point (0,0)\n");
}

TEST(GiEntityTest, 实体线型比例不为1时给出)
{
    // GI 里线型比例的初值为 1，为 1 时不给出（其余用例的输出因此不变）
    DmDocument doc;
    DmPoint p(nullptr, PointData(GePoint3d::kOrigin));
    p.setPen(DmPen(DmColor(10, 20, 30), DM::Width07, doc.getLineTypeTable()->getLineTypeContinuous()));
    p.setLineTypeScale(0.5);
    EXPECT_EQ(giDump(p), "color rgb(10,20,30)\n"
                         "lineweight 25\n"
                         "linetype Continuous\n"
                         "layer -\n"
                         "linetypescale 0.5\n"
                         "---\n"
                         "point (0,0)\n");
}

TEST(GiEntityTest, 无效画笔的三项都取外层)
{
    // 多段线原先生成的子实体用无效画笔表示"全部随父实体"，与 ByBlock 等价
    DmPoint p(nullptr, PointData(GePoint3d::kOrigin));
    p.setPen(DmPen::invalid());
    p.setLayer(static_cast<DmLayer*>(nullptr));
    EXPECT_EQ(giDump(p), "color ByBlock\n"
                         "lineweight ByBlock\n"
                         "linetype ByBlock\n"
                         "layer -\n"
                         "---\n"
                         "point (0,0)\n");
}

// ---------------------------------------------------------------------------
// 简单实体
// ---------------------------------------------------------------------------

TEST(GiEntityTest, 点直线射线构造线)
{
    EXPECT_EQ(giDumpGeometry(DmPoint(nullptr, PointData(GePoint3d(1.0, 2.0, 0.0)))), "point (1,2)\n");
    EXPECT_EQ(giDumpGeometry(DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(3.0, 4.0, 0.0))), "polyline (0,0) (3,4)\n");
    EXPECT_EQ(giDumpGeometry(DmRay(nullptr, RayData(GePoint3d(1.0, 1.0, 0.0), GeVector3d(0.6, 0.8, 0.0)))),
              "ray (1,1) dir=(0.6,0.8)\n");
    EXPECT_EQ(giDumpGeometry(DmXline(nullptr, XLineData(GePoint3d(0.0, 5.0, 0.0), GeVector3d(1.0, 0.0, 0.0)))),
              "xline (0,5) dir=(1,0)\n");
}

TEST(GiEntityTest, 圆弧按翻正后的角度逆时针给出)
{
    EXPECT_EQ(giDumpGeometry(DmArc(nullptr, ArcData(GePoint3d(1.0, 1.0, 0.0), GeVector3d::kZAxis, 2.0, 30.0 * kDeg,
                                                    120.0 * kDeg))),
              "arc c=(1,1) r=2 start=30 sweep=90\n");
    // 跨过 0°
    EXPECT_EQ(giDumpGeometry(DmArc(nullptr, ArcData(GePoint3d::kOrigin, GeVector3d::kZAxis, 1.0, 300.0 * kDeg,
                                                    30.0 * kDeg))),
              "arc c=(0,0) r=1 start=300 sweep=90\n");
    // 法向朝 -Z 的圆弧：角度在镜像的坐标系里，翻正后逆时针从 60° 到 150°
    EXPECT_EQ(giDumpGeometry(DmArc(nullptr, ArcData(GePoint3d::kOrigin, GeVector3d(0.0, 0.0, -1.0), 1.0, 30.0 * kDeg,
                                                    120.0 * kDeg))),
              "arc c=(0,0) r=1 start=60 sweep=90\n");
}

TEST(GiEntityTest, 圆与椭圆)
{
    EXPECT_EQ(giDumpGeometry(DmCircle(nullptr, CircleData(GePoint3d(2.0, 3.0, 0.0), 5.0))), "circle c=(2,3) r=5\n");
    // 整椭圆：参数 0 到 360°
    EXPECT_EQ(giDumpGeometry(DmEllipse(nullptr, EllipseData(GePoint3d::kOrigin, GeVector3d(2.0, 0.0, 0.0),
                                                            GeVector3d::kZAxis, 0.5, true, 0.0, 0.0))),
              "ellipse c=(0,0) major=(2,0) ratio=0.5 params=0..360\n");
    EXPECT_EQ(giDumpGeometry(DmEllipse(nullptr, EllipseData(GePoint3d::kOrigin, GeVector3d(0.0, 3.0, 0.0),
                                                            GeVector3d::kZAxis, 0.5, false, 90.0 * kDeg,
                                                            180.0 * kDeg))),
              "ellipse c=(0,0) major=(0,3) ratio=0.5 params=90..180\n");
    // 终点参数小于起点：逆时针转过 0°
    EXPECT_EQ(giDumpGeometry(DmEllipse(nullptr, EllipseData(GePoint3d::kOrigin, GeVector3d(2.0, 0.0, 0.0),
                                                            GeVector3d::kZAxis, 0.5, false, 270.0 * kDeg,
                                                            45.0 * kDeg))),
              "ellipse c=(0,0) major=(2,0) ratio=0.5 params=270..405\n");
}

TEST(GiEntityTest, SOLID按扇形剖分)
{
    EXPECT_EQ(giDumpGeometry(DmSolid(nullptr, SolidData({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(2.0, 0.0, 0.0), GePoint3d(2.0, 1.0, 0.0),
                                                          GePoint3d(0.0, 1.0, 0.0) }))),
              "triangles [(0,0) (2,0) (2,1)] [(0,0) (2,1) (0,1)]\n");
    EXPECT_EQ(giDumpGeometry(DmSolid(nullptr, SolidData({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(2.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0) }))),
              "triangles [(0,0) (2,0) (1,1)]\n");
}

TEST(GiEntityTest, 多段线带凸度与线宽)
{
    std::vector<double> noWidths(4, 0.0);
    DmPolyline open(nullptr, PolylineData({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0) },
                                          { 0.0, 0.5 }, noWidths, false));
    open.update();
    EXPECT_EQ(giDumpGeometry(open), "polyline (0,0) (1,0) (1,1) bulges 0 0.5\n");

    std::vector<double> widths{ 0.1, 0.2, 0.0, 0.0, 0.3, 0.3 };
    DmPolyline closed(nullptr, PolylineData({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(2.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0) },
                                            { 0.0, 0.0, -0.25 }, widths, true));
    closed.update();
    EXPECT_EQ(giDumpGeometry(closed), "polyline closed (0,0) (2,0) (1,1) bulges 0 0 -0.25 widths 0.1:0.2 0:0 0.3:0.3\n");

    // 顶点与凸度个数对不上的无效多段线不画
    std::vector<double> w2(2, 0.0);
    DmPolyline invalid(nullptr, PolylineData({ GePoint3d::kOrigin }, { 0.0 }, w2, false));
    EXPECT_EQ(giDumpGeometry(invalid), "");
}

TEST(GiEntityTest, 样条以NURBS给出)
{
    SplineData data(2, false, ESplineType::eControlPoints);
    data.setControlPoints({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 2.0, 0.0), GePoint3d(2.0, 0.0, 0.0) });
    data.setKnots({ 0.0, 0.0, 0.0, 1.0, 1.0, 1.0 });
    DmSpline spline(nullptr, data);
    spline.update();
    EXPECT_EQ(giDumpGeometry(spline), "nurbs degree=2 knots 0 0 0 1 1 1 ctrl (0,0) (1,2) (2,0)\n");

    // 样条自己的离散与 GI 的离散是同一份
    std::vector<GePoint3d> fromSpline;
    spline.getPoints(fromSpline);
    std::vector<GePoint3d> fromNurbs;
    spline.toNurbs().sample(fromNurbs);
    ASSERT_EQ(fromSpline.size(), fromNurbs.size());
    for (std::size_t i = 0; i < fromSpline.size(); ++i)
    {
        EXPECT_EQ(fromSpline[i].x, fromNurbs[i].x);
        EXPECT_EQ(fromSpline[i].y, fromNurbs[i].y);
    }

    // 控制点不够的样条不画
    SplineData tooFew(3, false, ESplineType::eControlPoints);
    tooFew.setControlPoints({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0) });
    EXPECT_EQ(giDumpGeometry(DmSpline(nullptr, tooFew)), "");
}

TEST(GiEntityTest, 图片给出四角与来源)
{
    DmImage image(nullptr, ImageData(0, GePoint3d(1.0, 2.0, 0.0), GeVector3d(0.5, 0.0, 0.0), GeVector3d(0.0, 0.5, 0.0),
                                     GeVector3d(4.0, 2.0, 0.0), "missing.png", 50, 50, 0));
    EXPECT_EQ(giDumpGeometry(image), "image origin=(1,2) u=(2,0) v=(0,1) size=4x2 path=missing.png pixels=yes\n");
}

// ---------------------------------------------------------------------------
// 复合实体
// ---------------------------------------------------------------------------

namespace
{

/// @brief 四条直线围成的矩形边界
DmEntityGroupPtr rectangle(double x0, double y0, double x1, double y1)
{
    auto boundary = std::make_shared<DmEntityGroup>(true);
    boundary->addEntity(new DmLine(GePoint3d(x0, y0, 0.0), GePoint3d(x1, y0, 0.0)));
    boundary->addEntity(new DmLine(GePoint3d(x1, y0, 0.0), GePoint3d(x1, y1, 0.0)));
    boundary->addEntity(new DmLine(GePoint3d(x1, y1, 0.0), GePoint3d(x0, y1, 0.0)));
    boundary->addEntity(new DmLine(GePoint3d(x0, y1, 0.0), GePoint3d(x0, y0, 0.0)));
    return boundary;
}

std::string loopText(const DmEntityGroupPtr& contour)
{
    std::vector<GePoint3d> pts;
    DmRegion::getPointsOfOneBoundary(contour, pts);
    std::string s = "[";
    for (std::size_t i = 0; i < pts.size(); ++i)
    {
        s += (i ? " (" : "(") + std::to_string(static_cast<int>(pts[i].x)) + "," +
             std::to_string(static_cast<int>(pts[i].y)) + ")";
    }
    return s + "]";
}

}  // namespace

TEST(GiEntityTest, 实心填充交出边界与孔洞的环)
{
    DmDocument doc;
    const DmEntityGroupPtr outer = rectangle(0.0, 0.0, 4.0, 4.0);
    const DmEntityGroupPtr hole = rectangle(1.0, 1.0, 2.0, 2.0);
    HatchData data(true, 1.0, 0.0, std::wstring(L"SOLID"));
    data.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(outer, { hole })));
    DmHatch hatch(nullptr, data);
    hatch.setDocument(&doc);
    hatch.update();
    // 取点与原先的 DmRegion::getTriangles 相同，剖分交给接收方
    EXPECT_EQ(giDumpGeometry(hatch), "fill evenodd " + loopText(outer) + " " + loopText(hole) + "\n");
}

TEST(GiEntityTest, 多段线边界的实心填充交出环)
{
    // 原先以多段线为边界的实心填充没有输出（Edge::getPoints 没有多段线分支，阶段 0 记下的已知问题）；
    // 边界改由 DmRegion::getLoops 取环后，多段线的顶点与凸度原样交出
    auto boundary = std::make_shared<DmEntityGroup>(true);
    std::vector<double> widths(8, 0.0);
    boundary->addEntity(new DmPolyline(nullptr,
                                       PolylineData({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(4.0, 0.0, 0.0), GePoint3d(4.0, 4.0, 0.0),
                                                      GePoint3d(0.0, 4.0, 0.0) },
                                                    { 0.0, 0.5, 0.0, 0.0 }, widths, true)));
    HatchData data(true, 1.0, 0.0, std::wstring(L"SOLID"));
    data.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(boundary, {})));
    DmHatch hatch(nullptr, data);
    hatch.update();
    EXPECT_EQ(giDumpGeometry(hatch), "fill evenodd [(0,0) (4,0) (4,4) (0,4) bulges 0 0.5 0 0]\n");
}

TEST(GiEntityTest, 实心填充的圆与圆弧边界按凸度交出)
{
    // 圆：两段凸度为 1 的半圆；直线与圆弧首尾相接的轮廓连成一个环，圆弧按凸度（逆时针 90° 为 tan(22.5°)）
    auto circle = std::make_shared<DmEntityGroup>(true);
    circle->addEntity(new DmCircle(nullptr, CircleData(GePoint3d::kOrigin, 2.0)));
    auto mixed = std::make_shared<DmEntityGroup>(true);
    mixed->addEntity(new DmLine(GePoint3d(10.0, 0.0, 0.0), GePoint3d(12.0, 0.0, 0.0)));
    mixed->addEntity(new DmArc(nullptr, ArcData(GePoint3d(10.0, 0.0, 0.0), GeVector3d::kZAxis, 2.0, 0.0, M_PI_2)));
    // 第三条边方向反着：(10,0) -> (10,2)，接的时候掉头
    mixed->addEntity(new DmLine(GePoint3d(10.0, 0.0, 0.0), GePoint3d(10.0, 2.0, 0.0)));
    std::vector<GiLoop> loops;
    DmRegion::getLoopsOfOneBoundary(circle, loops);
    DmRegion::getLoopsOfOneBoundary(mixed, loops);
    ASSERT_EQ(loops.size(), 2u);
    EXPECT_EQ(loops[0].points.size(), 2u);
    ASSERT_EQ(loops[0].bulges.size(), 2u);
    EXPECT_DOUBLE_EQ(loops[0].bulges[0], 1.0);
    EXPECT_DOUBLE_EQ(loops[0].bulges[1], 1.0);
    ASSERT_EQ(loops[1].points.size(), 3u);
    ASSERT_EQ(loops[1].bulges.size(), 3u);
    EXPECT_NEAR(loops[1].points[1].x, 12.0, 1e-12);
    EXPECT_NEAR(loops[1].points[2].y, 2.0, 1e-12);
    EXPECT_NEAR(loops[1].bulges[1], std::tan(M_PI / 8.0), 1e-12);
    EXPECT_EQ(loops[1].bulges[2], 0.0);
}

namespace
{
/// @brief 6 位有效数字（同 GiTextDump）
std::string giNum(double v)
{
    return QString::number(std::fabs(v) < 1e-12 ? 0.0 : v, 'g', 6).toStdString();
}

/// @brief 填充的图案线（Model 切出的整段）写成文本，每行一段："x,y x,y phase=p"
std::string runsText(const DmHatch& hatch)
{
    std::string s;
    for (const DmHatchPatternRun& run : hatch.getPatternRuns())
    {
        s += giNum(run.start.x) + "," + giNum(run.start.y) + " " + giNum(run.end.x) + "," + giNum(run.end.y) +
             " phase=" + giNum(run.phase) + "\n";
    }
    return s;
}
}  // namespace

TEST(GiEntityTest, 图案填充交出图案线的定义与边界)
{
    DmDocument doc;
    DmPattern pattern;
    // 水平线，行距 1，实线（只有 5 项）
    pattern.setPatternData({ { 0.0, 0.0, 0.0, 0.0, 1.0 } });
    HatchData data(false, 1.0, 0.0, &pattern);
    data.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(rectangle(0.0, 0.0, 4.0, 4.0), {})));
    DmHatch hatch(nullptr, data);
    hatch.setDocument(&doc);
    hatch.update();
    // 图案线由接收方切（同 ODA 的 setFill(OdGiHatchPattern)），颜色、线宽随填充自己的
    EXPECT_EQ(giDumpGeometry(hatch), "fillstyle pattern {base=(0,0) dir=(1,0) offset=(0,1)}\n"
                                     "fill evenodd [(0,0) (4,0) (4,4) (0,4)]\n"
                                     "fillstyle solid\n");
    // Model 切出的图案线（与图形系统同一份算法）：y = 0、4 两条正好在边上，按半开规则（在线上算在法向的正侧）
    // 只有上边那条算在里面，相邻两块填充的公共边上只画一次
    EXPECT_EQ(runsText(hatch), "0,1 4,1 phase=0\n0,2 4,2 phase=0\n0,3 4,3 phase=0\n0,4 4,4 phase=0\n");
}

TEST(GiEntityTest, 图案填充的虚线图案线带图案与起点的相位)
{
    // 图案线：水平、过 (0.3, 0)、行距 1，划线 0.5、空白 0.25。边界 [0,4]：每行从 x = 0 画到 4，
    // 起点在图案线上相对图案原点的位置是 -0.3，相位 = -0.3 对 0.75 取模 = 0.45（相位锚定在图案原点，第 4.5.1 节）
    DmDocument doc;
    DmPattern pattern;
    pattern.setPatternData({ { 0.0, 0.3, 0.0, 0.0, 1.0, 0.5, -0.25 } });
    HatchData data(false, 1.0, 0.0, &pattern);
    data.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(rectangle(0.0, 0.0, 4.0, 4.0), {})));
    DmHatch hatch(nullptr, data);
    hatch.setDocument(&doc);
    hatch.update();
    std::string text = giDumpGeometry(hatch);
    EXPECT_EQ(text.rfind("fillstyle pattern {base=(0.3,0) dir=(1,0) offset=(0,1) 0.5 -0.25}\n", 0), 0u) << text;
    EXPECT_NE(runsText(hatch).find("0,2 4,2 phase=0.45\n"), std::string::npos) << runsText(hatch);

    // 移动、缩放时图案线的定义与切好的段一起变：移动不改相位；按 2 倍缩放（基点 (0,0)）时划线与相位一起放大
    hatch.move(GeVector3d(10.0, 0.0, 0.0));
    text = giDumpGeometry(hatch);
    EXPECT_EQ(text.rfind("fillstyle pattern {base=(10.3,0) dir=(1,0) offset=(0,1) 0.5 -0.25}\n", 0), 0u) << text;
    EXPECT_NE(runsText(hatch).find("10,2 14,2 phase=0.45\n"), std::string::npos) << runsText(hatch);
    hatch.scale(GePoint3d::kOrigin, GeVector3d(2.0, 2.0, 1.0));
    text = giDumpGeometry(hatch);
    EXPECT_EQ(text.rfind("fillstyle pattern {base=(20.6,0) dir=(1,0) offset=(0,2) 1 -0.5}\n", 0), 0u) << text;
    EXPECT_NE(runsText(hatch).find("20,4 28,4 phase=0.9\n"), std::string::npos) << runsText(hatch);
    // 变换后的定义重新切出的段，与跟着变换的段一致
    std::vector<GiLoop> loops;
    hatch.getBoundary()->getLoops(loops);
    std::vector<HatchPatternRun> runs;
    ASSERT_TRUE(HatchPatternClipper::clip(loops, hatch.getPatternLines().front(), runs));
    ASSERT_EQ(runs.size(), hatch.getPatternRuns().size());
    for (std::size_t i = 0; i < runs.size(); ++i)
    {
        EXPECT_NEAR(runs[i].start.distanceTo(hatch.getPatternRuns()[i].start), 0.0, 1e-9) << i;
        EXPECT_NEAR(runs[i].end.distanceTo(hatch.getPatternRuns()[i].end), 0.0, 1e-9) << i;
        EXPECT_NEAR(runs[i].phase, hatch.getPatternRuns()[i].phase, 1e-9) << i;
    }
}

TEST(GiEntityTest, 圆环图案填充穿过孔洞的图案线分成两段各按图案原点取相位)
{
    // 外边界圆心 (0,0) 半径 4，孔洞半径 2；图案线水平、过原点、行距 1，划线 0.5、空白 0.25。
    // y = 0 的图案线被孔洞分成 [-4,-2] 与 [2,4] 两段，起点相对图案原点的位置 -4、2，对 0.75 取模都是 0.5；
    // y = 3 的只穿过外圆，从 x = -√7 起，相位 = -√7 对 0.75 取模 = 3 - √7
    DmDocument doc;
    DmPattern pattern;
    pattern.setPatternData({ { 0.0, 0.0, 0.0, 0.0, 1.0, 0.5, -0.25 } });
    HatchData data(false, 1.0, 0.0, &pattern);
    auto outer = std::make_shared<DmEntityGroup>(true);
    outer->addEntity(new DmCircle(nullptr, CircleData(GePoint3d::kOrigin, 4.0)));
    auto hole = std::make_shared<DmEntityGroup>(true);
    hole->addEntity(new DmCircle(nullptr, CircleData(GePoint3d::kOrigin, 2.0)));
    data.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(outer, { hole })));
    DmHatch hatch(nullptr, data);
    hatch.setDocument(&doc);
    hatch.update();
    // 圆环内的点在区域里，孔洞里的不在（原先区域的射线法不计整圆边界的交点，圆环里一条图案线也生成不了）
    EXPECT_TRUE(hatch.getBoundary()->isPointInside(GePoint3d(3.0, 0.0, 0.0)));
    EXPECT_TRUE(hatch.getBoundary()->isPointInside(GePoint3d(0.0, 3.0, 0.0)));
    EXPECT_FALSE(hatch.getBoundary()->isPointInside(GePoint3d::kOrigin));
    const std::string runs = runsText(hatch);
    EXPECT_NE(runs.find("-4,0 -2,0 phase=0.5\n"), std::string::npos) << runs;
    EXPECT_NE(runs.find("2,0 4,0 phase=0.5\n"), std::string::npos) << runs;
    EXPECT_NE(runs.find("-2.64575,3 2.64575,3 phase=0.354249\n"), std::string::npos) << runs;
    // 穿过孔洞的 y = -1、0、1 各两段，y = ±2、±3 各一段；y = ±4 与外圆相切，不算
    EXPECT_EQ(count(runs, "\n"), 10) << runs;
    // 边界按凸度交出：外圆、孔洞各是两段半圆
    EXPECT_NE(giDumpGeometry(hatch).find("fill evenodd [(4,0) (-4,0) bulges 1 1] [(2,0) (-2,0) bulges 1 1]\n"),
              std::string::npos)
        << giDumpGeometry(hatch);
}

TEST(GiEntityTest, 区域画边界与孔洞的轮廓)
{
    DmRegion region(nullptr, RegionData(rectangle(0.0, 0.0, 4.0, 4.0), { rectangle(1.0, 1.0, 2.0, 2.0) }));
    EXPECT_EQ(giDumpGeometry(region), "polyline (0,0) (4,0)\n"
                                      "polyline (4,0) (4,4)\n"
                                      "polyline (4,4) (0,4)\n"
                                      "polyline (0,4) (0,0)\n"
                                      "polyline (1,1) (2,1)\n"
                                      "polyline (2,1) (2,2)\n"
                                      "polyline (2,2) (1,2)\n"
                                      "polyline (1,2) (1,1)\n");
}

TEST(GiEntityTest, 实体组独立于DmEntity且逐个嵌套绘制)
{
    static_assert(!std::is_base_of_v<DmEntity, DmEntityGroup>);
    static_assert(!std::is_base_of_v<DmObject, DmEntityGroup>);
    DmDocument doc;
    DmEntityGroup group(true);
    auto* line = new DmLine(GePoint3d::kOrigin, GePoint3d(1.0, 0.0, 0.0));
    line->setPen(DmPen(DmColor::byBlock(), DM::Width00, doc.getLineTypeTable()->continuousId()));
    group.addEntity(line);
    EXPECT_EQ(giDumpGeometry(group), "draw {\n"
                                     "  color ByBlock\n"
                                     "  lineweight 0\n"
                                     "  linetype Continuous\n"
                                     "  layer -\n"
                                     "  ---\n"
                                     "  polyline (0,0) (1,0)\n"
                                     "}\n");
    EXPECT_EQ(group.size(), 1);
    EXPECT_TRUE(group.removeEntity(line));
    EXPECT_TRUE(group.isEmpty());
}

TEST(GiEntityTest, 块参照按阵列逐格引用块定义)
{
    DmDocument doc;
    auto* block = new DmBlock(&doc, DmBlockData(QStringLiteral("B"), GePoint3d(1.0, 1.0, 0.0), false));
    doc.getBlockTable()->add_direct(block);
    auto* line = new DmLine(GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 1.0, 0.0));
    line->setPen(DmPen(DmColor::byBlock(), DM::WidthByBlock, doc.getLineTypeTable()->getLineTypeByBlock()));
    line->setLayer(static_cast<DmLayer*>(nullptr));
    block->getEntityTable().add_direct(line);
    TextData attText(GePoint3d::kOrigin, 1.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft, QStringLiteral("T"),
                     doc.getTextStyleTable()->getActive(), 0.0, EUpdateMode::NoUpdate);
    block->getEntityTable().add_direct(new DmAttributeDefinition(nullptr, attText, AttributeDefinitionData(
                                                                                         QStringLiteral("TAG"),
                                                                                         QStringLiteral("提示"))));

    // 插入点 (10,0)、比例 (2,3)、旋转 90°，两列、列距 5
    DmBlockReference insert(nullptr, DmBlockReferenceData(QStringLiteral("B"), GePoint3d(10.0, 0.0, 0.0), GeVector3d(2.0, 3.0, 1.0),
                                                          90.0 * kDeg, 2, 1, GeVector3d(5.0, 0.0, 0.0), doc.getBlockTable(),
                                                          DM::NoUpdate));
    insert.setBlock(block);
    insert.setPen(DmPen(DmColor(255, 0, 0), DM::Width11, doc.getLineTypeTable()->continuousId()));
    // p → 插入点 + 旋转(缩放(p - 基点) + 阵列偏移)：线性部分 [0 2 -3 0]，平移 (13,-2)；第二格偏移 (5,0) 转 90° 为 (0,5)
    EXPECT_EQ(giDumpGeometry(insert),
              "drawShared B xf=[0 2 -3 0 13 -2] byBlock color=rgb(255,0,0) lineweight=50 linetype=Continuous\n"
              "drawShared B xf=[0 2 -3 0 13 3] byBlock color=rgb(255,0,0) lineweight=50 linetype=Continuous\n");

    // 块定义：实体各自嵌套绘制，属性定义不画（与块参照原先生成子实体时一致）
    EXPECT_EQ(giDumpGeometry(*block), "draw {\n"
                                      "  color ByBlock\n"
                                      "  lineweight ByBlock\n"
                                      "  linetype ByBlock\n"
                                      "  layer -\n"
                                      "  ---\n"
                                      "  polyline (1,1) (2,1)\n"
                                      "}\n");

    // 无效画笔的块参照：块里的 ByBlock 取外层
    insert.setPen(DmPen::invalid());
    EXPECT_NE(giDumpGeometry(insert).find("byBlock color=ByBlock lineweight=ByBlock linetype=ByBlock"),
              std::string::npos);
}

TEST(GiEntityTest, 块参照自身的线型比例不交给块的内容)
{
    // AutoCAD 里块参照的线型比例对块里的实体不起作用，显式线型、随块线型的都一样（用 AutoCAD 2026 打印核对过，
    // RENDER_PLAN.md 第 4.5.1 节）。块参照先按实体通用的规则给出自己的比例，再恢复为 1，后设置的生效
    DmDocument doc;
    auto* block = new DmBlock(&doc, DmBlockData(QStringLiteral("B"), GePoint3d::kOrigin, false));
    doc.getBlockTable()->add_direct(block);
    block->getEntityTable().add_direct(new DmLine(GePoint3d::kOrigin, GePoint3d(1.0, 0.0, 0.0)));
    DmBlockReference insert(nullptr, DmBlockReferenceData(QStringLiteral("B"), GePoint3d::kOrigin, GeVector3d(1.0, 1.0, 1.0),
                                                          0.0, 1, 1, GeVector3d::kZero, doc.getBlockTable(),
                                                          DM::NoUpdate));
    insert.setBlock(block);
    insert.setPen(DmPen(DmColor(255, 0, 0), DM::Width11, doc.getLineTypeTable()->getLineTypeContinuous()));
    insert.setLineTypeScale(3.0);
    const std::string text = giDump(insert);
    const std::string attributes = text.substr(0, text.find("---\n"));
    ASSERT_NE(attributes.rfind("linetypescale"), std::string::npos) << text;
    EXPECT_EQ(attributes.substr(attributes.rfind("linetypescale")), "linetypescale 1\n") << text;
}

TEST(GiEntityTest, 块参照的属性按各自的属性嵌套绘制)
{
    DmDocument doc;
    yicad_test::buildSample(doc);
    auto* insert = yicad_test::first<DmBlockReference>(*doc.modelSpace(), DmBlockReference::getClassTypeId());
    ASSERT_NE(insert, nullptr);
    const std::string text = giDumpGeometry(*insert);
    EXPECT_EQ(text.rfind("drawShared " + yicad_test::kBlockName.toStdString() + " ", 0), 0u) << text;
    // 属性是单行文字：一个嵌套段，里面是字形串
    EXPECT_EQ(count(text, "\ndraw {\n"), 1) << text;
}

TEST(GiEntityTest, 标注与引线的各部分以它为父实体嵌套绘制)
{
    DmDocument doc;
    yicad_test::buildSample(doc);
    for (Type type : { DmDimLinear::getClassTypeId(), DmDimAligned::getClassTypeId(), DmDimAngular::getClassTypeId(),
                                 DmDimRadial::getClassTypeId(), DmDimDiametric::getClassTypeId(), DmLeader::getClassTypeId() })
    {
        const DmEntity* e = yicad_test::first<DmEntity>(*doc.modelSpace(), type);
        ASSERT_NE(e, nullptr) << type.getName();
        const std::string text = giDumpGeometry(*e);
        // 顶层全是嵌套段：尺寸线、界线、箭头、文字容器
        EXPECT_EQ(text.rfind("draw {\n", 0), 0u) << type.getName() << "\n" << text;
        EXPECT_GE(count(text, "polyline"), 1) << type.getName() << "\n" << text;
        if (type != DmLeader::getClassTypeId())
        {
            // 箭头是块参照，块定义共享
            EXPECT_GE(count(text, "drawShared"), 1) << type.getName() << "\n" << text;
        }
    }
}

// ---------------------------------------------------------------------------
// 样本文档：每个实体都画出了东西，GI 流记录后重放一致
// ---------------------------------------------------------------------------

TEST(GiEntityTest, 样本文档的实体都有输出)
{
    DmDocument doc;
    yicad_test::buildSample(doc);
    for (const DmEntity* e : *doc.modelSpace())
    {
        const std::string text = giDumpGeometry(*e);
        EXPECT_FALSE(text.empty()) << "实体类型 " << e->getTypeId().getName();
    }
}

TEST(GiEntityTest, 样本文档的实体经GI流记录后重放与直接绘制一致)
{
    DmDocument doc;
    yicad_test::buildSample(doc);
    for (const DmEntity* e : *doc.modelSpace())
    {
        const GiStream stream = GiStreamRecorder::record(*e);
        EXPECT_EQ(giDump(GiStreamDrawable(stream)), giDump(*e)) << "实体类型 " << e->getTypeId().getName();
    }
}

TEST(GiEntityTest, 复合实体explode输出独占所有权且无文档ID)
{
    DmDocument doc;

    // 1. DmPolyline（含直线与圆弧段）
    std::vector<double> polyWidths(4, 0.0);
    DmPolyline poly(nullptr, PolylineData({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), GePoint3d(20.0, 0.0, 0.0) },
                                          { 0.0, 1.0 }, polyWidths, false));
    poly.setDocument(&doc);
    poly.update();
    std::vector<std::unique_ptr<DmEntity>> polyParts;
    poly.explode(polyParts);
    ASSERT_EQ(polyParts.size(), 2u);
    EXPECT_EQ(polyParts[0]->getTypeId(), DmLine::getClassTypeId());
    EXPECT_EQ(polyParts[1]->getTypeId(), DmArc::getClassTypeId());
    for (const auto& p : polyParts)
    {
        EXPECT_TRUE(p->getId().isNull());
    }

    // 2. DmBlockReference
    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("ExplodeBlk"), GePoint3d::kOrigin, false));
    auto* line = new DmLine(GePoint3d::kOrigin, GePoint3d(5.0, 0.0, 0.0));
    line->setDocument(&doc);
    blk->getEntityTable().add_direct(line);
    ASSERT_TRUE(doc.getBlockTable()->add_direct(blk));
    DmBlockReference ref(nullptr, DmBlockReferenceData(QStringLiteral("ExplodeBlk"), GePoint3d(10.0, 0.0, 0.0),
                                                       GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d::kZero,
                                                       doc.getBlockTable(), DM::Update));
    ref.setDocument(&doc);
    ref.setBlock(blk);
    ref.update();
    std::vector<std::unique_ptr<DmEntity>> refParts;
    ref.explode(refParts);
    ASSERT_EQ(refParts.size(), 1u);
    EXPECT_EQ(refParts[0]->getTypeId(), DmLine::getClassTypeId());
    EXPECT_TRUE(refParts[0]->getId().isNull());

    // 3. 实心填充 explode 为 3 顶点 DmSolid
    auto solidOuter = rectangle(0.0, 0.0, 4.0, 4.0);
    HatchData solidData(true, 1.0, 0.0, std::wstring(L"SOLID"));
    solidData.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(solidOuter, {})));
    DmHatch solidHatch(nullptr, solidData);
    solidHatch.setDocument(&doc);
    solidHatch.update();
    std::vector<std::unique_ptr<DmEntity>> solidParts;
    solidHatch.explode(solidParts);
    ASSERT_FALSE(solidParts.empty());
    for (const auto& p : solidParts)
    {
        ASSERT_EQ(p->getTypeId(), DmSolid::getClassTypeId());
        EXPECT_EQ(static_cast<const DmSolid*>(p.get())->getData().getCornerSize(), 3);
        EXPECT_TRUE(p->getId().isNull());
    }

    // 4. 图案填充 explode 为划线/点副本
    DmPattern pat;
    pat.setPatternData({ { 0.0, 0.0, 0.0, 0.0, 1.0, 0.5, -0.25 } });
    HatchData patData(false, 1.0, 0.0, &pat);
    patData.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(rectangle(0.0, 0.0, 4.0, 4.0), {})));
    DmHatch patHatch(nullptr, patData);
    patHatch.setDocument(&doc);
    patHatch.update();
    std::vector<std::unique_ptr<DmEntity>> patParts;
    patHatch.explode(patParts);
    ASSERT_FALSE(patParts.empty());
    for (const auto& p : patParts)
    {
        EXPECT_TRUE(p->getId().isNull());
    }
}
