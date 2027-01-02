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

/// @file DmCurve.cpp
/// @brief 参数化 3D 曲线抽象基类默认实现

#include "DmCurve.h"
#include "IDmFiler.h"

#include <cmath>
#include <iterator>

#include "Quadratic.h"

TYPESYSTEM_SOURCE_ABSTRACT(DmCurve, DmEntity, 0)

DmCurve::DmCurve(DmEntity* /*parent*/)
    : DmEntity()
{
}

bool DmCurve::isPeriodic() const
{
    return false;
}

bool DmCurve::hasStartPoint() const
{
    return true;
}

bool DmCurve::hasEndPoint() const
{
    return true;
}

std::optional<GePoint3d> DmCurve::startPoint() const
{
    if (!hasStartPoint())
    {
        return std::nullopt;
    }
    return pointAtParam(startParam());
}

std::optional<GePoint3d> DmCurve::endPoint() const
{
    if (!hasEndPoint())
    {
        return std::nullopt;
    }
    return pointAtParam(endParam());
}

bool DmCurve::isPlanar(GePlane& /*outPlane*/) const
{
    return false;
}

double DmCurve::getLength() const
{
    const double l = length();
    return std::isfinite(l) ? l : -1.0;
}

std::optional<GePoint3d> DmCurve::getStartpoint() const
{
    if (!hasStartPoint() || isPeriodic())
    {
        return std::nullopt;
    }
    return startPoint();
}

std::optional<GePoint3d> DmCurve::getEndpoint() const
{
    if (!hasEndPoint() || isPeriodic())
    {
        return std::nullopt;
    }
    return endPoint();
}

double DmCurve::getDirection1() const
{
    if (!hasStartPoint())
    {
        return 0.0;
    }
    const GeVector3d d = firstDeriv(startParam());
    return d.isZeroLength() ? 0.0 : d.angle2d();
}

double DmCurve::getDirection2() const
{
    if (!hasEndPoint())
    {
        return 0.0;
    }
    const GeVector3d d = -firstDeriv(endParam());
    return d.isZeroLength() ? 0.0 : d.angle2d();
}

GeVectorSolutions DmCurve::getTangentPoint(const GePoint3d& /*point*/) const
{
    return {};
}

std::optional<GeVector3d> DmCurve::getTangentDirection(const GePoint3d& point) const
{
    const std::optional<double> t = paramAtPoint(point);
    if (!t)
    {
        return std::nullopt;
    }
    const GeVector3d d = firstDeriv(*t);
    return d.isZeroLength() ? std::nullopt : std::optional<GeVector3d>(d);
}

Quadratic DmCurve::getQuadratic() const
{
    return Quadratic{};
}

bool DmCurve::isTangent(const CircleData& /*circleData*/) const
{
    return false;
}

bool DmCurve::offset(const GePoint3d& /*coord*/, const double& /*distance*/)
{
    return false;
}

std::vector<DmEntity*> DmCurve::offsetTwoSides(const double& /*distance*/) const
{
    return {};
}

void DmCurve::moveStartpoint(const GePoint3d& /*pos*/)
{
}

void DmCurve::moveEndpoint(const GePoint3d& /*pos*/)
{
}

void DmCurve::trimStartpoint(const GePoint3d& pos)
{
    moveStartpoint(pos);
}

void DmCurve::trimEndpoint(const GePoint3d& pos)
{
    moveEndpoint(pos);
}

DM::Ending DmCurve::getTrimPoint(const GePoint3d& /*coord*/, const GePoint3d& /*trimPoint*/)
{
    return DM::EndingNone;
}

bool DmCurve::canSplit() const
{
    return false;
}

bool DmCurve::canSplitAtPoint() const
{
    return canSplit();
}

bool DmCurve::splitAt(const GePoint3d& /*cutCoord*/,
                      std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    return false;
}

