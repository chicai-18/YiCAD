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


/// @file DmRegion.cpp
/// @brief DmRegion 区域实体类的实现，包括点判断、三角化、序列化等

#include "DmRegion.h"

#include <algorithm>
#include <cmath>

#include "IDmFiler.h"
#include "DmLine.h"
#include "Information.h"
#include "DmLine.h"
#include "DmArc.h"
#include "DmCircle.h"
#include "DmEllipse.h"
#include "DmPolyline.h"
#include "DmSpline.h"
#include "Math2d.h"
#include "FindClosedRegion.h"
#include "IGiGeometry.h"

using namespace FindClosedRegion;

TYPESYSTEM_SOURCE(DmRegion, DmEntity, 0)

DmRegion::DmRegion(DmEntity* /*parent*/, const RegionData& d)
    : DmEntity()
    , data(d)
{
    calculateBorders();
}

DmEntity* DmRegion::clone() const
{
    DmRegion* r = new DmRegion(*this);
    RegionData d = getCloneData();
    r->setData(d);
    r->resetId();
    return r;
}

DM::EntityType DmRegion::getEntityType() const
{
    return DM::EntityRegion;
}

RegionData DmRegion::getData() const
{
    return data;
}

void DmRegion::setData(const RegionData& d)
{
    data = d;
}

RegionData DmRegion::getCloneData() const
{
    RegionData d;
    auto oldBoundary = data.getBoundary();
    if (oldBoundary)
    {
        d.setBoundary(oldBoundary->clone());
    }

    const std::vector<DmEntityGroupPtr> holes = data.getHoles();
    std::vector<DmEntityGroupPtr> newHoles;
    newHoles.reserve(holes.size());
    for (const auto& hole : holes)
    {
        if (hole)
        {
            newHoles.emplace_back(hole->clone());
        }
    }
    d.setHoles(newHoles);
    return d;
}

void DmRegion::calculateBorders()
{
    m_bounds.reset();
    auto boundary = data.getBoundary();
    if (!boundary)
    {
        return;
    }
    for (auto c : *boundary)
    {
        c->calculateBorders();
        m_bounds.merge(c->boundingBox());
    }
}

void DmRegion::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    auto appendGroup = [&out](const DmEntityGroupPtr& group) {
        if (!group)
        {
            return;
        }
        for (const DmEntity* e : *group)
        {
            if (!e)
            {
                continue;
            }
            std::unique_ptr<DmEntity> copy(e->clone());
            copy->resetId();
            out.push_back(std::move(copy));
        }
    };
    appendGroup(data.getBoundary());
    for (const DmEntityGroupPtr& hole : data.getHoles())
    {
        appendGroup(hole);
    }
}

int DmRegion::size() const
{
    int hasBoundary = (data.getBoundary() && !data.getBoundary()->isEmpty()) ? 1 : 0;
    return (int)data.getHoles().size() + hasBoundary;
}

void DmRegion::update()
{
    bumpRevision();
    calculateBorders();
}

void DmRegion::transferReferences(DmDocumentTransfer& transfer)
{
    if (DmEntityGroupPtr boundary = data.getBoundary())
    {
        boundary->transferTo(transfer);
    }
    for (const DmEntityGroupPtr& hole : data.getHoles())
    {
        if (hole)
        {
            hole->transferTo(transfer);
        }
    }
}

bool DmRegion::isPointInside(const GePoint3d& point, bool* onBoundary) const
{
    if (!data.getBoundary())
    {
        return false;
    }

    if (m_bounds.isEmpty() ||
        point.x < m_bounds.minPoint().x || point.x > m_bounds.maxPoint().x ||
        point.y < m_bounds.minPoint().y || point.y > m_bounds.maxPoint().y)
    {
        return false;
    }

    double width = getWidthHeight().x + 1.0;
    auto allEdges = getCombineBoundary();

    // 从point发出射线，求该射线与轮廓的交点。
    // 如果不能确定（如与端点重合的情况），旋转射线一定角度，继续求交点。迭代之多6次
    bool sure;
    int counter;
    int tries = 0;
    double rayAngle = 0.0;
    do {
        sure = true;

        // 创建射线
        const GeVector3d v = GeVector3d::polar(width * 10.0, rayAngle);
        DmLine ray{ point, point + v };
        counter = 0;

        if (onBoundary)
        {
            *onBoundary = false;
        }

        for (DmEntity* e : *allEdges)
        {
            isPointInside_subroutineForSegment(point, &ray, e, onBoundary, counter, sure);
        }

        rayAngle += 0.02;
        tries++;
    } while (!sure && rayAngle < 2 * M_PI && tries < 6);
    return ((counter % 2) == 1);
}

