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

/// @file DmCurve.h
/// @brief 参数化 3D 曲线抽象基类（对齐 AutoCAD AcDbCurve）

#ifndef DMCURVE_H
#define DMCURVE_H

#include <memory>
#include <optional>
#include <vector>

#include "DmEntity.h"
#include "GePlane.h"
#include "GePoint3d.h"
#include "GeTol.h"
#include "GeVector3d.h"

class CircleData;
class Quadratic;

/// @brief 参数化 3D 曲线抽象基类
/// @details 统一直线、圆弧、圆、椭圆、射线、构造线、多段线与样条的参数域、微分几何求值及编辑原语。
class DmCurve : public DmEntity
{
    TYPESYSTEM_HEADER();

public:
    /// @brief 构造函数
    /// @param parent 父实体指针
    explicit DmCurve(DmEntity* parent = nullptr);

    /// @brief 曲线实体非容器
    bool isContainer() const override { return false; }

    // --- 参数化 3D 曲线核心接口 ---

    /// @brief 曲线是否闭合
    virtual bool isClosed() const = 0;

    /// @brief 曲线是否周期闭合（如整圆、闭合椭圆、闭合样条）
    virtual bool isPeriodic() const;

    /// @brief 曲线是否存在有限起点（如无限构造线返回 false）
    virtual bool hasStartPoint() const;

    /// @brief 曲线是否存在有限终点（如射线、无限构造线返回 false）
    virtual bool hasEndPoint() const;

    /// @brief 起始参数
    virtual double startParam() const = 0;

    /// @brief 终止参数
    virtual double endParam() const = 0;

    /// @brief 计算参数 t 处的 3D 坐标
    virtual GePoint3d pointAtParam(double t) const = 0;

    /// @brief 反求点对应的曲线参数；点不在曲线上时返回 std::nullopt
    virtual std::optional<double> paramAtPoint(const GePoint3d& pt,
                                               const GeTol& tol = GeTol::defaultTol()) const = 0;

    /// @brief 计算参数 t 处的一阶导数（切向量）
    virtual GeVector3d firstDeriv(double t) const = 0;

    /// @brief 计算曲线弧长（无界曲线返回正无穷）
    virtual double length() const = 0;

    /// @brief 返回曲线起点（无起点时返回 std::nullopt）
    virtual std::optional<GePoint3d> startPoint() const;

    /// @brief 返回曲线终点（无终点时返回 std::nullopt）
    virtual std::optional<GePoint3d> endPoint() const;

    /// @brief 判断曲线是否共面；若共面则写出所在平面
    virtual bool isPlanar(GePlane& outPlane) const;

    // --- 从 DmEntity / DmAtomicEntity 迁入的曲线接口 ---

    /// @brief 获取有限曲线总长度；无界或无效曲线返回 -1.0
    virtual double getLength() const;

    /// @brief 获取曲线起点（周期闭合或无起点曲线返回无效向量）
    virtual DmVector getStartpoint() const;

    /// @brief 获取曲线终点（周期闭合或无终点曲线返回无效向量）
    virtual DmVector getEndpoint() const;

    /// @brief 计算起点处沿曲线向内的切向角（弧度）
    virtual double getDirection1() const;

    /// @brief 计算终点处沿曲线向内的切向角（弧度）
    virtual double getDirection2() const;

    /// @brief 给定外部点求切点集合
    virtual DmVectorSolutions getTangentPoint(const DmVector& point) const;

    /// @brief 给定点处的切向量（不一定为单位向量）
    virtual DmVector getTangentDirection(const DmVector& point) const;

    /// @brief 返回曲线的一次/二次代数方程
    virtual Quadratic getQuadratic() const;

    /// @brief 判断当前曲线是否与指定圆相切
    virtual bool isTangent(const CircleData& circleData) const;

    /// @brief 向参考点所在侧偏移指定距离
    virtual bool offset(const DmVector& coord, const double& distance);

    /// @brief 向两侧各偏移指定距离（用于公切圆求解等）
    virtual std::vector<DmEntity*> offsetTwoSides(const double& distance) const;

    /// @brief 移动有限曲线起点
    virtual void moveStartpoint(const DmVector& pos);

    /// @brief 移动有限曲线终点
    virtual void moveEndpoint(const DmVector& pos);

    /// @brief 修剪有限曲线起点（默认转发至 moveStartpoint）
    virtual void trimStartpoint(const DmVector& pos);

    /// @brief 修剪有限曲线终点（默认转发至 moveEndpoint）
    virtual void trimEndpoint(const DmVector& pos);

    /// @brief 依据拾取点与修剪交点判定要修剪的端点
    virtual DM::Ending getTrimPoint(const DmVector& coord, const DmVector& trimPoint);

    /// @brief 几何上是否支持打断/修剪（不含锁定、可见等编辑态判断）
    virtual bool canSplit() const;

    /// @brief 几何上是否支持单点打断（闭合曲线通常不支持）
    virtual bool canSplitAtPoint() const;

    /// @brief 单点打断：在 cutCoord 处切分曲线
    /// @param cutCoord 打断点坐标（须有效、不在起终点处且位于曲线上）
    /// @param outSegments 输出切分后的子实体列表；进入函数先清空，失败时保持为空
    /// @return 成功返回 true
    virtual bool splitAt(const DmVector& cutCoord,
                         std::vector<std::unique_ptr<DmEntity>>& outSegments) const;

    /// @brief 两点打断：在 firstCoord 与 secondCoord 处切分曲线
    /// @param firstCoord 第一打断点
    /// @param secondCoord 第二打断点
    /// @param outSegments 输出切分后的子实体列表；进入函数先清空，失败时保持为空
    /// @return 成功返回 true
    virtual bool splitBetween(const DmVector& firstCoord,
                              const DmVector& secondCoord,
                              std::vector<std::unique_ptr<DmEntity>>& outSegments) const;

    // --- DmEntity 重写 ---

    DmVector getNearestEndpoint(const DmVector& coord, double* dist = nullptr) const override;
    DmVector getNearestCenter(const DmVector& coord, double* dist = nullptr) const override;

    void saveStream(OutputStream& wrt) const override;
    void restoreStream(InputStream& rdr, const std::vector<PAIR>& revs) override;
    void restoreStreamWithRev(InputStream& rdr, int rev) override;
    void restoreStream(InputStream& rdr) override;

protected:
    /// @brief 校验单点打断公共前置条件（点有效、支持单点打断、不在端点处、在曲线上）
    bool validateSplitAtPoint(const DmVector& cutCoord) const;

    /// @brief 校验两点打断公共前置条件（两点有效、不重合、支持打断、均在曲线上）
    bool validateSplitBetweenPoints(const DmVector& firstCoord, const DmVector& secondCoord) const;

    /// @brief 为打断产生的子实体复制未解析的画笔与图层（保留 ByLayer/ByBlock）并调用 update()
    void applySplitSegmentAttributes(DmEntity& seg) const;

    /// @brief 为直线/射线/无限构造线构造一个包含该直线的参考平面
    static GePlane planeForLinear(const GePoint3d& origin, const GeVector3d& dir) noexcept;
};

#endif // DMCURVE_H
