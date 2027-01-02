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


/// @file DmChar.h
/// @brief 轻量文字字符排版节点类（已脱离 DmEntity/DmObject，无虚表）

#ifndef DMCHAR_H
#define DMCHAR_H

#include <memory>
#include <span>
#include <vector>

#include <QString>

#include "Datamodel.h"
#include "DmColor.h"
#include "DmObjectId.h"
#include "GeBox3d.h"
#include "GeMatrix3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"
#include "GiTransform.h"

class DmCharTemplate;
class DmDocument;
class DmEntity;
class DmLine;
class DmLineType;
class DmMTextLine;
class DmMTextParagraph;
class DmText;
class IGiFont;
class IGiSubEntityTraits;
class IGiWorldDraw;

/// @brief 单个字符的轻量局部样式覆盖值结构体（替代对 DmPen/DmLayer/DmEntity 的依赖）
struct DmCharStyle
{
    DmColor color = DmColor::byBlock();          ///< 字符颜色（ByLayer/ByBlock/RGB）
    DM::LineWidth lineWeight = DM::Width00;      ///< 字符线宽
    DmTypedId<DmLineType> lineTypeId{};          ///< 字符线型强类型 ID（空视为 ByBlock）
    double widthFactor = 1.0;                    ///< 宽度系数
    double slashAngle = 0.0;                     ///< 倾斜角度（弧度）
    double nominalHeight = 1.0;                  ///< 名义高度（UI 输入的高度）
    bool isBold = false;                         ///< 是否为粗体
    bool isItalic = false;                       ///< 是否为斜体

    /// @brief 判断两个字符的 GI 渲染属性是否一致（用于合并字形串）
    bool hasSameRenderTraits(const DmCharStyle& other) const noexcept
    {
        return color == other.color
            && lineWeight == other.lineWeight
            && lineTypeId == other.lineTypeId;
    }
};

/// @brief 代表一个文字字符排版节点（无基类、无虚表、纯内存布局节点）
class DmChar
{
public:
    /// @brief 构造字符排版节点
    /// @param charTempl 对应的字形模板（非拥有）
    /// @param ownerLine 所属多行文字行（非拥有，可为空）
    explicit DmChar(DmCharTemplate* charTempl, DmMTextLine* ownerLine = nullptr);

    DmChar(const DmChar&) = delete;
    DmChar& operator=(const DmChar&) = delete;

    /// @brief 析构函数
    ~DmChar();

    friend class DmCharTemplate;

    /// @brief 深拷贝字符排版节点（解除父节点绑定，不复制惰性字形笔画缓存）
    std::unique_ptr<DmChar> clone() const;

    /// @brief 获取所属多行文字行（非多行文字或未挂载时为 nullptr）
    DmMTextLine* ownerLine() const noexcept { return m_ownerLine; }
    /// @brief 设置所属多行文字行
    void setOwnerLine(DmMTextLine* line) noexcept { m_ownerLine = line; }
    /// @brief 获取所属多行文字段落（经 ownerLine 解析）
    DmMTextParagraph* ownerParagraph() const noexcept;
    /// @brief 获取所属单行文字（仅单行文字场景非空）
    DmText* ownerText() const noexcept { return m_ownerText; }
    /// @brief 设置所属单行文字
    void setOwnerText(DmText* text) noexcept { m_ownerText = text; }
    /// @brief 沿排版树向上解析所属文档
    DmDocument* ownerDocument() const noexcept;

    /// @brief 是否为空白符
    bool isWriteSpace() const;

    /// @brief 获取字符局部样式覆盖值结构体
    const DmCharStyle& style() const noexcept { return m_style; }
    /// @brief 设置字符局部样式覆盖值结构体
    void setStyle(const DmCharStyle& style) noexcept { m_style = style; }

    /// @brief 获取字符颜色
    DmColor color() const noexcept { return m_style.color; }
    /// @brief 设置字符颜色
    void setColor(const DmColor& c) noexcept { m_style.color = c; }

    /// @brief 获取字符线宽
    DM::LineWidth lineWeight() const noexcept { return m_style.lineWeight; }
    /// @brief 设置字符线宽
    void setLineWeight(DM::LineWidth w) noexcept { m_style.lineWeight = w; }

    /// @brief 获取字符线型强类型 ID
    DmTypedId<DmLineType> lineTypeId() const noexcept { return m_style.lineTypeId; }
    /// @brief 设置字符线型强类型 ID
    void setLineTypeId(DmTypedId<DmLineType> id) noexcept { m_style.lineTypeId = id; }

    QString getName() const;
    void setName(const QString& name);
    double getWidth() const;
    void setWidth(double width);
    double getHeight() const;
    void setHeight(double height);
    /// @brief 获得基线以上（非留白）高度
    double getAscender() const;
    /// @brief 获得基线以下（非留白）高度
    double getDescender() const;
    double getWidthFactor() const noexcept { return m_style.widthFactor; }
    void setWidthFactor(double widthFactor) noexcept { m_style.widthFactor = widthFactor; }
    double getSlashAngle() const noexcept { return m_style.slashAngle; }
    void setSlashAngle(double slashAngle) noexcept { m_style.slashAngle = slashAngle; }
    double getNominalHeight() const noexcept { return m_style.nominalHeight; }
    void setNominalHeight(double nominalHeight) noexcept { m_style.nominalHeight = nominalHeight; }
    GePoint3d getPosition() const;
    void setPosition(const GePoint3d& pos);

    bool hasOverline() const noexcept { return m_hasOverline; }
    DmLine* getOverline() const noexcept { return m_overline.get(); }
    void addOverline();
    void removeOverline();

