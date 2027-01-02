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

/// @file test_memento.cpp
/// @brief Undo 重构阶段 1 专项测试：纯内存 IDmMemento 往返、IDmObjectTable、块表释放与空间接口拆分

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include "DmArc.h"
#include "DmAttribute.h"
#include "DmAttributeDefinition.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmChangeSet.h"
#include "DmCircle.h"
#include "DmDimAligned.h"
#include "DmDimAngular.h"
#include "DmDimDiametric.h"
#include "DmDimLinear.h"
#include "DmDimRadial.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmDocumentListener.h"
#include "DmDocumentTransfer.h"
#include "DmEllipse.h"
#include "DmEntityGroup.h"
#include "DmHatch.h"
#include "DmImage.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmMText.h"
#include "DmMemento.h"
#include "DmPluginEntity.h"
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
#include "EntityTable.h"
#include "FilterOcdIO.h"
#include "Transaction.h"
#include "support/OcdSampleDocument.h"
#include "support/SamplePipeEntity.h"

namespace
{
constexpr double kTol = 1e-9;

void expectVecNear(const GePoint3d& a, const GePoint3d& b)
{
    EXPECT_NEAR(a.x, b.x, kTol);
    EXPECT_NEAR(a.y, b.y, kTol);
}

void expectVecNear(const std::optional<GePoint3d>& a, const GePoint3d& b)
{
    ASSERT_TRUE(a.has_value());
    expectVecNear(*a, b);
}

void expectVecNear(const GeVector3d& a, const GeVector3d& b)
{
    EXPECT_NEAR(a.x, b.x, kTol);
    EXPECT_NEAR(a.y, b.y, kTol);
}

/// @brief 创建闭合矩形区域，用于填充测试
DmRegionPtr makeRectRegion(const GePoint3d& p0, const GePoint3d& p1)
{
    auto container = std::make_shared<DmEntityGroup>(true);
    container->addEntity(new DmLine(nullptr, GePoint3d(p0.x, p0.y, 0.0), GePoint3d(p1.x, p0.y, 0.0)));
    container->addEntity(new DmLine(nullptr, GePoint3d(p1.x, p0.y, 0.0), GePoint3d(p1.x, p1.y, 0.0)));
    container->addEntity(new DmLine(nullptr, GePoint3d(p1.x, p1.y, 0.0), GePoint3d(p0.x, p1.y, 0.0)));
    container->addEntity(new DmLine(nullptr, GePoint3d(p0.x, p1.y, 0.0), GePoint3d(p0.x, p0.y, 0.0)));
    RegionData rd(container, {});
    return std::make_shared<DmRegion>(nullptr, rd);
}

/// @brief 捕获变更集的轻量文档监听者
class RecordingListener final : public DmDocumentListener
{
public:
    std::vector<DmChangeSet> changeSets;

    void documentModified() override {}
    void redrawRequested() override {}
    void entitiesChanged(const DmChangeSet& changes) override
    {
        changeSets.push_back(changes);
    }
};

/// @brief 插件实体测试桩类（不依赖外部 DLL）
class StubPluginEntityClass final : public DmPluginEntityClass
{
public:
    QString name() const override { return QStringLiteral("ext.stub.Widget"); }
    std::uint32_t version() const override { return 1; }
    DmProxyFlags proxyFlags() const override { return DmProxyFlags::All; }
    bool threadSafeDraw() const override { return true; }
    bool alive() const override { return true; }
    void* createCache(const std::string&) override { return nullptr; }
    void destroyCache(void*) override {}
    bool worldDraw(const std::string&, void*, IGiWorldDraw&, const DmEntity*) const override { return true; }
    bool extents(const std::string&, void*, GeBox3d& outBounds) const override
    {
        outBounds = GeBox3d(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0));
        return true;
    }
    bool transform(const std::string& data, void*, const GeMatrix3d&, std::string& out) const override
    {
        out = data;
        return true;
    }
    bool hasGrips() const override { return false; }
    bool grips(const std::string&, void*, std::vector<GePoint3d>&) const override { return false; }
    bool moveGrips(const std::string&, void*, std::span<const std::uint32_t>, const GeVector3d&, std::string&) const override
    {
        return false;
    }
    bool hasSnapPoints() const override { return false; }
    bool snapPoints(const std::string&, void*, SnapMode, const GePoint3d&, std::vector<GePoint3d>&) const override
    {
        return false;
    }
    bool hasExplode() const override { return false; }
    bool explode(const std::string&, void*, const DmEntity&, std::vector<std::unique_ptr<DmEntity>>&) const override
    {
        return false;
    }
    bool hasUpgrade() const override { return false; }
    bool upgrade(std::uint32_t, const std::string&, std::string&) const override { return false; }
};
}  // namespace

