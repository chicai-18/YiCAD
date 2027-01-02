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


/// @file DmCharTemplate.cpp
/// @brief 字形模板类实现

#include "DmCharTemplate.h"

#include <algorithm>
#include <cmath>

#include "Datamodel.h"
#include "DmArc.h"
#include "DmChar.h"
#include "DmCircle.h"
#include "DmColor.h"
#include "DmEntity.h"
#include "DmPolyline.h"
#include "DmTextLayoutIter.h"
#include "GeInterop.h"
#include "GiTransform.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"
#include "Math2d.h"

namespace
{
/// @brief 二维叉积 (b - a) x (c - a)
double cross2D(const DmVector& a, const DmVector& b, const DmVector& c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

/// @brief 使用 Andrew 单调链构建二维凸包
std::vector<DmVector> buildConvexHull2D(std::vector<DmVector>& pts)
{
    if (pts.size() <= 1)
    {
        return pts;
    }
    std::sort(pts.begin(), pts.end(), [](const DmVector& a, const DmVector& b) {
        if (a.x != b.x)
        {
            return a.x < b.x;
        }
        return a.y < b.y;
    });
    pts.erase(std::unique(pts.begin(), pts.end(), [](const DmVector& a, const DmVector& b) {
        return a.x == b.x && a.y == b.y;
    }), pts.end());
    if (pts.size() <= 2)
    {
        return pts;
    }

    std::vector<DmVector> hull;
    hull.reserve(pts.size() * 2);
    for (const DmVector& p : pts)
    {
        while (hull.size() >= 2 && cross2D(hull[hull.size() - 2], hull.back(), p) <= 0.0)
        {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    const std::size_t lowerSize = hull.size();
    for (std::size_t i = pts.size() - 1; i-- > 0;)
    {
        const DmVector& p = pts[i];
        while (hull.size() > lowerSize && cross2D(hull[hull.size() - 2], hull.back(), p) <= 0.0)
        {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    hull.pop_back();
    return hull;
}
}  // namespace

// 默认宽高比
constexpr double DEFAULT_WIDTH_HEIGHT_FACTOR = 1.0;
// 无倾斜角度
constexpr double NO_SLASH_ANGLE = 0.0;

DmCharTemplate::DmCharTemplate(const QString& name, DmCharTemplateList* owner)
    : m_dWidthHeightFactor(DEFAULT_WIDTH_HEIGHT_FACTOR)
    , m_dHeight(0.0)
    , m_dAscenderFactor(DEFAULT_WIDTH_HEIGHT_FACTOR)
    , m_charTemplateList(owner)
    , m_name(name)
{
}

DmCharTemplate::~DmCharTemplate() = default;

std::unique_ptr<DmChar> DmCharTemplate::generateChar(double widthFactor, double slashAngle)
{
    auto c = std::make_unique<DmChar>(this);
    c->setHeight(getHeight());
    c->setWidth(getWHFactor() * getHeight() * widthFactor);
    c->setWidthFactor(widthFactor);
    c->setSlashAngle(slashAngle);

    if (widthFactor != DEFAULT_WIDTH_HEIGHT_FACTOR || slashAngle != NO_SLASH_ANGLE)
    {
        // 与旧切变一致：x' = (x + y·tan(倾斜角))·宽度系数，y' = y；笔画改为惰性按 m_glyphTransform 生成
        c->m_glyphTransform = GiTransform(widthFactor, 0.0, std::tan(slashAngle) * widthFactor, 1.0, 0.0, 0.0);
    }
    c->calculateBorders();
    return c;
}

void DmCharTemplate::setAttributes(IGiSubEntityTraits& traits) const
{
    traits.setColor(DmColor::byBlock());
    traits.setLineWeight(DM::Width00);
    traits.setLineType(DmTypedId<DmLineType>{});
    traits.setLayer(DmTypedId<DmLayer>{});
}

void DmCharTemplate::worldDraw(IGiWorldDraw& wd) const
{
    // 字形几何：各笔画按自己的属性（颜色 ByBlock，即取字形串的颜色）嵌套绘制
    for (const auto& stroke : m_strokes)
    {
        if (stroke)
        {
            wd.geometry().draw(*stroke);
        }
    }
    if (!m_triangles.empty())
    {
        std::vector<DmVector> vertices;
        std::vector<std::uint32_t> indices;
        vertices.reserve(m_triangles.size() * 3);
        indices.reserve(m_triangles.size() * 3);
        for (const GeTriangle3d& tri : m_triangles)
        {
            const auto base = static_cast<std::uint32_t>(vertices.size());
            vertices.push_back(toDmVector(tri.a));
            vertices.push_back(toDmVector(tri.b));
            vertices.push_back(toDmVector(tri.c));
            indices.push_back(base);
            indices.push_back(base + 1);
            indices.push_back(base + 2);
        }
        wd.geometry().triangles(vertices, indices);
    }
}

double DmCharTemplate::getWHFactor() const
{
    return m_dWidthHeightFactor;
}

void DmCharTemplate::setWHFactor(double factor)
{
    m_dWidthHeightFactor = factor;
}

double DmCharTemplate::getHeight() const
{
    return m_dHeight;
}

void DmCharTemplate::setHeight(double height)
{
    m_dHeight = height;
}

double DmCharTemplate::getAscenderFactor() const
{
    return m_dAscenderFactor;
}

void DmCharTemplate::setAscenderFactor(double ascenderFactor)
{
    m_dAscenderFactor = ascenderFactor;
}

DmCharTemplateList* DmCharTemplate::getOwner() const
{
    return m_charTemplateList;
}

void DmCharTemplate::setOwner(DmCharTemplateList* owner)
{
    m_charTemplateList = owner;
}

QString DmCharTemplate::getName() const
{
    return m_name;
}

void DmCharTemplate::addStroke(std::unique_ptr<DmEntity> stroke)
{
    if (!stroke)
    {
        return;
    }
    m_strokes.emplace_back(std::move(stroke));
}

void DmCharTemplate::addTriangles(std::vector<GeTriangle3d> triangles)
{
    if (triangles.empty())
    {
        return;
    }
    if (m_triangles.empty())
    {
        m_triangles = std::move(triangles);
    }
    else
    {
        m_triangles.insert(m_triangles.end(), triangles.begin(), triangles.end());
    }
}

bool DmCharTemplate::isEmpty() const noexcept
{
    return m_strokes.empty() && m_triangles.empty();
}

void DmCharTemplate::calculateBorders()
{
    m_bounds.reset();
    m_boundsHull.clear();
    m_boundsCircles.clear();
    m_boundsArcs.clear();

    std::vector<DmVector> hullPts;
    for (const GeTriangle3d& tri : m_triangles)
    {
        m_bounds.merge(tri.boundingBox());
        hullPts.push_back(toDmVector(tri.a));
        hullPts.push_back(toDmVector(tri.b));
        hullPts.push_back(toDmVector(tri.c));
    }
    for (const auto& c : m_strokes)
    {
        if (!c)
        {
            continue;
        }
        c->calculateBorders();
        m_bounds.merge(c->boundingBox());

        const DM::EntityType type = c->getEntityType();
        if (type == DM::EntityPolyline)
        {
            const auto* poly = static_cast<const DmPolyline*>(c.get());
            const auto verts = poly->getDataConstRef().getVertexs();
            hullPts.insert(hullPts.end(), verts.begin(), verts.end());
            for (DmEntity* sub : poly->segments())
            {
                if (sub && sub->getEntityType() == DM::EntityArc)
                {
                    const auto* arc = static_cast<const DmArc*>(sub);
                    const DmVector center = arc->getCenter();
                    const double radius = arc->getRadius();
                    const double a1 = arc->getStartAngleNormal();
                    const double a2 = arc->getEndAngleNormal();
                    m_boundsArcs.push_back({ center, radius, a1, a2 });
                    hullPts.push_back(center + DmVector::polar(radius, a1));
                    hullPts.push_back(center + DmVector::polar(radius, a2));
                }
            }
        }
        else if (type == DM::EntityCircle)
        {
            const auto* circle = static_cast<const DmCircle*>(c.get());
            m_boundsCircles.push_back({ circle->getCenter(), circle->getRadius() });
        }
        else
        {
            const DmVector cMin = c->getMin();
            const DmVector cMax = c->getMax();
            if (cMin.x <= cMax.x && cMin.y <= cMax.y &&
                std::isfinite(cMin.x) && std::isfinite(cMin.y) &&
                std::isfinite(cMax.x) && std::isfinite(cMax.y))
            {
                hullPts.emplace_back(cMin.x, cMin.y);
                hullPts.emplace_back(cMax.x, cMin.y);
                hullPts.emplace_back(cMax.x, cMax.y);
                hullPts.emplace_back(cMin.x, cMax.y);
            }
        }
    }
    m_boundsHull = buildConvexHull2D(hullPts);
}

DmVector DmCharTemplate::getMin() const
{
    if (m_bounds.isEmpty())
    {
        return DmVector(DM_MAXDOUBLE, DM_MAXDOUBLE, DM_MAXDOUBLE);
    }
    return toDmVector(m_bounds.minPoint());
}

DmVector DmCharTemplate::getMax() const
{
    if (m_bounds.isEmpty())
    {
        return DmVector(DM_MINDOUBLE, DM_MINDOUBLE, DM_MINDOUBLE);
    }
    return toDmVector(m_bounds.maxPoint());
}

DmVector DmCharTemplate::getWidthHeight() const
{
    if (m_bounds.isEmpty())
    {
        return DmVector(0.0, 0.0, 0.0);
    }
    return toDmVector(m_bounds.size());
}

void DmCharTemplate::expandTransformedBounds(const GiTransform& xf, GeBox3d& ioBounds) const
{
    if (m_strokes.empty() && m_triangles.empty())
    {
        return;
    }

    // 轴对齐快速路径：仅缩放和平移，直接变换局部包围盒对角点
    if (xf.b() == 0.0 && xf.c() == 0.0)
    {
        if (!m_bounds.isEmpty())
        {
            const GePoint3d& mn = m_bounds.minPoint();
            const GePoint3d& mx = m_bounds.maxPoint();
            if (std::isfinite(mn.x) && std::isfinite(mn.y) &&
                std::isfinite(mx.x) && std::isfinite(mx.y))
            {
                ioBounds.addPoint(toGePoint3d(xf.apply(toDmVector(mn))));
                ioBounds.addPoint(toGePoint3d(xf.apply(toDmVector(mx))));
            }
        }
        return;
    }

    // 通用仿射路径：凸包顶点 + 圆/圆弧在仿射像椭圆上的精确极值
    for (const DmVector& p : m_boundsHull)
    {
        ioBounds.addPoint(toGePoint3d(xf.apply(p)));
    }
    for (const CircleBounds& circle : m_boundsCircles)
    {
        const DmVector tc = xf.apply(circle.center);
        const double rx = circle.radius * std::hypot(xf.a(), xf.c());
        const double ry = circle.radius * std::hypot(xf.b(), xf.d());
        ioBounds.addPoint(GePoint3d(tc.x - rx, tc.y - ry, tc.z));
        ioBounds.addPoint(GePoint3d(tc.x + rx, tc.y + ry, tc.z));
    }
    for (const ArcBounds& arc : m_boundsArcs)
    {
        if (xf.a() != 0.0 || xf.c() != 0.0)
        {
            const double tx0 = Math2d::correctAngle(std::atan2(xf.c(), xf.a()));
            const double tx1 = Math2d::correctAngle(tx0 + M_PI);
            for (const double ang : { tx0, tx1 })
            {
                if (Math2d::isAngleBetween(ang, arc.startAngle, arc.endAngle))
                {
                    ioBounds.addPoint(toGePoint3d(xf.apply(arc.center + DmVector::polar(arc.radius, ang))));
                }
            }
        }
        if (xf.b() != 0.0 || xf.d() != 0.0)
        {
            const double ty0 = Math2d::correctAngle(std::atan2(xf.d(), xf.b()));
            const double ty1 = Math2d::correctAngle(ty0 + M_PI);
            for (const double ang : { ty0, ty1 })
            {
                if (Math2d::isAngleBetween(ang, arc.startAngle, arc.endAngle))
                {
                    ioBounds.addPoint(toGePoint3d(xf.apply(arc.center + DmVector::polar(arc.radius, ang))));
                }
            }
        }
    }
}

bool DmCharTemplate::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTextLayoutTransform(xform))
    {
        return false;
    }
    for (auto& e : m_strokes)
    {
        if (e)
        {
            (void)e->transformBy(xform);
        }
    }
    for (GeTriangle3d& tri : m_triangles)
    {
        tri = tri.transformBy(xform);
    }
    const double scaleY = xform.transformVector(GeVector3d::kYAxis).length();
    if (std::fabs(scaleY - 1.0) > 1.0e-12)
    {
        m_dHeight *= scaleY;
    }
    calculateBorders();
    return true;
}

void DmCharTemplate::scale(const DmVector& center, const DmVector& factor)
{
    if (!center.valid || !factor.valid)
    {
        return;
    }
    (void)transformBy(makeTextLayoutScaleMatrix(center, factor));
}
