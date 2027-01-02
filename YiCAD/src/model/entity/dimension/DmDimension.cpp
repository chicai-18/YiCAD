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


/// @file DmDimension.cpp
/// @brief DmDimension 标注基类的实现

#include<iostream>
#include<cmath>
#include<string>

#include "Information.h"
#include "DmLine.h"
#include "DmSolid.h"
#include "DmArc.h"
#include "GeLinear3d.h"
#include "DmUnits.h"
#include "DmDimension.h"
#include "IDmFiler.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmDimensionStyle.h"

#include "Math2d.h"
#include "Debug.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmDimension, DmEntity, 0);
DIM_FUNCS_IMPLEMENT(DmDimensionData)

namespace
{
using DmDimensionMemento = DmDataMemento<DmDimension::DmDimensionState, int>;
}  // namespace

void DmDimensionData::setDimStyle(DmDimensionStyle* pStyle)
{
	dimStyleId = pStyle ? DmTypedId<DmDimensionStyle>(pStyle->getId()) : DmTypedId<DmDimensionStyle>{};
}

DmDimension::DmDimensionState DmDimension::captureDimensionState() const
{
	DmDimensionState state;
	state.base = captureEntityBase();
	state.data = data;
	return state;
}

void DmDimension::swapDimensionState(DmDimensionState& state)
{
	swapEntityBase(state.base);
	std::swap(data, state.data);
}

std::unique_ptr<IDmMemento> DmDimension::captureMemento() const
{
	return std::make_unique<DmDimensionMemento>(captureDimensionState(), 0);
}

void DmDimension::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmDimensionMemento*>(&memento);
	assert(m != nullptr);
	if (!m)
	{
		return;
	}
	swapDimensionState(m->base);
	if (getDocument())
	{
		update();
	}
	else
	{
		calculateBorders();
		bumpRevision();
	}
}

/// @param definitionPoint Definition point.
/// @param middleOfText Middle point of dimension text.
/// @param valign Vertical alignment.
/// @param halign Horizontal alignment.
/// @param lineSpacingStyle Line spacing style.
/// @param lineSpacingFactor Line spacing factor.
/// @param text Text string entered explicitly by user or null or "<>" for the actual measurement or " " (one blank space).for suppressing the text.
/// @param style Dimension style name.
/// @param angle Rotation angle of dimension text away from  default orientation.
DmDimensionData::DmDimensionData(const GePoint3d& _definitionPoint, const std::optional<GePoint3d>& _middleOfText, EMTextVertMode _valign, EMTextHorzMode _halign,
	double _lineSpacingFactor, QString _text, double _angle, DmTypedId<DmDimensionStyle> styleId)
	: DmDimensionData(_definitionPoint, _middleOfText, _valign, _halign, _lineSpacingFactor, std::move(_text), _angle, styleId.get())
{
	if (dimStyleId.isNull())
	{
		dimStyleId = styleId;
	}
}

DmDimensionData::DmDimensionData(const GePoint3d& _definitionPoint, const std::optional<GePoint3d>& _middleOfText, EMTextVertMode _valign, EMTextHorzMode _halign,
	double _lineSpacingFactor, QString _text, double _angle, DmDimensionStyle* pStyle)
	: definitionPoint(_definitionPoint)
	, textCenter(_middleOfText)
	, valign(_valign)
	, halign(_halign)
	, lineSpacingFactor(_lineSpacingFactor)
	, text(_text)
	, angle(_angle)
	, dimStyleId(pStyle ? DmTypedId<DmDimensionStyle>(pStyle->getId()) : DmTypedId<DmDimensionStyle>{})
{
	//从标注样式中复制信息到替代属性
	if (pStyle != nullptr)
	{
		const DmDimensionStyleData& styleData = pStyle->getDataConstRef();
		setLineData(const_cast<DmDimensionStyleData&>(styleData).lineDataRef());
		setArrowData(const_cast<DmDimensionStyleData&>(styleData).arrowDataRef());
		setTextData(const_cast<DmDimensionStyleData&>(styleData).textDataRef());
		setUnitData(const_cast<DmDimensionStyleData&>(styleData).unitDataRef());
	}
}