TEST(MementoTest, 简单值数据实体12类往返对称)
{
    DmDocument doc;

    // 1. DmPoint
    {
        auto* e = new DmPoint(nullptr, PointData(GePoint3d(1.0, 2.0, 0.0)));
        e->setDocument(&doc);
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->setPos(GePoint3d(9.0, 8.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getPos(), GePoint3d(1.0, 2.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getPos(), GePoint3d(9.0, 8.0, 0.0));
    }

    // 2. DmLine
    {
        auto* e = new DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 5.0, 0.0)));
        e->setDocument(&doc);
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->setStartpoint(GePoint3d(-3.0, 4.0, 0.0));
        e->setEndpoint(GePoint3d(20.0, 30.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
        expectVecNear(e->getEndpoint(), GePoint3d(10.0, 5.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getStartpoint(), GePoint3d(-3.0, 4.0, 0.0));
        expectVecNear(e->getEndpoint(), GePoint3d(20.0, 30.0, 0.0));
    }

    // 3. DmCircle
    {
        auto* e = new DmCircle(nullptr, CircleData(GePoint3d(1.0, 1.0, 0.0), 5.0));
        e->setDocument(&doc);
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->setCenter(GePoint3d(4.0, 6.0, 0.0));
        e->setRadius(12.5);
        e->swapMemento(*m);
        expectVecNear(e->getCenter(), GePoint3d(1.0, 1.0, 0.0));
        EXPECT_NEAR(e->getRadius(), 5.0, kTol);
        e->swapMemento(*m);
        expectVecNear(e->getCenter(), GePoint3d(4.0, 6.0, 0.0));
        EXPECT_NEAR(e->getRadius(), 12.5, kTol);
    }

    // 4. DmArc
    {
        auto* e = new DmArc(nullptr, ArcData(GePoint3d(0.0, 0.0, 0.0), GeVector3d(0.0, 0.0, 1.0), 4.0, 0.0, 1.5));
        e->setDocument(&doc);
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->setRadius(9.0);
        e->setEndAngle(2.5);
        e->swapMemento(*m);
        EXPECT_NEAR(e->getRadius(), 4.0, kTol);
        EXPECT_NEAR(e->getEndAngle(), 1.5, kTol);
        e->swapMemento(*m);
        EXPECT_NEAR(e->getRadius(), 9.0, kTol);
        EXPECT_NEAR(e->getEndAngle(), 2.5, kTol);
    }

    // 5. DmEllipse
    {
        auto* e = new DmEllipse(nullptr, EllipseData(GePoint3d(1.0, 2.0, 0.0), GeVector3d(5.0, 0.0, 0.0), GeVector3d(0.0, 0.0, 1.0), 0.5, true, 0.0, 6.28));
        e->setDocument(&doc);
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->setCenter(GePoint3d(8.0, 9.0, 0.0));
        e->setRatio(0.8);
        e->swapMemento(*m);
        expectVecNear(e->getCenter(), GePoint3d(1.0, 2.0, 0.0));
        EXPECT_NEAR(e->getRatio(), 0.5, kTol);
        e->swapMemento(*m);
        expectVecNear(e->getCenter(), GePoint3d(8.0, 9.0, 0.0));
        EXPECT_NEAR(e->getRatio(), 0.8, kTol);
    }

    // 6. DmRay
    {
        auto* e = new DmRay(nullptr, RayData(GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 0.0, 0.0)));
        e->setDocument(&doc);
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->setBasePoint(GePoint3d(3.0, 4.0, 0.0));
        e->setDirection(GeVector3d(0.0, 1.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getBasePoint(), GePoint3d(0.0, 0.0, 0.0));
        expectVecNear(e->getDirecion(), GeVector3d(1.0, 0.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getBasePoint(), GePoint3d(3.0, 4.0, 0.0));
        expectVecNear(e->getDirecion(), GeVector3d(0.0, 1.0, 0.0));
    }

    // 7. DmXline
    {
        auto* e = new DmXline(nullptr, XLineData(GePoint3d(2.0, 2.0, 0.0), GeVector3d(1.0, 0.0, 0.0)));
        e->setDocument(&doc);
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->setBasePoint(GePoint3d(5.0, 6.0, 0.0));
        e->setDirection(GeVector3d(0.0, 1.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getBasePoint(), GePoint3d(2.0, 2.0, 0.0));
        expectVecNear(e->getDirecion(), GeVector3d(1.0, 0.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getBasePoint(), GePoint3d(5.0, 6.0, 0.0));
        expectVecNear(e->getDirecion(), GeVector3d(0.0, 1.0, 0.0));
    }

    // 9. DmSolid
    {
        SolidData sd({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(2.0, 0.0, 0.0), GePoint3d(1.0, 3.0, 0.0) });
        auto* e = new DmSolid(nullptr, sd);
        e->setDocument(&doc);
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->move(GeVector3d(5.0, 5.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getCorner(0), GePoint3d(0.0, 0.0, 0.0));
        expectVecNear(e->getCorner(2), GePoint3d(1.0, 3.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getCorner(0), GePoint3d(5.0, 5.0, 0.0));
        expectVecNear(e->getCorner(2), GePoint3d(6.0, 8.0, 0.0));
    }

    // 11. DmPolyline
    {
        std::vector<GePoint3d> verts{ GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), GePoint3d(10.0, 5.0, 0.0) };
        std::vector<double> bulges{ 0.0, 0.5, 0.0 };
        std::vector<double> weights{ 0.0, 0.0, 0.0 };
        auto* e = new DmPolyline(nullptr, PolylineData(verts, bulges, weights, false));
        e->setDocument(&doc);
        e->update();
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->appendVertex(GePoint3d(0.0, 5.0, 0.0));
        e->setClosed(true);
        e->update();
        e->swapMemento(*m);
        EXPECT_EQ(e->getVertexCount(), 3);
        EXPECT_FALSE(e->isClosed());
        EXPECT_NEAR(e->getBulgeAt(1), 0.5, kTol);
        e->swapMemento(*m);
        EXPECT_EQ(e->getVertexCount(), 4);
        EXPECT_TRUE(e->isClosed());
    }

    // 12. DmSpline
    {
        SplineData sd(2, false, ESplineType::eControlPoints);
        sd.setControlPoints({ GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0), GePoint3d(10.0, 0.0, 0.0) });
        sd.setKnots({ 0.0, 0.0, 0.0, 1.0, 1.0, 1.0 });
        auto* e = new DmSpline(nullptr, sd);
        e->setDocument(&doc);
        e->update();
        doc.modelSpace()->add_direct(e);
        auto m = e->captureMemento();
        e->move(GeVector3d(4.0, 6.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getControlPointAt(0), GePoint3d(0.0, 0.0, 0.0));
        expectVecNear(e->getControlPointAt(1), GePoint3d(5.0, 5.0, 0.0));
        e->swapMemento(*m);
        expectVecNear(e->getControlPointAt(0), GePoint3d(4.0, 6.0, 0.0));
        expectVecNear(e->getControlPointAt(1), GePoint3d(9.0, 11.0, 0.0));
    }
}

TEST(MementoTest, 图像实体共享缓冲不重读磁盘)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("sample.png"));
    QImage src(4, 4, QImage::Format_ARGB32_Premultiplied);
    src.fill(0xFF112233);
    ASSERT_TRUE(src.save(filePath));

    ImageData idata(1, GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 0.0, 0.0), GeVector3d(0.0, 1.0, 0.0),
                    GeVector3d(4.0, 4.0, 0.0), filePath.toStdString(), 50, 50, 0);
    DmImage img(nullptr, idata);
    const QImage* originalBuffer = img.image();
    ASSERT_NE(originalBuffer, nullptr);
    EXPECT_FALSE(originalBuffer->isNull());

    // 删除磁盘文件，确保后续 undo/redo 与 update 不重新读取磁盘
    ASSERT_TRUE(QFile::remove(filePath));

    auto m = img.captureMemento();
    img.setInsertionPoint(GePoint3d(20.0, 30.0, 0.0));
    ImageData changed = img.getData();
    changed.setBrightness(80);
    img.move(GeVector3d(5.0, 6.0, 0.0));
    img.update();

    img.swapMemento(*m);
    expectVecNear(img.getInsertionPoint(), GePoint3d(0.0, 0.0, 0.0));
    EXPECT_EQ(img.image(), originalBuffer);
    img.update();
    EXPECT_EQ(img.image(), originalBuffer);

    img.swapMemento(*m);
    expectVecNear(img.getInsertionPoint(), GePoint3d(25.0, 36.0, 0.0));
    EXPECT_EQ(img.image(), originalBuffer);
}

TEST(MementoTest, 填充文字标注引线往返且边界深拷贝独立)
{
    DmDocument doc;
    DmTextStyle* textStyle = doc.getTextStyleTable()->getActive();
    DmDimensionStyle* dimStyle = doc.getDimStyleTable()->getActive();
    ASSERT_NE(textStyle, nullptr);
    ASSERT_NE(dimStyle, nullptr);

    // DmHatch（实心 + 图案）
    {
        HatchData hd(true, 1.0, 0.0, L"SOLID");
        hd.setBoundary(makeRectRegion(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 10.0, 0.0)));
        DmHatch hatch(nullptr, hd);
        hatch.setDocument(&doc);
        hatch.update();
        auto m = hatch.captureMemento();
        hatch.move(GeVector3d(5.0, 5.0, 0.0));
        hatch.setSolid(false);
        hatch.setScale(2.5);
        hatch.setAngle(0.75);
        hatch.swapMemento(*m);
        EXPECT_TRUE(hatch.isSolid());
        EXPECT_NEAR(hatch.getScale(), 1.0, kTol);
        EXPECT_NEAR(hatch.getAngle(), 0.0, kTol);
        expectVecNear(hatch.getBoundary()->getMin(), GePoint3d(0.0, 0.0, 0.0));
        hatch.swapMemento(*m);
        EXPECT_FALSE(hatch.isSolid());
        EXPECT_NEAR(hatch.getScale(), 2.5, kTol);
        EXPECT_NEAR(hatch.getAngle(), 0.75, kTol);
        expectVecNear(hatch.getBoundary()->getMin(), GePoint3d(5.0, 5.0, 0.0));
    }

    // DmText
    {
        TextData td(GePoint3d(1.0, 2.0, 0.0), 3.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                    QStringLiteral("Hello"), textStyle, 0.0);
        DmText text(nullptr, td);
        text.setDocument(&doc);
        text.update();
        auto m = text.captureMemento();
        text.setText(QStringLiteral("World"));
        text.setHeight(7.0);
        text.swapMemento(*m);
        EXPECT_EQ(text.getText(), QStringLiteral("Hello"));
        EXPECT_NEAR(text.getHeight(), 3.0, kTol);
        text.swapMemento(*m);
        EXPECT_EQ(text.getText(), QStringLiteral("World"));
        EXPECT_NEAR(text.getHeight(), 7.0, kTol);
    }

    // DmMText
    {
        MTextData md(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                     1.0, 20.0, QStringLiteral("Line1"), textStyle, 0.0);
        DmMText mtext(nullptr, md);
        mtext.setDocument(&doc);
        mtext.update();
        auto m = mtext.captureMemento();
        mtext.setContent(QStringLiteral("Line2"));
        mtext.setCharHeight(5.0);
        mtext.swapMemento(*m);
        EXPECT_EQ(mtext.getContent(), QStringLiteral("Line1"));
        EXPECT_NEAR(mtext.getCharHeight(), 2.5, kTol);
        mtext.swapMemento(*m);
        EXPECT_EQ(mtext.getContent(), QStringLiteral("Line2"));
        EXPECT_NEAR(mtext.getCharHeight(), 5.0, kTol);
    }

    // DmAttribute
    {
        TextData td(GePoint3d(0.0, 0.0, 0.0), 2.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                    QStringLiteral("VAL1"), textStyle, 0.0);
        DmAttribute attr(nullptr, td, AttributeData(QStringLiteral("TAG1")));
        attr.setDocument(&doc);
        attr.update();
        auto m = attr.captureMemento();
        attr.setText(QStringLiteral("VAL2"));
        attr.setTag(QStringLiteral("TAG2"));
        attr.swapMemento(*m);
        EXPECT_EQ(attr.getText(), QStringLiteral("VAL1"));
        EXPECT_EQ(attr.getTag(), QStringLiteral("TAG1"));
        attr.swapMemento(*m);
        EXPECT_EQ(attr.getText(), QStringLiteral("VAL2"));
        EXPECT_EQ(attr.getTag(), QStringLiteral("TAG2"));
    }

    // DmAttributeDefinition
    {
        TextData td(GePoint3d(0.0, 0.0, 0.0), 2.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                    QStringLiteral("DEF1"), textStyle, 0.0);
        DmAttributeDefinition def(nullptr, td, AttributeDefinitionData(QStringLiteral("T1"), QStringLiteral("P1")));
        def.setDocument(&doc);
        def.update();
        auto m = def.captureMemento();
        def.setTag(QStringLiteral("T2"));
        def.setPrompt(QStringLiteral("P2"));
        def.swapMemento(*m);
        EXPECT_EQ(def.getTag(), QStringLiteral("T1"));
        EXPECT_EQ(def.getPrompt(), QStringLiteral("P1"));
        def.swapMemento(*m);
        EXPECT_EQ(def.getTag(), QStringLiteral("T2"));
        EXPECT_EQ(def.getPrompt(), QStringLiteral("P2"));
    }

    // 5 个标注子类
    const DmDimensionData dd(GePoint3d(0.0, 5.0, 0.0), GePoint3d(5.0, 5.0, 0.0),
                             EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter,
                             1.0, QStringLiteral("<>"), 0.0, dimStyle);
    {
        DmDimLinear d(nullptr, dd, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
        d.setDocument(&doc);
        d.update();
        auto m = d.captureMemento();
        d.setLabel(QStringLiteral("100"));
        d.move(GeVector3d(2.0, 3.0, 0.0));
        d.swapMemento(*m);
        EXPECT_EQ(d.getLabel(), QStringLiteral("<>"));
        expectVecNear(d.getExtensionPoint1(), GePoint3d(0.0, 0.0, 0.0));
        d.swapMemento(*m);
        EXPECT_EQ(d.getLabel(), QStringLiteral("100"));
        expectVecNear(d.getExtensionPoint1(), GePoint3d(2.0, 3.0, 0.0));
    }
    {
        DmDimAligned d(nullptr, dd, DmDimAlignedData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 4.0, 0.0)));
        d.setDocument(&doc);
        d.update();
        auto m = d.captureMemento();
        d.move(GeVector3d(1.0, 2.0, 0.0));
        d.swapMemento(*m);
        expectVecNear(d.getExtensionPoint2(), GePoint3d(10.0, 4.0, 0.0));
        d.swapMemento(*m);
        expectVecNear(d.getExtensionPoint2(), GePoint3d(11.0, 6.0, 0.0));
    }
    {
        DmDimAngularData ad(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0),
                            GePoint3d(0.0, 0.0, 0.0), GePoint3d(0.0, 10.0, 0.0),
                            GePoint3d(5.0, 5.0, 0.0));
        DmDimAngular d(nullptr, dd, ad);
        d.setDocument(&doc);
        d.update();
        auto m = d.captureMemento();
        d.move(GeVector3d(3.0, 4.0, 0.0));
        d.swapMemento(*m);
        expectVecNear(d.getEData().ptOnArc, GePoint3d(5.0, 5.0, 0.0));
        d.swapMemento(*m);
        expectVecNear(d.getEData().ptOnArc, GePoint3d(8.0, 9.0, 0.0));
    }
    {
        DmDimRadial d(nullptr, dd, DmDimRadialData(GePoint3d(5.0, 0.0, 0.0), 1.0));
        d.setDocument(&doc);
        d.update();
        auto m = d.captureMemento();
        d.move(GeVector3d(2.0, 2.0, 0.0));
        d.swapMemento(*m);
        expectVecNear(d.getEData().endPoint, GePoint3d(5.0, 0.0, 0.0));
        d.swapMemento(*m);
        expectVecNear(d.getEData().endPoint, GePoint3d(7.0, 2.0, 0.0));
    }
    {
        DmDimDiametric d(nullptr, dd, DmDimDiametricData(GePoint3d(8.0, 0.0, 0.0), -1.0));
        d.setDocument(&doc);
        d.update();
        auto m = d.captureMemento();
        d.move(GeVector3d(4.0, 1.0, 0.0));
        d.swapMemento(*m);
        expectVecNear(d.getEData().endPoint, GePoint3d(8.0, 0.0, 0.0));
        d.swapMemento(*m);
        expectVecNear(d.getEData().endPoint, GePoint3d(12.0, 1.0, 0.0));
    }

    // DmLeader
    {
        DmLeaderData ld(dimStyle, { GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0), GePoint3d(10.0, 5.0, 0.0) });
        DmLeader leader(nullptr, ld);
        leader.setDocument(&doc);
        leader.update();
        auto m = leader.captureMemento();
        leader.getDataRef().vertextes.push_back(GePoint3d(15.0, 10.0, 0.0));
        leader.update();
        leader.swapMemento(*m);
        EXPECT_EQ(leader.getData().vertextes.size(), 3u);
        expectVecNear(leader.getData().vertextes[2], GePoint3d(10.0, 5.0, 0.0));
        leader.swapMemento(*m);
        EXPECT_EQ(leader.getData().vertextes.size(), 4u);
        expectVecNear(leader.getData().vertextes[3], GePoint3d(15.0, 10.0, 0.0));
    }
}

