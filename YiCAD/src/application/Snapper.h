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

/// @file Snapper.h
/// @brief 画布鼠标捕捉功能，支持多种捕捉模式（端点、圆心、中点等）

#ifndef SNAPPER_H
#define SNAPPER_H

#include <memory>
#include <optional>
#include "Datamodel.h"
#include "DmLineTypeTable.h"
#include "DmDocument.h"
#include "GePoint3d.h"
#include "ISnapService.h"

class DmEntity;
class IDocumentView;
class QMouseEvent;

/// @brief 画布中的鼠标捕捉，ISnapService 的具体实现
class Snapper : public ISnapService
{
public:
    Snapper() = delete;
    Snapper(DmDocument* doc, IDocumentView* docView);
    ~Snapper() override;

    void init() override;
    /// @brief 结束捕捉
    void finish() override;

    void resetOrthogonal() override;

    DmEntity* getKeyEntity() const override;

    /// @brief 设置新的捕捉模式
    /// @param snapMode 捕捉模式
    void setSnapMode(const SnapMode& snapMode) override;

    SnapMode const* getSnapMode() const override;
    SnapMode* getSnapMode() override;

    /// @brief 获取当前捕捉结果类型
    SnapResultType getSnapResult() const override;
    /// @brief 获取当前捕捉点坐标（世界坐标）
    std::optional<GePoint3d> getSnapSpot() const override;
    /// @brief 获取当前最终捕捉坐标
    std::optional<GePoint3d> getSnapCoord() const override;

    /// @brief 设置新的捕捉限制
    /// @param snapRes 捕捉限制
    void setSnapRestriction(DM::SnapRestriction /*snapRes*/) override;

    GePoint3d snapPoint(const GePoint3d& coord, bool setSpot = false) override;
    GePoint3d snapPoint(QMouseEvent* e) override;
    GePoint3d snapFree(QMouseEvent* e) override;

    GePoint3d snapFree(const GePoint3d& coord) override;
    std::optional<GePoint3d> snapGrid(const GePoint3d& coord) override;

    /// @brief 捕捉到最近的端点
    /// @param coord 鼠标的坐标位置
    /// @return 返回点坐标或者 std::nullopt
    std::optional<GePoint3d> snapEndpoint(const GePoint3d& coord) override;
    /// @brief 实体上的最近点
    std::optional<GePoint3d> snapOnEntity(const GePoint3d& coord) override;
    /// @brief 捕捉到最近的圆心
    /// @param coord 鼠标的坐标位置
    /// @return 返回点坐标或者 std::nullopt
    std::optional<GePoint3d> snapCenter(const GePoint3d& coord) override;
    std::optional<GePoint3d> snapMiddle(const GePoint3d& coord) override;
    std::optional<GePoint3d> snapSubsection(const GePoint3d& coord) override;
    std::optional<GePoint3d> snapIntersection(const GePoint3d& coord) override;
    GePoint3d snapToAngle(const GePoint3d& coord, const GePoint3d& ref_coord, const double ang_res) override;

    std::optional<GePoint3d> snapByFunc(
        const GePoint3d& coord,
        const std::function<std::optional<GePoint3d>(DmEntity*, const GePoint3d&, double*)>& func) override;

    GePoint3d restrictOrthogonal(const GePoint3d& coord) override;
    GePoint3d restrictHorizontal(const GePoint3d& coord) override;
    GePoint3d restrictVertical(const GePoint3d& coord) override;

    DmEntity* catchEntity(const GePoint3d& pos, DM::ResolveLevel level = DM::ResolveNone) override;
    DmEntity* catchEntity(QMouseEvent* e, DM::ResolveLevel level = DM::ResolveNone) override;
    DmEntity* catchEntity(const GePoint3d& pos, DM::EntityType enType, DM::ResolveLevel level = DM::ResolveNone) override;
    /// @brief 捕捉指定类型的实体
    /// TODO ：多段线不再能捕获子实体，需要修改所有ResolveAll的catchEntity()引用处
    DmEntity* catchEntity(QMouseEvent* e, DM::EntityType enType, DM::ResolveLevel level = DM::ResolveNone) override;
    DmEntity* catchEntity(QMouseEvent* e, const EntityTypeList& enTypeList, DM::ResolveLevel level = DM::ResolveNone) override;

    // 另一个操作发生时暂停此捕捉器
    void suspend() override;

    // 暂停后恢复此捕捉器
    void resume() override;

    void hideOptions() override;
    void showOptions() override;

    void drawSnapper() override;

    void deleteSnapper() override;

protected:
    double getSnapRange() const;

private:
    /// @brief 获得指定点的吸附（点）范围
    void getAdsorptionExtentOfPoint(const GePoint3d& pos, GePoint3d& min, GePoint3d& max);
    /// @brief 获得指定点的捕捉（实体）范围
    void getCatchExtentOfPoint(const GePoint3d& pos, GePoint3d& min, GePoint3d& max);

protected:
    DmDocument*         pDocument = nullptr;                ///< 关联文档
    IDocumentView*      docView = nullptr;                  ///< 文档视图
    DmEntity*           keyEntity = nullptr;                ///< 关键实体
    SnapMode            snapMode;                           ///< 当前捕捉模式
    double              snapDistance = 1.0;                 ///< 捕捉距离，用于捕捉到与端点具有给定距离的点
    int                 snapSubsectionPts = 3;              ///< 捕捉到等距分段点、默认三段
    int                 snapRange = 0;                      ///< 捕捉实体的捕捉范围，TODO ：准备删除
    bool                finished = false;                   ///< 是否为结束的

private:
    struct ImpData;
    std::unique_ptr<ImpData>    m_pImpData;

    GePoint3d                   m_orthogonalPoint;
};

#endif
