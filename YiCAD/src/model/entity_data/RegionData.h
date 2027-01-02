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

/// @file RegionData.h
/// @brief 面域数据类（纯值类型，含 OCS 法向/高程）

#ifndef REGIONDATA_H
#define REGIONDATA_H

#include <vector>

#include "DmEntityContainer.h"
#include "GeVector3d.h"

/// @brief 面域数据结构（平面 OCS 实体）
class RegionData
{
public:
    RegionData();

    /// @brief 带边界和孔洞的构造函数
    RegionData(DmEntityContainerPtr boundary, const std::vector<DmEntityContainerPtr>& holes);

    /// @brief 获取面域边界
    DmEntityContainerPtr getBoundary() const;
    /// @brief 设置面域边界
    void setBoundary(DmEntityContainerPtr b);

    /// @brief 获取面域孔洞列表
    std::vector<DmEntityContainerPtr> getHoles() const;
    /// @brief 设置面域孔洞列表
    void setHoles(const std::vector<DmEntityContainerPtr>& holes);

    /// @brief 获取平面单位法向量
    const GeVector3d& normal() const noexcept { return m_normal; }
    /// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
    void setNormal(const GeVector3d& n) noexcept;

    /// @brief 获取平面高程
    double elevation() const noexcept { return m_elevation; }
    /// @brief 设置平面高程
    void setElevation(double elev) noexcept { m_elevation = elev; }

private:
    std::vector<DmEntityContainerPtr> m_holes;                      ///< 面域孔洞列表
    DmEntityContainerPtr              m_boundary;                   ///< 面域边界
    GeVector3d                        m_normal = GeVector3d::kZAxis; ///< 平面单位法向量（DXF 210）
    double                            m_elevation = 0.0;            ///< 平面高程
};

#endif // REGIONDATA_H