DmDimension::DmDimension()
	: DmEntity()
{
}

DmDimension::DmDimension(DmEntity* /*parent*/, const DmDimensionData& d)
	: DmEntity()
	, data(d)
{
}

DmDimension::DmDimension(const DmDimension& other)
	: DmEntity(other)
	, data(other.data)
{
}

DmDimension::~DmDimension() = default;

DmEntity* DmDimension::clone() const
{
	// 在子类实现
	return nullptr;
}

std::optional<GePoint3d> DmDimension::getNearestRef(const GePoint3d& coord, double* dist /*= nullptr*/) const
{
	return DmEntity::getNearestRef(coord, dist);
}

DmDimensionData DmDimension::getData() const
{
	return data;
}

DmDimensionData& DmDimension::getDataRef()
{
	return data;
}

QString DmDimension::getLabel() const
{
	return data.text;
}

// Sets a new text for the label.
void DmDimension::setLabel(const QString& l)
{
	data.text = l;
}

void DmDimension::setDocument(DmDocument* pDoc)
{
	DmEntity::setDocument(pDoc);
	if (pDoc && pDoc->getLineTypeTable())
	{
		data.lineDataRef().fillUnsetLineTypes(pDoc->getLineTypeTable()->byLayerId());
	}
}

void DmDimension::update()
{
    bumpRevision();
	updateDim();
}

void DmDimension::updateDim(bool autoText)
{
}

void DmDimension::addEntity(DmEntity* e)
{
	if (e)
	{
		m_entities.addEntity(e);
	}
}

void DmDimension::clear()
{
	m_entities.clear();
	m_textGroup.clear();
}

bool DmDimension::removeEntity(DmEntity* entity)
{
	return m_entities.removeEntity(entity) || m_textGroup.removeEntity(entity);
}

GePoint3d DmDimension::getDefinitionPoint() const
{
	return data.definitionPoint;
}

std::optional<GePoint3d> DmDimension::getMiddleOfText() const
{
	return data.textCenter;
}

EMTextVertMode DmDimension::getVAlign() const
{
	return data.valign;
}

EMTextHorzMode DmDimension::getHAlign() const
{
	return data.halign;
}

double DmDimension::getLineSpacingFactor()
{
	return data.lineSpacingFactor;
}

double DmDimension::getLineSpacingFactor() const
{
	return data.lineSpacingFactor;
}

DmDimensionStyle* DmDimension::getStyle()
{
	return data.dimStyle();
}

DmDimensionStyle* DmDimension::getStyle() const
{
	return data.dimStyle();
}

void DmDimension::setStyle(DmDimensionStyle* pStyle)
{
	data.setDimStyle(pStyle);
}

void DmDimension::transferReferences(DmDocumentTransfer& transfer)
{
	data.dimStyleId = transfer.dimStyleId(data.dimStyleId);
	data.setTextStyleId(transfer.textStyleId(data.textStyleId()));
	data.setDimLineTypeId(transfer.lineTypeId(data.dimLineTypeId()));
	data.setBoundLineTypeId(transfer.lineTypeId(data.boundLineTypeId()));
}

double DmDimension::getAngle()
{
	return data.angle;
}

void DmDimension::calculateBorders()
{
	m_bounds.reset();
	m_entities.calculateBorders();
	if (!m_entities.isEmpty())
	{
		m_bounds.merge(m_entities.boundingBox());
	}
	m_textGroup.calculateBorders();
	if (!m_textGroup.isEmpty())
	{
		m_bounds.merge(m_textGroup.boundingBox());
	}
}

double DmDimension::getDistanceToPoint(const GePoint3d& coord, DmEntity** entity, DM::ResolveLevel level) const
{
	if (!m_bounds.isEmpty()
		&& coord.x < m_bounds.maxPoint().x && coord.y < m_bounds.maxPoint().y
		&& coord.x > m_bounds.minPoint().x && coord.y > m_bounds.minPoint().y)
	{
		double minDist = DM_MAXDOUBLE;
		for (auto e : m_entities)
		{
			const double curDist = e->getDistanceToPoint(coord);
			if (curDist < minDist)
			{
				minDist = curDist;
			}
		}
		for (auto e : m_textGroup)
		{
			const double curDist = e->getDistanceToPoint(coord);
			if (curDist < minDist)
			{
				minDist = curDist;
			}
		}
		return minDist;
	}
	return DM_MAXDOUBLE;
}

