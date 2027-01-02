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


/// @file DmDimLinear.cpp
/// @brief DmDimLinear 线性标注类的实现

#include<iostream>
#include<cmath>
#include "DmDimLinear.h"
#include "IDmFiler.h"
#include "DmLine.h"
#include "GeLinear3d.h"
#include "DmMText.h"
#include "DmSolid.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "DmBlockReference.h" 
#include "Math2d.h"
#include "GeometryMethods.h"
#include "Debug.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmDimLinear, DmDimension, 0);

namespace
{
using DmDimLinearMemento = DmDataMemento<DmDimension::DmDimensionState, DmDimLinearData>;
}  // namespace

std::unique_ptr<IDmMemento> DmDimLinear::captureMemento() const
{
	return std::make_unique<DmDimLinearMemento>(captureDimensionState(), edata);
}

void DmDimLinear::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmDimLinearMemento*>(&memento);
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

DmDimLinearData::DmDimLinearData()
	: extensionPoint1(GePoint3d::kOrigin)
	, extensionPoint2(GePoint3d::kOrigin)
{
}

DmDimLinearData::DmDimLinearData(const GePoint3d& _extensionPoint1, const GePoint3d& _extensionPoint2)
	: extensionPoint1(_extensionPoint1)
	, extensionPoint2(_extensionPoint2)
{
}

/// @para parent Parent Entity Container.
/// @para d Common dimension geometrical data.
/// @para ed Extended geometrical data for linear dimension.
DmDimLinear::DmDimLinear(DmEntity* parent, const DmDimensionData& d, const DmDimLinearData& ed)
	: DmDimension(parent, d)
	, edata(ed)
{
	calculateBorders();
}

DmEntity* DmDimLinear::clone() const
{
	DmDimLinear* d = new DmDimLinear(*this);
	d->update();
	return d;
}

DmDimLinearData DmDimLinear::getEData() const
{
	return edata;
}

GePoint3d DmDimLinear::getExtensionPoint1() const
{
	return edata.extensionPoint1;
}

GePoint3d DmDimLinear::getExtensionPoint2() const
{
	return edata.extensionPoint2;
}

double DmDimLinear::getAngle() const
{
	return data.angle;
}

void DmDimLinear::setAngle(double a)
{
	data.angle = Math2d::correctAngle(a);
}

double DmDimLinear::getDistance() const
{
	GeVector3d vec = edata.extensionPoint2 - edata.extensionPoint1;
	if (std::abs(vec.x) + std::abs(vec.y) < DM_TOLERANCE)
		return 0.0;
	const double dirAng = Math2d::correctAngle(data.angle - M_PI_2);
	const GeVector3d lineDir(std::cos(dirAng), std::sin(dirAng), 0.0);
	return GeLine3d(edata.extensionPoint1, lineDir).distanceTo(edata.extensionPoint2);
}

GeVectorSolutions DmDimLinear::getRefPoints() const
{
	GeVectorSolutions sol;
	sol.push_back(edata.extensionPoint1);
	sol.push_back(edata.extensionPoint2);
	if (data.textCenter)
	{
		sol.push_back(*data.textCenter);
	}
	return sol;
}

bool DmDimLinear::hasEndpointsWithinWindow(const GePoint3d& v1, const GePoint3d& v2)
{
	const GeBox3d box(v1, v2);
	return box.contains2d(edata.extensionPoint1) || box.contains2d(edata.extensionPoint2);
}

