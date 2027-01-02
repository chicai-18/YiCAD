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


/// @file DmDimDiametric.cpp
/// @brief DmDimDiametric 直径标注类的实现

#include<iostream>
#include "DmDimDiametric.h"
#include "IDmFiler.h"
#include "DmMText.h"
#include "DmSolid.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "DmLine.h"
#include "DmBlockReference.h"
#include "Math2d.h"
#include "DmUnits.h"
#include "Debug.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmDimDiametric, DmDimension, 0);

namespace
{
using DmDimDiametricMemento = DmDataMemento<DmDimension::DmDimensionState, DmDimDiametricData>;
}  // namespace

std::unique_ptr<IDmMemento> DmDimDiametric::captureMemento() const
{
	return std::make_unique<DmDimDiametricMemento>(captureDimensionState(), edata);
}

void DmDimDiametric::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmDimDiametricMemento*>(&memento);
	assert(m != nullptr);
	if (!m)
	{
		return;
	}
	swapDimensionState(m->base);
	std::swap(edata, m->data);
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

DmDimDiametricData::DmDimDiametricData()
	: endPoint(GePoint3d::kOrigin)
	, leader(0.0)
{
}

/// @param endPoint Definition point of the diametric dimension.
/// @param leader Leader length.
DmDimDiametricData::DmDimDiametricData(const GePoint3d& _definitionPoint, double _leader)
	: endPoint(_definitionPoint)
	, leader(_leader)
{
}

/// @para parent Parent Entity Container.
/// @para d Common dimension geometrical data.
/// @para ed Extended geometrical data for diametric dimension.
DmDimDiametric::DmDimDiametric(DmEntity* parent, const DmDimensionData& d, const DmDimDiametricData& ed)
	: DmDimension(parent, d)
	, edata(ed)
{
	calculateBorders();
}

DmEntity* DmDimDiametric::clone() const
{
	DmDimDiametric* d = new DmDimDiametric(*this);
	d->update();
	return d;
}

DM::EntityType DmDimDiametric::getEntityType() const
{
	return DM::EntityDimDiametric;
}

DmDimDiametricData DmDimDiametric::getEData() const
{
	return edata;
}

GeVectorSolutions DmDimDiametric::getRefPoints() const
{
	return GeVectorSolutions({ edata.endPoint, data.definitionPoint });
}

/// @brief Updates the sub entities of this dimension. Called when the dimension or the position, alignment, changes.
/// @param autoText Automatically reposition the text label
void DmDimDiametric::updateDim(bool autoText)
{
	clear();

	//绘制文字，获得文字范围
	double diameter = edata.endPoint.distanceTo(data.definitionPoint);
	DmEntityGroup* pText = DmDimension::getTextEntity(diameter);
	const GeVector3d textSize = pText->getWidthHeight();
	double txtExt = textSize.x;
	bool dimOut = false;	//是否为外部标注。当文字不能在2点间放下时，采用外部标注
	if (edata.leader > 0 || (edata.leader < 0 && data.arrowSize() * 1.5 + txtExt > diameter / 2.0))
	{
		dimOut = true;
	}
	//绘制标注线及箭头
	if (dimOut)
	{
		//外部标注
		updateOuterDim(pText, textSize);
	}
	else
	{
		//内部标注
		updateInnerDim(pText, textSize);
	}

	calculateBorders();
}

GePoint3d DmDimDiametric::getDefinitionPoint()
{
	return edata.endPoint;
}

double DmDimDiametric::getLeader()
{
	return edata.leader;
}

