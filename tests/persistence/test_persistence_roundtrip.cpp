/// @file test_persistence_roundtrip.cpp
/// @brief 实体序列化往返测试
///
/// 方案 3.2 把往返测试列为投入产出比最高的一类：写盘再读回、逐字段比对，
/// 一次性锁住整个数据模型的序列化语义。任何一次给实体加字段、调整写入顺序、
/// 或改动 revision 协商逻辑而忘了对称修改的改动，都会在这里立刻暴露。
///
/// 走的是 OutputStream / InputStream 这一对二进制流接口，也就是实体的
/// saveStream / restoreStream 真正使用的那一层，不落盘，因而测试可并行、
/// 无需清理临时文件。
///
/// 阶段 5 迁移 Qt 6 时，DXF 代码页相关的编码回归也要靠这一类测试兜底。

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <sstream>
#include <string>
#include <type_traits>

#include "ArcData.h"
#include "CircleData.h"
#include "DmArc.h"
#include "DmCurve.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmRay.h"
#include "DmSolid.h"
#include "DmSpline.h"
#include "DmXline.h"
#include "DmAttribute.h"
#include "DmAttributeDefinition.h"
#include "DmCircle.h"
#include "DmColor.h"
#include "DmDictionary.h"
#include "DmDimAligned.h"
#include "DmDimAngular.h"
#include "DmDimDiametric.h"
#include "DmDimLinear.h"
#include "DmDimRadial.h"
#include "DmDimension.h"
#include "DmDimensionStyle.h"
#include "DmBlock.h"
#include "DmEllipse.h"
#include "DmImage.h"
#include "DmLayer.h"
#include "DmLayout.h"
#include "DmLine.h"
#include "DmLineType.h"
#include "DmObject.h"
#include "DmPen.h"
#include "DmPoint.h"
#include "DmRay.h"
#include "DmSymbolTableRecord.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "DmVector.h"
#include "DmXline.h"
#include "EllipseData.h"
#include "ImageData.h"
#include "LineData.h"
#include "Persistence.h"
#include "PointData.h"
#include "RayData.h"
#include "Stream.h"
#include "XLineData.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;

/// @brief 序列化再反序列化：把 source 写进内存流，读回到 target
/// @param [in] source 待写出的对象
/// @param [out] target 读回的目标对象（须已构造且类型一致）
void roundTrip(const Persistence& source, Persistence& target)
{
    std::stringstream buffer(std::ios::in | std::ios::out | std::ios::binary);

    {
        OutputStream out(buffer);
        source.saveStream(out);
    }

    ASSERT_GT(buffer.tellp(), std::streampos(0)) << "序列化没有产生任何字节";

    buffer.seekg(0, std::ios::beg);
    InputStream in(buffer);
    target.restoreStream(in);
}

void expectVectorEq(const DmVector& got, const DmVector& expected, double tol = 1e-9)
{
    EXPECT_NEAR(got.x, expected.x, tol);
    EXPECT_NEAR(got.y, expected.y, tol);
    EXPECT_NEAR(got.z, expected.z, tol);
}

/// @brief 按类型修订号读回（Meta*Container 读 .ycd 走的就是这条），并检查写出的字节正好读完
///
/// 同一个文件里同类实体首尾相接，一个实体少读或多读，后面的实体就全部错位。
template <typename T>
void roundTripWithRevs(const T& source, T& target)
{
    std::stringstream buffer(std::ios::in | std::ios::out | std::ios::binary);
    {
        OutputStream out(buffer);
        source.saveStream(out);
    }
    buffer.seekg(0, std::ios::beg);

    std::vector<PAIR> revs;
    T::getRevId(revs);
    InputStream in(buffer);
    target.restoreStream(in, revs);
    EXPECT_TRUE(in.end()) << "写出的字节没有读完";
}
}  // namespace

// ---------------------------------------------------------------------------
// 直线
// ---------------------------------------------------------------------------

