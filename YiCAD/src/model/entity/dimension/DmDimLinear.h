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


/// @file DmDimLinear.h
/// @brief 线性标注类

#ifndef DMDIMLINEAR_H
#define DMDIMLINEAR_H

#include "DmDimension.h"
#include "DmDimensionStyle.h"

struct DmDimLinearData
{
	DmDimLinearData();
	DmDimLinearData(const GePoint3d& extensionPoint1, const GePoint3d& extensionPoint2);

	/// @brief 尺寸界线1的起点
	GePoint3d extensionPoint1 = GePoint3d::kOrigin;
	/// @brief 尺寸界线2的起点
	GePoint3d extensionPoint2 = GePoint3d::kOrigin;
};

/// @brief 线性标注
class DmDimLinear : public DmDimension
{
	TYPESYSTEM_HEADER();
public:
	DmDimLinear() = default;
	DmDimLinear(DmEntity* parent, const DmDimensionData& d, const DmDimLinearData& ed);
	virtual ~DmDimLinear() = default;

	virtual DmEntity* clone() const;

	/// @return DM::EntityDimLinear
	virtual DM::EntityType getEntityType() const;

	DmDimLinearData getEData() const;

	virtual GeVectorSolutions getRefPoints() const;

	virtual void updateDim(bool autoText = false);

	GePoint3d getExtensionPoint1() const;

	GePoint3d getExtensionPoint2() const;

	double getAngle() const;

	void setAngle(double a);

	double getDistance() const;

	bool transformBy(const GeMatrix3d& xform) override;
	virtual bool hasEndpointsWithinWindow(const GePoint3d& v1, const GePoint3d& v2);
	virtual void stretch(const GePoint3d& firstCorner, const GePoint3d& secondCorner, const GeVector3d& offset);
	virtual void moveRef(const GePoint3d& ref, const GeVector3d& offset);

	/// @brief 捕获线性标注纯内存备忘录
	std::unique_ptr<IDmMemento> captureMemento() const override;

	/// @brief 与线性标注备忘录原位交换状态
	void swapMemento(IDmMemento& memento) override;

	void filerOut(IDmFiler& filer) const override;
	void filerIn(IDmFiler& filer) override;

private:
	//内部使用
	void getBoundaryLineInfos(GePoint3d& dimLineStartPt, GePoint3d& dimLineEndPt, GeVector3d& boundaryLineDir1, GeVector3d& boundaryLineDir2,
		double& boundaryLine1StartOffset, double& boundaryLine1EndOffset, double& boundaryLine2StartOffset, double& boundaryLine2EndOffset) const;
	/// @brief 绘制内部标注（除标注界线）
	/// @param extendBoundaryLine1 [out] 延伸标注界线1（水平方向在"尺寸界线上方"才可能延伸标注界线）
	/// @param extendBoundaryLine2 [out] 延伸标注界线2
	/// @param clipUnderLine [out] 是否裁剪标注界线（只有垂直方向居中才可能裁剪）
	void updateInnerDim(const GePoint3d& dimLineStartPtTemp, const GePoint3d& dimLineEndPtTemp, const GeVector3d& boundaryLineDir1, const GeVector3d& boundaryLineDir2, const double boundaryLine1StartOffset, const double boundaryLine1EndOffset,
		const double boundaryLine2StartOffset, const double boundaryLine2EndOffset,
		bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize);
	void updateOuterDim(const GePoint3d& dimLineStartPtTemp, const GePoint3d& dimLineEndPtTemp, const GeVector3d& boundaryLineDir1, const GeVector3d& boundaryLineDir2, const double boundaryLine1StartOffset, const double boundaryLine1EndOffset,
		const double boundaryLine2StartOffset, const double boundaryLine2EndOffset,
		bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize);
protected:
	// Extended data.
	DmDimLinearData edata;
};

#endif