void DmRegion::isPointInside_subroutineForSegment(const GePoint3d& point, const DmLine* ray, DmEntity* e, bool* onContour, int& counter, bool& sure) const
{
    // 仅考虑一次二次曲线的交点，所以交点至多2个
    const GeVectorSolutions sol = Information::getIntersection(ray, e, true);

    for (size_t i = 0; i < sol.size(); ++i)
    {
        const GePoint3d& p = sol[i];

        if (p.distanceTo(point) < 1.0e-5)
        {
            if (onContour)
            {
                *onContour = true;
            }
        }
        else
        {
            if (e->getEntityType() == DM::EntityLine)
            {
                const DmLine* line = static_cast<const DmLine*>(e);

                if (const auto sp = line->getStartpoint(); sp && p.distanceTo(*sp) < 1.0e-4)
                {
                    if (Math2d::correctAngle(line->getStartAngle()) < M_PI)
                    {
                        sure = false;
                    }
                }
                else if (const auto ep = line->getEndpoint(); ep && p.distanceTo(*ep) < 1.0e-4)
                {
                    if (Math2d::correctAngle(line->getEndAngle()) < M_PI)
                    {
                        sure = false;
                    }
                }
                counter++;
            }
            else if (e->getEntityType() == DM::EntityArc)
            {
                const DmArc* arc = static_cast<const DmArc*>(e);
                const GePoint3d ac = arc->getCenter().value_or(GePoint3d::kOrigin);

                if (const auto sp = arc->getStartpoint(); sp && p.distanceTo(*sp) < 1.0e-4)
                {
                    const double dir = arc->getDirection1();
                    if ((dir < M_PI && dir >= 1.0e-5) || ((dir > 2 * M_PI - 1.0e-5 || dir < 1.0e-5) && ac.y > p.y))
                    {
                        counter++;
                        sure = false;
                    }
                }
                else if (const auto ep = arc->getEndpoint(); ep && p.distanceTo(*ep) < 1.0e-4)
                {
                    const double dir = arc->getDirection2();
                    if ((dir < M_PI && dir >= 1.0e-5) || ((dir > 2 * M_PI - 1.0e-5 || dir < 1.0e-5) && ac.y > p.y))
                    {
                        counter++;
                        sure = false;
                    }
                }
                else
                {
                    counter++;
                }
            }
            else if (e->getEntityType() == DM::EntityCircle)
            {
                // 整圆没有端点，交点都计数；射线与圆相切时判不准，转一个角度再试
                const GePoint3d cc = e->getCenter().value_or(GePoint3d::kOrigin);
                const GeVector3d radial = p - cc;
                const GeVector3d dir = GeVector3d::polar(1.0, ray->getDirection1());
                if (std::abs(radial.dot(dir)) < 1.0e-6 * std::max(e->getRadius(), 1.0))
                {
                    sure = false;
                }
                else
                {
                    counter++;
                }
            }
            else if (e->getEntityType() == DM::EntityEllipse)
            {
                const DmEllipse* ellipse = static_cast<const DmEllipse*>(e);
                const GePoint3d ec = ellipse->getCenter().value_or(GePoint3d::kOrigin);
                if (const auto sp = ellipse->getStartpoint(); sp && p.distanceTo(*sp) < 1.0e-4)
                {
                    const double dir = ellipse->getDirection1();
                    if ((dir < M_PI && dir >= 1.0e-5) || ((dir > 2 * M_PI - 1.0e-5 || dir < 1.0e-5) && ec.y > p.y))
                    {
                        counter++;
                        sure = false;
                    }
                }
                else if (const auto ep = ellipse->getEndpoint(); ep && p.distanceTo(*ep) < 1.0e-4)
                {
                    const double dir = ellipse->getDirection2();
                    if ((dir < M_PI && dir >= 1.0e-5) || ((dir > 2 * M_PI - 1.0e-5 || dir < 1.0e-5) && ec.y > p.y))
                    {
                        counter++;
                        sure = false;
                    }
                }
                else
                {
                    counter++;
                }
            }
            // 样条线仅供参考，未验证
            else if (e->getEntityType() == DM::EntitySpline)
            {
                const DmSpline* spline = static_cast<const DmSpline*>(e);
                const auto closePtItem = spline->getClosetPt(point);
                const std::optional<GePoint3d> closetPt = std::get<0>(closePtItem);
                const double closetT = std::get<1>(closePtItem);
                if (closetPt)
                {
                    // 相切的情况
                    const std::optional<GeVector3d> deriv = spline->derivative(closetT);
                    const double ang = deriv ? Math2d::correctAngle(std::atan2(deriv->y, deriv->x)) : 0.0;
                    const double angleGap = Math2d::correctAngle(ang - ray->getDirection1());
                    if (angleGap < 1.0e-5 || Math2d::correctAngle(angleGap - M_PI) < 1.0e-5)
                    {
                        counter++;
                        sure = false;
                    }
                    else
                    {
                        counter++;
                    }
                }
                else
                {
                    counter++;
                }
            }
        }
    }
}

