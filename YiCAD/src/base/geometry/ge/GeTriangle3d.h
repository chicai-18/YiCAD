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

/// @file GeTriangle3d.h
/// @brief 3D 纯值三角形几何基元 GeTriangle3d

#ifndef GETRIANGLE3D_H
#define GETRIANGLE3D_H

#include <optional>
#include <type_traits>

#include "GeBox3d.h"
#include "GePlane.h"
#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class GeMatrix3d;

/// @brief 3D 纯值三角形
class GeTriangle3d
{
public:
    GePoint3d a = GePoint3d::origin();
    GePoint3d b = GePoint3d::origin();
    GePoint3d c = GePoint3d::origin();

    constexpr GeTriangle3d() noexcept = default;

    constexpr GeTriangle3d(const GePoint3d& pa, const GePoint3d& pb, const GePoint3d& pc) noexcept
        : a(pa)
        , b(pb)
        , c(pc)
    {
    }

    /// @brief 非单位法向量 (b - a) × (c - a)
    constexpr GeVector3d rawNormal() const noexcept
    {
        return (b - a).cross(c - a);
    }

    /// @brief 单位法向量（退化返回 kZero）
    GeVector3d normal(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 是否退化（面积为零）
    bool isDegenerate(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 面积
    double area() const noexcept;

    /// @brief 周长
    double perimeter() const noexcept;

    /// @brief 重心
    constexpr GePoint3d centroid() const noexcept
    {
        return GePoint3d((a.x + b.x + c.x) / 3.0,
                         (a.y + b.y + c.y) / 3.0,
                         (a.z + b.z + c.z) / 3.0);
    }

    /// @brief 所在平面（退化返回 std::nullopt）
    std::optional<GePlane> plane(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 轴对齐包围盒
    GeBox3d boundingBox() const noexcept;

    /// @brief 计算点在三角形上的重心坐标 (u, v, w)，满足 u+v+w=1
    bool barycentric(const GePoint3d& pt, double& outU, double& outV, double& outW,
                     const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 判断点是否位于三角形内（含边界）
    bool contains(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 三角形上距离 pt 最近的点（Voronoi 区域精确算法）
    GePoint3d closestPointTo(const GePoint3d& pt) const noexcept;

    /// @brief 点到三角形的最短 3D 距离
    double distanceTo(const GePoint3d& pt) const noexcept;

    /// @brief 变换三角形
    GeTriangle3d transformBy(const GeMatrix3d& xform) const noexcept;

    constexpr bool operator==(const GeTriangle3d&) const noexcept = default;
};

static_assert(!std::is_polymorphic_v<GeTriangle3d>);
static_assert(std::is_trivially_copyable_v<GeTriangle3d>);

#endif // GETRIANGLE3D_H
