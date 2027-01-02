/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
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

/// @file GeVectorSolutions.h
/// @brief 3D 纯值多解点集类型（替代 DmVectorSolutions，无虚表、无元素 valid 标志）

#ifndef GEVECTORSOLUTIONS_H
#define GEVECTORSOLUTIONS_H

#include <cstddef>
#include <initializer_list>
#include <iosfwd>
#include <optional>
#include <type_traits>
#include <vector>

#include "GePoint3d.h"
#include "GeVector3d.h"

class GeMatrix3d;

/// @brief 多解 3D 点集值类型（常用于求交、切点、参考点返回）
class GeVectorSolutions
{
public:
    using value_type = GePoint3d;

    /// @brief 默认构造空解集
    GeVectorSolutions() = default;

    /// @brief 由点向量构造
    GeVectorSolutions(const std::vector<GePoint3d>& points);

    /// @brief 由移动点向量构造
    GeVectorSolutions(std::vector<GePoint3d>&& points) noexcept;

    /// @brief 由初始化列表构造
    GeVectorSolutions(std::initializer_list<GePoint3d> init);

    /// @brief 预分配指定数量元素（初始化为原点）
    explicit GeVectorSolutions(int count);

    ~GeVectorSolutions() = default;

    /// @brief 重新分配指定数量元素并置为原点
    void alloc(std::size_t count);

    /// @brief 清空解集并重置相切标记
    void clear() noexcept;

    /// @brief 预留容量
    void reserve(std::size_t capacity);

    /// @brief 调整元素数量
    void resize(std::size_t n);

    /// @brief 元素数量
    std::size_t size() const noexcept { return m_points.size(); }

    /// @brief 元素数量（兼容命名）
    std::size_t getNumber() const noexcept { return m_points.size(); }

    /// @brief 是否为空
    bool empty() const noexcept { return m_points.empty(); }

    /// @brief 是否存在至少一个有效解（本类型仅存有效点，等价于 !empty()）
    bool hasValid() const noexcept { return !m_points.empty(); }

    /// @brief 越界安全读取指定索引元素；越界返回 std::nullopt
    std::optional<GePoint3d> get(std::size_t i) const noexcept;

    /// @brief 常量引用访问
    const GePoint3d& at(std::size_t i) const { return m_points.at(i); }

    /// @brief 下标访问（常量）
    const GePoint3d& operator[](std::size_t i) const { return m_points[i]; }

    /// @brief 下标访问（可写）
    GePoint3d& operator[](std::size_t i) { return m_points[i]; }

    /// @brief 设置指定索引处的点（若超出范围则自动扩容）
    void set(std::size_t i, const GePoint3d& pt);

    /// @brief 追加单个点
    void push_back(const GePoint3d& pt);

    /// @brief 追加另一解集中的全部点
    GeVectorSolutions& push_back(const GeVectorSolutions& other);

    /// @brief 按索引删除元素
    void removeAt(std::size_t i);

    /// @brief 设置相切标记
    void setTangent(bool tangent) noexcept { m_tangent = tangent; }

    /// @brief 是否为相切解
    bool isTangent() const noexcept { return m_tangent; }

    /// @brief 查找离 coord 最近的解；空集返回 std::nullopt（dist 写为 DM_MAXDOUBLE）
    std::optional<GePoint3d> getClosest(const GePoint3d& coord,
                                        double* dist = nullptr,
                                        std::size_t* index = nullptr) const noexcept;

    /// @brief 计算离 coord 的最近距离；空集返回 DM_MAXDOUBLE
    /// @param coord 查询点
    /// @param counts 若 >= 0 则仅检查前 counts 个元素
    double getClosestDistance(const GePoint3d& coord, int counts = -1) const noexcept;

    /// @brief 只读访问底层点集合
    const std::vector<GePoint3d>& points() const noexcept { return m_points; }

    /// @brief 只读访问底层点集合（兼容命名）
    const std::vector<GePoint3d>& getVector() const noexcept { return m_points; }

    std::vector<GePoint3d>::const_iterator begin() const noexcept { return m_points.begin(); }
    std::vector<GePoint3d>::const_iterator end() const noexcept { return m_points.end(); }
    std::vector<GePoint3d>::iterator begin() noexcept { return m_points.begin(); }
    std::vector<GePoint3d>::iterator end() noexcept { return m_points.end(); }

    /// @brief 原地应用 4×4 仿射变换
    void transformBy(const GeMatrix3d& xform) noexcept;

    /// @brief 原地平移
    void move(const GeVector3d& offset) noexcept;

    /// @brief 绕 center 沿 Z 轴逆时针旋转 angleRad 弧度
    void rotate(double angleRad, const GePoint3d& center = GePoint3d::kOrigin) noexcept;

    /// @brief 绕 center 沿 Z 轴逆时针旋转 angleRad 弧度（中心在前重载）
    void rotate(const GePoint3d& center, double angleRad) noexcept { rotate(angleRad, center); }

    /// @brief 绕 center 按方向向量方位角逆时针旋转
    void rotate(const GePoint3d& center, const GeVector3d& angleVector) noexcept;

    /// @brief 以 center 为中心按各轴因子缩放
    void scale(const GePoint3d& center, const GeVector3d& factor) noexcept;

    /// @brief 以原点为中心按各轴因子缩放
    void scale(const GeVector3d& factor) noexcept;

    /// @brief 使用 KD 树去除距离小于 tol 的重复点
    void distinct(double tol = 1.0e-4);

    /// @brief 交换 x/y 分量并保留 z 分量与相切标记
    GeVectorSolutions flipXY() const;

    bool operator==(const GeVectorSolutions&) const noexcept = default;

    friend std::ostream& operator<<(std::ostream& os, const GeVectorSolutions& s);

private:
    std::vector<GePoint3d> m_points;  ///< 解点列表
    bool m_tangent = false;           ///< 是否为相切解
};

static_assert(!std::is_polymorphic_v<GeVectorSolutions>);

#endif // GEVECTORSOLUTIONS_H
