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
/// @brief 轻量文字字符排版节点类的实现

#include "DmChar.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "DmCharTemplate.h"
#include "DmCharTemplateList.h"
#include "DmCircle.h"
#include "DmDocument.h"
#include "DmEntity.h"
#include "DmFont.h"
#include "DmLine.h"
#include "DmLineTypeTable.h"
#include "DmMTextLine.h"
#include "DmMTextParagraph.h"
#include "DmPen.h"
#include "DmPolyline.h"
#include "DmSolid.h"
#include "DmText.h"
#include "DmTextLayoutIter.h"
#include "GeInterop.h"
#include "GeTol.h"
#include "GeometryMethods.h"
#include "IGiDrawable.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"
#include "TextConsts.h"

namespace
{
constexpr int kGlyphArcSegments = 12;

/// @brief 用当前字形变换采样圆弧段为折线
std::unique_ptr<DmPolyline> sampleTransformedArc(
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
    auto poly = std::make_unique<DmPolyline>(nullptr, PolylineData(pts, bulges, widths, closed));
    poly->update();
    return poly;
}

/// @brief 克隆单条装饰线实体
std::unique_ptr<DmLine> cloneLine(const std::unique_ptr<DmLine>& src)
{
    if (!src)
    {
        return nullptr;
    }
    return std::unique_ptr<DmLine>(static_cast<DmLine*>(src->clone()));
}

/// @brief 将单条实体分解/克隆追加到输出向量
void appendExplodedEntity(const DmEntity* e, std::vector<std::unique_ptr<DmEntity>>& out)
{
    if (!e)
    {
        return;
    }
    if (e->getEntityType() == DM::EntityPolyline)
    {
        static_cast<const DmPolyline*>(e)->explode(out);
    }
    else
    {
        std::unique_ptr<DmEntity> copy(e->clone());
        copy->resetId();
        out.push_back(std::move(copy));
    }
}
}  // namespace

DmChar::DmChar(DmCharTemplate* fontChar, DmMTextLine* ownerLine)
    : m_pCharTemplate(fontChar)
    , m_ownerLine(ownerLine)
{
    if (m_pCharTemplate)
    {
        m_name = m_pCharTemplate->getName();
    }
}

DmChar::~DmChar() = default;

DmMTextParagraph* DmChar::ownerParagraph() const noexcept
{
    return m_ownerLine ? m_ownerLine->ownerParagraph() : nullptr;
}

DmDocument* DmChar::ownerDocument() const noexcept
{
    if (m_ownerText)
    {
        return m_ownerText->getDocument();
    }
    return m_ownerLine ? m_ownerLine->ownerDocument() : nullptr;
}

std::unique_ptr<DmChar> DmChar::clone() const
{
    auto copy = std::make_unique<DmChar>(m_pCharTemplate, nullptr);
    copy->m_name = m_name;
    copy->m_style = m_style;
    copy->m_dHeight = m_dHeight;
    copy->m_dWidth = m_dWidth;
    copy->m_hasOverline = m_hasOverline;
    copy->m_hasUnderline = m_hasUnderline;
    copy->m_hasStrikethrough = m_hasStrikethrough;
    copy->m_pos = m_pos;
    copy->m_bounds = m_bounds;
    copy->m_glyphTransform = m_glyphTransform;
    copy->m_overline = cloneLine(m_overline);
    copy->m_underline = cloneLine(m_underline);
    copy->m_strikethrough = cloneLine(m_strikethrough);
    return copy;
}

