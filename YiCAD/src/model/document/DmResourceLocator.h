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

/// @file DmResourceLocator.h
/// @brief Model 层外部资源定位抽象接口与静态转发门面（反转 model/ 对宿主路径与字体枚举的依赖）

#ifndef DMRESOURCELOCATOR_H
#define DMRESOURCELOCATOR_H

#include <vector>

#include <QStringList>

#include "DmFontTypes.h"

/// @brief 宿主注入的字体与填充图案资源枚举接口
class IDmResourceLocator
{
public:
    virtual ~IDmResourceLocator() = default;

    /// @brief 返回可用字体文件路径列表（SHX / TTF / TTC）
    virtual QStringList fontFiles() = 0;

    /// @brief 枚举轻量字体描述符（零 FT_New_Face；默认从 fontFiles() 构造基础描述符）
    virtual std::vector<DmFontDescriptor> enumerateFonts();

    /// @brief 返回可用填充图案文件路径列表（.pat）
    virtual QStringList patternFiles() = 0;
};

/// @brief Model 层访问外部字体/图案资源的统一入口
class DmResourceLocator
{
public:
    /// @brief 注册或清除资源提供者（不拥有所有权，传 nullptr 清除）
    /// @param locator 宿主或测试提供的定位器实现
    static void setProvider(IDmResourceLocator* locator) noexcept;

    /// @brief 获取当前注册的资源提供者
    /// @return 定位器指针，未设置时返回 nullptr
    static IDmResourceLocator* provider() noexcept;

    /// @brief 获取全部字体文件路径；未注入提供者时安全返回空列表
    static QStringList fontFiles();

    /// @brief 枚举全部可用字体描述符；未注入提供者时安全返回空列表
    static std::vector<DmFontDescriptor> enumerateFonts();

    /// @brief 获取全部填充图案文件路径；未注入提供者时安全返回空列表
    static QStringList patternFiles();
};

#endif // DMRESOURCELOCATOR_H
