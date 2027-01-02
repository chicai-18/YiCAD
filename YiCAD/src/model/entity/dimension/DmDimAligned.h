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


/// @file DmDimAligned.h
/// @brief 对齐标注类

#ifndef DMDIMALIGNED_H
#define DMDIMALIGNED_H

#include "DmDimension.h"
#include "DmEntityGroup.h"
#include "DmDimensionStyle.h"

/// @brief 对齐标注数据
struct DmDimAlignedData
{
	DmDimAlignedData();

	/// @para extensionPoint1 尺寸界线1的起点
	/// @para extensionPoint2 尺寸界线2的起点
	DmDimAlignedData(const GePoint3d& extensionPoint1, const GePoint3d& extensionPoint2);

	/// @brief 尺寸界线1的起点
	GePoint3d extensionPoint1 = GePoint3d::kOrigin;
	/// @brief 尺寸界线2的起点
	GePoint3d extensionPoint2 = GePoint3d::kOrigin;
};

/// @brief 对齐标注
class DmDimAligned : public DmDimension
{
	TYPESYSTEM_HEADER();
public:
	DmDimAligned() = default;
	DmDimAligned(DmEntity* parent, const DmDimensionData& d, const DmDimAlignedData& ed);

	DmEntity* clone() const override;

	///	@return DM::EntityDimAligned
	DM::EntityType getEntityType() const override;

	/// @return Copy of data that defines the aligned dimension.
	/// @see getData()
	DmDimAlignedData const& getEData() const;

	GeVectorSolutions getRefPoints() const override;

	GePoint3d const& getExtensionPoint1() const;

	GePoint3d const& getExtensionPoint2() const;

	bool transformBy(const GeMatrix3d& xform) override;
	bool hasEndpointsWithinWindow(const GePoint3d& v1, const GePoint3d& v2) override;
	void moveRef(const GePoint3d& ref, const GeVector3d& offset) override;

	virtual void updateDim(bool autoText = false) override;

	/// @brief 捕获对齐标注纯内存备忘录
	std::unique_ptr<IDmMemento> captureMemento() const override;

	/// @brief 与对齐标注备忘录原位交换状态
	void swapMemento(IDmMemento& memento) override;

	void filerOut(IDmFiler& filer) const override;
	void filerIn(IDmFiler& filer) override;

private:
	/// @brief 绘制内部标注（除标注界线）
	/// @param extendBoundaryLine1 [out] 延伸标注界线1（水平方向在"尺寸界线上方"才可能延伸标注界线）
	/// @param extendBoundaryLine2 [out] 延伸标注界线2
	/// @param clipUnderLine [out] 是否裁剪标注界线（只有垂直方向居中才可能裁剪）
	void updateInnerDim(const GeVector3d& offsetVec, const GeVector3d& boundaryLineDir, const double boundaryLineStartOffset, const double boundaryLineEndOffset,
		bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize);
	void updateOuterDim(const GeVector3d& offsetVec, const GeVector3d& boundaryLineDir, const double boundaryLineStartOffset, const double boundaryLineEndOffset,
		bool& extendBoundaryLine1, bool& extendBoundaryLine2, bool& clipBoundLine, DmEntityGroup* pText, const GeVector3d& textSize);
	
protected:
	// Extended data. 
	DmDimAlignedData edata;

};

#endif