std::optional<GePoint3d> DmDimension::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
	double minDist = DM_MAXDOUBLE;
	double curDist = DM_MAXDOUBLE;
	std::optional<GePoint3d> res;
	for (auto e : m_entities)
	{
		const auto temp = e->getNearestEndpoint(coord, &curDist);
		if (temp && curDist < minDist)
		{
			minDist = curDist;
			res = temp;
		}
	}
	if (dist)
	{
		*dist = minDist;
	}
	return res;
}

std::optional<GePoint3d> DmDimension::getNearestPointOnEntity(const GePoint3d& coord, bool onEntity, double* dist, DmEntity** entity) const
{
	double minDist = DM_MAXDOUBLE;
	double curDist = DM_MAXDOUBLE;
	std::optional<GePoint3d> res;
	for (auto e : m_entities)
	{
		const auto temp = e->getNearestPointOnEntity(coord, true, &curDist);
		if (temp && curDist < minDist)
		{
			minDist = curDist;
			res = temp;
		}
	}
	for (auto e : m_textGroup)
	{
		const auto temp = e->getNearestPointOnEntity(coord, true, &curDist);
		if (temp && curDist < minDist)
		{
			minDist = curDist;
			res = temp;
		}
	}
	if (dist)
	{
		*dist = minDist;
	}
	return res;
}

std::optional<GePoint3d> DmDimension::getNearestCenter(const GePoint3d& coord, double* dist) const
{
	double minDist = DM_MAXDOUBLE;
	double curDist = DM_MAXDOUBLE;
	std::optional<GePoint3d> res;
	for (auto e : m_entities)
	{
		const auto temp = e->getNearestCenter(coord, &curDist);
		if (temp && curDist < minDist)
		{
			minDist = curDist;
			res = temp;
		}
	}
	if (dist)
	{
		*dist = minDist;
	}
	return res;
}

std::optional<GePoint3d> DmDimension::getNearestMiddle(const GePoint3d& coord, double* dist, int middlePoints) const
{
	double minDist = DM_MAXDOUBLE;
	double curDist = DM_MAXDOUBLE;
	std::optional<GePoint3d> res;
	for (auto e : m_entities)
	{
		const auto temp = e->getNearestMiddle(coord, &curDist);
		if (temp && curDist < minDist)
		{
			minDist = curDist;
			res = temp;
		}
	}
	if (dist)
	{
		*dist = minDist;
	}
	return res;
}

void DmDimension::setVisible(bool v)
{
	DmEntity::setVisible(v);
	m_entities.setVisible(v);
	m_textGroup.setVisible(v);
}

void DmDimension::setNormal(const GeVector3d& n) noexcept
{
	data.normal = (std::isfinite(n.x) && std::isfinite(n.y) && std::isfinite(n.z)
		&& n.lengthSq() > GeTol::defaultTol().equalVectorSq())
		? n.normalized()
		: GeVector3d::kZAxis;
}