TEST(MementoTest, OCS法向与高程经备忘录与UndoRedo往返无损)
{
    DmDocument doc;
    doc.initDoc();
    DmTextStyle* textStyle = doc.getTextStyleTable()->getActive();
    DmDimensionStyle* dimStyle = doc.getDimStyleTable()->getActive();
    ASSERT_NE(textStyle, nullptr);
    ASSERT_NE(dimStyle, nullptr);

    const GeMatrix3d rotX = GeMatrix3d::rotation(kGeHalfPi, GeVector3d::kXAxis);
    const GeVector3d expectedNormal(0.0, -1.0, 0.0);

    // DmCircle
    {
        DmCircle c(nullptr, CircleData(GePoint3d(0.0, 0.0, 2.0), 4.0, GeVector3d::kZAxis, 2.0));
        auto m = c.captureMemento();
        ASSERT_TRUE(c.transformBy(rotX));
        EXPECT_TRUE(c.getData().normal().isEqualTo(expectedNormal));
        EXPECT_NEAR(c.getData().elevation(), 2.0, 1.0e-6);
        c.swapMemento(*m);
        EXPECT_TRUE(c.getData().normal().isEqualTo(GeVector3d::kZAxis));
        EXPECT_NEAR(c.getData().elevation(), 2.0, 1.0e-6);
        c.swapMemento(*m);
        EXPECT_TRUE(c.getData().normal().isEqualTo(expectedNormal));
    }

    // DmArc
    {
        DmArc a(nullptr, ArcData(GePoint3d(0.0, 0.0, 1.0), GeVector3d::kZAxis, 3.0, 0.0, kGeHalfPi, 1.0));
        auto m = a.captureMemento();
        ASSERT_TRUE(a.transformBy(rotX));
        EXPECT_TRUE(a.getDataConstRef().normal().isEqualTo(expectedNormal));
        a.swapMemento(*m);
        EXPECT_TRUE(a.getDataConstRef().normal().isEqualTo(GeVector3d::kZAxis));
        a.swapMemento(*m);
        EXPECT_TRUE(a.getDataConstRef().normal().isEqualTo(expectedNormal));
    }

    // DmEllipse
    {
        DmEllipse e(nullptr, EllipseData(GePoint3d(0.0, 0.0, 3.0), GeVector3d(4.0, 0.0, 0.0),
                                         GeVector3d::kZAxis, 0.5, true, 0.0, kGeTwoPi, 3.0));
        auto m = e.captureMemento();
        ASSERT_TRUE(e.transformBy(rotX));
        EXPECT_TRUE(e.getData().normal().isEqualTo(expectedNormal));
        e.swapMemento(*m);
        EXPECT_TRUE(e.getData().normal().isEqualTo(GeVector3d::kZAxis));
        e.swapMemento(*m);
        EXPECT_TRUE(e.getData().normal().isEqualTo(expectedNormal));
    }

    // DmPolyline
    {
        std::vector<double> w{0.0, 0.0};
        DmPolyline p(nullptr, PolylineData({GePoint3d(0.0, 0.0, 1.5), GePoint3d(5.0, 0.0, 1.5)}, {0.0}, w, false));
        p.getDataRef().setElevation(1.5);
        auto m = p.captureMemento();
        ASSERT_TRUE(p.transformBy(rotX));
        EXPECT_TRUE(p.getDataConstRef().normal().isEqualTo(expectedNormal));
        EXPECT_NEAR(p.getDataConstRef().elevation(), 1.5, 1.0e-6);
        p.swapMemento(*m);
        EXPECT_TRUE(p.getDataConstRef().normal().isEqualTo(GeVector3d::kZAxis));
        p.swapMemento(*m);
        EXPECT_TRUE(p.getDataConstRef().normal().isEqualTo(expectedNormal));
    }

    // DmBlockReference
    {
        auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("OCS_BLK"), GePoint3d(0.0, 0.0, 0.0), false));
        blk->getEntityTable().add_direct(new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(5, 0, 0))));
        doc.getBlockTable()->add_direct(blk);
        DmBlockReference ref(nullptr, DmBlockReferenceData(QStringLiteral("OCS_BLK"), GePoint3d(0.0, 0.0, 2.0),
                                                           GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable()));
        ref.setDocument(&doc);
        ref.setElevation(2.0);
        ref.update();
        auto m = ref.captureMemento();
        ASSERT_TRUE(ref.transformBy(rotX));
        EXPECT_TRUE(ref.normal().isEqualTo(expectedNormal));
        EXPECT_NEAR(ref.elevation(), 2.0, 1.0e-6);
        ref.swapMemento(*m);
        EXPECT_TRUE(ref.normal().isEqualTo(GeVector3d::kZAxis));
        ref.swapMemento(*m);
        EXPECT_TRUE(ref.normal().isEqualTo(expectedNormal));
    }

    // DmDimLinear
    {
        DmDimensionData dd(GePoint3d(0.0, 5.0, 1.0), GePoint3d(5.0, 5.0, 1.0),
                           EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter,
                           1.0, QStringLiteral("<>"), 0.0, dimStyle);
        dd.elevation = 1.0;
        DmDimLinear d(nullptr, dd, DmDimLinearData(GePoint3d(0.0, 0.0, 1.0), GePoint3d(10.0, 0.0, 1.0)));
        d.setDocument(&doc);
        d.update();
        auto m = d.captureMemento();
        ASSERT_TRUE(d.transformBy(rotX));
        EXPECT_TRUE(d.normal().isEqualTo(expectedNormal));
        EXPECT_NEAR(d.elevation(), 1.0, 1.0e-6);
        d.swapMemento(*m);
        EXPECT_TRUE(d.normal().isEqualTo(GeVector3d::kZAxis));
        d.swapMemento(*m);
        EXPECT_TRUE(d.normal().isEqualTo(expectedNormal));
    }

    // DmText（经 Transaction 与 Undo/Redo 完整事务往返）
    {
        TextData td(GePoint3d(0.0, 0.0, 4.0), 2.5, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                    QStringLiteral("OCS"), textStyle, 0.0);
        auto* t = new DmText(nullptr, td);
        t->setDocument(&doc);
        ASSERT_TRUE(doc.modelSpace()->add_direct(t));
        {
            Transaction tx("RotateText3D", &doc);
            tx.start();
            doc.modelSpace()->startModify(t);
            ASSERT_TRUE(t->transformBy(rotX));
            tx.commit();
        }
        EXPECT_TRUE(t->getDataConstPtr()->normal().isEqualTo(expectedNormal));
        EXPECT_NEAR(t->getDataConstPtr()->elevation(), 4.0, 1.0e-6);
        doc.undo();
        EXPECT_TRUE(t->getDataConstPtr()->normal().isEqualTo(GeVector3d::kZAxis));
        EXPECT_NEAR(t->getDataConstPtr()->elevation(), 4.0, 1.0e-6);
        doc.redo();
        EXPECT_TRUE(t->getDataConstPtr()->normal().isEqualTo(expectedNormal));
    }
}

