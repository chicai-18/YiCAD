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


/// @file DmCharTemplate.h
/// @brief 字形模板类（仅实现 IGiDrawable，已脱离 DmEntity/DmObject）

#ifndef DMCHARTEMPLATE_H
#define DMCHARTEMPLATE_H

#include <memory>
#include <vector>

#include <QString>

#include "GeBox3d.h"
#include "GeMatrix3d.h"
#include "GePoint3d.h"
#include "GeTriangle3d.h"
#include "GeVector3d.h"
#include "IGiDrawable.h"

class DmChar;
class DmCharTemplateList;
class DmEntity;
class DmFont;
class GiTransform;

/// @brief 代表一个文字字符的字形模板（由 DmCharTemplateList 独占持有）
class DmCharTemplate : public IGiDrawable
{
public:
    /// @brief 构造字形模板（仅记录所属列表指针，不再在构造函数内自注册）
    /// @param name 字形代表的字符名称
    /// @param owner 字形模板所在列表（非拥有，可为空）
    explicit DmCharTemplate(const QString& name, DmCharTemplateList* owner = nullptr);

    DmCharTemplate(const DmCharTemplate&) = delete;
    DmCharTemplate& operator=(const DmCharTemplate&) = delete;

    /// @brief 析构函数
    ~DmCharTemplate() override;

    /// @brief 根据宽度系数、倾斜角度生成字符排版实例
    /// @param widthFactor 宽度系数
    /// @param slashAngle 倾斜角度（弧度）
    /// @return 独占所有权的字符排版实例，父指针为空
    std::unique_ptr<DmChar> generateChar(double widthFactor, double slashAngle);

    /// @brief 获得宽高比
    /// @return 文字宽高比
    double getWHFactor() const;

    /// @brief 设置宽高比
    /// @param factor 宽高比
    void setWHFactor(double factor);

    /// @brief 获得文字的真实高度
    /// @return 文字高度
    double getHeight() const;

    /// @brief 设置文字高度
    /// @param height 文字高度
    void setHeight(double height);

    /// @brief 获得基线以上高度比例
    /// @return 基线以上高度与 m_dHeight 的比值
    double getAscenderFactor() const;

    /// @brief 设置基线以上高度比例
    /// @param ascenderFactor 基线以上高度因子
    void setAscenderFactor(double ascenderFactor);

    /// @brief 获得文字模板所在的列表
    /// @return 模板列表指针
    DmCharTemplateList* getOwner() const;

    /// @brief 设置文字模板所在的列表
    /// @param owner 模板列表指针
    void setOwner(DmCharTemplateList* owner);

    /// @brief 获得文字模板名称
    /// @return 文字模板名称
    QString getName() const;

    /// @brief 移入一条模板笔画实体（独占所有权）
    /// @param stroke 笔画实体
    void addStroke(std::unique_ptr<DmEntity> stroke);

    /// @brief 追加三角化字形填充面（如 TrueType 字形轮廓）
    /// @param triangles 三角形列表
    void addTriangles(std::vector<GeTriangle3d> triangles);

    /// @brief 只读访问模板原始笔画实体列表（供 DmChar 惰性物化笔画）
    /// @return 模板原始笔画实体列表常量引用
    const std::vector<std::unique_ptr<DmEntity>>& strokeEntities() const noexcept { return m_strokes; }

    /// @brief 只读访问模板三角化填充面列表
    const std::vector<GeTriangle3d>& triangles() const noexcept { return m_triangles; }

    /// @brief 判断是否为空
    /// @return 如果无笔画且无填充三角形返回 true
    bool isEmpty() const noexcept;

    /// @brief 计算模板局部 3D 包围盒及凸包/圆/圆弧缓存
    void calculateBorders();

    /// @brief 获取模板局部 3D 轴对齐包围盒
    const GeBox3d& boundingBox() const noexcept { return m_bounds; }

    /// @brief 获取局部包围盒最小角点（空盒返回 DM_MAXDOUBLE）
    GePoint3d getMin() const;

    /// @brief 获取局部包围盒最大角点（空盒返回 DM_MINDOUBLE）
    GePoint3d getMax() const;

    /// @brief 获取局部包围盒宽高
    GeVector3d getWidthHeight() const;

    /// @brief 按给定字形变换精确合并模板几何的包围盒（轴对齐走 O(1) 快速路径，旋转/切变用缓存凸包与圆弧极值）
    /// @param xf 字形模板坐标系到当前字符坐标系的仿射变换
    /// @param ioBounds 输出包围盒（原地合并）
    void expandTransformedBounds(const GiTransform& xf, GeBox3d& ioBounds) const;

    /// @brief 按 4×4 仿射矩阵变换模板笔画与填充三角形
    bool transformBy(const GeMatrix3d& xform);

    /// @brief 以指定中心按各轴因子缩放模板
    void scale(const GePoint3d& center, const GeVector3d& factor);

    /// @brief 设置字形图元属性（ByBlock 颜色、Width00 线宽、空线型与空图层，与脱离 DmEntity 前一致）
    void setAttributes(IGiSubEntityTraits& traits) const override;

    /// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
    void worldDraw(IGiWorldDraw& wd) const override;

private:
    double m_dWidthHeightFactor;             ///< 文字宽高比。文字宽度与真实高度的比值，可能等于 0
    double m_dHeight;                        ///< 文字的真实高度（去掉留白）。以字母 "A" 高度等于 1 作为基准
    double m_dAscenderFactor;                ///< 基线以上（非留白）高度与 m_dHeight 的比值
    DmCharTemplateList* m_charTemplateList;  ///< 文字模板所在的列表（非拥有）
    QString m_name;                          ///< 文字字符

    /// @brief 缓存的圆包围信息（模板局部坐标）
    struct CircleBounds
    {
        GePoint3d center;
        double radius = 0.0;
    };

    /// @brief 缓存的圆弧包围信息（模板局部坐标，逆时针标准化角度）
    struct ArcBounds
    {
        GePoint3d center;
        double radius = 0.0;
        double startAngle = 0.0;
        double endAngle = 0.0;
    };

    GeBox3d m_bounds;                                   ///< 模板局部 3D 包围盒
    std::vector<std::unique_ptr<DmEntity>> m_strokes;   ///< 模板笔画实体（如 SHX 多段线、圆）
    std::vector<GeTriangle3d> m_triangles;              ///< 字形填充三角形列表（TrueType 等）
    std::vector<GePoint3d> m_boundsHull;                ///< 模板笔画顶点/端点的二维凸包缓存
    std::vector<CircleBounds> m_boundsCircles;          ///< 模板圆笔画缓存
    std::vector<ArcBounds> m_boundsArcs;                ///< 模板多段线内圆弧段缓存
};

#endif
