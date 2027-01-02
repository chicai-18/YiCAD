/// @file test_persistence_roundtrip.cpp
/// @brief IDmFiler / OcdBinaryFiler / DmReferenceFiler 序列化往返与引用收集单元测试（S10）

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#include "ArcData.h"
#include "AttributeData.h"
#include "AttributeDefinitionData.h"
#include "CircleData.h"
#include "DmArc.h"
#include "DmAttribute.h"
#include "DmAttributeDefinition.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmCircle.h"
#include "DmColor.h"
#include "DmCustomEntityRegistry.h"
#include "DmDictionary.h"
#include "DmDimAligned.h"
#include "DmDimAngular.h"
#include "DmDimDiametric.h"
#include "DmDimLinear.h"
#include "DmDimRadial.h"
#include "DmDimension.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmEllipse.h"
#include "DmEntityGroup.h"
#include "DmHatch.h"
#include "DmImage.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLayout.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmMText.h"
#include "DmObject.h"
#include "DmPen.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmProxyEntity.h"
#include "DmRay.h"
#include "DmReferenceFiler.h"
#include "DmRegion.h"
#include "DmSolid.h"
#include "DmSpline.h"
#include "DmSymbolTableRecord.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DmVector.h"
#include "DmXline.h"
#include "EllipseData.h"
#include "EntityTable.h"
#include "HatchData.h"
#include "IDmFiler.h"
#include "ImageData.h"
#include "LineData.h"
#include "MTextData.h"
#include "OcdBinaryFiler.h"
#include "PointData.h"
#include "PolylineData.h"
#include "RayData.h"
#include "RegionData.h"
#include "SolidData.h"
#include "SplineData.h"
#include "TextData.h"
#include "XLineData.h"
#include "support/SamplePipeEntity.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;

void expectVectorNear(const GePoint3d& got, const GePoint3d& expected, double tol = 1e-9)
{
    EXPECT_NEAR(got.x, expected.x, tol);
    EXPECT_NEAR(got.y, expected.y, tol);
    EXPECT_NEAR(got.z, expected.z, tol);
}

void expectVectorNear(const std::optional<GePoint3d>& got, const GePoint3d& expected, double tol = 1e-9)
{
    ASSERT_TRUE(got.has_value());
    expectVectorNear(*got, expected, tol);
}

void expectVectorNear(const std::optional<GePoint3d>& got, const std::optional<GePoint3d>& expected, double tol = 1e-9)
{
    ASSERT_TRUE(got.has_value());
    ASSERT_TRUE(expected.has_value());
    expectVectorNear(*got, *expected, tol);
}

void expectVectorNear(const GeVector3d& got, const GeVector3d& expected, double tol = 1e-9)
{
    EXPECT_NEAR(got.x, expected.x, tol);
    EXPECT_NEAR(got.y, expected.y, tol);
    EXPECT_NEAR(got.z, expected.z, tol);
}

void expectVec3Near(const GeVector3d& got, const GeVector3d& expected, double tol = 1e-9)
{
    EXPECT_NEAR(got.x, expected.x, tol);
    EXPECT_NEAR(got.y, expected.y, tol);
    EXPECT_NEAR(got.z, expected.z, tol);
}

/// @brief 通过 OcdBinaryFiler 做单对象往返并校验字节精确耗尽
std::vector<std::byte> roundTrip(const DmObject& source, DmObject& target, DmDocument* doc = nullptr)
{
    OcdBinaryFiler writer(doc);
    source.filerOut(writer);
    std::vector<std::byte> bytes = writer.takeBytes();
    EXPECT_GT(bytes.size(), 0u);

    OcdBinaryFiler reader(bytes, doc, 0, OcdBinaryFiler::kFormatVersion, false);
    target.filerIn(reader);
    EXPECT_TRUE(reader.atEnd()) << "OcdBinaryFiler 未读完所有字节或发生错位";
    return bytes;
}

/// @brief 序列化并反序列化后的二进制流应保持完全幂等
template <typename T>
void expectIdempotent(const T& source, DmDocument* doc = nullptr)
{
    T once;
    if (doc)
    {
        if (auto* ent = dynamic_cast<DmEntity*>(&once))
        {
            ent->setDocument(doc);
        }
    }
    const std::vector<std::byte> firstBytes = roundTrip(source, once, doc);

    OcdBinaryFiler writer2(doc);
    once.filerOut(writer2);
    const std::vector<std::byte> secondBytes = writer2.takeBytes();
    EXPECT_EQ(firstBytes, secondBytes) << "单对象序列化未满足幂等性";
}
}  // namespace

// ---------------------------------------------------------------------------
// 类型体系契约
// ---------------------------------------------------------------------------

