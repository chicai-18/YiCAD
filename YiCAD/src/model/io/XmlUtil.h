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

/// @file XmlUtil.h
/// @brief 无状态 XML 属性转义与 Base64 编解码自由函数（替代原 Persistence 静态工具方法）

#ifndef XMLUTIL_H
#define XMLUTIL_H

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace XmlUtil
{
/// @brief 对 XML 属性值进行实体转义
/// @param str 原始 UTF-8 字符串
/// @return 转义后的属性值字符串
std::string xmlEncodeAttribute(const std::string& str);

/// @brief 对字符串做 Base64 编码
/// @param str 原始字节串视图
/// @return Base64 字符串
std::string base64Encode(std::string_view str);

/// @brief 对字节切片做 Base64 编码
/// @param bytes 原始字节切片
/// @return Base64 字符串
std::string base64Encode(std::span<const std::byte> bytes);

/// @brief 对 Base64 字符串解码
/// @param encoded Base64 编码字符串
/// @return 解码后的原始字节串
std::string base64Decode(const std::string& encoded);
} // namespace XmlUtil

#endif // XMLUTIL_H