DmEntityGroupPtr DmRegion::getCombineBoundary() const
{
    DmEntityGroupPtr ec = std::make_shared<DmEntityGroup>(false);
    // 边界
    auto boundary = data.getBoundary();
    if (boundary)
    {
        for (auto e : *boundary)
        {
            ec->addEntity(e);
        }
    }
    // 孔洞
    auto holes = data.getHoles();
    for (const auto& hole : holes)
    {
        if (!hole)
        {
            continue;
        }
        for (auto e : *hole)
        {
            ec->addEntity(e);
        }
    }
    return ec;
}

void DmRegion::getTriangles(std::vector<GeTriangle3d>& triangles, bool considerHoles) const
{
    // 计算边界点
    std::vector<GePoint3d> bPoints;
    getPointsOfOneBoundary(data.getBoundary(), bPoints);

    std::vector<std::vector<GePoint3d>> allHolePoints;
    if (considerHoles)
    {
        auto holes = data.getHoles();
        for (const auto& hole : holes)
        {
            std::vector<GePoint3d> hPoints;
            getPointsOfOneBoundary(hole, hPoints);
            allHolePoints.emplace_back(hPoints);
        }
    }

    ConstrainedDelaunayTriangulation::triangulate(bPoints, allHolePoints, triangles);
}

void DmRegion::getPointsOfOneBoundary(const DmEntityGroupPtr& boundary, std::vector<GePoint3d>& points)
{
    if (!boundary)
    {
        points.clear();
        return;
    }
    std::vector<GePoint3d> pts;
    for (auto const& edge : *boundary)
    {
        Edge::getPoints(edge, false, pts);
    }
    // 去重，避免三角化内外三角形判断出问题
    GeVectorSolutions sol(pts);
    sol.distinct(DM_TOLERANCE);
    points = sol.getVector();
}

namespace
{

/// @brief 两点是否重合（边首尾相接的判断）
bool samePoint(const GePoint3d& a, const GePoint3d& b)
{
    const double scale = 1.0 + std::max({std::fabs(a.x), std::fabs(a.y), std::fabs(b.x), std::fabs(b.y)});
    return std::fabs(a.x - b.x) <= 1.0e-9 * scale && std::fabs(a.y - b.y) <= 1.0e-9 * scale;
}

/// @brief 把一个轮廓的边连成环：bulges[i] 是 points[i] 到 points[i + 1] 那一段的凸度，结束时补上闭合段
class LoopBuilder
{
public:
    explicit LoopBuilder(std::vector<GiLoop>& loops)
        : m_loops(loops)
    {
    }

    /// @brief 自身闭合的边（圆、闭合多段线、整椭圆、闭合样条）单独成环
    void addClosed(std::vector<GePoint3d> points, std::vector<double> bulges)
    {
        GiLoop loop;
        loop.points = std::move(points);
        loop.bulges = std::move(bulges);
        push(std::move(loop));
    }

