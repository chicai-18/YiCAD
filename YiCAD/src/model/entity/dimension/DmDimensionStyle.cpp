/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */


/// @file DmDimensionStyle.cpp
/// @brief DmDimensionStyle 标注样式类的实现

#include "DmDimensionStyle.h"
#include "DmEntityGroup.h"
#include "Math2d.h"
#include "DmText.h"
#include "DmLine.h"
#include "DmTextStyle.h"
#include "DmPolyline.h"
#include "DmDimAligned.h"
#include "DmDimAngular.h"
#include "DmDimDiametric.h"
#include "DmDimLinear.h"
#include "DmDimRadial.h"
#include "DmLeader.h"
#include "DmArc.h"
#include "DmCircle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmMemento.h"
#include "IDmFiler.h"
#include <cassert>

DIM_FUNCS_IMPLEMENT(DmDimensionStyleData)

TYPESYSTEM_SOURCE(DmDimensionStyle, DmSymbolTableRecord, 0)

namespace
{
using DmDimensionStyleMemento = DmDataMemento<DmObjectBaseState, DmDimensionStyleData>;

/// @brief 查找文档的 Continuous 线型强类型 ID
DmTypedId<DmLineType> findContinuousLineTypeId(DmDocument* doc)
{
	if (doc)
	{
		if (DmLineTypeTable* table = doc->getLineTypeTable())
		{
			return table->continuousId();
		}
	}
	return DmTypedId<DmLineType>{};
}
}  // namespace

std::unique_ptr<IDmMemento> DmDimensionStyle::captureMemento() const
{
	return std::make_unique<DmDimensionStyleMemento>(
		captureObjectBase(),
		m_styleData);
}

void DmDimensionStyle::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmDimensionStyleMemento*>(&memento);
	assert(m != nullptr);
	if (!m)
	{
		return;
	}

	swapObjectBase(m->base);
	std::swap(m_styleData, m->data);
	notifyOwnerNameChanged();
	bumpRevision();
}

DmDimensionStyleData::DmDimensionStyleData(const DmDimensionData* dimData)
{
	setLineData(dimData->lineDataConstRef());
	setArrowData(dimData->arrowDataConstRef());
	setTextData(dimData->textDataConstRef());
	setUnitData(dimData->unitDataConstRef());
}

void DmDimensionStyle::setDocument(DmDocument* pDoc)
{
	DmSymbolTableRecord::setDocument(pDoc);
	if (pDoc && pDoc->getLineTypeTable())
	{
		m_styleData.lineDataRef().fillUnsetLineTypes(pDoc->getLineTypeTable()->byLayerId());
	}
}

DmDimensionStyle::DmDimensionStyle(const QString& name, DmTypedId<DmTextStyle> textStyleId)
{
	m_styleData.name = name;
	m_styleData.setTextStyleId(textStyleId);
	m_pDocument = nullptr;
}

DmDimensionStyle::DmDimensionStyle(const QString& name, DmTextStyle* pTextStyle)
{
	m_styleData.name = name;
	m_styleData.setTextStyle(pTextStyle);
	m_pDocument = nullptr;
}

DmDimensionStyle::DmDimensionStyle(const DmDimensionStyleData& data)
{
	m_styleData = data;
	m_pDocument = nullptr;
}

DmDimensionStyle::DmDimensionStyle(const DmDimensionStyle& style)
	: DmSymbolTableRecord(style)
{
	m_styleData = style.m_styleData;
	m_pDocument = nullptr;
}

DmDimensionStyle::DmDimensionStyle(const DmDimensionStyle& temp, const QString& name)
	: DmSymbolTableRecord(temp)
{
	m_styleData = temp.m_styleData;
	m_styleData.name = name;
	m_pDocument = nullptr;
}

QString DmDimensionStyle::name() const
{
	return m_styleData.name;
}

void DmDimensionStyle::setName(const QString& name)
{
	m_styleData.name = name;
	notifyOwnerNameChanged();
}

void DmDimensionStyle::updateData(const DmDimensionStyleData& data)
{
	m_styleData = data;
	notifyOwnerNameChanged();
}

bool DmDimensionStyle::canArrow1Mirror() const
{
	return canArrowMirror(m_styleData.firstArrow());
}
bool DmDimensionStyle::canArrow2Mirror() const
{
	return canArrowMirror(m_styleData.secondArrow());
}

double DmDimensionStyle::getArrow1CutDistance() const
{
	return getArrowCutDistance(m_styleData.firstArrow());
}

double DmDimensionStyle::getArrow2CutDistance() const
{
	return getArrowCutDistance(m_styleData.secondArrow());
}

double DmDimensionStyle::getLeaderArrowCutDistance() const
{
	return getArrowCutDistance(m_styleData.leaderArrow());
}

QString DmDimensionStyle::getArrowBlockName(DM::ArrowType arrowType)
{
	QString blkName;
	switch (arrowType)
	{
	case DM::ArrowType::ClosedFilled:
		blkName = "_ClosedFilled";
		break;
	case DM::ArrowType::ClosedBlank:
		blkName = "_ClosedBlank";
		break;
	case DM::ArrowType::Closed:
		blkName = "_Closed";
		break;
	case DM::ArrowType::Dot:
		blkName = "_Dot";
		break;
	case DM::ArrowType::ArchitecturalTick:
		blkName = "_ArchitecturalTick";
		break;
	case DM::ArrowType::Oblique:
		blkName = "_Oblique";
		break;
	case DM::ArrowType::Open:
		blkName = "_Open";
		break;
	case DM::ArrowType::OriginIndicator:
		blkName = "_OriginIndicator";
		break;
	case DM::ArrowType::OriginIndicator2:
		blkName = "_OriginIndicator2";
		break;
	case DM::ArrowType::RightAngle:
		blkName = "_RightAngle";
		break;
	case DM::ArrowType::Open30:
		blkName = "_Open30";
		break;
	case DM::ArrowType::DotSmall:
		blkName = "_DotSmall";
		break;
	case DM::ArrowType::DotBlank:
		blkName = "_DotBlank";
		break;
	case DM::ArrowType::DotSmallBlank:
		blkName = "_DotSmallBlank";
		break;
	case DM::ArrowType::Box:
		blkName = "_Box";
		break;
	case DM::ArrowType::BoxFilled:
		blkName = "_BoxFilled";
		break;
	case DM::ArrowType::DatumTriangle:
		blkName = "_DatumTriangle";
		break;
	case DM::ArrowType::DatumTriangleFilled:
		blkName = "_DatumTriangleFilled";
		break;
	case DM::ArrowType::Integral:
		blkName = "_Integral";
		break;
	case DM::ArrowType::None:
		blkName = "_None";
		break;
	case DM::ArrowType::UserArrow:
		//todo
		break;
	default:
		break;
	}
	return blkName;
}

