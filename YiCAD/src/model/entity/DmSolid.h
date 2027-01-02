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


/// @file DmSolid.h
/// @brief 填充实体类（如尺寸箭头），支持三角形和四边形

#ifndef DMSOLID_H
#define DMSOLID_H

#include <array>

#include "DmEntity.h"
#include "SolidData.h"

/// @brief 用于填充实体（如尺寸箭头）的类
class DmSolid : public DmEntity
{
	TYPESYSTEM_HEADER();

public:
	DmSolid() = default;
	DmSolid(DmEntity* parent, const SolidData& d);

	DmEntity* clone() const override;
	DM::EntityType getEntityType() const override;
	SolidData const& getData() const;
	GePoint3d getCorner(int num) const;

	std::optional<GePoint3d> getNearestEndpoint(const GePoint3d& coord, double* dist = nullptr) const override;
	std::optional<GePoint3d> getNearestPointOnEntity(const GePoint3d& coord, bool onEntity = true, double* dist = nullptr, DmEntity** entity = nullptr) const override;
	std::optional<GePoint3d> getNearestCenter(const GePoint3d& coord, double* dist = nullptr) const override;
	std::optional<GePoint3d> getNearestMiddle(const GePoint3d& coord, double* dist = nullptr, int middlePoints = 1) const override;

	double getDistanceToPoint(const GePoint3d& coord, DmEntity** entity = nullptr, DM::ResolveLevel level = DM::ResolveNone) const override;

	bool transformBy(const GeMatrix3d& xform) override;

	void calculateBorders() override;

	/// @brief Check if is intersected by v1, v2 window.
	/// @return true if is crossed false otherwise.
	bool isInCrossWindow(const GePoint3d& v1, const GePoint3d& v2) const;

	/// @brief 对于2点及凸度构成的圆弧，计算其圆弧信息（参考DmPolyline::createVertex）
	void getArcInfo(const GePoint3d& pt1, const GePoint3d& pt2, const double bulge, GePoint3d& center, double& radius, double& startAngle, double& endAngle, bool& reversed) const;

	/// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
	void worldDraw(IGiWorldDraw& wd) const override;

	/// @brief 捕获填充实体纯内存备忘录
	std::unique_ptr<IDmMemento> captureMemento() const override;

	/// @brief 与填充实体备忘录原位交换状态
	void swapMemento(IDmMemento& memento) override;

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;
    void postLoadFinalize() override;

protected:
	SolidData data;

private:
	// helper method for getNearestPointOnEntity
	bool sign(const GePoint3d& v1, const GePoint3d& v2, const GePoint3d& v3) const;
	void setDistPtr(double* dist, const double value) const;
};

#endif
