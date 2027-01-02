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

/// @file GeMatrix3d.h
/// @brief 4×4 行主序仿射/投影矩阵（列向量乘法语义，平移在第 4 列）

#ifndef GEMATRIX3D_H
#define GEMATRIX3D_H

#include <optional>
#include <type_traits>

#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class GePlane;

/// @brief 3D 仿射变换分解结果：M = T * R * Shear * diag(scale_x, scale_y, scale_z)
struct GeAffineDecomp
{
    GeVector3d translation = GeVector3d::zero();  ///< 平移分量
    GeVector3d scale = GeVector3d(1.0, 1.0, 1.0); ///< 缩放分量（若含反射，x 分量为负）
    double shearXY = 0.0;                         ///< XY 错切系数
    double shearXZ = 0.0;                         ///< XZ 错切系数
    double shearYZ = 0.0;                         ///< YZ 错切系数
    bool hasReflection = false;                   ///< 是否含镜像反射（线性行列式 < 0）
    bool hasShear = false;                        ///< 是否含非零错切

    /// @brief 3×3 纯旋转矩阵（保证正交且 det = +1）
    double rotation[3][3] = {
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0},
    };

    /// @brief 将分解结果精确重构为 4×4 矩阵
    GeMatrix3d toMatrix() const noexcept;
};

/// @brief 4×4 行主序矩阵，采用列向量右乘语义 p' = M * p
class GeMatrix3d
{
public:
    double entry[4][4] = {
        {1.0, 0.0, 0.0, 0.0},
        {0.0, 1.0, 0.0, 0.0},
        {0.0, 0.0, 1.0, 0.0},
        {0.0, 0.0, 0.0, 1.0},
    };

    /// @brief 默认构造为单位矩阵
    constexpr GeMatrix3d() noexcept = default;

    /// @brief 返回单位矩阵
    static constexpr GeMatrix3d identity() noexcept { return GeMatrix3d{}; }

    /// @brief 构造平移矩阵
    static GeMatrix3d translation(const GeVector3d& delta) noexcept;

    /// @brief 构造绕过 center 且方向为 axis 的直线旋转 angleRad 弧度的矩阵
    static GeMatrix3d rotation(double angleRad,
                               const GeVector3d& axis,
                               const GePoint3d& center = GePoint3d::kOrigin) noexcept;

    /// @brief 构造绕过 center 且平行于 Z 轴的直线旋转 angleRad 弧度的矩阵
    static GeMatrix3d rotationZ(double angleRad,
                                const GePoint3d& center = GePoint3d::kOrigin) noexcept;

    /// @brief 构造等比缩放矩阵
    static GeMatrix3d scaling(double factor,
                              const GePoint3d& center = GePoint3d::kOrigin) noexcept;

    /// @brief 构造各向异性缩放矩阵
    static GeMatrix3d scaling(double sx,
                              double sy,
                              double sz,
                              const GePoint3d& center = GePoint3d::kOrigin) noexcept;

    /// @brief 由缩放向量构造缩放矩阵
    static GeMatrix3d scaling(const GeVector3d& factors,
                              const GePoint3d& center = GePoint3d::kOrigin) noexcept;

    /// @brief 构造关于平面的镜像矩阵
    static GeMatrix3d mirroring(const GePlane& plane) noexcept;

    /// @brief 构造关于平面内直线 p1-p2 的镜像矩阵（两点重合时返回单位矩阵）
    static GeMatrix3d mirroring(const GePoint3d& p1,
                                const GePoint3d& p2,
                                const GeVector3d& planeNormal = GeVector3d::kZAxis) noexcept;

    /// @brief 构造关于点的中心对称矩阵
    static GeMatrix3d mirroring(const GePoint3d& point) noexcept;

    /// @brief 构造将局部坐标系 (origin, xAxis, yAxis, zAxis) 映射到世界坐标系的矩阵
    static GeMatrix3d setCoordSystem(const GePoint3d& origin,
                                     const GeVector3d& xAxis,
                                     const GeVector3d& yAxis,
                                     const GeVector3d& zAxis) noexcept;

    /// @brief 构造从源坐标系对齐到目标坐标系的矩阵
    static GeMatrix3d alignCoordSys(const GePoint3d& fromOrigin,
                                    const GeVector3d& fromXAxis,
                                    const GeVector3d& fromYAxis,
                                    const GeVector3d& fromZAxis,
                                    const GePoint3d& toOrigin,
                                    const GeVector3d& toXAxis,
                                    const GeVector3d& toYAxis,
                                    const GeVector3d& toZAxis) noexcept;

