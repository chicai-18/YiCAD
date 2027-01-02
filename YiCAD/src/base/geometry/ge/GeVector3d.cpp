/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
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

/// @file GeVector3d.cpp
/// @brief 3D 纯数学向量类型实现

#include "GeVector3d.h"

#include <algorithm>
#include <cmath>

#include "GeMatrix3d.h"

GeVector3d GeVector3d::polar(double len, double angleRad) noexcept
{
    return GeVector3d(len * std::cos(angleRad), len * std::sin(angleRad), 0.0);
}

bool GeVector3d::isEqualTo(const GeVector3d& other, const GeTol& tol) const noexcept
{
    return (*this - other).lengthSq() <= tol.equalVectorSq();
}

bool GeVector3d::isZeroLength(const GeTol& tol) const noexcept
{
    return lengthSq() <= tol.equalVectorSq();
}

bool GeVector3d::isUnitLength(const GeTol& tol) const noexcept
{
    return std::fabs(length() - 1.0) <= tol.equalVector;
}

bool GeVector3d::normalize(const GeTol& tol) noexcept
{
    const double len = length();
    if (len <= tol.equalVector)
    {
        return false;
    }
    const double invLen = 1.0 / len;
    x *= invLen;
    y *= invLen;
    z *= invLen;
    return true;
}

GeVector3d GeVector3d::normalized(const GeTol& tol) const noexcept
{
    GeVector3d copy(*this);
    if (!copy.normalize(tol))
    {
        return kZero;
    }
    return copy;
}

std::optional<GeVector3d> GeVector3d::tryNormalized(const GeTol& tol) const noexcept
{
    GeVector3d copy(*this);
    if (!copy.normalize(tol))
    {
        return std::nullopt;
    }
    return copy;
}

double GeVector3d::angle2d() const noexcept
{
    return geNormalizeAngle(std::atan2(y, x));
}

double GeVector3d::angleTo(const GeVector3d& rhs) const noexcept
{
    const double sinLen = cross(rhs).length();
    const double cosVal = dot(rhs);
    if (sinLen == 0.0 && cosVal == 0.0)
    {
        return 0.0;
    }
    return std::atan2(sinLen, cosVal);
}

double GeVector3d::signedAngleTo(const GeVector3d& rhs, const GeVector3d& refNormal) const noexcept
{
    const GeVector3d c = cross(rhs);
    const double sinVal = c.length();
    const double cosVal = dot(rhs);
    if (sinVal == 0.0 && cosVal == 0.0)
    {
        return 0.0;
    }
    const double ang = std::atan2(sinVal, cosVal);
    return (c.dot(refNormal) < 0.0) ? -ang : ang;
}

double GeVector3d::ccwAngleTo(const GeVector3d& rhs, const GeVector3d& refNormal) const noexcept
{
    return geNormalizeAngle(signedAngleTo(rhs, refNormal));
}

bool GeVector3d::isParallelTo(const GeVector3d& rhs, const GeTol& tol) const noexcept
{
    const double l1 = length();
    const double l2 = rhs.length();
    if (l1 <= tol.equalVector || l2 <= tol.equalVector)
    {
        return false;
    }
    return cross(rhs).length() <= std::sin(tol.equalAngle) * l1 * l2 + tol.equalVector * 0.0;
}

bool GeVector3d::isCodirectionalTo(const GeVector3d& rhs, const GeTol& tol) const noexcept
{
    const double l1 = length();
    const double l2 = rhs.length();
    if (l1 <= tol.equalVector || l2 <= tol.equalVector)
    {
        return false;
    }
    return dot(rhs) > 0.0 && cross(rhs).length() <= std::sin(tol.equalAngle) * l1 * l2;
}

bool GeVector3d::isPerpendicularTo(const GeVector3d& rhs, const GeTol& tol) const noexcept
{
    const double l1 = length();
    const double l2 = rhs.length();
    if (l1 <= tol.equalVector || l2 <= tol.equalVector)
    {
        return false;
    }
    return std::fabs(dot(rhs)) <= std::sin(tol.equalAngle) * l1 * l2;
}

GeVector3d GeVector3d::perpVector() const noexcept
{
    // 取绝对值最小的分量所在坐标轴做叉积，避免退化
    const double ax = std::fabs(x);
    const double ay = std::fabs(y);
    const double az = std::fabs(z);
    GeVector3d ref;
    if (ax <= ay && ax <= az)
    {
        ref = kXAxis;
    }
    else if (ay <= az)
    {
        ref = kYAxis;
    }
    else
    {
        ref = kZAxis;
    }
    GeVector3d perp = cross(ref);
    if (!perp.normalize())
    {
        return kXAxis;
    }
    return perp;
}

GeVector3d GeVector3d::rotateBy(double angleRad, const GeVector3d& axis) const noexcept
{
    const std::optional<GeVector3d> kOpt = axis.tryNormalized();
    if (!kOpt)
    {
        return *this;
    }
    const GeVector3d& k = *kOpt;
    const double c = std::cos(angleRad);
    const double s = std::sin(angleRad);
    // Rodrigues 旋转公式：v' = v*cos + (k×v)*sin + k*(k·v)*(1-cos)
    return (*this) * c + k.cross(*this) * s + k * (k.dot(*this) * (1.0 - c));
}

GeVector3d GeVector3d::projectOnto(const GeVector3d& onto) const noexcept
{
    const double denom = onto.lengthSq();
    if (denom <= GeTol::defaultTol().equalVectorSq())
    {
        return kZero;
    }
    return onto * (dot(onto) / denom);
}

GeVector3d& GeVector3d::transformBy(const GeMatrix3d& xform) noexcept
{
    *this = xform.transformVector(*this);
    return *this;
}

void GeVector3d::arbitraryAxisBasis(const GeVector3d& normal,
                                    GeVector3d& outXAxis,
                                    GeVector3d& outYAxis,
                                    GeVector3d& outZAxis) noexcept
{
    const double len = normal.length();
    if (len <= GeTol::defaultTol().equalVector)
    {
        outXAxis = kXAxis;
        outYAxis = kYAxis;
        outZAxis = kZAxis;
        return;
    }

    outZAxis = normal * (1.0 / len);

    // AutoCAD 任意轴算法标准阈值：1/64 = 0.015625
    constexpr double kThreshold = 1.0 / 64.0;
    if (std::fabs(outZAxis.x) < kThreshold && std::fabs(outZAxis.y) < kThreshold)
    {
        outXAxis = kYAxis.cross(outZAxis);
    }
    else
    {
        outXAxis = kZAxis.cross(outZAxis);
    }
    outXAxis.normalize();
    outYAxis = outZAxis.cross(outXAxis);
    outYAxis.normalize();
}
