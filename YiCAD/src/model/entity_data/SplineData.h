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

/// @file SplineData.h
/// @brief NURBS 样条曲线数据类（纯值类型，内部采用 GePoint3d）

#ifndef SPLINEDATA_H
#define SPLINEDATA_H

#include <vector>

#include "DmEntityEnums.h"
#include "DmVector.h"
#include "GeNurbsCurve3d.h"
#include "GePoint3d.h"

/// @brief NURBS 样条曲线数据（WCS 3D 样条）
class SplineData
{
public:
    SplineData();

    /// @brief 带参数的样条曲线构造函数
    /// @param degree 阶数
    /// @param closed 是否闭合
    /// @param splineType 样条曲线类型，默认为控制点样条
    SplineData(int degree, bool closed, ESplineType splineType = ESplineType::eControlPoints);

    /// @brief 获取样条曲线类型
    ESplineType getSplineType() const;
    /// @brief 设置样条曲线类型
    void setSplineType(const ESplineType& eSplineType);

    /// @brief 获取阶数
    int getDegree() const;
    /// @brief 设置阶数
    void setDegree(const int& iDegree);

    /// @brief 获取是否闭合
    bool getIsClosed() const;
    /// @brief 设置是否闭合
    void setIsClosed(const bool& isClosed);

    /// @brief 获取控制点集（GePoint3d）
    const std::vector<GePoint3d>& controlPoints() const noexcept { return m_vecControlPoints; }
    /// @brief 设置控制点集（GePoint3d）
    void setControlPoints(const std::vector<GePoint3d>& pts) { m_vecControlPoints = pts; }

    /// @brief 获取拟合点集（GePoint3d）
    const std::vector<GePoint3d>& fitPoints() const noexcept { return m_vecFitPoints; }
    /// @brief 设置拟合点集（GePoint3d）
    void setFitPoints(const std::vector<GePoint3d>& pts) { m_vecFitPoints = pts; }

    /// @brief 转换为纯数学 3D NURBS 曲线
    GeNurbsCurve3d toGeNurbsCurve3d() const;

    /// @brief 获取控制点集（DmVector 桥接）
    std::vector<DmVector> getControlPoints() const;
    /// @brief 设置控制点集（DmVector 桥接）
    void setControlPoints(const std::vector<DmVector>& controlPoints);
    /// @brief 获取指定索引的控制点
    DmVector getControlPointAt(int i) const;
    /// @brief 获取控制点数量
    int getControlPointsSize() const;
    /// @brief 移除指定索引的控制点
    void removeControlPointAt(int i);

    /// @brief 获取节点数据
    std::vector<double> getKnots() const;
    /// @brief 获取指定索引的节点
    double getKnotAt(int i) const;
    /// @brief 设置节点数据
    void setKnots(const std::vector<double>& knots);
    /// @brief 获取节点数量
    int getKnotsSize() const;
    /// @brief 移除指定索引的节点
    void removeKnotAt(int i);

    /// @brief 获取拟合点集（DmVector 桥接）
    std::vector<DmVector> getFitPoints() const;
    /// @brief 设置拟合点集（DmVector 桥接）
    void setFitPoints(const std::vector<DmVector>& fitPoints);
    /// @brief 获取指定索引的拟合点
    DmVector getFitPointAt(int i) const;
    /// @brief 获取拟合点数量
    int getFitPointsSize() const;
    /// @brief 移除指定索引的拟合点
    void removeFitPointAt(int i);

private:
    ESplineType            m_eType;            ///< 样条线的类型
    int                    m_iDegree;          ///< 阶数
    bool                   m_bClosed;          ///< 是否闭合
    std::vector<GePoint3d> m_vecControlPoints; ///< 控制点集
    std::vector<double>    m_vecKnots;         ///< 节点数据
    std::vector<GePoint3d> m_vecFitPoints;     ///< 拟合点（仅限拟合点样条）
};

#endif // SPLINEDATA_H