TEST(PersistenceTypeSystem, 对象基类直接继承MetaType且DmRegion已注册)
{
    EXPECT_TRUE((std::is_base_of_v<MetaType, DmObject>));
    EXPECT_TRUE((std::is_base_of_v<DmObject, DmSymbolTableRecord>));
    EXPECT_TRUE((std::is_base_of_v<DmObject, DmEntity>));
    EXPECT_TRUE((std::is_base_of_v<DmSymbolTableRecord, DmLineType>));
    EXPECT_TRUE((std::is_base_of_v<DmSymbolTableRecord, DmLayer>));
    EXPECT_TRUE((std::is_base_of_v<DmSymbolTableRecord, DmTextStyle>));
    EXPECT_TRUE((std::is_base_of_v<DmSymbolTableRecord, DmDimensionStyle>));
    EXPECT_TRUE((std::is_base_of_v<DmSymbolTableRecord, DmBlock>));
    EXPECT_TRUE((std::is_base_of_v<DmObject, DmDictionary>));
    EXPECT_TRUE((std::is_base_of_v<DmObject, DmLayout>));
    EXPECT_FALSE(DmRegion::getClassTypeId().isBad());
    EXPECT_STREQ(DmRegion::getClassTypeId().getName(), "DmRegion");
}

// ---------------------------------------------------------------------------
// 基本几何实体往返（含 3D、OCS 法向/高程、可见性、线型比例与 XData）
// ---------------------------------------------------------------------------

TEST(PersistenceRoundTrip, 线段三维坐标与基类属性往返)
{
    DmDocument doc;
    DmLayer* layer = new DmLayer(QStringLiteral("轮廓"));
    layer->setDocument(&doc);
    ASSERT_TRUE(doc.getLayerTable()->add_direct(layer));
    DmLineType* lt = new DmLineType(DmLineTypeData(QStringLiteral("CENTER"), QStringLiteral("Center"), QStringLiteral(""), {0.8, -0.2, 0.1, -0.2}));
    ASSERT_TRUE(doc.getLineTypeTable()->add_direct(lt));

    DmLine src(GePoint3d(1.5, -2.25, 3.75), GePoint3d(30.75, 41.125, -9.5));
    src.setDocument(&doc);
    src.setLayer(layer);
    src.setPen(DmPen(DmColor(12, 34, 56), DM::Width07, lt));
    src.setLineTypeScale(2.25);
    src.setVisible(false);
    src.setUserDefVar(QStringLiteral("author"), QStringLiteral("测试员"));

    DmLine dst;
    dst.setDocument(&doc);
    roundTrip(src, dst, &doc);

    expectVectorNear(dst.getStartpoint(), src.getStartpoint());
    expectVectorNear(dst.getEndpoint(), src.getEndpoint());
    EXPECT_EQ(dst.layerId().untyped(), layer->getId());
    EXPECT_EQ(dst.getPen(false).getColor(), DmColor(12, 34, 56));
    EXPECT_EQ(dst.getPen(false).getWidth(), DM::Width07);
    EXPECT_EQ(dst.getPen(false).lineTypeId(), DmTypedId<DmLineType>(lt->getId()));
    EXPECT_DOUBLE_EQ(dst.getLineTypeScale(), 2.25);
    EXPECT_FALSE(dst.isVisibleSelf());
    EXPECT_EQ(dst.getUserDefVar(QStringLiteral("author")), QStringLiteral("测试员"));
    expectIdempotent(src, &doc);
}

TEST(PersistenceRoundTrip, 点圆圆弧椭圆射线构造线三维与OCS往返)
{
    const GeVector3d tilted = GeVector3d(1.0, 2.0, 3.0).normalized();

    // 点
    DmPoint srcPt(nullptr, PointData(GePoint3d(5.0, -6.0, 7.0)));
    DmPoint dstPt;
    roundTrip(srcPt, dstPt);
    expectVectorNear(dstPt.getPos(), GePoint3d(5.0, -6.0, 7.0));
    expectIdempotent(srcPt);

    // 圆
    CircleData cData(GePoint3d(10.0, 20.0, 0.0), 15.5);
    cData.setNormal(tilted);
    cData.setElevation(4.25);
    DmCircle srcCir(nullptr, cData);
    DmCircle dstCir;
    roundTrip(srcCir, dstCir);
    expectVectorNear(dstCir.getCenter(), GePoint3d(10.0, 20.0, 0.0));
    EXPECT_DOUBLE_EQ(dstCir.getRadius(), 15.5);
    expectVec3Near(dstCir.getData().normal(), tilted);
    EXPECT_DOUBLE_EQ(dstCir.getData().elevation(), 4.25);
    expectIdempotent(srcCir);

    // 圆弧
    ArcData aData(GePoint3d(3.0, 4.0, 0.0), GeVector3d(0.0, 0.0, 1.0), 7.5, 0.25, 2.75);
    aData.setNormal(tilted);
    aData.setElevation(-1.5);
    DmArc srcArc(nullptr, aData);
    DmArc dstArc;
    roundTrip(srcArc, dstArc);
    expectVectorNear(dstArc.getCenter(), GePoint3d(3.0, 4.0, 0.0));
    EXPECT_DOUBLE_EQ(dstArc.getRadius(), 7.5);
    EXPECT_DOUBLE_EQ(dstArc.getStartAngle(), 0.25);
    EXPECT_DOUBLE_EQ(dstArc.getEndAngle(), 2.75);
    expectVec3Near(dstArc.getDataConstRef().normal(), tilted);
    EXPECT_DOUBLE_EQ(dstArc.getDataConstRef().elevation(), -1.5);
    expectIdempotent(srcArc);

    // 椭圆
    EllipseData eData(GePoint3d(1.0, 2.0, 3.0), GeVector3d(8.0, 0.0, 0.0), tilted, 0.5, false, 0.1, kPi);
    DmEllipse srcEll(nullptr, eData);
    DmEllipse dstEll;
    roundTrip(srcEll, dstEll);
    expectVectorNear(dstEll.getCenter(), GePoint3d(1.0, 2.0, 3.0));
    expectVectorNear(dstEll.getMajorP(), GeVector3d(8.0, 0.0, 0.0));
    EXPECT_DOUBLE_EQ(dstEll.getRatio(), 0.5);
    expectVec3Near(dstEll.getData().normal(), tilted);
    expectIdempotent(srcEll);

    // 射线与构造线
    DmRay srcRay(nullptr, RayData(GePoint3d(1.0, 2.0, 3.0), GeVector3d(0.0, 1.0, 0.5)));
    DmRay dstRay;
    roundTrip(srcRay, dstRay);
    expectVectorNear(dstRay.getBasePoint(), srcRay.getBasePoint());
    expectVec3Near(dstRay.getData().direction(), srcRay.getData().direction());
    expectIdempotent(srcRay);

    DmXline srcXline(nullptr, XLineData(GePoint3d(-1.0, -2.0, -3.0), GeVector3d(1.0, 0.0, 0.2)));
    DmXline dstXline;
    roundTrip(srcXline, dstXline);
    expectVectorNear(dstXline.getBasePoint(), srcXline.getBasePoint());
    expectVec3Near(dstXline.getData().direction(), srcXline.getData().direction());
    expectIdempotent(srcXline);
}

