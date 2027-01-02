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

/// @file GeOffset.h
/// @brief 纯数学 2D/共面 3D 曲线偏移工具 GeOffset
///
/// 统一正负号约定：沿 T × planeNormal 方向偏移 distance 为正值。
/// 对 +Z 平面内的逆时针圆、圆弧、椭圆与闭合多段线：正值向外扩张，负值向内收缩；
/// 对沿 +X 方向的直线：T × (+Z) = -Y，正值向 -Y（右侧）偏移，负值向 +Y（左侧）偏移。

#ifndef GEOFFSET_H
#define GEOFFSET_H

#include <optional>
#include <vector>

#include "GeCircArc3d.h"
#include "GeEllipse3d.h"
#include "GeLinear3d.h"
#include "GePoint3d.h"
#include "GePolyline2d.h"
#include "GeTol.h"
#include "GeVector3d.h"

/// @brief 曲线偏移算法静态工具类
class GeOffset
{
public:
    GeOffset() = delete;

    /// @brief 偏移无限直线（沿 T × planeNormal 方向偏移 distance）
    static std::optional<GeLine3d> offset(const GeLine3d& line,
                                          double distance,
                                          const GeVector3d& planeNormal = GeVector3d::kZAxis,
                                          const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 偏移射线（沿 T × planeNormal 方向偏移 distance）
    static std::optional<GeRay3d> offset(const GeRay3d& ray,
                                         double distance,
                                         const GeVector3d& planeNormal = GeVector3d::kZAxis,
                                         const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 偏移线段（沿 T × planeNormal 方向偏移 distance）
    static std::optional<GeLineSeg3d> offset(const GeLineSeg3d& seg,
                                             double distance,
                                             const GeVector3d& planeNormal = GeVector3d::kZAxis,
                                             const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 偏移圆（正值扩大半径，负值缩小半径；半径坍缩返回 std::nullopt）
    static std::optional<GeCircle3d> offset(const GeCircle3d& circle,
                                            double distance,
                                            const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 偏移圆弧（正值扩大半径，负值缩小半径；半径坍缩返回 std::nullopt）
    static std::optional<GeCircArc3d> offset(const GeCircArc3d& arc,
                                             double distance,
                                             const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 同心半轴近似偏移椭圆 (a + distance, b + distance)；半轴坍缩返回 std::nullopt
    static std::optional<GeEllipse3d> offset(const GeEllipse3d& ellipse,
                                             double distance,
                                             const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 计算椭圆的精确等距平行曲线采样点（沿法向 T × normal 偏移 distance）
    static std::vector<GePoint3d> offsetParallelPoints(const GeEllipse3d& ellipse,
                                                       double distance,
                                                       int samples = 64);

    /// @brief 偏移带凸度的轻量化多段线（逐段偏移 + 交点衔接）
    static std::optional<GePolyline2d> offset(const GePolyline2d& poly,
                                              double distance,
                                              const GeTol& tol = GeTol::defaultTol());

    // -----------------------------------------------------------------------
    // 基于侧点自动确定偏移方向的便捷函数（distance 取绝对值）
    // -----------------------------------------------------------------------
    static std::optional<GeLine3d> offsetToward(const GeLine3d& line,
                                                const GePoint3d& sidePoint,
                                                double distance,
                                                const GeVector3d& planeNormal = GeVector3d::kZAxis,
                                                const GeTol& tol = GeTol::defaultTol()) noexcept;

    static std::optional<GeRay3d> offsetToward(const GeRay3d& ray,
                                               const GePoint3d& sidePoint,
                                               double distance,
                                               const GeVector3d& planeNormal = GeVector3d::kZAxis,
                                               const GeTol& tol = GeTol::defaultTol()) noexcept;

    static std::optional<GeLineSeg3d> offsetToward(const GeLineSeg3d& seg,
                                                   const GePoint3d& sidePoint,
                                                   double distance,
                                                   const GeVector3d& planeNormal = GeVector3d::kZAxis,
                                                   const GeTol& tol = GeTol::defaultTol()) noexcept;

    static std::optional<GeCircle3d> offsetToward(const GeCircle3d& circle,
                                                  const GePoint3d& sidePoint,
                                                  double distance,
                                                  const GeTol& tol = GeTol::defaultTol()) noexcept;

    static std::optional<GeCircArc3d> offsetToward(const GeCircArc3d& arc,
                                                   const GePoint3d& sidePoint,
                                                   double distance,
                                                   const GeTol& tol = GeTol::defaultTol()) noexcept;

    static std::optional<GePolyline2d> offsetToward(const GePolyline2d& poly,
                                                    const GePoint3d& sidePoint,
                                                    double distance,
                                                    const GeTol& tol = GeTol::defaultTol());
};

#endif // GEOFFSET_H