double DmDimensionStyle::getValidTextHeight() const
{
	if (m_styleData.textHeight() == 0.0)
	{
		return DEFAULT_TEXT_HEIGHT;
	}
	return m_styleData.textHeight();
}

void DmDimensionStyle::getText(const double& value, DmDimension* owner, Type entityType, DmEntityGroup& outGroup) const
{
	getText(m_styleData, value, owner, entityType, outGroup);
}

void DmDimensionStyle::getText(const DmDimensionStyleData& styleData, const double& value, DmDimension* owner, Type entityType, DmEntityGroup& outGroup)
{
	if (entityType == DmDimAligned::getClassTypeId()
		|| entityType == DmDimLinear::getClassTypeId()
		|| entityType == DmDimRadial::getClassTypeId()
		|| entityType == DmDimDiametric::getClassTypeId())
	{
		//长度标注
		getTextForLinear(styleData, value, owner, entityType, outGroup);
	}
	else if (entityType == DmDimAngular::getClassTypeId())
	{
		//角度标注文字
		getTextForAngular(styleData, value, owner, entityType, outGroup);
	}
}

void DmDimensionStyle::getText(const QString& label, DmDimension* owner, DmEntityGroup& outGroup) const
{
	getText(m_styleData, label, owner, outGroup);
}

void DmDimensionStyle::getText(const DmDimensionStyleData& styleData, const QString& label, DmDimension* owner, DmEntityGroup& outGroup)
{
	outGroup.clear();
	GePoint3d intersectionPt = GePoint3d::kOrigin;
	DmDocument* doc = owner ? owner->getDocument() : nullptr;
	DmLayer* layer = owner ? owner->getLayer() : nullptr;
	DmPen textLinePen(styleData.textColor(), DM::Width00, findContinuousLineTypeId(doc));
	TextData textData(intersectionPt, styleData.textHeight(), ETextVertMode::kTextBase, ETextHorzMode::kTextLeft, label, styleData.textStyleId(), 0.0);
	DmText* text = new DmText(nullptr, textData);
	text->setLayer(layer);
	text->setPen(textLinePen);
	text->update();
	outGroup.addEntity(text);
}

QString DmDimensionStyle::getFormatString(const double value, Type entityType) const
{
	return getFormatString(m_styleData, value, entityType);
}

QString DmDimensionStyle::getFormatString(const DmDimensionStyleData& styleData, const double value, Type entityType)
{
	std::vector<QString> strs;
	if (entityType == DmDimAligned::getClassTypeId()
		|| entityType == DmDimLinear::getClassTypeId()
		|| entityType == DmDimRadial::getClassTypeId()
		|| entityType == DmDimDiametric::getClassTypeId())
	{
		//长度标注
		strs = getFormatStrsForLinear(styleData, value, entityType);
	}
	else if (entityType == DmDimAngular::getClassTypeId())
	{
		//角度标注文字
		strs = getFormatStrsForAngular(styleData, value, entityType);
	}
	QStringList list(strs.begin(), strs.end());
	return list.join("");
}

