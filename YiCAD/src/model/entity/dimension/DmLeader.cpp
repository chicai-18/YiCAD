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


/// @file DmLeader.cpp
/// @brief DmLeader 引线标注类的实现

#include "DmLeader.h"
#include "IDmFiler.h"

#include<iostream>

#include "Debug.h"
#include "DmLine.h"
#include "DmSolid.h"
#include "DmBlockReference.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "Math2d.h"
#include "DmMemento.h"
#include "DmTextStyle.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmLeader, DmEntity, 0);
DIM_FUNCS_IMPLEMENT(DmLeaderData)

namespace
{
struct DmLeaderMemento final : IDmMemento
{
	DmEntityBaseState base;
	DmLeaderData data;
	bool empty = true;

	DmLeaderMemento(DmEntityBaseState b,
					DmLeaderData d,
					bool e)
		: base(std::move(b))
		, data(std::move(d))
		, empty(e)
	{
	}

	std::size_t memoryBytes() const override
	{
		return sizeof(*this) + data.vertextes.capacity() * sizeof(GePoint3d);
	}
};
}  // namespace

void DmLeaderData::setDimStyle(DmDimensionStyle* style)
{
	dimStyleId = style ? DmTypedId<DmDimensionStyle>(style->getId()) : DmTypedId<DmDimensionStyle>{};
}

std::unique_ptr<IDmMemento> DmLeader::captureMemento() const
{
	return std::make_unique<DmLeaderMemento>(
		captureEntityBase(),
		data,
		empty);
}

void DmLeader::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmLeaderMemento*>(&memento);
	assert(m != nullptr);
	if (!m)
	{
		return;
	}

	swapEntityBase(m->base);
	std::swap(data, m->data);
	std::swap(empty, m->empty);

	if (getDocument() && data.vertextes.size() >= 2)
	{
		update();
	}
	else
	{
		clear();
		calculateBorders();
		bumpRevision();
	}
}

DmLeader::DmLeader(DmEntity* /*parent*/)
	: DmEntity()
	, empty(true)
{
}

DmLeader::DmLeader(DmEntity* /*parent*/, const DmLeaderData& d)
	: DmEntity()
	, data(d)
	, empty(true)
{
}

DmLeader::DmLeader(const DmLeader& other)
	: DmEntity(other)
	, data(other.data)
	, empty(other.empty)
{
}

DmLeader::~DmLeader() = default;

DmEntity* DmLeader::clone() const
{
	DmLeader* d = new DmLeader(*this);
	d->update();
	return d;
}

DM::EntityType DmLeader::getEntityType() const
{
	return DM::EntityDimLeader;
}

// Implementation of update. Updates the arrow.
void DmLeader::setDocument(DmDocument* pDoc)
{
	DmEntity::setDocument(pDoc);
	if (pDoc && pDoc->getLineTypeTable())
	{
		data.lineDataRef().fillUnsetLineTypes(pDoc->getLineTypeTable()->byLayerId());
	}
}

void DmLeader::update()
{
    bumpRevision();
	clear();

	if(data.vertextes.size() == 0)
	{ 
		return;
	}
	DmPen pen(data.dimLineColor(), data.dimLineWidth(), data.dimLineType());
	GePoint3d firstPt = data.vertextes.front();
	GePoint3d secondPt = data.vertextes.at(1);
	GeVector3d firstVec = secondPt - firstPt;
	double firstDist = firstVec.length();
	GeVector3d firstDir = (firstDist > 0.0) ? (firstVec / firstDist) : GeVector3d::kXAxis;
	//箭头
	if (firstDist > data.arrowSize())
	{
		DmDocument* curDoc = getDocument();
		DmBlockTable* arrowBlocks = curDoc->getDimStyleTable()->getArrowBlocks();
		double arrowCutDist = DmDimensionStyle::getArrowCutDistance(data.leaderArrow()) * data.arrowSize();
		GeVector3d arrowScale(data.arrowSize(), data.arrowSize(), 1.0);
		GeVector3d space = GeVector3d::kZero;
		double arrowAngle = Math2d::correctAngle(std::atan2(firstVec.y, firstVec.x) + M_PI);

		DmBlockReferenceData arrowData(DmDimensionStyle::getArrowBlockName(data.leaderArrow()), firstPt, arrowScale, arrowAngle,
			1, 1, space, arrowBlocks);
		DmBlockReference* arrow = new DmBlockReference(this, arrowData);
		arrow->setPen(pen);
		arrow->setLayer(getLayer());
		arrow->update();
		arrow->forcedCalculateBorders();
		addEntity(arrow);

		//箭头延伸的线
		if (firstDist > arrowCutDist)
		{
			GePoint3d arrowEndPt = firstPt + firstDir * arrowCutDist;
			DmLine* arrowLine = new DmLine(this, arrowEndPt, secondPt);
			addEntity(arrowLine);
			arrowLine->setPen(pen);
			arrowLine->setLayer(getLayer());
			arrowLine->update();
		}
	}
	else
	{
		//无法绘制箭头
		DmLine* line = new DmLine(this, firstPt, secondPt);
		addEntity(line);
		line->setPen(pen);
		line->setLayer(getLayer());
		line->update();
	}

	//后面的线
	if (data.vertextes.size() > 2)
	{
		for (auto it = data.vertextes.begin() + 1; it != data.vertextes.end() - 1; ++it)
		{
			DmLine* line = new DmLine(this, *it, *(it + 1));
			addEntity(line);
			line->setPen(pen);
			line->setLayer(getLayer());
			line->update();
		}
	}
	calculateBorders();
}