TEST(MementoTest, 阵列块参照保留行列数间距与属性)
{
    DmDocument doc;
    auto* block = new DmBlock(&doc, DmBlockData(QStringLiteral("B1"), GePoint3d(0.0, 0.0, 0.0), false));
    block->getEntityTable().add_direct(new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0)));
    doc.getBlockTable()->add_direct(block);

    DmBlockReferenceData data(QStringLiteral("B1"), GePoint3d(1.0, 2.0, 0.0), GeVector3d(2.0, 3.0, 1.0),
                              0.5, 4, 3, GeVector3d(10.0, 20.0, 0.0), doc.getBlockTable());
    auto* ref = new DmBlockReference(nullptr, data);
    ref->setDocument(&doc);
    TextData td(GePoint3d(0.0, 0.0, 0.0), 2.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                QStringLiteral("A1"), doc.getTextStyleTable()->getActive(), 0.0);
    auto* attr = new DmAttribute(ref, td, AttributeData(QStringLiteral("NO")));
    attr->setDocument(&doc);
    ref->addAttributes({ attr });
    doc.modelSpace()->add_direct(ref);

    auto m = ref->captureMemento();
    ref->setRows(1);
    ref->setCols(1);
    ref->setSpacing(GeVector3d(0.0, 0.0, 0.0));
    ref->setAngle(0.0);
    ref->setScale(GeVector3d(1.0, 1.0, 1.0));
    ref->getAttributes().front()->setText(QStringLiteral("A2"));
    ref->update();

    ref->swapMemento(*m);
    EXPECT_EQ(ref->getRows(), 3);
    EXPECT_EQ(ref->getCols(), 4);
    expectVecNear(ref->getSpacing(), GeVector3d(10.0, 20.0, 0.0));
    EXPECT_NEAR(ref->getAngle(), 0.5, kTol);
    expectVecNear(ref->getScale(), GeVector3d(2.0, 3.0, 1.0));
    ASSERT_EQ(ref->getAttributes().size(), 1u);
    EXPECT_EQ(ref->getAttributes().front()->getText(), QStringLiteral("A1"));

    ref->swapMemento(*m);
    EXPECT_EQ(ref->getRows(), 1);
    EXPECT_EQ(ref->getCols(), 1);
    EXPECT_EQ(ref->getAttributes().front()->getText(), QStringLiteral("A2"));
}

