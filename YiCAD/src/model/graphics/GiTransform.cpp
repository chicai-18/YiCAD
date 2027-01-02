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

/// @file GiTransform.cpp
/// @brief GiTransform 实现（基于 4×4 GeMatrix3d）

#include "GiTransform.h"

#include <algorithm>
#include <cmath>
#include <optional>

GiTransform::GiTransform(double a, double b, double c, double d, double tx, double ty) noexcept
{
    m_matrix.entry[0][0] = a;
    m_matrix.entry[1][0] = b;
    m_matrix.entry[0][1] = c;
    m_matrix.entry[1][1] = d;
    m_matrix.entry[0][3] = tx;
    m_matrix.entry[1][3] = ty;
    m_matrix.entry[2][2] = 1.0;
    m_matrix.entry[3][3] = 1.0;
}

GiTransform GiTransform::translation(const GeVector3d& offset) noexcept
{
    return GiTransform(GeMatrix3d::translation(offset));
}

GiTransform GiTransform::rotation(double angle, const GePoint3d& center) noexcept
{
    return GiTransform(GeMatrix3d::rotationZ(angle, center));
}

GiTransform GiTransform::scaling(const GeVector3d& factor, const GePoint3d& center) noexcept
{
    const double sz = std::abs(factor.z) > 0.0 ? factor.z : 1.0;
    return GiTransform(GeMatrix3d::scaling(factor.x, factor.y, sz, center));
}

GiTransform GiTransform::mirroring(const GePoint3d& axisPoint1, const GePoint3d& axisPoint2) noexcept
{
    return GiTransform(GeMatrix3d::mirroring(axisPoint1, axisPoint2, GeVector3d::kZAxis));
}

GePoint3d GiTransform::apply(const GePoint3d& point) const noexcept
{
    return m_matrix.transformPoint(point);
}

GeVector3d GiTransform::applyVector(const GeVector3d& vector) const noexcept
{
    return m_matrix.transformVector(vector);
}

GiTransform GiTransform::operator*(const GiTransform& rhs) const noexcept
{
    return GiTransform(m_matrix * rhs.m_matrix);
}

GiTransform GiTransform::inverse() const noexcept
{
    const std::optional<GeMatrix3d> inv = m_matrix.tryInverse();
    return inv ? GiTransform(*inv) : GiTransform();
}

double GiTransform::determinant() const noexcept
{
    return a() * d() - b() * c();
}

bool GiTransform::isIdentity(double tolerance) const noexcept
{
    const GeMatrix3d id = GeMatrix3d::identity();
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            if (std::abs(m_matrix.entry[r][c] - id.entry[r][c]) > tolerance)
            {
                return false;
            }
        }
    }
    return true;
}

bool GiTransform::isSimilarity(double* scale, double tolerance) const noexcept
{
    const double lenX = std::hypot(a(), b());
    const double lenY = std::hypot(c(), d());
    const double ref = std::max(lenX, lenY);
    if (ref <= 0.0)
    {
        return false;
    }
    const double dot = a() * c() + b() * d();
    const bool similar = std::abs(lenX - lenY) <= tolerance * ref
        && std::abs(dot) <= tolerance * ref * ref;
    if (similar && scale != nullptr)
    {
        *scale = lenX;
    }
    return similar;
}
