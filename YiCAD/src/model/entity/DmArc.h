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


/// @file DmArc.h
/// @brief 圆弧实体类，支持创建、修改、捕捉等操作

#ifndef DMARC_H
#define DMARC_H

#include "DmCurve.h"
#include "ArcData.h"

class Quadratic;

class DmArc : public DmCurve
{
    TYPESYSTEM_HEADER();

public:
    DmArc() = default;
    DmArc(DmEntity* parent, const ArcData& d);

    DmEntity* clone() const override;

    DM::EntityType getEntityType() const override;

    // --- DmCurve 参数化 3D 曲线接口 ---
    bool isClosed() const override { return data.toGeCircArc3d().isClosed(); }
    bool isPeriodic() const override { return isClosed(); }
    double startParam() const override { return data.toGeCircArc3d().startAngle; }
    double endParam() const override { return data.toGeCircArc3d().endAngle; }
    GePoint3d pointAtParam(double t) const override { return data.toGeCircArc3d().pointAtParam(t); }
    std::optional<double> paramAtPoint(const GePoint3d& pt,
                                       const GeTol& tol = GeTol::defaultTol()) const override
    {
        return data.toGeCircArc3d().paramAtPoint(pt, tol);
    }
    GeVector3d firstDeriv(double t) const override { return data.toGeCircArc3d().firstDeriv(t); }
    double length() const override { return data.toGeCircArc3d().length(); }
    bool isPlanar(GePlane& outPlane) const override
    {
        outPlane = data.toGeCircArc3d().plane();
        return true;
    }

    ArcData getData() const;
    ArcData& getDataRef();
    const ArcData& getDataConstRef() const;

    DmVectorSolutions getRefPoints() const override;

    void setData(const ArcData& d);

    DmVector getCenter() const override;
    void setCenter(const DmVector& c);

    double getRadius() const override;
    void setRadius(double r);

    /// @return The start angle of this arc
    double getStartAngle() const;
    void setStartAngle(double a1);
    /// @brief 获得变换为逆时针圆弧的起始角度
    double getStartAngleNormal() const;
    /// @return The end angle of this arc
    double getEndAngle() const;
    void setEndAngle(double a2);
    /// @brief 获得变换为逆时针圆弧的终止角度
    double getEndAngleNormal() const;
    /// @brief 获得指定角度对应[翻转正常]时的角度，几何上点的位置一样
    double getAngleNormal(double a) const;

    // get angle relative arc center
    double getArcAngle(const DmVector& vp);

    /// @brief 获得起始点的切向（朝向圆弧内部）
    double getDirection1() const override;
    /// @brief 获得终止点的切向（朝向圆弧内部）
    double getDirection2() const override;

    bool isClockwise() const;
    /// @brief 设置顺逆时针。如果顺逆时针变化，圆弧法向量，起始终止角度跟随变化，但是显示的效果不变。
    void setClockwise(const bool& clockwise);
    ///@brief 切换起始终止角度。显示效果是圆弧变为原来的"补"
    void switchStartEndAngle();

    DmVector getNormal() const;
    void setNormal(const DmVector& normal);

    /// @return Start point of the entity.
    DmVector getStartpoint() const override;
    /// @return End point of the entity.
    DmVector getEndpoint() const override;
    std::vector<DmEntity*> offsetTwoSides(const double& distance) const override;
    void correctAngles();  // make sure angleLength() is not more than 2*M_PI
    void moveStartpoint(const DmVector& pos) override;
    void moveEndpoint(const DmVector& pos) override;
    bool offset(const DmVector& position, const double& distance) override;

    void trimStartpoint(const DmVector& pos) override;
    void trimEndpoint(const DmVector& pos) override;

    DM::Ending getTrimPoint(const DmVector& coord, const DmVector& trimPoint) override;

    DmVector getMiddlePoint() const override;
    /// @brief 获得圆弧的弧度值（0-2pi）
    double getAngleLength() const;
    double getLength() const override;
    double getBulge() const;

    bool createFrom3P(const DmVector& p1, const DmVector& p2, const DmVector& p3);
    bool createFrom2PBulge(const DmVector& startPoint, const DmVector& endPoint, double bulge);

    DmVector getNearestEndpoint(const DmVector& coord, double* dist = nullptr) const override;
    /// @brief 获得圆弧上距离指定点最近的点
    /// @param coord 指定点
    /// @param onEntity 是否最近点是否限制在圆弧上，为true时为圆弧上的点，为false时可以是对应圆上的点
    DmVector getNearestPointOnEntity(const DmVector& coord, bool onEntity = true, double* dist = nullptr, DmEntity** entity = nullptr) const override;
    DmVector getNearestCenter(const DmVector& coord, double* dist = nullptr) const override;
    DmVector getNearestMiddle(const DmVector& coord, double* dist = nullptr, int middlePoints = 1) const override;
    DmVector getNearestOrthTan(const DmVector& coord, const DmLine& normal, bool onEntity = false) const override;
    DmVectorSolutions getTangentPoint(const DmVector& point) const override;  // find the tangential points seeing from given point
    DmVector getTangentDirection(const DmVector& point) const override;

    bool transformBy(const GeMatrix3d& xform) override;
    void moveRef(const DmVector& ref, const DmVector& offset) override;
    bool canSplit() const override;
    bool splitAt(const DmVector& cutCoord,
                 std::vector<std::unique_ptr<DmEntity>>& outSegments) const override;
    bool copyGeometryFrom(const DmEntity& other) override;

    /// @brief 计算获得圆弧的离散化点（TODO 待废弃）
    std::vector<double> calculateVertexs(const DmVector& center, const double radius);
    /// @brief 获得曲线上的点
    /// @param reverse 是否反向，反向是从终点到起点
    void getPoints(std::vector<DmVector>& pts, bool reverse = false);

    virtual void calculateBorders() override;

    virtual Quadratic getQuadratic() const override;

    std::list<DmEntity*> getSubEntities() const override;

    /// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
    void worldDraw(IGiWorldDraw& wd) const override;

    /// @brief 捕获圆弧纯内存备忘录
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与圆弧备忘录原位交换状态
    void swapMemento(IDmMemento& memento) override;

    // persistent helper
    virtual void saveStream(OutputStream& wrt) const override;
    virtual void restoreStream(InputStream& reader, const std::vector<PAIR>& revs) override;
    virtual void restoreStreamWithRev(InputStream& rdr, int rev) override;
    virtual void restoreStream(InputStream& rdr) override;

protected:
    ArcData data;
};
using DmArcPtr = std::shared_ptr<DmArc>;

#endif