TEST(MementoTest, 自定义插件与代理实体往返对称)
{
    DmDocument doc;

    // DmCustomEntity（SamplePipeEntity）
    {
        SamplePipeRegistration reg;
        SamplePipeEntity pipe({ GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0) }, 1.5);
        pipe.setDocument(&doc);
        auto m = pipe.captureMemento();
        pipe.move(GeVector3d(3.0, 4.0, 0.0));
        pipe.setDiameter(4.0);
        pipe.swapMemento(*m);
        EXPECT_NEAR(pipe.diameter(), 1.5, kTol);
        expectVecNear(pipe.vertices().front(), GePoint3d(0.0, 0.0));
        pipe.swapMemento(*m);
        EXPECT_NEAR(pipe.diameter(), 4.0, kTol);
        expectVecNear(pipe.vertices().front(), GePoint3d(3.0, 4.0));
    }

    // DmPluginEntity
    {
        auto cls = std::make_shared<StubPluginEntityClass>();
        DmPluginEntity entity(cls, std::string("alpha", 5));
        entity.setDocument(&doc);
        auto m = entity.captureMemento();
        entity.setData(std::string("beta\0gamma", 10));
        entity.swapMemento(*m);
        EXPECT_EQ(entity.data(), std::string("alpha", 5));
        entity.swapMemento(*m);
        EXPECT_EQ(entity.data(), std::string("beta\0gamma", 10));
    }

    // DmProxyEntity
    {
        DmProxyEntity proxy(QStringLiteral("ext.missing.Thing"), DmProxyFlags::Transform);
        proxy.setDocument(&doc);
        proxy.move(GeVector3d(1.0, 2.0, 0.0));
        auto m = proxy.captureMemento();
        proxy.move(GeVector3d(5.0, 6.0, 0.0));
        proxy.swapMemento(*m);
        EXPECT_NEAR(proxy.transform().tx(), 1.0, kTol);
        EXPECT_NEAR(proxy.transform().ty(), 2.0, kTol);
        proxy.swapMemento(*m);
        EXPECT_NEAR(proxy.transform().tx(), 6.0, kTol);
        EXPECT_NEAR(proxy.transform().ty(), 8.0, kTol);
    }
}

TEST(MementoTest, 表记录5类往返且块定义隔离实体表)
{
    DmDocument doc;

    // DmLayer
    {
        auto* layer = new DmLayer(QStringLiteral("L1"));
        layer->setDocument(&doc);
        layer->setPen(DmPen(DmColor(10, 20, 30), DM::Width05, doc.getLineTypeTable()->getLineTypeByLayer()));
        doc.getLayerTable()->add_direct(layer);
        auto m = layer->captureMemento();
        layer->setName(QStringLiteral("L2"));
        layer->freeze(true);
        layer->lock(true);
        layer->swapMemento(*m);
        EXPECT_EQ(layer->getName(), QStringLiteral("L1"));
        EXPECT_FALSE(layer->isFrozen());
        EXPECT_FALSE(layer->isLocked());
        EXPECT_EQ(layer->getPen().getLineType(), doc.getLineTypeTable()->getLineTypeByLayer());
        layer->swapMemento(*m);
        EXPECT_EQ(layer->getName(), QStringLiteral("L2"));
        EXPECT_TRUE(layer->isFrozen());
        EXPECT_TRUE(layer->isLocked());
    }

    // DmLineType
    {
        auto* lt = new DmLineType(DmLineTypeData(QStringLiteral("MyDash"), QStringLiteral("desc"), QStringLiteral("--"), { 5.0, -2.0 }));
        doc.getLineTypeTable()->add_direct(lt);
        auto m = lt->captureMemento();
        lt->setLineTypeName(QStringLiteral("MyDot"));
        lt->setLineTypePattern({ 0.0, -1.0 });
        lt->swapMemento(*m);
        EXPECT_EQ(lt->getLineTypeName(), QStringLiteral("MyDash"));
        ASSERT_EQ(lt->getLineTypeData().size(), 2u);
        EXPECT_NEAR(lt->getLineTypeData()[0], 5.0, kTol);
        lt->swapMemento(*m);
        EXPECT_EQ(lt->getLineTypeName(), QStringLiteral("MyDot"));
        EXPECT_NEAR(lt->getLineTypeData()[0], 0.0, kTol);
    }

    // DmTextStyle（纯值描述符 + 惰性解析字体）
    {
        auto* ts = new DmTextStyle(QStringLiteral("TS1"));
        ts->setDocument(&doc);
        doc.getTextStyleTable()->add_direct(ts);
        const QString origFile = ts->getDataConstPtr()->sysFontFileName;
        const IDmFont* origResolved = ts->resolvePrimaryFont();
        auto m = ts->captureMemento();
        DmTextStyleData d = ts->getData();
        d.name = QStringLiteral("TS2");
        d.defaultHeight = 9.0;
        d.widthFactor = 1.5;
        ts->setData(d);
        ts->swapMemento(*m);
        EXPECT_EQ(ts->getName(), QStringLiteral("TS1"));
        EXPECT_EQ(ts->getDataConstPtr()->sysFontFileName, origFile);
        EXPECT_EQ(ts->resolvePrimaryFont(), origResolved);
        ts->swapMemento(*m);
        EXPECT_EQ(ts->getName(), QStringLiteral("TS2"));
        EXPECT_NEAR(ts->getDataConstPtr()->defaultHeight, 9.0, kTol);
        EXPECT_NEAR(ts->getDataConstPtr()->widthFactor, 1.5, kTol);

        // 回归 B6：默认兜底样式必须有效且能解析出字体
        DmTextStyle* fallbackStyle = DmTextStyleTable::getDefaultStyle();
        ASSERT_NE(fallbackStyle, nullptr);
        EXPECT_TRUE(fallbackStyle->isValid());
        EXPECT_NE(fallbackStyle->resolvePrimaryFont(), nullptr);
    }

    // DmDimensionStyle
    {
        auto* ds = new DmDimensionStyle(QStringLiteral("DS1"), doc.getTextStyleTable()->getActive());
        ds->setDocument(&doc);
        doc.getDimStyleTable()->add_direct(ds);
        auto m = ds->captureMemento();
        ds->setName(QStringLiteral("DS2"));
        ds->getDataRef().setArrowSize(8.0);
        ds->swapMemento(*m);
        EXPECT_EQ(ds->getName(), QStringLiteral("DS1"));
        EXPECT_NE(ds->getDataConstRef().arrowSize(), 8.0);
        ds->swapMemento(*m);
        EXPECT_EQ(ds->getName(), QStringLiteral("DS2"));
        EXPECT_NEAR(ds->getDataConstRef().arrowSize(), 8.0, kTol);
    }

    // DmBlock（含 DmLine、DmImage，修改元数据不改变块内实体指针地址）
    {
        auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("MetaBlk"), GePoint3d(0.0, 0.0, 0.0), false));
        auto* line = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0));
        auto* img = new DmImage(nullptr, ImageData());
        blk->getEntityTable().add_direct(line);
        blk->getEntityTable().add_direct(img);
        doc.getBlockTable()->add_direct(blk);

        auto m = blk->captureMemento();
        blk->setName(QStringLiteral("MetaBlkRenamed"));
        blk->setBasePoint(GePoint3d(10.0, 20.0, 0.0));
        blk->freeze(true);
        blk->swapMemento(*m);
        EXPECT_EQ(blk->getName(), QStringLiteral("MetaBlk"));
        expectVecNear(blk->getBasePoint(), GePoint3d(0.0, 0.0, 0.0));
        EXPECT_FALSE(blk->isFrozen());
        EXPECT_EQ(blk->getEntityTable().count(), 2);
        EXPECT_EQ(blk->getEntityTable().find(line->getId()), line);
        EXPECT_EQ(blk->getEntityTable().find(img->getId()), img);
        blk->swapMemento(*m);
        EXPECT_EQ(blk->getName(), QStringLiteral("MetaBlkRenamed"));
        expectVecNear(blk->getBasePoint(), GePoint3d(10.0, 20.0, 0.0));
        EXPECT_TRUE(blk->isFrozen());
    }
}

