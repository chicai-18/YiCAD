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


/// @file DmRay.h
/// @brief 射线实体类，由基点和方向定义

#ifndef DMRAY_H
#define DMRAY_H

#include <limits>

#include "DmCurve.h"
#include "RayData.h"
#include "Quadratic.h"

/// @brief 射线实体，从基点向指定方向无限延伸
class DmRay : public DmCurve
{
    TYPESYSTEM_HEADER();

public:
    DmRay() = default;

    /// @brief 构造函数
    /// @param parent 父实体指针
    /// @param d 射线几何数据
    DmRay(DmEntity* parent, const RayData& d);
    ~DmRay();

    DmEntity* clone() const override;

    /// @brief 获取实体类型
    /// @return 射线实体类型
    DM::EntityType getEntityType() const override;

    // --- DmCurve 参数化 3D 曲线接口 ---
    bool isClosed() const override { return false; }
    bool hasStartPoint() const override { return true; }
    bool hasEndPoint() const override { return false; }
    double startParam() const override { return 0.0; }
    double endParam() const override { return std::numeric_limits<double>::infinity(); }
    GePoint3d pointAtParam(double t) const override { return data.toGeRay3d().pointAtParam(t); }
    std::optional<double> paramAtPoint(const GePoint3d& pt,
                                       const GeTol& tol = GeTol::defaultTol()) const override
    {
        return data.toGeRay3d().paramAtPoint(pt, tol);
    }
    GeVector3d firstDeriv(double t) const override { return data.toGeRay3d().firstDeriv(t); }
    double length() const override { return std::numeric_limits<double>::infinity(); }
    bool isPlanar(GePlane& outPlane) const override
    {
        outPlane = planeForLinear(data.basePoint(), data.direction());
        return true;
    }
    DmVector getTangentDirection(const DmVector& point) const override;

    /// @brief 获取射线几何数据
    /// @return 射线数据
    RayData getData() const;

    /// @brief 获取射线角度
    /// @return 角度值（弧度）
    double getAngle() const;

    /// @brief 获取基点
    /// @return 基点坐标
    DmVector getBasePoint();

    /// @brief 设置基点
    /// @param pt 新基点坐标
    void setBasePoint(const DmVector& pt);

    /// @brief 获取方向向量
    /// @return 方向向量
    DmVector getDirecion();

    /// @brief 设置方向向量
    /// @param vec 新方向向量
    void setDirection(const DmVector& vec);

    DmVectorSolutions getRefPoints() const override;
    DmVector getMiddlePoint() const override;
    DmVector getNearestEndpoint(const DmVector& coord,
                                double* dist = nullptr) const override;
    DmVector getNearestPointOnEntity(const DmVector& coord,
                                     bool onEntity = true,
                                     double* dist = nullptr,
                                     DmEntity** entity = nullptr)
        const override;
    DmVector getNearestMiddle(const DmVector& coord,
                              double* dist = nullptr,
                              int middlePoints = 1) const override;

    bool offset(const DmVector& coord, const double& distance) override;
    bool transformBy(const GeMatrix3d& xform) override;

    using DmEntity::rotate;
    /// @brief 绕原点旋转
    /// @param angle 旋转角度（弧度）
    void rotate(const double& angle);

    void moveRef(const DmVector& ref, const DmVector& offset) override;

    void calculateBorders() override;

    /// @brief 判断点是否在多边形内
    /// @param point 待判断的点
    /// @param vec 多边形顶点列表
    /// @return 在内部返回 true
    bool pointInPolygon(const DmVector point,
                        const std::vector<DmVector> vec);

    /// @brief 获取射线对应的二次曲线方程
    /// @return 二次曲线对象
    Quadratic getQuadratic() const override;

    std::list<DmEntity*> getSubEntities() const override;

    /// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
    void worldDraw(IGiWorldDraw& wd) const override;

    /// @brief 捕获射线纯内存备忘录
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与射线备忘录原位交换状态
    void swapMemento(IDmMemento& memento) override;

    // persistent helper
    virtual void saveStream(OutputStream& wrt) const override;
    virtual void restoreStream(InputStream& reader,
                               const std::vector<PAIR>& revs) override;
    virtual void restoreStreamWithRev(InputStream& rdr, int rev) override;
    virtual void restoreStream(InputStream& rdr) override;

private:

protected:
    RayData data;               ///< 射线几何数据
};

#endif