TEST(PersistenceRoundTrip, 直线往返保持端点)
{
    DmLine original(DmVector(1.5, -2.25), DmVector(30.75, 41.125));
    original.calculateBorders();

    DmLine restored;
    ASSERT_NO_FATAL_FAILURE(roundTrip(original, restored));

    expectVectorEq(restored.getStartpoint(), original.getStartpoint());
    expectVectorEq(restored.getEndpoint(), original.getEndpoint());
}

TEST(PersistenceRoundTrip, 直线往返保持包围盒)
{
    DmLine original(DmVector(-10.0, 7.0), DmVector(3.0, -4.0));
    original.calculateBorders();

    DmLine restored;
    ASSERT_NO_FATAL_FAILURE(roundTrip(original, restored));

    expectVectorEq(restored.getMin(), original.getMin(), 1e-6);
    expectVectorEq(restored.getMax(), original.getMax(), 1e-6);
}

// ---------------------------------------------------------------------------
// 圆
// ---------------------------------------------------------------------------

TEST(PersistenceRoundTrip, 圆往返保持圆心与半径)
{
    CircleData data(DmVector(12.0, -34.5), 6.125);
    DmCircle original(nullptr, data);
    original.calculateBorders();

    DmCircle restored;
    ASSERT_NO_FATAL_FAILURE(roundTrip(original, restored));

    expectVectorEq(restored.getCenter(), original.getCenter());
    EXPECT_NEAR(restored.getRadius(), original.getRadius(), 1e-9);
}

// ---------------------------------------------------------------------------
// 圆弧
// ---------------------------------------------------------------------------

TEST(PersistenceRoundTrip, 圆弧往返保持全部几何字段)
{
    ArcData data(DmVector(3.0, 4.0), DmVector(0.0, 0.0, 1.0), 7.5, 0.25, 2.75);
    DmArc original(nullptr, data);
    original.calculateBorders();

    DmArc restored;
    ASSERT_NO_FATAL_FAILURE(roundTrip(original, restored));

    expectVectorEq(restored.getCenter(), original.getCenter());
    EXPECT_NEAR(restored.getRadius(), original.getRadius(), 1e-9);
    EXPECT_NEAR(restored.getStartAngle(), original.getStartAngle(), 1e-9);
    EXPECT_NEAR(restored.getEndAngle(), original.getEndAngle(), 1e-9);
    expectVectorEq(restored.getNormal(), original.getNormal());
    EXPECT_EQ(restored.isClockwise(), original.isClockwise());
}

TEST(PersistenceRoundTrip, 顺时针圆弧往返保持方向)
{
    ArcData data(DmVector(0.0, 0.0), DmVector(0.0, 0.0, 1.0), 5.0, 0.0, kPi / 2.0);
    DmArc original(nullptr, data);
    original.setClockwise(true);
    original.calculateBorders();
    ASSERT_TRUE(original.isClockwise());

    DmArc restored;
    ASSERT_NO_FATAL_FAILURE(roundTrip(original, restored));

    EXPECT_EQ(restored.isClockwise(), true);
    // 方向由法向量承载，读回后几何上必须是同一段弧
    expectVectorEq(restored.getStartpoint(), original.getStartpoint(), 1e-6);
    expectVectorEq(restored.getEndpoint(), original.getEndpoint(), 1e-6);
    expectVectorEq(restored.getMiddlePoint(), original.getMiddlePoint(), 1e-6);
}

TEST(PersistenceRoundTrip, 圆弧往返保持中点即保持了弧段而非补弧)
{
    // 只比对起止点不足以发现「弧和它的补弧」被写反：两者起止点相同。
    ArcData data(DmVector(0.0, 0.0), DmVector(0.0, 0.0, 1.0), 10.0, 0.0, kPi / 2.0);
    DmArc original(nullptr, data);
    original.calculateBorders();

    DmArc restored;
    ASSERT_NO_FATAL_FAILURE(roundTrip(original, restored));

    expectVectorEq(restored.getMiddlePoint(), original.getMiddlePoint(), 1e-6);
    EXPECT_NEAR(restored.getAngleLength(), original.getAngleLength(), 1e-9);
}

// ---------------------------------------------------------------------------
// 椭圆
// ---------------------------------------------------------------------------

