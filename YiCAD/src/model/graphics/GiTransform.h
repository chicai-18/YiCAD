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

/// @file GiTransform.h
/// @brief GI 的仿射变换（内部存储 4×4 GeMatrix3d，支持 2×3 XY 投影子矩阵上传 GPU）

#ifndef GITRANSFORM_H
#define GITRANSFORM_H

#include "GeMatrix3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

/// @brief GI 仿射变换，内部存储完整 3D 4×4 行主序矩阵 GeMatrix3d
/// @details 在 2D 渲染阶段通过 a()/b()/c()/d()/tx()/ty() 读取 XY 平面 2×3 子矩阵上传 GPU：
///          x' = a·x + c·y + tx，y' = b·x + d·y + ty
class GiTransform
{
public:
    /// @brief 恒等变换
    constexpr GiTransform() noexcept = default;

    /// @brief 由 2×3 仿射系数构造（XY 平面变换，Z 轴保持不变）
    GiTransform(double a, double b, double c, double d, double tx, double ty) noexcept;

    /// @brief 由 4×4 矩阵直接构造
    explicit constexpr GiTransform(const GeMatrix3d& m) noexcept
        : m_matrix(m)
    {
    }

    /// @brief 平移
    static GiTransform translation(const GeVector3d& offset) noexcept;

    /// @brief 绕 center 沿 Z 轴逆时针旋转 angle 弧度
    static GiTransform rotation(double angle, const GePoint3d& center = GePoint3d::kOrigin) noexcept;

    /// @brief 以 center 为中心按 factor 缩放（factor.z == 0 时自动按 1.0 处理以保持非奇异）
    static GiTransform scaling(const GeVector3d& factor, const GePoint3d& center = GePoint3d::kOrigin) noexcept;

    /// @brief 以过 axisPoint1、axisPoint2 的直线为轴镜像；两点重合时为恒等变换
    static GiTransform mirroring(const GePoint3d& axisPoint1, const GePoint3d& axisPoint2) noexcept;

    /// @brief 读取 XY 投影子矩阵分量
    constexpr double a() const noexcept { return m_matrix.entry[0][0]; }
    constexpr double b() const noexcept { return m_matrix.entry[1][0]; }
    constexpr double c() const noexcept { return m_matrix.entry[0][1]; }
    constexpr double d() const noexcept { return m_matrix.entry[1][1]; }
    constexpr double tx() const noexcept { return m_matrix.entry[0][3]; }
    constexpr double ty() const noexcept { return m_matrix.entry[1][3]; }

    /// @brief 只读访问底层 4×4 矩阵
    constexpr const GeMatrix3d& matrix() const noexcept { return m_matrix; }

    /// @brief 变换一个 3D 点
    GePoint3d apply(const GePoint3d& point) const noexcept;

    /// @brief 变换一个 3D 向量（不含平移）
    GeVector3d applyVector(const GeVector3d& vector) const noexcept;

    /// @brief 合成：先做 rhs，再做本变换
    GiTransform operator*(const GiTransform& rhs) const noexcept;

    /// @brief 逆变换；奇异时返回恒等变换
    GiTransform inverse() const noexcept;

    /// @brief XY 线性部分的行列式；小于 0 表示平面内含镜像
    double determinant() const noexcept;

    /// @brief 是否为恒等变换
    bool isIdentity(double tolerance = 1.0e-12) const noexcept;

    /// @brief 是否为 XY 平面相似变换（旋转、等比缩放、镜像与平移的组合），即圆仍变成圆
    /// @param scale 非空时输出缩放比例（正数）
    bool isSimilarity(double* scale = nullptr, double tolerance = 1.0e-9) const noexcept;

    /// @brief 转换为 3D 仿射矩阵
    constexpr const GeMatrix3d& toGeMatrix3d() const noexcept { return m_matrix; }

    /// @brief 从 3D 仿射矩阵构造
    static constexpr GiTransform fromGeMatrix3d(const GeMatrix3d& m) noexcept { return GiTransform(m); }

    constexpr bool operator==(const GiTransform& other) const noexcept = default;

private:
    GeMatrix3d m_matrix = GeMatrix3d::identity(); ///< 4×4 行主序仿射矩阵
};

#endif // GITRANSFORM_H