void DmDimensionStyle::getPreview(DmEntityGroup* previewContainer) const
{
		              /*
					  * 微软雅黑字体查看下面形状
					  * P1--------------------P2
					  * |								  |
					  * |				  ____     	  |P3---------------------P4
					  * |				/		 \											   \
					  * |			  | 		P0   |		(r1)    							      \
					  * |P7    		\ ____ /													\	
					  * \                                                                            \
					  *    \      (r2)                                                                \
					  *       \----_____P6......................................................................\ P5    
					  */
	GePoint3d basePt = GePoint3d::kOrigin;
	double s = m_styleData.textHeight() * 1.025;
	double r1 = 3.0 * s;
	double r2 = 4.0 * s;
	GePoint3d p0 = basePt + GeVector3d(r2, r2, 0.0);
	GePoint3d p6 = basePt + GeVector3d(r2, 0.0, 0.0);
	GePoint3d p7 = basePt + GeVector3d(0.0, r2, 0.0);
	GePoint3d p1 = p7 + GeVector3d(0.0, 6.0 * s, 0.0);
	GePoint3d p2 = p1 + GeVector3d(5.0 * s, 0.0, 0.0);
	GePoint3d p3 = p2 - GeVector3d(0.0, s, 0.0);
	GePoint3d p4 = p3 + GeVector3d(5.0 * s, 0.0, 0.0);
	GePoint3d p5 = p6 + GeVector3d(15.0 * s, 0.0, 0.0);

	previewContainer->clear();
	DmLine* line1 = new DmLine(nullptr, p1, p2);
	previewContainer->addEntity(line1);
	DmLine* line2 = new DmLine(nullptr, p2, p3);
	previewContainer->addEntity(line2);
	DmLine* line3 = new DmLine(nullptr, p3, p4);
	previewContainer->addEntity(line3);
	DmLine* line4 = new DmLine(nullptr, p4, p5);
	previewContainer->addEntity(line4);
	DmLine* line5 = new DmLine(nullptr, p5, p6);
	previewContainer->addEntity(line5);
	DmArc* arc = new DmArc(nullptr, ArcData(p0, GeVector3d::kZAxis, r2, M_PI, 3.0 * M_PI_2));
    previewContainer->addEntity(arc);
	DmLine* line6 = new DmLine(nullptr, p7, p1);
	previewContainer->addEntity(line6);
	DmCircle* circle = new DmCircle(nullptr, CircleData(p0, r1));
	previewContainer->addEntity(circle);

	DmLayer* layer = getDocument()->getLayerTable()->getActive();
	DmPen pen = getDocument()->getActivePen();
	double offset = 2.0 * s;
	DmDimensionData dd1(p1 + GeVector3d(0.0, 1.0, 0.0) * offset, std::nullopt, EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter, 0.0, "", 0.0, const_cast<DmDimensionStyle*>(this));
	DmDimAlignedData ed1(p1, p2);
	DmDimAligned* pDimAlign1 = new DmDimAligned(nullptr, dd1, ed1);
    pDimAlign1->setDocument(m_pDocument);
	pDimAlign1->setLayer(layer);
	pDimAlign1->setPen(pen);
	previewContainer->addEntity(pDimAlign1);
	pDimAlign1->update();

	DmDimensionData dd2(p4 + (p5 - p4).normalized().rotateBy(M_PI_2) * offset, std::nullopt, EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter, 0.0, "", 0.0, const_cast<DmDimensionStyle*>(this));
	DmDimAlignedData ed2(p4, p5);
	DmDimAligned* pDimAlign2 = new DmDimAligned(nullptr, dd2, ed2);
    pDimAlign2->setDocument(m_pDocument);
	pDimAlign2->setLayer(layer);
	pDimAlign2->setPen(pen);
	previewContainer->addEntity(pDimAlign2);
	pDimAlign2->update();

	DmDimensionData dd3(p6, std::nullopt, EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter, 0.0, "", 0.0, const_cast<DmDimensionStyle*>(this));
	DmDimAngularData ed3(p5, p4, p5, p6, p5 + GeVector3d(-8.0 * s, 1.0 * s, 0.0));
	DmDimAngular* pDimAngular = new DmDimAngular(nullptr, dd3, ed3);
    pDimAngular->setDocument(m_pDocument);
	pDimAngular->setLayer(layer);
	pDimAngular->setPen(pen);
	previewContainer->addEntity(pDimAngular);
	pDimAngular->update();

	DmDimensionData dd4(p0, std::nullopt, EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter, 0.0, "", 0.0, const_cast<DmDimensionStyle*>(this));
	DmDimRadialData ed4(p0 - GeVector3d(1.0, 1.0, 0.0).normalized() * r2, 2.0 * s);
	DmDimRadial* pDimRadial = new DmDimRadial(nullptr, dd4, ed4);
    pDimRadial->setDocument(m_pDocument);
	pDimRadial->setLayer(layer);
	pDimRadial->setPen(pen);
	previewContainer->addEntity(pDimRadial);
	pDimRadial->update();

	DmDimensionData dd5(p7 + (p1 - p7).normalized().rotateBy(M_PI_2) * offset, std::nullopt, EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter, 0.0, "", 0.0, const_cast<DmDimensionStyle*>(this));
	DmDimAlignedData ed5(p7, p1);
	DmDimAligned* pDimAlign7 = new DmDimAligned(nullptr, dd5, ed5);
    pDimAlign7->setDocument(m_pDocument);
	pDimAlign7->setLayer(layer);
	pDimAlign7->setPen(pen);
	previewContainer->addEntity(pDimAlign7);
	pDimAlign7->update();
}

DM::ArrowType DmDimensionStyle::stringToArrow(const std::string& arrowName)
{
	//参考AutoCAD系统变量"DIMBLK"
	std::map< std::string, DM::ArrowType> map{
		{"", DM::ArrowType::ClosedFilled},
		{"_CLOSED", DM::ArrowType::Closed},
		{"_CLOSEDBLANK", DM::ArrowType::ClosedBlank},
		{"_DOT", DM::ArrowType::Dot},
		{"_ARCHTICK", DM::ArrowType::ArchitecturalTick},
		{"_OBLIQUE", DM::ArrowType::Oblique},
		{"_OPEN", DM::ArrowType::Open},
		{"_ORIGIN", DM::ArrowType::OriginIndicator},
		{"_ORIGIN2", DM::ArrowType::OriginIndicator2},
		{"_OPEN90", DM::ArrowType::RightAngle},
		{"_OPEN30", DM::ArrowType::Open30},
		{"_DOTSMALL", DM::ArrowType::DotSmall},
		{"_DOTBLANK", DM::ArrowType::DotBlank},
		{"_SMALL", DM::ArrowType::DotSmallBlank},
		{"_BOXBLANK", DM::ArrowType::Box},
		{"_BOXFILLED", DM::ArrowType::BoxFilled},
		{"_DATUMBLANK", DM::ArrowType::DatumTriangle},
		{"_DATUMFILLED", DM::ArrowType::DatumTriangleFilled},
		{"_INTEGRAL", DM::ArrowType::Integral},
		{"_NONE", DM::ArrowType::None},
	};
	std::string arrowNameUpper(arrowName.size(), 0);
	std::transform(arrowName.begin(), arrowName.end(), arrowNameUpper.begin(), std::bind(&std::toupper<char>, std::placeholders::_1, std::locale()));  //此转换不支持中文，但是此处没有中文，所以没事
	auto it = map.find(arrowNameUpper);
	if (it != map.end())
	{
		return it->second;
	}
	else
	{
		return DM::ArrowType::ClosedFilled;
	}
}