TEST(PersistenceRoundTrip, 椭圆往返保持长轴与比率)
{
    EllipseData data(DmVector(1.0, 2.0),    // 圆心
                     DmVector(8.0, 0.0),    // 长轴向量
                     DmVector(0.0, 0.0, 1.0),
                     0.5,                   // 短长轴比
                     true,                  // 闭合
                     0.0, 2.0 * kPi);
    DmEllipse original(nullptr, data);
    original.calculateBorders();

    DmEllipse restored;
    ASSERT_NO_FATAL_FAILURE(roundTrip(original, restored));

    expectVectorEq(restored.getCenter(), original.getCenter());
    EXPECT_NEAR(restored.getRatio(), original.getRatio(), 1e-9);
    expectVectorEq(restored.getMajorP(), original.getMajorP(), 1e-9);
}

// ---------------------------------------------------------------------------
// 按类型修订号读回
// ---------------------------------------------------------------------------

// 点、射线、构造线原先在当前格式下不读实体头（id、图层、画笔），构造线的基点也写不进去
// （doc/LAYER_RESTRUCTURE_PLAN.md 4.5 节的 R3、R9）。直线一并列出作对照。

TEST(PersistenceRoundTrip, 直线按修订号读回读完全部字节)
{
    DmLine original(DmVector(1.5, -2.25), DmVector(30.75, 41.125));
    DmLine restored;
    ASSERT_NO_FATAL_FAILURE(roundTripWithRevs(original, restored));
    expectVectorEq(restored.getStartpoint(), original.getStartpoint());
    expectVectorEq(restored.getEndpoint(), original.getEndpoint());
}

TEST(PersistenceRoundTrip, 实体线型比例往返不变)
{
    DmLine original(DmVector(1.5, -2.25), DmVector(30.75, 41.125));
    original.setLineTypeScale(0.375);
    DmLine restored;
    ASSERT_NO_FATAL_FAILURE(roundTripWithRevs(original, restored));
    EXPECT_DOUBLE_EQ(restored.getLineTypeScale(), 0.375);
}

TEST(PersistenceRoundTrip, 点按修订号读回保持位置)
{
    DmPoint original(nullptr, PointData(DmVector(-7.0, 9.0)));
    DmPoint restored;
    ASSERT_NO_FATAL_FAILURE(roundTripWithRevs(original, restored));
    expectVectorEq(restored.getPos(), DmVector(-7.0, 9.0));
}

TEST(PersistenceRoundTrip, 射线按修订号读回保持基点与方向)
{
    DmRay original(nullptr, RayData(DmVector(0.0, 100.0), DmVector(0.6, 0.8)));
    DmRay restored;
    ASSERT_NO_FATAL_FAILURE(roundTripWithRevs(original, restored));
    expectVectorEq(restored.getBasePoint(), DmVector(0.0, 100.0));
    expectVectorEq(restored.getDirecion(), DmVector(0.6, 0.8));
}

TEST(PersistenceRoundTrip, 构造线按修订号读回保持基点与方向)
{
    DmXline original(nullptr, XLineData(DmVector(3.0, -100.0), DmVector(0.0, 1.0)));
    DmXline restored;
    ASSERT_NO_FATAL_FAILURE(roundTripWithRevs(original, restored));
    expectVectorEq(restored.getBasePoint(), DmVector(3.0, -100.0));
    expectVectorEq(restored.getDirecion(), DmVector(0.0, 1.0));
}

TEST(PersistenceRoundTrip, 同类实体首尾相接时逐个读回不错位)
{
    // 与 MetaPointsContainer::restoreStream 相同：一个流里连续读，直到流结束
    DmPoint a(nullptr, PointData(DmVector(1.0, 2.0)));
    DmPoint b(nullptr, PointData(DmVector(3.0, 4.0)));
    std::stringstream buffer(std::ios::in | std::ios::out | std::ios::binary);
    {
        OutputStream out(buffer);
        a.saveStream(out);
        b.saveStream(out);
    }
    buffer.seekg(0, std::ios::beg);

    std::vector<PAIR> revs;
    DmPoint::getRevId(revs);
    InputStream in(buffer);
    std::vector<DmVector> positions;
    while (!in.end() && positions.size() < 10)
    {
        DmPoint p;
        p.restoreStream(in, revs);
        positions.push_back(p.getPos());
    }
    ASSERT_EQ(positions.size(), 2u);
    expectVectorEq(positions[0], DmVector(1.0, 2.0));
    expectVectorEq(positions[1], DmVector(3.0, 4.0));
}

