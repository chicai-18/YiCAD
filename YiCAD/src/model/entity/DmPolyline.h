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


/// @file DmPolyline.h
/// @brief 多段线实体类，由直线和圆弧段组成

#ifndef DMPOLYLINE_H
#define DMPOLYLINE_H

#include "DmCurve.h"
#include "PolylineData.h"
#include <list>

/// @brief 多段线实体，包含多个直线/圆弧段和凸度信息
class DmPolyline : public DmCurve
{
    TYPESYSTEM_HEADER();

public:
    DmPolyline(DmEntity* parent = nullptr);
    DmPolyline(DmEntity* parent, const PolylineData& d);
    DmPolyline(const DmPolyline& poly);
    DmPolyline& operator=(const DmPolyline& poly) = delete;
    ~DmPolyline();

    DmEntity* clone() const override;

    /// @brief 获取实体类型
    /// @return 多段线实体类型
    DM::EntityType getEntityType() const override;

    // --- DmCurve 参数化 3D 曲线接口 ---
    bool hasStartPoint() const override { return isValid(); }
    bool hasEndPoint() const override { return isValid(); }
    double startParam() const override { return 0.0; }
    double endParam() const override { return data.toGePolyline2d().endParam(); }
    GePoint3d pointAtParam(double t) const override { return data.toGePolyline2d().pointAtParam(t); }
    std::optional<double> paramAtPoint(const GePoint3d& pt,
                                       const GeTol& tol = GeTol::defaultTol()) const override
    {
        return data.toGePolyline2d().paramAtPoint(pt, tol);
    }
    GeVector3d firstDeriv(double t) const override { return data.toGePolyline2d().firstDeriv(t); }
    double length() const override { return data.toGePolyline2d().length(); }
    bool isPlanar(GePlane& outPlane) const override
    {
        outPlane = data.toGePolyline2d().plane();
        return true;
    }

    /// @brief 获取多段线总长度
    /// @return 各段直线/圆弧长度之和
    double getLength() const override;

    /// @brief 获取多段线几何数据
    /// @return 多段线数据副本
    PolylineData getData() const;

    /// @brief 获取多段线几何数据引用
    /// @return 多段线数据引用
    PolylineData& getDataRef();

    /// @brief 获取多段线几何数据常量引用
    /// @return 常量引用
    const PolylineData& getDataConstRef() const;

    /// @brief 设置多段线几何数据
    /// @param data 新数据
    void setData(const PolylineData& data);

    /// @brief 获取起点
    /// @return 起点坐标
    std::optional<GePoint3d> getStartpoint() const override;

    /// @brief 设置图层强类型 ID（同时设置子实体图层）
    /// @param id 图层强类型 ID
    void setLayerId(DmTypedId<DmLayer> id) override;

    /// @brief 设置图层名称（同时设置子实体图层）
    /// @param name 图层名称
    void setLayer(const QString& name);

    /// @brief 设置图层指针（同时设置子实体图层）
    /// @param l 图层指针
    void setLayer(DmLayer* l);

    /// @brief 获取终点
    /// @return 终点坐标
    std::optional<GePoint3d> getEndpoint() const override;

    /// @brief 判断多段线是否闭合
    /// @return 闭合返回 true
    bool isClosed() const override;

    /// @brief 设置闭合状态
    /// @param cl 是否闭合
    void setClosed(bool cl);

    /// @brief 获取指定索引的顶点
    /// @param i 顶点索引
    /// @return 顶点坐标
    GePoint3d getVertexAt(int i) const;

    /// @brief 获取顶点数量
    /// @return 顶点数
    int getVertexCount() const;

    /// @brief 获取指定索引的凸度
    /// @param i 凸度索引
    /// @return 凸度值
    double getBulgeAt(int i) const;

    /// @brief 获取线段段数
    /// @return 段数
    int getSegmentCount() const;

    /// @brief 获得第i段几何信息
    /// @param i 段索引
    /// @param [out] bulge 凸度
    /// @param [out] pt1 起点
    /// @param [out] pt2 终点
    /// @param [out] startWeight 起点线宽（可选）
    /// @param [out] endWeight 终点线宽（可选）
    void getSegmentInfoAt(int i, double& bulge, GePoint3d& pt1,
                          GePoint3d& pt2, double* startWeight = nullptr,
                          double* endWeight = nullptr) const;

