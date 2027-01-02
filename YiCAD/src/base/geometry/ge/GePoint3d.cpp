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

/// @file GePoint3d.cpp
/// @brief 3D 纯数学点类型实现

#include "GePoint3d.h"

#include "GeMatrix3d.h"
#include "GePlane.h"

bool GePoint3d::isEqualTo(const GePoint3d& other, const GeTol& tol) const noexcept
{
    return distanceSqTo(other) <= tol.equalPointSq();
}

GePoint3d& GePoint3d::transformBy(const GeMatrix3d& xform) noexcept
{
    *this = xform.transformPoint(*this);
    return *this;
}

GePoint3d& GePoint3d::rotateBy(double angleRad, const GeVector3d& axis, const GePoint3d& center) noexcept
{
    *this = center + (*this - center).rotateBy(angleRad, axis);
    return *this;
}

GePoint3d& GePoint3d::scaleBy(double factor, const GePoint3d& center) noexcept
{
    *this = center + (*this - center) * factor;
    return *this;
}

GePoint3d& GePoint3d::mirror(const GePlane& plane) noexcept
{
    *this = plane.mirrorPoint(*this);
    return *this;
}

GePoint3d& GePoint3d::mirror2d(const GePoint3d& p1, const GePoint3d& p2) noexcept
{
    const GeMatrix3d m = GeMatrix3d::mirroring(p1, p2, GeVector3d::kZAxis);
    *this = m.transformPoint(*this);
    return *this;
}

GePoint3d GePoint3d::projectOnto(const GePlane& plane) const noexcept
{
    return plane.projectPoint(*this);
}