bool DmDimension::transformDimensionBase(const GeMatrix3d& xform)
{
	if (!isValidTransform(xform))
	{
		return false;
	}
	const GeVector3d oldNormal = (data.normal.lengthSq() > GeTol::defaultTol().equalVectorSq())
		? data.normal.normalized()
		: GeVector3d::kZAxis;
	GeVector3d oldOcsX;
	GeVector3d oldOcsY;
	GeVector3d oldOcsZ;
	GeVector3d::arbitraryAxisBasis(oldNormal, oldOcsX, oldOcsY, oldOcsZ);
	const GeVector3d oldDir = oldOcsX * std::cos(data.angle) + oldOcsY * std::sin(data.angle);

	const GePoint3d refPt = data.definitionPoint;
	GeVector3d newNormal = oldNormal;
	double newElevation = data.elevation;
	transformOcsPlane(xform, newNormal, newElevation, &refPt);

	data.definitionPoint = xform.transformPoint(data.definitionPoint);
	if (data.textCenter)
	{
		data.textCenter = xform.transformPoint(*data.textCenter);
	}
	const GeVector3d newDir = xform.transformVector(oldDir);
	if (newDir.lengthSq() > GeTol::defaultTol().equalVectorSq())
	{
		GeVector3d newOcsX;
		GeVector3d newOcsY;
		GeVector3d newOcsZ;
		GeVector3d::arbitraryAxisBasis(newNormal, newOcsX, newOcsY, newOcsZ);
		data.angle = geNormalizeAngle(std::atan2(newDir.dot(newOcsY), newDir.dot(newOcsX)));
	}
	data.normal = newNormal;
	data.elevation = newElevation;
	return true;
}

bool DmDimension::transformBy(const GeMatrix3d& xform)
{
	if (!transformDimensionBase(xform))
	{
		return false;
	}
	if (getDocument())
	{
		update();
	}
	else
	{
		calculateBorders();
	}
	return true;
}

void DmDimension::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
	for (DmEntity* ent : m_entities)
	{
		if (!ent)
		{
			continue;
		}
		std::unique_ptr<DmEntity> copy(ent->clone());
		copy->resetId();
		out.push_back(std::move(copy));
	}
	for (DmEntity* ent : m_textGroup)
	{
		if (!ent)
		{
			continue;
		}
		std::unique_ptr<DmEntity> copy(ent->clone());
		copy->resetId();
		out.push_back(std::move(copy));
	}
}

DM::ArrowType DmDimension::stringToArrow(const std::string& arrowName)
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

void DmDimension::filerOut(IDmFiler& filer) const
{
	DmEntity::filerOut(filer);

	auto writeOptPoint = [&filer](const std::optional<GePoint3d>& pt)
	{
		filer.writeBool(pt.has_value());
		if (pt)
		{
			filer.writePoint3d(*pt);
		}
	};

	filer.writeBool(true);
	filer.writePoint3d(data.definitionPoint);
	filer.writeInt32(static_cast<std::int32_t>(data.valign));
	filer.writeInt32(static_cast<std::int32_t>(data.halign));
	filer.writeDouble(data.lineSpacingFactor);
	filer.writeQString(data.text);
	filer.writeDouble(data.angle);
	writeOptPoint(data.textCenter);
	filer.writeHardPointerId(data.dimStyleId);
	filer.writeVector3d(data.normal);
	filer.writeDouble(data.elevation);

	DmDimensionStyle::filerOutDimVars(
		filer,
		data.lineDataConstRef(),
		data.arrowDataConstRef(),
		data.textDataConstRef(),
		data.unitDataConstRef());
}

void DmDimension::filerIn(IDmFiler& filer)
{
	DmEntity::filerIn(filer);

	auto readOptPoint = [&filer]() -> std::optional<GePoint3d>
	{
		if (!filer.readBool())
		{
			return std::nullopt;
		}
		return filer.readPoint3d();
	};

	data.definitionPoint = readOptPoint().value_or(GePoint3d::kOrigin);
	data.valign = static_cast<EMTextVertMode>(filer.readInt32());
	data.halign = static_cast<EMTextHorzMode>(filer.readInt32());
	data.lineSpacingFactor = filer.readDouble();
	data.text = filer.readQString();
	data.angle = filer.readDouble();
	data.textCenter = readOptPoint();
	data.dimStyleId = filer.readHardPointerTypedId<DmDimensionStyle>();
	setNormal(filer.readVector3d());
	data.elevation = filer.readDouble();

	DmDimensionStyle::filerInDimVars(
		filer,
		data.lineDataRef(),
		data.arrowDataRef(),
		data.textDataRef(),
		data.unitDataRef());

	if (!filer.deferPostLoad() && getTypeId() == DmDimension::getClassTypeId())
	{
		postLoadFinalize();
	}
}