    void calculateBorders() override;
    GeVectorSolutions getRefPoints() const override;
    std::optional<GePoint3d> getNearestRef(const GePoint3d& coord,
                                           double* dist = nullptr) const override;
    std::optional<GePoint3d> getNearestEndpoint(const GePoint3d& coord,
                                                double* dist = nullptr) const override;
    std::optional<GePoint3d> getNearestPointOnEntity(const GePoint3d& coord,
                                                     bool onEntity = true,
                                                     double* dist = nullptr,
                                                     DmEntity** entity = nullptr)
        const override;
    std::optional<GePoint3d> getNearestCenter(const GePoint3d& coord,
                                              double* dist = nullptr) const override;
    std::optional<GePoint3d> getNearestMiddle(const GePoint3d& coord,
                                              double* dist = nullptr,
                                              int middlePoints = 1) const override;

    /// @brief 在指定位置插入顶点
    /// @param i 插入位置索引
    /// @param v 顶点坐标
    /// @param bulge 凸度（默认0.0）
    /// @param startWeight 起点线宽（默认0.0）
    /// @param endWeight 终点线宽（默认0.0）
    void insertVertex(int i, const GePoint3d& v, double bulge = 0.0,
                      double startWeight = 0.0, double endWeight = 0.0);

    /// @brief 在末尾追加顶点
    /// @param v 顶点坐标
    /// @param bulge 凸度（默认0.0）
    /// @param startWeight 起点线宽（默认0.0）
    /// @param endWeight 终点线宽（默认0.0）
    void appendVertex(const GePoint3d& v, double bulge = 0.0,
                      double startWeight = 0.0, double endWeight = 0.0);

    void update() override;
    bool isValid() const;
    bool hasEntity() const;

    bool offset(const GePoint3d& coord, const double& distance) override;
    bool transformBy(const GeMatrix3d& xform) override;

    void moveRef(const GePoint3d& ref, const GeVector3d& offset) override;
    bool canSplit() const override;
    bool splitAt(const GePoint3d& cutCoord,
                 std::vector<std::unique_ptr<DmEntity>>& outSegments) const override;
    bool copyGeometryFrom(const DmEntity& other) override;

    /// @brief 只读访问缓存的段实体列表（供空间查询与包围盒计算使用）
    const std::list<DmEntity*>& segments() const noexcept { return entities; }

    /// @brief 将多段线分解为独立的直线/圆弧段并追加到 out（所有权归调用方）
    void explode(std::vector<std::unique_ptr<DmEntity>>& out) const override;

    /// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
    void worldDraw(IGiWorldDraw& wd) const override;

    /// @brief 捕获多段线纯内存备忘录
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与多段线备忘录原位交换状态并重建子实体
    void swapMemento(IDmMemento& memento) override;

    /// @brief 根据起点、终点、凸度、线宽生成实体（支持直线生成）
    /// @param pt1 起点
    /// @param pt2 终点
    /// @param bulge 凸度
    /// @param startLineWeight 起点线宽
    /// @param endLineWeight 终点线宽
    /// @param [out] ents 生成的实体列表
    static void getEntitiesByInfo(const GePoint3d& pt1, const GePoint3d& pt2,
                                  const double bulge,
                                  const double startLineWeight,
                                  const double endLineWeight,
                                  std::vector<DmEntity*>& ents);

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;
    void postLoadFinalize() override;

protected:
    /// @brief 清空实体
    void clear();

    /// @brief 添加子实体
    /// @param e 实体指针
    void addEntity(DmEntity* e);

    /// @brief 根据顶点个数及是否闭合，修正凸度及线宽
    /// @return 成功返回 true，失败返回 false
    bool validateData();

private:
    /// @brief 根据几何信息生成并添加实体
    /// @param bulge 凸度
    /// @param startPt 起点
    /// @param endPt 终点
    /// @param startWeight 起点线宽
    /// @param endWeight 终点线宽
    void addEntityByInfo(double bulge, const GePoint3d& startPt,
                         const GePoint3d& endPt, double startWeight,
                         double endWeight);

protected:
    std::list<DmEntity*> entities;   ///< 子实体列表
    PolylineData data;                ///< 多段线几何数据
};

using DmPolylinePtr = std::shared_ptr<DmPolyline>;

#endif
