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

/// @file TextData.h
/// @brief 单行文字数据类（纯值类型，内部采用 GePoint3d 与 OCS 法向/高程）

#ifndef TEXTDATA_H
#define TEXTDATA_H

#include <QString>

#include "DmColor.h"
#include "DmEntityEnums.h"
#include "DmObjectId.h"
#include "DmVector.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

class DmTextStyle;

/// @brief 单行文字数据（平面 OCS 实体）
class TextData
{
public:
    TextData();

    /// @brief 带参数的单行文字构造函数
    TextData(const DmVector& insertionPoint,
             double height,
             ETextVertMode valign,
             ETextHorzMode halign,
             const QString& text,
             DmTypedId<DmTextStyle> styleId,
             double angle,
             EUpdateMode updateMode = EUpdateMode::Update);
    TextData(const DmVector& insertionPoint,
             double height,
             ETextVertMode valign,
             ETextHorzMode halign,
             const QString& text,
             DmTextStyle* style,
             double angle,
             EUpdateMode updateMode = EUpdateMode::Update);

    /// @brief 获取定位点（GePoint3d）
    const GePoint3d& position() const noexcept { return m_position; }
    /// @brief 设置定位点（GePoint3d）
    void setPosition(const GePoint3d& pt) noexcept { m_position = pt; }

    /// @brief 获取对正点（GePoint3d）
    const GePoint3d& alignment() const noexcept { return m_alignment; }
    /// @brief 设置对正点（GePoint3d）
    void setAlignment(const GePoint3d& pt) noexcept { m_alignment = pt; }

    /// @brief 获取平面单位法向量
    const GeVector3d& normal() const noexcept { return m_normal; }
    /// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
    void setNormal(const GeVector3d& n) noexcept;

    /// @brief 获取平面高程
    double elevation() const noexcept { return m_elevation; }
    /// @brief 设置平面高程
    void setElevation(double elev) noexcept { m_elevation = elev; }

    /// @brief 获取文字内容
    QString getTextString() const;
    /// @brief 设置文字内容
    void setTextString(const QString& strTextString);

    /// @brief 获取文字样式强类型 ID
    DmTypedId<DmTextStyle> textStyleId() const noexcept;
    /// @brief 设置文字样式强类型 ID
    void setTextStyleId(DmTypedId<DmTextStyle> styleId) noexcept;

    /// @brief 获取文字样式
    DmTextStyle* getTextStyle() const;
    /// @brief 设置文字样式
    void setTextStyle(DmTextStyle* pStyle);

    /// @brief 获取旋转角度（弧度）
    double getAngle() const;
    /// @brief 设置旋转角度（弧度）
    void setAngle(const double& dAngle);

    /// @brief 获取定位点（DmVector 桥接）
    DmVector getPosition() const;
    /// @brief 设置定位点（DmVector 桥接）
    void setPosition(const DmVector& pt);

    /// @brief 获取对正点（DmVector 桥接）
    DmVector getAlignment() const;
    /// @brief 设置对正点（DmVector 桥接）
    void setAlignment(const DmVector& pt);

    /// @brief 获取横向对齐模式
    ETextHorzMode getTextHorzMode() const;
    /// @brief 设置横向对齐模式
    void setTextHorzMode(ETextHorzMode eTextHorzMode);

    /// @brief 获取纵向对齐模式
    ETextVertMode getTextVertMode() const;
    /// @brief 设置纵向对齐模式
    void setTextVertMode(ETextVertMode eTextVertMode);

    /// @brief 获取文字高度
    double getTextHeight() const;
    /// @brief 设置文字高度
    void setTextHeight(const double& dHeight);

    /// @brief 获取更新模式
    EUpdateMode getUpdateMode() const;
    /// @brief 设置更新模式
    void setUpdateMode(EUpdateMode updateMode);

    /// @brief 获取是否颠倒
    bool getUpsideDown() const;
    /// @brief 设置是否颠倒
    void setUpsideDown(const bool& upsideDown);

    /// @brief 获取是否反向
    bool getReverseDirection() const;
    /// @brief 设置是否反向
    void setReverseDirection(const bool& reverseDirection);

    /// @brief 获取宽度因子
    double getWidthFactor() const;
    /// @brief 设置宽度因子
    void setWidthFactor(const double& widthFactor);

    /// @brief 获取倾斜角度（弧度）
    double getSlashAngle() const;
    /// @brief 设置倾斜角度（弧度）
    void setSlashAngle(const double& slashAngle);

    /// @brief 获取文字对正模式
    ETextMode getTextMode() const;
    /// @brief 设置文字对正模式
    void setTextMode(const ETextMode& align);

    /// @brief 将横向和纵向对齐转换为统一的对正模式
    static ETextMode HVToAlignment(ETextHorzMode hAlign, ETextVertMode vAlign);
    /// @brief 将对正模式分解为横向和纵向对齐
    static void AlignmentToHV(ETextMode align, ETextHorzMode& hAlign, ETextVertMode& vAlign);

private:
    QString                m_strTextString;               ///< 文字内容
    DmTypedId<DmTextStyle> m_textStyleId;                 ///< 文字样式强类型 ID
    double                 m_dAngle = 0.0;                ///< 旋转角度（弧度）
    GePoint3d              m_position = GePoint3d::origin(); ///< 位置
    GePoint3d              m_alignment = GePoint3d::origin(); ///< 对正点
    GeVector3d             m_normal = GeVector3d::kZAxis; ///< 平面单位法向量（DXF 210）
    double                 m_elevation = 0.0;             ///< 平面高程
    ETextHorzMode          m_eTextHorzMode = ETextHorzMode::kTextLeft; ///< 横向对齐
    ETextVertMode          m_eTextVertMode = ETextVertMode::kTextTop;  ///< 纵向对齐
    double                 m_dTextHeight = 2.5;           ///< 字高
    EUpdateMode            m_updateMode = EUpdateMode::Update; ///< 更新模式

    bool                   m_bUpsideDown = false;         ///< 是否颠倒
    bool                   m_bReverseDirection = false;   ///< 是否反向
    double                 m_dWidthFactor = 1.0;          ///< 宽度因子
    double                 m_dSlashAngle = 0.0;           ///< 倾斜角度（弧度）
};

#endif // TEXTDATA_H