void DmDimension::postLoadFinalize()
{
	if (DmDocument* doc = getDocument())
	{
		if (DmLineTypeTable* table = doc->getLineTypeTable())
		{
			data.lineDataRef().fillUnsetLineTypes(table->getLineTypeByLayer());
		}
		update();
	}
	else
	{
		calculateBorders();
	}
}

bool DmDimension::clipLine(const DmLine* line, const GePoint3d& clipTextBasePt, const GeVector3d& textDir, const double clipTextWidth)
{
	const auto spOpt = line->getStartpoint();
	const auto epOpt = line->getEndpoint();
	if (!spOpt || !epOpt)
	{
		return false;
	}
	const GePoint3d& lineStartPt = *spOpt;
	const GePoint3d& lineEndPt = *epOpt;
	const GeVector3d lineVec = lineEndPt - lineStartPt;
	const double lineLenSq = lineVec.lengthSq();
	if (lineLenSq <= GeTol::defaultTol().equalVectorSq())
	{
		return false;
	}
	const GeVector3d dir = lineVec / std::sqrt(lineLenSq);
	const bool needReverse = dir.dot2d(textDir) < 0;
	DmDimension* lineContainer = this;
	DmPen pen = line->getPen();
	DmLayer* layer = line->getLayer();
	const auto tempLine = GeLine3d::fromTwoPoints(lineStartPt, lineEndPt);
	if (!tempLine)
	{
		return false;
	}
	GePoint3d projTextbasePt = tempLine->closestPointTo(clipTextBasePt);
	GePoint3d projTextEndPt = tempLine->closestPointTo(clipTextBasePt + textDir * clipTextWidth);
	if (needReverse)
	{
		std::swap(projTextbasePt, projTextEndPt);
	}
	const double startFactor = (projTextbasePt - lineStartPt).dot(lineVec) / lineLenSq;
	const double endFactor = (projTextEndPt - lineStartPt).dot(lineVec) / lineLenSq;

	//假设文字与直线同向
	if (endFactor < 0.0 || startFactor > 1.0)	//不相交
		return false;
	if (startFactor < 0.0 && endFactor > 1.0)	//完全切除
		return true;
	if (startFactor < 0.0)
	{
		if (endFactor < 1.0)
		{
			DmLine* l = new DmLine(lineContainer, projTextEndPt, lineEndPt);
			l->setPen(pen);
			l->setLayer(layer);
			if (lineContainer)
				lineContainer->addEntity(l);
			return true;
		}
	}
	else if (startFactor < 1.0)
	{
		if (endFactor < 1.0)
		{
			DmLine* l1 = new DmLine(lineContainer, lineStartPt, projTextbasePt);
			DmLine* l2 = new DmLine(lineContainer, projTextEndPt, lineEndPt);
			l1->setPen(pen);
			l1->setLayer(layer);
			l2->setPen(pen);
			l2->setLayer(layer);
			if (lineContainer)
			{
				lineContainer->addEntity(l1);
				lineContainer->addEntity(l2);
			}
			return true;
		}
		else
		{
			DmLine* l = new DmLine(lineContainer, lineStartPt, projTextbasePt);
			l->setPen(pen);
			l->setLayer(layer);
			if (lineContainer)
				lineContainer->addEntity(l);
			return true;
		}
	}
	return false;
}