TEST(MementoTest, 样式重命名不断链且保留画笔与扩展属性)
{
    DmDocument doc;
    auto* layer = new DmLayer(QStringLiteral("OrigLayer"));
    layer->setDocument(&doc);
    doc.getLayerTable()->add_direct(layer);

    auto* lt = new DmLineType(DmLineTypeData(QStringLiteral("OrigLT"), {}, {}, { 2.0, -1.0 }));
    doc.getLineTypeTable()->add_direct(lt);

    auto* ts = new DmTextStyle(QStringLiteral("OrigTS"));
    ts->setDocument(&doc);
    doc.getTextStyleTable()->add_direct(ts);

    auto* ds = new DmDimensionStyle(QStringLiteral("OrigDS"), ts);
    ds->setDocument(&doc);
    doc.getDimStyleTable()->add_direct(ds);

    auto* text = new DmText(nullptr, TextData(GePoint3d(0.0, 0.0, 0.0), 2.0, ETextVertMode::kTextBase,
                                              ETextHorzMode::kTextLeft, QStringLiteral("X"), ts, 0.0));
    text->setDocument(&doc);
    text->setLayer(layer);
    text->setPen(DmPen(DmColor(255, 0, 0), DM::Width03, lt));
    text->setUserDefVar(QStringLiteral("k1"), QStringLiteral("v1"));
    doc.modelSpace()->add_direct(text);

    auto mText = text->captureMemento();
    auto mLayer = layer->captureMemento();
    layer->setPen(DmPen(DmColor(1, 2, 3), DM::Width01, lt));
    auto mLayer2 = layer->captureMemento();
    (void)mLayer;

    // 全部重命名
    layer->setName(QStringLiteral("NewLayer"));
    lt->setLineTypeName(QStringLiteral("NewLT"));
    ts->setName(QStringLiteral("NewTS"));
    ds->setName(QStringLiteral("NewDS"));

    // 更改实体为无效画笔、空图层与不同 XData
    text->setLayer(static_cast<DmLayer*>(nullptr));
    text->setPen(DmPen::invalid());
    text->setVisible(false);
    text->setProcessed(true);
    text->setStyle(nullptr);
    text->delUserDefVar(QStringLiteral("k1"));
    text->setUserDefVar(QStringLiteral("k2"), QStringLiteral("v2"));

    // 还原实体后应指向改名后的原对象指针，且可见性与处理标记一并还原
    text->swapMemento(*mText);
    EXPECT_EQ(text->getLayer(false), layer);
    EXPECT_EQ(text->getPen(false).getLineType(), lt);
    EXPECT_TRUE(text->getPen(false).isValid());
    EXPECT_TRUE(text->isVisibleSelf());
    EXPECT_FALSE(text->isProcessed());
    EXPECT_EQ(text->getStyle(), ts);
    EXPECT_EQ(text->getUserDefVar(QStringLiteral("k1")), QStringLiteral("v1"));

    // 重做后应精确保留无效画笔、空图层与可见性/处理标记
    text->swapMemento(*mText);
    EXPECT_EQ(text->getLayer(false), nullptr);
    EXPECT_FALSE(text->getPen(false).isValid());
    EXPECT_FALSE(text->isVisibleSelf());
    EXPECT_TRUE(text->isProcessed());
    EXPECT_EQ(text->getUserDefVar(QStringLiteral("k2")), QStringLiteral("v2"));

    // 正常画笔配空线型 ID（GI 随块）与文档 Continuous ID 往返
    const DmTypedId<DmLineType> continuousId = doc.getLineTypeTable()->continuousId();
    DmLine line(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0));
    line.setDocument(&doc);
    line.setPen(DmPen(DmColor(0, 255, 0), DM::Width00, DmTypedId<DmLineType>{}));
    auto mNullLt = line.captureMemento();
    line.setPen(DmPen(DmColor(0, 0, 255), DM::Width02, continuousId));
    line.swapMemento(*mNullLt);
    EXPECT_TRUE(line.getPen(false).lineTypeId().isNull());
    EXPECT_EQ(line.getPen(false).getLineType(), nullptr);
    EXPECT_TRUE(line.getPen(false).isValid());
    line.swapMemento(*mNullLt);
    EXPECT_EQ(line.getPen(false).lineTypeId(), continuousId);

    // 标注样式重命名后引用不断链
    auto mDs = ds->captureMemento();
    ds->getDataRef().setTextStyle(nullptr);
    ds->swapMemento(*mDs);
    EXPECT_EQ(ds->getDataConstRef().textStyle(), ts);

    // 图层线型引用不断链
    layer->setPen(DmPen(DmColor(9, 9, 9), DM::Width00, doc.getLineTypeTable()->getLineTypeByBlock()));
    layer->swapMemento(*mLayer2);
    EXPECT_EQ(layer->getPen().getLineType(), lt);
}

TEST(MementoTest, 所有权表绑定计数与块表销毁通知)
{
    DmDocument doc;
    RecordingListener listener;
    doc.addListener(&listener);

    // 全部 6 张表 add_direct 后绑定 ownerTable()
    auto* lt = new DmLineType(QStringLiteral("LT_O"));
    doc.getLineTypeTable()->add_direct(lt);
    EXPECT_EQ(lt->ownerTable(), doc.getLineTypeTable());

    auto* layer = new DmLayer(QStringLiteral("L_O"));
    doc.getLayerTable()->add_direct(layer);
    EXPECT_EQ(layer->ownerTable(), doc.getLayerTable());

    auto* ts = new DmTextStyle(QStringLiteral("TS_O"));
    doc.getTextStyleTable()->add_direct(ts);
    EXPECT_EQ(ts->ownerTable(), doc.getTextStyleTable());

    auto* ds = new DmDimensionStyle(QStringLiteral("DS_O"), ts);
    doc.getDimStyleTable()->add_direct(ds);
    EXPECT_EQ(ds->ownerTable(), doc.getDimStyleTable());

    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("BLK_O"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* blkLine = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(2.0, 2.0, 0.0));
    blk->getEntityTable().add_direct(blkLine);
    doc.getBlockTable()->add_direct(blk);
    EXPECT_EQ(blk->ownerTable(), doc.getBlockTable());
    EXPECT_EQ(blkLine->ownerTable(), &blk->getEntityTable());

    // clone / copyInto 后 ownerTable 置空
    std::unique_ptr<DmBlock> clonedBlk(blk->clone());
    EXPECT_EQ(clonedBlk->ownerTable(), nullptr);
    DmDocument otherDoc;
    DmDocumentTransfer transfer(otherDoc, DmDocumentTransfer::Missing::AddDirect);
    std::unique_ptr<DmBlock> copiedBlk(blk->copyInto(transfer));
    EXPECT_EQ(copiedBlk->ownerTable(), nullptr);

    // EntityTable::count() O(1) 与增删撤销一致
    auto* line = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    line->setDocument(&doc);
    EXPECT_EQ(doc.modelSpace()->count(), 0);
    {
        Transaction tx("add", &doc);
        tx.start();
        doc.modelSpace()->add(line);
        tx.commit();
    }
    EXPECT_EQ(doc.modelSpace()->count(), 1);
    EXPECT_EQ(line->ownerTable(), doc.modelSpace());
    doc.undo();
    EXPECT_EQ(doc.modelSpace()->count(), 0);
    doc.redo();
    EXPECT_EQ(doc.modelSpace()->count(), 1);
    {
        Transaction tx("remove", &doc);
        tx.start();
        doc.modelSpace()->remove(line);
        tx.commit();
    }
    EXPECT_EQ(doc.modelSpace()->count(), 0);
    doc.undo();
    EXPECT_EQ(doc.modelSpace()->count(), 1);

    // DmBlockTable::remove_direct() 登记 destroyedBlocks/destroyedEntities 并注销 ID
    const DmObjectId blkId = blk->getId();
    const DmObjectId blkLineId = blkLine->getId();
    const void* rawBlk = blk;
    const void* rawBlkLine = blkLine;
    doc.flushChanges();
    listener.changeSets.clear();
    doc.getBlockTable()->remove_direct(blk);
    doc.flushChanges();
    EXPECT_EQ(doc.findObject(blkId), nullptr);
    EXPECT_EQ(doc.findObject(blkLineId), nullptr);
    ASSERT_FALSE(listener.changeSets.empty());
    const DmChangeSet& cs = listener.changeSets.back();
    EXPECT_NE(std::find(cs.destroyedBlocks.begin(), cs.destroyedBlocks.end(), rawBlk), cs.destroyedBlocks.end());
    EXPECT_NE(std::find(cs.destroyedEntities.begin(), cs.destroyedEntities.end(), rawBlkLine), cs.destroyedEntities.end());

    doc.removeListener(&listener);
}

