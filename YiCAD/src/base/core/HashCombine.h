/*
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

/// @file HashCombine.h
/// @brief 通用哈希组合工具与 std::hash 特化宏

#ifndef YICAD_HASHCOMBINE_H
#define YICAD_HASHCOMBINE_H

#include <cstddef>
#include <functional>
#include <utility>

/// @brief 递归终止重载：无剩余参数时不做任何操作
/// @param seed 待更新的哈希种子
inline void hash_combine(std::size_t& seed) noexcept
{
    (void)seed;
}

/// @brief 将一个或多个字段的哈希值混入种子
/// @param seed 待更新的哈希种子
/// @param v 当前字段值
/// @param rest 其余字段值
template <typename T, typename... Rest>
inline void hash_combine(std::size_t& seed, const T& v, const Rest&... rest)
{
    std::hash<T> hasher;
    seed ^= hasher(v) + 0x9e3779b9 + (seed << 6) + (seed >> 2);
    if constexpr (sizeof...(Rest) > 0)
    {
        hash_combine(seed, rest...);
    }
}

/// @brief 为指定类型生成 std::hash 特化
#define MAKE_HASHABLE(type, ...)                                \
    namespace std                                               \
    {                                                           \
    template <>                                                 \
    struct hash<type>                                           \
    {                                                           \
        std::size_t operator()(const type& t) const             \
        {                                                       \
            std::size_t ret = 0;                                \
            hash_combine(ret, __VA_ARGS__);                     \
            return ret;                                         \
        }                                                       \
    };                                                          \
    }

#endif // YICAD_HASHCOMBINE_H
