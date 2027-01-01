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


/// @file DmChar.cpp
/// @brief DmChar 文字字符实体类的实现

#include "TextConsts.h"
#include "DmChar.h"
#include "DmCharTemplate.h"
#include "DmCharTemplateList.h"
#include "DmCircle.h"
#include "DmDocument.h"
#include "DmFont.h"
#include "DmLine.h"
#include "DmPolyline.h"
#include "DmTriangle.h"
#include "GeometryMethods.h"
#include "IGiGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
constexpr int kGlyphArcSegments = 12;

/// @brief 用当前字形变换采样圆弧段为折线
DmPolyline* sampleTransformedArc(
    DmChar* owner,
    const DmVector& center,
    double radius,
    double startAngle,
    double endAngle,
    const GiTransform& xf,
    bool closed)
{
    if (endAngle < startAngle)
    {
        endAngle += M_PI * 2.0;
    }
    const double delta = (endAngle - startAngle) / static_cast<double>(kGlyphArcSegments);
    std::vector<DmVector> pts;
    const int count = closed ? kGlyphArcSegments : (kGlyphArcSegments + 1);
    pts.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
    {
        const double ang = startAngle + i * delta;
        pts.push_back(xf.apply(DmVector(center.x + std::cos(ang) * radius, center.y + std::sin(ang) * radius, 0.0)));
    }
    std::vector<double> bulges(static_cast<std::size_t>(closed ? pts.size() : pts.size() - 1), 0.0);
    std::vector<double> widths(bulges.size() * 2, 0.0);
    auto* poly = new DmPolyline(owner, PolylineData(pts, bulges, widths, closed));
    poly->update();
    return poly;
}
}  // namespace

DmChar::DmChar(DmCharTemplate* fontChar, DmEntity* parent)
	:DmEntity(parent) 
	, m_pCharTemplate(fontChar)
	, m_name("")
	, m_dHeight(1.0)
	, m_dWidth(1.0)
	, m_dWidthFactor(1.0)
	, m_dSlashAngle(0.0)
	, m_dNominalHeight(1.0)
	, m_isBold(false)
	, m_isItalic(false)
	, m_hasOverline(false)
	, m_hasStrikethrough(false)
	, m_hasUnderline(false)
	, m_overline(nullptr)
	, m_underline(nullptr)
	, m_strikethrough(nullptr)
	, m_pos(0.0,0.0)
{
	if (m_pCharTemplate)
	{
		m_name = m_pCharTemplate->getName();
	}
}

DmEntity* DmChar::clone() const
{
	DmChar* t = new DmChar(*this);
	t->entities.clear();
	t->m_glyphStrokes.clear();
	t->m_strokesMaterialized = false;

	// 设置下划线等装饰线
	for (auto e : entities)
	{
		DmEntity* newEnt = e->clone();
		newEnt->setParent(t);
		if (e == m_overline)
		{
			t->m_overline = static_cast<DmLine*>(newEnt);
		}
		if (e == m_underline)
		{
			t->m_underline = static_cast<DmLine*>(newEnt);
		}
		if (e == m_strikethrough)
		{
			t->m_strikethrough = static_cast<DmLine*>(newEnt);
		}
		t->entities.emplace_back(newEnt);
	}
	return t;
}

DmChar::~DmChar()
{
	clearGlyphStrokes();
	for (auto e : entities)
	{
		delete e;
	}
	entities.clear();
}

void DmChar::clearGlyphStrokes() const
{
	for (auto e : m_glyphStrokes)
	{
		delete e;
	}
	m_glyphStrokes.clear();
	m_strokesMaterialized = false;
}