    /// @brief 一条开放的边：points 至少两点，bulges 与各段对应（可为空，全是直线段）
    void addOpen(std::vector<GePoint3d> points, std::vector<double> bulges)
    {
        if (points.size() < 2)
        {
            return;
        }
        bulges.resize(points.size() - 1, 0.0);
        if (m_points.empty())
        {
            m_points = std::move(points);
            m_bulges = std::move(bulges);
            m_edges = 1;
            return;
        }
        // 第二条边接在第一条边的起点上：第一条边掉头
        if (m_edges == 1 && !samePoint(points.front(), m_points.back()) && !samePoint(points.back(), m_points.back())
            && (samePoint(points.front(), m_points.front()) || samePoint(points.back(), m_points.front())))
        {
            reverse(m_points, m_bulges);
        }
        if (!samePoint(points.front(), m_points.back()) && samePoint(points.back(), m_points.back()))
        {
            reverse(points, bulges);
        }
        if (samePoint(points.front(), m_points.back()))
        {
            m_points.insert(m_points.end(), points.begin() + 1, points.end());
        }
        else
        {
            // 接不上：中间按直线段连过去
            m_bulges.push_back(0.0);
            m_points.insert(m_points.end(), points.begin(), points.end());
        }
        m_bulges.insert(m_bulges.end(), bulges.begin(), bulges.end());
        ++m_edges;
    }

    /// @brief 结束这个轮廓：首尾重合时去掉重复的末点，否则补一段直线闭合
    void finish()
    {
        if (m_points.size() >= 2)
        {
            if (samePoint(m_points.front(), m_points.back()))
            {
                m_points.pop_back();
            }
            else
            {
                m_bulges.push_back(0.0);
            }
            m_bulges.resize(m_points.size(), 0.0);
            GiLoop loop;
            loop.points = std::move(m_points);
            loop.bulges = std::move(m_bulges);
            push(std::move(loop));
        }
        m_points.clear();
        m_bulges.clear();
        m_edges = 0;
    }

private:
    static void reverse(std::vector<GePoint3d>& points, std::vector<double>& bulges)
    {
        std::reverse(points.begin(), points.end());
        std::reverse(bulges.begin(), bulges.end());
        for (double& b : bulges)
        {
            b = -b;
        }
    }

    void push(GiLoop loop)
    {
        if (loop.points.size() < 2)
        {
            return;
        }
        // 全是直线段时不带凸度（GiLoop 的约定）
        if (std::all_of(loop.bulges.begin(), loop.bulges.end(), [](double b) { return b == 0.0; }))
        {
            loop.bulges.clear();
        }
        m_loops.push_back(std::move(loop));
    }

    std::vector<GiLoop>& m_loops;
    std::vector<GePoint3d> m_points;
    std::vector<double> m_bulges;
    int m_edges = 0;
};

}  // namespace

void DmRegion::getLoopsOfOneBoundary(const DmEntityGroupPtr& contour, std::vector<GiLoop>& loops)
{
    if (!contour)
    {
        return;
    }
    LoopBuilder builder(loops);
    for (DmEntity* edge : *contour)
    {
        if (!edge)
        {
            continue;
        }
        switch (edge->getEntityType())
        {
        case DM::EntityLine:
        {
            const auto* line = static_cast<const DmLine*>(edge);
            builder.addOpen({*line->getStartpoint(), *line->getEndpoint()}, {});
            break;
        }
        case DM::EntityArc:
        {
            // 与 DmArc::worldDraw 相同：按"翻正"后的角度从起点逆时针到终点
            const auto* arc = static_cast<const DmArc*>(edge);
            const double start = arc->getStartAngleNormal();
            double sweep = arc->getEndAngleNormal() - start;
            if (sweep <= 0.0)
            {
                sweep += 2.0 * M_PI;
            }
            const GePoint3d c = arc->getCenter().value_or(GePoint3d::kOrigin);
            const double r = arc->getRadius();
            builder.addOpen({c + GeVector3d::polar(r, start), c + GeVector3d::polar(r, start + sweep)}, {std::tan(sweep / 4.0)});
            break;
        }
        case DM::EntityCircle:
        {
            const auto* circle = static_cast<const DmCircle*>(edge);
            const GePoint3d c = circle->getCenter().value_or(GePoint3d::kOrigin);
            const double r = circle->getRadius();
            builder.addClosed({c + GeVector3d(r, 0.0, 0.0), c - GeVector3d(r, 0.0, 0.0)}, {1.0, 1.0});
            break;
        }
        case DM::EntityPolyline:
        {
            const auto* polyline = static_cast<const DmPolyline*>(edge);
            const PolylineData& data = polyline->getDataConstRef();
            std::vector<GePoint3d> points = data.vertices();
            std::vector<double> bulges = data.bulges();
            if (polyline->isClosed())
            {
                bulges.resize(points.size(), 0.0);
                builder.addClosed(std::move(points), std::move(bulges));
            }
            else
            {
                builder.addOpen(std::move(points), std::move(bulges));
            }
            break;
        }
        case DM::EntityEllipse:
        {
            auto* ellipse = static_cast<DmEllipse*>(edge);
            std::vector<GePoint3d> points;
            ellipse->getPoints(points);
            if (ellipse->isClosed())
            {
                builder.addClosed(std::move(points), {});
            }
            else
            {
                builder.addOpen(std::move(points), {});
            }
            break;
        }
        case DM::EntitySpline:
        {
            auto* spline = static_cast<DmSpline*>(edge);
            std::vector<GePoint3d> points;
            spline->getPoints(points);
            if (spline->isClosed())
            {
                builder.addClosed(std::move(points), {});
            }
            else
            {
                builder.addOpen(std::move(points), {});
            }
            break;
        }
        default:
            break;
        }
    }
    builder.finish();
}

