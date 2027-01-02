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


/// @file DmDimAngular.cpp
/// @brief DmDimAngular 角度标注类的实现

#include<iostream>
#include<cmath>
#include "DmDimAngular.h"
#include "IDmFiler.h"
#include "Math2d.h"

#include "DmArc.h"
#include "DmLine.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "Information.h"
#include "DmSolid.h"
#include "DmBlockReference.h"
#include "DmMText.h"
#include "GeometryMethods.h"
#include "Debug.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmDimAngular, DmDimension, 0);

namespace
{
using DmDimAngularMemento = DmDataMemento<DmDimension::DmDimensionState, DmDimAngularData>;
}  // namespace

std::unique_ptr<IDmMemento> DmDimAngular::captureMemento() const
{
	return std::make_unique<DmDimAngularMemento>(captureDimensionState(), edata);
}

void DmDimAngular::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmDimAngularMemento*>(&memento);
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

DmDimAngularData::DmDimAngularData(const GePoint3d& line1StartPt, const GePoint3d& line1EndPt,
	const GePoint3d& line2StartPt, const GePoint3d& line2EndPt, const GePoint3d& ptOnArc)
{
	this->line1StartPt = line1StartPt;
	this->line1EndPt = line1EndPt;
	this->line2StartPt = line2StartPt;
	this->line2EndPt = line2EndPt;
	this->ptOnArc = ptOnArc;
}

DmDimAngular::DmDimAngular(DmEntity* parent, const DmDimensionData& d, const DmDimAngularData& ed)
	: DmDimension(parent, d)
	, edata(ed)
{
}

DmEntity* DmDimAngular::clone() const
{
	DmDimAngular* d = new DmDimAngular(*this);
	d->update();

	return d;
}

DM::EntityType DmDimAngular::getEntityType() const
{
	return DM::EntityDimAngular;
}

DmDimAngularData DmDimAngular::getEData() const
{
	return edata;
}

/// @return Center of the measured dimension.
std::optional<GePoint3d> DmDimAngular::getCenter() const
{
	return m_center;
}

GeVectorSolutions DmDimAngular::getRefPoints() const
{
	return GeVectorSolutions({ edata.ptOnArc });
}

void DmDimAngular::calculateData()
{
	if (!m_center)
	{
		return;
	}
	const GePoint3d& cPt = *m_center;
	double angleOfPtOnArc = geNormalizeAngle(std::atan2(edata.ptOnArc.y - cPt.y, edata.ptOnArc.x - cPt.x));
	GeVector3d line1Dir = (edata.line1EndPt - edata.line1StartPt).normalized();
	GeVector3d line2Dir = (edata.line2EndPt - edata.line2StartPt).normalized();
	GePoint3d line1Pt1Candidate = cPt + line1Dir * m_radius;
	GePoint3d line1Pt2Candidate = cPt - line1Dir * m_radius;
	GePoint3d line2Pt1Candidate = cPt + line2Dir * m_radius;
	GePoint3d line2Pt2Candidate = cPt - line2Dir * m_radius;
	std::vector<std::pair<GePoint3d, double>> ptsAngle;
	ptsAngle.reserve(4);
	ptsAngle.emplace_back(line1Pt1Candidate, geNormalizeAngle(std::atan2(line1Pt1Candidate.y - cPt.y, line1Pt1Candidate.x - cPt.x)));
	ptsAngle.emplace_back(line1Pt2Candidate, geNormalizeAngle(std::atan2(line1Pt2Candidate.y - cPt.y, line1Pt2Candidate.x - cPt.x)));
	ptsAngle.emplace_back(line2Pt1Candidate, geNormalizeAngle(std::atan2(line2Pt1Candidate.y - cPt.y, line2Pt1Candidate.x - cPt.x)));
	ptsAngle.emplace_back(line2Pt2Candidate, geNormalizeAngle(std::atan2(line2Pt2Candidate.y - cPt.y, line2Pt2Candidate.x - cPt.x)));
	std::sort(ptsAngle.begin(), ptsAngle.end(),
		[](const std::pair<GePoint3d, double>& item1, const std::pair<GePoint3d, double>& item2)
		{
			return item1.second < item2.second;
		});
	for (int i = 0; i < 4; i++)
	{
		auto curItem = ptsAngle.at(i);
		int nextIdx = (i + 1) % 4;
		auto nextItem = ptsAngle.at(nextIdx);
		double curAngle = curItem.second;
		double nextAngle = nextItem.second;
		bool isBetween = false;
		if (curAngle > nextAngle)
		{
			if (angleOfPtOnArc >= curAngle || angleOfPtOnArc < nextAngle)
			{
				isBetween = true;
			}
		}
		else
		{
			if (angleOfPtOnArc >= curAngle && angleOfPtOnArc < nextAngle)
			{
				isBetween = true;
			}
		}
		if (isBetween)
		{
			m_arcStartAngle = curAngle;
			m_arcEndAngle = nextAngle;
			if (curItem.first.isEqualTo(line1Pt1Candidate) || curItem.first.isEqualTo(line1Pt2Candidate))
			{
				m_arcEndPt1 = curItem.first;
				m_arcEndPt2 = nextItem.first;
			}
			else
			{
				m_arcEndPt2 = curItem.first;
				m_arcEndPt1 = nextItem.first;
			}
			m_arcEndPt1Dir = (m_arcEndPt1 - cPt).normalized();
			m_arcEndPt2Dir = (m_arcEndPt2 - cPt).normalized();
			break;
		}
	}
}

