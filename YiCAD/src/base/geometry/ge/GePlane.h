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

/// @file GePlane.h
/// @brief 3D 纯数学平面类型（原点 + 单位法向）

#ifndef GEPLANE_H
#define GEPLANE_H

#include <optional>
#include <type_traits>

#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class GeMatrix3d;

/// @brief 3D 无限平面值类型（法向始终为单位向量）
class GePlane
{
public:
    static const GePlane kXYPlane;
    static const GePlane kYZPlane;
    static const GePlane kZXPlane;

    /// @brief 默认构造为 XY 平面（原点 0，法向 +Z）
    constexpr GePlane() noexcept = default;

    /// @brief 由原点与法向量构造平面（内部自动单位化法向，零法向回退 +Z）
    GePlane(const GePoint3d& origin, const GeVector3d& normal) noexcept;

    /// @brief 由原点与两个切向基向量构造平面（法向取 uAxis × vAxis 单位化）
    GePlane(const GePoint3d& origin, const GeVector3d& uAxis, const GeVector3d& vAxis) noexcept;

    /// @brief 由三点构造平面；三点共线返回 std::nullopt
    static std::optional<GePlane> fromThreePoints(const GePoint3d& p1,
                                                  const GePoint3d& p2,
                                                  const GePoint3d& p3,
                                                  const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 由法向量与沿法向的高程构造平面
    static GePlane fromNormalAndElevation(const GeVector3d& normal, double elevation) noexcept;

    /// @brief 返回平面原点
    constexpr const GePoint3d& origin() const noexcept { return m_origin; }

    /// @brief 返回单位法向量
    constexpr const GeVector3d& normal() const noexcept { return m_normal; }

    /// @brief 点到平面的有符号距离
    double signedDistanceTo(const GePoint3d& pt) const noexcept;

    /// @brief 点到平面的无符号距离
    double distanceTo(const GePoint3d& pt) const noexcept;

    /// @brief 判断点是否位于平面内
    bool contains(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 返回平面上距离 pt 最近的点（即正交投影点）
    GePoint3d closestPointTo(const GePoint3d& pt) const noexcept;

    /// @brief 将点正交投影到平面上
    GePoint3d projectPoint(const GePoint3d& pt) const noexcept;

    /// @brief 将向量正交投影到平面内
    GeVector3d projectVector(const GeVector3d& v) const noexcept;

    /// @brief 将点关于本平面镜像
    GePoint3d mirrorPoint(const GePoint3d& pt) const noexcept;

    /// @brief 将向量关于本平面镜像
    GeVector3d mirrorVector(const GeVector3d& v) const noexcept;

    /// @brief 判断两平面是否平行
    bool isParallelTo(const GePlane& other, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 判断两平面是否重合（忽略法向符号）
    bool isCoplanarTo(const GePlane& other, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 判断两平面是否正交
    bool isPerpendicularTo(const GePlane& other, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 获取基于 AutoCAD 任意轴算法的平面右手坐标系
    void getCoordinateSystem(GePoint3d& outOrigin, GeVector3d& outXAxis, GeVector3d& outYAxis) const noexcept;

    /// @brief 使用 4x4 矩阵原地变换平面（原点经 transformPoint，法向经 transformNormal）
    GePlane& transformBy(const GeMatrix3d& xform) noexcept;

    /// @brief 容差相等比较（比较原点共面与法向同向）
    bool isEqualTo(const GePlane& other, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    constexpr bool operator==(const GePlane&) const noexcept = default;

private:
    GePoint3d  m_origin = GePoint3d::origin();
    GeVector3d m_normal = GeVector3d::zAxis();
};

inline const GePlane GePlane::kXYPlane{};
inline const GePlane GePlane::kYZPlane{GePoint3d::origin(), GeVector3d::xAxis()};
inline const GePlane GePlane::kZXPlane{GePoint3d::origin(), GeVector3d::yAxis()};

static_assert(!std::is_polymorphic_v<GePlane>);
static_assert(std::is_trivially_copyable_v<GePlane>);

#endif // GEPLANE_H
