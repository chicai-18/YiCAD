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


/// @file DmDimAligned.cpp
/// @brief DmDimAligned 对齐标注类的实现

#include <iostream>
#include <cmath>
#include "DmDimAligned.h"
#include "IDmFiler.h"
#include "DmLine.h"

#include "DmDocument.h"
#include "DmUnits.h"
#include "GeLinear3d.h"
#include "DmDimensionStyle.h"
#include "DmBlockReference.h"
#include "Math2d.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmDimAligned, DmDimension, 0);

namespace
{
using DmDimAlignedMemento = DmDataMemento<DmDimension::DmDimensionState, DmDimAlignedData>;
}  // namespace

std::unique_ptr<IDmMemento> DmDimAligned::captureMemento() const
{
	return std::make_unique<DmDimAlignedMemento>(captureDimensionState(), edata);
}

void DmDimAligned::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmDimAlignedMemento*>(&memento);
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

DmDimAlignedData::DmDimAlignedData()
	: extensionPoint1(GePoint3d::kOrigin)
	, extensionPoint2(GePoint3d::kOrigin)
{
}

/// @para extensionPoint1 Definition point. Startpoint of the first extension line.
/// @para extensionPoint2 Definition point. Startpoint of the second extension line.
DmDimAlignedData::DmDimAlignedData(const GePoint3d& _extensionPoint1, const GePoint3d& _extensionPoint2)
	: extensionPoint1(_extensionPoint1)
	, extensionPoint2(_extensionPoint2)
{
}

//	,edata(d)
//{
//
//}

/// @para parent Parent Entity Container.
/// @para d Common dimension geometrical data.
/// @para ed Extended geometrical data for aligned dimension.
DmDimAligned::DmDimAligned(DmEntity* parent, const DmDimensionData& d, const DmDimAlignedData& ed)
	: DmDimension(parent, d)
	, edata(ed)
{
	calculateBorders();
}

DmEntity* DmDimAligned::clone() const
{
	DmDimAligned* d = new DmDimAligned(*this);
	d->update();
	return d;
}

DM::EntityType DmDimAligned::getEntityType() const
{
	return DM::EntityDimAligned;
}

GeVectorSolutions DmDimAligned::getRefPoints() const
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

DmDimAlignedData const& DmDimAligned::getEData() const
{
	return edata;
}

GePoint3d const& DmDimAligned::getExtensionPoint1() const
{
	return edata.extensionPoint1;
}

GePoint3d const& DmDimAligned::getExtensionPoint2() const
{
	return edata.extensionPoint2;
}

void DmDimAligned::updateDim(bool autoText /*= false*/)
{
	clear();

	//计算一些参数
	GeVector3d offsetVec = GeVector3d::kZero;//标注线偏移矢量
	if ((edata.extensionPoint1 - edata.extensionPoint2).length() < DM_TOLERANCE)	//有时候这2个点完全重合
	{
		offsetVec = data.definitionPoint - edata.extensionPoint1;
	}
	else
	{
		const auto tmpLine = GeLine3d::fromTwoPoints(edata.extensionPoint1, edata.extensionPoint2);
		if (tmpLine)
		{
			offsetVec = data.definitionPoint - tmpLine->closestPointTo(data.definitionPoint);
		}
	}
	
	const GeVector3d boundaryLineDir = offsetVec.normalized();
	const double definitionOffset = offsetVec.length();
	double boundaryLineStartOffset = data.startPtOffset() <= definitionOffset ? data.startPtOffset() : definitionOffset;	//标注界线起点偏移距离
	if (data.isFixedBoundLineLength() && data.fixedBoundLineLength() < definitionOffset - data.startPtOffset())
	{
		boundaryLineStartOffset = definitionOffset - data.fixedBoundLineLength();
	}
	double boundaryLineEndOffset = definitionOffset + data.extendDimLine();//标注界线终点偏移距离

	//绘制文字，获得文字范围
	double dist = edata.extensionPoint1.distanceTo(edata.extensionPoint2);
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
	bool clipBoundLine = false;
	//绘制标注线及箭头
	if (dimOut)
	{
		//外部标注
		updateOuterDim(offsetVec, boundaryLineDir, boundaryLineStartOffset, boundaryLineEndOffset, extendBoundaryLine1, extendBoundaryLine2, clipBoundLine, pText, textSize);
	}
	else
	{
		//内部标注
		updateInnerDim(offsetVec, boundaryLineDir, boundaryLineStartOffset, boundaryLineEndOffset, extendBoundaryLine1, extendBoundaryLine2, clipBoundLine, pText, textSize);
	}

	//绘制标注边界线
	if (!data.hideBoundLine1())
	{
		double extendLen = 0.0;
		if (extendBoundaryLine1 && !clipBoundLine)
			extendLen = textSize.x;
		DmLine* boundLine1 = new DmLine(this, edata.extensionPoint1 + boundaryLineDir * boundaryLineStartOffset, edata.extensionPoint1 + boundaryLineDir * (boundaryLineEndOffset + extendLen));
		boundLine1->setPen(DmPen(data.boundLineColor(), data.boundLineWidth(), data.boundLineType()));
		boundLine1->setLayer(getLayer());
		addEntity(boundLine1);
	}
	if (!data.hideBoundLine2())
	{
		double extendLen = 0.0;
		if (extendBoundaryLine2 && !clipBoundLine)
			extendLen = textSize.x;
		DmLine* boundLine2 = new DmLine(this, edata.extensionPoint2 + boundaryLineDir * boundaryLineStartOffset, edata.extensionPoint2 + boundaryLineDir * (boundaryLineEndOffset + extendLen));
		boundLine2->setPen(DmPen(data.boundLineColor(), data.boundLineWidth(), data.boundLineType()));
		boundLine2->setLayer(getLayer());
		addEntity(boundLine2);
	}

	calculateBorders();
}

