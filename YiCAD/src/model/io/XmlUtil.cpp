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

/// @file XmlUtil.cpp
/// @brief 无状态 XML 属性转义与 Base64 编解码实现

#include "XmlUtil.h"

#include "Base64.h"

namespace XmlUtil
{
std::string xmlEncodeAttribute(const std::string& str)
{
    std::string tmp;
    tmp.reserve(str.size());
    for (char ch : str)
    {
        switch (ch)
        {
        case '<':
            tmp += "&lt;";
            break;
        case '"':
            tmp += "&quot;";
            break;
        case '\'':
            tmp += "&apos;";
            break;
        case '&':
            tmp += "&amp;";
            break;
        case '>':
            tmp += "&gt;";
            break;
        case '\r':
            tmp += "&#13;";
            break;
        case '\n':
            tmp += "&#10;";
            break;
        case '\t':
            tmp += "&#9;";
            break;
        default:
            tmp += ch;
            break;
        }
    }
    return tmp;
}

std::string base64Encode(std::string_view str)
{
    return PersistentTools::base64_encode(
        reinterpret_cast<const unsigned char*>(str.data()),
        static_cast<unsigned int>(str.size()));
}

std::string base64Encode(std::span<const std::byte> bytes)
{
    return PersistentTools::base64_encode(
        reinterpret_cast<const unsigned char*>(bytes.data()),
        static_cast<unsigned int>(bytes.size()));
}

std::string base64Decode(const std::string& encoded)
{
    return PersistentTools::base64_decode(encoded);
}
} // namespace XmlUtil
