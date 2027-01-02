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

/// @file GePolyline2d.h
/// @brief 带凸度与 OCS 法向/高程的轻量化多段线值类型 GePolyline2d

#ifndef GEPOLYLINE2D_H
#define GEPOLYLINE2D_H

#include <cstddef>
#include <optional>
#include <type_traits>
#include <vector>

#include "GeBox3d.h"
#include "GeCircArc3d.h"
#include "GeLinear3d.h"
#include "GePlane.h"
#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class GeMatrix3d;

/// @brief 多段线顶点（OCS 2D 坐标 + 起始段凸度）
struct GePolylineVertex
{
    double x = 0.0;
    double y = 0.0;
    double bulge = 0.0; ///< tan(扫角 / 4)，0 为直线段，正值逆时针，负值顺时针

    constexpr bool operator==(const GePolylineVertex&) const noexcept = default;
};

static_assert(!std::is_polymorphic_v<GePolylineVertex>);
static_assert(std::is_trivially_copyable_v<GePolylineVertex>);

/// @brief 带凸度与 OCS 法向/高程的轻量化多段线值类型
class GePolyline2d
{
public:
    /// @brief 多段线子段类型
    enum class SegmentKind
    {
        Line,
        Arc,
    };

    /// @brief 默认构造（空多段线，法向 +Z，高程 0）
    GePolyline2d() = default;

    /// @brief 由顶点列表、闭合标志、OCS 法向与高程构造
    GePolyline2d(std::vector<GePolylineVertex> vertices,
                 bool closed = false,
                 const GeVector3d& normal = GeVector3d::kZAxis,
                 double elevation = 0.0);

    /// @brief 顶点数量
    std::size_t vertexCount() const noexcept { return m_vertices.size(); }

    /// @brief 子段数量
    std::size_t segmentCount() const noexcept;

    /// @brief 是否有效（至少 2 个顶点）
    bool isValid() const noexcept { return segmentCount() > 0; }

    /// @brief 是否闭合
    bool isClosed() const noexcept { return m_closed; }

    /// @brief 设置闭合状态
    void setClosed(bool closed) noexcept { m_closed = closed; }

    /// @brief OCS 法向量
    const GeVector3d& normal() const noexcept { return m_normal; }

    /// @brief 设置 OCS 法向量（自动单位化）
    void setNormal(const GeVector3d& normal) noexcept;

    /// @brief OCS 高程
    double elevation() const noexcept { return m_elevation; }

    /// @brief 设置 OCS 高程
    void setElevation(double elevation) noexcept { m_elevation = elevation; }

    /// @brief 返回多段线所在 WCS 平面
    GePlane plane() const noexcept;

    /// @brief 追加一个顶点
    void addVertex(double x, double y, double bulge = 0.0);

    /// @brief 追加一个顶点结构体
    void addVertex(const GePolylineVertex& v);

    /// @brief 访问顶点列表
    const std::vector<GePolylineVertex>& vertices() const noexcept { return m_vertices; }

    /// @brief 访问指定索引的顶点
    const GePolylineVertex& vertexAt(std::size_t i) const { return m_vertices.at(i); }

    /// @brief 返回指定顶点在 WCS 中的 3D 坐标
    GePoint3d vertexPoint3d(std::size_t i) const;

    /// @brief 返回指定子段类型
    SegmentKind segmentKindAt(std::size_t segIndex, const GeTol& tol = GeTol::defaultTol()) const;

    /// @brief 返回指定子段的 WCS 线段表示（当子段为直线时）
    GeLineSeg3d lineSegmentAt(std::size_t segIndex) const;

    /// @brief 返回指定子段的 WCS 圆弧表示（当子段为有效圆弧时，否则返回 std::nullopt）
    std::optional<GeCircArc3d> arcSegmentAt(std::size_t segIndex, const GeTol& tol = GeTol::defaultTol()) const;

    /// @brief 起始参数（恒为 0）
    double startParam() const noexcept { return 0.0; }

    /// @brief 终止参数（等于子段数）
    double endParam() const noexcept { return static_cast<double>(segmentCount()); }

    /// @brief 参数 t ∈ [0, segmentCount] 处的 WCS 点
    GePoint3d pointAtParam(double t) const;

    /// @brief 参数 t 处的一阶导数（按子段归一化参数 u ∈ [0, 1]）
    GeVector3d firstDeriv(double t) const;

    /// @brief 若 WCS 点位于多段线上则返回其参数，否则返回 std::nullopt
    std::optional<double> paramAtPoint(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const;

    GePoint3d startPoint() const;
    GePoint3d endPoint() const;

    /// @brief 总长度
    double length() const;

    /// @brief 有向面积（含圆弧弓形，逆时针为正）
    double signedArea() const;

    /// @brief 绝对面积
    double area() const { return std::fabs(signedArea()); }

    /// @brief 多段线上距离 pt 最近的 WCS 点
    GePoint3d closestPointTo(const GePoint3d& pt, double* outParam = nullptr) const;

    /// @brief 点到多段线的 3D 距离
    double distanceTo(const GePoint3d& pt) const;

    /// @brief 判断点是否位于多段线上
    bool isOn(const GePoint3d& pt, const GeTol& tol = GeTol::defaultTol()) const;

    /// @brief 轴对齐 3D 包围盒
    GeBox3d boundingBox() const;

    /// @brief 使用 4x4 矩阵变换多段线；仅支持平面内相似变换，否则返回 std::nullopt
    /// @details 镜像时依据法向手性自动翻转凸度符号
    std::optional<GePolyline2d> transformBy(const GeMatrix3d& xform,
                                            const GeTol& tol = GeTol::defaultTol()) const;

    bool operator==(const GePolyline2d&) const noexcept = default;

private:
    std::vector<GePolylineVertex> m_vertices;
    bool                          m_closed = false;
    GeVector3d                    m_normal = GeVector3d::zAxis();
    double                        m_elevation = 0.0;
};

static_assert(!std::is_polymorphic_v<GePolyline2d>);

#endif // GEPOLYLINE2D_H
