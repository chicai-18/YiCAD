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

/// @file GeCircArc3d.h
/// @brief 3D 纯值圆 GeCircle3d 与圆弧 GeCircArc3d

#ifndef GECIRCARC3D_H
#define GECIRCARC3D_H

#include <optional>
#include <type_traits>

#include "GeBox3d.h"
#include "GePlane.h"
#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class GeMatrix3d;

/// @brief 3D 纯值圆（法向单位化，参数域 [0, 2π]）
class GeCircle3d
{
public:
    GePoint3d  center = GePoint3d::origin();
    GeVector3d normal = GeVector3d::zAxis();
    double     radius = 0.0;

    /// @brief 默认构造（半径 0）
    constexpr GeCircle3d() noexcept = default;

    /// @brief 由圆心、半径和法向量构造圆
    GeCircle3d(const GePoint3d& centerPt, double r, const GeVector3d& n = GeVector3d::kZAxis) noexcept;

    /// @brief 由不共线三点构造外接圆；共线返回 std::nullopt
    static std::optional<GeCircle3d> fromThreePoints(const GePoint3d& p1,
                                                     const GePoint3d& p2,
                                                     const GePoint3d& p3,
                                                     const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 圆是否有效（半径大于容差且法向非零）
    bool isValid(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 返回圆所在平面
    GePlane plane() const noexcept { return GePlane(center, normal); }

    /// @brief 返回由任意轴算法得到的局部 X 轴基准方向
    GeVector3d refAxis() const noexcept;

    /// @brief 返回局部 Y 轴方向（normal × refAxis）
    GeVector3d yAxis() const noexcept;

    constexpr double startParam() const noexcept { return 0.0; }
    constexpr double endParam() const noexcept { return kGeTwoPi; }
    constexpr bool isClosed() const noexcept { return true; }

    /// @brief 参数 t（弧度）处的点
    GePoint3d pointAtParam(double t) const noexcept;

    /// @brief 参数 t 处的一阶导数（切向量，模长等于半径）
    GeVector3d firstDeriv(double t) const noexcept;

    /// @brief 计算点投影到圆平面后相对于 refAxis 的角度 [0, 2π)
    double angleOfPoint(const GePoint3d& pt) const noexcept;

    /// @brief 若点位于圆上则返回其参数，否则返回 std::nullopt
    std::optional<double> paramAtPoint(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 圆周长
    double length() const noexcept { return kGeTwoPi * radius; }

    /// @brief 圆面积
    double area() const noexcept { return kGePi * radius * radius; }

    /// @brief 圆上距离 pt 最近的点
    GePoint3d closestPointTo(const GePoint3d& pt) const noexcept;

    /// @brief 点到圆周的 3D 距离
    double distanceTo(const GePoint3d& pt) const noexcept;

    /// @brief 判断点是否在圆周上
    bool isOn(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 精确 3D 闭式轴对齐包围盒
    GeBox3d boundingBox() const noexcept;

    /// @brief 使用 4x4 矩阵变换圆；若在圆平面内非相似缩放则返回 std::nullopt
    std::optional<GeCircle3d> transformBy(const GeMatrix3d& xform,
                                          const GeTol& tol = GeTol::defaultTol()) const noexcept;

    constexpr bool operator==(const GeCircle3d&) const noexcept = default;
};

/// @brief 3D 纯值圆弧（绕 normal 逆时针，endAngle >= startAngle，扫角 ∈ [0, 2π]）
class GeCircArc3d
{
public:
    GePoint3d  center = GePoint3d::origin();
    GeVector3d normal = GeVector3d::zAxis();
    GeVector3d refVec = GeVector3d::xAxis();
    double     radius = 0.0;
    double     startAngle = 0.0;
    double     endAngle = 0.0;

    /// @brief 默认构造
    constexpr GeCircArc3d() noexcept = default;

    /// @brief 由圆心、半径、起止角与法向量构造（refVec 取任意轴算法 X 轴）
    GeCircArc3d(const GePoint3d& centerPt,
                double r,
                double startAng,
                double endAng,
                const GeVector3d& n = GeVector3d::kZAxis) noexcept;

    /// @brief 由完整局部坐标系构造（自动将 refVec 正交投影到法平面并单位化）
    GeCircArc3d(const GePoint3d& centerPt,
                const GeVector3d& n,
                const GeVector3d& refAxis,
                double r,
                double startAng,
                double endAng) noexcept;

    /// @brief 由三点构造圆弧（起点 p1、经由 p2、终点 p3，法向由 (p2-p1)×(p3-p1) 决定）
    static std::optional<GeCircArc3d> fromThreePoints(const GePoint3d& p1,
                                                      const GePoint3d& p2,
                                                      const GePoint3d& p3,
                                                      const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 由起终点、凸度与平面法向构造圆弧
    /// @details bulge > 0 沿 normal 逆时针；bulge < 0 时自动翻转弧法向使起终点与弧向保持一致
    static std::optional<GeCircArc3d> fromStartEndBulge(const GePoint3d& startPt,
                                                        const GePoint3d& endPt,
                                                        double bulge,
                                                        const GeVector3d& n = GeVector3d::kZAxis,
                                                        const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 圆弧是否有效（半径大于容差且扫角非负）
    bool isValid(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 是否为闭合整圆
    bool isClosed(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 局部 Y 轴方向（normal × refVec）
    GeVector3d yAxis() const noexcept { return normal.cross(refVec); }

    /// @brief 返回圆弧所在平面
    GePlane plane() const noexcept { return GePlane(center, normal); }

    /// @brief 扫角（弧度）
    double sweepAngle() const noexcept { return endAngle - startAngle; }

    /// @brief 对应凸度值 tan(sweepAngle / 4)
    double bulge() const noexcept;

    /// @brief 弧长
    double length() const noexcept { return radius * sweepAngle(); }

    GePoint3d startPoint() const noexcept { return pointAtParam(startAngle); }
    GePoint3d endPoint() const noexcept { return pointAtParam(endAngle); }
    GePoint3d midPoint() const noexcept { return pointAtParam(0.5 * (startAngle + endAngle)); }

    /// @brief 参数 t（弧度）处的点
    GePoint3d pointAtParam(double t) const noexcept;

    /// @brief 参数 t 处的一阶导数（切向量，模长等于半径）
    GeVector3d firstDeriv(double t) const noexcept;

    /// @brief 点投影到弧平面后相对 refVec 的角度（归到 [startAngle, startAngle + 2π)）
    double angleOfPoint(const GePoint3d& pt) const noexcept;

    /// @brief 若点位于圆弧上则返回其参数，否则返回 std::nullopt
    std::optional<double> paramAtPoint(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 圆弧（或所属整圆）上距离 pt 最近的点
    GePoint3d closestPointTo(const GePoint3d& pt, bool bounded = true) const noexcept;

    /// @brief 点到圆弧（或所属整圆）的距离
    double distanceTo(const GePoint3d& pt, bool bounded = true) const noexcept;

    /// @brief 判断点是否位于圆弧上
    bool isOn(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 精确 3D 闭式轴对齐包围盒（含端点与各轴向极值点）
    GeBox3d boundingBox() const noexcept;

    /// @brief 返回起点/终点互换且法向取反的圆弧
    GeCircArc3d reversed() const noexcept;

    /// @brief 返回所属整圆
    GeCircle3d asCircle() const noexcept { return GeCircle3d(center, radius, normal); }

    /// @brief 使用 4x4 矩阵变换圆弧；平面内非相似缩放返回 std::nullopt
    /// @details 镜像时自动翻转法向并保持起点、终点及参数映射一致
    std::optional<GeCircArc3d> transformBy(const GeMatrix3d& xform,
                                           const GeTol& tol = GeTol::defaultTol()) const noexcept;

    constexpr bool operator==(const GeCircArc3d&) const noexcept = default;
};

static_assert(!std::is_polymorphic_v<GeCircle3d>);
static_assert(std::is_trivially_copyable_v<GeCircle3d>);
static_assert(!std::is_polymorphic_v<GeCircArc3d>);
static_assert(std::is_trivially_copyable_v<GeCircArc3d>);

#endif // GECIRCARC3D_H