DmLeaderData DmLeader::getData() const
{
	return data;
}

DmLeaderData& DmLeader::getDataRef()
{
	return data;
}

void DmLeader::transferReferences(DmDocumentTransfer& transfer)
{
	data.dimStyleId = transfer.dimStyleId(data.dimStyleId);
	data.setTextStyleId(transfer.textStyleId(data.textStyleId()));
	data.setDimLineTypeId(transfer.lineTypeId(data.dimLineTypeId()));
	data.setBoundLineTypeId(transfer.lineTypeId(data.boundLineTypeId()));
}

GeVectorSolutions DmLeader::getRefPoints() const
{
	return GeVectorSolutions({ data.vertextes[0] });
}

void DmLeader::addEntity(DmEntity* e)
{
	if (e)
	{
		m_entities.addEntity(e);
	}
}

void DmLeader::clear()
{
	m_entities.clear();
}

//bool DmLeader::hasArrowHead()
//{
//	return data.arrowHead;
//}

/// @brief Adds a vertex from the endpoint of the last element or sets the startpoint to the point 'v'.
///	The very first vertex added is the starting point.
/// @param v vertex coordinate
/// @return Pointer to the entity that was added or nullptr if this was the first vertex added.
DmEntity* DmLeader::addVertex(const GePoint3d& v)
{
	DmEntity* entity = nullptr;
	static GePoint3d last = GePoint3d::kOrigin;

	if (empty)
	{
		last = v;
		empty = false;
	}
	else
	{
		// add line to the leader:
		entity = new DmLine(this, last, v);
		entity->setPen(DmPen::invalid());
		entity->setLayer(nullptr);
		addEntity(entity);

		if (m_entities.size() == 1 /*&& hasArrowHead()*/)
		{
			update();
		}

		last = v;
	}

	return entity;
}

void DmLeader::calculateBorders()
{
	m_entities.calculateBorders();
	m_bounds = m_entities.boundingBox();
}

double DmLeader::getDistanceToPoint(const GePoint3d& coord, DmEntity** entity, DM::ResolveLevel level) const
{
	double minDist = DM_MAXDOUBLE;
	for (auto e : m_entities)
	{
		const double curDist = e->getDistanceToPoint(coord);
		if (curDist < minDist)
		{
			minDist = curDist;
		}
	}
	return minDist;
}

std::optional<GePoint3d> DmLeader::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
	return m_entities.getNearestEndpoint(coord, dist);
}

std::optional<GePoint3d> DmLeader::getNearestPointOnEntity(const GePoint3d& coord, bool onEntity, double* dist, DmEntity** entity) const
{
	double minDist = DM_MAXDOUBLE;
	double curDist = DM_MAXDOUBLE;
	std::optional<GePoint3d> res;
	for (auto e : m_entities)
	{
		const auto temp = e->getNearestPointOnEntity(coord, true, &curDist);
		if (temp && curDist < minDist)
		{
			minDist = curDist;
			res = temp;
		}
	}
	if (dist)
	{
		*dist = minDist;
	}
	return res;
}