void DmDimAligned::filerOut(IDmFiler& filer) const
{
	DmDimension::filerOut(filer);

	filer.writeBool(true);
	filer.writePoint3d(edata.extensionPoint1);
	filer.writeBool(true);
	filer.writePoint3d(edata.extensionPoint2);
}

void DmDimAligned::filerIn(IDmFiler& filer)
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

bool DmDimAligned::hasEndpointsWithinWindow(const GePoint3d& v1, const GePoint3d& v2)
{
	const GeBox3d box(v1, v2);
	return box.contains2d(edata.extensionPoint1) || box.contains2d(edata.extensionPoint2);
}

void DmDimAligned::updateInnerDim(const GeVector3d& offsetVec, const GeVector3d& boundaryLineDir, const double boundaryLineStartOffset, const double boundaryLineEndOffset,
	bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize)
{
	//生成标注线与箭头
	const GeVector3d dimLineDir = (edata.extensionPoint2 - edata.extensionPoint1).normalized();
	const double dimLineAngle = geNormalizeAngle(std::atan2(dimLineDir.y, dimLineDir.x));
	GePoint3d dimLineStartPt = edata.extensionPoint1 + offsetVec;
	GePoint3d dimLineEndPt = edata.extensionPoint2 + offsetVec;
	DmDocument* curDoc = getDocument();
	DmBlockTable* arrowBlocks = curDoc->getDimStyleTable()->getArrowBlocks();
	double arrow1CutDist = DmDimensionStyle::getArrowCutDistance(data.firstArrow()) * data.arrowSize();
	double arrow2CutDist = DmDimensionStyle::getArrowCutDistance(data.secondArrow()) * data.arrowSize();
	bool isDefPtUp = dimLineDir.cross(boundaryLineDir).z >= 0;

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
		dimLine->setLayer(layer);
		dimLine->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		addEntity(dimLine);
		//箭头
		GeVector3d arrowScale(data.arrowSize(), data.arrowSize(), 1.0);
		GeVector3d space = GeVector3d::kZero;
		if (!data.hideDimLine1())
		{
			DmBlockReferenceData arrow1Data(DmDimensionStyle::getArrowBlockName(data.firstArrow()), edata.extensionPoint1 + offsetVec, arrowScale, Math2d::correctAngle(dimLineAngle + M_PI),
				1, 1, space, arrowBlocks);
			DmBlockReference* arrow1 = new DmBlockReference(this, arrow1Data);
			arrow1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
			arrow1->setLayer(layer);
			arrow1->update();
			arrow1->forcedCalculateBorders();
			addEntity(arrow1);
		}
		if (!data.hideDimLine2())
		{
			DmBlockReferenceData arrow2Data(DmDimensionStyle::getArrowBlockName(data.secondArrow()), edata.extensionPoint2 + offsetVec, arrowScale, dimLineAngle,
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
	GePoint3d dimLineCenter((edata.extensionPoint1.x + edata.extensionPoint2.x) * 0.5,
	                        (edata.extensionPoint1.y + edata.extensionPoint2.y) * 0.5,
	                        (edata.extensionPoint1.z + edata.extensionPoint2.z) * 0.5);
	dimLineCenter += offsetVec;
	DmDimensionStyleTextData::TextHorizontalPos hPos = data.textHorizontalPos();
	switch (hPos)
	{
	case DmDimensionStyleTextData::TextHorizontalPos::Mid:
		textBasePt = dimLineCenter - textDir * (textSize.x / 2.0);
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::FirstBoundaryLine:
		textBasePt = edata.extensionPoint1 + offsetVec + textDir * data.arrowSize();
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::SecondBoundaryLine:
		textBasePt = edata.extensionPoint2 + offsetVec - textDir * (textSize.x + data.arrowSize());
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveFirstBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (isDefPtUp)
		{
			textBasePt = edata.extensionPoint1 + boundaryLineDir * boundaryLineEndOffset;
		}
		else
		{
			textBasePt = edata.extensionPoint1 + boundaryLineDir * (boundaryLineEndOffset + textSize.x);
		}
		extendBoundaryLine1 = true;
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveSecondBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (isDefPtUp)
		{
			textBasePt = edata.extensionPoint2 + boundaryLineDir * boundaryLineEndOffset;
		}
		else
		{
			textBasePt = edata.extensionPoint2 + boundaryLineDir * (boundaryLineEndOffset + textSize.x);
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

void DmDimAligned::updateOuterDim(const GeVector3d& offsetVec, const GeVector3d& boundaryLineDir, const double boundaryLineStartOffset, const double boundaryLineEndOffset, bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize)
{
	//生成标注线与箭头
	const GeVector3d dimLineDir = (edata.extensionPoint2 - edata.extensionPoint1).normalized();
	const double dimLineAngle = geNormalizeAngle(std::atan2(dimLineDir.y, dimLineDir.x));
	GePoint3d dimLineStartPt = edata.extensionPoint1 + offsetVec;
	GePoint3d dimLineEndPt = edata.extensionPoint2 + offsetVec;
	DmDocument* curDoc = getDocument();
	DmBlockTable* arrowBlocks = curDoc->getDimStyleTable()->getArrowBlocks();
	bool isDefPtUp = dimLineDir.cross(boundaryLineDir).z >= 0;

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
			DmBlockReferenceData arrow1Data(DmDimensionStyle::getArrowBlockName(data.firstArrow()), edata.extensionPoint1 + offsetVec, arrowScale, dimLineAngle,
				1, 1, space, arrowBlocks);
			DmBlockReference* arrow1 = new DmBlockReference(this, arrow1Data);
			arrow1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
			arrow1->setLayer(layer);
			arrow1->update();
			arrow1->forcedCalculateBorders();
			addEntity(arrow1);
			//加上一条线
			extendLine1 = new DmLine(this, dimLineStartPt, extendLine1End);
			extendLine1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
			extendLine1->setLayer(layer);
			addEntity(extendLine1);
		}
		if (!data.hideDimLine2())
		{
			DmBlockReferenceData arrow2Data(DmDimensionStyle::getArrowBlockName(data.secondArrow()), edata.extensionPoint2 + offsetVec, arrowScale, Math2d::correctAngle(dimLineAngle + M_PI),
				1, 1, space, arrowBlocks);
			DmBlockReference* arrow2 = new DmBlockReference(this, arrow2Data);
			arrow2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
			arrow2->setLayer(layer);
			arrow2->update();
			arrow2->forcedCalculateBorders();
			addEntity(arrow2);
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
		if (isDefPtUp)
		{
			textBasePt = edata.extensionPoint1 + boundaryLineDir * boundaryLineEndOffset;
		}
		else
		{
			textBasePt = edata.extensionPoint1 + boundaryLineDir * (boundaryLineEndOffset + textSize.x);
		}
		extendBoundaryLine1 = true;
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveSecondBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (isDefPtUp)
		{
			textBasePt = edata.extensionPoint2 + boundaryLineDir * boundaryLineEndOffset;
		}
		else
		{
			textBasePt = edata.extensionPoint2 + boundaryLineDir * (boundaryLineEndOffset + textSize.x);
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

bool DmDimAligned::transformBy(const GeMatrix3d& xform)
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

void DmDimAligned::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
	constexpr double kRefThreshold = 1.0e-4;

	if (ref.distanceTo(data.definitionPoint) < kRefThreshold)
	{
		data.definitionPoint += offset;
		updateDim(true);
	}
	else if (data.textCenter && ref.distanceTo(*data.textCenter) < kRefThreshold)
	{
		// 通过textCenter的偏移反算definitionPoint的新位置
		const auto line = GeLine3d::fromTwoPoints(edata.extensionPoint1, edata.extensionPoint2);
		GeVector3d lineDir = (edata.extensionPoint2 - edata.extensionPoint1).normalized();
		GeVector3d normal(lineDir.y, -lineDir.x, 0.0);
		if (line)
		{
			const GePoint3d projOrigin = line->closestPointTo(*data.textCenter);
			const double d1 = (*data.textCenter - projOrigin).dot(normal);

			const GePoint3d newTextCenter = *data.textCenter + offset;
			const GePoint3d projNew = line->closestPointTo(newTextCenter);
			const double d2 = (newTextCenter - projNew).dot(normal);

			data.definitionPoint += normal * (d2 - d1);
		}
		updateDim(true);
	}
	else if (ref.distanceTo(edata.extensionPoint1) < kRefThreshold)
	{
		edata.extensionPoint1 += offset;
		updateDim(true);
	}
	else if (ref.distanceTo(edata.extensionPoint2) < kRefThreshold)
	{
		edata.extensionPoint2 += offset;
		updateDim(true);
	}
}
