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

/// @file ArcData.h
/// @brief 圆弧数据结构类（纯值类型，内部采用 GePoint3d 与 OCS 法向/高程）

#ifndef ARCDATA_H
#define ARCDATA_H

#include "DmVector.h"
#include "GeCircArc3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

/// @brief 圆弧数据结构（平面 OCS 实体）
class ArcData
{
public:
    /// @brief 默认构造函数
    ArcData() = default;

    /// @brief 由 GePoint3d 与 OCS 参数构造
    ArcData(const GePoint3d& center,
            const GeVector3d& normal,
            double radius,
            double startAngle,
            double endAngle,
            double elevation = 0.0) noexcept;

    /// @brief 由 DmVector 构造（临时桥接，供 S12A/S12B 清理）
    ArcData(const DmVector& center,
            const DmVector& normal,
            const double& radius,
            const double& startAngle,
            const double& endAngle) noexcept;

    /// @brief 获取圆心（GePoint3d）
    const GePoint3d& center() const noexcept { return m_center; }
    /// @brief 设置圆心（GePoint3d）
    void setCenter(const GePoint3d& pt) noexcept { m_center = pt; }

    /// @brief 获取半径
    double radius() const noexcept { return m_radius; }
    /// @brief 设置半径
    void setRadius(double r) noexcept { m_radius = r; }

    /// @brief 获取起始角（弧度，相对 OCS 任意轴 X 轴）
    double startAngle() const noexcept { return m_startAngle; }
    /// @brief 设置起始角
    void setStartAngle(double angle) noexcept { m_startAngle = angle; }

    /// @brief 获取终止角（弧度，相对 OCS 任意轴 X 轴）
    double endAngle() const noexcept { return m_endAngle; }
    /// @brief 设置终止角
    void setEndAngle(double angle) noexcept { m_endAngle = angle; }

    /// @brief 获取平面单位法向量
    const GeVector3d& normal() const noexcept { return m_normal; }
    /// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
    void setNormal(const GeVector3d& n) noexcept;

    /// @brief 获取平面高程
    double elevation() const noexcept { return m_elevation; }
    /// @brief 设置平面高程
    void setElevation(double elev) noexcept { m_elevation = elev; }

    /// @brief 转换为纯数学 3D 圆弧
    GeCircArc3d toGeCircArc3d() const noexcept;

    /// @brief 获取圆心（DmVector 桥接）
    DmVector getCenter() const noexcept;
    /// @brief 设置圆心（DmVector 桥接）
    void setCenter(const DmVector& center) noexcept;

    /// @brief 获取半径（兼容命名）
    double getRadius() const noexcept { return m_radius; }

    /// @brief 获取起始角度（兼容命名）
    double getStartAngle() const noexcept { return m_startAngle; }

    /// @brief 获取终止角度（兼容命名）
    double getEndAngle() const noexcept { return m_endAngle; }

    /// @brief 获取法向量（DmVector 桥接）
    DmVector getNormal() const noexcept;
    /// @brief 设置法向量（DmVector 桥接）
    void setNormal(const DmVector& normal) noexcept;

    /// @brief 判断圆弧数据是否有效
    bool isValid() const noexcept;

private:
    GePoint3d  m_center = GePoint3d::origin();  ///< 圆心
    double     m_radius = 0.0;                  ///< 半径
    double     m_startAngle = 0.0;              ///< 起始角度（弧度）
    double     m_endAngle = 0.0;                ///< 终止角度（弧度）
    GeVector3d m_normal = GeVector3d::kZAxis;   ///< 圆弧所在平面单位法向量（DXF 210）
    double     m_elevation = 0.0;               ///< 平面高程
};

#endif // ARCDATA_H
