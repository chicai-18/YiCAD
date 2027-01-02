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

/// @file GeInterop.h
/// @brief Ge* 与旧版 DmVector/DmRect 之间的临时桥接函数（供 S12A/S12B 清理）

#ifndef GEINTEROP_H
#define GEINTEROP_H

#include <optional>
#include <vector>

#include "DmRect.h"
#include "DmVector.h"
#include "GeBox3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"
#include "GeVectorSolutions.h"

/// @brief 将 DmVector 显式转换为 GePoint3d（临时桥接，供 S12A/S12B 清理）
inline GePoint3d toGePoint3d(const DmVector& v) noexcept
{
    return GePoint3d(v.x, v.y, v.z);
}

/// @brief 将 DmVector 显式转换为 GeVector3d（临时桥接，供 S12A/S12B 清理）
inline GeVector3d toGeVector3d(const DmVector& v) noexcept
{
    return GeVector3d(v.x, v.y, v.z);
}

/// @brief 若 DmVector 有效则转换为 GePoint3d，否则返回 std::nullopt（临时桥接，供 S12A/S12B 清理）
inline std::optional<GePoint3d> tryToGePoint3d(const DmVector& v) noexcept
{
    if (!v.valid)
    {
        return std::nullopt;
    }
    return GePoint3d(v.x, v.y, v.z);
}

/// @brief 若 DmVector 有效则转换为 GeVector3d，否则返回 std::nullopt（临时桥接，供 S12A/S12B 清理）
inline std::optional<GeVector3d> tryToGeVector3d(const DmVector& v) noexcept
{
    if (!v.valid)
    {
        return std::nullopt;
    }
    return GeVector3d(v.x, v.y, v.z);
}

/// @brief 将 GePoint3d 显式转换为有效 DmVector（临时桥接，供 S12A/S12B 清理）
inline DmVector toDmVector(const GePoint3d& p) noexcept
{
    return DmVector(p.x, p.y, p.z);
}

/// @brief 将 GeVector3d 显式转换为有效 DmVector（临时桥接，供 S12A/S12B 清理）
inline DmVector toDmVector(const GeVector3d& v) noexcept
{
    return DmVector(v.x, v.y, v.z);
}

/// @brief 将可选 GePoint3d 转换为 DmVector（空值映射为 valid=false）（临时桥接，供 S12A/S12B 清理）
inline DmVector toDmVector(const std::optional<GePoint3d>& p) noexcept
{
    return p ? DmVector(p->x, p->y, p->z) : DmVector(false);
}

/// @brief 将可选 GeVector3d 转换为 DmVector（空值映射为 valid=false）（临时桥接，供 S12A/S12B 清理）
inline DmVector toDmVector(const std::optional<GeVector3d>& v) noexcept
{
    return v ? DmVector(v->x, v->y, v->z) : DmVector(false);
}

/// @brief 将 DmRect 显式转换为 GeBox3d（任意角点无效则返回空盒）（临时桥接，供 S12A/S12B 清理）
inline GeBox3d toGeBox3d(const DmRect& r) noexcept
{
    if (!r.minP().valid || !r.maxP().valid)
    {
        return GeBox3d{};
    }
    return GeBox3d(toGePoint3d(r.minP()), toGePoint3d(r.maxP()));
}

/// @brief 将 GeBox3d 显式转换为 DmRect（空盒返回无效矩形）（临时桥接，供 S12A/S12B 清理）
inline DmRect toDmRect(const GeBox3d& box) noexcept
{
    if (box.isEmpty())
    {
        return DmRect{};
    }
    return DmRect(toDmVector(box.minPoint()), toDmVector(box.maxPoint()));
}

/// @brief 将 DmVectorSolutions 中所有有效点提取为 std::vector<GePoint3d>（临时桥接，供 S12A/S12B 清理）
inline std::vector<GePoint3d> toGePoints(const DmVectorSolutions& sols)
{
    std::vector<GePoint3d> out;
    out.reserve(sols.size());
    for (std::size_t i = 0; i < sols.size(); ++i)
    {
        const DmVector& v = sols[i];
        if (v.valid)
        {
            out.push_back(toGePoint3d(v));
        }
    }
    return out;
}

/// @brief 将 std::vector<GePoint3d> 转换为 DmVectorSolutions（临时桥接，供 S12A/S12B 清理）
inline DmVectorSolutions toDmVectorSolutions(const std::vector<GePoint3d>& pts, bool tangent = false)
{
    DmVectorSolutions out;
    for (const GePoint3d& p : pts)
    {
        out.push_back(toDmVector(p));
    }
    out.setTangent(tangent);
    return out;
}

/// @brief 将 DmVectorSolutions 转换为 GeVectorSolutions（临时桥接，供 S12A/S12B 清理）
inline GeVectorSolutions toGeVectorSolutions(const DmVectorSolutions& sols)
{
    GeVectorSolutions out;
    out.reserve(sols.size());
    for (std::size_t i = 0; i < sols.size(); ++i)
    {
        const DmVector& v = sols[i];
        if (v.valid)
        {
            out.push_back(toGePoint3d(v));
        }
    }
    out.setTangent(sols.isTangent());
    return out;
}

/// @brief 将 GeVectorSolutions 转换为 DmVectorSolutions（临时桥接，供 S12A/S12B 清理）
inline DmVectorSolutions toDmVectorSolutions(const GeVectorSolutions& sols)
{
    return toDmVectorSolutions(sols.points(), sols.isTangent());
}

/// @brief 将 std::vector<DmVector> 转换为 std::vector<GePoint3d>（临时桥接，供 S12A/S12B 清理）
inline std::vector<GePoint3d> toGePoints(const std::vector<DmVector>& pts)
{
    std::vector<GePoint3d> out;
    out.reserve(pts.size());
    for (const DmVector& v : pts)
    {
        out.push_back(toGePoint3d(v));
    }
    return out;
}

/// @brief 将 std::vector<DmVector> 转换为 std::vector<GeVector3d>（临时桥接，供 S12A/S12B 清理）
inline std::vector<GeVector3d> toGeVectors(const std::vector<DmVector>& vecs)
{
    std::vector<GeVector3d> out;
    out.reserve(vecs.size());
    for (const DmVector& v : vecs)
    {
        out.push_back(toGeVector3d(v));
    }
    return out;
}

/// @brief 将 std::vector<GePoint3d> 转换为 std::vector<DmVector>（临时桥接，供 S12A/S12B 清理）
inline std::vector<DmVector> toDmVectors(const std::vector<GePoint3d>& pts)
{
    std::vector<DmVector> out;
    out.reserve(pts.size());
    for (const GePoint3d& p : pts)
    {
        out.push_back(toDmVector(p));
    }
    return out;
}

/// @brief 将 std::vector<GeVector3d> 转换为 std::vector<DmVector>（临时桥接，供 S12A/S12B 清理）
inline std::vector<DmVector> toDmVectors(const std::vector<GeVector3d>& vecs)
{
    std::vector<DmVector> out;
    out.reserve(vecs.size());
    for (const GeVector3d& v : vecs)
    {
        out.push_back(toDmVector(v));
    }
    return out;
}

#endif // GEINTEROP_H
