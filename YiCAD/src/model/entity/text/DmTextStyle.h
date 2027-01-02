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


/// @file DmTextStyle.h
/// @brief 文字样式类，定义文字的字体、高度、宽度因子等属性

#ifndef DMTEXTSTYLE_H
#define DMTEXTSTYLE_H

#include <QString>
#include "TextConsts.h"
#include "DmSymbolTableRecord.h"

class DmFont;
class DmFontManager;
class DmTextStyleTable;
class DmEntityGroup;
class IDmFiler;
class IDmFont;

/// @brief 文字样式数据结构
class DmTextStyleData
{
public:
    QString name{""};                       ///< 样式名
    bool isUseBigfont{false};               ///< 是否使用大字体（仅针对shx字体）
    bool isSystemFont{false};               ///< 是否为系统字体
    QString sysFontFamily{""};              ///< 系统字体族名（支持英文或本地化族名）
    QString sysFontFileName{""};            ///< 系统字体文件名（如 arial.ttf / simsun.ttc）
    int sysFontFaceIndex{0};                ///< TTC 子字体索引（TTF/OTF 为 0）
    QString asciiFontFileName{""};          ///< SHX ASCII/Unifont 字体文件名（如 txt.shx）
    QString bigFontFileName{""};            ///< SHX 大字体文件名（如 gbcbig.shx）
    bool isSysFontBold{false};              ///< 系统字体是否为粗体
    bool isSysFontItalic{false};            ///< 系统字体是否为斜体
    double defaultHeight{0.0};              ///< 默认高度
    bool isUpsideDown{false};               ///< 是否颠倒
    bool isReverseDirection{false};         ///< 是否反向
    bool isVertical{false};                 ///< 是否垂直
    double widthFactor{1.0};                ///< 宽度因子
    double slashAngle{0.0};                 ///< 倾斜角度（弧度）

    QString invalidSysFontFamily{""};       ///< 不存在的系统字体族名或文件名
    QString invalidAsciiFont{""};           ///< 不存在的 shx 字体名
    QString invalidBigFont{""};             ///< 不存在的大字体名
};

/// @brief 文字样式类
class DmTextStyle : public DmSymbolTableRecord
{
    TYPESYSTEM_HEADER();
private:
    DmTextStyle(const DmTextStyle& style) = default;
public:
    /// @brief 默认构造函数
    DmTextStyle();

    /// @brief 带名字的构造函数
    DmTextStyle(const QString& name);

    /// @brief 带数据的构造函数
    DmTextStyle(const DmTextStyleData& data);

    /// @brief 带模板和名字的构造函数
    DmTextStyle(const DmTextStyle& temp, const QString name);

    /// @brief 克隆
    DmTextStyle* clone() const;

    /// @brief 惰性解析主字体（系统字体或 SHX ASCII/Unifont 字体）
    IDmFont* resolvePrimaryFont(DmFontManager* fontManager = nullptr) const;

    /// @brief 惰性解析系统字体（TrueType / OpenType）
    IDmFont* resolveSystemFont(DmFontManager* fontManager = nullptr) const;

    /// @brief 惰性解析 SHX ASCII/Unifont 字体
    IDmFont* resolveAsciiFont(DmFontManager* fontManager = nullptr) const;

    /// @brief 惰性解析 SHX 大字体
    IDmFont* resolveBigFont(DmFontManager* fontManager = nullptr) const;

    /// @brief 获取主字体文件名（有效则返回文件名，无效则保留原始缺失名）
    QString resolvedPrimaryFontFileName(DmFontManager* fontManager = nullptr) const;

    /// @brief 获取大字体文件名（有效则返回文件名，无效则保留原始缺失名）
    QString resolvedBigFontFileName() const;

    /// @brief S4->S5 过渡期桥接：为尚未迁移的旧 DmMText/编辑器按需获取旧 DmFont*（系统字体）
    DmFont* legacySysFont() const;

    /// @brief S4->S5 过渡期桥接：为尚未迁移的旧 DmMText/编辑器按需获取旧 DmFont*（SHX ASCII 字体）
    DmFont* legacyAsciiFont() const;

    /// @brief S4->S5 过渡期桥接：为尚未迁移的旧 DmMText/编辑器按需获取旧 DmFont*（SHX 大字体）
    DmFont* legacyBigFont() const;

    /// @brief 获得有效的默认高度（不会为0）
    /// @return 默认高度
    double getValidDefaultHeight() const;

    /// @brief 获得文字样式数据
    DmTextStyleData getData() const;

    /// @brief 设置文字样式数据
    void setData(const DmTextStyleData& data);

    /// @brief 获得文字样式数据常量指针
    const DmTextStyleData* getDataConstPtr() const;

    /// @brief 是否为标准样式
    bool isStandard() const;

    /// @brief 获得样式名
    QString name() const override;

    /// @brief 设置样式名
    void setName(const QString& name) override;

    /// @brief 是否有效。有字体文件不存在则无效
    bool isValid() const;

    /// @brief 获得预览实体
    void getPreview(DmEntityGroup* previewGroup) const;

    /// @brief 捕获文字样式纯内存备忘录（保留字体指针缓存）
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与文字样式备忘录原位交换状态
    void swapMemento(IDmMemento& memento) override;

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;

protected:
    std::shared_ptr<DmTextStyleData> m_data;    ///< 文字样式数据
};

#endif