void DmRegion::getLoops(std::vector<GiLoop>& loops) const
{
    getLoopsOfOneBoundary(data.getBoundary(), loops);
    for (const DmEntityGroupPtr& hole : data.getHoles())
    {
        getLoopsOfOneBoundary(hole, loops);
    }
}

bool DmRegion::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    auto boundary = data.getBoundary();
    auto holes = data.getHoles();

    // 预检轮廓内是否有不可接受该变换的圆/弧/带凸度多段线，避免半变换状态
    auto checkGroup = [&xform](const DmEntityGroupPtr& c) -> bool
    {
        if (!c)
        {
            return true;
        }
        for (const DmEntity* e : *c)
        {
            if (!e)
            {
                continue;
            }
            if (e->getEntityType() == DM::EntityCircle)
            {
                if (!xform.isPlanarSimilarity(static_cast<const DmCircle*>(e)->getData().normal()))
                {
                    return false;
                }
            }
            else if (e->getEntityType() == DM::EntityArc)
            {
                if (!xform.isPlanarSimilarity(static_cast<const DmArc*>(e)->getDataConstRef().normal()))
                {
                    return false;
                }
            }
            else if (e->getEntityType() == DM::EntityPolyline)
            {
                const auto& pdata = static_cast<const DmPolyline*>(e)->getDataConstRef();
                for (double b : pdata.bulges())
                {
                    if (std::fabs(b) > 1.0e-5 && !xform.isPlanarSimilarity(pdata.normal()))
                    {
                        return false;
                    }
                }
            }
        }
        return true;
    };

    if (!checkGroup(boundary))
    {
        return false;
    }
    for (const auto& h : holes)
    {
        if (!checkGroup(h))
        {
            return false;
        }
    }

    if (boundary && !boundary->transformBy(xform))
    {
        return false;
    }
    for (const auto& h : holes)
    {
        if (h && !h->transformBy(xform))
        {
            return false;
        }
    }
    GeVector3d normal = data.normal();
    double elevation = data.elevation();
    transformOcsPlane(xform, normal, elevation);
    data.setNormal(normal);
    data.setElevation(elevation);
    calculateBorders();
    return true;
}

std::optional<GePoint3d> DmRegion::getNearestEndpoint(const GePoint3d& /*coord*/, double* /*dist*/) const
{
    return std::nullopt;
}

