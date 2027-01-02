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
#include "DmRect.h"

#include "GeometryMethods.h"
#include "Math2d.h"
#include "DmMemento.h"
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

DmVector DmXline::getBasePoint()
{
	return data.getBasePoint();
}

void DmXline::setBasePoint(const DmVector& pt)
{
	data.setBasePoint(pt);
}

DmVector DmXline::getDirecion()
{
	return data.getDirection();
}

void DmXline::setDirection(const DmVector& vec)
{
	data.setDirection(vec);
}

XLineData DmXline::getData() const
{
	return data;
}

double DmXline::getAngle() const
{
	double ang = std::atan2(data.getDirection().y, data.getDirection().x);
	return Math2d::correctAngle(ang);
}

DmVectorSolutions DmXline::getRefPoints() const
{
	return DmVectorSolutions({ data.getBasePoint(), data.getBasePoint() + data.getDirection() });
}

DmVector DmXline::getNearestEndpoint(const DmVector& coord, double* dist) const
{
	return data.getBasePoint();
}

DmVector DmXline::getNearestPointOnEntity(const DmVector& coord, bool onEntity, double* dist, DmEntity** entity) const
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
		return DmVector(false);
	}

	DmVector vDir = data.getDirection().rotate(M_PI_2);
	DmVector crossPt = GeometryMethods::getIntersectionOfTwoLine(data.getBasePoint(), data.getBasePoint() + data.getDirection(), coord, coord + vDir);
	if (dist)
	{
		*dist = crossPt.distanceTo(coord);
	}
	return crossPt;
}

DmVector DmXline::getTangentDirection(const DmVector& /*point*/) const
{
	return data.direction().isZeroLength() ? DmVector(false) : data.getDirection();
}

bool DmXline::offset(const DmVector& coord, const double& distance)
{
	DmVector direction = data.getDirection();
	const double ds = direction.magnitude();
	if (ds < DM_TOLERANCE)
	{
		return false;
	}

	direction /= ds;
	const DmVector vp(coord - data.getBasePoint());
	direction.set(-direction.y, direction.x);
	if (DmVector::dotP(direction, vp) < 0.0)
	{
		direction *= -1.0;
	}

	direction *= distance;
	move(direction);
	return true;
}

DmVector DmXline::getNearestMiddle(const DmVector& coord, double* dist, int middlePoints) const
{
	return {};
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

void DmXline::moveRef(const DmVector& ref, const DmVector& offset)
{

}

Quadratic DmXline::getQuadratic() const
{
	std::vector<double> ce(3, 0.);
	auto dvp = data.getDirection();
	DmVector normal(-dvp.y, dvp.x);
	ce[0] = normal.x;
	ce[1] = normal.y;
	ce[2] = -normal.dotP(data.getBasePoint() + data.getDirection());
	return Quadratic(ce);
}

std::list<DmEntity*> DmXline::getSubEntities() const
{
	return std::list<DmEntity*>();
}

void DmXline::saveStream(OutputStream& wrt) const
{
	DmCurve::saveStream(wrt);

	auto base = data.getBasePoint();
	auto dir = data.getDirection();

	wrt << (double)base.x << (double)base.y << (double)dir.x << (double)dir.y;
}

void DmXline::restoreStream(InputStream& reader, const std::vector<PAIR>& revs)
{
	int fileRev = getRevisionId("DmXline", revs);
	if (revId > fileRev)
	{
		DmCurve::restoreStream(reader, revs);
		// 老文件格式
		restoreStreamWithRev(reader, fileRev);
	}
	else
	{
		restoreStream(reader);
	}
}

void DmXline::restoreStreamWithRev(InputStream& rdr, int rev)
{
	if (rev == 0)
	{
	}
	else //big change, e.g. change supper class of DmXline
	{
		//step1.
		// read all legacy data one by one

	}
}

void DmXline::restoreStream(InputStream& rdr)
{
	DmCurve::restoreStream(rdr);

	DmVector base(true), dir(true);
	rdr >> (double&)base.x >> (double&)base.y >> (double&)dir.x >> (double&)dir.y;

	setBasePoint(base);
	setDirection(dir);
	calculateBorders();
}

void DmXline::worldDraw(IGiWorldDraw& wd) const
{
    wd.geometry().xline(data.getBasePoint(), data.getDirection());
}