void DmChar::ensureGlyphStrokes() const
{
	if (m_strokesMaterialized)
	{
		return;
	}
	m_strokesMaterialized = true;
	if (!m_pCharTemplate || m_pCharTemplate->isEmpty())
	{
		return;
	}

	auto* self = const_cast<DmChar*>(this);
	const bool visible = isVisible();
	const bool similarity = m_glyphTransform.isSimilarity();
	const double det = m_glyphTransform.a() * m_glyphTransform.d() - m_glyphTransform.b() * m_glyphTransform.c();
	const double simScale = std::hypot(m_glyphTransform.a(), m_glyphTransform.b());

	auto pushStroke = [&](DmEntity* ent, const DmEntity* source) {
		ent->setParent(self);
		ent->setPen(source->getPen(false));
		ent->setLayer(source->getLayer(false));
		ent->setVisible(visible);
		m_glyphStrokes.emplace_back(ent);
	};

	for (const DmEntity* stroke : m_pCharTemplate->strokeEntities())
	{
		if (!stroke)
		{
			continue;
		}
		const DM::EntityType type = stroke->getEntityType();
		if (type == DM::EntityTriangle)
		{
			const auto& src = static_cast<const DmTriangle*>(stroke)->getData().getPoints();
			std::array<DmVector, 3> dst;
			for (int i = 0; i < 3; ++i)
			{
				dst[i] = m_glyphTransform.apply(src[i]);
			}
			TriangleData td;
			td.setPoints(dst);
			pushStroke(new DmTriangle(self, td), stroke);
		}
		else if (type == DM::EntityPolyline)
		{
			const auto* poly = static_cast<const DmPolyline*>(stroke);
			const auto& pdata = poly->getDataConstRef();
			const auto srcBulges = pdata.getBulges();
			const bool hasArc = std::any_of(srcBulges.begin(), srcBulges.end(), [](double b) { return b != 0.0; });
			if (similarity || !hasArc)
			{
				auto verts = pdata.getVertexs();
				for (DmVector& v : verts)
				{
					v = m_glyphTransform.apply(v);
				}
				auto bulges = srcBulges;
				if (hasArc && det < 0.0)
				{
					for (double& b : bulges)
					{
						b = -b;
					}
				}
				auto lineWeights = pdata.getLineWeights();
				auto* ne = new DmPolyline(self, PolylineData(verts, bulges, lineWeights, pdata.getIsClosed()));
				ne->update();
				pushStroke(ne, stroke);
			}
			else
			{
				const int segCount = static_cast<int>(srcBulges.size());
				double bulge = 0.0;
				DmVector pt1(true), pt2(true);
				for (int i = 0; i < segCount; ++i)
				{
					poly->getSegmentInfoAt(i, bulge, pt1, pt2);
					if (bulge == 0.0)
					{
						pushStroke(new DmLine(self, m_glyphTransform.apply(pt1), m_glyphTransform.apply(pt2)), stroke);
					}
					else
					{
						DmVector center(true), normal(true);
						double radius = 0.0, startAngle = 0.0, endAngle = 0.0;
						GeometryMethods::getArcInfo(pt1, pt2, bulge, center, radius, startAngle, endAngle, normal);
						pushStroke(sampleTransformedArc(self, center, radius, startAngle, endAngle, m_glyphTransform, false), stroke);
					}
				}
			}
		}
		else if (type == DM::EntityCircle)
		{
			const auto* circle = static_cast<const DmCircle*>(stroke);
			if (similarity && simScale > DM_TOLERANCE)
			{
				pushStroke(new DmCircle(self, CircleData(m_glyphTransform.apply(circle->getCenter()), circle->getRadius() * simScale)), stroke);
			}
			else
			{
				pushStroke(sampleTransformedArc(self, circle->getCenter(), circle->getRadius(), 0.0, M_PI * 2.0, m_glyphTransform, true), stroke);
			}
		}
		else
		{
			pushStroke(stroke->clone(), stroke);
		}
	}
}

DM::EntityType DmChar::getEntityType() const
{
	return DM::EntityChar;
}

bool DmChar::isWriteSpace() const
{
	static std::set<QString> whiteSpaces = {
	QString(QChar(0x20)) /*空格*/,
	"\n",
	"\t"
	};
	auto it = whiteSpaces.find(m_name);
	if (whiteSpaces.end() == it)	
	{
		return false;
	}
	return true;
}

void DmChar::addEntity(DmEntity* e)
{
	if (e)
	{
		entities.emplace_back(e);
	}
}

