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

/// @file GePoint3d.h
/// @brief 3D 纯数学点类型（无虚表、可平凡拷贝、严格区分点与向量运算）

#ifndef GEPOINT3D_H
#define GEPOINT3D_H

#include <cmath>
#include <type_traits>

#include "GeTol.h"
#include "GeVector3d.h"

class GeMatrix3d;
class GePlane;

/// @brief 3D 纯数学点值类型
class GePoint3d
{
public:
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    static const GePoint3d kOrigin;

    /// @brief 原点 constexpr 工厂
    static constexpr GePoint3d origin() noexcept { return GePoint3d(0.0, 0.0, 0.0); }

    /// @brief 默认构造为原点
    constexpr GePoint3d() noexcept = default;

    /// @brief 由坐标分量构造点
    constexpr GePoint3d(double px, double py, double pz = 0.0) noexcept
        : x(px)
        , y(py)
        , z(pz)
    {
    }

    /// @brief 显式由位置向量构造点
    static constexpr GePoint3d fromVector(const GeVector3d& v) noexcept
    {
        return GePoint3d(v.x, v.y, v.z);
    }

    /// @brief 显式转换为位置向量
    constexpr GeVector3d asVector() const noexcept
    {
        return GeVector3d(x, y, z);
    }

    /// @brief 分量下标访问（0=x, 1=y, 2=z）
    constexpr double operator[](int i) const noexcept
    {
        return i == 0 ? x : (i == 1 ? y : z);
    }

    /// @brief 分量下标可写访问（0=x, 1=y, 2=z）
    constexpr double& operator[](int i) noexcept
    {
        return i == 0 ? x : (i == 1 ? y : z);
    }

    /// @brief 点 + 向量 = 点
    constexpr GePoint3d operator+(const GeVector3d& v) const noexcept
    {
        return GePoint3d(x + v.x, y + v.y, z + v.z);
    }

    /// @brief 点 - 向量 = 点
    constexpr GePoint3d operator-(const GeVector3d& v) const noexcept
    {
        return GePoint3d(x - v.x, y - v.y, z - v.z);
    }

    /// @brief 点 - 点 = 向量
    constexpr GeVector3d operator-(const GePoint3d& rhs) const noexcept
    {
        return GeVector3d(x - rhs.x, y - rhs.y, z - rhs.z);
    }

    constexpr GePoint3d& operator+=(const GeVector3d& v) noexcept
    {
        x += v.x;
        y += v.y;
        z += v.z;
        return *this;
    }

    constexpr GePoint3d& operator-=(const GeVector3d& v) noexcept
    {
        x -= v.x;
        y -= v.y;
        z -= v.z;
        return *this;
    }

    constexpr bool operator==(const GePoint3d&) const noexcept = default;

    /// @brief 容差相等比较
    bool isEqualTo(const GePoint3d& other, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 3D 距离平方
    constexpr double distanceSqTo(const GePoint3d& other) const noexcept
    {
        const double dx = x - other.x;
        const double dy = y - other.y;
        const double dz = z - other.z;
        return dx * dx + dy * dy + dz * dz;
    }

    /// @brief 3D 欧氏距离
    double distanceTo(const GePoint3d& other) const noexcept
    {
        return std::sqrt(distanceSqTo(other));
    }

    /// @brief XY 平面 2D 距离平方
    constexpr double distance2dSqTo(const GePoint3d& other) const noexcept
    {
        const double dx = x - other.x;
        const double dy = y - other.y;
        return dx * dx + dy * dy;
    }

    /// @brief XY 平面 2D 距离
    double distance2dTo(const GePoint3d& other) const noexcept
    {
        const double dx = x - other.x;
        const double dy = y - other.y;
        return std::sqrt(dx * dx + dy * dy);
    }

    /// @brief 线性插值：(1-t)*this + t*other
    constexpr GePoint3d lerp(const GePoint3d& other, double t) const noexcept
    {
        return GePoint3d(x + (other.x - x) * t,
                         y + (other.y - y) * t,
                         z + (other.z - z) * t);
    }

    /// @brief 与另一点的中点
    constexpr GePoint3d midPoint(const GePoint3d& other) const noexcept
    {
        return GePoint3d(0.5 * (x + other.x),
                         0.5 * (y + other.y),
                         0.5 * (z + other.z));
    }

    /// @brief 使用 4x4 矩阵原地变换点
    GePoint3d& transformBy(const GeMatrix3d& xform) noexcept;

    /// @brief 绕过 center 且方向为 axis 的直线原地旋转 angleRad 弧度
    GePoint3d& rotateBy(double angleRad, const GeVector3d& axis = GeVector3d::kZAxis, const GePoint3d& center = kOrigin) noexcept;

    /// @brief 以 center 为中心按 factor 等比原地缩放
    GePoint3d& scaleBy(double factor, const GePoint3d& center = kOrigin) noexcept;

    /// @brief 关于平面原地镜像
    GePoint3d& mirror(const GePlane& plane) noexcept;

    /// @brief 关于 XY 平面内直线 p1-p2 原地镜像
    GePoint3d& mirror2d(const GePoint3d& p1, const GePoint3d& p2) noexcept;

    /// @brief 正交投影到平面并返回投影点
    GePoint3d projectOnto(const GePlane& plane) const noexcept;
};

/// @brief 向量 + 点 = 点
constexpr GePoint3d operator+(const GeVector3d& v, const GePoint3d& p) noexcept
{
    return GePoint3d(p.x + v.x, p.y + v.y, p.z + v.z);
}

inline const GePoint3d GePoint3d::kOrigin{0.0, 0.0, 0.0};

static_assert(!std::is_polymorphic_v<GePoint3d>);
static_assert(std::is_trivially_copyable_v<GePoint3d>);
static_assert(sizeof(GePoint3d) == 3 * sizeof(double));

#endif // GEPOINT3D_H
