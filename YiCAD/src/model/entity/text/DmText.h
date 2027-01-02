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


/// @file DmText.h
/// @brief 单行文字实体类，管理单行文字的字符

#ifndef DMTEXT_H
#define DMTEXT_H

#include "DmEntity.h"
#include "DmTextLayout.h"
#include "TextData.h"

class DmTextStyle;

/// @brief 单行文字实体类
class DmText : public DmEntity
{
    TYPESYSTEM_HEADER();
public:
    /// @brief 默认构造函数
    DmText();

    /// @brief 带数据构造函数
    /// @param parent 父实体
    /// @param d 文字数据
    DmText(DmEntity* parent, const TextData& d);

    /// @brief 拷贝构造函数
    DmText(const DmText& text);

    /// @brief 析构函数
    ~DmText() override;

    /// @brief 克隆
    DmEntity* clone() const override;

    /// @brief 获得只读排版缓存
    const DmTextLayout& layout() const noexcept { return m_layout; }


    /// @brief 获得文字数据
    TextData getData() const;

    /// @brief 获得文字数据常量指针
    const TextData* getDataConstPtr() const;

    /// @brief 更新文字实体
    void update() override;

    /// @brief 使用指定文字样式更新文字实体（供未入文档的样式预览使用）
    void updateWithStyle(DmTextStyle* style);

    /// @brief 获得位置
    GePoint3d getPosition() const;

    /// @brief 获得对齐点
    GePoint3d getAlignment() const;

    /// @brief 设置对齐点
    void setAlignment(const GePoint3d& pt);

    /// @brief 获得文字高度
    double getHeight() const;

    /// @brief 设置文字高度
    void setHeight(double h);

    /// @brief 获得垂直对齐方式
    ETextVertMode getVAlign() const;

    /// @brief 设置垂直对齐方式
    void setVAlign(ETextVertMode va);

    /// @brief 获得水平对齐方式
    ETextHorzMode getHAlign() const;

    /// @brief 设置水平对齐方式
    void setHAlign(ETextHorzMode ha);

    /// @brief 设置文字内容
    void setText(const QString& t);

    /// @brief 获得文字内容
    QString getText() const;

    /// @brief 设置文字样式强类型 ID
    void setTextStyleId(DmTypedId<DmTextStyle> styleId);

    /// @brief 获得文字样式强类型 ID
    DmTypedId<DmTextStyle> textStyleId() const noexcept;

    /// @brief 获得文字样式指针（便捷只读包装）
    DmTextStyle* textStyle() const;

    /// @brief 设置文字样式
    void setStyle(DmTextStyle* style);

    /// @brief 获得文字样式
    DmTextStyle* getStyle() const;

    /// @brief 设置旋转角度
    void setAngle(double a);

    /// @brief 获得旋转角度
    double getAngle() const;

    /// @brief 是否颠倒
    bool getUpsideDown() const;

    /// @brief 设置是否颠倒
    void setUpsideDown(const bool& upsideDown);

    /// @brief 是否反向
    bool getReverseDirection() const;

    /// @brief 设置是否反向
    void setReverseDirection(const bool& reverseDirection);

    /// @brief 获得宽度因子
    double getWidthFactor() const;

    /// @brief 设置宽度因子
    void setWidthFactor(const double& widthFactor);

    /// @brief 获得倾斜角度
    double getSlashAngle() const;

    /// @brief 设置倾斜角度
    void setSlashAngle(const double& slashAngle);

    /// @brief 获得已使用的文字宽度
    double getUsedTextWidth() const;

    /// @brief 获得已使用的文字高度
    double getUsedTextHeight() const;

    /// @brief 通过重写为DmEntity的方法来实现关键点拖拽
    virtual std::optional<GePoint3d> getNearestRef(const GePoint3d& coord, double* dist = nullptr) const override;
    virtual GeVectorSolutions getRefPoints() const override;

    void calculateBorders() override;
    double getDistanceToPoint(const GePoint3d& coord, DmEntity** entity = nullptr, DM::ResolveLevel level = DM::ResolveNone) const override;
    std::optional<GePoint3d> getNearestEndpoint(const GePoint3d& coord, double* dist = nullptr) const override;
    std::optional<GePoint3d> getNearestPointOnEntity(const GePoint3d& /*coord*/, bool onEntity = true, double* dist = nullptr, DmEntity** entity = nullptr) const override;
    std::optional<GePoint3d> getNearestCenter(const GePoint3d& coord, double* dist = nullptr) const override;
    std::optional<GePoint3d> getNearestMiddle(const GePoint3d& coord, double* dist = nullptr, int middlePoints = 1) const override;

    /// @brief 清空排版缓存
    void clear();

    bool transformBy(const GeMatrix3d& xform) override;
    virtual void moveRef(const GePoint3d& ref, const GeVector3d& offset) override;
    virtual bool hasEndpointsWithinWindow(const GePoint3d& v1, const GePoint3d& v2) override;

    /// @brief 将单行文字分解为笔画实体并追加到 out（所有权归调用方）
    void explode(std::vector<std::unique_ptr<DmEntity>>& out) const override;

    /// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
    void worldDraw(IGiWorldDraw& wd) const override;

    /// @brief 捕获单行文字纯内存备忘录（文字样式随 TextData 以强类型 DmTypedId 保存）
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与单行文字备忘录原位交换状态并重建字符
    void swapMemento(IDmMemento& memento) override;

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;
    void postLoadFinalize() override;

protected:
    /// @brief 捕获文字公共数据（供 DmText 及子类备忘录复用）
    void captureTextState(TextData& outData) const;

    /// @brief 与文字公共数据原位交换
    void swapTextState(TextData& stateData);

    /// @brief 文字样式换成目标文档的
    void transferReferences(DmDocumentTransfer& transfer) override;

    /// @brief 根据文字内容重新排版
    void addEntitiesOfText(const QString& text, DmTextStyle* overrideStyle = nullptr);

protected:
    TextData     m_data;    ///< 单行文字数据（值成员）
    DmTextLayout m_layout;  ///< 扁平只读排版缓存（含包围盒、使用宽高、零分配拾取）
};

#endif