void DmChar::clearGlyphStrokes() const
{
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

    const bool similarity = m_glyphTransform.isSimilarity();
    const double det = m_glyphTransform.a() * m_glyphTransform.d() - m_glyphTransform.b() * m_glyphTransform.c();
    const double simScale = std::hypot(m_glyphTransform.a(), m_glyphTransform.b());

    auto pushStroke = [&](std::unique_ptr<DmEntity> ent, const DmEntity* source) {
        ent->setPen(source->getPen(false));
        ent->setLayer(source->getLayer(false));
        m_glyphStrokes.emplace_back(std::move(ent));
    };

    const DmPen triPen(DmColor::byBlock(), DM::Width00, DmTypedId<DmLineType>{});
    for (const GeTriangle3d& tri : m_pCharTemplate->triangles())
    {
        const std::vector<DmVector> dst = {
            m_glyphTransform.apply(toDmVector(tri.a)),
            m_glyphTransform.apply(toDmVector(tri.b)),
            m_glyphTransform.apply(toDmVector(tri.c))
        };
        auto solid = std::make_unique<DmSolid>(nullptr, SolidData(dst));
        solid->setPen(triPen);
        solid->setLayer(nullptr);
        m_glyphStrokes.emplace_back(std::move(solid));
    }

    for (const auto& strokePtr : m_pCharTemplate->strokeEntities())
    {
        const DmEntity* stroke = strokePtr.get();
        if (!stroke)
        {
            continue;
        }
        const DM::EntityType type = stroke->getEntityType();
        if (type == DM::EntityPolyline)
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
                auto ne = std::make_unique<DmPolyline>(nullptr, PolylineData(verts, bulges, lineWeights, pdata.getIsClosed()));
                ne->update();
                pushStroke(std::move(ne), stroke);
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
                        pushStroke(std::make_unique<DmLine>(nullptr, m_glyphTransform.apply(pt1), m_glyphTransform.apply(pt2)), stroke);
                    }
                    else
                    {
                        DmVector center(true), normal(true);
                        double radius = 0.0, startAngle = 0.0, endAngle = 0.0;
                        GeometryMethods::getArcInfo(pt1, pt2, bulge, center, radius, startAngle, endAngle, normal);
                        pushStroke(sampleTransformedArc(center, radius, startAngle, endAngle, m_glyphTransform, false), stroke);
                    }
                }
            }
        }
        else if (type == DM::EntityCircle)
        {
            const auto* circle = static_cast<const DmCircle*>(stroke);
            if (similarity && simScale > DM_TOLERANCE)
            {
                pushStroke(std::make_unique<DmCircle>(nullptr, CircleData(m_glyphTransform.apply(circle->getCenter()), circle->getRadius() * simScale)), stroke);
            }
            else
            {
                pushStroke(sampleTransformedArc(circle->getCenter(), circle->getRadius(), 0.0, M_PI * 2.0, m_glyphTransform, true), stroke);
            }
        }
        else
        {
            pushStroke(std::unique_ptr<DmEntity>(stroke->clone()), stroke);
        }
    }
}

