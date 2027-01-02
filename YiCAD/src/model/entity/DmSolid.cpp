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


/// @file DmSolid.cpp
/// @brief DmSolid 填充实体类的实现

#include<iostream>
#include<cmath>
#include "DmSolid.h"

#include "DmLine.h"
#include "DmArc.h"
#include "Information.h"
#include "GeometryMethods.h"
#include "Math2d.h"
#include "Debug.h"

#include "IDmFiler.h"
#include "DmMemento.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmSolid, DmEntity, 0)

namespace
{
struct DmSolidMemento final : IDmMemento
{
	DmEntityBaseState base;
	SolidData data;

	DmSolidMemento(DmEntityBaseState b, SolidData d)
		: base(std::move(b))
		, data(std::move(d))
	{
	}

	std::size_t memoryBytes() const override
	{
		return sizeof(*this) + static_cast<std::size_t>(data.getCornerSize()) * sizeof(GePoint3d);
	}
};
}  // namespace

std::unique_ptr<IDmMemento> DmSolid::captureMemento() const
{
	return std::make_unique<DmSolidMemento>(captureEntityBase(), data);
}

void DmSolid::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmSolidMemento*>(&memento);
	assert(m != nullptr);
	if (!m)
	{
		return;
	}
	swapEntityBase(m->base);
	std::swap(data, m->data);
	calculateBorders();
	bumpRevision();
}

// Default constructor.
DmSolid::DmSolid(DmEntity* /*parent*/, const SolidData& d)
	: DmEntity()
	, data(d)
{
	calculateBorders();
}

DmEntity* DmSolid::clone() const
{
	DmSolid* s = new DmSolid(*this);
    s->resetId();
	return s;
}

DM::EntityType DmSolid::getEntityType() const
{
	return DM::EntitySolid;
}

SolidData const& DmSolid::getData() const
{
	return data;
}

GePoint3d DmSolid::getCorner(int num) const
{
	return data.getCornerAt(num);
}

void DmSolid::calculateBorders()
{
	m_bounds.reset();
	for (const GePoint3d& p : data.corners())
	{
		m_bounds.addPoint(p);
	}
}

std::optional<GePoint3d> DmSolid::getNearestEndpoint(const GePoint3d& coord, double* dist /*= nullptr*/) const
{
	double minDist = DM_MAXDOUBLE;
	std::optional<GePoint3d> ret;
	const int size = data.getCornerSize();
	for (int i = 0; i < size; i++)
	{
		const GePoint3d corner = data.getCornerAt(i);
		const double curDist = corner.distance2dTo(coord);
		if (curDist < minDist)
		{
			ret = corner;
			minDist = curDist;
		}
	}

	setDistPtr(dist, minDist);

	return ret;
}

bool DmSolid::isInCrossWindow(const GePoint3d& v1, const GePoint3d& v2) const
{
	const GePoint3d vBL(std::min(v1.x, v2.x), std::min(v1.y, v2.y), 0.0);
	const GePoint3d vTR(std::max(v1.x, v2.x), std::max(v1.y, v2.y), 0.0);
	GeVectorSolutions sol;

	// Check if entity is out of window
	if (getMin().x > vTR.x || getMax().x < vBL.x || getMin().y > vTR.y || getMax().y < vBL.y)
	{
		return false;
	}

	//获得solid边界实体
	std::vector<std::unique_ptr<DmEntity>> border;
	const int size = data.getCornerSize();
	const GePoint3d p1 = data.getCornerAt(0);
	const GePoint3d p2 = data.getCornerAt(1);
	const GePoint3d p3 = data.getCornerAt(2);
	if (size == 4)
	{
		const GePoint3d p4 = data.getCornerAt(3);
		border.emplace_back(new DmLine(nullptr, LineData(p1, p2)));
		border.emplace_back(new DmLine(nullptr, LineData(p2, p4)));
		border.emplace_back(new DmLine(nullptr, LineData(p4, p3)));
		border.emplace_back(new DmLine(nullptr, LineData(p3, p1)));
	}
	else
	{
		border.emplace_back(new DmLine(nullptr, LineData(p1, p2)));
		border.emplace_back(new DmLine(nullptr, LineData(p2, p3)));
		border.emplace_back(new DmLine(nullptr, LineData(p3, p1)));
	}

	// 判断边界是否与窗体相交
	if (getMax().x > vBL.x && getMin().x < vBL.x)
	{    // left
		DmLine edge{ vBL, GePoint3d(vBL.x, vTR.y, 0.0) };
		for (auto const& line : border)
		{
			sol = Information::getIntersection(&edge, line.get(), true);
			if (sol.hasValid())
			{
				return true;
			}
		}
	}
	if (getMax().x > vTR.x && getMin().x < vTR.x)
	{    // right
		DmLine edge{ GePoint3d(vTR.x, vBL.y, 0.0), vTR };
		for (auto const& line : border)
		{
			sol = Information::getIntersection(&edge, line.get(), true);
			if (sol.hasValid())
			{
				return true;
			}
		}
	}
	if (getMax().y > vBL.y && getMin().y < vBL.y)
	{    // bottom
		DmLine edge{ vBL, GePoint3d(vTR.x, vBL.y, 0.0) };
		for (auto const& line : border)
		{
			sol = Information::getIntersection(&edge, line.get(), true);
			if (sol.hasValid())
			{
				return true;
			}
		}
	}
	if (getMax().y > vTR.y && getMin().y < vTR.y)
	{ // top
		DmLine edge{ GePoint3d(vBL.x, vTR.y, 0.0), vTR };
		for (auto const& line : border)
		{
			sol = Information::getIntersection(&edge, line.get(), true);
			if (sol.hasValid())
			{
				return true;
			}
		}
	}

	return false;
}