TEST(PersistenceRoundTrip, 多段线样条实体面片图片区域与填充往返)
{
    const GeVector3d tilted = GeVector3d(0.0, 1.0, 2.0).normalized();

    // 多段线（含凸度、线宽、闭合与 OCS）
    PolylineData plData;
    plData.appendVertex(GePoint3d(0.0, 0.0, 0.0));
    plData.appendBulge(0.0);
    plData.appendLineWeight(0.0, 0.0);
    plData.appendVertex(GePoint3d(10.0, 0.0, 0.0));
    plData.appendBulge(0.5);
    plData.appendLineWeight(0.0, 0.0);
    plData.appendVertex(GePoint3d(10.0, 10.0, 0.0));
    plData.appendBulge(-0.25);
    plData.appendLineWeight(0.0, 0.0);
    plData.setIsClosed(true);
    plData.setNormal(tilted);
    plData.setElevation(2.5);
    DmPolyline srcPl(nullptr, plData);
    DmPolyline dstPl;
    roundTrip(srcPl, dstPl);
    EXPECT_EQ(dstPl.getVertexCount(), 3);
    EXPECT_TRUE(dstPl.isClosed());
    EXPECT_DOUBLE_EQ(dstPl.getBulgeAt(1), 0.5);
    EXPECT_DOUBLE_EQ(dstPl.getBulgeAt(2), -0.25);
    expectVec3Near(dstPl.getDataConstRef().normal(), tilted);
    EXPECT_DOUBLE_EQ(dstPl.getDataConstRef().elevation(), 2.5);

    // 样条
    SplineData spData(3, false);
    spData.setControlPoints(std::vector<GePoint3d>{
        GePoint3d(0.0, 0.0, 1.0),
        GePoint3d(5.0, 10.0, 2.0),
        GePoint3d(10.0, 10.0, 3.0),
        GePoint3d(15.0, 0.0, 4.0)
    });
    spData.setKnots({0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0});
    DmSpline srcSp(nullptr, spData);
    DmSpline dstSp;
    roundTrip(srcSp, dstSp);
    EXPECT_EQ(dstSp.getDegree(), 3);
    ASSERT_EQ(dstSp.getControlPoints().size(), 4u);
    expectVectorNear(dstSp.getControlPoints()[2], GePoint3d(10.0, 10.0, 3.0));

    // Solid
    DmSolid srcSolid(nullptr, SolidData({GePoint3d(0.0, 0.0, 1.0), GePoint3d(10.0, 0.0, 1.0), GePoint3d(10.0, 5.0, 1.0), GePoint3d(0.0, 5.0, 1.0)}));
    DmSolid dstSolid;
    roundTrip(srcSolid, dstSolid);
    expectVectorNear(dstSolid.getCorner(2), GePoint3d(10.0, 5.0, 1.0));

    // Image
    ImageData imgData(0, GePoint3d(1.0, 2.0, 0.0), GeVector3d(10.0, 0.0, 0.0), GeVector3d(0.0, 8.0, 0.0), GeVector3d(800.0, 600.0, 0.0), "图纸/logo.png", 50, 50, 0);
    DmImage srcImg(nullptr, imgData);
    DmImage dstImg;
    roundTrip(srcImg, dstImg);
    EXPECT_EQ(dstImg.getFile(), QStringLiteral("图纸/logo.png"));
    EXPECT_EQ(dstImg.getWidth(), 800);
    EXPECT_EQ(dstImg.getHeight(), 600);

    // Region（外环 + 内孔）
    DmEntityGroupPtr outer = std::make_shared<DmEntityGroup>(true);
    outer->addEntity(new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(20.0, 0.0, 0.0)));
    outer->addEntity(new DmLine(GePoint3d(20.0, 0.0, 0.0), GePoint3d(20.0, 20.0, 0.0)));
    outer->addEntity(new DmLine(GePoint3d(20.0, 20.0, 0.0), GePoint3d(0.0, 20.0, 0.0)));
    outer->addEntity(new DmLine(GePoint3d(0.0, 20.0, 0.0), GePoint3d(0.0, 0.0, 0.0)));
    DmEntityGroupPtr hole = std::make_shared<DmEntityGroup>(true);
    hole->addEntity(new DmCircle(nullptr, CircleData(GePoint3d(10.0, 10.0, 0.0), 3.0)));
    RegionData regData(outer, {hole});
    regData.setNormal(tilted);
    regData.setElevation(6.0);
    DmRegion srcReg(nullptr, regData);
    DmRegion dstReg;
    roundTrip(srcReg, dstReg);
    expectVec3Near(dstReg.getData().normal(), tilted);
    EXPECT_DOUBLE_EQ(dstReg.getData().elevation(), 6.0);
    ASSERT_NE(dstReg.getData().getBoundary(), nullptr);
    EXPECT_EQ(dstReg.getData().getBoundary()->size(), 4);
    ASSERT_EQ(dstReg.getData().getHoles().size(), 1u);
    EXPECT_EQ(dstReg.getData().getHoles()[0]->size(), 1);

    // Hatch（含中文图案名与孔洞区域）
    HatchData hData(false, 2.0, 0.5, QStringLiteral("斜线").toStdWString());
    DmPattern pat(QStringLiteral("斜线").toStdWString());
    pat.setPatternData({{0.0, 0.0, 0.0, 0.0, 1.0, 0.5, -0.5}});
    hData.setPattern(pat);
    hData.setBoundary(std::make_shared<DmRegion>(nullptr, srcReg.getCloneData()));
    hData.setNormal(tilted);
    hData.setElevation(1.25);
    DmHatch srcHatch(nullptr, hData);
    DmHatch dstHatch;
    roundTrip(srcHatch, dstHatch);
    EXPECT_EQ(dstHatch.getPattern(), QStringLiteral("斜线"));
    EXPECT_DOUBLE_EQ(dstHatch.getScale(), 2.0);
    EXPECT_DOUBLE_EQ(dstHatch.getAngle(), 0.5);
    EXPECT_FALSE(dstHatch.isSolid());
    expectVec3Near(dstHatch.getDataRef().normal(), tilted);
    EXPECT_DOUBLE_EQ(dstHatch.getDataRef().elevation(), 1.25);
    ASSERT_NE(dstHatch.getBoundary(), nullptr);
    EXPECT_EQ(dstHatch.getBoundary()->getData().getHoles().size(), 1u);
}