bool DmChar::isWriteSpace() const
{
    static const std::set<QString> whiteSpaces = {
        QString(QChar(0x20)) /*空格*/,
        "\n",
        "\t"
    };
    return whiteSpaces.find(m_name) != whiteSpaces.end();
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

void DmChar::setWidth(double width)
{
    m_dWidth = width;
}

double DmChar::getHeight() const
{
    return m_dHeight;
}

void DmChar::setHeight(double height)
{
    m_dHeight = height;
}

double DmChar::getAscender() const
{
    return m_pCharTemplate ? m_pCharTemplate->getAscenderFactor() * getHeight() : 0.0;
}

double DmChar::getDescender() const
{
    return m_pCharTemplate ? (1.0 - m_pCharTemplate->getAscenderFactor()) * getHeight() : 0.0;
}

DmVector DmChar::getPosition() const
{
    return m_pos;
}

void DmChar::setPosition(const DmVector& pos)
{
    m_pos = pos;
}

DmTypedId<DmLineType> DmChar::resolveDecorationLineTypeId() const
{
    if (!m_style.lineTypeId.isNull())
    {
        return m_style.lineTypeId;
    }
    if (DmDocument* doc = ownerDocument())
    {
        if (DmLineTypeTable* table = doc->getLineTypeTable())
        {
            return table->continuousId();
        }
    }
    return DmTypedId<DmLineType>{};
}

void DmChar::addOverline()
{
    if (m_overline)
    {
        return;
    }
    if (!isNewLine())  // 换行不能有真实的上划线
    {
        const DmVector p1(m_pos.x - CHARGAPFACTOR * m_style.nominalHeight, m_pos.y + m_style.nominalHeight * 1.2);
        const DmVector p2(m_pos.x + m_dWidth + CHARGAPFACTOR * m_style.nominalHeight, m_pos.y + m_style.nominalHeight * 1.2);
        auto line = std::make_unique<DmLine>(nullptr, p1, p2);
        line->setPen(DmPen(DmColor::byBlock(), DM::LineWidth::Width00, resolveDecorationLineTypeId()));
        m_overline = std::move(line);
    }
    m_hasOverline = true;
}

void DmChar::removeOverline()
{
    if (!m_overline)
    {
        return;
    }
    m_overline.reset();
    m_hasOverline = false;
}

void DmChar::addUnderline()
{
    if (m_underline)
    {
        return;
    }
    if (!isNewLine())
    {
        const DmVector p1(m_pos.x - CHARGAPFACTOR * m_style.nominalHeight, m_pos.y - m_style.nominalHeight * 0.3);
        const DmVector p2(m_pos.x + m_dWidth + CHARGAPFACTOR * m_style.nominalHeight, m_pos.y - m_style.nominalHeight * 0.3);
        auto line = std::make_unique<DmLine>(nullptr, p1, p2);
        line->setPen(DmPen(DmColor::byBlock(), DM::LineWidth::Width00, resolveDecorationLineTypeId()));
        m_underline = std::move(line);
    }
    m_hasUnderline = true;
}

void DmChar::removeUnderline()
{
    if (!m_underline)
    {
        return;
    }
    m_underline.reset();
    m_hasUnderline = false;
}

void DmChar::addStrikethrough()
{
    if (m_strikethrough)
    {
        return;
    }
    if (!isNewLine())
    {
        const DmVector p1(m_pos.x - CHARGAPFACTOR * m_style.nominalHeight, m_pos.y + m_style.nominalHeight * 0.5);
        const DmVector p2(m_pos.x + m_dWidth + CHARGAPFACTOR * m_style.nominalHeight, m_pos.y + m_style.nominalHeight * 0.5);
        auto line = std::make_unique<DmLine>(nullptr, p1, p2);
        line->setPen(DmPen(DmColor::byBlock(), DM::LineWidth::Width00, resolveDecorationLineTypeId()));
        m_strikethrough = std::move(line);
    }
    m_hasStrikethrough = true;
}

void DmChar::removeStrikethrough()
{
    if (!m_strikethrough)
    {
        return;
    }
    m_strikethrough.reset();
    m_hasStrikethrough = false;
}

void DmChar::calculateBorders()
{
    m_bounds.reset();
    if (m_pCharTemplate && !m_pCharTemplate->isEmpty())
    {
        m_pCharTemplate->expandTransformedBounds(m_glyphTransform, m_bounds);
    }
    for (const DmLine* dec : { m_overline.get(), m_underline.get(), m_strikethrough.get() })
    {
        if (dec)
        {
            const_cast<DmLine*>(dec)->calculateBorders();
            m_bounds.merge(dec->boundingBox());
        }
    }
}

DmVector DmChar::getMin() const
{
    if (m_bounds.isEmpty())
    {
        return DmVector(DM_MAXDOUBLE, DM_MAXDOUBLE, DM_MAXDOUBLE);
    }
    return toDmVector(m_bounds.minPoint());
}

DmVector DmChar::getMax() const
{
    if (m_bounds.isEmpty())
    {
        return DmVector(DM_MINDOUBLE, DM_MINDOUBLE, DM_MINDOUBLE);
    }
    return toDmVector(m_bounds.maxPoint());
}

double DmChar::getDistanceToPoint(const DmVector& coord) const
{
    if (!m_bounds.isEmpty()
        && coord.x < m_bounds.maxPoint().x && coord.y < m_bounds.maxPoint().y
        && coord.x > m_bounds.minPoint().x && coord.y > m_bounds.minPoint().y)
    {
        ensureGlyphStrokes();
        double minDist = DM_MAXDOUBLE;
        for (const auto& e : m_glyphStrokes)
        {
            if (e)
            {
                const double curDist = e->getDistanceToPoint(coord);
                if (curDist < minDist)
                {
                    minDist = curDist;
                }
            }
        }
        for (const DmLine* dec : { m_overline.get(), m_underline.get(), m_strikethrough.get() })
        {
            if (dec)
            {
                const double curDist = dec->getDistanceToPoint(coord);
                if (curDist < minDist)
                {
                    minDist = curDist;
                }
            }
        }
        return minDist;
    }
    return DM_MAXDOUBLE;
}

bool DmChar::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTextLayoutTransform(xform))
    {
        return false;
    }
    if (m_overline)
    {
        (void)m_overline->transformBy(xform);
    }
    if (m_underline)
    {
        (void)m_underline->transformBy(xform);
    }
    if (m_strikethrough)
    {
        (void)m_strikethrough->transformBy(xform);
    }
    if (m_strokesMaterialized)
    {
        clearGlyphStrokes();
    }
    const double scaleX = xform.transformVector(GeVector3d::kXAxis).length();
    const double scaleY = xform.transformVector(GeVector3d::kYAxis).length();
    if (std::fabs(scaleX - 1.0) > 1.0e-12)
    {
        m_dWidth *= scaleX;
    }
    if (std::fabs(scaleY - 1.0) > 1.0e-12)
    {
        m_dHeight *= scaleY;
        m_style.nominalHeight *= scaleY;
    }
    m_pos = toDmVector(xform.transformPoint(toGePoint3d(m_pos)));
    m_glyphTransform = GiTransform::fromGeMatrix3d(xform) * m_glyphTransform;
    calculateBorders();
    return true;
}

