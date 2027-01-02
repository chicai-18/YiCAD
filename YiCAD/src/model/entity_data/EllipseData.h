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

/// @file EllipseData.h
/// @brief 椭圆/椭圆弧数据结构类（纯值类型，内部采用 Ge* 与 OCS 法向/高程）

#ifndef ELLIPSEDATA_H
#define ELLIPSEDATA_H

#include "DmVector.h"
#include "GeEllipse3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

/// @brief 椭圆/椭圆弧数据结构（平面 OCS 实体）
class EllipseData
{
public:
    /// @brief 默认构造函数
    EllipseData() = default;

    /// @brief 由 Ge* 参数构造
    EllipseData(const GePoint3d& center,
                const GeVector3d& majorVec,
                const GeVector3d& normal,
                double ratio,
                bool isClosed,
                double startParam,
                double endParam,
                double elevation = 0.0) noexcept;

    /// @brief 由 DmVector 构造（临时桥接，供 S12A/S12B 清理）
    EllipseData(const DmVector& center,
                const DmVector& major,
                const DmVector& normal,
                const double& ratio,
                const bool& isClosed,
                const double& startParam,
                const double& endParam) noexcept;

    /// @brief 获取中心（GePoint3d）
    const GePoint3d& center() const noexcept { return m_center; }
    /// @brief 设置中心（GePoint3d）
    void setCenter(const GePoint3d& pt) noexcept { m_center = pt; }

    /// @brief 获取长轴向量（相对于中心，长度为长半轴 a）
    const GeVector3d& majorVector() const noexcept { return m_majorVec; }
    /// @brief 设置长轴向量
    void setMajorVector(const GeVector3d& vec) noexcept { m_majorVec = vec; }

    /// @brief 获取短长轴比
    double ratio() const noexcept { return m_ratio; }
    /// @brief 设置短长轴比
    void setRatio(double r) noexcept { m_ratio = r; }

    /// @brief 获取是否闭合
    bool isClosed() const noexcept { return m_isClosed; }
    /// @brief 设置是否闭合
    void setClosed(bool closed) noexcept { m_isClosed = closed; }

    /// @brief 获取起始参数
    double startParam() const noexcept { return m_startParam; }
    /// @brief 设置起始参数
    void setStartParam(double param) noexcept { m_startParam = param; }

    /// @brief 获取终止参数
    double endParam() const noexcept { return m_endParam; }
    /// @brief 设置终止参数
    void setEndParam(double param) noexcept { m_endParam = param; }

    /// @brief 获取平面单位法向量
    const GeVector3d& normal() const noexcept { return m_normal; }
    /// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
    void setNormal(const GeVector3d& n) noexcept;

    /// @brief 获取平面高程
    double elevation() const noexcept { return m_elevation; }
    /// @brief 设置平面高程
    void setElevation(double elev) noexcept { m_elevation = elev; }

    /// @brief 转换为纯数学 3D 椭圆
    GeEllipse3d toGeEllipse3d() const noexcept;

    /// @brief 获取起始参数（兼容命名）
    double getStartParam() const noexcept { return m_startParam; }

    /// @brief 获取终止参数（兼容命名）
    double getEndParam() const noexcept { return m_endParam; }

    /// @brief 获取椭圆中心（DmVector 桥接）
    DmVector getCenter() const noexcept;
    /// @brief 设置椭圆中心（DmVector 桥接）
    void setCenter(const DmVector& pt) noexcept;

    /// @brief 获取长轴向量（DmVector 桥接）
    DmVector getMajorP() const noexcept;
    /// @brief 设置长轴向量（DmVector 桥接）
    void setMajorP(const DmVector& vec) noexcept;

    /// @brief 获取短长轴比（兼容命名）
    double getRatio() const noexcept { return m_ratio; }

    /// @brief 获取是否闭合（兼容命名）
    bool getIsClosed() const noexcept { return m_isClosed; }
    /// @brief 设置是否闭合（兼容命名）
    void setIsClosed(const bool& isClosed) noexcept { m_isClosed = isClosed; }

    /// @brief 获取法向量（DmVector 桥接）
    DmVector getNormal() const noexcept;
    /// @brief 设置法向量（DmVector 桥接）
    void setNormal(const DmVector& normal) noexcept;

private:
    double     m_startParam = 0.0;              ///< 椭圆弧起始参数
    double     m_endParam = 0.0;                ///< 椭圆弧终止参数
    GePoint3d  m_center = GePoint3d::origin();  ///< 中心
    GeVector3d m_majorVec = GeVector3d::zero(); ///< 长轴向量（相对于中心，长度为 a）
    double     m_ratio = 0.0;                   ///< 短轴与长轴比率
    GeVector3d m_normal = GeVector3d::kZAxis;   ///< 平面单位法向量（DXF 210）
    double     m_elevation = 0.0;               ///< 平面高程
    bool       m_isClosed = false;              ///< 是否闭合
};

#endif // ELLIPSEDATA_H