/// @brief text or the position, alignment, .. changes.
/// @param autoText Automatically reposition the text label
void DmDimLinear::updateDim(bool autoText)
{
	clear();

	//计算边界线一些参数
	double dist = getDistance();
	GeVector3d boundaryLineDir1, boundaryLineDir2;
	GePoint3d dimLineStartPt, dimLineEndPt;	//dimLineStartPt，dimLineEndPt为中间结果，不是最终结果
	double boundaryLine1StartOffset, boundaryLine1EndOffset, boundaryLine2StartOffset, boundaryLine2EndOffset;
	getBoundaryLineInfos(dimLineStartPt, dimLineEndPt, boundaryLineDir1, boundaryLineDir2, boundaryLine1StartOffset, boundaryLine1EndOffset, boundaryLine2StartOffset, boundaryLine2EndOffset);
	
	//绘制文字，获得文字范围
	DmEntityGroup* pText = DmDimension::getTextEntity(dist);
	const GeVector3d textSize = pText->getWidthHeight();
	double txtExt = textSize.x;
	bool dimOut = false;	//是否为外部标注。当文字不能在2点间放下时，采用外部标注
	double extensionDist = dist;	//标注边界间距
	bool extendBoundaryLine1 = false;	//是否延伸尺寸界线。当文字在尺寸界线上时，需要延伸尺寸界线
	bool extendBoundaryLine2 = false;
	if (extensionDist < txtExt + data.arrowSize() * 2.5)
	{
		dimOut = true;
	}
	bool clipBoundLine = false;	//标注界线是否被裁剪。当文字垂直位置居中，水平在标注界线上时，需要裁剪
	//绘制标注线及箭头
	if (dimOut)
	{
		//外部标注
		updateOuterDim(dimLineStartPt, dimLineEndPt, boundaryLineDir1, boundaryLineDir2, boundaryLine1StartOffset, boundaryLine1EndOffset, boundaryLine2StartOffset, boundaryLine2EndOffset, extendBoundaryLine1, extendBoundaryLine2, clipBoundLine, pText, textSize);
	}
	else
	{
		//内部标注
		updateInnerDim(dimLineStartPt, dimLineEndPt, boundaryLineDir1, boundaryLineDir2, boundaryLine1StartOffset, boundaryLine1EndOffset, boundaryLine2StartOffset, boundaryLine2EndOffset, extendBoundaryLine1, extendBoundaryLine2, clipBoundLine, pText, textSize);
	}
	//绘制标注边界线
	DmLayer* layer = getLayer();
	if (!data.hideBoundLine1())
	{
		double extendLen = 0.0;
		if (extendBoundaryLine1 && !clipBoundLine)
			extendLen = textSize.x;
		DmLine* boundLine1 = new DmLine(this, edata.extensionPoint1 + boundaryLineDir1 * boundaryLine1StartOffset, edata.extensionPoint1 + boundaryLineDir1 * (boundaryLine1EndOffset + extendLen));
		boundLine1->setPen(DmPen(data.boundLineColor(), data.boundLineWidth(), data.boundLineType()));
		boundLine1->setLayer(layer);
		addEntity(boundLine1);
	}
	if (!data.hideBoundLine2())
	{
		double extendLen = 0.0;
		if (extendBoundaryLine2 && !clipBoundLine)
			extendLen = textSize.x;
		DmLine* boundLine2 = new DmLine(this, edata.extensionPoint2 + boundaryLineDir2 * boundaryLine2StartOffset, edata.extensionPoint2 + boundaryLineDir2 * (boundaryLine2EndOffset + extendLen));
		boundLine2->setPen(DmPen(data.boundLineColor(), data.boundLineWidth(), data.boundLineType()));
		boundLine2->setLayer(layer);
		addEntity(boundLine2);
	}
	calculateBorders();
}