bool DmCurve::splitBetween(const GePoint3d& firstCoord,
                           const GePoint3d& secondCoord,
                           std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    if (!validateSplitBetweenPoints(firstCoord, secondCoord))
    {
        return false;
    }

    std::vector<std::unique_ptr<DmEntity>> firstPass;
    if (splitAt(firstCoord, firstPass) && !firstPass.empty())
    {
        for (std::size_t i = 0; i < firstPass.size(); ++i)
        {
            if (!firstPass[i])
            {
                continue;
            }
            auto* firstCurve = yicad_dynamic_cast<DmCurve>(firstPass[i].get());
            std::vector<std::unique_ptr<DmEntity>> secondPass;
            if (firstCurve && firstCurve->splitAt(secondCoord, secondPass) && !secondPass.empty())
            {
                for (std::size_t j = 0; j < firstPass.size(); ++j)
                {
                    if (j != i && firstPass[j])
                    {
                        outSegments.push_back(std::move(firstPass[j]));
                    }
                }
                for (auto& seg : secondPass)
                {
                    if (seg)
                    {
                        outSegments.push_back(std::move(seg));
                    }
                }
                return !outSegments.empty();
            }
        }
        for (auto& seg : firstPass)
        {
            if (seg)
            {
                outSegments.push_back(std::move(seg));
            }
        }
        return !outSegments.empty();
    }

    // 首次单点打断失败（如 firstCoord 恰在开曲线端点上，单交点修剪必走此路），回退到 secondCoord
    return splitAt(secondCoord, outSegments);
}

std::optional<GePoint3d> DmCurve::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    std::optional<GePoint3d> ret;
    const std::optional<GePoint3d> vp1 = getStartpoint();
    const std::optional<GePoint3d> vp2 = getEndpoint();
    if (!vp1 || !vp2)
    {
        if (dist)
        {
            *dist = minDist;
        }
        return ret;
    }

    const double d1 = (coord - *vp1).length2dSq();
    const double d2 = (coord - *vp2).length2dSq();
    if (d1 < d2)
    {
        ret = vp1;
        minDist = std::sqrt(d1);
    }
    else
    {
        ret = vp2;
        minDist = std::sqrt(d2);
    }
    if (dist)
    {
        *dist = minDist;
    }
    return ret;
}

std::optional<GePoint3d> DmCurve::getNearestCenter(const GePoint3d& /*coord*/, double* dist) const
{
    if (dist)
    {
        *dist = DM_MAXDOUBLE;
    }
    return std::nullopt;
}

bool DmCurve::validateSplitAtPoint(const GePoint3d& cutCoord) const
{
    if (!canSplitAtPoint())
    {
        return false;
    }
    const std::optional<GePoint3d> sp = getStartpoint();
    const std::optional<GePoint3d> ep = getEndpoint();
    if ((sp && cutCoord.distance2dTo(*sp) < DM_TOLERANCE) ||
        (ep && cutCoord.distance2dTo(*ep) < DM_TOLERANCE))
    {
        return false;
    }
    return isPointOnEntity(cutCoord);
}

bool DmCurve::validateSplitBetweenPoints(const GePoint3d& firstCoord, const GePoint3d& secondCoord) const
{
    if (firstCoord.distance2dTo(secondCoord) < DM_TOLERANCE)
    {
        return false;
    }
    if (!canSplit())
    {
        return false;
    }
    return isPointOnEntity(firstCoord) && isPointOnEntity(secondCoord);
}

void DmCurve::applySplitSegmentAttributes(DmEntity& seg) const
{
    seg.setPen(getPen(false));
    seg.setLayer(getLayer(false));
    seg.update();
}

GePlane DmCurve::planeForLinear(const GePoint3d& origin, const GeVector3d& dir) noexcept
{
    const std::optional<GeVector3d> unitOpt = dir.tryNormalized();
    if (!unitOpt)
    {
        return GePlane(origin, GeVector3d::kZAxis);
    }
    const GeVector3d& unitDir = *unitOpt;
    if (std::fabs(unitDir.z) <= GeTol::defaultTol().equalVector)
    {
        return GePlane(origin, GeVector3d::kZAxis);
    }
    GeVector3d xAxis;
    GeVector3d yAxis;
    GeVector3d zAxis;
    GeVector3d::arbitraryAxisBasis(unitDir, xAxis, yAxis, zAxis);
    return GePlane(origin, xAxis);
}

void DmCurve::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);
}

void DmCurve::filerIn(IDmFiler& filer)
{
    DmEntity::filerIn(filer);
}
