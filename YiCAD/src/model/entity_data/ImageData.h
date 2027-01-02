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

/// @file ImageData.h
/// @brief 图像数据结构类（纯值类型，内部采用 Ge* 与 OCS 法向/高程）

#ifndef IMAGEDATA_H
#define IMAGEDATA_H

#include <string>

#include "DmRect.h"
#include "DmVector.h"
#include "GeBox3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

/// @brief 图像数据结构（平面 OCS 实体）
class ImageData
{
public:
    /// @brief 默认构造函数
    ImageData() = default;

    /// @brief 带全部参数的构造函数（DmVector 桥接）
    ImageData(int handle,
              const DmVector& insertionPoint,
              const DmVector& uVector,
              const DmVector& vVector,
              const DmVector& size,
              const std::string& file,
              int brightness,
              int contrast,
              int fade,
              int perLine = 1,
              unsigned char* buf = nullptr);

    /// @brief 获取插入点（GePoint3d）
    const GePoint3d& insertionPoint() const noexcept { return m_insertionPoint; }
    /// @brief 设置插入点（GePoint3d）
    void setInsertionPoint(const GePoint3d& pt) noexcept { m_insertionPoint = pt; }

    /// @brief 获取 U 方向向量（GeVector3d）
    const GeVector3d& uVector() const noexcept { return m_uVector; }
    /// @brief 设置 U 方向向量（GeVector3d）
    void setUVector(const GeVector3d& vec) noexcept { m_uVector = vec; }

    /// @brief 获取 V 方向向量（GeVector3d）
    const GeVector3d& vVector() const noexcept { return m_vVector; }
    /// @brief 设置 V 方向向量（GeVector3d）
    void setVVector(const GeVector3d& vec) noexcept { m_vVector = vec; }

    /// @brief 获取图像尺寸（GeVector3d）
    const GeVector3d& size() const noexcept { return m_size; }
    /// @brief 设置图像尺寸（GeVector3d）
    void setSize(const GeVector3d& s) noexcept { m_size = s; }

    /// @brief 获取缩放向量（GeVector3d）
    const GeVector3d& scale() const noexcept { return m_scale; }
    /// @brief 设置缩放向量（GeVector3d）
    void setScale(const GeVector3d& s) noexcept { m_scale = s; }

    /// @brief 获取包围盒（GeBox3d）
    const GeBox3d& roundBox() const noexcept { return m_boundsBox; }
    /// @brief 设置包围盒（GeBox3d）
    void setRoundBox(const GeBox3d& box) noexcept { m_boundsBox = box; }

    /// @brief 获取平面单位法向量
    const GeVector3d& normal() const noexcept { return m_normal; }
    /// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
    void setNormal(const GeVector3d& n) noexcept;

    /// @brief 获取平面高程
    double elevation() const noexcept { return m_elevation; }
    /// @brief 设置平面高程
    void setElevation(double elev) noexcept { m_elevation = elev; }

    /// @brief 获取句柄
    int getHandle() const;
    /// @brief 设置句柄
    void setHandle(const int& handle);

    /// @brief 获取插入点（DmVector 桥接）
    DmVector getInsertionPoint() const;
    /// @brief 设置插入点（DmVector 桥接）
    void setInsertionPoint(const DmVector& pos);

    /// @brief 获取 U 方向向量（DmVector 桥接）
    DmVector getUVector() const;
    /// @brief 设置 U 方向向量（DmVector 桥接）
    void setUVector(const DmVector& vec);

    /// @brief 获取 V 方向向量（DmVector 桥接）
    DmVector getVVector() const;
    /// @brief 设置 V 方向向量（DmVector 桥接）
    void setVVector(const DmVector& vec);

    /// @brief 获取图像尺寸（DmVector 桥接）
    DmVector getSize() const;
    /// @brief 设置图像尺寸（DmVector 桥接）
    void setSize(const DmVector& size);

    /// @brief 获取文件路径
    std::string getPath() const;
    /// @brief 设置文件路径
    void setPath(const std::string& path);

    /// @brief 获取亮度（0-100）
    int getBrightness() const;
    /// @brief 设置亮度（0-100）
    void setBrightness(const int& bri);

    /// @brief 获取对比度（0-100）
    int getContrast() const;
    /// @brief 设置对比度（0-100）
    void setContrast(const int& contrast);

    /// @brief 获取褪色度（0-100）
    int getFade() const;
    /// @brief 设置褪色度（0-100）
    void setFade(const int& fade);

    /// @brief 获取包围矩形（DmRect 桥接）
    DmRect getRoundPoint() const;
    /// @brief 设置包围矩形（DmRect 桥接）
    void setRoundPoint(const DmRect& pt);

    /// @brief 获取缩放比例（DmVector 桥接）
    DmVector getScale() const;
    /// @brief 设置缩放比例（DmVector 桥接）
    void setScale(const DmVector& scale);

    /// @brief 获取每行字节数
    int getBytesPerLine();
    /// @brief 设置每行字节数
    void setBytesPerLine(const int& len);

    /// @brief 获取位图数据指针
    unsigned char* getbits();
    /// @brief 设置位图数据指针
    void setBits(unsigned char* bit);

private:
    int            m_iHandle = 0;                       ///< 图像句柄
    GePoint3d      m_insertionPoint = GePoint3d::origin(); ///< 插入点
    GeVector3d     m_uVector = GeVector3d::kXAxis;      ///< U 方向向量
    GeVector3d     m_vVector = GeVector3d::kYAxis;      ///< V 方向向量
    GeVector3d     m_size = GeVector3d(1.0, 1.0, 0.0);  ///< 图像尺寸
    std::string    m_strFilePath;                       ///< 文件路径
    int            m_iBrightness = 50;                  ///< 亮度
    int            m_iContrast = 50;                    ///< 对比度
    int            m_iFade = 0;                         ///< 褪色度
    int            m_length = 0;                        ///< 每行字节数（修复未初始化缺陷）
    GeBox3d        m_boundsBox;                         ///< 包围盒
    GeVector3d     m_scale = GeVector3d::zero();        ///< 缩放
    unsigned char* m_pFirst = nullptr;                  ///< 位图数据首指针（修复未初始化缺陷）
    GeVector3d     m_normal = GeVector3d::kZAxis;       ///< 平面单位法向量（DXF 210）
    double         m_elevation = 0.0;                   ///< 平面高程
};

#endif // IMAGEDATA_H