bool DmDimDiametric::transformBy(const GeMatrix3d& xform)
{
	const GePoint3d oldP1 = data.definitionPoint;
	const GePoint3d oldEnd = edata.endPoint;
	const double oldLen = oldP1.distanceTo(oldEnd);
	if (!transformDimensionBase(xform))
	{
		return false;
	}
	edata.endPoint = xform.transformPoint(oldEnd);
	if (oldLen > GeTol::defaultTol().equalPoint)
	{
		const double newLen = data.definitionPoint.distanceTo(edata.endPoint);
		edata.leader *= (newLen / oldLen);
	}
	else
	{
		GeVector3d ocsX;
		GeVector3d ocsY;
		GeVector3d ocsZ;
		GeVector3d::arbitraryAxisBasis(data.normal, ocsX, ocsY, ocsZ);
		edata.leader *= xform.transformVector(ocsX).length();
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

void DmDimDiametric::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
	if (ref.distanceTo(edata.endPoint) < 1.0e-4)
	{
		const GePoint3d c((edata.endPoint.x + data.definitionPoint.x) * 0.5,
		                  (edata.endPoint.y + data.definitionPoint.y) * 0.5,
		                  (edata.endPoint.z + data.definitionPoint.z) * 0.5);
		double d = c.distanceTo(edata.endPoint);
		const GePoint3d target = edata.endPoint + offset;
		double a = std::atan2(target.y - c.y, target.x - c.x);

		const GeVector3d v(std::cos(a) * d, std::sin(a) * d, 0.0);
		edata.endPoint = c + v;
		data.definitionPoint = c - v;
		updateDim(true);
	}
	else if (ref.distanceTo(data.definitionPoint) < 1.0e-4)
	{
		const GePoint3d c((edata.endPoint.x + data.definitionPoint.x) * 0.5,
		                  (edata.endPoint.y + data.definitionPoint.y) * 0.5,
		                  (edata.endPoint.z + data.definitionPoint.z) * 0.5);
		double d = c.distanceTo(data.definitionPoint);
		const GePoint3d target = data.definitionPoint + offset;
		double a = std::atan2(target.y - c.y, target.x - c.x);

		const GeVector3d v(std::cos(a) * d, std::sin(a) * d, 0.0);
		data.definitionPoint = c + v;
		edata.endPoint = c - v;
		updateDim(true);
	}
	else if (data.textCenter && ref.distanceTo(*data.textCenter) < 1.0e-4)
	{
		*data.textCenter += offset;
		updateDim(false);
	}
}

void DmDimDiametric::filerOut(IDmFiler& filer) const
{
	DmDimension::filerOut(filer);

	filer.writeBool(true);
	filer.writePoint3d(edata.endPoint);
	filer.writeDouble(edata.leader);
}

void DmDimDiametric::filerIn(IDmFiler& filer)
{
	DmDimension::filerIn(filer);

	if (filer.readBool())
	{
		edata.endPoint = filer.readPoint3d();
	}
	else
	{
		edata.endPoint = GePoint3d::kOrigin;
	}
	edata.leader = filer.readDouble();

	if (!filer.deferPostLoad())
	{
		postLoadFinalize();
	}
}

void DmDimDiametric::updateInnerDim(DmEntityGroup* pText, const GeVector3d& textSize)
{
	//与DmDimRadial一样
	//生成标注线与箭头
	const double leaderLen = abs(edata.leader);
	const GeVector3d dimLineDir = (edata.endPoint - data.definitionPoint).normalized();
	const double dimLineAngle = geNormalizeAngle(std::atan2(dimLineDir.y, dimLineDir.x));
	GePoint3d dimLineStartPt = edata.endPoint - dimLineDir * leaderLen;
	GePoint3d dimLineEndPt = edata.endPoint;
	DmDocument* curDoc = getDocument();
	DmBlockTable* arrowBlocks = curDoc->getDimStyleTable()->getArrowBlocks();
	double arrowCutDist = DmDimensionStyle::getArrowCutDistance(data.secondArrow()) * data.arrowSize();

	DmLayer* layer = getLayer();
	DmLine* dimLine = nullptr;
	if (!data.hideDimLine1() || !data.hideDimLine2())
	{
		//标注线
		dimLineEndPt -= dimLineDir * arrowCutDist;
		dimLine = new DmLine(this, dimLineStartPt, dimLineEndPt);
		dimLine->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		dimLine->setLayer(layer);
		addEntity(dimLine);
		//箭头
		GeVector3d arrowScale(data.arrowSize(), data.arrowSize(), 1.0);
		GeVector3d space = GeVector3d::kZero;
		DmBlockReferenceData arrow2Data(DmDimensionStyle::getArrowBlockName(data.secondArrow()), edata.endPoint, arrowScale, dimLineAngle,
			1, 1, space, arrowBlocks);
		DmBlockReference* arrow2 = new DmBlockReference(this, arrow2Data);
		arrow2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		arrow2->setLayer(layer);
		arrow2->update();
		arrow2->forcedCalculateBorders();
		addEntity(arrow2);
	}

	//移动标注文字到正确位置
	bool clipUnderLine = false;	//是否剪断标注线。如果文字垂直方向在标注线居中，则需要剪断下面的标注线
	GePoint3d textBasePt = dimLineStartPt;
	GeVector3d textDir = dimLineDir;
	GeVector3d textOffsetDir = dimLineDir.rotateBy(M_PI / 2.0);
	DmDimensionStyleTextData::TextVerticalPos vPos = data.textVerticalPos();
	switch (vPos)
	{
	case DmDimensionStyleTextData::TextVerticalPos::Mid:
		textBasePt -= textOffsetDir * (textSize.y / 2.0);
		clipUnderLine = true;
		break;
	case DmDimensionStyleTextData::TextVerticalPos::Up:
	case DmDimensionStyleTextData::TextVerticalPos::Extern:
	case DmDimensionStyleTextData::TextVerticalPos::JIS:
		textBasePt += textOffsetDir * data.offsetFromDimLine();
		break;
	case DmDimensionStyleTextData::TextVerticalPos::Down:
		textBasePt -= textOffsetDir * (data.offsetFromDimLine() + textSize.y);
		break;
	default:
		break;
	}
	if (clipUnderLine && nullptr != dimLine)	//剪断标注线
	{
		bool isClip = clipLine(dimLine, textBasePt, textDir, textSize.x);
		if (isClip)
			removeEntity(dimLine);
	}

	const GePoint3d halfSizePt(textSize.x / 2.0, textSize.y / 2.0, 0.0);
	if (data.viewDirection() == DmDimensionStyleTextData::ViewDirection::RightToLeft)
	{
		pText->rotateAngle(halfSizePt, M_PI);
	}
	pText->move(textBasePt.asVector());
	pText->rotate(textBasePt, textDir);
	data.textCenter = textBasePt + (textSize / 2.0).rotateBy(dimLineAngle);
}

void DmDimDiametric::updateOuterDim(DmEntityGroup* pText, const GeVector3d& textSize)
{
	//生成标注线与箭头
	const double leaderLen = abs(edata.leader);
	const GeVector3d dimLineDir = (edata.endPoint - data.definitionPoint).normalized();
	const double dimLineAngle = geNormalizeAngle(std::atan2(dimLineDir.y, dimLineDir.x));
	GePoint3d dimLineStartPt = data.definitionPoint;
	GePoint3d dimLineEndPt = edata.endPoint;
	DmDocument* curDoc = getDocument();
	DmBlockTable* arrowBlocks = curDoc->getDimStyleTable()->getArrowBlocks();
	double arrowCutDist = DmDimensionStyle::getArrowCutDistance(data.secondArrow()) * data.arrowSize();

	DmLayer* layer = getLayer();
	DmLine* extendLine2 = nullptr;	//箭头延伸出来的线（文字端）
	DmLine* extendLine1 = nullptr;  //箭头延伸出来的线（无文字端）
	GePoint3d extendLine2Start = dimLineEndPt + dimLineDir * data.arrowSize();
	GePoint3d extendLine2End = extendLine2Start + dimLineDir * leaderLen;
	GePoint3d extendLine1Start = dimLineStartPt - dimLineDir * arrowCutDist;
	GePoint3d extendLine1End = extendLine1Start - dimLineDir * (data.arrowSize() * 3.0);
	if (!data.hideDimLine1() || !data.hideDimLine2())
	{
		//中间标注线
		DmLine* dimLine = new DmLine(this, dimLineStartPt, dimLineEndPt);
		dimLine->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		dimLine->setLayer(layer);
		addEntity(dimLine);

		//箭头（文字端）
		GeVector3d arrowScale(data.arrowSize(), data.arrowSize(), 1.0);
		GeVector3d space = GeVector3d::kZero;
		DmBlockReferenceData arrow2Data(DmDimensionStyle::getArrowBlockName(data.secondArrow()), edata.endPoint, arrowScale, Math2d::correctAngle(dimLineAngle + M_PI),
			1, 1, space, arrowBlocks);
		DmBlockReference* arrow2 = new DmBlockReference(this, arrow2Data);
		arrow2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		arrow2->setLayer(layer);
		arrow2->update();
		arrow2->forcedCalculateBorders();
		addEntity(arrow2);
		//加上一条线
		extendLine2 = new DmLine(this, extendLine2Start, extendLine2End);
		extendLine2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		extendLine2->setLayer(layer);
		addEntity(extendLine2);

		//箭头（无文字端）
		DmBlockReferenceData arrow1Data(DmDimensionStyle::getArrowBlockName(data.firstArrow()), data.definitionPoint, arrowScale, dimLineAngle,
			1, 1, space, arrowBlocks);
		DmBlockReference* arrow1 = new DmBlockReference(this, arrow1Data);
		arrow1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		arrow1->setLayer(layer);
		arrow1->update();
		arrow1->forcedCalculateBorders();
		addEntity(arrow1);
		//加上一条线
		extendLine1 = new DmLine(this, extendLine1Start, extendLine1End);
		extendLine1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		extendLine1->setLayer(layer);
		addEntity(extendLine1);
	}

	//移动标注文字到正确位置
	bool clipUnderLine = false;	//是否剪断标注线。如果文字垂直方向在标注线居中，则需要剪断下面的标注线
	GeVector3d textDir = dimLineDir;
	GeVector3d textOffsetDir = dimLineDir.rotateBy(M_PI / 2.0);
	GePoint3d textBasePt = extendLine2End - textDir * textSize.x;
	DmDimensionStyleTextData::TextVerticalPos vPos = data.textVerticalPos();
	switch (vPos)
	{
	case DmDimensionStyleTextData::TextVerticalPos::Mid:
		textBasePt -= textOffsetDir * (textSize.y / 2.0);
		clipUnderLine = true;
		break;
	case DmDimensionStyleTextData::TextVerticalPos::Up:
	case DmDimensionStyleTextData::TextVerticalPos::Extern:
	case DmDimensionStyleTextData::TextVerticalPos::JIS:
		textBasePt += textOffsetDir * data.offsetFromDimLine();
		break;
	case DmDimensionStyleTextData::TextVerticalPos::Down:
		textBasePt -= textOffsetDir * (data.offsetFromDimLine() + textSize.y);
		break;
	default:
		break;
	}
	if (clipUnderLine && nullptr != extendLine2)	//剪断标注线
	{
		bool isClip = clipLine(extendLine2, textBasePt, textDir, textSize.x);
		if (isClip)
			removeEntity(extendLine2);
	}

	const GePoint3d halfSizePt(textSize.x / 2.0, textSize.y / 2.0, 0.0);
	if (data.viewDirection() == DmDimensionStyleTextData::ViewDirection::RightToLeft)
	{
		pText->rotateAngle(halfSizePt, M_PI);
	}
	pText->move(textBasePt.asVector());
	pText->rotate(textBasePt, textDir);
	data.textCenter = textBasePt + (textSize / 2.0).rotateBy(dimLineAngle);
}
