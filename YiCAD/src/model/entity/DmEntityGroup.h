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

/// @file DmEntityGroup.h
/// @brief 独立实体组合容器（仅实现 IGiDrawable，不继承 DmEntity/DmObject）

#ifndef DMENTITYGROUP_H
#define DMENTITYGROUP_H

#include <memory>
#include <optional>
#include <type_traits>
#include <vector>

#include "Datamodel.h"
#include "GeBox3d.h"
#include "GeMatrix3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"
#include "IGiDrawable.h"

class DmDocumentTransfer;
class DmEntity;
class DmObject;

/// @brief 独立实体组合容器：用于预览、临时集合、填充边界与标注子图元分组
/// @details 与 DmEntity/DmObject 彻底解耦，无 DmObjectId、图层、画笔、XData 与 MetaType。
class DmEntityGroup : public IGiDrawable
{
public:
    /// @brief 构造实体组
    /// @param owner true 表示持有并析构内部实体指针；false 表示非拥有视图
    explicit DmEntityGroup(bool owner = true) noexcept;
    ~DmEntityGroup() override;

    DmEntityGroup(const DmEntityGroup&) = delete;
    DmEntityGroup& operator=(const DmEntityGroup&) = delete;

    DmEntityGroup(DmEntityGroup&& other) noexcept;
    DmEntityGroup& operator=(DmEntityGroup&& other) noexcept;

    /// @brief 克隆实体组；拥有型执行子实体深拷贝，非拥有型仅拷贝指针
    std::shared_ptr<DmEntityGroup> clone() const;

    /// @brief 是否持有并负责释放子实体
    bool isOwner() const noexcept { return m_owner; }
    /// @brief 设置是否持有子实体
    void setOwner(bool owner) noexcept { m_owner = owner; }

    /// @brief 移入一个独占所有权的实体（仅建议在拥有模式下使用）
    void addOwned(std::unique_ptr<DmEntity> entity);
    /// @brief 添加实体（图片与填充前插，其余尾插，保持预览绘制次序）
    void addEntity(DmEntity* entity);
    /// @brief 在末尾追加实体
    void appendEntity(DmEntity* entity);
    /// @brief 在开头插入实体
    void prependEntity(DmEntity* entity);
    /// @brief 在指定索引处插入实体
    void insertEntity(int index, DmEntity* entity);
    /// @brief 移除指定实体（拥有模式下同步 delete）
    bool removeEntity(DmEntity* entity);
    /// @brief 清空实体列表（拥有模式下同步 delete）并重置包围盒
    void clear();

    /// @brief 添加由对角点 v0、v1 构成的 4 条矩形边线段
    void addRectangle(const GePoint3d& v0, const GePoint3d& v1);

    /// @brief 是否为空
    bool isEmpty() const noexcept { return m_entities.empty(); }
    /// @brief 实体数量
    int size() const noexcept { return static_cast<int>(m_entities.size()); }

    /// @brief 按索引取得实体（越界返回 nullptr）
    DmEntity* entityAt(int index) const;
    /// @brief 返回首个实体（调用方保证非空）
    DmEntity* first() const { return m_entities.front(); }
    /// @brief 返回末个实体（调用方保证非空）
    DmEntity* last() const { return m_entities.back(); }
    /// @brief 查找实体索引（未找到返回 -1）
    int findEntity(const DmEntity* entity) const;

    /// @brief 只读访问底层实体指针列表
    const std::vector<DmEntity*>& entities() const noexcept { return m_entities; }

    std::vector<DmEntity*>::const_iterator begin() const noexcept { return m_entities.begin(); }
    std::vector<DmEntity*>::const_iterator end() const noexcept { return m_entities.end(); }
    std::vector<DmEntity*>::iterator begin() noexcept { return m_entities.begin(); }
    std::vector<DmEntity*>::iterator end() noexcept { return m_entities.end(); }

    /// @brief 获取 3D 轴对齐包围盒
    const GeBox3d& boundingBox() const noexcept { return m_bounds; }
    /// @brief 重置包围盒为空
    void resetBorders();
    /// @brief 将指定实体的包围盒并入组包围盒
    void adjustBorders(DmEntity* entity);
    /// @brief 根据所有可见且图层未冻结的实体重新合并包围盒
    void adjustBorders();
    /// @brief 重新计算可见且图层未冻结实体的包围盒（空盒归一化到原点）
    void calculateBorders();
    /// @brief 强制重新计算全部实体（含隐藏）的包围盒（空盒归一化到原点）
    void forcedCalculateBorders();

