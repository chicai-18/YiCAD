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

/// @file GeVector3d.h
/// @brief 3D 纯数学向量类型（无虚表、可平凡拷贝、无 valid 标志）

#ifndef GEVECTOR3D_H
#define GEVECTOR3D_H

#include <cmath>
#include <optional>
#include <type_traits>

#include "GeTol.h"

class GeMatrix3d;

/// @brief 3D 纯数学向量值类型
class GeVector3d
{
public:
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    static const GeVector3d kZero;
    static const GeVector3d kXAxis;
    static const GeVector3d kYAxis;
    static const GeVector3d kZAxis;

    /// @brief 零向量 constexpr 工厂
    static constexpr GeVector3d zero() noexcept { return GeVector3d(0.0, 0.0, 0.0); }
    /// @brief +X 单位轴 constexpr 工厂
    static constexpr GeVector3d xAxis() noexcept { return GeVector3d(1.0, 0.0, 0.0); }
    /// @brief +Y 单位轴 constexpr 工厂
    static constexpr GeVector3d yAxis() noexcept { return GeVector3d(0.0, 1.0, 0.0); }
    /// @brief +Z 单位轴 constexpr 工厂
    static constexpr GeVector3d zAxis() noexcept { return GeVector3d(0.0, 0.0, 1.0); }

    /// @brief 默认构造为零向量
    constexpr GeVector3d() noexcept = default;

    /// @brief 由分量构造向量
    constexpr GeVector3d(double vx, double vy, double vz = 0.0) noexcept
        : x(vx)
        , y(vy)
        , z(vz)
    {
    }

    /// @brief 由 XY 平面极坐标构造向量
    /// @param len 长度
    /// @param angleRad 弧度角
    static GeVector3d polar(double len, double angleRad) noexcept;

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

    constexpr GeVector3d operator+() const noexcept { return *this; }
    constexpr GeVector3d operator-() const noexcept { return GeVector3d(-x, -y, -z); }

    constexpr GeVector3d operator+(const GeVector3d& rhs) const noexcept
    {
        return GeVector3d(x + rhs.x, y + rhs.y, z + rhs.z);
    }

    constexpr GeVector3d operator-(const GeVector3d& rhs) const noexcept
    {
        return GeVector3d(x - rhs.x, y - rhs.y, z - rhs.z);
    }

    constexpr GeVector3d operator*(double s) const noexcept
    {
        return GeVector3d(x * s, y * s, z * s);
    }

    constexpr GeVector3d operator/(double s) const noexcept
    {
        return GeVector3d(x / s, y / s, z / s);
    }

    constexpr GeVector3d& operator+=(const GeVector3d& rhs) noexcept
    {
        x += rhs.x;
        y += rhs.y;
        z += rhs.z;
        return *this;
    }

    constexpr GeVector3d& operator-=(const GeVector3d& rhs) noexcept
    {
        x -= rhs.x;
        y -= rhs.y;
        z -= rhs.z;
        return *this;
    }

    constexpr GeVector3d& operator*=(double s) noexcept
    {
        x *= s;
        y *= s;
        z *= s;
        return *this;
    }

    constexpr GeVector3d& operator/=(double s) noexcept
    {
        x /= s;
        y /= s;
        z /= s;
        return *this;
    }

    constexpr bool operator==(const GeVector3d&) const noexcept = default;