std::optional<GePoint3d> DmLeader::getNearestCenter(const GePoint3d& coord, double* dist) const
{
	return m_entities.getNearestCenter(coord, dist);
}

std::optional<GePoint3d> DmLeader::getNearestMiddle(const GePoint3d& coord, double* dist, int middlePoints) const
{
	return m_entities.getNearestMiddle(coord, dist, middlePoints);
}

void DmLeader::setVisible(bool v)
{
	DmEntity::setVisible(v);
	m_entities.setVisible(v);
}

void DmLeader::setNormal(const GeVector3d& n) noexcept
{
	data.normal = (std::isfinite(n.x) && std::isfinite(n.y) && std::isfinite(n.z)
		&& n.lengthSq() > GeTol::defaultTol().equalVectorSq())
		? n.normalized()
		: GeVector3d::kZAxis;
}

bool DmLeader::transformBy(const GeMatrix3d& xform)
{
	if (!isValidTransform(xform))
	{
		return false;
	}
	const GePoint3d refPt = !data.vertextes.empty()
		? data.vertextes.front()
		: (GePoint3d::kOrigin + data.normal * data.elevation);
	for (auto& v : data.vertextes)
	{
		v = xform.transformPoint(v);
	}
	transformOcsPlane(xform, data.normal, data.elevation, &refPt);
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

void DmLeader::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
	if (!data.vertextes.empty() && ref.distanceTo(data.vertextes[0]) < 1.0e-4)
	{
		data.vertextes[0] = data.vertextes[0] + offset;
		update();
	}
}

void DmLeader::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
	for (DmEntity* ent : m_entities)
	{
		if (!ent)
		{
			continue;
		}
		std::unique_ptr<DmEntity> copy(ent->clone());
		copy->resetId();
		out.push_back(std::move(copy));
	}
}

std::string DmLeader::arrowToString(DM::ArrowType arrowType)
{
	//参考AutoCAD系统变量"DIMBLK"
	std::map<DM::ArrowType, std::string> map{
		{DM::ArrowType::ClosedFilled, ""},
		{DM::ArrowType::Closed, "_CLOSED"},
		{DM::ArrowType::ClosedBlank, "_CLOSEDBLANK"},
		{DM::ArrowType::Dot, "_DOT"},
		{DM::ArrowType::ArchitecturalTick, "_ARCHTICK"},
		{DM::ArrowType::Oblique, "_OBLIQUE"},
		{DM::ArrowType::Open, "_OPEN"},
		{DM::ArrowType::OriginIndicator, "_ORIGIN"},
		{DM::ArrowType::OriginIndicator2, "_ORIGIN2"},
		{DM::ArrowType::RightAngle, "_OPEN90"},
		{DM::ArrowType::Open30, "_OPEN30"},
		{DM::ArrowType::DotSmall, "_DOTSMALL"},
		{DM::ArrowType::DotBlank, "_DOTBLANK"},
		{DM::ArrowType::DotSmallBlank, "_SMALL"},
		{DM::ArrowType::Box, "_BOXBLANK"},
		{DM::ArrowType::BoxFilled, "_BOXFILLED"},
		{DM::ArrowType::DatumTriangle, "_DATUMBLANK"},
		{DM::ArrowType::DatumTriangleFilled, "_DATUMFILLED"},
		{DM::ArrowType::Integral, "_INTEGRAL"},
		{DM::ArrowType::None, "_NONE"},
	};
	auto it = map.find(arrowType);
	if (it != map.end())
	{
		return it->second;
	}
	else
	{
		return "";
	}
}