TEST(PersistenceRoundTrip, 极端浮点值与确定性往返)
{
    const double big = 1.0e12;
    const double tiny = -1.0e-12;
    DmLine src(GePoint3d(big, tiny, std::numeric_limits<double>::denorm_min()),
               GePoint3d(-big, big, 0.0));
    DmLine dst;
    roundTrip(src, dst);
    EXPECT_DOUBLE_EQ(dst.getStartpoint()->x, src.getStartpoint()->x);
    EXPECT_DOUBLE_EQ(dst.getStartpoint()->y, src.getStartpoint()->y);
    EXPECT_DOUBLE_EQ(dst.getStartpoint()->z, src.getStartpoint()->z);
    EXPECT_DOUBLE_EQ(dst.getEndpoint()->x, src.getEndpoint()->x);
    EXPECT_DOUBLE_EQ(dst.getEndpoint()->y, src.getEndpoint()->y);
    EXPECT_DOUBLE_EQ(dst.getEndpoint()->z, src.getEndpoint()->z);
}

TEST(PersistenceRoundTrip, 文字属性块参照与标注往返)
{
    DmDocument doc;
    DmTextStyle* ts = doc.getTextStyleTable()->find(DEFAULT_TEXTSTYLE_NAME);
    ASSERT_NE(ts, nullptr);
    DmDimensionStyle* ds = doc.getDimStyleTable()->find(DEFAULT_DIMSTYLE_NAME);
    ASSERT_NE(ds, nullptr);

    // Text
    TextData tData(GePoint3d(1.0, 2.0, 3.0), 4.0, ETextVertMode::kTextVertMid, ETextHorzMode::kTextCenter,
                   QStringLiteral("单行文字"), ts, 0.35, EUpdateMode::NoUpdate);
    tData.setElevation(2.0);
    DmText srcText(nullptr, tData);
    srcText.setDocument(&doc);
    DmText dstText;
    dstText.setDocument(&doc);
    roundTrip(srcText, dstText, &doc);
    EXPECT_EQ(dstText.getText(), QStringLiteral("单行文字"));
    EXPECT_DOUBLE_EQ(dstText.getHeight(), 4.0);
    EXPECT_DOUBLE_EQ(dstText.getAngle(), 0.35);
    EXPECT_EQ(dstText.textStyleId().untyped(), ts->getId());

    // Attribute（角度按弧度无损往返）
    DmAttribute srcAttr(nullptr, tData, AttributeData(QStringLiteral("TAG1")));
    srcAttr.setDocument(&doc);
    DmAttribute dstAttr;
    dstAttr.setDocument(&doc);
    roundTrip(srcAttr, dstAttr, &doc);
    EXPECT_EQ(dstAttr.getTag(), QStringLiteral("TAG1"));
    EXPECT_DOUBLE_EQ(dstAttr.getAngle(), 0.35);

    // AttributeDefinition
    DmAttributeDefinition srcDef(nullptr, tData, AttributeDefinitionData(QStringLiteral("TAG2"), QStringLiteral("提示")));
    srcDef.setDocument(&doc);
    DmAttributeDefinition dstDef;
    dstDef.setDocument(&doc);
    roundTrip(srcDef, dstDef, &doc);
    EXPECT_EQ(dstDef.getTag(), QStringLiteral("TAG2"));
    EXPECT_EQ(dstDef.getPrompt(), QStringLiteral("提示"));

    // MText
    MTextData mtData(GePoint3d(5.0, 6.0, 7.0), 3.0, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                     4.5, 20.0, QStringLiteral("第一行\n第二行"), ts, 0.25, EUpdateMode::NoUpdate);
    DmMText srcMText(nullptr, mtData);
    srcMText.setDocument(&doc);
    DmMText dstMText;
    dstMText.setDocument(&doc);
    roundTrip(srcMText, dstMText, &doc);
    EXPECT_EQ(dstMText.getContent(), QStringLiteral("第一行\n第二行"));
    EXPECT_DOUBLE_EQ(dstMText.getCharHeight(), 3.0);
    EXPECT_EQ(dstMText.textStyleId().untyped(), ts->getId());

    // DmDimLinear（延迟后处理验证无效 textCenter 标志位无损保留） & DmLeader
    DmDimensionData dimBase(GePoint3d(10.0, -5.0, 0.0), std::nullopt, EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter,
                            1.2, QStringLiteral("<>"), 0.0, ds);
    DmDimLinear srcDim(nullptr, dimBase, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    srcDim.setDocument(&doc);
    DmDimLinear dstDim;
    dstDim.setDocument(&doc);
    {
        OcdBinaryFiler writer(&doc);
        srcDim.filerOut(writer);
        const std::vector<std::byte> bytes = writer.takeBytes();
        OcdBinaryFiler reader(bytes, &doc, 0, OcdBinaryFiler::kFormatVersion, true);
        dstDim.filerIn(reader);
        EXPECT_TRUE(reader.atEnd());
    }
    expectVectorNear(dstDim.getExtensionPoint1(), GePoint3d(0.0, 0.0, 0.0));
    expectVectorNear(dstDim.getExtensionPoint2(), GePoint3d(10.0, 0.0, 0.0));
    expectVectorNear(dstDim.getDefinitionPoint(), GePoint3d(10.0, -5.0, 0.0));
    EXPECT_FALSE(dstDim.getData().textCenter.has_value());
    EXPECT_EQ(dstDim.dimStyleId().untyped(), ds->getId());
    dstDim.postLoadFinalize();

    DmLeader srcLeader(nullptr, DmLeaderData(ds, {GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0), GePoint3d(12.0, 5.0, 0.0)}));
    srcLeader.setDocument(&doc);
    DmLeader dstLeader;
    dstLeader.setDocument(&doc);
    roundTrip(srcLeader, dstLeader, &doc);
    ASSERT_EQ(dstLeader.getData().vertextes.size(), 3u);
    expectVectorNear(dstLeader.getData().vertextes[2], GePoint3d(12.0, 5.0, 0.0));
    EXPECT_EQ(dstLeader.dimStyleId().untyped(), ds->getId());
}

