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


/// @file DmPen.h
/// @brief 画笔类，封装颜色、线宽、线型等绘制属性

#ifndef DMPEN_H
#define DMPEN_H

#include <type_traits>
#include "Datamodel.h"
#include "DmColor.h"
#include "DmLineType.h"
#include "DmObjectId.h"
#include "HashCombine.h"

/// @brief 画笔类（纯值类型），存储线宽、线型强类型 ID、颜色与有效性标记
class DmPen
{
public:
    /// @brief 创建默认画笔（黑色、空线型 ID、线宽0、有效）
    DmPen() noexcept;

    /// @brief 创建指定属性的有效画笔（强类型线型 ID）
    /// @param c 颜色
    /// @param w 线宽
    /// @param lineTypeId 线型强类型 ID（为空表示未指定或 GI 随块）
    DmPen(const DmColor& c, DM::LineWidth w, DmTypedId<DmLineType> lineTypeId = {}) noexcept;

    /// @brief 创建指定属性的有效画笔（指针便捷重载）
    /// @param c 颜色
    /// @param w 线宽
    /// @param t 线型指针
    DmPen(const DmColor& c, DM::LineWidth w, DmLineType* t) noexcept;

    /// @brief 创建无效画笔（无文档时用于表示颜色、线宽、线型全部继承自外层）
    static DmPen invalid() noexcept;

    /// @brief 获取线型强类型 ID
    /// @return 线型强类型 ID
    DmTypedId<DmLineType> lineTypeId() const noexcept;

    /// @brief 设置线型强类型 ID
    /// @param id 线型强类型 ID
    void setLineTypeId(DmTypedId<DmLineType> id) noexcept;

    /// @brief 获取线型指针（纯只读解引用）
    /// @return 线型指针；为空或已删除返回 nullptr
    DmLineType* getLineType() const;

    /// @brief 设置线型指针（内部提取其强类型 ID）
    /// @param t 线型指针
    void setLineType(DmLineType* t) noexcept;

    /// @brief 获取线宽
    /// @return 线宽枚举值
    DM::LineWidth getWidth() const;

    /// @brief 设置线宽
    /// @param w 线宽枚举值
    void setWidth(DM::LineWidth w);

    /// @brief 获取颜色
    /// @return 颜色常量引用
    const DmColor& getColor() const;

    /// @brief 设置颜色
    /// @param c 颜色
    void setColor(const DmColor& c);

    /// @brief 计算颜色哈希值
    /// @return 哈希值
    size_t hashColor() const;

    /// @brief 判断画笔是否有效
    /// @return 有效返回 true
    bool isValid() const noexcept;

    /// @brief 设置画笔有效性
    /// @param valid 有效为 true，无效为 false
    void setValid(bool valid) noexcept;

    bool operator==(const DmPen& p) const;
    bool operator!=(const DmPen& p) const;

protected:
    DM::LineWidth width = DM::Width00;        ///< 线宽
    DmColor color;                            ///< 颜色
    DmTypedId<DmLineType> m_lineTypeId;       ///< 线型强类型 ID
    bool m_valid = true;                      ///< 画笔有效性标记
};

static_assert(!std::is_polymorphic_v<DmPen>);
static_assert(std::is_trivially_copyable_v<DmPen>);

inline bool DmPen::operator==(const DmPen& p) const
{
    return (m_valid == p.m_valid && m_lineTypeId == p.m_lineTypeId && width == p.width && color == p.color);
}

inline bool DmPen::operator!=(const DmPen& p) const
{
    return !(*this == p);
}

inline DmTypedId<DmLineType> DmPen::lineTypeId() const noexcept
{
    return m_lineTypeId;
}

inline void DmPen::setLineTypeId(DmTypedId<DmLineType> id) noexcept
{
    m_lineTypeId = id;
}

inline DmLineType* DmPen::getLineType() const
{
    return m_lineTypeId.get();
}

inline void DmPen::setLineType(DmLineType* t) noexcept
{
    m_lineTypeId = t ? DmTypedId<DmLineType>(t->getId()) : DmTypedId<DmLineType>{};
}

inline DM::LineWidth DmPen::getWidth() const
{
    return width;
}

inline void DmPen::setWidth(DM::LineWidth w)
{
    width = w;
}

inline const DmColor& DmPen::getColor() const
{
    return color;
}

inline void DmPen::setColor(const DmColor& c)
{
    color = c;
}

inline bool DmPen::isValid() const noexcept
{
    return m_valid;
}

inline void DmPen::setValid(bool valid) noexcept
{
    m_valid = valid;
}

inline size_t DmPen::hashColor() const
{
    return std::hash<DmColor>()(color);
}

MAKE_HASHABLE(DmPen, t.isValid(), t.lineTypeId(), t.getWidth(), t.hashColor());

#endif