void DmDimensionStyle::filerOutDimVars(IDmFiler& filer,
                                       const DmDimensionStyleLineData& line,
                                       const DmDimensionStyleArrowData& arrow,
                                       const DmDimensionStyleTextData& text,
                                       const DmDimensionStyleUnitData& unit)
{
    // 线
    filer.writeColor(line.dimLineColor);
    filer.writeInt32(static_cast<std::int32_t>(line.dimLineWidth));
    filer.writeHardPointerId(line.dimLineTypeId);
    filer.writeBool(line.hideDimLine1);
    filer.writeBool(line.hideDimLine2);
    filer.writeColor(line.boundLineColor);
    filer.writeInt32(static_cast<std::int32_t>(line.boundLineWidth));
    filer.writeHardPointerId(line.boundLineTypeId);
    filer.writeBool(line.hideBoundLine1);
    filer.writeBool(line.hideBoundLine2);
    filer.writeDouble(line.extendDimLine);
    filer.writeDouble(line.startPtOffset);
    filer.writeBool(line.isFixedBoundLineLength);
    filer.writeDouble(line.fixedBoundLineLength);

    // 箭头
    filer.writeInt32(static_cast<std::int32_t>(arrow.firstArrow));
    filer.writeInt32(static_cast<std::int32_t>(arrow.secondArrow));
    filer.writeInt32(static_cast<std::int32_t>(arrow.leaderArrow));
    filer.writeDouble(arrow.arrowSize);

    // 文字
    filer.writeHardPointerId(text.textStyleId);
    filer.writeColor(text.textColor);
    filer.writeColor(text.textFillColor);
    filer.writeDouble(text.textHeight);
    filer.writeDouble(text.fractionHeightScale);
    filer.writeBool(text.isDrawTextBoundary);
    filer.writeInt32(static_cast<std::int32_t>(text.textVerticalPos));
    filer.writeInt32(static_cast<std::int32_t>(text.textHorizontalPos));
    filer.writeInt32(static_cast<std::int32_t>(text.viewDirection));
    filer.writeDouble(text.offsetFromDimLine);

    // 单位
    filer.writeInt32(static_cast<std::int32_t>(unit.unitFormat));
    filer.writeInt32(static_cast<std::int32_t>(unit.precision));
    filer.writeInt32(static_cast<std::int32_t>(unit.fractionFormat));
    filer.writeInt32(static_cast<std::int32_t>(unit.decimalSaparator));
    filer.writeDouble(unit.roundOff);
    filer.writeQString(unit.prefix);
    filer.writeQString(unit.postfix);
    filer.writeDouble(unit.mesureUnitFactor);
    filer.writeBool(unit.resetPrefix);
    filer.writeBool(unit.resetPostfix);
    filer.writeInt32(static_cast<std::int32_t>(unit.angleUnitFormat));
    filer.writeInt32(static_cast<std::int32_t>(unit.anglePrecision));
    filer.writeBool(unit.resetAnglePrefix);
    filer.writeBool(unit.resetAnglePostfix);
}

void DmDimensionStyle::filerInDimVars(IDmFiler& filer,
                                      DmDimensionStyleLineData& line,
                                      DmDimensionStyleArrowData& arrow,
                                      DmDimensionStyleTextData& text,
                                      DmDimensionStyleUnitData& unit)
{
    // 线
    line.dimLineColor = filer.readColor();
    line.dimLineWidth = static_cast<DM::LineWidth>(filer.readInt32());
    line.dimLineTypeId = filer.readHardPointerTypedId<DmLineType>();
    line.hideDimLine1 = filer.readBool();
    line.hideDimLine2 = filer.readBool();
    line.boundLineColor = filer.readColor();
    line.boundLineWidth = static_cast<DM::LineWidth>(filer.readInt32());
    line.boundLineTypeId = filer.readHardPointerTypedId<DmLineType>();
    line.hideBoundLine1 = filer.readBool();
    line.hideBoundLine2 = filer.readBool();
    line.extendDimLine = filer.readDouble();
    line.startPtOffset = filer.readDouble();
    line.isFixedBoundLineLength = filer.readBool();
    line.fixedBoundLineLength = filer.readDouble();

    // 箭头
    arrow.firstArrow = static_cast<DM::ArrowType>(filer.readInt32());
    arrow.secondArrow = static_cast<DM::ArrowType>(filer.readInt32());
    arrow.leaderArrow = static_cast<DM::ArrowType>(filer.readInt32());
    arrow.arrowSize = filer.readDouble();

    // 文字
    text.textStyleId = filer.readHardPointerTypedId<DmTextStyle>();
    text.textColor = filer.readColor();
    text.textFillColor = filer.readColor();
    text.textHeight = filer.readDouble();
    text.fractionHeightScale = filer.readDouble();
    text.isDrawTextBoundary = filer.readBool();
    text.textVerticalPos = static_cast<DmDimensionStyleTextData::TextVerticalPos>(filer.readInt32());
    text.textHorizontalPos = static_cast<DmDimensionStyleTextData::TextHorizontalPos>(filer.readInt32());
    text.viewDirection = static_cast<DmDimensionStyleTextData::ViewDirection>(filer.readInt32());
    text.offsetFromDimLine = filer.readDouble();

    // 单位
    unit.unitFormat = static_cast<DmDimensionStyleUnitData::UnitFormat>(filer.readInt32());
    unit.precision = static_cast<DmDimensionStyleUnitData::Precision>(filer.readInt32());
    unit.fractionFormat = static_cast<DmDimensionStyleUnitData::FractionFormat>(filer.readInt32());
    unit.decimalSaparator = static_cast<DmDimensionStyleUnitData::DecimalSaparator>(filer.readInt32());
    unit.roundOff = filer.readDouble();
    unit.prefix = filer.readQString();
    unit.postfix = filer.readQString();
    unit.mesureUnitFactor = filer.readDouble();
    unit.resetPrefix = filer.readBool();
    unit.resetPostfix = filer.readBool();
    unit.angleUnitFormat = static_cast<DmDimensionStyleUnitData::AngleUnitFormat>(filer.readInt32());
    unit.anglePrecision = static_cast<DmDimensionStyleUnitData::Precision>(filer.readInt32());
    unit.resetAnglePrefix = filer.readBool();
    unit.resetAnglePostfix = filer.readBool();
}