TEST(MementoTest, 读盘对象登记ID且块编辑期间存盘不毁模型空间)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("block_edit_save.ycd"));

    DmDocument doc;
    auto* modelLine = new DmLine(nullptr, GePoint3d(1.0, 2.0, 0.0), GePoint3d(3.0, 4.0, 0.0));
    modelLine->setDocument(&doc);
    doc.modelSpace()->add_direct(modelLine);
    const DmHandle modelLineHandle = modelLine->getId().handle();

    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("EditBlk"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* blkCircle = new DmCircle(nullptr, CircleData(GePoint3d(5.0, 5.0, 0.0), 2.0));
    blkCircle->setDocument(&doc);
    blk->getEntityTable().add_direct(blkCircle);
    doc.getBlockTable()->add_direct(blk);

    // 进入块编辑期间导出（模拟 Ctrl+S）
    doc.setEditBlock(blk);
    EXPECT_EQ(doc.activeSpace(), &blk->getEntityTable());
    EXPECT_NE(doc.modelSpace(), doc.activeSpace());

    FilterOcdIO io;
    ASSERT_TRUE(io.fileExport(doc, filePath, FilterOcdIO::kExportFormat));

    // 重新导入新文档：模型空间必须完整无损，且 findObject(handle) 可命中
    DmDocument restored;
    FilterOcdIO reader;
    ASSERT_TRUE(reader.fileImport(restored, filePath));
    EXPECT_EQ(restored.modelSpace()->count(), 1);
    DmObject* foundModelLine = restored.findObject(modelLineHandle);
    ASSERT_NE(foundModelLine, nullptr);
    auto* restoredLine = dynamic_cast<DmLine*>(foundModelLine);
    ASSERT_NE(restoredLine, nullptr);
    expectVecNear(restoredLine->getStartpoint(), GePoint3d(1.0, 2.0, 0.0));
    expectVecNear(restoredLine->getEndpoint(), GePoint3d(3.0, 4.0, 0.0));

    // 读盘后的实体支持 Memento 往返
    auto m = restoredLine->captureMemento();
    restoredLine->setStartpoint(GePoint3d(99.0, 88.0, 0.0));
    restoredLine->swapMemento(*m);
    expectVecNear(restoredLine->getStartpoint(), GePoint3d(1.0, 2.0, 0.0));
}

