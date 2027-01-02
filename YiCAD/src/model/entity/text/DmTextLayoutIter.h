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

/// @file DmTextLayoutIter.h
/// @brief 文字排版布局树内部迭代器与几何变换辅助函数

#ifndef DMTEXTLAYOUTITER_H
#define DMTEXTLAYOUTITER_H

#include <cmath>
#include <cstddef>
#include <iterator>
#include <memory>
#include <vector>

#include "DmVector.h"
#include "GeInterop.h"
#include "GeMatrix3d.h"

/// @brief 针对 std::vector<std::unique_ptr<T>> 的非拥有指针视图只读随机访问迭代器
template <typename T>
class DmUniquePtrConstIter;

/// @brief 针对 std::vector<std::unique_ptr<T>> 的非拥有指针视图随机访问迭代器
template <typename T>
class DmUniquePtrIter
{
public:
    using iterator_category = std::random_access_iterator_tag;
    using value_type = T*;
    using difference_type = std::ptrdiff_t;
    using pointer = T* const*;
    using reference = T*;

    using BaseIter = typename std::vector<std::unique_ptr<T>>::iterator;

    DmUniquePtrIter() = default;
    explicit DmUniquePtrIter(BaseIter it) noexcept : m_it(it) {}

    BaseIter base() const noexcept { return m_it; }

    T* operator*() const noexcept { return m_it->get(); }
    T* operator[](difference_type n) const noexcept { return (m_it + n)->get(); }

    DmUniquePtrIter& operator++() noexcept { ++m_it; return *this; }
    DmUniquePtrIter operator++(int) noexcept { auto tmp = *this; ++m_it; return tmp; }
    DmUniquePtrIter& operator--() noexcept { --m_it; return *this; }
    DmUniquePtrIter operator--(int) noexcept { auto tmp = *this; --m_it; return tmp; }

    DmUniquePtrIter& operator+=(difference_type n) noexcept { m_it += n; return *this; }
    DmUniquePtrIter& operator-=(difference_type n) noexcept { m_it -= n; return *this; }

    DmUniquePtrIter operator+(difference_type n) const noexcept { return DmUniquePtrIter(m_it + n); }
    DmUniquePtrIter operator-(difference_type n) const noexcept { return DmUniquePtrIter(m_it - n); }
    difference_type operator-(const DmUniquePtrIter& other) const noexcept { return m_it - other.m_it; }

    bool operator==(const DmUniquePtrIter& other) const noexcept { return m_it == other.m_it; }
    bool operator!=(const DmUniquePtrIter& other) const noexcept { return m_it != other.m_it; }
    bool operator<(const DmUniquePtrIter& other) const noexcept { return m_it < other.m_it; }
    bool operator<=(const DmUniquePtrIter& other) const noexcept { return m_it <= other.m_it; }
    bool operator>(const DmUniquePtrIter& other) const noexcept { return m_it > other.m_it; }
    bool operator>=(const DmUniquePtrIter& other) const noexcept { return m_it >= other.m_it; }

    friend DmUniquePtrIter operator+(difference_type n, const DmUniquePtrIter& it) noexcept
    {
        return DmUniquePtrIter(it.m_it + n);
    }

private:
    BaseIter m_it{};
    friend class DmUniquePtrConstIter<T>;
};

/// @brief 针对 std::vector<std::unique_ptr<T>> 的非拥有指针视图只读随机访问迭代器
template <typename T>
class DmUniquePtrConstIter
{
public:
    using iterator_category = std::random_access_iterator_tag;
    using value_type = const T*;
    using difference_type = std::ptrdiff_t;
    using pointer = const T* const*;
    using reference = const T*;

    using BaseIter = typename std::vector<std::unique_ptr<T>>::const_iterator;

    DmUniquePtrConstIter() = default;
    explicit DmUniquePtrConstIter(BaseIter it) noexcept : m_it(it) {}
    DmUniquePtrConstIter(const DmUniquePtrIter<T>& other) noexcept : m_it(other.m_it) {}

    BaseIter base() const noexcept { return m_it; }

    const T* operator*() const noexcept { return m_it->get(); }
    const T* operator[](difference_type n) const noexcept { return (m_it + n)->get(); }

    DmUniquePtrConstIter& operator++() noexcept { ++m_it; return *this; }
    DmUniquePtrConstIter operator++(int) noexcept { auto tmp = *this; ++m_it; return tmp; }
    DmUniquePtrConstIter& operator--() noexcept { --m_it; return *this; }
    DmUniquePtrConstIter operator--(int) noexcept { auto tmp = *this; --m_it; return tmp; }

    DmUniquePtrConstIter& operator+=(difference_type n) noexcept { m_it += n; return *this; }
    DmUniquePtrConstIter& operator-=(difference_type n) noexcept { m_it -= n; return *this; }

    DmUniquePtrConstIter operator+(difference_type n) const noexcept { return DmUniquePtrConstIter(m_it + n); }
    DmUniquePtrConstIter operator-(difference_type n) const noexcept { return DmUniquePtrConstIter(m_it - n); }
    difference_type operator-(const DmUniquePtrConstIter& other) const noexcept { return m_it - other.m_it; }

    bool operator==(const DmUniquePtrConstIter& other) const noexcept { return m_it == other.m_it; }
    bool operator!=(const DmUniquePtrConstIter& other) const noexcept { return m_it != other.m_it; }
    bool operator<(const DmUniquePtrConstIter& other) const noexcept { return m_it < other.m_it; }
    bool operator<=(const DmUniquePtrConstIter& other) const noexcept { return m_it <= other.m_it; }
    bool operator>(const DmUniquePtrConstIter& other) const noexcept { return m_it > other.m_it; }
    bool operator>=(const DmUniquePtrConstIter& other) const noexcept { return m_it >= other.m_it; }

    friend DmUniquePtrConstIter operator+(difference_type n, const DmUniquePtrConstIter& it) noexcept
    {
        return DmUniquePtrConstIter(it.m_it + n);
    }

private:
    BaseIter m_it{};
};

/// @brief 校验文字排版节点的变换矩阵元素全部有限、为仿射矩阵且非奇异（与 DmEntity::isValidTransform 一致）
inline bool isValidTextLayoutTransform(const GeMatrix3d& xform) noexcept
{
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            if (!std::isfinite(xform.entry[r][c]))
            {
                return false;
            }
        }
    }
    return xform.isAffine() && !xform.isSingular();
}

/// @brief 构造文字排版节点的缩放矩阵（与 DmEntity::scale 一致，对 2D factor.z == 0 做非奇异保护）
inline GeMatrix3d makeTextLayoutScaleMatrix(const DmVector& center, const DmVector& factor)
{
    double sz = factor.z;
    if (sz == 0.0)
    {
        sz = (std::fabs(std::fabs(factor.x) - std::fabs(factor.y)) <= 1.0e-12 && std::fabs(factor.x) > 0.0)
            ? std::fabs(factor.x)
            : 1.0;
    }
    return GeMatrix3d::scaling(factor.x, factor.y, sz, toGePoint3d(center));
}

#endif // DMTEXTLAYOUTITER_H
