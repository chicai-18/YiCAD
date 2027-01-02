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


/// @file DmCharTemplateList.h
/// @brief 文字模板列表类，独占管理文字模板（DmCharTemplate）

#ifndef DMCHARTEMPLATELIST_H
#define DMCHARTEMPLATELIST_H

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#include <QString>

class DmCharTemplate;
class DmFont;

/// @brief 文字模板列表。独占管理文字模板（DmCharTemplate）的类
class DmCharTemplateList
{
public:
    /// @brief 析构函数，释放所有文字模板
    ~DmCharTemplateList();

    /// @brief 移入并接管文字模板所有权
    /// @param name 文字模板名
    /// @param letter 文字模板独占指针
    /// @return 存入后的非拥有观测指针；若 letter 为空则返回 nullptr
    DmCharTemplate* add(const QString& name, std::unique_ptr<DmCharTemplate> letter);

    /// @brief 查找文字模板
    /// @param name 文字模板名
    /// @return 找到返回模板指针，否则返回 nullptr
    DmCharTemplate* find(const QString& name) const;

    /// @brief 获得所属字体
    /// @return 字体指针
    DmFont* getFont() const;

    /// @brief 设置所属字体
    /// @param f 字体指针
    void setFont(DmFont* f);

private:
    /// @brief UTF-16 透明哈希（支持直接以 std::u16string_view 查询，避免拷贝）
    struct U16Hash
    {
        using is_transparent = void;
        std::size_t operator()(std::u16string_view sv) const noexcept
        {
            return std::hash<std::u16string_view>{}(sv);
        }
        std::size_t operator()(const std::u16string& s) const noexcept
        {
            return (*this)(std::u16string_view(s));
        }
    };

    /// @brief UTF-16 透明相等比较
    struct U16Equal
    {
        using is_transparent = void;
        bool operator()(std::u16string_view a, std::u16string_view b) const noexcept
        {
            return a == b;
        }
    };

    std::unordered_map<std::u16string, std::unique_ptr<DmCharTemplate>, U16Hash, U16Equal> m_fontChars; ///< 独占管理的文字模板
    DmFont* m_pFont{nullptr}; ///< 文字模板所属字体
};

#endif //!DMCHARTEMPLATELIST_H
