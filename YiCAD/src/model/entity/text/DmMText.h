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

/// @file DmMText.h
/// @brief 多行文字纯数据库实体类（基于值成员 MTextData 与扁平只读 DmTextLayout）

#ifndef DMMTEXT_H
#define DMMTEXT_H

#include <memory>
#include <optional>
#include <vector>

#include <QString>

#include "DmEntity.h"
#include "DmTextLayout.h"
#include "MTextData.h"

class DmTextStyle;

/// @brief 多行文字纯数据库实体类（不包含富文本编辑 DOM）
class DmMText : public DmEntity
{
    TYPESYSTEM_HEADER();
public:
    /// @brief 默认构造函数
    explicit DmMText(DmEntity* parent = nullptr);

    /// @brief 带数据构造函数
    /// @param parent 父实体（保留签名兼容）
    /// @param d 多行文字数据
    DmMText(DmEntity* parent, const MTextData& d);

    /// @brief 拷贝构造函数（值拷贝 m_data 与 m_layout）
    DmMText(const DmMText& other);

    /// @brief 析构函数
    ~DmMText() override;

    /// @brief 获得多行文字数据副本
    MTextData getData() const;

    /// @brief 设置多行文字数据
    void setData(const MTextData& data);

    /// @brief 获得多行文字数据常量指针
    const MTextData* getDataConstPtr() const noexcept;

    /// @brief 获得只读扁平排版缓存
    const DmTextLayout& layout() const noexcept { return m_layout; }

    /// @brief 接收编辑器实时排好的预览布局，更新包围盒并递增修订号（避免重复序列化/解析）
    /// @param layout 外部已排版完成的布局缓存
    void applyPreviewLayout(DmTextLayout layout);

    /// @brief 克隆实体
    DmEntity* clone() const override;

    /// @brief 施加三维仿射变换并同步更新布局与数据
    bool transformBy(const GeMatrix3d& xform) override;

    /// @brief 分解为基本几何实体（SHX 笔画 / TTF 闭合轮廓 DmPolyline，零 DmSolid）
    void explode(std::vector<std::unique_ptr<DmEntity>>& out) const override;

    /// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
    void worldDraw(IGiWorldDraw& wd) const override;

    /// @brief 捕获多行文字纯内存备忘录（文字样式随 MTextData 以强类型 DmTypedId 保存）
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与多行文字备忘录原位交换状态并重建排版缓存
    void swapMemento(IDmMemento& memento) override;

    /// @brief 文字内容是否仅包含空白字符（不含非空白文本或堆叠节点）
    bool isEmptyText() const;

    bool isJustifyAlignHLeft() const;
    bool isJustifyAlignHCenter() const;
    bool isJustifyAlignHRight() const;
    bool isJustifyAlignVTop() const;
    bool isJustifyAlignVMid() const;
    bool isJustifyAlignVBottom() const;

    GePoint3d getPosition() const;
    void setPosition(const GePoint3d& pos);
    double getWidth() const;
    void setWidth(double width);
    /// @brief 计算排版实际占用宽度
    double calculateWidth() const;
    double getHeight() const;
    void setHeight(double height);
    /// @brief 计算排版实际占用高度
    double calculateHeight() const;
    double getCharHeight() const;
    void setCharHeight(double height);
    EMTextMode getJustification() const;
    void setJustification(EMTextMode justification);
    DmTypedId<DmTextStyle> textStyleId() const noexcept;
    void setTextStyleId(DmTypedId<DmTextStyle> styleId);
    DmTextStyle* textStyle() const;
    DmTextStyle* getTextStyle() const;
    void setTextStyle(DmTextStyle* style);
    double getLineSpacingFactor() const;
    void setLineSpacingFactor(double factor);
    double getAngle() const;
    void setAngle(double angle);
    double getLineSpace() const;
    void setLineSpace(double lineSpace);
    QString getContent() const;
    void setContent(const QString& content);
    void setStyle(DmTextStyle* pStyle);
    DmTextStyle* getStyle() const;

    /// @brief 清空排版缓存
    void clear();

    void calculateBorders() override;
    double getDistanceToPoint(const GePoint3d& coord, DmEntity** entity = nullptr,
        DM::ResolveLevel level = DM::ResolveNone) const override;
    std::optional<GePoint3d> getNearestEndpoint(const GePoint3d& coord, double* dist = nullptr) const override;
    std::optional<GePoint3d> getNearestPointOnEntity(const GePoint3d& coord, bool onEntity = true,
        double* dist = nullptr, DmEntity** entity = nullptr) const override;
    std::optional<GePoint3d> getNearestCenter(const GePoint3d& coord, double* dist = nullptr) const override;
    std::optional<GePoint3d> getNearestMiddle(const GePoint3d& coord, double* dist = nullptr,
        int middlePoints = 1) const override;

    /// @brief 按当前数据与文字样式重新排版
    void update() override;

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;
    void postLoadFinalize() override;

protected:
    /// @brief 文字样式换成目标文档的
    void transferReferences(DmDocumentTransfer& transfer) override;

    MTextData    m_data;   ///< 多行文字数据（值成员）
    DmTextLayout m_layout; ///< 扁平只读排版缓存（含包围盒、使用宽高、零分配拾取）
};

#endif // DMMTEXT_H
