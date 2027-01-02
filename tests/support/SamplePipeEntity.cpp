/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This file is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file SamplePipeEntity.cpp
/// @brief 示例自定义实体"管道"的实现

#include "support/SamplePipeEntity.h"

#include <cmath>

#include "DmColor.h"
#include "IDmFiler.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"

TYPESYSTEM_SOURCE_NAMED(SamplePipeEntity, DmCustomEntity, "ext.sample.Pipe", 1)

namespace
{
/// @brief 第一段的单位方向；折点不够或重合时为 X 轴
GeVector3d firstDirection(const std::vector<GePoint3d>& vertices)
{
    if (vertices.size() < 2)
    {
        return GeVector3d::kXAxis;
    }
    const GeVector3d d = vertices[1] - vertices[0];
    const double len = d.length();
    return len > 0.0 ? d / len : GeVector3d::kXAxis;
}
}  // namespace

SamplePipeEntity::SamplePipeEntity(const std::vector<GePoint3d>& vertices, double diameter)
    : m_vertices(vertices)
    , m_diameter(diameter)
{
    update();
}

DmEntity* SamplePipeEntity::clone() const
{
    auto* copy = new SamplePipeEntity(*this);
    copy->resetId();
    return copy;
}

void SamplePipeEntity::setVertices(const std::vector<GePoint3d>& vertices)
{
    m_vertices = vertices;
    update();
}

void SamplePipeEntity::setDiameter(double diameter)
{
    m_diameter = diameter;
    update();
}

void SamplePipeEntity::worldDraw(IGiWorldDraw& wd) const
{
    if (m_vertices.size() < 2)
    {
        return;
    }
    IGiGeometry& g = wd.geometry();
    const double r = m_diameter * 0.5;
    // 中心线
    g.polyline(m_vertices, {}, {}, GiPolylineFlags::None);
    // 每段两条边线
    for (std::size_t i = 0; i + 1 < m_vertices.size(); ++i)
    {
        const GeVector3d d = m_vertices[i + 1] - m_vertices[i];
        const double len = d.length();
        if (!(len > 0.0))
        {
            continue;
        }
        const GeVector3d n = GeVector3d(-d.y, d.x, 0.0) / len * r;
        const GePoint3d left[2] = {m_vertices[i] + n, m_vertices[i + 1] + n};
        const GePoint3d right[2] = {m_vertices[i] - n, m_vertices[i + 1] - n};
        g.polyline(left, {}, {}, GiPolylineFlags::None);
        g.polyline(right, {}, {}, GiPolylineFlags::None);
    }
    // 朝外的半圆端头：起点从左侧法向转到右侧（经过背向第一段的一侧），终点从右侧法向转到左侧
    const GeVector3d d0 = firstDirection(m_vertices);
    const double a0 = std::atan2(d0.y, d0.x);
    g.arc(m_vertices.front(), r, a0 + M_PI_2, M_PI);
    const GeVector3d dn = m_vertices.back() - m_vertices[m_vertices.size() - 2];
    const double an = std::atan2(dn.y, dn.x);
    g.arc(m_vertices.back(), r, an - M_PI_2, M_PI);
    // 第一段中点的红色实心箭头
    const GePoint3d mid = m_vertices[0] + (m_vertices[1] - m_vertices[0]) * 0.5;
    const GeVector3d n0(-d0.y, d0.x, 0.0);
    const GePoint3d arrow[4] = {mid + d0 * r, mid - d0 * r + n0 * (r * 0.5),
                                mid - d0 * (r * 0.5), mid - d0 * r - n0 * (r * 0.5)};
    const std::uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
    wd.traits().setColor(DmColor(255, 0, 0));
    g.triangles(arrow, indices);
}

bool SamplePipeEntity::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    for (GePoint3d& v : m_vertices)
    {
        v = xform.transformPoint(v);
    }
    // 管径按 XY 面积比例缩放（等比时即缩放比例）
    const double det2d = std::fabs(xform.entry[0][0] * xform.entry[1][1]
                                   - xform.entry[0][1] * xform.entry[1][0]);
    m_diameter *= std::sqrt(det2d);
    update();
    return true;
}

std::optional<GePoint3d> SamplePipeEntity::diameterGrip() const
{
    if (m_vertices.empty())
    {
        return std::nullopt;
    }
    const GeVector3d d0 = firstDirection(m_vertices);
    return m_vertices.front() + GeVector3d(-d0.y, d0.x, 0.0) * (m_diameter * 0.5);
}

GeVectorSolutions SamplePipeEntity::getRefPoints() const
{
    GeVectorSolutions points;
    for (const GePoint3d& v : m_vertices)
    {
        points.push_back(v);
    }
    if (const auto grip = diameterGrip(); grip.has_value())
    {
        points.push_back(*grip);
    }
    return points;
}

void SamplePipeEntity::moveRef(const GePoint3d& ref, const GeVector3d& offset)
{
    constexpr double kTolerance = 1.0e-6;
    if (const auto grip = diameterGrip(); grip.has_value() && ref.distanceTo(*grip) < kTolerance)
    {
        // 管径 = 起点到拖到的位置的距离的两倍
        m_diameter = 2.0 * (ref + offset).distanceTo(m_vertices.front());
        update();
        return;
    }
    for (GePoint3d& v : m_vertices)
    {
        if (v.distanceTo(ref) < kTolerance)
        {
            v += offset;
        }
    }
    update();
}

void SamplePipeEntity::saveData(IDmFiler& filer) const
{
    filer.writeUInt32(static_cast<std::uint32_t>(m_vertices.size()));
    for (const GePoint3d& v : m_vertices)
    {
        filer.writeDouble(v.x);
        filer.writeDouble(v.y);
    }
    filer.writeDouble(m_diameter);
}

bool SamplePipeEntity::restoreData(IDmFiler& filer, std::uint32_t version)
{
    if (version > kVersion)
    {
        // 比程序新的数据读不了：宿主改建代理，数据原样保留
        return false;
    }
    const std::uint32_t count = filer.readUInt32();
    m_vertices.assign(count, GePoint3d::kOrigin);
    for (GePoint3d& v : m_vertices)
    {
        v.x = filer.readDouble();
        v.y = filer.readDouble();
    }
    m_diameter = filer.readDouble();
    return true;
}
