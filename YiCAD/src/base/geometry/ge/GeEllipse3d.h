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

/// @file GeEllipse3d.h
/// @brief 3D 纯值椭圆/椭圆弧 GeEllipse3d

#ifndef GEELLIPSE3D_H
#define GEELLIPSE3D_H

#include <optional>
#include <type_traits>

#include "GeBox3d.h"
#include "GePlane.h"
#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class GeMatrix3d;

/// @brief 3D 纯值椭圆/椭圆弧（支持任意非奇异 3D 仿射变换）
class GeEllipse3d
{
public:
    GePoint3d  center = GePoint3d::origin();
    GeVector3d majorAxis = GeVector3d::xAxis(); ///< 单位长轴方向
    GeVector3d normal = GeVector3d::zAxis();    ///< 单位法向量（正交于 majorAxis）
    double     majorRadius = 0.0;
    double     minorRadius = 0.0;
    double     startParam = 0.0;
    double     endParam = kGeTwoPi;

    /// @brief 默认构造
    constexpr GeEllipse3d() noexcept = default;

    /// @brief 由中心、长轴单位方向、法向、长短半轴与参数范围构造
    GeEllipse3d(const GePoint3d& centerPt,
                const GeVector3d& majAxis,
                const GeVector3d& n,
                double majRadius,
                double minRadius,
                double startP = 0.0,
                double endP = kGeTwoPi) noexcept;

    /// @brief 由中心、带长度的长轴向量、法向与短长轴比构造（对齐 DXF/EllipseData 表示）
    static GeEllipse3d fromMajorVector(const GePoint3d& centerPt,
                                       const GeVector3d& majorVec,
                                       const GeVector3d& n,
                                       double ratio,
                                       double startP = 0.0,
                                       double endP = kGeTwoPi) noexcept;

    /// @brief 椭圆是否有效
    bool isValid(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 是否为闭合整椭圆
    bool isClosed(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 短轴单位方向（normal × majorAxis）
    GeVector3d minorAxis() const noexcept { return normal.cross(majorAxis); }

    /// @brief 长轴向量（长度为 majorRadius）
    GeVector3d majorVector() const noexcept { return majorAxis * majorRadius; }

    /// @brief 短轴向量（长度为 minorRadius）
    GeVector3d minorVector() const noexcept { return minorAxis() * minorRadius; }

    /// @brief 短长半轴比 minorRadius / majorRadius
    double radiusRatio() const noexcept;

    /// @brief 返回椭圆所在平面
    GePlane plane() const noexcept { return GePlane(center, normal); }

    /// @brief 扫过参数范围
    double sweepParam() const noexcept { return endParam - startParam; }

    GePoint3d startPoint() const noexcept { return pointAtParam(startParam); }
    GePoint3d endPoint() const noexcept { return pointAtParam(endParam); }
    GePoint3d midPoint() const noexcept { return pointAtParam(0.5 * (startParam + endParam)); }

    /// @brief 参数 t 处的点：center + a*cos(t)*majorAxis + b*sin(t)*minorAxis
    GePoint3d pointAtParam(double t) const noexcept;

    /// @brief 参数 t 处的一阶导数
    GeVector3d firstDeriv(double t) const noexcept;

    /// @brief 参数 t 处的二阶导数
    GeVector3d secondDeriv(double t) const noexcept;

    /// @brief 计算点投影到椭圆平面对应的椭圆参数（基于中心射线）
    double angleOfPoint(const GePoint3d& pt) const noexcept;

    /// @brief 若点位于椭圆（或弧段）上则返回参数，否则返回 std::nullopt
    std::optional<double> paramAtPoint(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 椭圆（弧）长度（16 点复合 Gauss-Legendre 高精度积分）
    double length() const noexcept;

    /// @brief 整椭圆面积 π * a * b
    double area() const noexcept { return kGePi * majorRadius * minorRadius; }

    /// @brief 椭圆（弧）上距离 pt 最近的点（多初值粗采样 + 阻尼 Newton 精化）
    GePoint3d closestPointTo(const GePoint3d& pt, bool bounded = true, double* outParam = nullptr) const noexcept;

    /// @brief 点到椭圆（弧）的距离
    double distanceTo(const GePoint3d& pt, bool bounded = true) const noexcept;

    /// @brief 判断点是否位于椭圆（弧）上
    bool isOn(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 精确 3D 闭式轴对齐包围盒
    GeBox3d boundingBox() const noexcept;

    /// @brief 使用任意非奇异 4x4 仿射矩阵变换椭圆（含非等比缩放、错切与镜像）
    /// @details 退化（共线或奇异）时返回 std::nullopt
    std::optional<GeEllipse3d> transformBy(const GeMatrix3d& xform,
                                           const GeTol& tol = GeTol::defaultTol()) const noexcept;

    constexpr bool operator==(const GeEllipse3d&) const noexcept = default;
};

static_assert(!std::is_polymorphic_v<GeEllipse3d>);
static_assert(std::is_trivially_copyable_v<GeEllipse3d>);

#endif // GEELLIPSE3D_H
