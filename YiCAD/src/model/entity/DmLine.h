/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */


/// @file DmLine.h
/// @brief 线段实体，支持两点定义、变换、求交和顶点渲染

#ifndef DMLINE_H
#define DMLINE_H

#include "DmCurve.h"
#include "LineData.h"

class Quadratic;

using DmLinePtr = std::shared_ptr<DmLine>;

/// @class DmLine
/// @brief 线段
class DmLine : public DmCurve
{
    TYPESYSTEM_HEADER();
public:
    DmLine() = default;

    /// @brief 通过数据和父实体构造线段
    DmLine(DmEntity* parent, const LineData& d);

    /// @brief 通过父实体和两点构造线段
    DmLine(DmEntity* parent, const GePoint3d& pStart, const GePoint3d& pEnd);

    /// @brief 通过两点构造线段
    DmLine(const GePoint3d& pStart, const GePoint3d& pEnd);

    DmEntity* clone() const override;

    /// @brief 获取实体类型
    DM::EntityType getEntityType() const override;

    // --- DmCurve 参数化 3D 曲线接口 ---
    bool isClosed() const override { return false; }
    double startParam() const override { return 0.0; }
    double endParam() const override { return 1.0; }
    GePoint3d pointAtParam(double t) const override { return data.toGeLineSeg3d().pointAtParam(t); }
    std::optional<double> paramAtPoint(const GePoint3d& pt,
                                       const GeTol& tol = GeTol::defaultTol()) const override
    {
        return data.toGeLineSeg3d().paramAtPoint(pt, tol);
    }
    GeVector3d firstDeriv(double t) const override { return data.toGeLineSeg3d().firstDeriv(t); }
    double length() const override { return data.toGeLineSeg3d().length(); }
    bool isPlanar(GePlane& outPlane) const override
    {
        outPlane = planeForLinear(data.startPoint(), data.endPoint() - data.startPoint());
        return true;
    }

    /// @brief 获取线段几何数据
    LineData getData() const;

    /// @brief 设置线段几何数据
    void setData(const LineData& d);

    GeVectorSolutions getRefPoints() const override;
    std::optional<GePoint3d> getStartpoint() const override;
    std::optional<GePoint3d> getEndpoint() const override;

    /// @brief 设置起点
    void setStartpoint(const GePoint3d& s);

    /// @brief 设置终点
    void setEndpoint(const GePoint3d& e);

    /// @return Direction 1. The angle at which the line starts at the startpoint.
    double getDirection1() const override;

    /// @return Direction 2. The angle at which the line starts at the endpoint.
    double getDirection2() const override;

    std::optional<GeVector3d> getTangentDirection(const GePoint3d& point) const override;
    void moveStartpoint(const GePoint3d& pos) override;
    void moveEndpoint(const GePoint3d& pos) override;
    DM::Ending getTrimPoint(const GePoint3d& trimCoord,
        const GePoint3d& trimPoint) override;

    bool hasEndpointsWithinWindow(const GePoint3d& v1,
        const GePoint3d& v2) override;

    /// @return The length of the line.
    double getLength() const override;

    /// @return The angle of the line (from start to endpoint).
    double getStartAngle() const;

    /// @return The angle of the line (from end to startpoint).
    double getEndAngle() const;

    bool isTangent(const CircleData& circleData) const override;

    /// @return a perpendicular vector
    std::optional<GeVector3d> getNormalVector() const;

    std::optional<GePoint3d> getMiddlePoint() const override;
    std::optional<GePoint3d> getNearestEndpoint(const GePoint3d& coord,
        double* dist = nullptr) const override;
    std::optional<GePoint3d> getNearestPointOnEntity(const GePoint3d& coord,
        bool onEntity = true, double* dist = nullptr,
        DmEntity** entity = nullptr) const override;
    std::optional<GePoint3d> getNearestMiddle(const GePoint3d& coord,
        double* dist = nullptr, int middlePoints = 1) const override;

    std::vector<DmEntity*> offsetTwoSides(const double& distance) const override;
    bool offset(const GePoint3d& coord, const double& distance) override;
    bool transformBy(const GeMatrix3d& xform) override;

    using DmEntity::rotate;
    /// @brief 以原点为中心旋转
    void rotate(const double& angle);

    void moveRef(const GePoint3d& ref, const GeVector3d& offset) override;
    bool canSplit() const override;
    bool splitAt(const GePoint3d& cutCoord,
                 std::vector<std::unique_ptr<DmEntity>>& outSegments) const override;
    bool copyGeometryFrom(const DmEntity& other) override;

    void calculateBorders() override;

    void update() override;

    /// @brief getQuadratic() returns the equation of the entity for quadratic,
    /// @return a vector contains: m0 x^2 + m1 xy + m2 y^2 + m3 x + m4 y + m5 =0
    /// for linear: m0 x + m1 y + m2 =0
    Quadratic getQuadratic() const override;

    /// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
    void worldDraw(IGiWorldDraw& wd) const override;

    /// @brief 捕获线段纯内存备忘录
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与线段备忘录原位交换状态
    void swapMemento(IDmMemento& memento) override;

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;
    void postLoadFinalize() override;

protected:
    LineData data;
};

#endif // DMLINE_H