void DmDimAngular::getBoundaryLineInfos(bool& needBoundLine1, GeVector3d& boundaryLineDir1, bool& needBoundLine2, GeVector3d& boundaryLineDir2,
	double& boundaryLine1StartOffset, double& boundaryLine1EndOffset, double& boundaryLine2StartOffset, double& boundaryLine2EndOffset) const
{
	auto posInLine = [](const GePoint3d& s, const GePoint3d& e, const GePoint3d& p) -> double
	{
		const GeVector3d se = e - s;
		const double lenSq = se.lengthSq();
		if (lenSq <= GeTol::defaultTol().equalVectorSq())
		{
			return 0.0;
		}
		return (p - s).dot(se) / lenSq;
	};
	//判断是否需要标注边界
	double pos1 = posInLine(edata.line1StartPt, edata.line1EndPt, m_arcEndPt1);
	double pos2 = posInLine(edata.line2StartPt, edata.line2EndPt, m_arcEndPt2);
	needBoundLine1 = !(pos1 < 1.0 && pos1 > 0.0);
	needBoundLine2 = !(pos2 < 1.0 && pos2 > 0.0);

	//计算标注边界偏移
	if (needBoundLine1)
	{
		if (pos1 > 1.0)	//偏移为正
		{
			const double definitionOffset1 = m_arcEndPt1.distanceTo(edata.line1EndPt);
			boundaryLine1StartOffset = data.startPtOffset() <= definitionOffset1 ? data.startPtOffset() : definitionOffset1;
			if (data.isFixedBoundLineLength() && data.fixedBoundLineLength() < definitionOffset1 - data.startPtOffset())
			{
				boundaryLine1StartOffset = definitionOffset1 - data.fixedBoundLineLength();
			}
			boundaryLine1EndOffset = definitionOffset1 + data.extendDimLine();
			boundaryLineDir1 = m_arcEndPt1Dir;
		}
		else
		{
			const double definitionOffset1 = m_arcEndPt1.distanceTo(edata.line1StartPt);
			boundaryLine1StartOffset = data.startPtOffset() <= definitionOffset1 ? data.startPtOffset() : definitionOffset1;
			if (data.isFixedBoundLineLength() && data.fixedBoundLineLength() < definitionOffset1 - data.startPtOffset())
			{
				boundaryLine1StartOffset = definitionOffset1 - data.fixedBoundLineLength();
			}
			boundaryLine1EndOffset = definitionOffset1 + data.extendDimLine();
			boundaryLine1StartOffset = -boundaryLine1StartOffset;
			boundaryLine1EndOffset = -boundaryLine1EndOffset;
			boundaryLineDir1 = m_arcEndPt1Dir;
		}
	}
	else
	{
		boundaryLineDir1 = m_arcEndPt1Dir;
		boundaryLine1StartOffset = 0.0;
		boundaryLine1EndOffset = 0.0;
	}

	if (needBoundLine2)
	{
		if (pos2 > 1.0)	//偏移为正
		{
			const double definitionOffset2 = m_arcEndPt2.distanceTo(edata.line2EndPt);
			boundaryLine2StartOffset = data.startPtOffset() <= definitionOffset2 ? data.startPtOffset() : definitionOffset2;
			if (data.isFixedBoundLineLength() && data.fixedBoundLineLength() < definitionOffset2 - data.startPtOffset())
			{
				boundaryLine2StartOffset = definitionOffset2 - data.fixedBoundLineLength();
			}
			boundaryLine2EndOffset = definitionOffset2 + data.extendDimLine();
			boundaryLineDir2 = m_arcEndPt2Dir;
		}
		else
		{
			const double definitionOffset2 = m_arcEndPt2.distanceTo(edata.line2StartPt);
			boundaryLine2StartOffset = data.startPtOffset() <= definitionOffset2 ? data.startPtOffset() : definitionOffset2;
			if (data.isFixedBoundLineLength() && data.fixedBoundLineLength() < definitionOffset2 - data.startPtOffset())
			{
				boundaryLine2StartOffset = definitionOffset2 - data.fixedBoundLineLength();
			}
			boundaryLine2EndOffset = definitionOffset2 + data.extendDimLine();
			boundaryLine2StartOffset = -boundaryLine2StartOffset;
			boundaryLine2EndOffset = -boundaryLine2EndOffset;
			boundaryLineDir2 = m_arcEndPt2Dir;
		}
	}
	else
	{
		boundaryLineDir2 = m_arcEndPt2Dir;
		boundaryLine2StartOffset = 0.0;
		boundaryLine2EndOffset = 0.0;
	}
}