bool DmDimension::clipArc(const DmArc* arc, const GePoint3d& clipTextBasePt, const GeVector3d& textDir, const double clipTextWidth)
{
	DmPen pen = arc->getPen();
	DmLayer* layer = arc->getLayer();
	DmDimension* arcContainer = this;
	double arcStartAngle = arc->getStartAngle();
	double arcEndAngle = arc->getEndAngle();
	double radius = arc->getRadius();
	const GePoint3d arcCenter = arc->getData().center();
	const GePoint3d textStartPt = clipTextBasePt;
	const GePoint3d textEndPt = textStartPt + textDir * clipTextWidth;
	double textStartAngle = geNormalizeAngle(std::atan2(textStartPt.y - arcCenter.y, textStartPt.x - arcCenter.x));
	double textEndAngle = geNormalizeAngle(std::atan2(textEndPt.y - arcCenter.y, textEndPt.x - arcCenter.x));

	bool isTextStartInRange = isAngleBetween(textStartAngle, arcStartAngle, arcEndAngle);
	bool isTextEndInRange = isAngleBetween(textEndAngle, arcStartAngle, arcEndAngle);
	//假设文字方向与圆弧同向
	if (!isTextStartInRange && !isTextEndInRange)
	{
		double arcAngle = angleBetween(arcStartAngle, arcEndAngle);
		double textAngle = angleBetween(textStartAngle, textEndAngle);
		if (textAngle < arcAngle)
		{
			//不相交
			return false;
		}
		else
		{
			//完全切除
			return true;
		}
	}

	if (!isTextStartInRange)
	{
		if (isTextEndInRange)
		{
			DmArc* newArc = new DmArc(arcContainer, ArcData(arcCenter, GeVector3d::kZAxis, radius, textEndAngle, arcEndAngle));
			newArc->setPen(pen);
			newArc->setLayer(layer);
			if (arcContainer)
				arcContainer->addEntity(newArc);
			return true;
		}
	}
	else
	{
		if (isTextEndInRange)
		{
			DmArc* newArc1 = new DmArc(arcContainer, ArcData(arcCenter, GeVector3d::kZAxis, radius, arcStartAngle, textStartAngle));
			DmArc* newArc2 = new DmArc(arcContainer, ArcData(arcCenter, GeVector3d::kZAxis, radius, textEndAngle, arcEndAngle));
			newArc1->setPen(pen);
			newArc1->setLayer(layer);
			newArc2->setPen(pen);
			newArc2->setLayer(layer);
			if (arcContainer)
			{
				arcContainer->addEntity(newArc1);
				arcContainer->addEntity(newArc2);
			}
			return true;
		}
		else
		{
			DmArc* newArc = new DmArc(arcContainer, ArcData(arcCenter, GeVector3d::kZAxis, radius, arcStartAngle, textStartAngle));
			newArc->setPen(pen);
			newArc->setLayer(layer);
			if (arcContainer)
			{
				arcContainer->addEntity(newArc);
			}
			return true;
		}
	}
	return false;
}

bool DmDimension::isAngleBetween(const double angle, const double startAngle, const double endAngle) const
{
	if (abs(angle - startAngle) < DM_TOLERANCE_ANGLE || abs(angle - startAngle) < DM_TOLERANCE_ANGLE)
		return true;

	//角度穿过正x轴
	if (endAngle < startAngle)
	{
		if (angle < startAngle)
			return true;
		if (angle > endAngle)
			return true;
	}
	else
	{
		if (angle > startAngle && angle < endAngle)
			return true;
	}
	return false;
}

double DmDimension::angleBetween(const double startAngle, const double endAngle) const
{
	if (endAngle < startAngle)
	{
		return endAngle + M_PI * 2.0 - startAngle;
	}
	else
	{
		return endAngle - startAngle;
	}
}

DmEntityGroup* DmDimension::getTextEntity(const double& textValue)
{
	m_textGroup.clear();
	DmDimensionStyle* style = getStyle();
	if (style == nullptr)
	{
		//如果标注样式为空，用替代属性去绘制
		DmDimensionStyleData tempData(&data);
		if (data.text.isEmpty())
		{
			DmDimensionStyle::getText(tempData, textValue, this, getEntityType(), m_textGroup);
		}
		else
		{
			DmDimensionStyle::getText(tempData, data.text, this, m_textGroup);
		}
	}
	else
	{
		//存在标注样式
		if (data.text.isEmpty())
		{
			style->getText(textValue, this, getEntityType(), m_textGroup);
		}
		else
		{
			//替代文字
			style->getText(data.text, this, m_textGroup);
		}
	}
	return &m_textGroup;
}

void DmDimension::worldDraw(IGiWorldDraw& wd) const
{
    for (const DmEntity* e : m_entities)
    {
        if (e)
        {
            wd.geometry().draw(*e);
        }
    }
    for (const DmEntity* e : m_textGroup)
    {
        if (e)
        {
            wd.geometry().draw(*e);
        }
    }
}