void DmChar::move(const DmVector& offset)
{
    if (!offset.valid)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::translation(toGeVector3d(offset)));
}

void DmChar::rotate(const DmVector& center, const DmVector& angleVector)
{
    if (!center.valid || !angleVector.valid || angleVector.squared() <= 1.0e-24)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::rotationZ(std::atan2(angleVector.y, angleVector.x), toGePoint3d(center)));
}

void DmChar::scale(const DmVector& center, const DmVector& factor)
{
    if (!center.valid || !factor.valid)
    {
        return;
    }
    (void)transformBy(makeTextLayoutScaleMatrix(center, factor));
}

void DmChar::mirror(const DmVector& axisPoint1, const DmVector& axisPoint2)
{
    if (!axisPoint1.valid || !axisPoint2.valid)
    {
        return;
    }
    const GePoint3d p1 = toGePoint3d(axisPoint1);
    const GePoint3d p2 = toGePoint3d(axisPoint2);
    if (p1.distanceTo(p2) <= GeTol::defaultTol().equalPoint)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::mirroring(p1, p2));
}

void DmChar::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    ensureGlyphStrokes();
    for (const auto& e : m_glyphStrokes)
    {
        appendExplodedEntity(e.get(), out);
    }
    for (const DmLine* dec : { m_overline.get(), m_underline.get(), m_strikethrough.get() })
    {
        appendExplodedEntity(dec, out);
    }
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

void DmChar::moveTo(const DmVector& newPos)
{
    move(newPos - m_pos);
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

void DmChar::applyAttributes(IGiSubEntityTraits& traits) const
{
    traits.setColor(m_style.color);
    traits.setLineWeight(m_style.lineWeight);
    traits.setLineType(m_style.lineTypeId);
    traits.setLayer(DmTypedId<DmLayer>{});
}

void DmChar::drawStrokes(IGiWorldDraw& wd, bool includeGlyphStrokes) const
{
    // 笔画与装饰线的父上下文都是本字符，嵌套绘制时 ByBlock 取本字符
    if (includeGlyphStrokes)
    {
        ensureGlyphStrokes();
        for (const auto& e : m_glyphStrokes)
        {
            if (e)
            {
                wd.geometry().draw(*e);
            }
        }
    }
    for (const DmLine* dec : { m_overline.get(), m_underline.get(), m_strikethrough.get() })
    {
        if (dec)
        {
            wd.geometry().draw(*dec);
        }
    }
}

void DmChar::drawChars(IGiWorldDraw& wd, std::span<const DmChar* const> chars)
{
    /// @brief 一串相邻且渲染属性、字体相同的字符，合并成一个字形串发射
    class CharRun final : public IGiDrawable
    {
    public:
        CharRun(std::span<const DmChar* const> chars, const IGiFont* font)
            : m_chars(chars)
            , m_font(font)
        {
        }

        void setAttributes(IGiSubEntityTraits& traits) const override
        {
            m_chars.front()->applyAttributes(traits);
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
                    if (c->m_pCharTemplate && !c->m_pCharTemplate->isEmpty())
                    {
                        run.glyphs.push_back(GiGlyph{
                            static_cast<char32_t>(c->m_pCharTemplate->getName().toUcs4().front()),
                            c->m_glyphTransform
                        });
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
        std::span<const DmChar* const> m_chars;
        const IGiFont* m_font;
    };

    auto fontOf = [](const DmChar* c) -> const IGiFont* {
        const IGiFont* font = nullptr;
        char32_t code = 0;
        return c->getGlyph(font, code) ? font : nullptr;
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
            && chars[first]->m_style.hasSameRenderTraits(chars[last]->m_style))
        {
            ++last;
        }
        wd.geometry().draw(CharRun(chars.subspan(first, last - first), font));
        first = last;
    }
}
