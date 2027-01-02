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

#include <cmath>
#include <iterator>

#include "GeInterop.h"
#include "Quadratic.h"

TYPESYSTEM_SOURCE_ABSTRACT(DmCurve, DmEntity, 0)

DmCurve::DmCurve(DmEntity* parent)
    : DmEntity(parent)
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

DmVector DmCurve::getStartpoint() const
{
    if (!hasStartPoint() || isPeriodic())
    {
        return DmVector(false);
    }
    const std::optional<GePoint3d> p = startPoint();
    return p ? toDmVector(*p) : DmVector(false);
}

DmVector DmCurve::getEndpoint() const
{
    if (!hasEndPoint() || isPeriodic())
    {
        return DmVector(false);
    }
    const std::optional<GePoint3d> p = endPoint();
    return p ? toDmVector(*p) : DmVector(false);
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

DmVectorSolutions DmCurve::getTangentPoint(const DmVector& /*point*/) const
{
    return {};
}

DmVector DmCurve::getTangentDirection(const DmVector& point) const
{
    if (!point.valid)
    {
        return DmVector(false);
    }
    const std::optional<double> t = paramAtPoint(toGePoint3d(point));
    if (!t)
    {
        return DmVector(false);
    }
    const GeVector3d d = firstDeriv(*t);
    return d.isZeroLength() ? DmVector(false) : toDmVector(d);
}

Quadratic DmCurve::getQuadratic() const
{
    return Quadratic{};
}

bool DmCurve::isTangent(const CircleData& /*circleData*/) const
{
    return false;
}

bool DmCurve::offset(const DmVector& /*coord*/, const double& /*distance*/)
{
    return false;
}

std::vector<DmEntity*> DmCurve::offsetTwoSides(const double& /*distance*/) const
{
    return {};
}

void DmCurve::moveStartpoint(const DmVector& /*pos*/)
{
}

void DmCurve::moveEndpoint(const DmVector& /*pos*/)
{
}

void DmCurve::trimStartpoint(const DmVector& pos)
{
    moveStartpoint(pos);
}

void DmCurve::trimEndpoint(const DmVector& pos)
{
    moveEndpoint(pos);
}

DM::Ending DmCurve::getTrimPoint(const DmVector& /*coord*/, const DmVector& /*trimPoint*/)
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

bool DmCurve::splitAt(const DmVector& /*cutCoord*/,
                      std::vector<std::unique_ptr<DmEntity>>& outSegments) const
{
    outSegments.clear();
    return false;
}

bool DmCurve::splitBetween(const DmVector& firstCoord,
                           const DmVector& secondCoord,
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

DmVector DmCurve::getNearestEndpoint(const DmVector& coord, double* dist) const
{
    double minDist = DM_MAXDOUBLE;
    DmVector ret(false);
    const DmVector vp1(getStartpoint());
    const DmVector vp2(getEndpoint());
    if (!vp1.valid || !vp2.valid)
    {
        if (dist)
        {
            *dist = minDist;
        }
        return ret;
    }

    const double d1((coord - vp1).squared());
    const double d2((coord - vp2).squared());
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

DmVector DmCurve::getNearestCenter(const DmVector& /*coord*/, double* dist) const
{
    if (dist)
    {
        *dist = DM_MAXDOUBLE;
    }
    return DmVector(false);
}

bool DmCurve::validateSplitAtPoint(const DmVector& cutCoord) const
{
    if (!cutCoord.valid || !canSplitAtPoint())
    {
        return false;
    }
    if (cutCoord.distanceTo(getStartpoint()) < DM_TOLERANCE ||
        cutCoord.distanceTo(getEndpoint()) < DM_TOLERANCE)
    {
        return false;
    }
    return isPointOnEntity(cutCoord);
}

bool DmCurve::validateSplitBetweenPoints(const DmVector& firstCoord, const DmVector& secondCoord) const
{
    if (!firstCoord.valid || !secondCoord.valid)
    {
        return false;
    }
    if (firstCoord.distanceTo(secondCoord) < DM_TOLERANCE)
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

void DmCurve::saveStream(OutputStream& wrt) const
{
    DmEntity::saveStream(wrt);
}

void DmCurve::restoreStream(InputStream& reader, const std::vector<PAIR>& revs)
{
    const int fileRev = getRevisionId("DmCurve", revs);
    if (revId > fileRev)
    {
        DmEntity::restoreStream(reader, revs);
        restoreStreamWithRev(reader, fileRev);
    }
    else
    {
        restoreStream(reader);
    }
}

void DmCurve::restoreStreamWithRev(InputStream& rdr, int rev)
{
    DmEntity::restoreStreamWithRev(rdr, rev);
}

void DmCurve::restoreStream(InputStream& rdr)
{
    DmEntity::restoreStream(rdr);
}