TEST(MementoTest, 关键高危场景经文档事务UndoRedo往返)
{
    DmDocument doc;
    doc.undoManager().setVerifyOverride(true);

    // 1. 阵列块参照经文档事务 Undo/Redo 完整保留 rows/cols/spacing 与属性文本
    auto* arrBlock = new DmBlock(&doc, DmBlockData(QStringLiteral("ArrBlk"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* arrLine = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(2.0, 0.0, 0.0));
    arrLine->setDocument(&doc);
    arrLine->setLayer(QStringLiteral("0"));
    arrBlock->getEntityTable().add_direct(arrLine);
    doc.getBlockTable()->add_direct(arrBlock);

    DmBlockReferenceData arrData(QStringLiteral("ArrBlk"), GePoint3d(1.0, 2.0, 0.0), GeVector3d(1.5, 2.0, 1.0),
                                 0.25, 4, 3, GeVector3d(10.0, 20.0, 0.0), doc.getBlockTable());
    auto* arrRef = new DmBlockReference(nullptr, arrData);
    arrRef->setDocument(&doc);
    arrRef->setLayer(QStringLiteral("0"));
    TextData attrTextData(GePoint3d(0.0, 0.0, 0.0), 2.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                          QStringLiteral("ATTR_INIT"), doc.getTextStyleTable()->getActive(), 0.0);
    auto* attr = new DmAttribute(arrRef, attrTextData, AttributeData(QStringLiteral("TAG")));
    attr->setDocument(&doc);
    arrRef->addAttributes({ attr });
    doc.modelSpace()->add_direct(arrRef);

    {
        Transaction tx("ModifyArrayRef", &doc);
        tx.start();
        tx.modify(arrRef);
        arrRef->setRows(1);
        arrRef->setCols(1);
        arrRef->setSpacing(GeVector3d(0.0, 0.0, 0.0));
        arrRef->getAttributes().front()->setText(QStringLiteral("ATTR_MOD"));
        arrRef->update();
        tx.commit();
    }
    EXPECT_EQ(arrRef->getRows(), 1);
    EXPECT_EQ(arrRef->getCols(), 1);
    EXPECT_EQ(arrRef->getAttributes().front()->getText(), QStringLiteral("ATTR_MOD"));

    doc.undo();
    EXPECT_EQ(arrRef->getRows(), 3);
    EXPECT_EQ(arrRef->getCols(), 4);
    expectVecNear(arrRef->getSpacing(), GeVector3d(10.0, 20.0, 0.0));
    EXPECT_NEAR(arrRef->getAngle(), 0.25, kTol);
    ASSERT_EQ(arrRef->getAttributes().size(), 1u);
    EXPECT_EQ(arrRef->getAttributes().front()->getText(), QStringLiteral("ATTR_INIT"));

    doc.redo();
    EXPECT_EQ(arrRef->getRows(), 1);
    EXPECT_EQ(arrRef->getCols(), 1);
    expectVecNear(arrRef->getSpacing(), GeVector3d(0.0, 0.0, 0.0));
    EXPECT_EQ(arrRef->getAttributes().front()->getText(), QStringLiteral("ATTR_MOD"));

    // 2. 图层/线型/文字样式/标注样式重命名后，修改并撤销引用实体不断链
    auto* customLayer = new DmLayer(QStringLiteral("LayerOld"));
    customLayer->setDocument(&doc);
    doc.getLayerTable()->add_direct(customLayer);

    auto* customLt = new DmLineType(DmLineTypeData(QStringLiteral("LtOld"), {}, {}, { 3.0, -1.5 }));
    doc.getLineTypeTable()->add_direct(customLt);

    auto* customTs = new DmTextStyle(QStringLiteral("TsOld"));
    customTs->setDocument(&doc);
    doc.getTextStyleTable()->add_direct(customTs);

    auto* customDs = new DmDimensionStyle(QStringLiteral("DsOld"), customTs);
    customDs->setDocument(&doc);
    doc.getDimStyleTable()->add_direct(customDs);

    auto* otherLayer = new DmLayer(QStringLiteral("LayerOther"));
    otherLayer->setDocument(&doc);
    doc.getLayerTable()->add_direct(otherLayer);

    auto* otherTs = new DmTextStyle(QStringLiteral("TsOther"));
    otherTs->setDocument(&doc);
    doc.getTextStyleTable()->add_direct(otherTs);

    auto* otherDs = new DmDimensionStyle(QStringLiteral("DsOther"), otherTs);
    otherDs->setDocument(&doc);
    doc.getDimStyleTable()->add_direct(otherDs);

    auto* textEnt = new DmText(nullptr, TextData(GePoint3d(0.0, 0.0, 0.0), 2.5, ETextVertMode::kTextBase,
                                                 ETextHorzMode::kTextLeft, QStringLiteral("Ref"), customTs, 0.0));
    textEnt->setDocument(&doc);
    textEnt->setLayer(customLayer);
    textEnt->setPen(DmPen(DmColor(200, 100, 50), DM::Width03, customLt));
    textEnt->update();
    doc.modelSpace()->add_direct(textEnt);

    const DmDimensionData dimData(GePoint3d(0.0, 5.0, 0.0), GePoint3d(5.0, 5.0, 0.0),
                                  EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter,
                                  1.0, QStringLiteral("<>"), 0.0, customDs);
    auto* dimEnt = new DmDimLinear(nullptr, dimData, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    dimEnt->setDocument(&doc);
    dimEnt->setLayer(customLayer);
    dimEnt->setPen(DmPen(DmColor(50, 150, 200), DM::Width02, customLt));
    dimEnt->update();
    doc.modelSpace()->add_direct(dimEnt);

    // 事务 1：重命名全部 4 个表记录
    {
        Transaction tx("RenameStyles", &doc);
        tx.start();
        tx.modify(customLayer);
        customLayer->setName(QStringLiteral("LayerRenamed"));
        tx.modify(customLt);
        customLt->setLineTypeName(QStringLiteral("LtRenamed"));
        tx.modify(customTs);
        customTs->setName(QStringLiteral("TsRenamed"));
        tx.modify(customDs);
        customDs->setName(QStringLiteral("DsRenamed"));
        tx.commit();
    }

    // 事务 2：更改实体引用
    {
        Transaction tx("ChangeRefs", &doc);
        tx.start();
        tx.modify(textEnt);
        textEnt->setLayer(otherLayer);
        textEnt->setPen(DmPen(DmColor(1, 2, 3), DM::Width00, nullptr));
        textEnt->setStyle(otherTs);
        tx.modify(dimEnt);
        dimEnt->setLayer(otherLayer);
        dimEnt->setPen(DmPen(DmColor(4, 5, 6), DM::Width00, nullptr));
        dimEnt->setStyle(otherDs);
        tx.commit();
    }

    // Undo 事务 2：仍应指向改名后的原对象指针
    doc.undo();
    EXPECT_EQ(textEnt->getLayer(false), customLayer);
    EXPECT_EQ(textEnt->getLayer(false)->getName(), QStringLiteral("LayerRenamed"));
    EXPECT_EQ(textEnt->getPen(false).getLineType(), customLt);
    EXPECT_EQ(textEnt->getPen(false).getLineType()->getLineTypeName(), QStringLiteral("LtRenamed"));
    EXPECT_EQ(textEnt->getStyle(), customTs);
    EXPECT_EQ(textEnt->getStyle()->getName(), QStringLiteral("TsRenamed"));
    EXPECT_EQ(dimEnt->getLayer(false), customLayer);
    EXPECT_EQ(dimEnt->getPen(false).getLineType(), customLt);
    EXPECT_EQ(dimEnt->getStyle(), customDs);
    EXPECT_EQ(dimEnt->getStyle()->getName(), QStringLiteral("DsRenamed"));

    // Redo 事务 2：对称恢复
    doc.redo();
    EXPECT_EQ(textEnt->getLayer(false), otherLayer);
    EXPECT_EQ(textEnt->getPen(false).getLineType(), nullptr);
    EXPECT_EQ(textEnt->getStyle(), otherTs);
    EXPECT_EQ(dimEnt->getLayer(false), otherLayer);
    EXPECT_EQ(dimEnt->getPen(false).getLineType(), nullptr);
    EXPECT_EQ(dimEnt->getStyle(), otherDs);

    // 3. DmBlock 元数据经事务修改与 Undo/Redo，严格隔离 m_entityTable
    auto* isoBlk = new DmBlock(&doc, DmBlockData(QStringLiteral("IsoBlk"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* isoLine = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0));
    auto* isoImg = new DmImage(nullptr, ImageData());
    isoLine->setDocument(&doc);
    isoImg->setDocument(&doc);
    isoBlk->getEntityTable().add_direct(isoLine);
    isoBlk->getEntityTable().add_direct(isoImg);
    doc.getBlockTable()->add_direct(isoBlk);
    const DmObjectId isoLineId = isoLine->getId();
    const DmObjectId isoImgId = isoImg->getId();

    {
        Transaction tx("ModifyBlockMeta", &doc);
        tx.start();
        tx.modify(isoBlk);
        isoBlk->setName(QStringLiteral("IsoBlkRenamed"));
        isoBlk->setBasePoint(GePoint3d(12.0, 34.0, 0.0));
        isoBlk->freeze(true);
        tx.commit();
    }
    doc.undo();
    EXPECT_EQ(isoBlk->getName(), QStringLiteral("IsoBlk"));
    expectVecNear(isoBlk->getBasePoint(), GePoint3d(0.0, 0.0, 0.0));
    EXPECT_FALSE(isoBlk->isFrozen());
    EXPECT_EQ(isoBlk->getEntityTable().count(), 2);
    EXPECT_EQ(isoBlk->getEntityTable().find(isoLineId), isoLine);
    EXPECT_EQ(isoBlk->getEntityTable().find(isoImgId), isoImg);

    doc.redo();
    EXPECT_EQ(isoBlk->getName(), QStringLiteral("IsoBlkRenamed"));
    expectVecNear(isoBlk->getBasePoint(), GePoint3d(12.0, 34.0, 0.0));
    EXPECT_TRUE(isoBlk->isFrozen());
    EXPECT_EQ(isoBlk->getEntityTable().count(), 2);
    EXPECT_EQ(isoBlk->getEntityTable().find(isoLineId), isoLine);
    EXPECT_EQ(isoBlk->getEntityTable().find(isoImgId), isoImg);

    // 4. DmImage 经事务 Undo/Redo 不重新读取磁盘，保持同一图像缓冲
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("tx_image.png"));
    QImage src(4, 4, QImage::Format_ARGB32_Premultiplied);
    src.fill(0xFF445566);
    ASSERT_TRUE(src.save(filePath));

    ImageData idata(1, GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 0.0, 0.0), GeVector3d(0.0, 1.0, 0.0),
                    GeVector3d(4.0, 4.0, 0.0), filePath.toStdString(), 50, 50, 0);
    auto* imgEnt = new DmImage(nullptr, idata);
    imgEnt->setDocument(&doc);
    imgEnt->setLayer(QStringLiteral("0"));
    doc.modelSpace()->add_direct(imgEnt);
    const QImage* originalBuffer = imgEnt->image();
    ASSERT_NE(originalBuffer, nullptr);
    ASSERT_FALSE(originalBuffer->isNull());
    ASSERT_TRUE(QFile::remove(filePath));

    {
        Transaction tx("MoveImage", &doc);
        tx.start();
        tx.modify(imgEnt);
        imgEnt->move(GeVector3d(7.0, 9.0, 0.0));
        imgEnt->update();
        tx.commit();
    }
    expectVecNear(imgEnt->getInsertionPoint(), GePoint3d(7.0, 9.0, 0.0));
    EXPECT_EQ(imgEnt->image(), originalBuffer);

    doc.undo();
    expectVecNear(imgEnt->getInsertionPoint(), GePoint3d(0.0, 0.0, 0.0));
    EXPECT_EQ(imgEnt->image(), originalBuffer);

    doc.redo();
    expectVecNear(imgEnt->getInsertionPoint(), GePoint3d(7.0, 9.0, 0.0));
    EXPECT_EQ(imgEnt->image(), originalBuffer);

    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}
