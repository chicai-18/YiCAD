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


/// @file DmXline.h
/// @brief 无限长构造线实体类

#ifndef DMXLINE_H
#define DMXLINE_H

#include <limits>

#include "DmCurve.h"
#include "XLineData.h"
#include "Quadratic.h"

/// @brief 无限长构造线
class DmXline : public DmCurve
{
	TYPESYSTEM_HEADER();

public:
	DmXline() = default;
	DmXline(DmEntity* parent, const XLineData& d);
	~DmXline();

public:
	DmEntity* clone() const override;

	/// @brief 获取实体类型
	DM::EntityType getEntityType() const override;

	// --- DmCurve 参数化 3D 曲线接口 ---
	bool isClosed() const override { return false; }
	bool hasStartPoint() const override { return false; }
	bool hasEndPoint() const override { return false; }
	double startParam() const override { return -std::numeric_limits<double>::infinity(); }
	double endParam() const override { return std::numeric_limits<double>::infinity(); }
	GePoint3d pointAtParam(double t) const override { return data.toGeLine3d().pointAtParam(t); }
	std::optional<double> paramAtPoint(const GePoint3d& pt,
	                                   const GeTol& tol = GeTol::defaultTol()) const override
	{
		return data.toGeLine3d().paramAtPoint(pt, tol);
	}
	GeVector3d firstDeriv(double t) const override { return data.toGeLine3d().firstDeriv(t); }
	double length() const override { return std::numeric_limits<double>::infinity(); }
	bool isPlanar(GePlane& outPlane) const override
	{
		outPlane = planeForLinear(data.basePoint(), data.direction());
		return true;
	}
	DmVector getTangentDirection(const DmVector& point) const override;
	bool offset(const DmVector& coord, const double& distance) override;

	/// @brief 获取线段几何数据
	XLineData getData() const;
	double getAngle() const;

	DmVector getBasePoint();
	void setBasePoint(const DmVector& pt);

	DmVector getDirecion();
	void setDirection(const DmVector& vec);

	DmVectorSolutions getRefPoints() const override;
	DmVector getNearestEndpoint(const DmVector& coord, double* dist = nullptr) const override;
	DmVector getNearestPointOnEntity(const DmVector& coord, bool onEntity = true, double* dist = nullptr, DmEntity** entity = nullptr) const override;
	DmVector getNearestMiddle(const DmVector& coord, double* dist = nullptr, int middlePoints = 1) const override;

	bool transformBy(const GeMatrix3d& xform) override;
	using DmEntity::rotate;
	void rotate(const double& angle);
	void moveRef(const DmVector& ref, const DmVector& offset) override;

	void calculateBorders() override;

	Quadratic getQuadratic() const override;

	std::list<DmEntity*> getSubEntities() const override;

	/// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
	void worldDraw(IGiWorldDraw& wd) const override;

	/// @brief 捕获无限长构造线纯内存备忘录
	std::unique_ptr<IDmMemento> captureMemento() const override;

	/// @brief 与无限长构造线备忘录原位交换状态
	void swapMemento(IDmMemento& memento) override;

	// persistent helper
	virtual void saveStream(OutputStream& wrt) const override;
	virtual void restoreStream(InputStream& reader, const std::vector<PAIR>& revs) override;
	virtual void restoreStreamWithRev(InputStream& rdr, int rev) override;
	virtual void restoreStream(InputStream& rdr) override;

protected:
	XLineData data;
};

#endif // !DMXLINE_H