void DmChar::removeEntity(DmEntity* e)
{
	if (e)
	{
		auto it = std::find(entities.begin(), entities.end(), e);
		if (it != entities.end())
		{
			delete* it;
			entities.erase(it);
		}
	}
}

QString DmChar::getName() const
{
	return m_name;
}

void DmChar::setName(const QString& name)
{
	m_name = name;
}

double DmChar::getWidth() const
{
	return m_dWidth;
}

void DmChar::setWidth(const double width)
{
	m_dWidth = width;
}

double DmChar::getHeight() const
{
	return m_dHeight;
}

void DmChar::setHeight(const double height)
{
	m_dHeight = height;
}

double DmChar::getAscender() const
{
	return m_pCharTemplate->getAscenderFactor() * getHeight();
}

double DmChar::getDescender() const
{
	return  (1.0 - m_pCharTemplate->getAscenderFactor()) * getHeight();
}

double DmChar::getWidthFactor() const
{
	return m_dWidthFactor;
}

void DmChar::setWidthFactor(const double widthFactor)
{
	m_dWidthFactor = widthFactor;
}

double DmChar::getSlashAngle() const
{
	return m_dSlashAngle;
}

void DmChar::setSlashAngle(const double slashAngle)
{
	m_dSlashAngle = slashAngle;
}

double DmChar::getNominalHeight() const
{
	return m_dNominalHeight;
}

void DmChar::setNominalHeight(const double nominalHeight)
{
	m_dNominalHeight = nominalHeight;
}

DmVector DmChar::getPosition() const
{
	return m_pos;
}

void DmChar::setPosition(const DmVector& pos)
{
	m_pos = pos;
}

bool DmChar::hasOverline() const
{
	return m_hasOverline;
}

DmLine* DmChar::getOverline() const
{
	return m_overline;
}

void DmChar::setOverline(DmLine* overline)
{
	m_overline = overline;
}

void DmChar::addOverline()
{
	if (m_overline)
	{
		return;
	}
	if (!isNewLine())	//换行不能有真实的上划线
	{
		DmVector p1(m_pos.x - CHARGAPFACTOR * m_dNominalHeight, m_pos.y + m_dNominalHeight * 1.2);
		DmVector p2(m_pos.x + m_dWidth + CHARGAPFACTOR * m_dNominalHeight, m_pos.y + m_dNominalHeight * 1.2);
		DmLine* line = new DmLine(this, p1, p2);
		DmTypedId<DmLineType> lineTypeId = pen.lineTypeId();
		if (lineTypeId.isNull())
		{
			for (const DmEntity* cur = this; cur != nullptr; cur = cur->getParent())
			{
				if (DmDocument* doc = cur->getDocument())
				{
					if (DmLineTypeTable* table = doc->getLineTypeTable())
					{
						lineTypeId = table->continuousId();
						break;
					}
				}
			}
		}
		DmPen linePen(DmColor::byBlock(), DM::LineWidth::Width00, lineTypeId);
		line->setPen(linePen);

		addEntity(line);
		m_overline = line;
	}
	m_hasOverline = true;
}

void DmChar::removeOverline()
{
	if (!m_overline)
	{
		return;
	}
	removeEntity(m_overline);
	m_overline = nullptr;
	m_hasOverline = false;
}

bool DmChar::hasUnderline() const
{
	return m_hasUnderline;
}

DmLine* DmChar::getUnderline() const
{
	return m_underline;
}

void DmChar::setUnderline(DmLine* underline)
{
	m_underline = underline;
}

