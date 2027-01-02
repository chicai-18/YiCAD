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

/// @file GeIntersect.h
/// @brief 3D 纯数学曲线与平面求交工具 GeIntersect

#ifndef GEINTERSECT_H
#define GEINTERSECT_H

#include <cstddef>
#include <optional>
#include <vector>

#include "GeCircArc3d.h"
#include "GeEllipse3d.h"
#include "GeLinear3d.h"
#include "GePlane.h"
#include "GePoint3d.h"
#include "GePolyline2d.h"
#include "GeTol.h"

/// @brief 单个交点记录
struct GeIntersectPoint
{
    GePoint3d point = GePoint3d::origin();
    double    param1 = 0.0;      ///< 在第一条几何体上的参数
    double    param2 = 0.0;      ///< 在第二条几何体上的参数
    bool      isTangent = false; ///< 是否为相切交点
};

/// @brief 求交结果集合
struct GeIntersectResult
{
    std::vector<GeIntersectPoint> points;
    bool isOverlap = false; ///< 是否存在共线/重合段

    bool empty() const noexcept { return points.empty(); }
    std::size_t size() const noexcept { return points.size(); }
    bool hasTangent() const noexcept
    {
        for (const auto& p : points)
        {
            if (p.isTangent)
            {
                return true;
            }
        }
        return false;
    }
};

/// @brief 纯数学 2D/3D 几何求交算法静态工具类
class GeIntersect
{
public:
    GeIntersect() = delete;

    // -----------------------------------------------------------------------
    // 线性对象 × 线性对象（支持全 3D 共面/重合/异面判定）
    // -----------------------------------------------------------------------
    static GeIntersectResult intersect(const GeLine3d& a, const GeLine3d& b, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeLine3d& a, const GeRay3d& b, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeLine3d& a, const GeLineSeg3d& b, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeRay3d& a, const GeRay3d& b, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeRay3d& a, const GeLineSeg3d& b, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeLineSeg3d& a, const GeLineSeg3d& b, const GeTol& tol = GeTol::defaultTol());

    // -----------------------------------------------------------------------
    // 线性对象 × 平面、平面 × 平面
    // -----------------------------------------------------------------------
    static GeIntersectResult intersect(const GeLine3d& line, const GePlane& plane, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeRay3d& ray, const GePlane& plane, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeLineSeg3d& seg, const GePlane& plane, const GeTol& tol = GeTol::defaultTol());
    static std::optional<GeLine3d> intersect(const GePlane& a, const GePlane& b, const GeTol& tol = GeTol::defaultTol());

    // -----------------------------------------------------------------------
    // 线性对象 × 圆 / 圆弧（含精确相切与非共面穿透）
    // -----------------------------------------------------------------------
    static GeIntersectResult intersect(const GeLine3d& line, const GeCircle3d& circle, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeRay3d& ray, const GeCircle3d& circle, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeLineSeg3d& seg, const GeCircle3d& circle, const GeTol& tol = GeTol::defaultTol());

    static GeIntersectResult intersect(const GeLine3d& line, const GeCircArc3d& arc, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeRay3d& ray, const GeCircArc3d& arc, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeLineSeg3d& seg, const GeCircArc3d& arc, const GeTol& tol = GeTol::defaultTol());

    // -----------------------------------------------------------------------
    // 圆 / 圆弧 × 圆 / 圆弧（含精确内外切、重合与非共面 3D）
    // -----------------------------------------------------------------------
    static GeIntersectResult intersect(const GeCircle3d& a, const GeCircle3d& b, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeCircle3d& a, const GeCircArc3d& b, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeCircArc3d& a, const GeCircArc3d& b, const GeTol& tol = GeTol::defaultTol());

    // -----------------------------------------------------------------------
    // 线性对象 × 椭圆
    // -----------------------------------------------------------------------
    static GeIntersectResult intersect(const GeLine3d& line, const GeEllipse3d& ellipse, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeRay3d& ray, const GeEllipse3d& ellipse, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeLineSeg3d& seg, const GeEllipse3d& ellipse, const GeTol& tol = GeTol::defaultTol());

    // -----------------------------------------------------------------------
    // 圆 / 圆弧 / 椭圆 × 椭圆
    // -----------------------------------------------------------------------
    static GeIntersectResult intersect(const GeCircle3d& circle, const GeEllipse3d& ellipse, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeCircArc3d& arc, const GeEllipse3d& ellipse, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GeEllipse3d& a, const GeEllipse3d& b, const GeTol& tol = GeTol::defaultTol());

    // -----------------------------------------------------------------------
    // 多段线 × 其它曲线
    // -----------------------------------------------------------------------
    static GeIntersectResult intersect(const GePolyline2d& poly, const GeLine3d& line, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GePolyline2d& poly, const GeRay3d& ray, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GePolyline2d& poly, const GeLineSeg3d& seg, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GePolyline2d& poly, const GeCircle3d& circle, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GePolyline2d& poly, const GeCircArc3d& arc, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GePolyline2d& poly, const GeEllipse3d& ellipse, const GeTol& tol = GeTol::defaultTol());
    static GeIntersectResult intersect(const GePolyline2d& a, const GePolyline2d& b, const GeTol& tol = GeTol::defaultTol());
};

#endif // GEINTERSECT_H
