/// @file OcdSampleDocument.h
/// @brief 整文档读写用例共用的样本文档与文件工具
///
/// 分层重组 S0 在 tests/persistence/test_persistence_document.cpp 里建立；S4c 把存盘策略从
/// DmDocument 移到 Application 的 DocumentFileService，相应用例搬到 tests/interaction，
/// 两处共用这份样本，于是移到这里，内容不变。样本含全部一等实体、块定义与块引用（含属性）、
/// 多个图层、线型、文字样式与标注样式。

#ifndef YICAD_TEST_OCD_SAMPLE_DOCUMENT_H
#define YICAD_TEST_OCD_SAMPLE_DOCUMENT_H

#include <gtest/gtest.h>

#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <QByteArray>
#include <QFile>
#include <QString>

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
#include "DmDimAligned.h"
#include "DmDimAngular.h"
#include "DmDimDiametric.h"
#include "DmDimLinear.h"
#include "DmDimRadial.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmEllipse.h"
#include "DmEntityGroup.h"
#include "DmHatch.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmMText.h"
#include "DmPen.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmRay.h"
#include "DmRegion.h"
#include "DmSolid.h"
#include "DmSpline.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DmXline.h"
#include "EllipseData.h"
#include "EntityTable.h"
#include "FilterOcdIO.h"
#include "HatchData.h"
#include "MTextData.h"
#include "MinizipNgArchive.h"
#include "PointData.h"
#include "PolylineData.h"
#include "RayData.h"
#include "RegionData.h"
#include "SolidData.h"
#include "SplineData.h"
#include "TextData.h"
#include "XLineData.h"

