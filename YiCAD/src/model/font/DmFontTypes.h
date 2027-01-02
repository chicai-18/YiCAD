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

/// @file DmFontTypes.h
/// @brief 新字体子系统的基础枚举、轻量字体描述符与归一化度量值类型

#ifndef DMFONTTYPES_H
#define DMFONTTYPES_H

#include <cstdint>

#include <QString>

/// @brief 字体格式类型枚举
enum class DmFontKind : std::uint8_t
{
    ShxAscii,    ///< AutoCAD shapes ASCII 字体（minCode == 0）
    ShxUnifont,  ///< AutoCAD unifont Unicode 矢量字体
    ShxBigFont,  ///< AutoCAD bigfont 双字节大字体
    TrueType,    ///< TrueType / OpenType 轮廓字体（TTF/TTC/OTF）
    Invalid      ///< 无效文件或普通 SHX 形文件
};

/// @brief 判断是否为 SHX 矢量字体类型
inline constexpr bool isShxFontKind(DmFontKind kind) noexcept
{
    return kind == DmFontKind::ShxAscii
        || kind == DmFontKind::ShxUnifont
        || kind == DmFontKind::ShxBigFont;
}

/// @brief 判断是否为 TrueType / OpenType 轮廓字体类型
inline constexpr bool isTrueTypeFontKind(DmFontKind kind) noexcept
{
    return kind == DmFontKind::TrueType;
}

/// @brief 轻量字体描述符（启动枚举阶段零 FT_New_Face 产出）
struct DmFontDescriptor
{
    QString filePath;             ///< 绝对文件路径
    QString fileName;             ///< 仅文件名（含后缀）
    QString familyName;           ///< 英文族名（如 "SimSun"、"Arial"）
    QString localizedFamilyName;  ///< 本地化族名（如 "宋体"；无则同 familyName）
    QString styleName;            ///< 样式名（如 "Regular"、"Bold"）
    int faceIndex = 0;            ///< TTC 子字体索引（TTF/SHX 为 0）
    DmFontKind kind = DmFontKind::Invalid;
    bool bold = false;
    bool italic = false;
    bool syntheticBold = false;
    bool syntheticItalic = false;
    bool valid = false;
};

/// @brief 字体全局归一化度量（capHeight = 1.0）
struct DmFontMetrics
{
    double capHeight = 1.0;          ///< 归一化基准高度（固定为 1.0）
    double ascender = 1.0;           ///< 基线以上高度（相对 capHeight）
    double descender = 0.25;         ///< 基线以下正值高度（相对 capHeight）
    double lineHeight = 5.0 / 3.0;   ///< 默认行高（5/3）
    double defaultSpaceWidth = 0.35; ///< 缺失空格字形时的回退宽度
    bool verticalSupported = false;  ///< 是否支持竖排度量
};

#endif // DMFONTTYPES_H
