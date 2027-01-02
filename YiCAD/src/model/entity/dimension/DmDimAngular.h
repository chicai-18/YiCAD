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


/// @file DmDimAngular.h
/// @brief 角度标注类

#ifndef DMDIMANGULAR_H
#define DMDIMANGULAR_H

#include "DmDimension.h"
#include "DmDimensionStyle.h"

/// @brief 角度标注的数据
struct DmDimAngularData
{
	DmDimAngularData() = default;
	DmDimAngularData(const GePoint3d& line1StartPt, const GePoint3d& line1EndPt,
		const GePoint3d& line2StartPt, const GePoint3d& line2EndPt, const GePoint3d& ptOnArc);

	GePoint3d line1StartPt = GePoint3d::kOrigin;	//所标注的直线1起点
	GePoint3d line1EndPt = GePoint3d::kOrigin;	//所标注的直线1终点
	GePoint3d line2StartPt = GePoint3d::kOrigin;	//所标注的直线2起点
	GePoint3d line2EndPt = GePoint3d::kOrigin;	//所标注的直线2终点
	GePoint3d ptOnArc = GePoint3d::kOrigin;	//标注圆弧上的一个点（用来定位标注的圆弧所在象限）
};

/// @brief 角度标注
class DmDimAngular : public DmDimension
{
	TYPESYSTEM_HEADER();
public:
	DmDimAngular() = default;
	DmDimAngular(DmEntity* parent, const DmDimensionData& d, const DmDimAngularData& ed);

	DmEntity* clone() const override;
	DM::EntityType getEntityType() const override;
	DmDimAngularData getEData() const;
	std::optional<GePoint3d> getCenter() const override;
	GeVectorSolutions getRefPoints() const override;

	void updateDim(bool autoText = false) override;

	bool transformBy(const GeMatrix3d& xform) override;
	void moveRef(const GePoint3d& ref, const GeVector3d& offset) override;

	/// @brief 捕获角度标注纯内存备忘录
	std::unique_ptr<IDmMemento> captureMemento() const override;

	/// @brief 与角度标注备忘录原位交换状态
	void swapMemento(IDmMemento& memento) override;

	void filerOut(IDmFiler& filer) const override;
	void filerIn(IDmFiler& filer) override;

private:
	/// @brief 计算一些后续需要的参数
	void calculateData();
	/// @brief 计算标注界线一些参数
	void getBoundaryLineInfos(bool& needBoundLine1, GeVector3d& boundaryLineDir1, bool& needBoundLine2, GeVector3d& boundaryLineDir2,
		double& boundaryLine1StartOffset, double& boundaryLine1EndOffset, double& boundaryLine2StartOffset, double& boundaryLine2EndOffset) const;
	/// @brief 绘制内部标注（除标注界线）
	/// @param extendBoundaryLine1 [out] 延伸标注界线1（水平方向在"尺寸界线上方"才可能延伸标注界线）
	/// @param extendBoundaryLine2 [out] 延伸标注界线2
	/// @param clipUnderLine [out] 是否裁剪标注界线（只有垂直方向居中才可能裁剪）
	void updateInnerDim(const GeVector3d& boundaryLineDir1, const GeVector3d& boundaryLineDir2, const double boundaryLine1StartOffset, const double boundaryLine1EndOffset,
		const double boundaryLine2StartOffset, const double boundaryLine2EndOffset,
		bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize);
	void updateOuterDim(const GeVector3d& boundaryLineDir1, const GeVector3d& boundaryLineDir2, const double boundaryLine1StartOffset, const double boundaryLine1EndOffset,
		const double boundaryLine2StartOffset, const double boundaryLine2EndOffset,
		bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize);

protected:
	DmDimAngularData edata;

private:
	std::optional<GePoint3d> m_center;	//圆弧中心
	double m_radius = 0.0;				//圆弧半径
	GePoint3d m_arcEndPt1 = GePoint3d::kOrigin;	//圆弧与标注线1交点
	GePoint3d m_arcEndPt2 = GePoint3d::kOrigin;	//圆弧与标注线2交点
	GeVector3d m_arcEndPt1Dir = GeVector3d::kZero;//圆心到m_arcEndPt1方向向量
	GeVector3d m_arcEndPt2Dir = GeVector3d::kZero;
	double m_arcStartAngle = 0.0;	//圆弧起始角度
	double m_arcEndAngle = 0.0;		//圆弧终止角度
};

#endif