/// @return true if positive o zero, false if negative.
bool DmSolid::sign(const GePoint3d& v1, const GePoint3d& v2, const GePoint3d& v3) const
{
	double res = (v1.x - v3.x) * (v2.y - v3.y) - (v2.x - v3.x) * (v1.y - v3.y);	//向量v3v1 X v3v2（v3指向v1，v3指向v2，两者叉乘）

	return (res >= 0.0);
}

std::optional<GePoint3d> DmSolid::getNearestPointOnEntity(const GePoint3d& coord, bool onEntity /*= true*/, double* dist /*= nullptr*/, DmEntity** entity /*= nullptr*/) const
{
	bool isInside = GeometryMethods::isPtInside(data.corners(), coord);
	if (isInside)
	{
		setDistPtr(dist, 0.0);
		return coord;
	}

	// not inside of solid
	// Find nearest distance from each edge
	if (nullptr != entity)
	{
		*entity = const_cast<DmSolid*>(this);
	}

	std::optional<GePoint3d> ret;
	double currDist = DM_MAXDOUBLE;
	for (int i = 0, next = i + 1; i < data.getCornerSize(); ++i, ++next)
	{
		// closing edge
		if (next == data.getCornerSize())
		{
			next = 0;
		}

		const GePoint3d ci = data.getCornerAt(i);
		const GePoint3d cn = data.getCornerAt(next);
		const GeVector3d direction = cn - ci;
		const GeVector3d vpc = coord - ci;
		const double a = direction.length2dSq();
		GePoint3d proj;
		if (a < DM_TOLERANCE2)
		{
			// line too short
			proj = ci;
		}
		else
		{
			// find projection on line
			proj = ci + direction * (vpc.dot2d(direction) / a);
		}
		const double tmpDist = proj.distance2dTo(coord);
		if (tmpDist < currDist)
		{
			currDist = tmpDist;
			ret = proj;
		}
	}

	// verify this part
	const GePoint3d mn = getMin();
	const GePoint3d mx = getMax();
	if (onEntity && ret && !(ret->x >= mn.x && ret->x <= mx.x && ret->y >= mn.y && ret->y <= mx.y))
	{
		// projection point not within range, find the nearest endpoint
		ret = getNearestEndpoint(coord, dist);
		currDist = ret ? ret->distance2dTo(coord) : DM_MAXDOUBLE;
	}

	setDistPtr(dist, currDist);

	return ret;
}

std::optional<GePoint3d> DmSolid::getNearestCenter(const GePoint3d& coord, double* dist /*= nullptr*/) const
{
	Q_UNUSED(coord)
	setDistPtr(dist, DM_MAXDOUBLE);
	return std::nullopt;
}