bool DmDimLinear::transformBy(const GeMatrix3d& xform)
{
	if (!transformDimensionBase(xform))
	{
		return false;
	}
	edata.extensionPoint1 = xform.transformPoint(edata.extensionPoint1);
	edata.extensionPoint2 = xform.transformPoint(edata.extensionPoint2);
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

void DmDimLinear::stretch(const GePoint3d& firstCorner, const GePoint3d& secondCorner, const GeVector3d& offset)
{
	const GeBox3d box(firstCorner, secondCorner);
	if (!m_bounds.isEmpty() && box.contains2d(m_bounds))
	{
		move(offset);
	}
	else
	{
		if (box.contains2d(edata.extensionPoint1))
		{
			edata.extensionPoint1 += offset;
		}
		if (box.contains2d(edata.extensionPoint2))
		{
			edata.extensionPoint2 += offset;
		}
	}
	updateDim(true);
}

void DmDimLinear::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
	if (ref.distanceTo(data.definitionPoint) < 1.0e-4)
	{
		data.definitionPoint += offset;
		updateDim(true);
	}
	else if (data.textCenter && ref.distanceTo(*data.textCenter) < 1.0e-4)
	{
		// 标注线方向与文字方向平行，经过extensionPoint1
		const GeVector3d dimLineDir(std::cos(data.angle), std::sin(data.angle), 0.0);
		const GeVector3d normal(-dimLineDir.y, dimLineDir.x, 0.0);
		const GeLine3d line(edata.extensionPoint1, dimLineDir);
		if (line.isValid())
		{
			const GePoint3d projOrigin = line.closestPointTo(*data.textCenter);
			const double d1 = (*data.textCenter - projOrigin).dot(normal);

			const GePoint3d newTextCenter = *data.textCenter + offset;
			const GePoint3d projNew = line.closestPointTo(newTextCenter);
			const double d2 = (newTextCenter - projNew).dot(normal);

			data.definitionPoint += normal * (d2 - d1);
		}
		updateDim(true);
	}
	else if (ref.distanceTo(edata.extensionPoint1) < 1.0e-4)
	{
		edata.extensionPoint1 += offset;
		updateDim(true);
	}
	else if (ref.distanceTo(edata.extensionPoint2) < 1.0e-4)
	{
		edata.extensionPoint2 += offset;
		updateDim(true);
	}
}

void DmDimLinear::filerOut(IDmFiler& filer) const
{
	DmDimension::filerOut(filer);

	filer.writeBool(true);
	filer.writePoint3d(edata.extensionPoint1);
	filer.writeBool(true);
	filer.writePoint3d(edata.extensionPoint2);
}

void DmDimLinear::filerIn(IDmFiler& filer)
{
	DmDimension::filerIn(filer);

	auto readOptPoint = [&filer]() -> GePoint3d
	{
		if (!filer.readBool())
		{
			return GePoint3d::kOrigin;
		}
		return filer.readPoint3d();
	};

	edata.extensionPoint1 = readOptPoint();
	edata.extensionPoint2 = readOptPoint();

	if (!filer.deferPostLoad())
	{
		postLoadFinalize();
	}
}

void DmDimLinear::getBoundaryLineInfos(GePoint3d& dimLineStartPt, GePoint3d& dimLineEndPt, GeVector3d& boundaryLineDir1, GeVector3d& boundaryLineDir2,
	double& boundaryLine1StartOffset, double& boundaryLine1EndOffset, double& boundaryLine2StartOffset, double& boundaryLine2EndOffset) const
{
	//计算标注线起点终点，边界线偏移坐标
	const double ang = Math2d::correctAngle(data.angle - M_PI_2);
	const GeVector3d angleDir(std::cos(ang), std::sin(ang), 0.0);
	GePoint3d defPointProject1 = GeometryMethods::getPerpendicularFoot(edata.extensionPoint1, edata.extensionPoint1 + angleDir, data.definitionPoint).value_or(edata.extensionPoint1);
	const double definitionOffset1 = defPointProject1.distanceTo(edata.extensionPoint1);
	boundaryLine1StartOffset = data.startPtOffset() <= definitionOffset1 ? data.startPtOffset() : definitionOffset1;	//标注界线起点偏移距离
	if (data.isFixedBoundLineLength() && data.fixedBoundLineLength() < definitionOffset1 - data.startPtOffset())
	{
		boundaryLine1StartOffset = definitionOffset1 - data.fixedBoundLineLength();
	}
	boundaryLine1EndOffset = definitionOffset1 + data.extendDimLine();//标注界线终点偏移距离
	dimLineStartPt = defPointProject1;
	GePoint3d defPointProject2 = GeometryMethods::getPerpendicularFoot(edata.extensionPoint2, edata.extensionPoint2 + angleDir, data.definitionPoint).value_or(edata.extensionPoint2);
	const double definitionOffset2 = defPointProject2.distanceTo(edata.extensionPoint2);
	boundaryLine2StartOffset = data.startPtOffset() <= definitionOffset2 ? data.startPtOffset() : definitionOffset2;	//标注界线起点偏移距离
	if (data.isFixedBoundLineLength() && data.fixedBoundLineLength() < definitionOffset2 - data.startPtOffset())
	{
		boundaryLine2StartOffset = definitionOffset2 - data.fixedBoundLineLength();
	}
	boundaryLine2EndOffset = definitionOffset2 + data.extendDimLine();//标注界线终点偏移距离
	dimLineEndPt = defPointProject2;

	//计算边界线方向
	GeVector3d tempVec1 = defPointProject1 - edata.extensionPoint1;
	boundaryLineDir1 = (tempVec1.dot2d(angleDir) < 0) ? -angleDir : angleDir;
	GeVector3d tempVec2 = defPointProject2 - edata.extensionPoint2;
	boundaryLineDir2 = (tempVec2.dot2d(angleDir) < 0) ? -angleDir : angleDir;
}