    bool hasUnderline() const noexcept { return m_hasUnderline; }
    DmLine* getUnderline() const noexcept { return m_underline.get(); }
    void addUnderline();
    void removeUnderline();

    bool hasStrikethrough() const noexcept { return m_hasStrikethrough; }
    DmLine* getStrikethrough() const noexcept { return m_strikethrough.get(); }
    void addStrikethrough();
    void removeStrikethrough();

    bool isBold() const noexcept { return m_style.isBold; }
    void setBold(bool bold) noexcept { m_style.isBold = bold; }
    bool isItalic() const noexcept { return m_style.isItalic; }
    void setItalic(bool italic) noexcept { m_style.isItalic = italic; }

    /// @brief 重新计算字符 3D 包围盒
    void calculateBorders();
    /// @brief 获取字符 3D 轴对齐包围盒
    const GeBox3d& boundingBox() const noexcept { return m_bounds; }
    /// @brief 获取包围盒最小角点（空盒返回 DM_MAXDOUBLE）
    GePoint3d getMin() const;
    /// @brief 获取包围盒最大角点（空盒返回 DM_MINDOUBLE）
    GePoint3d getMax() const;

    /// @brief 计算文字到点的距离；在包围盒内计算最近距离，否则返回 DM_MAXDOUBLE
    double getDistanceToPoint(const GePoint3d& coord) const;

    /// @brief 按 4×4 仿射矩阵变换字符装饰线、度量与字形变换
    bool transformBy(const GeMatrix3d& xform);
    /// @brief 平移字符
    void move(const GeVector3d& offset);
    /// @brief 绕中心按方向向量旋转字符
    void rotate(const GePoint3d& center, const GeVector3d& angleVector);
    /// @brief 绕中心按各轴因子缩放字符
    void scale(const GePoint3d& center, const GeVector3d& factor);
    /// @brief 关于过两点的直线镜像字符
    void mirror(const GePoint3d& axisPoint1, const GePoint3d& axisPoint2);

    /// @brief 将字符笔画与装饰线分解为独立实体并追加到 out（所有权归调用方）
    void explode(std::vector<std::unique_ptr<DmEntity>>& out) const;

    /// @brief 从字形模板坐标系到本字符当前位置的变换
    const GiTransform& getGlyphTransform() const noexcept { return m_glyphTransform; }

    /// @brief 本字符的字形：模板所在的字体与字符码
    /// @return 没有模板、模板不属于某个字体、或名字不是单个字符时返回 false，这时笔画只能直接画
    bool getGlyph(const IGiFont*& font, char32_t& code) const;

    /// @brief 将本字符的渲染属性写入 GI traits
    void applyAttributes(IGiSubEntityTraits& traits) const;

    /// @brief 画一串字符：相邻且画笔属性、字体都相同的字符合成一个字形串，作为一次嵌套绘制
    /// @details 每串按首个字符的属性画（ByBlock 取调用方，即文字实体）；装饰线按各自的属性嵌套绘制。
    ///          单行文字、多行文字共用
    static void drawChars(IGiWorldDraw& wd, std::span<const DmChar* const> chars);

    DmCharTemplate* getCharTemplate() const noexcept { return m_pCharTemplate; }
    void setCharTemplate(DmCharTemplate* templ) noexcept { m_pCharTemplate = templ; }
    bool isNewLine() const;
    bool isSpace() const;
    bool isTab() const;
    void moveTo(const GePoint3d& newPos);

private:
    /// @brief 解析装饰线使用的线型 ID（优先取字符自身，空则尝试从所属文档取 Continuous）
    DmTypedId<DmLineType> resolveDecorationLineTypeId() const;
    /// @brief 释放已物化的字形笔画并重置标志
    void clearGlyphStrokes() const;
    /// @brief 按当前 m_glyphTransform 惰性生成字形笔画到 m_glyphStrokes
    void ensureGlyphStrokes() const;
    /// @brief 字形以外的笔画（没有字形时直接画）与装饰线
    void drawStrokes(IGiWorldDraw& wd, bool includeGlyphStrokes) const;

    QString m_name;                                             ///< 字符名
    DmCharTemplate* m_pCharTemplate = nullptr;                  ///< 文字对应的模板（非拥有）
    DmCharStyle m_style;                                        ///< 轻量局部样式覆盖
    double m_dHeight = 1.0;                                     ///< 不留白高度，同 DmCharTemplate
    double m_dWidth = 1.0;                                      ///< 宽度
    bool m_hasOverline = false;                                 ///< 是否有上划线
    bool m_hasUnderline = false;                                ///< 是否有下划线
    bool m_hasStrikethrough = false;                            ///< 是否有删除线
    GePoint3d m_pos = GePoint3d::kOrigin;                       ///< 文字所在的位置
    GeBox3d m_bounds;                                           ///< 字符 3D 轴对齐包围盒

    std::unique_ptr<DmLine> m_overline;                         ///< 上划线实体
    std::unique_ptr<DmLine> m_underline;                        ///< 下划线实体
    std::unique_ptr<DmLine> m_strikethrough;                    ///< 删除线实体

    DmMTextLine* m_ownerLine = nullptr;                         ///< 所属多行文字行（非拥有）
    DmText* m_ownerText = nullptr;                              ///< 所属单行文字（非拥有）

    mutable std::vector<std::unique_ptr<DmEntity>> m_glyphStrokes; ///< 惰性物化的字形笔画副本
    mutable bool m_strokesMaterialized = false;                 ///< m_glyphStrokes 是否已按当前 m_glyphTransform 生成
    GiTransform m_glyphTransform;                               ///< 字形模板坐标系到当前位置的变换
};

#endif //!DMCHAR_H