    /// @brief 容差相等比较
    bool isEqualTo(const GeVector3d& other, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 3D 长度平方
    constexpr double lengthSq() const noexcept { return x * x + y * y + z * z; }

    /// @brief 3D 长度
    double length() const noexcept { return std::sqrt(lengthSq()); }

    /// @brief XY 平面投影长度平方
    constexpr double length2dSq() const noexcept { return x * x + y * y; }

    /// @brief XY 平面投影长度
    double length2d() const noexcept { return std::sqrt(length2dSq()); }

    /// @brief 是否为零向量
    bool isZeroLength(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 是否为单位向量
    bool isUnitLength(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 原地单位化；零向量返回 false 且保持不变
    bool normalize(const GeTol& tol = GeTol::defaultTol()) noexcept;

    /// @brief 返回单位向量；零向量返回 kZero
    GeVector3d normalized(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 尝试返回单位向量；零向量返回 std::nullopt
    std::optional<GeVector3d> tryNormalized(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 3D 点积
    constexpr double dot(const GeVector3d& rhs) const noexcept
    {
        return x * rhs.x + y * rhs.y + z * rhs.z;
    }

    /// @brief 3D 叉积
    constexpr GeVector3d cross(const GeVector3d& rhs) const noexcept
    {
        return GeVector3d(y * rhs.z - z * rhs.y,
                          z * rhs.x - x * rhs.z,
                          x * rhs.y - y * rhs.x);
    }

    /// @brief XY 平面 2D 点积标量
    constexpr double dot2d(const GeVector3d& rhs) const noexcept
    {
        return x * rhs.x + y * rhs.y;
    }

    /// @brief XY 平面 2D 叉积标量
    constexpr double cross2d(const GeVector3d& rhs) const noexcept
    {
        return x * rhs.y - y * rhs.x;
    }

    /// @brief XY 平面方位角 [0, 2π)
    double angle2d() const noexcept;

    /// @brief 与另一向量的无符号夹角 [0, π]
    double angleTo(const GeVector3d& rhs) const noexcept;

    /// @brief 以参考法向确定正方向，返回到 rhs 的有符号夹角 (-π, π]
    double signedAngleTo(const GeVector3d& rhs, const GeVector3d& refNormal) const noexcept;

    /// @brief 以参考法向确定逆时针方向，返回到 rhs 的夹角 [0, 2π)
    double ccwAngleTo(const GeVector3d& rhs, const GeVector3d& refNormal) const noexcept;

    /// @brief 判断两向量是否平行（同向或反向）
    bool isParallelTo(const GeVector3d& rhs, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 判断两向量是否同向平行
    bool isCodirectionalTo(const GeVector3d& rhs, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 判断两向量是否正交
    bool isPerpendicularTo(const GeVector3d& rhs, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 返回与本向量正交的任意非零单位向量
    GeVector3d perpVector() const noexcept;

    /// @brief 返回 XY 平面逆时针旋转 90° 的向量 (-y, x, z)
    constexpr GeVector3d perpVector2d() const noexcept { return GeVector3d(-y, x, z); }

    /// @brief 绕指定轴（Rodrigues 公式）旋转 angleRad 弧度
    GeVector3d rotateBy(double angleRad, const GeVector3d& axis = kZAxis) const noexcept;

    /// @brief 投影到向量 onto 上（onto 为零时返回 kZero）
    GeVector3d projectOnto(const GeVector3d& onto) const noexcept;

    /// @brief 使用 4x4 矩阵的线性部分原地变换向量（不含平移）
    GeVector3d& transformBy(const GeMatrix3d& xform) noexcept;

    /// @brief AutoCAD 任意轴算法（阈值 1/64），由法向生成右手单位正交基
    /// @param normal 输入法向量（若为零向量则回退到 +Z）
    /// @param outXAxis 输出局部 X 轴（单位向量）
    /// @param outYAxis 输出局部 Y 轴（单位向量）
    /// @param outZAxis 输出局部 Z 轴（单位法向量）
    static void arbitraryAxisBasis(const GeVector3d& normal,
                                   GeVector3d& outXAxis,
                                   GeVector3d& outYAxis,
                                   GeVector3d& outZAxis) noexcept;
};

constexpr GeVector3d operator*(double s, const GeVector3d& v) noexcept
{
    return v * s;
}

inline const GeVector3d GeVector3d::kZero{0.0, 0.0, 0.0};
inline const GeVector3d GeVector3d::kXAxis{1.0, 0.0, 0.0};
inline const GeVector3d GeVector3d::kYAxis{0.0, 1.0, 0.0};
inline const GeVector3d GeVector3d::kZAxis{0.0, 0.0, 1.0};

static_assert(!std::is_polymorphic_v<GeVector3d>);
static_assert(std::is_trivially_copyable_v<GeVector3d>);
static_assert(sizeof(GeVector3d) == 3 * sizeof(double));

#endif // GEVECTOR3D_H