    /// @brief 获取最小角点（空盒返回 DM_MAXDOUBLE）
    GePoint3d getMin() const;
    /// @brief 获取最大角点（空盒返回 DM_MINDOUBLE）
    GePoint3d getMax() const;
    /// @brief 获取包围盒宽高
    GeVector3d getWidthHeight() const;

    /// @brief 更新所有子实体并重算包围盒
    void update();
    /// @brief 批量设置子实体自身可见性
    void setVisible(bool v);

    /// @brief 按 4×4 仿射矩阵变换所有子实体
    bool transformBy(const GeMatrix3d& xform);
    /// @brief 平移所有子实体
    void move(const GeVector3d& offset);
    /// @brief 绕指定中心逆时针旋转指定弧度角
    void rotateAngle(const GePoint3d& center, double angle);
    /// @brief 绕指定中心按方向向量旋转
    void rotate(const GePoint3d& center, const GeVector3d& angleVector);
    /// @brief 以指定中心按各轴因子缩放
    void scale(const GePoint3d& center, const GeVector3d& factor);
    /// @brief 以指定中心等比缩放
    void scale(const GePoint3d& center, double factor);
    /// @brief 以原点为中心按各轴因子缩放
    void scale(const GeVector3d& factor);
    /// @brief 关于过两点的直线镜像
    void mirror(const GePoint3d& axisPoint1, const GePoint3d& axisPoint2);
    /// @brief 拖拽所有子实体靠近 ref 的夹点
    void moveRef(const GePoint3d& ref, const GeVector3d& offset);

    /// @brief 将组内实体逐个改归目标文档
    void transferTo(DmDocumentTransfer& transfer);

    /// @brief 计算可见曲线子实体的总长度（含非曲线可见实体返回 -1.0）
    double getLength() const;
    /// @brief 获取离 coord 最近的实体及距离
    DmEntity* getNearestEntity(const GePoint3d& coord, double* dist = nullptr,
                               DM::ResolveLevel level = DM::ResolveAll) const;
    /// @brief 获取点到组内最近可见实体的距离
    double getDistanceToPoint(const GePoint3d& coord, DmEntity** entity = nullptr,
                              DM::ResolveLevel level = DM::ResolveNone) const;
    /// @brief 获取组内实体上的最近点
    std::optional<GePoint3d> getNearestPointOnEntity(const GePoint3d& coord, bool onEntity = true,
                                                     double* dist = nullptr, DmEntity** entity = nullptr) const;
    /// @brief 获取组内最近的端点
    std::optional<GePoint3d> getNearestEndpoint(const GePoint3d& coord, double* dist = nullptr) const;
    /// @brief 获取组内最近的中心点
    std::optional<GePoint3d> getNearestCenter(const GePoint3d& coord, double* dist = nullptr) const;
    /// @brief 获取组内最近的中点
    std::optional<GePoint3d> getNearestMiddle(const GePoint3d& coord, double* dist = nullptr, int middlePoints = 1) const;
    /// @brief 获取组内最近的参考点（夹点）
    std::optional<GePoint3d> getNearestRef(const GePoint3d& coord, double* dist = nullptr) const;

    // ---- IGiDrawable ----
    /// @brief 组合容器本身不携带公共图元属性
    void setAttributes(IGiSubEntityTraits&) const override {}
    /// @brief 经 GI 逐个绘制组内实体
    void worldDraw(IGiWorldDraw& wd) const override;

private:
    /// @brief 将无效或越界包围盒归一化为原点
    void normalizeCalculatedBounds();

    std::vector<DmEntity*> m_entities;  ///< 子实体指针集合
    bool m_owner = true;                ///< 是否持有并释放子实体
    GeBox3d m_bounds;                   ///< 组内实体的 3D 轴对齐包围盒
};

using DmEntityGroupPtr = std::shared_ptr<DmEntityGroup>;

#endif // DMENTITYGROUP_H