void DmDimensionStyle::filerOut(IDmFiler& filer) const
{
    DmSymbolTableRecord::filerOut(filer);
    filerOutDimVars(filer,
                    m_styleData.lineDataConstRef(),
                    m_styleData.arrowDataConstRef(),
                    m_styleData.textDataConstRef(),
                    m_styleData.unitDataConstRef());
}

void DmDimensionStyle::filerIn(IDmFiler& filer)
{
    DmSymbolTableRecord::filerIn(filer);
    DmDimensionStyleData data;
    data.name = m_styleData.name;
    filerInDimVars(filer,
                   data.lineDataRef(),
                   data.arrowDataRef(),
                   data.textDataRef(),
                   data.unitDataRef());
    this->updateData(data);
}

void DmDimensionStyle::getTextForLinear(const DmDimensionStyleData& styleData, const double value, DmDimension* owner, Type entityType, DmEntityGroup& outGroup)
{
	outGroup.clear();
	std::vector<QString> strs = getFormatStrsForLinear(styleData, value, entityType);
	createTextForStrs(styleData, owner, outGroup, strs);
}

void DmDimensionStyle::getTextForAngular(const DmDimensionStyleData& styleData, const double value, DmDimension* owner, Type entityType, DmEntityGroup& outGroup)
{
	outGroup.clear();
	std::vector<QString> strs = getFormatStrsForAngular(styleData, value, entityType);
	createTextForStrs(styleData, owner, outGroup, strs);
}

std::vector<QString> DmDimensionStyle::getFormatStrsForAngular(const DmDimensionStyleData& styleData, const double rad, Type entityType)
{
	std::vector<QString> strs;
	QString valueStr;
	double dGradian;
	DmDimensionStyleUnitData::AngleUnitFormat angleUnitFormat = styleData.angleUnitFormat();
	switch (angleUnitFormat)
	{
	default:
	case DmDimensionStyleUnitData::AngleUnitFormat::DecimalDegree:
		valueStr = QString::number(Math2d::rad2deg(rad), 'f', static_cast<int>(styleData.anglePrecision()));	//保留后续的0
		break;
	case DmDimensionStyleUnitData::AngleUnitFormat::DMS:
		valueStr = getStrForDMS(styleData,rad);
		break;
	case DmDimensionStyleUnitData::AngleUnitFormat::Gradians:
		dGradian = rad / (2 * M_PI) * 400.0;	//2PI==400（百分度）
		valueStr = QString::number(dGradian, 'f', static_cast<int>(styleData.anglePrecision()));	
		break;
	case DmDimensionStyleUnitData::AngleUnitFormat::Radians:
		valueStr = QString::number(rad, 'f', static_cast<int>(styleData.anglePrecision()));	
		break;
	}

	//消零处理
	if (angleUnitFormat != DmDimensionStyleUnitData::AngleUnitFormat::DMS)
	{
		if (styleData.resetAnglePostfix())	//后续消零
		{
			valueStr = getTrimEndZero(valueStr);
		}
		if (styleData.resetAnglePrefix())	//前导消零
		{
			if (valueStr.startsWith("0") && valueStr.contains("."))
			{
				valueStr = valueStr.right(valueStr.length() - valueStr.indexOf("."));
			}
		}
	}

	//小数点替换
	if (angleUnitFormat != DmDimensionStyleUnitData::AngleUnitFormat::DMS)
	{
		valueStr.replace(".", getDecimalSaparatorStr(styleData));	//小数分隔符
	}
	strs.push_back(valueStr);

	//添加前后缀
	addPrePostfix(styleData,strs, entityType);
	return strs;
}

std::vector<QString> DmDimensionStyle::getFormatStrsForLinear(const DmDimensionStyleData& styleData, const double value, Type entityType)
{
	//获得文字（可能包含分数）
	const double measureVal = styleData.mesureUnitFactor() * value;
	double roundOffVal = Math2d::round(measureVal, styleData.roundOff());
	std::vector<QString> strs;
	QString valueStr;
	switch (styleData.unitFormat())
	{
	case DmDimensionStyleUnitData::UnitFormat::Architectural:
		//todo
		valueStr = QString::number(roundOffVal, 'E', static_cast<int>(styleData.precision()));
		strs.push_back(valueStr);
		break;
	case DmDimensionStyleUnitData::UnitFormat::Engineer:
		//todo
		valueStr = QString::number(roundOffVal, 'E', static_cast<int>(styleData.precision()));
		strs.push_back(valueStr);
		break;
	case DmDimensionStyleUnitData::UnitFormat::Fraction:
		strs = getTextStringOfFraction(styleData,roundOffVal);
		break;
	case DmDimensionStyleUnitData::UnitFormat::Science:
		valueStr = QString::number(roundOffVal, 'E', static_cast<int>(styleData.precision()));
		strs.push_back(valueStr);
		break;
	case DmDimensionStyleUnitData::UnitFormat::Decimal:
	case DmDimensionStyleUnitData::UnitFormat::Windows:
		valueStr = QString::number(roundOffVal, 'f', static_cast<int>(styleData.precision()));	//保留后续的0
		if (styleData.resetPostfix())	//后续消零
		{
			valueStr = getTrimEndZero(valueStr);
		}
		if (styleData.resetPrefix())	//前导消零
		{
			if (valueStr.startsWith("0") && valueStr.contains("."))
			{
				valueStr = valueStr.right(valueStr.length() - valueStr.indexOf("."));
			}
		}
		valueStr.replace(".", getDecimalSaparatorStr(styleData));	//小数分隔符
		strs.push_back(valueStr);
	default:
		break;
	}

	addPrePostfix(styleData,strs, entityType);

	return strs;
}