void DmChar::addUnderline()
{
	if (m_underline)
	{
		return;
	}
	if (!isNewLine())
	{
		DmVector p1(m_pos.x - CHARGAPFACTOR * m_dNominalHeight, m_pos.y - m_dNominalHeight * 0.3);
		DmVector p2(m_pos.x + m_dWidth + CHARGAPFACTOR * m_dNominalHeight, m_pos.y - m_dNominalHeight * 0.3);
		DmLine* line = new DmLine(this, p1, p2);
		DmTypedId<DmLineType> lineTypeId = pen.lineTypeId();
		if (lineTypeId.isNull())
		{
			for (const DmEntity* cur = this; cur != nullptr; cur = cur->getParent())
			{
				if (DmDocument* doc = cur->getDocument())
				{
					if (DmLineTypeTable* table = doc->getLineTypeTable())
					{
						lineTypeId = table->continuousId();
						break;
					}
				}
			}
		}
		DmPen linePen(DmColor::byBlock(), DM::LineWidth::Width00, lineTypeId);
		line->setPen(linePen);

		addEntity(line);
		m_underline = line;
	}
	m_hasUnderline = true;
}

void DmChar::removeUnderline()
{
	if (!m_underline)
	{
		return;
	}
	removeEntity(m_underline);
	m_underline = nullptr;
	m_hasUnderline = false;
}

bool DmChar::hasStrikethrough() const
{
	return m_hasStrikethrough;
}

DmLine* DmChar::getStrikethrough() const
{
	return m_strikethrough;
}

void DmChar::setStrikethrough(DmLine* strikethrough)
{
	m_strikethrough = strikethrough;
}

void DmChar::addStrikethrough()
{
	if (m_strikethrough)
	{
		return;
	}
	if (!isNewLine())
	{
		DmVector p1(m_pos.x - CHARGAPFACTOR * m_dNominalHeight, m_pos.y + m_dNominalHeight * 0.5);
		DmVector p2(m_pos.x + m_dWidth + CHARGAPFACTOR * m_dNominalHeight, m_pos.y + m_dNominalHeight * 0.5);
		DmLine* line = new DmLine(this, p1, p2);
		DmTypedId<DmLineType> lineTypeId = pen.lineTypeId();
		if (lineTypeId.isNull())
		{
			for (const DmEntity* cur = this; cur != nullptr; cur = cur->getParent())
			{
				if (DmDocument* doc = cur->getDocument())
				{
					if (DmLineTypeTable* table = doc->getLineTypeTable())
					{
						lineTypeId = table->continuousId();
						break;
					}
				}
			}
		}
		DmPen linePen(DmColor::byBlock(), DM::LineWidth::Width00, lineTypeId);
		line->setPen(linePen);

		addEntity(line);
		m_strikethrough = line;
	}
	m_hasStrikethrough = true;
}

void DmChar::removeStrikethrough()
{
	if (!m_strikethrough)
	{
		return;
	}
	removeEntity(m_strikethrough);
	m_strikethrough = nullptr;
	m_hasStrikethrough = false;
}

bool DmChar::isBold() const
{
	return m_isBold;
}

void DmChar::setBold(bool bold)
{
	m_isBold = bold;
}

bool DmChar::isItalic() const
{
	return m_isItalic;
}

void DmChar::setItalic(bool italic)
{
	m_isItalic = italic;
}

bool DmChar::isContainer() const
{
	return false;
}

void DmChar::calculateBorders()
{
	resetBorders();
	if (m_pCharTemplate && !m_pCharTemplate->isEmpty())
	{
		m_pCharTemplate->expandTransformedBounds(m_glyphTransform, minV, maxV);
	}
	for (auto c : entities)
	{
		c->calculateBorders();
		minV = DmVector::minimum(c->getMin(), minV);
		maxV = DmVector::maximum(c->getMax(), maxV);
	}
}

double DmChar::getDistanceToPoint(const DmVector& coord, DmEntity** entity, DM::ResolveLevel level) const
{
	if (coord.x < maxV.x && coord.y < maxV.y && coord.x > minV.x && coord.y > minV.y)
	{
		ensureGlyphStrokes();
		double minDist = DM_MAXDOUBLE;
		double curDist = 0.0;
		for (auto e : m_glyphStrokes)
		{
			curDist = e->getDistanceToPoint(coord);
			if (curDist < minDist)
			{
				minDist = curDist;
			}
		}
		for (auto e : entities)
		{
			curDist = e->getDistanceToPoint(coord);
			if (curDist < minDist)
			{
				minDist = curDist;
			}
		}
		return minDist;
	}
	return DM_MAXDOUBLE;
}