// ---------------------------------------------------------------------------
// 数值与压缩级别的边界
// ---------------------------------------------------------------------------

TEST(PersistenceRoundTrip, 同一对象多次写出字节完全相同)
{
    // 序列化必须是确定性的，否则「改动前后文件是否相同」这种最直接的
    // 回归判据就失效了。
    ArcData data(DmVector(3.0, 4.0), DmVector(0.0, 0.0, 1.0), 7.5, 0.25, 2.75);
    DmArc arc(nullptr, data);
    arc.calculateBorders();

    std::string first;
    std::string second;
    for (std::string* slot : {&first, &second})
    {
        std::stringstream buffer(std::ios::in | std::ios::out | std::ios::binary);
        OutputStream out(buffer);
        arc.saveStream(out);
        *slot = buffer.str();
    }

    EXPECT_FALSE(first.empty());
    EXPECT_EQ(first, second);
}

TEST(PersistenceRoundTrip, 极端坐标不丢精度)
{
    // 大图纸上的坐标可以很大，同时半径可以很小；double 的有效位必须全部保住
    const double bigX = 1234567.891011;
    const double smallR = 1e-4;

    CircleData data(DmVector(bigX, -bigX), smallR);
    DmCircle original(nullptr, data);
    original.calculateBorders();

    DmCircle restored;
    ASSERT_NO_FATAL_FAILURE(roundTrip(original, restored));

    // 二进制写出的是 double，往返应当是逐位相同而不只是「接近」
    EXPECT_DOUBLE_EQ(restored.getCenter().x, bigX);
    EXPECT_DOUBLE_EQ(restored.getCenter().y, -bigX);
    EXPECT_DOUBLE_EQ(restored.getRadius(), smallR);
}

TEST(PersistenceRoundTrip, 零半径与零长度不崩溃)
{
    CircleData data(DmVector(0.0, 0.0), 0.0);
    DmCircle original(nullptr, data);
    original.calculateBorders();

    DmCircle restored;
    EXPECT_NO_FATAL_FAILURE(roundTrip(original, restored));
    EXPECT_NEAR(restored.getRadius(), 0.0, 1e-12);
}

TEST(PersistenceRoundTrip, 连续两次往返结果稳定)
{
    // 第二次往返的输出必须与第一次完全一致，否则说明序列化不是幂等的
    ArcData data(DmVector(2.5, -6.25), DmVector(0.0, 0.0, 1.0), 3.75, 0.5, 4.0);
    DmArc original(nullptr, data);
    original.calculateBorders();

    DmArc first;
    ASSERT_NO_FATAL_FAILURE(roundTrip(original, first));

    DmArc second;
    ASSERT_NO_FATAL_FAILURE(roundTrip(first, second));

    expectVectorEq(second.getCenter(), first.getCenter(), 0.0);
    EXPECT_DOUBLE_EQ(second.getRadius(), first.getRadius());
    EXPECT_DOUBLE_EQ(second.getStartAngle(), first.getStartAngle());
    EXPECT_DOUBLE_EQ(second.getEndAngle(), first.getEndAngle());
}

// ---------------------------------------------------------------------------
// S0：TYPESYSTEM 继承层次与原子实体/图像修订号读回回归测试
// ---------------------------------------------------------------------------