// ---------------------------------------------------------------------------
// 符号表记录、字典与布局往返
// ---------------------------------------------------------------------------

TEST(PersistenceRoundTrip, 符号表记录字典与布局往返)
{
    DmDocument doc;

    DmLineType srcLt(DmLineTypeData(QStringLiteral("DASHED"), QStringLiteral("Dashed"), QStringLiteral(""), {0.5, -0.25}));
    DmLineType dstLt;
    roundTrip(srcLt, dstLt, &doc);
    EXPECT_EQ(dstLt.name(), QStringLiteral("DASHED"));
    EXPECT_EQ(dstLt.getLineTypeDesp(), QStringLiteral("Dashed"));
    EXPECT_EQ(dstLt.getLineTypeData(), (std::vector<double>{0.5, -0.25}));

    DmLayer srcLayer(QStringLiteral("墙体"));
    srcLayer.setDocument(&doc);
    srcLayer.setPen(DmPen(DmColor(200, 100, 50), DM::Width05, doc.getLineTypeTable()->continuousId()));
    srcLayer.lock(true);
    srcLayer.freeze(true);
    srcLayer.setPrint(false);
    DmLayer dstLayer;
    dstLayer.setDocument(&doc);
    roundTrip(srcLayer, dstLayer, &doc);
    EXPECT_EQ(dstLayer.name(), QStringLiteral("墙体"));
    EXPECT_TRUE(dstLayer.isLocked());
    EXPECT_TRUE(dstLayer.isFrozen());
    EXPECT_FALSE(dstLayer.isPrint());
    EXPECT_EQ(dstLayer.lineTypeId(), doc.getLineTypeTable()->continuousId());

    DmDictionary srcDict;
    srcDict.setDocument(&doc);
    srcDict.setOwnerDictionaryId(doc.namedObjectsDictionaryId().untyped());
    srcDict.setAt(QStringLiteral("KEY_A"), doc.getLayerTable()->find(QStringLiteral("0"))->getId());
    DmDictionary dstDict;
    dstDict.setDocument(&doc);
    roundTrip(srcDict, dstDict, &doc);
    EXPECT_EQ(dstDict.ownerDictionaryId(), doc.namedObjectsDictionaryId().untyped());
    EXPECT_EQ(dstDict.getAt(QStringLiteral("KEY_A")), doc.getLayerTable()->find(QStringLiteral("0"))->getId());

    DmLayoutData ld;
    ld.name = QStringLiteral("A1布局");
    ld.blockId = doc.getBlockTable()->paperSpaceId();
    ld.tabOrder = 3;
    ld.isModelLayout = false;
    DmLayout srcLayout(ld);
    srcLayout.setDocument(&doc);
    DmLayout dstLayout;
    dstLayout.setDocument(&doc);
    roundTrip(srcLayout, dstLayout, &doc);
    EXPECT_EQ(dstLayout.name(), QStringLiteral("A1布局"));
    EXPECT_EQ(dstLayout.blockId(), doc.getBlockTable()->paperSpaceId());
    EXPECT_EQ(dstLayout.tabOrder(), 3);
    EXPECT_FALSE(dstLayout.isModelLayout());
}