void DmDimensionStyle::addPrePostfix(const DmDimensionStyleData& styleData, std::vector<QString>& strs, Type entityType)
{
	//添加前缀
	if (!styleData.prefix().isEmpty())
	{
		strs.insert(strs.begin(), styleData.prefix());
	}
	else
	{
		//对于半径标注，前缀为空，加上R
		if (entityType == DmDimRadial::getClassTypeId())
		{
			strs.insert(strs.begin(), "R");
		}
		//对于直径标注，前缀为空，加上%%c
		else if (entityType == DmDimDiametric::getClassTypeId())
		{
			strs.insert(strs.begin(), "%%c");
		}
	}

	//添加后缀
	if (!styleData.postfix().isEmpty())
	{
		strs.emplace_back(styleData.postfix());
	}
	else
	{
		//对于角度标注，后缀为空，根据单位类型加上后缀
		if (entityType == DmDimAngular::getClassTypeId())
		{
			//十进制度数
			if (styleData.angleUnitFormat() == DmDimensionStyleUnitData::AngleUnitFormat::DecimalDegree)
			{
				strs.emplace_back("%%d");
			}
			//百分度
			else if (styleData.angleUnitFormat() == DmDimensionStyleUnitData::AngleUnitFormat::Gradians)
			{
				strs.emplace_back("g");
			}
			//弧度
			else if (styleData.angleUnitFormat() == DmDimensionStyleUnitData::AngleUnitFormat::Radians)
			{
				strs.emplace_back("r");
			}
		}
	}
}

QString DmDimensionStyle::getStrForDMS(const DmDimensionStyleData& styleData, const double rad)
{
	//弧度转度
	double dDegree = Math2d::rad2deg(rad);
	int nDegree = (int)dDegree;	//强转舍去小数
	double decimal = dDegree - nDegree;
	double dMinute = decimal * 60.0;
	int nMinute = (int)dMinute;
	double dSecond = (dMinute - nMinute) * 60.0;
	const  QString cDegree = "%%d";
	const QString cMinute = "'";
	const QString cSecond = "\"";
	QString valStr;
	DmDimensionStyleUnitData::Precision pre = styleData.anglePrecision();
	switch (pre)
	{
	case DmDimensionStyleUnitData::Precision::Bit0:	//0d
		valStr = QString::number(round(dDegree), 'f', 0) + cDegree;
		break;
	case DmDimensionStyleUnitData::Precision::Bit1:	//0d00'
	case DmDimensionStyleUnitData::Precision::Bit2:
			//todo
		valStr = QString("%1%2%3%4").arg(nDegree).arg(cDegree).arg(QString::number(round(dMinute), 'f', 0)).arg(cMinute);
		break;
	case DmDimensionStyleUnitData::Precision::Bit3:	//0d00'00"
	case DmDimensionStyleUnitData::Precision::Bit4:
		//todo
		valStr = QString::asprintf("%d%s%d%s%s%s", nDegree, cDegree.toStdString().c_str(), nMinute, cMinute.toStdString().c_str(), QString::number(round(dSecond), 'f', 0).toStdString().c_str(), cSecond.toStdString().c_str());
		break;
	case DmDimensionStyleUnitData::Precision::Bit5:	//0d00'00.0"
		//todo
		valStr = QString("%1%2%3%4%5%6").arg(nDegree).arg(cDegree).arg(QString::number(round(dMinute), 'f', 0)).arg(cMinute).arg(QString::number(round(dSecond), 'f', 1)).arg(cSecond);
		//valStr = QString::asprintf("%d%s%d%s%s%s", nDegree, cDegree, nMinute, cMinute, QString::number(round(dSecond), 'f', 1), cSecond);
		break;
	case DmDimensionStyleUnitData::Precision::Bit6:	//0d00'00.00"
		//todo
		valStr = QString("%1%2%3%4%5%6").arg(nDegree).arg(cDegree).arg(QString::number(round(dMinute), 'f', 0)).arg(cMinute).arg(QString::number(round(dSecond), 'f', 2)).arg(cSecond);
		//valStr = QString::asprintf("%d%s%d%s%s%s", nDegree, cDegree, nMinute, cMinute, QString::number(round(dSecond), 'f', 2), cSecond);
		break;
	case DmDimensionStyleUnitData::Precision::Bit7:	//0d00'00.000"
		//todo
		valStr = QString("%1%2%3%4%5%6").arg(nDegree).arg(cDegree).arg(QString::number(round(dMinute), 'f', 0)).arg(cMinute).arg(QString::number(round(dSecond), 'f', 3)).arg(cSecond);
		//valStr = QString::asprintf("%d%s%d%s%s%s", nDegree, cDegree, nMinute, cMinute, QString::number(round(dSecond), 'f', 3), cSecond);
		break;
	case DmDimensionStyleUnitData::Precision::Bit8:	//0d00'00.0000"
		//todo
		valStr = QString("%1%2%3%4%5%6").arg(nDegree).arg(cDegree).arg(QString::number(round(dMinute), 'f', 0)).arg(cMinute).arg(QString::number(round(dSecond), 'f', 4)).arg(cSecond);
		//valStr = QString::asprintf("%d%s%d%s%s%s", nDegree, cDegree, nMinute, cMinute, QString::number(round(dSecond), 'f', 4), cSecond);
		break;
	default:
		break;
	}
	return valStr;
}