namespace
{
/// @brief 校验类型 T 的直接父类与 revId 链顺序是否包含 parentName
template <typename T, typename Base>
void expectDirectTypeParent(const char* parentName, const char* selfName)
{
    SCOPED_TRACE(selfName);
    EXPECT_EQ(T::getClassTypeId().getParent(), Base::getClassTypeId());
    EXPECT_TRUE(T::getClassTypeId().isDerivedFrom(Base::getClassTypeId()));
    EXPECT_TRUE(T::getClassTypeId().isDerivedFrom(DmEntity::getClassTypeId()));

    T obj;
    EXPECT_TRUE(obj.isDerivedFrom(Base::getClassTypeId()));
    EXPECT_NE(yicad_dynamic_cast<Base>(&obj), nullptr);

    std::vector<PAIR> revs;
    T::getRevId(revs);
    int parentIdx = -1;
    int selfIdx = -1;
    for (int i = 0; i < static_cast<int>(revs.size()); ++i)
    {
        if (revs[i].first == parentName)
        {
            parentIdx = i;
        }
        if (revs[i].first == selfName)
        {
            selfIdx = i;
        }
    }
    EXPECT_GE(parentIdx, 0);
    EXPECT_GT(selfIdx, parentIdx);
}
}  // namespace

TEST(TypeSystemHierarchy, 标注与块属性正确登记直接父类)
{
    expectDirectTypeParent<DmDimLinear, DmDimension>("DmDimension", "DmDimLinear");
    expectDirectTypeParent<DmDimAligned, DmDimension>("DmDimension", "DmDimAligned");
    expectDirectTypeParent<DmDimAngular, DmDimension>("DmDimension", "DmDimAngular");
    expectDirectTypeParent<DmDimRadial, DmDimension>("DmDimension", "DmDimRadial");
    expectDirectTypeParent<DmDimDiametric, DmDimension>("DmDimension", "DmDimDiametric");

    expectDirectTypeParent<DmAttribute, DmText>("DmText", "DmAttribute");
    expectDirectTypeParent<DmAttributeDefinition, DmText>("DmText", "DmAttributeDefinition");

    expectDirectTypeParent<DmLine, DmCurve>("DmCurve", "DmLine");
    expectDirectTypeParent<DmArc, DmCurve>("DmCurve", "DmArc");
    expectDirectTypeParent<DmCircle, DmCurve>("DmCurve", "DmCircle");
    expectDirectTypeParent<DmEllipse, DmCurve>("DmCurve", "DmEllipse");
    expectDirectTypeParent<DmRay, DmCurve>("DmCurve", "DmRay");
    expectDirectTypeParent<DmXline, DmCurve>("DmCurve", "DmXline");
    expectDirectTypeParent<DmPolyline, DmCurve>("DmCurve", "DmPolyline");
    expectDirectTypeParent<DmSpline, DmCurve>("DmCurve", "DmSpline");

    expectDirectTypeParent<DmPoint, DmEntity>("DmEntity", "DmPoint");
    expectDirectTypeParent<DmSolid, DmEntity>("DmEntity", "DmSolid");
    expectDirectTypeParent<DmImage, DmEntity>("DmEntity", "DmImage");
}

TEST(PersistenceRoundTrip, 曲线基类按修订号读回不跳过流数据)
{
    DmLine original(DmVector(0.0, 0.0), DmVector(10.0, 0.0));
    original.setLineTypeScale(0.25);

    std::stringstream buffer(std::ios::in | std::ios::out | std::ios::binary);
    {
        OutputStream out(buffer);
        original.DmCurve::saveStream(out);
    }
    buffer.seekg(0, std::ios::beg);

    std::vector<PAIR> revs;
    DmCurve::getRevId(revs);
    InputStream in(buffer);
    DmLine restored;
    restored.DmCurve::restoreStream(in, revs);

    EXPECT_TRUE(in.end()) << "DmCurve::restoreStream(reader, revs) 未读完基类流字节";
    EXPECT_DOUBLE_EQ(restored.getLineTypeScale(), 0.25);
}