std::optional<GePoint3d> DmRegion::getNearestPointOnEntity(const GePoint3d& coord, bool /*onEntity*/, double* dist, DmEntity** /*entity*/) const
{
    double minDist = DM_MAXDOUBLE, d = DM_MAXDOUBLE;
    std::optional<GePoint3d> res, temp;

    // 边界取最近点
    if (auto boundary = data.getBoundary())
    {
        temp = boundary->getNearestPointOnEntity(coord, true, &d);
        if (temp && d < minDist)
        {
            minDist = d;
            res = temp;
        }
    }

    // 孔洞取最近点
    for (const auto& h : data.getHoles())
    {
        if (!h)
        {
            continue;
        }
        temp = h->getNearestPointOnEntity(coord, true, &d);
        if (temp && d < minDist)
        {
            minDist = d;
            res = temp;
        }
    }

    if (res && dist)
    {
        *dist = minDist;
    }
    return res;
}

std::optional<GePoint3d> DmRegion::getNearestCenter(const GePoint3d& /*coord*/, double* /*dist*/) const
{
    return std::nullopt;
}

std::optional<GePoint3d> DmRegion::getNearestMiddle(const GePoint3d& /*coord*/, double* /*dist*/, int /*middlePoints*/) const
{
    return std::nullopt;
}

void DmRegion::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);
    filer.writeVector3d(data.normal());
    filer.writeDouble(data.elevation());

    auto writeGroup = [&filer](const DmEntityGroupPtr& group)
    {
        if (!group)
        {
            filer.writeUInt32(0);
            return;
        }
        std::uint32_t validCount = 0;
        for (const DmEntity* e : *group)
        {
            if (e)
            {
                ++validCount;
            }
        }
        filer.writeUInt32(validCount);
        for (const DmEntity* e : *group)
        {
            if (!e)
            {
                continue;
            }
            filer.writeString(e->getTypeId().getName());
            e->filerOut(filer);
        }
    };

    writeGroup(data.getBoundary());

    const auto holes = data.getHoles();
    filer.writeUInt32(static_cast<std::uint32_t>(holes.size()));
    for (const auto& hole : holes)
    {
        writeGroup(hole);
    }
}

void DmRegion::filerIn(IDmFiler& filer)
{
    DmEntity::filerIn(filer);
    const GeVector3d norm = filer.readVector3d();
    const double elev = filer.readDouble();

    DmDocument* doc = filer.document() ? filer.document() : getDocument();
    auto readGroup = [&filer, doc]() -> DmEntityGroupPtr
    {
        const std::uint32_t count = filer.readUInt32();
        DmEntityGroupPtr group = std::make_shared<DmEntityGroup>(true);
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const std::string typeName = filer.readString();
            const Type type = Type::fromName(typeName.c_str());
            if (type.isBad() || !type.isDerivedFrom(DmEntity::getClassTypeId()))
            {
                break;
            }
            void* raw = const_cast<Type&>(type).createInstance();
            DmEntity* e = static_cast<DmEntity*>(raw);
            if (!e)
            {
                break;
            }
            if (doc)
            {
                e->setDocument(doc);
            }
            e->filerIn(filer);
            group->addEntity(e);
        }
        return group;
    };

    DmEntityGroupPtr boundary = readGroup();
    const std::uint32_t holeCount = filer.readUInt32();
    std::vector<DmEntityGroupPtr> holes;
    holes.reserve(holeCount);
    for (std::uint32_t i = 0; i < holeCount; ++i)
    {
        holes.emplace_back(readGroup());
    }

    RegionData d(boundary, holes);
    d.setNormal(norm);
    d.setElevation(elev);
    data = d;

    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmRegion::postLoadFinalize()
{
    auto finalizeGroup = [](const DmEntityGroupPtr& group)
    {
        if (!group)
        {
            return;
        }
        for (DmEntity* e : *group)
        {
            if (e)
            {
                e->postLoadFinalize();
            }
        }
    };
    finalizeGroup(data.getBoundary());
    for (const auto& hole : data.getHoles())
    {
        finalizeGroup(hole);
    }
    update();
}




void DmRegion::worldDraw(IGiWorldDraw& wd) const
{
    // 与 AutoCAD 的二维线框一致：按区域自己的属性画边界与孔洞的轮廓
    auto drawEdges = [&wd](const DmEntityGroupPtr& contour) {
        if (!contour)
        {
            return;
        }
        for (const DmEntity* edge : *contour)
        {
            if (edge)
            {
                edge->worldDraw(wd);
            }
        }
    };
    drawEdges(data.getBoundary());
    for (const DmEntityGroupPtr& hole : data.getHoles())
    {
        drawEdges(hole);
    }
}
