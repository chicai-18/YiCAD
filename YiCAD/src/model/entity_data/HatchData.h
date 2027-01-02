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

/// @file HatchData.h
/// @brief 填充数据结构类（纯值类型，含 OCS 法向/高程）

#ifndef HATCHDATA_H
#define HATCHDATA_H

#include <string>

#include "DmEntityEnums.h"
#include "DmPattern.h"
#include "DmRegion.h"
#include "DmVector.h"
#include "GeVector3d.h"

/// @brief 填充数据结构（平面 OCS 实体）
class HatchData
{
public:
    /// @brief 默认构造函数
    HatchData();

    /// @brief 带图案参数的构造函数
    HatchData(bool solid, double scale, double angle, DmPattern* pattern);

    /// @brief 带图案名称的构造函数
    HatchData(bool solid, double scale, double angle, const std::wstring& pattern);

    /// @brief 带实心标志和图案名称的构造函数
    HatchData(bool solid, const std::wstring& pattern);

    /// @brief 获取填充边界
    DmRegionPtr getBoundary() const;
    /// @brief 设置填充边界
    void setBoundary(DmRegionPtr b);

    /// @brief 获取图案名称
    std::wstring getPatternName() const;
    /// @brief 设置图案名称
    void setPatternName(const std::wstring& patternName);

    /// @brief 获取图案角度（弧度）
    double getPatternAngle() const;
    /// @brief 设置图案角度（弧度）
    void setPatternAngle(const double& angle);

    /// @brief 获取图案缩放（必须大于 0）
    double getPatternScale() const;
    /// @brief 设置图案缩放（必须大于 0）
    void setPatternScale(const double& scale);

    /// @brief 判断是否为实体填充
    bool isSolid() const;
    /// @brief 设置是否为实体填充
    void setIsSolid(const bool& solid);

    /// @brief 获取填充环数量
    int getLoops();

    /// @brief 获取填充图案
    DmPattern getPattern() const;
    /// @brief 设置填充图案
    void setPattern(const DmPattern& pattern);

    /// @brief 获取平面单位法向量
    const GeVector3d& normal() const noexcept { return m_normal; }
    /// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
    void setNormal(const GeVector3d& n) noexcept;

    /// @brief 获取平面高程
    double elevation() const noexcept { return m_elevation; }
    /// @brief 设置平面高程
    void setElevation(double elev) noexcept { m_elevation = elev; }

private:
    bool         m_solid = false;                 ///< 是否为实体填充
    DmRegionPtr  m_boundary;                      ///< 边界（含孔洞）
    double       m_dAngle = 0.0;                  ///< 填充角度
    double       m_dScale = 1.0;                  ///< 填充缩放（必须大于 0）
    DmPatternPtr m_pPattern;                      ///< 填充图案
    GeVector3d   m_normal = GeVector3d::kZAxis;   ///< 平面单位法向量（DXF 210）
    double       m_elevation = 0.0;               ///< 平面高程
};

#endif // HATCHDATA_H
