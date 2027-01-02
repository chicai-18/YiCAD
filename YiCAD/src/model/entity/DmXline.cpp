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


/// @file DmXline.cpp
/// @brief DmXline 无限长构造线实体类的实现

#include "DmXline.h"

#include "GeometryMethods.h"
#include "Math2d.h"
#include "DmMemento.h"
#include "IDmFiler.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmXline, DmCurve, 0)

namespace
{
using DmXlineMemento = DmDataMemento<DmEntityBaseState, XLineData>;
}  // namespace

std::unique_ptr<IDmMemento> DmXline::captureMemento() const
{
	return std::make_unique<DmXlineMemento>(captureEntityBase(), data);
}

void DmXline::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmXlineMemento*>(&memento);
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

DmXline::DmXline(DmEntity* parent, const XLineData& d)
	: DmCurve(parent)
	, data(d)
{
	calculateBorders();
}

DmXline::~DmXline()
{
}

void DmXline::calculateBorders()
{
	const GePoint3d& basePt = data.basePoint();
	const GeVector3d& dir = data.direction();
	if (dir.x == 0.0)
	{
		m_bounds = GeBox3d(GePoint3d(basePt.x, DM_MINDOUBLE, basePt.z),
						   GePoint3d(basePt.x, DM_MAXDOUBLE, basePt.z));
	}
	else if (dir.y == 0.0)
	{
		m_bounds = GeBox3d(GePoint3d(DM_MINDOUBLE, basePt.y, basePt.z),
						   GePoint3d(DM_MAXDOUBLE, basePt.y, basePt.z));
	}
	else
	{
		m_bounds = GeBox3d(GePoint3d(DM_MINDOUBLE, DM_MINDOUBLE, basePt.z),
						   GePoint3d(DM_MAXDOUBLE, DM_MAXDOUBLE, basePt.z));
	}
}

DmEntity* DmXline::clone() const
{
	DmXline* c = new DmXline(*this);
    c->resetId();
	return c;
}

DM::EntityType DmXline::getEntityType() const
{
	return DM::EntityXline;
}

GePoint3d DmXline::getBasePoint()
{
	return data.basePoint();
}

void DmXline::setBasePoint(const GePoint3d& pt)
{
	data.setBasePoint(pt);
}

GeVector3d DmXline::getDirecion()
{
	return data.direction();
}

void DmXline::setDirection(const GeVector3d& vec)
{
	data.setDirection(vec);
}

XLineData DmXline::getData() const
{
	return data;
}

double DmXline::getAngle() const
{
	double ang = std::atan2(data.direction().y, data.direction().x);
	return Math2d::correctAngle(ang);
}

GeVectorSolutions DmXline::getRefPoints() const
{
	return GeVectorSolutions({ data.basePoint(), data.basePoint() + data.direction() });
}

std::optional<GePoint3d> DmXline::getNearestEndpoint(const GePoint3d& /*coord*/, double* /*dist*/) const
{
	return data.basePoint();
}

std::optional<GePoint3d> DmXline::getNearestPointOnEntity(const GePoint3d& coord, bool /*onEntity*/, double* dist, DmEntity** entity) const
{
	if (entity)
	{
		*entity = const_cast<DmXline*>(this);
	}

	if (data.direction().lengthSq() <= GeTol::defaultTol().equalVectorSq())
	{
		if (dist)
		{
			*dist = DM_MAXDOUBLE;
		}
		return std::nullopt;
	}

	const GeVector3d vDir = data.direction().rotateBy(M_PI_2, GeVector3d::kZAxis);
	const std::optional<GePoint3d> crossPt = GeometryMethods::getIntersectionOfTwoLine(
		data.basePoint(), data.basePoint() + data.direction(), coord, coord + vDir);
	if (!crossPt)
	{
		if (dist)
		{
			*dist = DM_MAXDOUBLE;
		}
		return std::nullopt;
	}
	if (dist)
	{
		*dist = crossPt->distance2dTo(coord);
	}
	return crossPt;
}

std::optional<GeVector3d> DmXline::getTangentDirection(const GePoint3d& /*point*/) const
{
	return data.direction().isZeroLength() ? std::nullopt : std::optional<GeVector3d>(data.direction());
}

bool DmXline::offset(const GePoint3d& coord, const double& distance)
{
	GeVector3d direction = data.direction();
	const double ds = direction.length2d();
	if (ds < DM_TOLERANCE)
	{
		return false;
	}

	direction /= ds;
	const GeVector3d vp = coord - data.basePoint();
	direction = GeVector3d(-direction.y, direction.x, 0.0);
	if (direction.dot2d(vp) < 0.0)
	{
		direction *= -1.0;
	}

	direction *= distance;
	move(direction);
	return true;
}

std::optional<GePoint3d> DmXline::getNearestMiddle(const GePoint3d& /*coord*/, double* /*dist*/, int /*middlePoints*/) const
{
	return std::nullopt;
}

bool DmXline::transformBy(const GeMatrix3d& xform)
{
	if (!isValidTransform(xform))
	{
		return false;
	}
	const GeVector3d newDir = xform.transformVector(data.direction());
	if (newDir.lengthSq() <= GeTol::defaultTol().equalVectorSq())
	{
		return false;
	}
	data.setBasePoint(xform.transformPoint(data.basePoint()));
	data.setDirection(newDir);
	calculateBorders();
	return true;
}

void DmXline::rotate(const double& angle)
{
	(void)transformBy(GeMatrix3d::rotationZ(angle));
}

void DmXline::moveRef(const GePoint3d& /*ref*/, const GeVector3d& /*offset*/)
{

}

Quadratic DmXline::getQuadratic() const
{
	std::vector<double> ce(3, 0.);
	const GeVector3d& dvp = data.direction();
	const GeVector3d normal(-dvp.y, dvp.x, 0.0);
	ce[0] = normal.x;
	ce[1] = normal.y;
	ce[2] = -normal.dot2d((data.basePoint() + data.direction()).asVector());
	return Quadratic(ce);
}

void DmXline::filerOut(IDmFiler& filer) const
{
    DmCurve::filerOut(filer);
    filer.writePoint3d(data.basePoint());
    filer.writeVector3d(data.direction());
}

void DmXline::filerIn(IDmFiler& filer)
{
    DmCurve::filerIn(filer);
    data.setBasePoint(filer.readPoint3d());
    data.setDirection(filer.readVector3d());
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmXline::postLoadFinalize()
{
    calculateBorders();
}

void DmXline::worldDraw(IGiWorldDraw& wd) const
{
    wd.geometry().xline(data.getBasePoint(), data.getDirection());
}
