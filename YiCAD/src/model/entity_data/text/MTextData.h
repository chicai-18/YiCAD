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

/// @file MTextData.h
/// @brief 多行文字数据类（纯值类型，内部采用 GePoint3d 与 OCS 法向/高程）

#ifndef MTEXTDATA_H
#define MTEXTDATA_H

#include <QString>

#include "DmEntityEnums.h"
#include "DmObjectId.h"
#include "DmVector.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

class DmTextStyle;

/// @brief 多行文字数据（平面 OCS 实体）
class MTextData
{
public:
    MTextData();

    /// @brief 带参数的多行文字构造函数
    MTextData(const DmVector& insertionPoint,
              double charHeight,
              EMTextVertMode valign,
              EMTextHorzMode halign,
              double lineSpace,
              double defineWidth,
              const QString& text,
              DmTypedId<DmTextStyle> styleId,
              double angle,
              EUpdateMode updateMode = EUpdateMode::Update);
    MTextData(const DmVector& insertionPoint,
              double charHeight,
              EMTextVertMode valign,
              EMTextHorzMode halign,
              double lineSpace,
              double defineWidth,
              const QString& text,
              DmTextStyle* style,
              double angle,
              EUpdateMode updateMode = EUpdateMode::Update);

    /// @brief 获取定位点（GePoint3d）
    const GePoint3d& position() const noexcept { return m_position; }
    /// @brief 设置定位点（GePoint3d）
    void setPosition(const GePoint3d& pt) noexcept { m_position = pt; }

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

    /// @brief 获取横向对齐模式
    EMTextHorzMode getTextHorzMode() const;
    /// @brief 设置横向对齐模式
    void setTextHorzMode(EMTextHorzMode eTextHorzMode);

    /// @brief 获取纵向对齐模式
    EMTextVertMode getTextVertMode() const;
    /// @brief 设置纵向对齐模式
    void setTextVertMode(EMTextVertMode eTextVertMode);

    /// @brief 获取行间距比例因子
    double getLineSpacingFactor() const;
    /// @brief 设置行间距比例因子
    void setLineSpacingFactor(const double& dLineSpacingFactor);

    /// @brief 获取行间距
    double getLineSpace() const;
    /// @brief 设置行间距
    void setLineSpace(const double& dLineSpace);

    /// @brief 获取字符高度
    double getCharHeight() const;
    /// @brief 设置字符高度
    void setCharHeight(double height);

    /// @brief 获取对正方式
    EMTextMode getJustification() const;
    /// @brief 设置对正方式
    void setJustification(EMTextMode justification);

    /// @brief 获取定义宽度
    double getDefineWidth() const;
    /// @brief 设置定义宽度
    void setDefineWidth(double width);

    /// @brief 获取定义高度
    double getDefineHeight() const;
    /// @brief 设置定义高度
    void setDefineHeight(double height);

    /// @brief 获取更新模式
    EUpdateMode getUpdateMode() const;
    /// @brief 设置更新模式
    void setUpdateMode(EUpdateMode updateMode);

private:
    QString                m_strTextString;               ///< 文字内容
    DmTypedId<DmTextStyle> m_textStyleId;                 ///< 文字样式强类型 ID
    double                 m_dAngle = 0.0;                ///< 旋转角度（弧度）
    GePoint3d              m_position = GePoint3d::origin(); ///< 定位点
    GeVector3d             m_normal = GeVector3d::kZAxis; ///< 平面单位法向量（DXF 210）
    double                 m_elevation = 0.0;             ///< 平面高程
    EMTextHorzMode         m_eTextHorzMode = EMTextHorzMode::kTextLeft; ///< 横向对齐
    EMTextVertMode         m_eTextVertMode = EMTextVertMode::kTextBottom; ///< 纵向对齐
    double                 m_dLineSpacingFactor = 1.0;    ///< 行间距比例因子
    double                 m_dLineSpace = 3.5;            ///< 行间距
    double                 m_dCharHeight = 2.5;           ///< 字高
    EMTextMode             m_eJustification = EMTextMode::kTextTopLeft; ///< 对正
    double                 m_dDefineWidth = 1.0;          ///< 定义宽度
    double                 m_dDefineHeight = 0.0;         ///< 定义高度
    EUpdateMode            m_updateMode = EUpdateMode::Update; ///< 更新模式
};

#endif // MTEXTDATA_H