TEST(PersistenceRoundTrip, 图像按修订号读回不重复读取基类流)
{
    ImageData data;
    data.setInsertionPoint(DmVector(1.5, -2.5));
    data.setUVector(DmVector(2.0, 0.5));
    data.setVVector(DmVector(-0.5, 2.0));
    data.setSize(DmVector(64.0, 32.0));
    data.setPath("");
    data.setBrightness(65);
    data.setContrast(40);
    data.setFade(15);
    data.setScale(DmVector(1.25, 0.75));
    DmImage original(nullptr, data);

    std::stringstream buffer(std::ios::in | std::ios::out | std::ios::binary);
    {
        OutputStream out(buffer);
        original.saveStream(out);
    }
    buffer.seekg(0, std::ios::beg);

    std::vector<PAIR> revs;
    DmImage::getRevId(revs);
    InputStream in(buffer);
    DmImage restored(nullptr, ImageData());
    restored.restoreStream(in, revs);

    EXPECT_TRUE(in.end()) << "DmImage::restoreStream(reader, revs) 流未读完或发生错位";
    expectVectorEq(restored.getInsertionPoint(), DmVector(1.5, -2.5));
    expectVectorEq(restored.getUVector(), DmVector(2.0, 0.5));
    expectVectorEq(restored.getVVector(), DmVector(-0.5, 2.0));
    expectVectorEq(restored.getData().getSize(), DmVector(64.0, 32.0));
    EXPECT_EQ(restored.getBrightness(), 65);
    EXPECT_EQ(restored.getContrast(), 40);
    EXPECT_EQ(restored.getFade(), 15);
    expectVectorEq(restored.getData().getScale(), DmVector(1.25, 0.75));
}

// ---------------------------------------------------------------------------
// S1：纯值化 DmColor / DmPen 与移除对象标志位基类回归测试
// ---------------------------------------------------------------------------

TEST(ValueTypes, 颜色与画笔为非多态可平凡拷贝值类型)
{
    static_assert(!std::is_polymorphic_v<DmColor>);
    static_assert(std::is_trivially_copyable_v<DmColor>);
    static_assert(sizeof(DmColor) <= 8);

    static_assert(!std::is_polymorphic_v<DmPen>);
    static_assert(std::is_trivially_copyable_v<DmPen>);

    constexpr DmColor cByLayer = DmColor::byLayer();
    constexpr DmColor cByBlock = DmColor::byBlock();
    constexpr DmColor cRgb = DmColor::fromRgb(12, 34, 56, 78);
    constexpr DmColor cIndexRed = DM::indexColors[1];

    EXPECT_TRUE(cByLayer.isByLayer());
    EXPECT_FALSE(cByLayer.isByBlock());
    EXPECT_FALSE(cByLayer.isRgb());

    EXPECT_TRUE(cByBlock.isByBlock());
    EXPECT_FALSE(cByBlock.isByLayer());
    EXPECT_FALSE(cByBlock.isRgb());

    EXPECT_TRUE(cRgb.isRgb());
    EXPECT_EQ(cRgb.red(), 12);
    EXPECT_EQ(cRgb.green(), 34);
    EXPECT_EQ(cRgb.blue(), 56);
    EXPECT_EQ(cRgb.alpha(), 78);

    EXPECT_EQ(cIndexRed, DmColor(255, 0, 0));

    EXPECT_NE(cByLayer, cByBlock);
    EXPECT_NE(cByLayer, DmColor(0, 0, 0));
    EXPECT_NE(cRgb, DmColor::fromRgb(12, 34, 56, 255));

    // setter 应重置颜色方式为 Rgb
    DmColor mutableColor = DmColor::byLayer();
    mutableColor.setRed(200);
    EXPECT_TRUE(mutableColor.isRgb());
    EXPECT_EQ(mutableColor.red(), 200);

    // CAD 索引与整数色往返
    EXPECT_TRUE(DmColor::fromCAD(0, 0, 0, 0).isByBlock());
    EXPECT_TRUE(DmColor::fromCAD(256, 0, 0, 0).isByLayer());
    EXPECT_EQ(DmColor::fromCAD(1, 255, 10, 20), DmColor(255, 10, 20));
    int idx = -99, r = 0, g = 0, b = 0;
    DmColor::toCAD(cByLayer, idx, r, g, b);
    EXPECT_EQ(idx, 256);
    DmColor::toCAD(cByBlock, idx, r, g, b);
    EXPECT_EQ(idx, 0);

    // std::hash<DmColor>
    std::hash<DmColor> hasher;
    EXPECT_EQ(hasher(DmColor::byLayer()), hasher(DmColor::byLayer()));
    EXPECT_NE(hasher(DmColor::byLayer()), hasher(DmColor::byBlock()));
    EXPECT_NE(hasher(DmColor::byLayer()), hasher(DmColor(0, 0, 0)));
}