DmVector DmChar::getNearestEndpoint(const DmVector& coord, double* dist) const
{
	return DmVector(false);
}

DmVector DmChar::getNearestPointOnEntity(const DmVector&, bool onEntity, double* dist, DmEntity** entity) const
{
	return DmVector(false);
}

DmVector DmChar::getNearestCenter(const DmVector& coord, double* dist) const
{
	return DmVector(false);
}

DmVector DmChar::getNearestMiddle(const DmVector& coord, double* dist, int middlePoints) const
{
	return DmVector(false);
}

void DmChar::setVisible(bool v)
{
	DmEntity::setVisible(v);
	for (auto e : entities)
	{
		e->setVisible(v);
	}
	for (auto e : m_glyphStrokes)
	{
		e->setVisible(v);
	}
}

void DmChar::rotate(const DmVector& center, const DmVector& angleVector)
{
	for (auto e : entities)
	{
		e->rotate(center, angleVector);
	}
	if (m_strokesMaterialized)
	{
		clearGlyphStrokes();
	}
	// 与 DmVector::rotate(center, angleVector) 相同：直接用角度向量的分量
	const GiTransform rotation(angleVector.x, angleVector.y, -angleVector.y, angleVector.x, 0.0, 0.0);
	m_glyphTransform = GiTransform::translation(center) * rotation * GiTransform::translation(center * -1.0) * m_glyphTransform;
	calculateBorders();
}

void DmChar::mirror(const DmVector& axisPoint1, const DmVector& axisPoint2)
{
	if (axisPoint1.distanceTo(axisPoint2) > DM_TOLERANCE)
	{
		for (auto e : entities)
		{
			e->mirror(axisPoint1, axisPoint2);
		}
		if (m_strokesMaterialized)
		{
			clearGlyphStrokes();
		}
		m_glyphTransform = GiTransform::mirroring(axisPoint1, axisPoint2) * m_glyphTransform;
	}
	calculateBorders();
}

std::list<DmEntity*> DmChar::getSubEntities() const
{
	ensureGlyphStrokes();
	std::list<DmEntity*> subEnts;
	for (auto e : m_glyphStrokes)
	{
		if (e->getEntityType() == DM::EntityPolyline)
		{
			std::list<DmEntity*> polySubEnts = ((DmPolyline*)e)->getSubEntities();
			subEnts.splice(subEnts.end(), polySubEnts);
		}
		else
		{
			subEnts.emplace_back(e);
		}
	}
	for (auto e : entities)
	{
		if (e->getEntityType() == DM::EntityPolyline)
		{
			std::list<DmEntity*> polySubEnts = ((DmPolyline*)e)->getSubEntities();
			subEnts.splice(subEnts.end(), polySubEnts);
		}
		else
		{
			subEnts.emplace_back(e);
		}
	}
	return subEnts;
}

DmCharTemplate* DmChar::getCharTemplate() const
{
	return m_pCharTemplate;
}

void DmChar::setCharTemplate(DmCharTemplate* templ)
{
	m_pCharTemplate = templ;
}

bool DmChar::isNewLine() const
{
	return m_name == "\n";
}

bool DmChar::isSpace() const
{
	return m_name == QString(QChar(0x20));
}

bool DmChar::isTab() const
{
	return m_name == "\t";
}

void DmChar::scale(const DmVector& center, const DmVector& factor)
{
	for (auto e : entities)
	{
		e->scale(center, factor);
	}
	if (m_strokesMaterialized)
	{
		clearGlyphStrokes();
	}
	m_dWidth *= factor.x;
	m_dHeight *= factor.y;
	m_dNominalHeight *= factor.y;
	m_pos.scale(center, factor);
	m_glyphTransform = GiTransform::scaling(factor, center) * m_glyphTransform;
	calculateBorders();
}

void DmChar::move(const DmVector& offset)
{
	for (auto e : entities)
	{
		e->move(offset);
	}
	if (m_strokesMaterialized)
	{
		clearGlyphStrokes();
	}
	m_pos.move(offset);
	m_glyphTransform = GiTransform::translation(offset) * m_glyphTransform;
	moveBorders(offset);
}

