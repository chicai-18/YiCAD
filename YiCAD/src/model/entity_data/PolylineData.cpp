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

/// @file PolylineData.cpp
/// @brief 多段线数据结构类实现

#include "PolylineData.h"

#include <cmath>

#include "GeInterop.h"
#include "GeMatrix3d.h"

namespace
{
GeVector3d normalizeOrZ(const GeVector3d& n) noexcept
{
    return (std::isfinite(n.x) && std::isfinite(n.y) && std::isfinite(n.z)
            && n.lengthSq() > GeTol::defaultTol().equalVectorSq())
        ? n.normalized()
        : GeVector3d::kZAxis;
}
}  // namespace

PolylineData::PolylineData(const std::vector<DmVector>& vertexs,
                           const std::vector<double>& bulges,
                           std::vector<double>& lineWeights,
                           bool isClosed)
    : m_lineWeights(lineWeights)
    , m_bulges(bulges)
    , m_isClosed(isClosed)
{
    setVertexs(vertexs);
}

void PolylineData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}

GePolyline2d PolylineData::toGePolyline2d() const
{
    const GeMatrix3d wcs2ocs = GeMatrix3d::worldToPlane(m_normal);
    const double elev = m_vertices.empty() ? m_elevation : m_vertices.front().asVector().dot(m_normal);
    std::vector<GePolylineVertex> verts;
    verts.reserve(m_vertices.size());
    for (std::size_t i = 0; i < m_vertices.size(); ++i)
    {
        const GePoint3d local = wcs2ocs.transformPoint(m_vertices[i]);
        const double bulge = (i < m_bulges.size()) ? m_bulges[i] : 0.0;
        verts.push_back(GePolylineVertex{local.x, local.y, bulge});
    }
    return GePolyline2d(std::move(verts), m_isClosed, m_normal, elev);
}

std::vector<DmVector> PolylineData::getVertexs() const
{
    std::vector<DmVector> out;
    out.reserve(m_vertices.size());
    for (const GePoint3d& p : m_vertices)
    {
        out.push_back(toDmVector(p));
    }
    return out;
}

void PolylineData::setVertexs(const std::vector<DmVector>& vecVertexs)
{
    m_vertices.clear();
    m_vertices.reserve(vecVertexs.size());
    for (const DmVector& v : vecVertexs)
    {
        m_vertices.push_back(toGePoint3d(v));
    }
}

DmVector PolylineData::getVertexAt(int i) const
{
    if (i < 0 || i >= static_cast<int>(m_vertices.size()))
    {
        return DmVector(false);
    }
    return toDmVector(m_vertices.at(i));
}

void PolylineData::setVertexAt(int i, const DmVector& vertex)
{
    if (i < 0 || i >= getVertexCount())
    {
        return;
    }
    m_vertices.at(i) = toGePoint3d(vertex);
}

void PolylineData::insertVertex(int i, const DmVector& vertex)
{
    m_vertices.insert(m_vertices.begin() + i, toGePoint3d(vertex));
}

void PolylineData::appendVertex(const DmVector& vertex)
{
    m_vertices.push_back(toGePoint3d(vertex));
}

void PolylineData::removeVertex(int i)
{
    m_vertices.erase(m_vertices.begin() + i);
}

int PolylineData::getVertexCount() const
{
    return static_cast<int>(m_vertices.size());
}

std::vector<double> PolylineData::getLineWeights() const
{
    return m_lineWeights;
}

void PolylineData::setLineWeights(const std::vector<double>& vecLineWeights)
{
    m_lineWeights = vecLineWeights;
}

void PolylineData::getLineWeightsAt(int i, double& startWeight, double& endWeight) const
{
    startWeight = m_lineWeights.at(i * 2);
    endWeight = m_lineWeights.at(i * 2 + 1);
}

void PolylineData::insertLineWeight(int i, double startWeight, double endWeight)
{
    m_lineWeights.insert(m_lineWeights.begin() + i * 2, startWeight);
    m_lineWeights.insert(m_lineWeights.begin() + i * 2 + 1, endWeight);
}

void PolylineData::appendLineWeight(double startWeight, double endWeight)
{
    m_lineWeights.emplace_back(startWeight);
    m_lineWeights.emplace_back(endWeight);
}

void PolylineData::appendLineWeight(double weight)
{
    m_lineWeights.emplace_back(weight);
}

void PolylineData::removeLineWeight(int i)
{
    m_lineWeights.erase(m_lineWeights.begin() + i * 2 + 1);
    m_lineWeights.erase(m_lineWeights.begin() + i * 2);
}

int PolylineData::getLineWeightCount()
{
    return static_cast<int>(m_lineWeights.size());
}

std::vector<double> PolylineData::getBulges() const
{
    return m_bulges;
}

void PolylineData::setBulges(const std::vector<double>& vecBulges)
{
    m_bulges = vecBulges;
}

double PolylineData::getBulgeAt(int i) const
{
    return m_bulges.at(i);
}

void PolylineData::insertBulge(int i, double bulge)
{
    m_bulges.insert(m_bulges.begin() + i, bulge);
}

void PolylineData::appendBulge(const double& bulge)
{
    m_bulges.emplace_back(bulge);
}

void PolylineData::removeBulge(int i)
{
    m_bulges.erase(m_bulges.begin() + i);
}

int PolylineData::getBulgesCount() const
{
    return static_cast<int>(m_bulges.size());
}

bool PolylineData::getIsClosed() const
{
    return m_isClosed;
}

void PolylineData::setIsClosed(const bool& isClosed)
{
    m_isClosed = isClosed;
}