std::optional<GePoint3d> DmSolid::getNearestMiddle(const GePoint3d& coord, double* dist /*= nullptr*/, const int middlePoints /*= 1*/) const
{
	Q_UNUSED(coord)
	Q_UNUSED(middlePoints)
	setDistPtr(dist, DM_MAXDOUBLE);
	return std::nullopt;
}

/// @return Distance from one of the boundary lines of this solid to given point.
double DmSolid::getDistanceToPoint(const GePoint3d& coord, DmEntity** entity, DM::ResolveLevel level) const
{
	Q_UNUSED(level)
	if (nullptr != entity)
	{
		*entity = const_cast<DmSolid*>(this);
	}

	double ret = 0.;
	getNearestPointOnEntity(coord, true, &ret, entity);

	return ret;
}

bool DmSolid::transformBy(const GeMatrix3d& xform)
{
	if (!isValidTransform(xform))
	{
		return false;
	}
	std::vector<GePoint3d> pts = data.corners();
	const GePoint3d refPt = pts.empty() ? (GePoint3d::kOrigin + data.normal() * data.elevation()) : pts.front();
	for (GePoint3d& p : pts)
	{
		p = xform.transformPoint(p);
	}
	GeVector3d normal = data.normal();
	double elevation = data.elevation();
	transformOcsPlane(xform, normal, elevation, &refPt);
	data.setCorners(pts);
	data.setNormal(normal);
	data.setElevation(elevation);
	calculateBorders();
	return true;
}

void DmSolid::setDistPtr(double* dist, const double value) const
{
	if (nullptr != dist)
	{
		*dist = value;
	}
}

void DmSolid::getArcInfo(const GePoint3d& pt1, const GePoint3d& pt2, const double bulge, GePoint3d& center, double& radius, double& startAngle, double& endAngle, bool& reversed) const
{
	reversed = (bulge < 0.0);
	const double alpha = atan(bulge) * 4.0;

	const GePoint3d middle = pt2 + (pt1 - pt2) * 0.5;
	const double dist = pt2.distance2dTo(pt1) / 2.0;
	double angle = Math2d::correctAngle((pt1 - pt2).angle2d());

	// alpha can't be 0.0 at this point
	radius = fabs(dist / sin(alpha / 2.0));

	double const wu = fabs(radius * radius - dist * dist);
	double h = sqrt(wu);

	if (bulge > 0.0)
	{
		angle += M_PI_2;
	}
	else
	{
		angle -= M_PI_2;
	}

	if (fabs(alpha) > M_PI)
	{
		h *= -1.0;
	}

	center = middle + GeVector3d(std::cos(angle) * h, std::sin(angle) * h, 0.0);

	startAngle = Math2d::correctAngle((pt2 - center).angle2d());
	endAngle = Math2d::correctAngle((pt1 - center).angle2d());
}

void DmSolid::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);
    filer.writeVector3d(data.normal());
    filer.writeDouble(data.elevation());
    const auto& corners = data.corners();
    filer.writeUInt32(static_cast<std::uint32_t>(corners.size()));
    for (const GePoint3d& corner : corners)
    {
        filer.writePoint3d(corner);
    }
}

void DmSolid::filerIn(IDmFiler& filer)
{
    DmEntity::filerIn(filer);
    data.setNormal(filer.readVector3d());
    data.setElevation(filer.readDouble());
    const std::uint32_t numCorners = filer.readUInt32();
    std::vector<GePoint3d> corners;
    corners.reserve(numCorners);
    for (std::uint32_t i = 0; i < numCorners; ++i)
    {
        corners.push_back(filer.readPoint3d());
    }
    data.setCorners(corners);
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmSolid::postLoadFinalize()
{
    calculateBorders();
}

void DmSolid::worldDraw(IGiWorldDraw& wd) const
{
    // 角点按多边形顺序存放（DXF 的 Z 字顺序在导入时已换成多边形顺序），以第一个角点为扇心剖分
    const std::vector<GePoint3d>& corners = data.corners();
    if (corners.size() < 3)
    {
        return;
    }
    std::vector<std::uint32_t> indices;
    indices.reserve((corners.size() - 2) * 3);
    for (std::uint32_t i = 1; i + 1 < corners.size(); ++i)
    {
        indices.insert(indices.end(), { 0u, i, i + 1 });
    }
    wd.geometry().triangles(corners, indices);
}
