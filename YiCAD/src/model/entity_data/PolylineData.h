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

/// @file PolylineData.h
/// @brief 多段线数据结构类（纯值类型，内部采用 GePoint3d 与 OCS 法向/高程）

#ifndef POLYLINEDATA_H
#define POLYLINEDATA_H

#include <vector>

#include "DmVector.h"
#include "GePoint3d.h"
#include "GePolyline2d.h"
#include "GeVector3d.h"

/// @brief 多段线数据结构（平面 OCS 实体）
class PolylineData
{
public:
    /// @brief 默认构造函数
    PolylineData() = default;

    /// @brief 带全部参数的构造函数（DmVector 桥接）
    PolylineData(const std::vector<DmVector>& vertexs,
                 const std::vector<double>& bulges,
                 std::vector<double>& lineWeights,
                 bool isClosed);

    /// @brief 获取顶点列表（GePoint3d）
    const std::vector<GePoint3d>& vertices() const noexcept { return m_vertices; }
    /// @brief 设置顶点列表（GePoint3d）
    void setVertices(const std::vector<GePoint3d>& pts) { m_vertices = pts; }
    /// @brief 可变访问顶点列表（GePoint3d）
    std::vector<GePoint3d>& verticesMut() noexcept { return m_vertices; }

    /// @brief 获取凸度列表常量引用
    const std::vector<double>& bulges() const noexcept { return m_bulges; }
    /// @brief 可变访问凸度列表
    std::vector<double>& bulgesMut() noexcept { return m_bulges; }

    /// @brief 获取平面单位法向量
    const GeVector3d& normal() const noexcept { return m_normal; }
    /// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
    void setNormal(const GeVector3d& n) noexcept;

    /// @brief 获取平面高程
    double elevation() const noexcept { return m_elevation; }
    /// @brief 设置平面高程
    void setElevation(double elev) noexcept { m_elevation = elev; }

    /// @brief 转换为纯数学 2D OCS 多段线（自动按 m_normal 将 WCS 顶点投影回 OCS）
    GePolyline2d toGePolyline2d() const;

    /// @brief 获取所有顶点（DmVector 桥接）
    std::vector<DmVector> getVertexs() const;
    /// @brief 设置所有顶点（DmVector 桥接）
    void setVertexs(const std::vector<DmVector>& vecVertexs);
    /// @brief 获取指定索引的顶点
    DmVector getVertexAt(int i) const;
    /// @brief 设置指定索引的顶点（不新增顶点）
    void setVertexAt(int i, const DmVector& vertex);
    /// @brief 在指定位置插入顶点
    void insertVertex(int i, const DmVector& vertex);
    /// @brief 追加一个顶点
    void appendVertex(const DmVector& vertex);
    /// @brief 删除指定索引的顶点
    void removeVertex(int i);
    /// @brief 获取顶点数量
    int getVertexCount() const;

    /// @brief 获取所有线宽
    std::vector<double> getLineWeights() const;
    /// @brief 设置所有线宽
    void setLineWeights(const std::vector<double>& vecLineWeights);
    /// @brief 获取指定索引段的起始终止线宽
    void getLineWeightsAt(int i, double& startWeight, double& endWeight) const;
    /// @brief 在指定位置插入线宽
    void insertLineWeight(int i, double startWeight, double endWeight);
    /// @brief 追加起始终止线宽
    void appendLineWeight(double startWeight, double endWeight);
    /// @brief 追加单个线宽值
    void appendLineWeight(double weight);
    /// @brief 删除指定索引的线宽
    void removeLineWeight(int i);
    /// @brief 获取线宽数量
    int getLineWeightCount();

    /// @brief 获取所有凸度
    std::vector<double> getBulges() const;
    /// @brief 设置所有凸度
    void setBulges(const std::vector<double>& vecBulges);
    /// @brief 获取指定索引的凸度
    double getBulgeAt(int i) const;
    /// @brief 在指定位置插入凸度
    void insertBulge(int i, double bulge);
    /// @brief 追加凸度
    void appendBulge(const double& bulge);
    /// @brief 删除指定索引的凸度
    void removeBulge(int i);
    /// @brief 获取凸度数量
    int getBulgesCount() const;

    /// @brief 获取是否闭合
    bool getIsClosed() const;
    /// @brief 设置是否闭合
    void setIsClosed(const bool& isClosed);

private:
    std::vector<GePoint3d> m_vertices;                  ///< 顶点集合
    std::vector<double>    m_lineWeights;               ///< 线宽集合
    std::vector<double>    m_bulges;                    ///< 凸度集合
    bool                   m_isClosed = false;          ///< 是否闭合
    GeVector3d             m_normal = GeVector3d::kZAxis; ///< 平面单位法向量（DXF 210）
    double                 m_elevation = 0.0;           ///< 平面高程
};

#endif // POLYLINEDATA_H