void DmDimLinear::updateInnerDim(const GePoint3d& dimLineStartPtTemp, const GePoint3d& dimLineEndPtTemp, const GeVector3d& boundaryLineDir1, const GeVector3d& boundaryLineDir2, const double boundaryLine1StartOffset, const double boundaryLine1EndOffset, const double boundaryLine2StartOffset, const double boundaryLine2EndOffset, bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize)
{
	//生成标注线与箭头
	GePoint3d dimLineStartPt = dimLineStartPtTemp;
	GePoint3d dimLineEndPt = dimLineEndPtTemp;
	const GePoint3d arrow1Pos = dimLineStartPt;
	const GePoint3d arrow2Pos = dimLineEndPt;
	const GeVector3d dimLineDir = (dimLineEndPt - dimLineStartPt).normalized();
	const double dimLineAngle = geNormalizeAngle(std::atan2(dimLineDir.y, dimLineDir.x));
	DmDocument* curDoc = getDocument();
	DmBlockTable* arrowBlocks = (curDoc && curDoc->getDimStyleTable())
		? curDoc->getDimStyleTable()->getArrowBlocks()
		: nullptr;
	double arrow1CutDist = DmDimensionStyle::getArrowCutDistance(data.firstArrow()) * data.arrowSize();
	double arrow2CutDist = DmDimensionStyle::getArrowCutDistance(data.secondArrow()) * data.arrowSize();
	bool isDefPtUp1 = dimLineDir.cross(boundaryLineDir1).z >= 0;
	bool isDefPtUp2 = dimLineDir.cross(boundaryLineDir2).z >= 0;

	DmLayer* layer = getLayer();
	DmLine* dimLine = nullptr;
	if (!data.hideDimLine1() || !data.hideDimLine2())
	{
		//标注线
		if (!data.hideDimLine1())
		{
			dimLineStartPt += dimLineDir * arrow1CutDist;
		}
		else
		{
			dimLineStartPt = GePoint3d((dimLineStartPt.x + dimLineEndPt.x) * 0.5, (dimLineStartPt.y + dimLineEndPt.y) * 0.5, (dimLineStartPt.z + dimLineEndPt.z) * 0.5);
		}
		if (!data.hideDimLine2())
		{
			dimLineEndPt -= dimLineDir * arrow2CutDist;
		}
		else
		{
			dimLineEndPt = GePoint3d((dimLineStartPt.x + dimLineEndPt.x) * 0.5, (dimLineStartPt.y + dimLineEndPt.y) * 0.5, (dimLineStartPt.z + dimLineEndPt.z) * 0.5);
		}
		dimLine = new DmLine(this, dimLineStartPt, dimLineEndPt);
		dimLine->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		dimLine->setLayer(layer);
		addEntity(dimLine);
		//箭头
		GeVector3d arrowScale(data.arrowSize(), data.arrowSize(), 1.0);
		GeVector3d space = GeVector3d::kZero;
		if (!data.hideDimLine1() && arrowBlocks)
		{
			DmBlockReferenceData arrow1Data(DmDimensionStyle::getArrowBlockName(data.firstArrow()), arrow1Pos, arrowScale, Math2d::correctAngle(dimLineAngle + M_PI),
				1, 1, space, arrowBlocks);
			DmBlockReference* arrow1 = new DmBlockReference(this, arrow1Data);
			arrow1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
			arrow1->setLayer(layer);
			arrow1->update();
			arrow1->forcedCalculateBorders();
			addEntity(arrow1);
		}
		if (!data.hideDimLine2() && arrowBlocks)
		{
			DmBlockReferenceData arrow2Data(DmDimensionStyle::getArrowBlockName(data.secondArrow()), arrow2Pos, arrowScale, dimLineAngle,
				1, 1, space, arrowBlocks);
			DmBlockReference* arrow2 = new DmBlockReference(this, arrow2Data);
			arrow2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
			arrow2->setLayer(layer);
			arrow2->update();
			arrow2->forcedCalculateBorders();
			addEntity(arrow2);
		}
	}

	//移动标注文字到正确位置
	bool clipUnderLine = false;	//是否剪断标注线。如果文字垂直方向在标注线居中，则需要剪断下面的标注线
	GePoint3d textBasePt = GePoint3d::kOrigin;
	GeVector3d textDir = dimLineDir;
	bool textDirNeedReverse = false;
	if (std::abs(textDir.x) < DM_TOLERANCE)	//保证文字方向自左向右，竖直时自下向上
	{
		if (textDir.y < 0)
		{
			textDirNeedReverse = true;
		}
	}
	else if (textDir.x < 0)
	{
		textDirNeedReverse = true;
	}
	if (textDirNeedReverse)
	{
		textDir = -textDir;
	}
	GeVector3d textOffsetDir = textDir.rotateBy(M_PI / 2.0);
	GePoint3d dimLineCenter((arrow1Pos.x + arrow2Pos.x) * 0.5, (arrow1Pos.y + arrow2Pos.y) * 0.5, (arrow1Pos.z + arrow2Pos.z) * 0.5);
	DmDimensionStyleTextData::TextHorizontalPos hPos = data.textHorizontalPos();
	switch (hPos)
	{
	case DmDimensionStyleTextData::TextHorizontalPos::Mid:
		textBasePt = dimLineCenter - textDir * (textSize.x / 2.0);
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::FirstBoundaryLine:
		textBasePt = arrow1Pos + textDir * data.arrowSize();
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::SecondBoundaryLine:
		textBasePt = arrow2Pos - textDir * (textSize.x + data.arrowSize());
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveFirstBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (isDefPtUp1)
		{
			textBasePt = edata.extensionPoint1 + boundaryLineDir1 * boundaryLine1EndOffset;
		}
		else
		{
			textBasePt = edata.extensionPoint1 + boundaryLineDir1 * (boundaryLine1EndOffset + textSize.x);
		}
		extendBoundaryLine1 = true;
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveSecondBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (isDefPtUp2)
		{
			textBasePt = edata.extensionPoint2 + boundaryLineDir2 * boundaryLine2EndOffset;
		}
		else
		{
			textBasePt = edata.extensionPoint2 + boundaryLineDir2 * (boundaryLine2EndOffset + textSize.x);
		}
		extendBoundaryLine2 = true;
		break;
	default:
		break;
	}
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
		if (hPos == DmDimensionStyleTextData::TextHorizontalPos::Mid || hPos == DmDimensionStyleTextData::TextHorizontalPos::FirstBoundaryLine || hPos == DmDimensionStyleTextData::TextHorizontalPos::SecondBoundaryLine)
		{
			bool isClip = clipLine(dimLine, textBasePt, textDir, textSize.x);
			if (isClip)
				removeEntity(dimLine);
		}
	}
	clipBoundLine = false;
	if (clipUnderLine)
	{
		if (hPos == DmDimensionStyleTextData::TextHorizontalPos::AboveFirstBoundaryLine || hPos == DmDimensionStyleTextData::TextHorizontalPos::AboveSecondBoundaryLine)
		{
			clipBoundLine = true;
		}
	}

	const GePoint3d halfSizePt(textSize.x / 2.0, textSize.y / 2.0, 0.0);
	if (data.viewDirection() == DmDimensionStyleTextData::ViewDirection::RightToLeft)
	{
		pText->rotateAngle(halfSizePt, M_PI);
	}
	pText->move(textBasePt.asVector());
	pText->rotate(textBasePt, textDir);
	data.textCenter = textBasePt + (textSize / 2.0).rotateBy(std::atan2(textDir.y, textDir.x));
}