std::vector<QString> DmDimensionStyle::getTextStringOfFraction(const DmDimensionStyleData& styleData, const double value)
{
	std::vector<QString> strs;

	//添加整数部分
	double floorVal = floor(value);	//向下取整
	QString integralStr = QString::number(floorVal, 'f', 0);
	strs.emplace_back(integralStr);
	double decimal = value - floorVal;
	int deno = getPrecisionDenominator(styleData);
	if (deno == 0)
	{
		//没有分数
		return strs;
	}

	//添加分数
	double precision = 1.0 / (double)getPrecisionDenominator(styleData);
	double nd = decimal / precision;
	double n = round(nd);
	int ni = static_cast<int>(n);
	QString frac = QString("%1/%2").arg(ni).arg(deno);
	strs.emplace_back(frac);
	return strs;
}

QString DmDimensionStyle::getTrimEndZero(const QString& valueStr)
{
	//不是小数则返回
	const int idx = valueStr.lastIndexOf(".");
	if (idx == -1)
		return valueStr;

	//获得最后非0字符索引
	int endIdx = valueStr.size() - 1;
	for (int i = valueStr.size() - 1; i >= idx; i--)
	{
		if (valueStr.at(i) != "0")
		{
			endIdx = i;
			break;
		}
	}

	//获得去掉结尾0的字符串
	QString res = valueStr.left(endIdx + 1);
	if (res.endsWith("."))	//点在最后面，去掉之
	{
		res = valueStr.left(idx);
	}
	return res;
}

int DmDimensionStyle::getPrecisionDenominator(const DmDimensionStyleData& styleData)
{ 
	int denominator = 0;
	switch (styleData.precision())
	{
	case DmDimensionStyleUnitData::Precision::Bit0:
		denominator = 0;
		break;
	case DmDimensionStyleUnitData::Precision::Bit1:
		denominator = 2;
		break;
	case DmDimensionStyleUnitData::Precision::Bit2:
		denominator = 4;
		break;
	case DmDimensionStyleUnitData::Precision::Bit3:
		denominator = 8;
		break;
	case DmDimensionStyleUnitData::Precision::Bit4:
		denominator = 16;
		break;
	case DmDimensionStyleUnitData::Precision::Bit5:
		denominator = 32;
		break;
	case DmDimensionStyleUnitData::Precision::Bit6:
		denominator = 64;
		break;
	case DmDimensionStyleUnitData::Precision::Bit7:
		denominator = 128;
		break;
	case DmDimensionStyleUnitData::Precision::Bit8:
		denominator = 256;
		break;
	default:
		break;
	}
	return denominator;
}

QString DmDimensionStyle::getDecimalSaparatorStr(const DmDimensionStyleData& styleData)
{
	QString separator(".");
	switch (styleData.decimalSaparator())
	{
	case DmDimensionStyleUnitData::DecimalSaparator::Dot:
		separator = ".";
		break;
	case DmDimensionStyleUnitData::DecimalSaparator::Comma:
		separator = ",";
		break;
	case DmDimensionStyleUnitData::DecimalSaparator::Space:
		separator = " ";
		break;
	default:
		break;
	}
	return separator;
}

