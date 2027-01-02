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

/// @file GeTol.h
/// @brief 3D 几何内核的统一容差、角度常量与周期角度工具函数

#ifndef GETOL_H
#define GETOL_H

#include <cmath>
#include <numbers>
#include <type_traits>

/// @brief 数学常量 π
inline constexpr double kGePi = std::numbers::pi;

/// @brief 数学常量 2π
inline constexpr double kGeTwoPi = 2.0 * std::numbers::pi;

/// @brief 数学常量 π/2
inline constexpr double kGeHalfPi = 0.5 * std::numbers::pi;

/// @brief 统一几何容差结构体（纯值类型）
struct GeTol
{
    double equalPoint = 1.0e-10;   ///< 点重合容差
    double equalVector = 1.0e-10;  ///< 向量重合/零长容差
    double equalAngle = 1.0e-8;    ///< 角度重合容差（弧度）

    /// @brief 返回默认容差实例
    static constexpr GeTol defaultTol() noexcept
    {
        return GeTol{};
    }

    /// @brief 返回点重合容差的平方
    constexpr double equalPointSq() const noexcept
    {
        return equalPoint * equalPoint;
    }

    /// @brief 返回向量容差的平方
    constexpr double equalVectorSq() const noexcept
    {
        return equalVector * equalVector;
    }

    constexpr bool operator==(const GeTol&) const noexcept = default;
};

static_assert(!std::is_polymorphic_v<GeTol>);
static_assert(std::is_trivially_copyable_v<GeTol>);

/// @brief 将弧度角归一化到 [0, 2π)
/// @param angle 原始弧度角
/// @return 归一化后的弧度角
inline double geNormalizeAngle(double angle) noexcept
{
    double r = std::fmod(angle, kGeTwoPi);
    if (r < 0.0)
    {
        r += kGeTwoPi;
    }
    if (r >= kGeTwoPi)
    {
        r -= kGeTwoPi;
    }
    return r;
}

/// @brief 将弧度角归一化到 (-π, π]
/// @param angle 原始弧度角
/// @return 归一化后的弧度角
inline double geNormalizeAngleSigned(double angle) noexcept
{
    double r = std::fmod(angle, kGeTwoPi);
    if (r <= -kGePi)
    {
        r += kGeTwoPi;
    }
    else if (r > kGePi)
    {
        r -= kGeTwoPi;
    }
    return r;
}

/// @brief 判断角度是否位于逆时针弧段 [startAngle, endAngle] 内（处理周期等价与容差）
/// @param angle 待测试角度（弧度）
/// @param startAngle 起始角度（弧度）
/// @param endAngle 终止角度（弧度，满足 endAngle >= startAngle）
/// @param tol 角度容差（弧度）
/// @return 落在弧段内返回 true
inline bool geIsAngleInRange(double angle, double startAngle, double endAngle, double tol = GeTol::defaultTol().equalAngle) noexcept
{
    const double sweep = endAngle - startAngle;
    if (sweep < -tol)
    {
        return false;
    }
    if (sweep >= kGeTwoPi - tol)
    {
        return true;
    }
    double delta = geNormalizeAngle(angle - startAngle);
    if (delta > kGeTwoPi - tol)
    {
        delta -= kGeTwoPi;
    }
    return delta >= -tol && delta <= sweep + tol;
}

#endif // GETOL_H
