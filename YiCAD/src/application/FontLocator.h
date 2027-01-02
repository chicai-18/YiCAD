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

/// @file FontLocator.h
/// @brief 系统字体与 SHX 字体文件扫描器（从原 DmSystem 迁至 Application 层）

#ifndef FONTLOCATOR_H
#define FONTLOCATOR_H

#include <vector>

#include <QStringList>

#include "DmFontTypes.h"

/// @brief 负责枚举操作系统字体文件（Windows 使用 DirectWrite，其他平台扫描 FontsLocation）与 SHX 字体
class FontLocator
{
public:
    /// @brief 枚举操作系统已安装的 TTF/TTC 字体文件路径
    /// @return 去重后的字体文件绝对路径列表
    static QStringList systemFontFiles();

    /// @brief 收集指定目录中的 SHX 字体并与系统字体合并
    /// @param shxDirs SHX 字体搜索目录列表
    /// @return 字体文件路径列表（SHX 在前，系统字体在后）
    static QStringList collectFontFiles(const QStringList& shxDirs);

    /// @brief 枚举操作系统已安装的系统字体描述符（Windows 使用 DirectWrite，零 FT_New_Face）
    /// @return 含族名、本地化族名、粗斜体、TTC faceIndex 与绝对路径的描述符列表
    static std::vector<DmFontDescriptor> enumerateSystemFontDescriptors();

    /// @brief 收集 SHX 描述符（仅读头 <= 64 字节）并与系统字体描述符集合并
    /// @param shxDirs SHX 字体搜索目录列表
    /// @return 去重后的字体描述符列表（SHX 在前，系统字体在后）
    static std::vector<DmFontDescriptor> enumerateFontDescriptors(const QStringList& shxDirs);
};

#endif // FONTLOCATOR_H