void DmDimLinear::updateOuterDim(const GePoint3d& dimLineStartPtTemp, const GePoint3d& dimLineEndPtTemp, const GeVector3d& boundaryLineDir1, const GeVector3d& boundaryLineDir2, const double boundaryLine1StartOffset, const double boundaryLine1EndOffset, const double boundaryLine2StartOffset, const double boundaryLine2EndOffset, bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize)
{
	//生成标注线与箭头
	GePoint3d dimLineStartPt = dimLineStartPtTemp;
	GePoint3d dimLineEndPt = dimLineEndPtTemp;
	const GeVector3d dimLineDir = (dimLineEndPt - dimLineStartPt).normalized();
	const double dimLineAngle = geNormalizeAngle(std::atan2(dimLineDir.y, dimLineDir.x));
	DmDocument* curDoc = getDocument();
	DmBlockTable* arrowBlocks = (curDoc && curDoc->getDimStyleTable())
		? curDoc->getDimStyleTable()->getArrowBlocks()
		: nullptr;
	bool isDefPtUp1 = dimLineDir.cross(boundaryLineDir1).z >= 0;
	bool isDefPtUp2 = dimLineDir.cross(boundaryLineDir2).z >= 0;

	DmLayer* layer = getLayer();
	DmLine* extendLine1 = nullptr;	//箭头延伸出来的线
	DmLine* extendLine2 = nullptr;
	double extendLen = data.textHeight() * 2.5;
	GePoint3d extendLine1End = dimLineStartPt - dimLineDir * extendLen;
	GePoint3d extendLine2End = dimLineEndPt + dimLineDir * extendLen;
	if (!data.hideDimLine1() || !data.hideDimLine2())
	{
		//中间标注线
		if (!data.hideDimLine1() && !data.hideDimLine2())
		{
			DmLine* dimLine = new DmLine(this, dimLineStartPt, dimLineEndPt);
			dimLine->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
			dimLine->setLayer(layer);
			addEntity(dimLine);
		}

		//箭头
		GeVector3d arrowScale(data.arrowSize(), data.arrowSize(), 1.0);
		GeVector3d space = GeVector3d::kZero;
		if (!data.hideDimLine1())
		{
			if (arrowBlocks)
			{
				DmBlockReferenceData arrow1Data(DmDimensionStyle::getArrowBlockName(data.firstArrow()), dimLineStartPt, arrowScale, dimLineAngle,
					1, 1, space, arrowBlocks);
				DmBlockReference* arrow1 = new DmBlockReference(this, arrow1Data);
				arrow1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
				arrow1->setLayer(layer);
				arrow1->update();
				arrow1->forcedCalculateBorders();
				addEntity(arrow1);
			}
			//加上一条线
			extendLine1 = new DmLine(this, dimLineStartPt, extendLine1End);
			extendLine1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
			extendLine1->setLayer(layer);
			addEntity(extendLine1);
		}
		if (!data.hideDimLine2())
		{
			if (arrowBlocks)
			{
				DmBlockReferenceData arrow2Data(DmDimensionStyle::getArrowBlockName(data.secondArrow()), dimLineEndPt, arrowScale, Math2d::correctAngle(dimLineAngle + M_PI),
					1, 1, space, arrowBlocks);
				DmBlockReference* arrow2 = new DmBlockReference(this, arrow2Data);
				arrow2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
				arrow2->setLayer(layer);
				arrow2->update();
				arrow2->forcedCalculateBorders();
				addEntity(arrow2);
			}
			//加上一条线
			extendLine2 = new DmLine(this, dimLineEndPt, extendLine2End);
			extendLine2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
			extendLine2->setLayer(layer);
			addEntity(extendLine2);
		}
	}
	//移动标注文字到正确位置
	bool clipUnderLine = false;	//是否剪断标注线。如果文字垂直方向在标注线居中，则需要剪断下面的标注线
	GePoint3d textBasePt = GePoint3d::kOrigin;
	GeVector3d textDir = dimLineDir;
	GeVector3d textOffsetDir = dimLineDir.rotateBy(M_PI / 2.0);
	DmDimensionStyleTextData::TextHorizontalPos hPos = data.textHorizontalPos();
	switch (hPos)
	{
	case DmDimensionStyleTextData::TextHorizontalPos::Mid:
	case DmDimensionStyleTextData::TextHorizontalPos::SecondBoundaryLine:
		textBasePt = extendLine2End + dimLineDir * (textSize.y * 0.2);
		if (extendLine2)
		{
			extendLine2->moveEndpoint(extendLine2End + dimLineDir * textSize.x);
		}
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::FirstBoundaryLine:
		textBasePt = extendLine1End - dimLineDir * (textSize.x + textSize.y * 0.2);
		if (extendLine1)
		{
			extendLine1->moveEndpoint(extendLine1End - dimLineDir * textSize.x);
		}
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveFirstBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (isDefPtUp1)
		{
			textBasePt = edata.extensionPoint1 + boundaryLineDir1 * boundaryLine1EndOffset;
		}
		else
		{
			textBasePt = edata.extensionPoint1 + boundaryLineDir1 * (boundaryLine1EndOffset + textSize.x);
		}
		extendBoundaryLine1 = true;
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveSecondBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (isDefPtUp2)
		{
			textBasePt = edata.extensionPoint2 + boundaryLineDir2 * boundaryLine2EndOffset;
		}
		else
		{
			textBasePt = edata.extensionPoint2 + boundaryLineDir2 * (boundaryLine2EndOffset + textSize.x);
		}
		extendBoundaryLine2 = true;
		break;
	default:
		break;
	}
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
	if (clipUnderLine)	//剪断标注线
	{
		DmLine* extendLine = nullptr;
		if (hPos == DmDimensionStyleTextData::TextHorizontalPos::FirstBoundaryLine)
		{
			extendLine = extendLine1;
		}
		else if (hPos == DmDimensionStyleTextData::TextHorizontalPos::Mid || hPos == DmDimensionStyleTextData::TextHorizontalPos::SecondBoundaryLine)
		{
			extendLine = extendLine2;
		}
		if (nullptr != extendLine)
		{
			bool isClip = clipLine(extendLine, textBasePt, textDir, textSize.x);
			if (isClip)
				removeEntity(extendLine);
		}
	}
	clipBoundLine = false;
	if (clipUnderLine)
	{
		if (hPos == DmDimensionStyleTextData::TextHorizontalPos::AboveFirstBoundaryLine || hPos == DmDimensionStyleTextData::TextHorizontalPos::AboveSecondBoundaryLine)
		{
			clipBoundLine = true;
		}
	}
	const GePoint3d halfSizePt(textSize.x / 2.0, textSize.y / 2.0, 0.0);
	if (data.viewDirection() == DmDimensionStyleTextData::ViewDirection::RightToLeft)
	{
		pText->rotateAngle(halfSizePt, M_PI);
	}
	pText->move(textBasePt.asVector());
	pText->rotate(textBasePt, textDir);
	data.textCenter = textBasePt + (textSize / 2.0).rotateBy(std::atan2(textDir.y, textDir.x));
}