DM::ArrowType DmLeader::stringToArrow(const std::string& arrowName)
{
	//参考AutoCAD系统变量"DIMBLK"
	static std::map< std::string, DM::ArrowType> map{
		{"", DM::ArrowType::ClosedFilled},
		{"_CLOSED", DM::ArrowType::Closed},
		{"_CLOSEDBLANK", DM::ArrowType::ClosedBlank},
		{"_DOT", DM::ArrowType::Dot},
		{"_ARCHTICK", DM::ArrowType::ArchitecturalTick},
		{"_OBLIQUE", DM::ArrowType::Oblique},
		{"_OPEN", DM::ArrowType::Open},
		{"_ORIGIN", DM::ArrowType::OriginIndicator},
		{"_ORIGIN2", DM::ArrowType::OriginIndicator2},
		{"_OPEN90", DM::ArrowType::RightAngle},
		{"_OPEN30", DM::ArrowType::Open30},
		{"_DOTSMALL", DM::ArrowType::DotSmall},
		{"_DOTBLANK", DM::ArrowType::DotBlank},
		{"_SMALL", DM::ArrowType::DotSmallBlank},
		{"_BOXBLANK", DM::ArrowType::Box},
		{"_BOXFILLED", DM::ArrowType::BoxFilled},
		{"_DATUMBLANK", DM::ArrowType::DatumTriangle},
		{"_DATUMFILLED", DM::ArrowType::DatumTriangleFilled},
		{"_INTEGRAL", DM::ArrowType::Integral},
		{"_NONE", DM::ArrowType::None},
	};
	std::string arrowNameUpper(arrowName.size(), 0);
	std::transform(arrowName.begin(), arrowName.end(), arrowNameUpper.begin(), std::bind(&std::toupper<char>, std::placeholders::_1, std::locale()));  //此转换不支持中文，但是此处没有中文，所以没事
	auto it = map.find(arrowNameUpper);
	if (it != map.end())
	{
		return it->second;
	}
	else
	{
		return DM::ArrowType::ClosedFilled;
	}
}

void DmLeader::filerOut(IDmFiler& filer) const
{
	DmEntity::filerOut(filer);

	filer.writeHardPointerId(data.dimStyleId);
	filer.writeVector3d(data.normal);
	filer.writeDouble(data.elevation);
	DmDimensionStyle::filerOutDimVars(
		filer,
		data.lineDataConstRef(),
		data.arrowDataConstRef(),
		data.textDataConstRef(),
		data.unitDataConstRef());

	filer.writeUInt32(static_cast<std::uint32_t>(data.vertextes.size()));
	for (const auto& pt : data.vertextes)
	{
		filer.writeBool(true);
		filer.writePoint3d(pt);
	}
}

void DmLeader::filerIn(IDmFiler& filer)
{
	DmEntity::filerIn(filer);

	data.dimStyleId = filer.readHardPointerTypedId<DmDimensionStyle>();
	setNormal(filer.readVector3d());
	data.elevation = filer.readDouble();
	DmDimensionStyle::filerInDimVars(
		filer,
		data.lineDataRef(),
		data.arrowDataRef(),
		data.textDataRef(),
		data.unitDataRef());

	const std::uint32_t count = filer.readUInt32();
	data.vertextes.clear();
	data.vertextes.reserve(count);
	for (std::uint32_t i = 0; i < count; ++i)
	{
		if (filer.readBool())
		{
			data.vertextes.emplace_back(filer.readPoint3d());
		}
		else
		{
			data.vertextes.emplace_back(GePoint3d::kOrigin);
		}
	}
	empty = data.vertextes.empty();

	if (!filer.deferPostLoad())
	{
		postLoadFinalize();
	}
}

void DmLeader::postLoadFinalize()
{
	if (DmDocument* doc = getDocument())
	{
		if (DmLineTypeTable* table = doc->getLineTypeTable())
		{
			data.lineDataRef().fillUnsetLineTypes(table->getLineTypeByLayer());
		}
		if (data.vertextes.size() >= 2)
		{
			update();
		}
		else
		{
			calculateBorders();
		}
	}
	else
	{
		calculateBorders();
	}
}

//DmLeaderData::DmLeaderData(bool arrowHeadFlag)
//{
//	arrowHead = arrowHeadFlag;
//}

DmLeaderData::DmLeaderData(DmTypedId<DmDimensionStyle> styleId, const std::vector<GePoint3d>& _vertexes)
	: dimStyleId(styleId)
	, vertextes(_vertexes)
{
}

DmLeaderData::DmLeaderData(DmDimensionStyle* style, const std::vector<GePoint3d>& _vertexes)
	: dimStyleId(style ? DmTypedId<DmDimensionStyle>(style->getId()) : DmTypedId<DmDimensionStyle>{})
	, vertextes(_vertexes)
{
}

void DmLeader::worldDraw(IGiWorldDraw& wd) const
{
    for (const DmEntity* e : m_entities)
    {
        if (e)
        {
            wd.geometry().draw(*e);
        }
    }
}