namespace yicad_test
{
inline constexpr double kPi = 3.14159265358979323846;
/// 导出格式名，与 FilterOcdIO::kExportFormat 相同
inline const QString kOcdFormat = QString::fromLatin1(FilterOcdIO::kExportFormat);

// 样本文档里的名字。图层、块、属性与文字用中文，顺带覆盖 UTF-8 的读写。
inline const QString kLayerOutline = QStringLiteral("轮廓");
inline const QString kLayerHidden = QStringLiteral("隐藏线");
inline const QString kLineTypeName = QStringLiteral("DASHDOT_S0");
inline const QString kLineTypeDesp = QStringLiteral("Dash dot (S0) __ . __");
inline const QString kTextStyleName = QStringLiteral("工程字");
inline const QString kDimStyleName = QStringLiteral("机械");
inline const QString kBlockName = QStringLiteral("螺栓");
inline const QString kAttributeTag = QStringLiteral("规格");
inline const QString kAttributeValue = QStringLiteral("M12");
inline const QString kTextValue = QStringLiteral("单行文字 Text 123");
inline const QString kMTextValue = QStringLiteral("多行文字");

/// @brief 按图层取画笔（新实体的默认画笔）：线型为文档线型表里的 ByLayer 记录
inline DmPen byLayerPen(DmDocument& doc)
{
    return DmPen(DmColor::byLayer(), DM::WidthByLayer, doc.getLineTypeTable()->getLineTypeByLayer());
}

/// @brief 设好文档、图层与画笔，更新后直接放进实体表（不经事务）
template <typename T>
T* addTo(EntityTable& table, DmDocument& doc, T* entity, DmLayer* layer, const DmPen& pen)
{
    entity->setDocument(&doc);
    entity->setLayer(layer);
    entity->setPen(pen);
    entity->update();
    entity->calculateBorders();
    EXPECT_TRUE(table.add_direct(entity));
    return entity;
}

/// @brief 同上，画笔随层
template <typename T>
T* addTo(EntityTable& table, DmDocument& doc, T* entity, DmLayer* layer)
{
    return addTo(table, doc, entity, layer, byLayerPen(doc));
}

/// @brief 样本文档里各类实体的数量（模型空间）；按函数延迟构造，避免静态初始化早于类型注册
inline std::map<Type, int> modelSpaceCounts()
{
    return {
        {DmLine::getClassTypeId(), 1},         {DmCircle::getClassTypeId(), 1},       {DmArc::getClassTypeId(), 1},
        {DmEllipse::getClassTypeId(), 1},      {DmPoint::getClassTypeId(), 1},        {DmRay::getClassTypeId(), 1},
        {DmXline::getClassTypeId(), 1},        {DmSolid::getClassTypeId(), 1},        {DmPolyline::getClassTypeId(), 1},
        {DmSpline::getClassTypeId(), 1},       {DmText::getClassTypeId(), 1},         {DmMText::getClassTypeId(), 1},
        {DmDimLinear::getClassTypeId(), 1},    {DmDimAligned::getClassTypeId(), 1},   {DmDimAngular::getClassTypeId(), 1},
        {DmDimRadial::getClassTypeId(), 1},    {DmDimDiametric::getClassTypeId(), 1}, {DmLeader::getClassTypeId(), 1},
        {DmHatch::getClassTypeId(), 1},        {DmBlockReference::getClassTypeId(), 1},
    };
}

/// @brief 构造样本文档
///
/// 表：自定义线型 kLineTypeName；图层 "0"、kLayerOutline（红色、自定义线型、当前图层）、
/// kLayerHidden（冻结、锁定、不打印）；文字样式 kTextStyleName 与标注样式 kDimStyleName，
/// 两者都设为当前样式；当前线型保持默认的 ByLayer。
/// 块 kBlockName：一个圆、一条直线、一个属性定义；模型空间一个块引用带一个属性值。
/// 其余模型空间实体见 modelSpaceCounts()。
inline void buildSample(DmDocument& doc)
{
    // 线型
    auto* lineType = new DmLineType(kLineTypeName);
    lineType->setDocument(&doc);
    lineType->setLineTypeDesp(kLineTypeDesp);
    lineType->setLineTypeData(std::vector<double>{0.5, -0.25, 0.0, -0.25});
    ASSERT_TRUE(doc.getLineTypeTable()->add_direct(lineType));

    // 图层
    DmLayer* layer0 = doc.getLayerTable()->find(QStringLiteral("0"));
    ASSERT_NE(layer0, nullptr);

    auto* outline = new DmLayer();
    outline->setDocument(&doc);
    outline->setData(DmLayerData(kLayerOutline, DmPen(DmColor(255, 0, 0), DM::Width09, lineType), false, false));
    ASSERT_TRUE(doc.getLayerTable()->add_direct(outline));

    auto* hidden = new DmLayer();
    hidden->setDocument(&doc);
    DmLayerData hiddenData(kLayerHidden, DmPen(DmColor(0, 128, 255), DM::Width05, doc.getLineTypeTable()->continuousId()), true,
                           true);
    hiddenData.print = false;
    hidden->setData(hiddenData);
    ASSERT_TRUE(doc.getLayerTable()->add_direct(hidden));
    doc.getLayerTable()->activate_direct(outline);

    // 文字样式：以 Standard 为模板，改高度与宽度因子
    DmTextStyle* standardText = doc.getTextStyleTable()->find(QStringLiteral("Standard"));
    ASSERT_NE(standardText, nullptr);
    auto* textStyle = new DmTextStyle(*standardText, kTextStyleName);
    DmTextStyleData textStyleData = textStyle->getData();
    textStyleData.defaultHeight = 3.5;
    textStyleData.widthFactor = 0.7;
    textStyle->setData(textStyleData);
    textStyle->setDocument(&doc);
    ASSERT_TRUE(doc.getTextStyleTable()->add_direct(textStyle));
    doc.getTextStyleTable()->activate_direct(textStyle);

    // 标注样式
    auto* dimStyle = new DmDimensionStyle(kDimStyleName, textStyle);
    dimStyle->setDocument(&doc);
    dimStyle->getDataRef().setArrowSize(3.0);
    dimStyle->getDataRef().setTextHeight(3.5);
    ASSERT_TRUE(doc.getDimStyleTable()->add_direct(dimStyle));
    doc.getDimStyleTable()->activate_direct(dimStyle);

    // 块定义：圆、直线、属性定义
    auto* block = new DmBlock(&doc, DmBlockData(kBlockName, GePoint3d::kOrigin, false));
    doc.handleTable().bindNew(&doc, block);
    doc.getBlockTable()->add_direct(block);
    EntityTable& blockTable = block->getEntityTable();
    addTo(blockTable, doc, new DmCircle(nullptr, CircleData(GePoint3d::kOrigin, 5.0)), layer0);
    addTo(blockTable, doc, new DmLine(GePoint3d(-5.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0)), layer0);
    TextData attDefText(GePoint3d(0.0, -8.0, 0.0), 2.5, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                        QStringLiteral("M10"), textStyle, 0.0, EUpdateMode::NoUpdate);
    addTo(blockTable, doc,
          new DmAttributeDefinition(nullptr, attDefText,
                                    AttributeDefinitionData(kAttributeTag, QStringLiteral("输入规格"))),
          layer0);

    EntityTable& model = *doc.modelSpace();

    // 基本曲线
    addTo(model, doc, new DmLine(GePoint3d(1.5, -2.25, 0.0), GePoint3d(30.75, 41.125, 0.0)), outline,
          DmPen(DmColor(0, 255, 0), DM::Width07, lineType));
    addTo(model, doc, new DmCircle(nullptr, CircleData(GePoint3d(12.0, -34.5, 0.0), 6.125)), outline);
    addTo(model, doc,
          new DmArc(nullptr, ArcData(GePoint3d(3.0, 4.0, 0.0), GeVector3d::kZAxis, 7.5, 0.25, 2.75)), outline);
    addTo(model, doc,
          new DmEllipse(nullptr,
                        EllipseData(GePoint3d(1.0, 2.0, 0.0), GeVector3d(8.0, 0.0, 0.0), GeVector3d::kZAxis, 0.5, true,
                                    0.0, 2.0 * kPi)),
          layer0);
    addTo(model, doc, new DmPoint(nullptr, PointData(GePoint3d(-7.0, 9.0, 0.0))), layer0);
    addTo(model, doc, new DmRay(nullptr, RayData(GePoint3d(0.0, 100.0, 0.0), GeVector3d(1.0, 0.0, 0.0))), hidden);
    addTo(model, doc, new DmXline(nullptr, XLineData(GePoint3d(0.0, -100.0, 0.0), GeVector3d(0.0, 1.0, 0.0))), hidden);
    addTo(model, doc,
          new DmSolid(nullptr, SolidData({GePoint3d(50.0, 0.0, 0.0), GePoint3d(60.0, 0.0, 0.0), GePoint3d(55.0, 8.0, 0.0)})),
          layer0);

    // 多段线：四个顶点，第二段带凸度，闭合
    std::vector<double> widths(8, 0.0);
    addTo(model, doc,
          new DmPolyline(nullptr,
                         PolylineData({GePoint3d(0.0, 0.0, 0.0), GePoint3d(20.0, 0.0, 0.0), GePoint3d(20.0, 10.0, 0.0),
                                       GePoint3d(0.0, 10.0, 0.0)},
                                      {0.0, 0.5, 0.0, 0.0}, widths, true)),
          outline);

    // 三次样条：四个控制点，钳位节点向量
    SplineData splineData(3, false, ESplineType::eControlPoints);
    splineData.setControlPoints({GePoint3d(0.0, 50.0, 0.0), GePoint3d(10.0, 60.0, 0.0), GePoint3d(20.0, 40.0, 0.0),
                                 GePoint3d(30.0, 50.0, 0.0)});
    splineData.setKnots({0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0});
    addTo(model, doc, new DmSpline(nullptr, splineData), layer0);

    // 文字
    addTo(model, doc,
          new DmText(nullptr, TextData(GePoint3d(40.0, 40.0, 0.0), 3.5, ETextVertMode::kTextBase,
                                       ETextHorzMode::kTextLeft, kTextValue, textStyle, 0.0,
                                       EUpdateMode::NoUpdate)),
          layer0);
    addTo(model, doc,
          new DmMText(nullptr, MTextData(GePoint3d(40.0, 60.0, 0.0), 2.5, EMTextVertMode::kTextTop,
                                         EMTextHorzMode::kTextLeft, 2.5 * 1.6, 50.0, kMTextValue, textStyle, 0.0,
                                         EUpdateMode::NoUpdate)),
          layer0);

    // 五种标注
    auto dimCommon = [dimStyle](const GePoint3d& definitionPoint, const GePoint3d& textPos) {
        return DmDimensionData(definitionPoint, std::optional<GePoint3d>(textPos), EMTextVertMode::kTextVertMid,
                               EMTextHorzMode::kTextCenter, 1.0, QString(), 0.0, dimStyle);
    };
    addTo(model, doc,
          new DmDimLinear(nullptr, dimCommon(GePoint3d(20.0, -10.0, 0.0), GePoint3d(10.0, -10.0, 0.0)),
                          DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(20.0, 0.0, 0.0))),
          layer0);
    addTo(model, doc,
          new DmDimAligned(nullptr, dimCommon(GePoint3d(24.0, 13.0, 0.0), GePoint3d(17.0, 16.0, 0.0)),
                           DmDimAlignedData(GePoint3d(0.0, 10.0, 0.0), GePoint3d(20.0, 10.0, 0.0))),
          layer0);
    addTo(model, doc,
          new DmDimAngular(nullptr, dimCommon(GePoint3d(0.0, 0.0, 0.0), GePoint3d(6.0, 3.0, 0.0)),
                           DmDimAngularData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0), GePoint3d(0.0, 0.0, 0.0),
                                            GePoint3d(0.0, 10.0, 0.0), GePoint3d(5.0, 5.0, 0.0))),
          layer0);
    addTo(model, doc,
          new DmDimRadial(nullptr, dimCommon(GePoint3d(12.0, -34.5, 0.0), GePoint3d(15.0, -30.0, 0.0)),
                          DmDimRadialData(GePoint3d(18.125, -34.5, 0.0), 5.0)),
          layer0);
    addTo(model, doc,
          new DmDimDiametric(nullptr, dimCommon(GePoint3d(5.875, -34.5, 0.0), GePoint3d(12.0, -34.5, 0.0)),
                             DmDimDiametricData(GePoint3d(18.125, -34.5, 0.0), 5.0)),
          layer0);

    // 引线
    addTo(model, doc,
          new DmLeader(nullptr, DmLeaderData(dimStyle, {GePoint3d(70.0, 0.0, 0.0), GePoint3d(80.0, 10.0, 0.0),
                                                        GePoint3d(90.0, 10.0, 0.0)})),
          layer0);

    // 实心填充：一个矩形外环
    auto boundary = std::make_shared<DmEntityGroup>(true);
    std::vector<double> hatchWidths(8, 0.0);
    auto* edge = new DmPolyline(nullptr,
                                PolylineData({GePoint3d(100.0, 0.0, 0.0), GePoint3d(120.0, 0.0, 0.0), GePoint3d(120.0, 15.0, 0.0),
                                              GePoint3d(100.0, 15.0, 0.0)},
                                             {0.0, 0.0, 0.0, 0.0}, hatchWidths, true));
    boundary->addEntity(edge);
    HatchData hatchData(true, 1.0, 0.0, std::wstring(L"SOLID"));
    hatchData.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(boundary, {})));
    addTo(model, doc, new DmHatch(nullptr, hatchData), outline);

    // 块引用与属性值
    auto* insert = new DmBlockReference(nullptr,
                                        DmBlockReferenceData(kBlockName, GePoint3d(100.0, 50.0, 0.0), GeVector3d(2.0, 2.0, 1.0),
                                                             0.5, 1, 1, GeVector3d::kZero, doc.getBlockTable(),
                                                             DM::NoUpdate));
    insert->setBlock(block);
    auto* attribute = new DmAttribute(nullptr,
                                      TextData(GePoint3d(100.0, 34.0, 0.0), 2.5, ETextVertMode::kTextBase,
                                               ETextHorzMode::kTextLeft, kAttributeValue, textStyle, 0.0,
                                               EUpdateMode::NoUpdate),
                                      AttributeData(kAttributeTag));
    attribute->setDocument(&doc);
    attribute->setLayer(layer0);
    attribute->setPen(byLayerPen(doc));
    attribute->update();
    insert->addAttributes({attribute});
    addTo(model, doc, insert, outline);
}

/// @brief 取实体表里第一个指定类型的实体
template <typename T>
T* first(const EntityTable& table, Type type)
{
    for (DmEntity* e : table)
    {
        if (e->getTypeId() == type)
        {
            return static_cast<T*>(e);
        }
    }
    return nullptr;
}

/// @brief 写一个文件，内容为 bytes
inline bool writeBytes(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    return file.write(bytes) == bytes.size();
}

inline QByteArray readBytes(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/// @brief 压缩包里的一个条目
struct ArchiveEntry
{
    std::string name;
    std::string data;
};

/// @brief 按 Archive.h 的约定（先 nextEntry() 再读）逐个读出压缩包的条目
inline std::vector<ArchiveEntry> readArchive(const QString& path)
{
    std::vector<ArchiveEntry> entries;
    MinizipNgArchiveReader archive(QFile::encodeName(path).toStdString());
    while (archive.nextEntry())
    {
        std::string data((std::istreambuf_iterator<char>(archive.stream())), std::istreambuf_iterator<char>());
        entries.push_back({archive.entryName(), std::move(data)});
    }
    return entries;
}

}  // namespace yicad_test

#endif  // YICAD_TEST_OCD_SAMPLE_DOCUMENT_H