    /// @brief OCS 到 WCS 纯旋转矩阵（基于 AutoCAD 任意轴算法）
    static GeMatrix3d planeToWorld(const GeVector3d& normal) noexcept;

    /// @brief WCS 到 OCS 纯旋转矩阵（基于 AutoCAD 任意轴算法）
    static GeMatrix3d worldToPlane(const GeVector3d& normal) noexcept;

    /// @brief 平面局部坐标到 WCS 矩阵（含原点偏移）
    static GeMatrix3d planeToWorld(const GePlane& plane) noexcept;

    /// @brief WCS 到平面局部坐标矩阵（含原点偏移）
    static GeMatrix3d worldToPlane(const GePlane& plane) noexcept;

    /// @brief 矩阵乘法：先应用 rhs，再应用 *this
    GeMatrix3d operator*(const GeMatrix3d& rhs) const noexcept;

    /// @brief 原地左乘/右乘：*this = (*this) * rhs
    GeMatrix3d& operator*=(const GeMatrix3d& rhs) noexcept;

    /// @brief 变换 3D 点（支持齐次 w 归一化）
    GePoint3d transformPoint(const GePoint3d& pt) const noexcept;

    /// @brief 变换 3D 向量（不含平移）
    GeVector3d transformVector(const GeVector3d& v) const noexcept;

    /// @brief 使用线性部分的伴随/逆转置变换法向量并单位化
    GeVector3d transformNormal(const GeVector3d& n) const noexcept;

    /// @brief 运算符形式变换点
    GePoint3d operator*(const GePoint3d& pt) const noexcept { return transformPoint(pt); }

    /// @brief 运算符形式变换向量
    GeVector3d operator*(const GeVector3d& v) const noexcept { return transformVector(v); }

    /// @brief 4×4 行列式
    double determinant() const noexcept;

    /// @brief 左上 3×3 线性部分行列式
    double linearDeterminant() const noexcept;

    /// @brief 是否奇异
    bool isSingular(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 尝试求 4×4 逆矩阵（列主元高斯-若尔当消元）；奇异返回 std::nullopt
    std::optional<GeMatrix3d> tryInverse(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 求逆矩阵；奇异时回退返回单位矩阵
    GeMatrix3d inverse(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 返回转置矩阵
    GeMatrix3d transpose() const noexcept;

    /// @brief 返回平移分量
    constexpr GeVector3d translationPart() const noexcept
    {
        return GeVector3d(entry[0][3], entry[1][3], entry[2][3]);
    }

    /// @brief 提取原点与三轴列向量
    void getCoordSystem(GePoint3d& outOrigin,
                        GeVector3d& outXAxis,
                        GeVector3d& outYAxis,
                        GeVector3d& outZAxis) const noexcept;

    /// @brief 是否为单位矩阵
    bool isIdentity(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 是否为仿射矩阵（最后一行等于 [0, 0, 0, 1]）
    bool isAffine(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 是否含镜像反射（线性部分行列式 < 0）
    bool hasMirroring(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 容差相等比较
    bool isEqualTo(const GeMatrix3d& other, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    constexpr bool operator==(const GeMatrix3d&) const noexcept = default;

    /// @brief 是否为正交缩放变换（三列两两正交且非零，允许各轴不同缩放与反射）
    bool isScaledOrtho(const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 是否为 3D 相似变换（旋转、等比缩放、镜像、平移的组合）
    bool isUniScaledOrtho(double* outScale = nullptr, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 同 isUniScaledOrtho，判断是否为 3D 相似变换
    bool isSimilarity(double* outScale = nullptr, const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 判断线性部分在法向为 planeNormal 的平面内是否为等比正交变换
    /// @details 供平面圆/圆弧在 (s, s, sz) 等仅沿法向非等比缩放的场景下保持圆性
    bool isPlanarSimilarity(const GeVector3d& planeNormal,
                            double* outScale = nullptr,
                            const GeTol& tol = GeTol::defaultTol()) const noexcept;

    /// @brief 对非奇异仿射矩阵进行 QR/Gram-Schmidt 分解
    std::optional<GeAffineDecomp> decomposeAffine(const GeTol& tol = GeTol::defaultTol()) const noexcept;
};

static_assert(!std::is_polymorphic_v<GeMatrix3d>);
static_assert(std::is_trivially_copyable_v<GeMatrix3d>);
static_assert(sizeof(GeMatrix3d) == 16 * sizeof(double));

#endif // GEMATRIX3D_H
