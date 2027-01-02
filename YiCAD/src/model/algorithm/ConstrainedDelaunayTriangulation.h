/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is free software: you can redistribute it and/or modify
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

/// @file ConstrainedDelaunayTriangulation.h
/// @brief 约束Delaunay三角剖分类（基于CDT库）

#ifndef CONSTRAINEDDELAUNAYTRIANGUATION_H
#define CONSTRAINEDDELAUNAYTRIANGUATION_H

#include <CDT.h>
#include "GePoint3d.h"
#include "GeTriangle3d.h"
#include <algorithm>
#include <array>
#include <vector>

/// @brief 约束Delaunay三角剖分类
class ConstrainedDelaunayTriangulation
{
public:
    /// @brief 三角化并输出 GeTriangle3d 网格
    /// @details 外边界或内边界可以为空，保证有一个非空即可，函数内部判断三角形是内部还是外部，对内外边界采用相同的处理。
    /// @param [in] outBoundary 外边界点
    /// @param [in] holes 孔洞边界点列表
    /// @param [out] triangles 生成的三角形列表
    static void triangulate(const std::vector<GePoint3d>& outBoundary,
                            const std::vector<std::vector<GePoint3d>>& holes,
                            std::vector<GeTriangle3d>& triangles);

    /// @brief 三角化，输出每个三角形的三个顶点；规则同 triangulate
    /// @details 图形系统或几何算法剖分填充区域时用它，不必为每个三角形创建实体
    static void triangulatePoints(const std::vector<GePoint3d>& outBoundary,
                                  const std::vector<std::vector<GePoint3d>>& holes,
                                  std::vector<std::array<GePoint3d, 3>>& triangles);

private:
    typedef CDT::Triangulation<double>::V2dVec CdtVertices;
    typedef CDT::EdgeVec CdtEdges;

    /// Remove duplicated closing point from a contour.
    static void removeClosingDuplicate(std::vector<GePoint3d>& pts);
    static bool isDegenerateEdge(const CDT::Edge& edge);

    /// Append one closed contour to CDT input vertices and constraint edges.
    static void appendContourAsEdges(
        CdtVertices& vertices,
        CdtEdges& edges,
        const std::vector<GePoint3d>& pts);
};

inline void ConstrainedDelaunayTriangulation::triangulate(
    const std::vector<GePoint3d>& outBoundary,
    const std::vector<std::vector<GePoint3d>>& holes,
    std::vector<GeTriangle3d>& triangles)
{
    std::vector<std::array<GePoint3d, 3>> points;
    triangulatePoints(outBoundary, holes, points);
    triangles.reserve(triangles.size() + points.size());
    for (const auto& pts : points)
    {
        triangles.emplace_back(pts[0], pts[1], pts[2]);
    }
}

#endif //CONSTRAINEDDELAUNAYTRIANGUATION_H