void DmChar::moveTo(const DmVector& newPos)
{
	DmVector offset = newPos - m_pos;
	move(offset);
}

const GiTransform& DmChar::getGlyphTransform() const
{
	return m_glyphTransform;
}

bool DmChar::getGlyph(const IGiFont*& font, char32_t& code) const
{
	if (!m_pCharTemplate || !m_pCharTemplate->getOwner() || !m_pCharTemplate->getOwner()->getFont())
	{
		return false;
	}
	const auto codes = m_pCharTemplate->getName().toUcs4();
	if (codes.size() != 1)
	{
		return false;
	}
	font = m_pCharTemplate->getOwner()->getFont();
	code = static_cast<char32_t>(codes.front());
	return true;
}

void DmChar::drawStrokes(IGiWorldDraw& wd, bool includeGlyphStrokes) const
{
	// 笔画与装饰线的父实体都是本字符，嵌套绘制时 ByBlock 取本字符
	if (includeGlyphStrokes)
	{
		ensureGlyphStrokes();
		for (DmEntity* e : m_glyphStrokes)
		{
			wd.geometry().draw(*e);
		}
	}
	for (DmEntity* e : entities)
	{
		wd.geometry().draw(*e);
	}
}

void DmChar::worldDraw(IGiWorldDraw& wd) const
{
	const IGiFont* font = nullptr;
	char32_t code = 0;
	const bool hasGlyph = getGlyph(font, code);
	if (hasGlyph && !m_pCharTemplate->isEmpty())
	{
		GiGlyphRun run;
		run.font = font;
		run.glyphs.push_back(GiGlyph{ code, m_glyphTransform });
		wd.geometry().glyphRun(run);
	}
	drawStrokes(wd, !hasGlyph);
}

void DmChar::drawChars(IGiWorldDraw& wd, std::span<DmChar* const> chars)
{
	/// 一串字符：按首个字符的属性画，字形合成一个字形串
	class CharRun final : public IGiDrawable
	{
	public:
		CharRun(std::span<DmChar* const> chars, const IGiFont* font)
			: m_chars(chars)
			, m_font(font)
		{
		}

		void setAttributes(IGiSubEntityTraits& traits) const override
		{
			m_chars.front()->setAttributes(traits);
		}

		void worldDraw(IGiWorldDraw& wd) const override
		{
			if (m_font)
			{
				GiGlyphRun run;
				run.font = m_font;
				for (const DmChar* c : m_chars)
				{
					// 空白字符的模板没有笔画，不占字形
					if (!c->m_pCharTemplate->isEmpty())
					{
						run.glyphs.push_back(GiGlyph{ static_cast<char32_t>(c->m_pCharTemplate->getName().toUcs4().front()),
													  c->m_glyphTransform });
					}
				}
				if (!run.glyphs.empty())
				{
					wd.geometry().glyphRun(run);
				}
			}
			for (const DmChar* c : m_chars)
			{
				c->drawStrokes(wd, m_font == nullptr);
			}
		}

	private:
		std::span<DmChar* const> m_chars;
		const IGiFont* m_font;
	};

	auto fontOf = [](const DmChar* c) -> const IGiFont* {
		const IGiFont* font = nullptr;
		char32_t code = 0;
		return c->getGlyph(font, code) ? font : nullptr;
	};
	auto sameAttributes = [](const DmChar* a, const DmChar* b) {
		return a->pen == b->pen && a->layerId() == b->layerId();
	};

	std::size_t first = 0;
	while (first < chars.size())
	{
		if (!chars[first])
		{
			++first;
			continue;
		}
		const IGiFont* font = fontOf(chars[first]);
		std::size_t last = first + 1;
		while (last < chars.size() && chars[last] && fontOf(chars[last]) == font
			&& sameAttributes(chars[first], chars[last]))
		{
			++last;
		}
		wd.geometry().draw(CharRun(chars.subspan(first, last - first), font));
		first = last;
	}
}
