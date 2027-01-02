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

/// @file GeNurbsCurve3d.h
/// @brief 3D 纯值非均匀有理 B 样条曲线（NURBS）

#ifndef GENURBSCURVE3D_H
#define GENURBSCURVE3D_H

#include <optional>
#include <type_traits>
#include <vector>

#include "GeBox3d.h"
#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class GeMatrix3d;

/// @brief 3D NURBS 曲线纯值类型（支持有理权重与非有理 B 样条）
class GeNurbsCurve3d
{
public:
    /// @brief 默认构造（空曲线）
    GeNurbsCurve3d() = default;

    /// @brief 由次数、控制点、节点向量、可选权重与闭合标志构造
    GeNurbsCurve3d(int degree,
                   std::vector<GePoint3d> controlPoints,
                   std::vector<double> knots,
                   std::vector<double> weights = {},
                   bool closed = false);

    /// @brief 构造准均匀（Clamped Uniform）B 样条 / NURBS 曲线
    static GeNurbsCurve3d makeClampedUniform(int degree,
                                             const std::vector<GePoint3d>& controlPoints,
                                             const std::vector<double>& weights = {});

    int degree() const noexcept { return m_degree; }
    bool isClosed() const noexcept { return m_closed; }
    bool isRational() const noexcept { return !m_weights.empty(); }

    const std::vector<GePoint3d>& controlPoints() const noexcept { return m_controlPoints; }
    const std::vector<double>& knots() const noexcept { return m_knots; }
    const std::vector<double>& weights() const noexcept { return m_weights; }

    /// @brief 曲线定义是否合法
    bool isValid() const noexcept;

    /// @brief 返回有效参数定义域 [t0, t1]
    bool domain(double& outT0, double& outT1) const noexcept;

    double startParam() const noexcept;
    double endParam() const noexcept;

    /// @brief 参数 t 处的 3D 点（支持有理 NURBS）
    GePoint3d pointAtParam(double t) const;

    /// @brief 参数 t 处的一阶导数
    GeVector3d firstDeriv(double t) const;

    /// @brief 参数 t 处的 order 阶导数（支持任意正阶，有理曲线支持至 2 阶常用场景）
    GeVector3d derivative(double t, int order = 1) const;

    GePoint3d startPoint() const;
    GePoint3d endPoint() const;

    /// @brief 曲线弧长（按每个非退化节点区间分段 Gauss-Legendre 积分）
    double length() const;

    /// @brief 按 3D 弦高容差自适应离散为折线点序列，追加到 outPts
    void sample(std::vector<GePoint3d>& outPts, double chordTol) const;

    /// @brief 曲线上距离 pt 最近的点（逐段粗采样 + Newton 精化）
    GePoint3d closestPointTo(const GePoint3d& pt, double* outParam = nullptr) const;

    /// @brief 点到曲线的最短距离
    double distanceTo(const GePoint3d& pt) const;

    /// @brief 判断点是否位于曲线上
    bool isOn(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const;

    /// @brief 控制多边形包围盒（凸包上界）
    GeBox3d controlPolygonBox() const noexcept;

    /// @brief 曲线近似紧致包围盒
    GeBox3d boundingBox(double chordTol = 1.0e-3) const;

    /// @brief 变换控制点并返回新曲线（保持节点与权重不变）
    GeNurbsCurve3d transformBy(const GeMatrix3d& xform) const;

private:
    int findSpan(double t) const noexcept;
    void computeBasisFuns(int span, double t, std::vector<double>& N) const;
    void computeBasisDerivs(int span, double t, int order, std::vector<std::vector<double>>& ders) const;
    void sampleAdaptive(double t0, const GePoint3d& p0, double t1, const GePoint3d& p1,
                        double chordTol, int depth, std::vector<GePoint3d>& outPts) const;

    int                    m_degree = 0;
    std::vector<GePoint3d> m_controlPoints;
    std::vector<double>    m_knots;
    std::vector<double>    m_weights;
    bool                   m_closed = false;
};

static_assert(!std::is_polymorphic_v<GeNurbsCurve3d>);

#endif // GENURBSCURVE3D_H