// ---------------------------------------------------------------------------
// 自描述封包：乱序前向引用、未知类型跳过、自定义实体降级不串位
// ---------------------------------------------------------------------------

TEST(PersistencePacket, 未知标准类型与自定义实体版本不匹配均不串位)
{
    DmDocument src;
    DmLine* line = new DmLine(GePoint3d(1.0, 2.0, 0.0), GePoint3d(3.0, 4.0, 0.0));
    line->setDocument(&src);
    ASSERT_TRUE(src.modelSpace()->add_direct(line));

    std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
    OcdBinaryFiler::writeDocument(ss, src);
    ss.seekg(0, std::ios::beg);

    // 验证单条记录读写中注入未知类型记录不会造成后续记录错位
    OcdObjectRecord unknown;
    unknown.typeName = "DmFutureUnknownEntity";
    unknown.kind = OcdRecordKind::Standard;
    unknown.classVersion = 99;
    unknown.handle = 999999;
    unknown.payload = {std::byte{0xDE}, std::byte{0xAD}, std::byte{0xBE}, std::byte{0xEF}};

    std::stringstream recStream(std::ios::in | std::ios::out | std::ios::binary);
    OcdBinaryFiler::writeRawObjectRecord(recStream, unknown);
    OcdBinaryFiler::writeObjectRecord(recStream, *line);
    recStream.seekg(0, std::ios::beg);

    OcdObjectRecord r1, r2;
    ASSERT_TRUE(OcdBinaryFiler::readRawObjectRecord(recStream, r1));
    ASSERT_TRUE(OcdBinaryFiler::readRawObjectRecord(recStream, r2));
    EXPECT_EQ(r1.typeName, "DmFutureUnknownEntity");
    EXPECT_EQ(r1.payload.size(), 4u);
    EXPECT_EQ(r2.typeName, "DmLine");
    EXPECT_EQ(r2.handle, line->handle().value);
}

TEST(PersistencePacket, 自定义实体未注册时单对象封包降级为代理且不串位)
{
    std::vector<std::byte> packet;
    {
        SamplePipeRegistration reg;
        DmDocument src;
        auto* pipe = new SamplePipeEntity({DmVector(0, 0), DmVector(10, 0)}, 2.0);
        pipe->setDocument(&src);
        ASSERT_TRUE(src.modelSpace()->add_direct(pipe));
        std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
        OcdBinaryFiler::writeDocument(ss, src);
        const std::string s = ss.str();
        packet.assign(reinterpret_cast<const std::byte*>(s.data()),
                      reinterpret_cast<const std::byte*>(s.data()) + s.size());
    }

    // 注册已注销：读回时降级为 DmProxyEntity
    DmDocument dst;
    std::istringstream in(std::string(reinterpret_cast<const char*>(packet.data()), packet.size()),
                          std::ios::in | std::ios::binary);
    OcdBinaryFiler::readDocument(in, dst);
    ASSERT_EQ(dst.modelSpace()->count(), 1);
    DmEntity* ent = *dst.modelSpace()->begin();
    ASSERT_NE(ent, nullptr);
    auto* proxy = dynamic_cast<DmProxyEntity*>(ent);
    ASSERT_NE(proxy, nullptr);
    EXPECT_EQ(proxy->className(), QStringLiteral("ext.sample.Pipe"));
}