void DmDimAngular::updateInnerDim(const GeVector3d& boundaryLineDir1, const GeVector3d& boundaryLineDir2,
	const double boundaryLine1StartOffset, const double boundaryLine1EndOffset, const double boundaryLine2StartOffset, const double boundaryLine2EndOffset,
	bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize)
{
	const GePoint3d& cPt = *m_center;
	//生成标注线与箭头
	const GeVector3d startUnit(std::cos(m_arcStartAngle), std::sin(m_arcStartAngle), 0.0);
	const GeVector3d endUnit(std::cos(m_arcEndAngle), std::sin(m_arcEndAngle), 0.0);
	GePoint3d dimLineStartPt = cPt + startUnit * m_radius;
	GePoint3d dimLineEndPt = cPt + endUnit * m_radius;
	GeVector3d vDir1 = startUnit.rotateBy(M_PI_2);
	GeVector3d vDir2 = endUnit.rotateBy(-M_PI_2);

	DmLayer* layer = getLayer();
	const GePoint3d arrow1Pos = dimLineStartPt;
	const GePoint3d arrow2Pos = dimLineEndPt;
	DmDocument* curDoc = getDocument();
	DmBlockTable* arrowBlocks = curDoc->getDimStyleTable()->getArrowBlocks();

	DmArc* dimArc = nullptr;
	if (!data.hideDimLine1() || !data.hideDimLine2())
	{
		//标注圆弧
		dimArc = new DmArc(this, ArcData(cPt, GeVector3d::kZAxis, m_radius, m_arcStartAngle, m_arcEndAngle));
		dimArc->setLayer(layer);
		dimArc->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		addEntity(dimArc);
		//箭头
		GeVector3d arrowScale(data.arrowSize(), data.arrowSize(), 1.0);
		GeVector3d space = GeVector3d::kZero;
		DmBlockReferenceData arrow1Data(DmDimensionStyle::getArrowBlockName(data.firstArrow()), arrow1Pos, arrowScale, Math2d::correctAngle(m_arcStartAngle - M_PI_2),
			1, 1, space, arrowBlocks);
		DmBlockReference* arrow1 = new DmBlockReference(this, arrow1Data);
		arrow1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		arrow1->setLayer(layer);
		arrow1->update();
		arrow1->forcedCalculateBorders();
		addEntity(arrow1);
		DmBlockReferenceData arrow2Data(DmDimensionStyle::getArrowBlockName(data.secondArrow()), arrow2Pos, arrowScale, Math2d::correctAngle(m_arcEndAngle + M_PI_2),
			1, 1, space, arrowBlocks);
		DmBlockReference* arrow2 = new DmBlockReference(this, arrow2Data);
		arrow2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		arrow2->setLayer(layer);
		arrow2->update();
		arrow2->forcedCalculateBorders();
		addEntity(arrow2);
	}

	//移动标注文字到正确位置
	bool clipUnderLine = false;
	GePoint3d textCenterPt = GePoint3d::kOrigin;
	GeVector3d textDir = (m_arcEndPt2 - m_arcEndPt1).normalized();
	GeVector3d textOffsetDir = textDir.rotateBy(-M_PI / 2.0);
	GePoint3d centerOnArc = cPt + (m_arcEndPt1Dir + m_arcEndPt2Dir).normalized() * m_radius;
	GeVector3d tempDir;
	const double textArrowGap = data.arrowSize() * 0.5;
	DmDimensionStyleTextData::TextHorizontalPos hPos = data.textHorizontalPos();
	switch (hPos)
	{
	case DmDimensionStyleTextData::TextHorizontalPos::Mid:
		textCenterPt = centerOnArc;
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::FirstBoundaryLine:
		tempDir = ((m_arcEndPt1 - cPt) + vDir1 * (textSize.x / 2.0 + data.arrowSize() + textArrowGap)).normalized();
		textOffsetDir = tempDir;
		textDir = textOffsetDir.rotateBy(M_PI_2);
		textCenterPt = cPt + textOffsetDir * m_radius;
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::SecondBoundaryLine:
		tempDir = ((m_arcEndPt2 - cPt) + vDir2 * (textSize.x / 2.0 + data.arrowSize() + textArrowGap)).normalized();
		textOffsetDir = tempDir;
		textDir = textOffsetDir.rotateBy(M_PI_2);
		textCenterPt = cPt + textOffsetDir * m_radius;
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveFirstBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (boundaryLine1StartOffset > 0)
		{
			textCenterPt = edata.line1EndPt + boundaryLineDir1 * boundaryLine1EndOffset;
		}
		else
		{
			textCenterPt = edata.line1StartPt + boundaryLineDir1 * (-boundaryLine1EndOffset + textSize.x);
		}
		extendBoundaryLine1 = true;
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveSecondBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (boundaryLine2StartOffset)
		{
			textCenterPt = edata.line2EndPt + boundaryLineDir2 * boundaryLine2EndOffset;
		}
		else
		{
			textCenterPt = edata.line2StartPt + boundaryLineDir2 * (-boundaryLine2EndOffset + textSize.x);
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
		clipUnderLine = true;
		break;
	case DmDimensionStyleTextData::TextVerticalPos::Up:
	case DmDimensionStyleTextData::TextVerticalPos::Extern:
	case DmDimensionStyleTextData::TextVerticalPos::JIS:
		textCenterPt += textOffsetDir * (data.offsetFromDimLine() + textSize.y / 2.0);
		break;
	case DmDimensionStyleTextData::TextVerticalPos::Down:
		textCenterPt -= textOffsetDir * (data.offsetFromDimLine() + textSize.y / 2.0);
		break;
	default:
		break;
	}
	if (clipUnderLine && nullptr != dimArc)
	{
		if (hPos == DmDimensionStyleTextData::TextHorizontalPos::Mid || hPos == DmDimensionStyleTextData::TextHorizontalPos::FirstBoundaryLine || hPos == DmDimensionStyleTextData::TextHorizontalPos::SecondBoundaryLine)
		{
			bool isClip = clipArc(dimArc, textCenterPt - textDir * (textSize.x / 2.0) - textOffsetDir * (textSize.y / 2.0), textDir, textSize.x);
			if (isClip)
				removeEntity(dimArc);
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
	pText->move((textCenterPt - (textSize / 2.0)).asVector());
	pText->rotate(textCenterPt, textDir);
	data.textCenter = textCenterPt;
}

void DmDimAngular::updateOuterDim(const GeVector3d& boundaryLineDir1, const GeVector3d& boundaryLineDir2,
	const double boundaryLine1StartOffset, const double boundaryLine1EndOffset, const double boundaryLine2StartOffset, const double boundaryLine2EndOffset, bool& extendBoundaryLine1,
	bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize)
{
	const GePoint3d& cPt = *m_center;
	//生成标注线与箭头
	const GeVector3d startUnit(std::cos(m_arcStartAngle), std::sin(m_arcStartAngle), 0.0);
	const GeVector3d endUnit(std::cos(m_arcEndAngle), std::sin(m_arcEndAngle), 0.0);
	GePoint3d dimLineStartPt = cPt + startUnit * m_radius;
	GePoint3d dimLineEndPt = cPt + endUnit * m_radius;
	GeVector3d vDir1 = startUnit.rotateBy(-M_PI_2);
	GeVector3d vDir2 = endUnit.rotateBy(M_PI_2);
	DmDocument* curDoc = getDocument();
	DmBlockTable* arrowBlocks = curDoc->getDimStyleTable()->getArrowBlocks();
	double arrow1CutDist = DmDimensionStyle::getArrowCutDistance(data.firstArrow()) * data.arrowSize();
	double arrow2CutDist = DmDimensionStyle::getArrowCutDistance(data.secondArrow()) * data.arrowSize();

	DmLayer* layer = getLayer();
	const GePoint3d arrow1Pos = dimLineStartPt;
	const GePoint3d arrow2Pos = dimLineEndPt;

	DmLine* extendLine1 = nullptr;
	DmLine* extendLine2 = nullptr;
	double extendLen = data.textHeight() * 2.5;
	GePoint3d extendLine1Start = arrow1Pos + vDir1 * arrow1CutDist;
	GePoint3d extendLine1End = extendLine1Start + vDir1 * extendLen;
	GePoint3d extendLine2Start = arrow2Pos + vDir2 * arrow2CutDist;
	GePoint3d extendLine2End = extendLine2Start + vDir2 * extendLen;
	DmArc* dimArc = nullptr;
	if (!data.hideDimLine1() || !data.hideDimLine2())
	{
		//标注圆弧
		dimArc = new DmArc(this, ArcData(cPt, GeVector3d::kZAxis, m_radius, m_arcStartAngle, m_arcEndAngle));
		dimArc->setLayer(layer);
		dimArc->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		addEntity(dimArc);
		//箭头
		GeVector3d arrowScale(data.arrowSize(), data.arrowSize(), 1.0);
		GeVector3d space = GeVector3d::kZero;
		DmBlockReferenceData arrow1Data(DmDimensionStyle::getArrowBlockName(data.firstArrow()), arrow1Pos, arrowScale, Math2d::correctAngle(m_arcStartAngle + M_PI_2),
			1, 1, space, arrowBlocks);
		DmBlockReference* arrow1 = new DmBlockReference(this, arrow1Data);
		arrow1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		arrow1->setLayer(layer);
		arrow1->update();
		arrow1->forcedCalculateBorders();
		addEntity(arrow1);
		extendLine1 = new DmLine(this, extendLine1Start, extendLine1End);
		extendLine1->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		extendLine1->setLayer(layer);
		addEntity(extendLine1);

		DmBlockReferenceData arrow2Data(DmDimensionStyle::getArrowBlockName(data.secondArrow()), arrow2Pos, arrowScale, Math2d::correctAngle(m_arcEndAngle - M_PI_2),
			1, 1, space, arrowBlocks);
		DmBlockReference* arrow2 = new DmBlockReference(this, arrow2Data);
		arrow2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		arrow2->setLayer(layer);
		arrow2->update();
		arrow2->forcedCalculateBorders();
		addEntity(arrow2);
		extendLine2 = new DmLine(this, extendLine2Start, extendLine2End);
		extendLine2->setPen(DmPen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType()));
		extendLine2->setLayer(layer);
		addEntity(extendLine2);
	}

	//移动标注文字到正确位置
	bool clipUnderLine = false;
	GePoint3d textCenterPt = GePoint3d::kOrigin;
	GeVector3d textDir = (m_arcEndPt2 - m_arcEndPt1).normalized();
	GeVector3d textOffsetDir = textDir.rotateBy(-M_PI / 2.0);
	DmDimensionStyleTextData::TextHorizontalPos hPos = data.textHorizontalPos();
	switch (hPos)
	{
	case DmDimensionStyleTextData::TextHorizontalPos::FirstBoundaryLine:
		textDir = vDir1;
		textOffsetDir = textDir.rotateBy(-M_PI_2);
		textCenterPt = extendLine1End + textDir * (textSize.x / 2.0);
		if (extendLine1)
		{
			extendLine1->moveEndpoint(extendLine1End + textDir * textSize.x);
		}
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::Mid:
	case DmDimensionStyleTextData::TextHorizontalPos::SecondBoundaryLine:
		textDir = vDir2;
		textOffsetDir = textDir.rotateBy(M_PI_2);
		textCenterPt = extendLine2End + textDir * (textSize.x / 2.0);
		if (extendLine2)
		{
			extendLine2->moveEndpoint(extendLine2End + textDir * textSize.x);
		}
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveFirstBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (boundaryLine1StartOffset > 0)
		{
			textCenterPt = edata.line1EndPt + boundaryLineDir1 * boundaryLine1EndOffset;
		}
		else
		{
			textCenterPt = edata.line1StartPt + boundaryLineDir1 * (-boundaryLine1EndOffset + textSize.x);
		}
		extendBoundaryLine1 = true;
		break;
	case DmDimensionStyleTextData::TextHorizontalPos::AboveSecondBoundaryLine:
		textDir = textDir.rotateBy(M_PI / 2.0);
		textOffsetDir = textOffsetDir.rotateBy(M_PI / 2.0);
		if (boundaryLine2StartOffset)
		{
			textCenterPt = edata.line2EndPt + boundaryLineDir2 * boundaryLine2EndOffset;
		}
		else
		{
			textCenterPt = edata.line1StartPt + boundaryLineDir2 * (-boundaryLine2EndOffset + textSize.x);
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
		clipUnderLine = true;
		break;
	case DmDimensionStyleTextData::TextVerticalPos::Up:
	case DmDimensionStyleTextData::TextVerticalPos::Extern:
	case DmDimensionStyleTextData::TextVerticalPos::JIS:
		textCenterPt += textOffsetDir * (data.offsetFromDimLine() + textSize.y / 2.0);
		break;
	case DmDimensionStyleTextData::TextVerticalPos::Down:
		textCenterPt -= textOffsetDir * (data.offsetFromDimLine() + textSize.y / 2.0);
		break;
	default:
		break;
	}
	if (clipUnderLine)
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
			bool isClip = clipLine(extendLine, textCenterPt - textDir * (textSize.x / 2.0) - textOffsetDir * (textSize.y / 2.0), textDir, textSize.x);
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
	pText->move((textCenterPt - (textSize / 2.0)).asVector());
	pText->rotate(textCenterPt, textDir);
	data.textCenter = textCenterPt;
}

/// Updates the sub entities of this dimension. Called when the dimension or the position, alignment, .. changes.
/// @param autoText Automatically reposition the text label
void DmDimAngular::updateDim(bool autoText /*= false*/)
{
	Q_UNUSED(autoText)

	clear();

	//计算圆心
	m_center = GeometryMethods::getIntersectionOfTwoLine(edata.line1StartPt, edata.line1EndPt, edata.line2StartPt, edata.line2EndPt);
	if (!m_center)	//平行的时候没有圆弧圆心，不标注
	{
		return;
	}
	m_radius = m_center->distanceTo(edata.ptOnArc);
	
	//计算一些参数
	calculateData();
	
	GeVector3d boundaryLineDir1, boundaryLineDir2;
	bool needBoundLine1 = true;
	bool needBoundLine2 = true;
	double boundaryLine1StartOffset, boundaryLine1EndOffset, boundaryLine2StartOffset, boundaryLine2EndOffset;
	getBoundaryLineInfos(needBoundLine1, boundaryLineDir1, needBoundLine2, boundaryLineDir2, boundaryLine1StartOffset, boundaryLine1EndOffset, boundaryLine2StartOffset, boundaryLine2EndOffset);

	//绘制文字，获得文字范围
	double angle = Math2d::correctAngle(m_arcEndAngle - m_arcStartAngle);
	DmEntityGroup* pText = DmDimension::getTextEntity(angle);

	const GeVector3d textSize = pText->getWidthHeight();
	double txtExt = textSize.x;
	bool dimOut = false;
	double extensionDist = m_arcEndPt1.distanceTo(m_arcEndPt2);
	bool extendBoundaryLine1 = false;
	bool extendBoundaryLine2 = false;
	if (extensionDist < txtExt + data.arrowSize() * 2.5)
	{
		dimOut = true;
	}
	bool clipBoundLine = false;
	if (dimOut)
	{
		updateOuterDim(boundaryLineDir1, boundaryLineDir2, boundaryLine1StartOffset, boundaryLine1EndOffset, boundaryLine2StartOffset, boundaryLine2EndOffset, extendBoundaryLine1, extendBoundaryLine2, clipBoundLine, pText, textSize);
	}
	else
	{
		updateInnerDim(boundaryLineDir1, boundaryLineDir2, boundaryLine1StartOffset, boundaryLine1EndOffset, boundaryLine2StartOffset, boundaryLine2EndOffset, extendBoundaryLine1, extendBoundaryLine2, clipBoundLine, pText, textSize);
	}

	//绘制标注边界线
	if (!data.hideBoundLine1() && needBoundLine1)
	{
		double extendLen = 0.0;
		if (extendBoundaryLine1 && !clipBoundLine)
			extendLen = textSize.x;
		DmLine* boundLine1 = nullptr;
		if (boundaryLine1StartOffset > 0.0)
		{
			boundLine1 = new DmLine(this, edata.line1EndPt + boundaryLineDir1 * boundaryLine1StartOffset, edata.line1EndPt + boundaryLineDir1 * (boundaryLine1EndOffset + extendLen));
		}
		else
		{
			boundLine1 = new DmLine(this, edata.line1StartPt + boundaryLineDir1 * (-boundaryLine1StartOffset), edata.line1StartPt + boundaryLineDir1 * (-boundaryLine1EndOffset + extendLen));
		}
		boundLine1->setPen(DmPen(data.boundLineColor(), data.boundLineWidth(), data.boundLineType()));
		addEntity(boundLine1);
	}
	if (!data.hideBoundLine2() && needBoundLine2)
	{
		double extendLen = 0.0;
		if (extendBoundaryLine2 && !clipBoundLine)
			extendLen = textSize.x;
		DmLine* boundLine2 = nullptr;
		if (boundaryLine2StartOffset > 0.0)
		{
			boundLine2 = new DmLine(this, edata.line2EndPt + boundaryLineDir2 * boundaryLine2StartOffset, edata.line2EndPt + boundaryLineDir2 * (boundaryLine2EndOffset + extendLen));
		}
		else
		{
			boundLine2 = new DmLine(this, edata.line2StartPt + boundaryLineDir2 * (-boundaryLine2StartOffset), edata.line2StartPt + boundaryLineDir2 * (-boundaryLine2EndOffset + extendLen));
		}
		boundLine2->setPen(DmPen(data.boundLineColor(), data.boundLineWidth(), data.boundLineType()));
		addEntity(boundLine2);
	}

	calculateBorders();
}

bool DmDimAngular::transformBy(const GeMatrix3d& xform)
{
	if (!transformDimensionBase(xform))
	{
		return false;
	}
	edata.line1StartPt = xform.transformPoint(edata.line1StartPt);
	edata.line1EndPt = xform.transformPoint(edata.line1EndPt);
	edata.line2StartPt = xform.transformPoint(edata.line2StartPt);
	edata.line2EndPt = xform.transformPoint(edata.line2EndPt);
	edata.ptOnArc = xform.transformPoint(edata.ptOnArc);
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

void DmDimAngular::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
	if (ref.distanceTo(edata.ptOnArc) < 1.0e-4)
	{
		edata.ptOnArc += offset;
		updateDim(true);
	}
}

void DmDimAngular::filerOut(IDmFiler& filer) const
{
	DmDimension::filerOut(filer);

	auto writeOptPoint = [&filer](const GePoint3d& pt)
	{
		filer.writeBool(true);
		filer.writePoint3d(pt);
	};

	writeOptPoint(edata.line1StartPt);
	writeOptPoint(edata.line1EndPt);
	writeOptPoint(edata.line2StartPt);
	writeOptPoint(edata.line2EndPt);
	writeOptPoint(edata.ptOnArc);
}

void DmDimAngular::filerIn(IDmFiler& filer)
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

	edata.line1StartPt = readOptPoint();
	edata.line1EndPt = readOptPoint();
	edata.line2StartPt = readOptPoint();
	edata.line2EndPt = readOptPoint();
	edata.ptOnArc = readOptPoint();

	if (!filer.deferPostLoad())
	{
		postLoadFinalize();
	}
}