void DmDimensionStyle::createTextForStrs(const DmDimensionStyleData& styleData, DmDimension* owner, DmEntityGroup& outGroup, const std::vector<QString>& strs)
{
	GePoint3d intersectionPt = GePoint3d::kOrigin;
	const GePoint3d originIntersectionPt = intersectionPt;
	double letterSpace = styleData.textHeight() * 0.1;
	DmDocument* doc = owner ? owner->getDocument() : nullptr;
	DmLayer* layer = owner ? owner->getLayer() : nullptr;
	DmPen textLinePen(styleData.textColor(), DM::Width00, findContinuousLineTypeId(doc));
	for (auto& str : strs)
	{
		bool normalDraw = true;	//“非分数”及“非堆叠分数”按一般文字处理
		if (str.contains("/"))
		{
			//分数
			int idx = str.indexOf("/");
			QString num1 = str.left(idx);
			QString num2 = str.right(str.length() - idx - 1);
			if (styleData.fractionFormat() == DmDimensionStyleUnitData::FractionFormat::Diagonal)
			{
				//对角
				//分子
				double textHeight = styleData.fractionHeightScale() * styleData.textHeight();
				TextData textData1(GePoint3d(intersectionPt.x, textHeight, 0.0), textHeight, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft, num1, styleData.textStyle(), 0.0);
				DmText* text1 = new DmText(nullptr, textData1);
				text1->setLayer(layer);
				text1->setPen(textLinePen);
				text1->update();
				outGroup.addEntity(text1);
				intersectionPt.x += text1->getUsedTextWidth();
				//斜线
				GePoint3d p1(intersectionPt.x - 0.25 * textHeight, intersectionPt.y, 0.0);
				GePoint3d p2(intersectionPt.x + 0.25 * textHeight, textHeight * 2.0, 0.0);
				DmLine* line = new DmLine(nullptr, p1, p2);
				line->setLayer(layer);
				line->setPen(textLinePen);
				outGroup.addEntity(line);
				intersectionPt.x += 0.25 * textHeight;
				//分母
				TextData textData2(GePoint3d(intersectionPt.x, intersectionPt.y, 0.0), textHeight, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft, num2, styleData.textStyle(), 0.0);
				DmText* text2 = new DmText(nullptr, textData2);
				text2->setLayer(layer);
				text2->setPen(textLinePen);
				text2->update();
				outGroup.addEntity(text2);
				intersectionPt.x += text2->getUsedTextWidth() + letterSpace;
				normalDraw = false;
			}
			else if (styleData.fractionFormat() == DmDimensionStyleUnitData::FractionFormat::Horizontal)
			{
				//水平
				//分母
				double textHeight = styleData.fractionHeightScale() * styleData.textHeight();
				TextData textData2(GePoint3d(intersectionPt.x, intersectionPt.y, 0.0), textHeight, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft, num2, styleData.textStyle(), 0.0);
				DmText* text2 = new DmText(nullptr, textData2);
				text2->setLayer(layer);
				text2->setPen(textLinePen);
				text2->update();
				outGroup.addEntity(text2);
				//斜线
				GePoint3d p1(intersectionPt.x, intersectionPt.y + textHeight * 1.1, 0.0);
				GePoint3d p2(intersectionPt.x + text2->getUsedTextWidth(), intersectionPt.y + textHeight * 1.1, 0.0);
				DmLine* line = new DmLine(nullptr, p1, p2);
				line->setLayer(layer);
				line->setPen(textLinePen);
				outGroup.addEntity(line);
				//分子
				TextData textData1(GePoint3d(intersectionPt.x + text2->getUsedTextWidth() / 2.0, textHeight * 1.2, 0.0), textHeight, ETextVertMode::kTextBase, ETextHorzMode::kTextCenter, num1, styleData.textStyle(), 0.0);
				DmText* text1 = new DmText(nullptr, textData1);
				text1->setLayer(layer);
				text1->setPen(textLinePen);
				text1->update();
				outGroup.addEntity(text1);
				intersectionPt.x += text2->getUsedTextWidth() + letterSpace;
				normalDraw = false;
			}
			else
			{
				//非堆叠按正常处理（补些空白）
				intersectionPt.x += letterSpace * 5.0;
			}
		}
		if (normalDraw)
		{
			TextData textData(intersectionPt, styleData.textHeight(), ETextVertMode::kTextBase, ETextHorzMode::kTextLeft, str, styleData.textStyle(), 0.0);
			DmText* text = new DmText(nullptr, textData);
			text->setLayer(layer);
			text->setPen(textLinePen);
			text->update();
			outGroup.addEntity(text);
			intersectionPt.x += text->getUsedTextWidth() + letterSpace;
		}
	}

	//按需要添加包围框
	if (styleData.isDrawTextBoundary())
	{
		double offset = 0.1 * styleData.textHeight();
		outGroup.move(GeVector3d(0.0, offset, 0.0));
		const GePoint3d grpMax = outGroup.boundingBox().maxPoint();
		GePoint3d lb = originIntersectionPt + GeVector3d(-offset, -offset, 0.0);
		GePoint3d rb = originIntersectionPt + GeVector3d(grpMax.x + offset, -offset, 0.0);
		GePoint3d rt = originIntersectionPt + GeVector3d(grpMax.x + offset, grpMax.y + offset, 0.0);
		GePoint3d lt = originIntersectionPt + GeVector3d(-offset, grpMax.y + offset, 0.0);
		DmPolyline* poly = new DmPolyline(nullptr, PolylineData());
		poly->setLayer(layer);
		poly->setPen(textLinePen);
		auto pts = { lb, rb, rt, lt };
		for (auto& pt : pts)
		{
			poly->appendVertex(pt);
		}
		poly->setClosed(true);
		poly->update();
		outGroup.addEntity(poly);
	}
	outGroup.calculateBorders();

	//将文字整体移动，保证最低位置为0
	double offsetY = -outGroup.boundingBox().minPoint().y;
	outGroup.move(GeVector3d(0.0, offsetY, 0.0));
}

bool DmDimensionStyle::canArrowMirror(DM::ArrowType arrowType)
{
	if (arrowType == DM::ArrowType::Integral || arrowType == DM::ArrowType::ArchitecturalTick || arrowType == DM::ArrowType::Oblique)
	{
		return false;
	}
	else
	{
		return true;
	}
}

double DmDimensionStyle::getArrowCutDistance(DM::ArrowType arrowType)
{
	double cutDist = 0.0;
	switch (arrowType)
	{
	case DM::ArrowType::ClosedFilled:
		cutDist = 0.0;
		break;
	case DM::ArrowType::ClosedBlank:
		cutDist = 1.0;
		break;
	case DM::ArrowType::Closed:
		cutDist = 0.0;
		break;
	case DM::ArrowType::Dot:
		cutDist = 0.0;
		break;
	case DM::ArrowType::ArchitecturalTick:
		cutDist = 0.0;
		break;
	case DM::ArrowType::Oblique:
		cutDist = 0.0;
		break;
	case DM::ArrowType::Open:
		cutDist = 0.0;
		break;
	case DM::ArrowType::OriginIndicator:
		cutDist = 0.0;
		break;
	case DM::ArrowType::OriginIndicator2:
		cutDist = 0.5;
		break;
	case DM::ArrowType::RightAngle:
		cutDist = 0.0;
		break;
	case DM::ArrowType::Open30:
		cutDist = 0.0;
		break;
	case DM::ArrowType::DotSmall:
		cutDist = 0.0;
		break;
	case DM::ArrowType::DotBlank:
		cutDist = 0.5;
		break;
	case DM::ArrowType::DotSmallBlank:
		cutDist = 0.0;
		break;
	case DM::ArrowType::Box:
		cutDist = 0.5;
		break;
	case DM::ArrowType::BoxFilled:
		cutDist = 0.0;
		break;
	case DM::ArrowType::DatumTriangle:
		cutDist = 1.0;
		break;
	case DM::ArrowType::DatumTriangleFilled:
		cutDist = 0.0;
		break;
	case DM::ArrowType::Integral:
		cutDist = 0.0;
		break;
	case DM::ArrowType::None:
		cutDist = 0.0;
		break;
	case DM::ArrowType::UserArrow:
		cutDist = 0.0;
		break;
	default:
		break;
	}
	return cutDist;
}
