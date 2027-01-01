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

/// @file DmHandle.h
/// @brief 文档内单调递增的 64 位持久对象句柄（对齐 AutoCAD AcDbHandle）

#ifndef DMHANDLE_H
#define DMHANDLE_H

#include <compare>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <ostream>
#include <string>
#include <type_traits>

/// @brief 文档内单调递增的持久句柄（0 表示空句柄）
/// @details 保持聚合体、8 字节与可平凡拷贝语义，可直接按值传递与二进制序列化。
struct DmHandle
{
    std::uint64_t value = 0;  ///< 句柄数值，0 为空句柄

    /// @brief 是否为空句柄
    constexpr bool isNull() const noexcept { return value == 0; }

    /// @brief 是否为有效（非零）句柄
    constexpr bool isValid() const noexcept { return value != 0; }

    /// @brief 格式化为大写十六进制字符串（如 "0"、"1A2B"）
    /// @return 大写十六进制表示
    std::string toHexString() const
    {
        char buf[17]{};
        std::snprintf(buf, sizeof(buf), "%llX", static_cast<unsigned long long>(value));
        return std::string(buf);
    }

    /// @brief 从十六进制字符串严格解析句柄
    /// @param hex 十六进制字符串（允许大小写，不含前缀）
    /// @return 解析成功返回对应句柄；空串、包含非法字符或溢出返回空句柄
    static DmHandle fromHexString(const std::string& hex) noexcept
    {
        if (hex.empty())
        {
            return DmHandle{};
        }
        std::uint64_t result = 0;
        constexpr std::uint64_t kMaxBeforeShift = std::numeric_limits<std::uint64_t>::max() >> 4;
        for (const char ch : hex)
        {
            std::uint64_t digit = 0;
            if (ch >= '0' && ch <= '9')
            {
                digit = static_cast<std::uint64_t>(ch - '0');
            }
            else if (ch >= 'a' && ch <= 'f')
            {
                digit = static_cast<std::uint64_t>(ch - 'a' + 10);
            }
            else if (ch >= 'A' && ch <= 'F')
            {
                digit = static_cast<std::uint64_t>(ch - 'A' + 10);
            }
            else
            {
                return DmHandle{};
            }
            if (result > kMaxBeforeShift)
            {
                return DmHandle{};
            }
            result = (result << 4) | digit;
        }
        return DmHandle{result};
    }

    constexpr auto operator<=>(const DmHandle&) const noexcept = default;
    constexpr bool operator==(const DmHandle&) const noexcept = default;
};

static_assert(sizeof(DmHandle) == 8, "DmHandle 必须为 8 字节");
static_assert(std::is_trivially_copyable_v<DmHandle>, "DmHandle 必须可平凡拷贝");
static_assert(!std::is_polymorphic_v<DmHandle>, "DmHandle 必须为非多态值类型");

/// @brief 流输出操作符：按大写十六进制输出句柄
inline std::ostream& operator<<(std::ostream& os, DmHandle h)
{
    os << h.toHexString();
    return os;
}

namespace std
{
template <>
struct hash<DmHandle>
{
    std::size_t operator()(DmHandle h) const noexcept
    {
        return std::hash<std::uint64_t>{}(h.value);
    }
};
}  // namespace std

#endif  // DMHANDLE_H