TEST(PersistencePacket, 乱序对象记录前向引用三阶段加载完整解析)
{
    DmDocument src;
    auto* lt = new DmLineType(DmLineTypeData(QStringLiteral("FWD_LT"), QStringLiteral("ForwardLT"), QStringLiteral(""), {0.4, -0.2}));
    ASSERT_TRUE(src.getLineTypeTable()->add_direct(lt));

    auto* layer = new DmLayer(QStringLiteral("FWD_LAYER"));
    layer->setDocument(&src);
    layer->setPen(DmPen(DmColor(10, 200, 30), DM::Width05, lt));
    ASSERT_TRUE(src.getLayerTable()->add_direct(layer));

    auto* ts = new DmTextStyle(QStringLiteral("FWD_TS"));
    ts->setDocument(&src);
    ASSERT_TRUE(src.getTextStyleTable()->add_direct(ts));

    auto* ds = new DmDimensionStyle(QStringLiteral("FWD_DS"), ts);
    ds->setDocument(&src);
    ds->getDataRef().setDimLineTypeId(DmTypedId<DmLineType>(lt->getId()));
    ASSERT_TRUE(src.getDimStyleTable()->add_direct(ds));

    auto* blk = new DmBlock(&src, DmBlockData(QStringLiteral("FWD_BLK"), GePoint3d(0.0, 0.0, 0.0), false));
    ASSERT_TRUE(src.getBlockTable()->add_direct(blk));
    auto* blkLine = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0));
    blkLine->setDocument(&src);
    blkLine->setLayer(layer);
    blkLine->setPen(DmPen(DmColor(255, 0, 0), DM::Width03, lt));
    ASSERT_TRUE(blk->getEntityTable().add_direct(blkLine));

    auto* line = new DmLine(GePoint3d(1.0, 2.0, 0.0), GePoint3d(10.0, 20.0, 0.0));
    line->setDocument(&src);
    line->setLayer(layer);
    line->setPen(DmPen(DmColor(1, 2, 3), DM::Width07, lt));
    ASSERT_TRUE(src.modelSpace()->add_direct(line));

    TextData td(GePoint3d(2.0, 3.0, 0.0), 3.0, ETextVertMode::kTextBottom, ETextHorzMode::kTextLeft,
                QStringLiteral("FWD_TEXT"), ts, 0.0, EUpdateMode::NoUpdate);
    auto* text = new DmText(nullptr, td);
    text->setDocument(&src);
    text->setLayer(layer);
    ASSERT_TRUE(src.modelSpace()->add_direct(text));

    DmDimensionData dimBase(GePoint3d(10.0, -5.0, 0.0), std::nullopt, EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter,
                            1.0, QStringLiteral("<>"), 0.0, ds);
    auto* dim = new DmDimLinear(nullptr, dimBase, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    dim->setDocument(&src);
    dim->setLayer(layer);
    ASSERT_TRUE(src.modelSpace()->add_direct(dim));

    DmBlockReferenceData refData(QStringLiteral("FWD_BLK"), GePoint3d(20.0, 30.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0,
                                 1, 1, GeVector3d(0.0, 0.0, 0.0), src.getBlockTable(), DM::NoUpdate);
    auto* ref = new DmBlockReference(nullptr, refData);
    ref->setDocument(&src);
    ref->setLayer(layer);
    ASSERT_TRUE(src.modelSpace()->add_direct(ref));

    std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
    OcdBinaryFiler::writeDocument(ss, src);
    const std::string raw = ss.str();

    // 解析 YCD2 头部至 objectCount 结束，再读取全部记录并反转顺序（使实体记录先于表记录与块记录）
    std::istringstream headerIn(raw, std::ios::in | std::ios::binary);
    {
        OcdBinaryFiler skip(headerIn, nullptr, 0, OcdBinaryFiler::kFormatVersion, true);
        ASSERT_EQ(skip.readUInt32(), 0x32444359u);  // "YCD2" LE
        ASSERT_EQ(skip.readUInt32(), OcdBinaryFiler::kFormatVersion);
        const std::uint32_t varCount = skip.readUInt32();
        for (std::uint32_t i = 0; i < varCount; ++i)
        {
            (void)skip.readString();
            (void)skip.readInt32();
            std::uint8_t kind = 0;
            headerIn.read(reinterpret_cast<char*>(&kind), 1);
            if (kind == 1) (void)skip.readInt32();
            else if (kind == 2) (void)skip.readDouble();
            else if (kind == 3) (void)skip.readString();
            else if (kind == 4) (void)skip.readPoint3d();
        }
        (void)skip.readBool();
        (void)skip.readColor();
        (void)skip.readInt32();
        (void)skip.readUInt64();
        for (int i = 0; i < 6 + 7; ++i)
        {
            (void)skip.readUInt64();
        }
        for (int i = 0; i < 7; ++i)
        {
            const std::uint32_t cnt = skip.readUInt32();
            for (std::uint32_t j = 0; j < cnt; ++j)
            {
                (void)skip.readUInt64();
            }
        }
    }
    const std::streamoff recordsStart = headerIn.tellg();
    ASSERT_GT(recordsStart, 0);

    std::uint64_t objectCount = 0;
    {
        OcdBinaryFiler cntFiler(headerIn);
        objectCount = cntFiler.readUInt64();
    }
    std::vector<OcdObjectRecord> records;
    records.reserve(static_cast<std::size_t>(objectCount));
    for (std::uint64_t i = 0; i < objectCount; ++i)
    {
        OcdObjectRecord rec;
        ASSERT_TRUE(OcdBinaryFiler::readRawObjectRecord(headerIn, rec));
        records.push_back(std::move(rec));
    }
    std::reverse(records.begin(), records.end());

    std::stringstream shuffled(std::ios::in | std::ios::out | std::ios::binary);
    shuffled.write(raw.data(), recordsStart);
    {
        OcdBinaryFiler cntOut(static_cast<std::ostream&>(shuffled));
        cntOut.writeUInt64(static_cast<std::uint64_t>(records.size()));
    }
    for (const OcdObjectRecord& rec : records)
    {
        OcdBinaryFiler::writeRawObjectRecord(shuffled, rec);
    }
    shuffled.seekg(0, std::ios::beg);

    DmDocument dst;
    OcdBinaryFiler::readDocument(shuffled, dst);

    DmLineType* rLt = dst.getLineTypeTable()->find(QStringLiteral("FWD_LT"));
    DmLayer* rLayer = dst.getLayerTable()->find(QStringLiteral("FWD_LAYER"));
    DmTextStyle* rTs = dst.getTextStyleTable()->find(QStringLiteral("FWD_TS"));
    DmDimensionStyle* rDs = dst.getDimStyleTable()->find(QStringLiteral("FWD_DS"));
    DmBlock* rBlk = dst.getBlockTable()->find(QStringLiteral("FWD_BLK"));
    ASSERT_NE(rLt, nullptr);
    ASSERT_NE(rLayer, nullptr);
    ASSERT_NE(rTs, nullptr);
    ASSERT_NE(rDs, nullptr);
    ASSERT_NE(rBlk, nullptr);
    EXPECT_EQ(rLayer->lineTypeId().untyped(), rLt->getId());
    EXPECT_EQ(rDs->getDataConstRef().textStyleId().untyped(), rTs->getId());
    EXPECT_EQ(rDs->getDataConstRef().dimLineTypeId().untyped(), rLt->getId());

    auto* rLine = dst.findObject(line->handle()) ? dynamic_cast<DmLine*>(dst.findObject(line->handle())) : nullptr;
    auto* rText = dst.findObject(text->handle()) ? dynamic_cast<DmText*>(dst.findObject(text->handle())) : nullptr;
    auto* rDim = dst.findObject(dim->handle()) ? dynamic_cast<DmDimLinear*>(dst.findObject(dim->handle())) : nullptr;
    auto* rRef = dst.findObject(ref->handle()) ? dynamic_cast<DmBlockReference*>(dst.findObject(ref->handle())) : nullptr;
    ASSERT_NE(rLine, nullptr);
    ASSERT_NE(rText, nullptr);
    ASSERT_NE(rDim, nullptr);
    ASSERT_NE(rRef, nullptr);
    EXPECT_EQ(rLine->layerId().untyped(), rLayer->getId());
    EXPECT_EQ(rLine->getPen(false).lineTypeId().untyped(), rLt->getId());
    EXPECT_EQ(rText->textStyleId().untyped(), rTs->getId());
    EXPECT_EQ(rDim->dimStyleId().untyped(), rDs->getId());
    EXPECT_EQ(rRef->blockId().untyped(), rBlk->getId());
}

// ---------------------------------------------------------------------------
// DmReferenceFiler 与 DmDocumentTransfer::preRegisterDependencies
// ---------------------------------------------------------------------------

TEST(ReferenceFilerTest, 收集四类引用并支持文档级引用判断)
{
    DmDocument doc;
    auto* layer = new DmLayer(QStringLiteral("RefLayer"));
    layer->setDocument(&doc);
    ASSERT_TRUE(doc.getLayerTable()->add_direct(layer));

    auto* lt = new DmLineType(DmLineTypeData(QStringLiteral("RefLT"), QStringLiteral("desc"), QStringLiteral(""), {1.0, -0.5}));
    ASSERT_TRUE(doc.getLineTypeTable()->add_direct(lt));

    auto* line = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0));
    line->setDocument(&doc);
    line->setLayer(layer);
    line->setPen(DmPen(DmColor(255, 0, 0), DM::Width05, lt));
    ASSERT_TRUE(doc.modelSpace()->add_direct(line));

    const DmReferenceFiler refs = DmReferenceFiler::collect(*line);
    EXPECT_TRUE(refs.contains(layer->getId()));
    EXPECT_TRUE(refs.contains(lt->getId()));
    EXPECT_TRUE(DmReferenceFiler::references(*line, layer->getId()));
    EXPECT_TRUE(DmReferenceFiler::isReferencedInDocument(doc, layer->getId()));
    EXPECT_TRUE(DmReferenceFiler::isReferencedInDocument(doc, lt->getId()));
    EXPECT_TRUE(DmReferenceFiler::isReferencedInDocument(doc, line->getId()));

    // 块记录以硬所有权引用其下属实体
    const DmReferenceFiler msRefs = DmReferenceFiler::collect(*doc.getBlockTable()->modelSpaceBlock());
    EXPECT_EQ(msRefs.hardOwnerships().size(), 1u);
    EXPECT_EQ(msRefs.hardOwnerships().front(), line->getId());

    // DmDocumentTransfer::preRegisterDependencies 自动把图层与线型按需登记进目标文档
    DmDocument target;
    DmDocumentTransfer transfer(target, DmDocumentTransfer::Missing::AddDirect);
    transfer.preRegisterDependencies(*line);
    EXPECT_NE(target.getLayerTable()->find(QStringLiteral("RefLayer")), nullptr);
    EXPECT_NE(target.getLineTypeTable()->find(QStringLiteral("RefLT")), nullptr);
}