TEST(ValueTypes, 画笔相等与哈希区分有效性)
{
    const DmPen validDefault;
    const DmPen invalidPen = DmPen::invalid();

    EXPECT_TRUE(validDefault.isValid());
    EXPECT_FALSE(invalidPen.isValid());
    EXPECT_NE(validDefault, invalidPen);
    EXPECT_EQ(invalidPen, DmPen::invalid());
    EXPECT_EQ(validDefault, DmPen());

    std::hash<DmPen> hasher;
    EXPECT_EQ(hasher(invalidPen), hasher(DmPen::invalid()));
    EXPECT_NE(hasher(validDefault), hasher(invalidPen));
}

TEST(TypeSystemHierarchy, 对象基类直接继承Persistence)
{
    EXPECT_EQ(DmObject::getClassTypeId().getParent(), Persistence::getClassTypeId());
}

TEST(TypeSystemHierarchy, 符号表记录与字典布局正确登记直接父类)
{
    EXPECT_EQ(DmSymbolTableRecord::getClassTypeId().getParent(), DmObject::getClassTypeId());
    EXPECT_TRUE(DmSymbolTableRecord::getClassTypeId().isDerivedFrom(DmObject::getClassTypeId()));

    EXPECT_EQ(DmLayer::getClassTypeId().getParent(), DmSymbolTableRecord::getClassTypeId());
    EXPECT_EQ(DmLineType::getClassTypeId().getParent(), DmSymbolTableRecord::getClassTypeId());
    EXPECT_EQ(DmTextStyle::getClassTypeId().getParent(), DmSymbolTableRecord::getClassTypeId());
    EXPECT_EQ(DmDimensionStyle::getClassTypeId().getParent(), DmSymbolTableRecord::getClassTypeId());
    EXPECT_EQ(DmBlock::getClassTypeId().getParent(), DmSymbolTableRecord::getClassTypeId());

    EXPECT_TRUE(DmLayer::getClassTypeId().isDerivedFrom(DmObject::getClassTypeId()));
    EXPECT_TRUE(DmLineType::getClassTypeId().isDerivedFrom(DmObject::getClassTypeId()));
    EXPECT_TRUE(DmTextStyle::getClassTypeId().isDerivedFrom(DmObject::getClassTypeId()));
    EXPECT_TRUE(DmDimensionStyle::getClassTypeId().isDerivedFrom(DmObject::getClassTypeId()));
    EXPECT_TRUE(DmBlock::getClassTypeId().isDerivedFrom(DmObject::getClassTypeId()));

    EXPECT_EQ(DmDictionary::getClassTypeId().getParent(), DmObject::getClassTypeId());
    EXPECT_TRUE(DmDictionary::getClassTypeId().isDerivedFrom(DmObject::getClassTypeId()));

    EXPECT_EQ(DmLayout::getClassTypeId().getParent(), DmObject::getClassTypeId());
    EXPECT_TRUE(DmLayout::getClassTypeId().isDerivedFrom(DmObject::getClassTypeId()));
}

TEST(PersistenceRoundTrip, 隐藏实体往返保持自身可见性)
{
    DmLine original(DmVector(0.0, 0.0), DmVector(5.0, 5.0));
    original.setVisible(false);
    ASSERT_FALSE(original.isVisibleSelf());

    DmLine restored;
    ASSERT_NO_FATAL_FAILURE(roundTripWithRevs(original, restored));
    EXPECT_FALSE(restored.isVisibleSelf());
    EXPECT_FALSE(restored.isVisible());
}
