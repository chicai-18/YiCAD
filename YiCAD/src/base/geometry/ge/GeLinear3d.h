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

/// @file GeLinear3d.h
/// @brief 3D 纯值线性曲线（无限直线 GeLine3d、射线 GeRay3d、线段 GeLineSeg3d）

#ifndef GELINEAR3D_H
#define GELINEAR3D_H

#include <optional>
#include <type_traits>

#include "GeBox3d.h"
#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class GeMatrix3d;

/// @brief 3D 无限直线（方向向量单位化，参数域 (-∞, +∞)）
class GeLine3d
{
public:
    GePoint3d  origin = GePoint3d::origin();
    GeVector3d direction = GeVector3d::xAxis();

    /// @brief 默认构造为过原点沿 +X 方向的直线
    constexpr GeLine3d() noexcept = default;

    /// @brief 由原点与方向构造直线（内部单位化方向）
    GeLine3d(const GePoint3d& pt, const GeVector3d& dir) noexcept;

    /// @brief 由两点构造直线；两点重合返回 std::nullopt
    static std::optional<GeLine3d> fromTwoPoints(const GePoint3d& p1,
                                                 const GePoint3d& p2,
                                                 const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 直线是否有效（方向非零）
    bool isValid(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 参数 t 处的点：origin + direction * t
    GePoint3d pointAtParam(double t) const noexcept;

    /// @brief 参数 t 处的一阶导数（常为 direction）
    GeVector3d firstDeriv(double /*t*/ = 0.0) const noexcept { return direction; }

    /// @brief 将点投影到直线并返回投影参数 t
    double projectedParam(const GePoint3d& pt) const noexcept;

    /// @brief 若点位于直线上则返回其参数，否则返回 std::nullopt
    std::optional<double> paramAtPoint(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 空间中距离 pt 最近的点
    GePoint3d closestPointTo(const GePoint3d& pt) const noexcept;

    /// @brief 点到直线的距离
    double distanceTo(const GePoint3d& pt) const noexcept;

    /// @brief 判断点是否在直线上
    bool isOn(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 变换直线（奇异方向返回 std::nullopt）
    std::optional<GeLine3d> transformBy(const GeMatrix3d& xform, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    constexpr bool operator==(const GeLine3d&) const noexcept = default;
};

/// @brief 3D 射线（方向向量单位化，参数域 [0, +∞)）
class GeRay3d
{
public:
    GePoint3d  origin = GePoint3d::origin();
    GeVector3d direction = GeVector3d::xAxis();

    /// @brief 默认构造为从原点出发沿 +X 方向的射线
    constexpr GeRay3d() noexcept = default;

    /// @brief 由起点与方向构造射线（内部单位化方向）
    GeRay3d(const GePoint3d& startPt, const GeVector3d& dir) noexcept;

    /// @brief 由起点与方向经过点构造射线；两点重合返回 std::nullopt
    static std::optional<GeRay3d> fromTwoPoints(const GePoint3d& startPt,
                                                const GePoint3d& throughPt,
                                                const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 射线是否有效（方向非零）
    bool isValid(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 返回射线起点
    constexpr const GePoint3d& startPoint() const noexcept { return origin; }

    /// @brief 参数 t 处的点：origin + direction * t
    GePoint3d pointAtParam(double t) const noexcept;

    /// @brief 参数 t 处的一阶导数
    GeVector3d firstDeriv(double /*t*/ = 0.0) const noexcept { return direction; }

    /// @brief 将点投影到射线所在直线并返回参数（未夹紧）
    double projectedParam(const GePoint3d& pt) const noexcept;

    /// @brief 若点位于射线上（t >= 0）则返回参数，否则返回 std::nullopt
    std::optional<double> paramAtPoint(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 射线上距离 pt 最近的点（t >= 0）
    GePoint3d closestPointTo(const GePoint3d& pt) const noexcept;

    /// @brief 点到射线的距离
    double distanceTo(const GePoint3d& pt) const noexcept;

    /// @brief 判断点是否在射线上
    bool isOn(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 转换为无限直线
    GeLine3d asInfiniteLine() const noexcept { return GeLine3d(origin, direction); }

    /// @brief 变换射线（奇异方向返回 std::nullopt）
    std::optional<GeRay3d> transformBy(const GeMatrix3d& xform, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    constexpr bool operator==(const GeRay3d&) const noexcept = default;
};

/// @brief 3D 有限线段（参数域 [0, 1]）
class GeLineSeg3d
{
public:
    GePoint3d startPoint = GePoint3d::origin();
    GePoint3d endPoint = GePoint3d::origin();

    /// @brief 默认构造为退化零长线段
    constexpr GeLineSeg3d() noexcept = default;

    /// @brief 由起终点构造线段
    constexpr GeLineSeg3d(const GePoint3d& p1, const GePoint3d& p2) noexcept
        : startPoint(p1)
        , endPoint(p2)
    {
    }

    /// @brief 线段是否有效（长度大于容差）
    bool isValid(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 线段方向向量（单位化；退化返回 kZero）
    GeVector3d direction(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 线段长度
    double length() const noexcept;

    /// @brief 线段中点
    GePoint3d midPoint() const noexcept;

    /// @brief 参数 t 处的点：startPoint + (endPoint - startPoint) * t
    GePoint3d pointAtParam(double t) const noexcept;

    /// @brief 参数 t 处的一阶导数（常为 endPoint - startPoint）
    GeVector3d firstDeriv(double /*t*/ = 0.0) const noexcept { return endPoint - startPoint; }

    /// @brief 若点位于有限线段上（t ∈ [0, 1]）则返回参数，否则返回 std::nullopt
    std::optional<double> paramAtPoint(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 线段（或延长线）上距离 pt 最近的点
    GePoint3d closestPointTo(const GePoint3d& pt, bool bounded = true) const noexcept;

    /// @brief 点到线段（或延长线）的距离
    double distanceTo(const GePoint3d& pt, bool bounded = true) const noexcept;

    /// @brief 判断点是否位于有限线段上
    bool isOn(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 计算轴对齐包围盒
    GeBox3d boundingBox() const noexcept;

    /// @brief 返回反转后的线段
    constexpr GeLineSeg3d reversed() const noexcept { return GeLineSeg3d(endPoint, startPoint); }

    /// @brief 转换为无限直线
    GeLine3d asInfiniteLine() const noexcept { return GeLine3d(startPoint, endPoint - startPoint); }

    /// @brief 变换线段
    GeLineSeg3d transformBy(const GeMatrix3d& xform) const noexcept;

    constexpr bool operator==(const GeLineSeg3d&) const noexcept = default;
};

static_assert(!std::is_polymorphic_v<GeLine3d>);
static_assert(std::is_trivially_copyable_v<GeLine3d>);
static_assert(!std::is_polymorphic_v<GeRay3d>);
static_assert(std::is_trivially_copyable_v<GeRay3d>);
static_assert(!std::is_polymorphic_v<GeLineSeg3d>);
static_assert(std::is_trivially_copyable_v<GeLineSeg3d>);

#endif // GELINEAR3D_H
