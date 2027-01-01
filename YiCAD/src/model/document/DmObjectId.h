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

/// @file DmObjectId.h
/// @brief 8 字节运行时对象标识（对齐 AutoCAD AcDbObjectId）与编译期强类型封装 DmTypedId

#ifndef DMOBJECTID_H
#define DMOBJECTID_H

#include <compare>
#include <cstddef>
#include <functional>
#include <ostream>
#include <type_traits>

#include "DmHandle.h"

class DmDocument;
class DmHandleTable;
class DmObject;

/// @brief 文档句柄池中的稳定桩节点
/// @details 存放在 std::deque 中，扩容不会使已有节点地址失效；
///          Undo GC 销毁对象时仅将 object 置空，Stub 本身随文档释放。
struct DmObjectStub
{
    DmDocument* document = nullptr;  ///< 所属文档（不拥有）
    DmHandle    handle{};            ///< 持久句柄
    DmObject*   object = nullptr;    ///< 指向的活对象或已逻辑删除对象；物理销毁后为 nullptr
};

/// @brief 8 字节运行时对象标识（O(1) 无锁只读解引用，可直接按值传递）
class DmObjectId
{
public:
    constexpr DmObjectId() noexcept = default;
    constexpr explicit DmObjectId(DmObjectStub* stub) noexcept
        : m_stub(stub)
    {
    }

    /// @brief 是否未绑定任何桩节点（从未分配或已 resetId）
    constexpr bool isNull() const noexcept { return m_stub == nullptr; }

    /// @brief 是否指向尚未物理销毁的对象（含已逻辑删除但尚未 GC 的对象）
    bool isValid() const noexcept { return m_stub != nullptr && m_stub->object != nullptr; }

    /// @brief 对象是否不存在或已被标记为逻辑删除
    bool isErased() const noexcept;

    /// @brief 获取持久句柄；空 ID 返回空句柄，已销毁对象的旧 ID 仍可安全读取原句柄
    DmHandle handle() const noexcept { return m_stub ? m_stub->handle : DmHandle{}; }

    /// @brief 获取所属文档指针；空 ID 返回 nullptr
    DmDocument* document() const noexcept { return m_stub ? m_stub->document : nullptr; }

    /// @brief 解析未删除的活对象；严格纯只读，可被 GsModel 工作线程并发安全调用
    /// @tparam T 目标对象类型（默认为 DmObject）
    /// @return 活对象指针，若无效、已删除或类型不匹配则返回 nullptr
    template <typename T = DmObject>
    T* resolve() const
    {
        DmObject* obj = resolveRaw();
        if (!obj)
        {
            return nullptr;
        }
        if constexpr (std::is_same_v<std::remove_cv_t<T>, DmObject>)
        {
            return obj;
        }
        else
        {
            return dynamic_cast<T*>(obj);
        }
    }

    /// @brief 解析对象（包含已逻辑删除但尚未物理 GC 的对象，供 Undo/审计路径使用）
    /// @tparam T 目标对象类型（默认为 DmObject）
    /// @return 对象指针，若无效或类型不匹配则返回 nullptr
    template <typename T = DmObject>
    T* resolveIncludingErased() const
    {
        DmObject* obj = resolveRawIncludingErased();
        if (!obj)
        {
            return nullptr;
        }
        if constexpr (std::is_same_v<std::remove_cv_t<T>, DmObject>)
        {
            return obj;
        }
        else
        {
            return dynamic_cast<T*>(obj);
        }
    }

    constexpr bool operator==(const DmObjectId&) const noexcept = default;

    /// @brief 提供跨 std::deque 分块指针的严格全序比较（供 std::set/std::map 使用）
    constexpr std::strong_ordering operator<=>(const DmObjectId& other) const noexcept
    {
        return std::compare_three_way{}(m_stub, other.m_stub);
    }

    /// @brief 计算运行时 ID 哈希值
    std::size_t hash() const noexcept
    {
        return std::hash<const DmObjectStub*>{}(m_stub);
    }

private:
    /// @brief 非模板纯只读解析未删除对象（避免头文件依赖 DmObject.h）
    DmObject* resolveRaw() const noexcept;

    /// @brief 非模板纯只读解析未物理销毁对象（包含已逻辑删除）
    DmObject* resolveRawIncludingErased() const noexcept;

    friend class DmHandleTable;

    DmObjectStub* m_stub = nullptr;  ///< 稳定桩节点指针（由所属文档 DmHandleTable 拥有）
};

static_assert(sizeof(DmObjectId) == sizeof(void*), "DmObjectId 必须为指针大小（64 位平台 8 字节）");
static_assert(std::is_trivially_copyable_v<DmObjectId>, "DmObjectId 必须可平凡拷贝");
static_assert(!std::is_polymorphic_v<DmObjectId>, "DmObjectId 必须为非多态值类型");

/// @brief 流输出操作符：按大写十六进制输出关联句柄
inline std::ostream& operator<<(std::ostream& os, DmObjectId id)
{
    os << id.handle().toHexString();
    return os;
}

/// @brief 编译期强类型对象 ID（防止跨表误传不同类型对象的 ID）
/// @tparam T 目标对象类型
template <typename T>
class DmTypedId
{
public:
    constexpr DmTypedId() noexcept = default;
    constexpr explicit DmTypedId(DmObjectId id) noexcept
        : m_id(id)
    {
    }

    /// @brief 获取底层无类型 DmObjectId
    constexpr DmObjectId untyped() const noexcept { return m_id; }

    /// @brief 是否为空 ID
    constexpr bool isNull() const noexcept { return m_id.isNull(); }

    /// @brief 是否指向尚未物理销毁的对象
    bool isValid() const noexcept { return m_id.isValid(); }

    /// @brief 是否不存在或已逻辑删除
    bool isErased() const noexcept { return m_id.isErased(); }

    /// @brief 获取持久句柄
    DmHandle handle() const noexcept { return m_id.handle(); }

    /// @brief 获取所属文档指针
    DmDocument* document() const noexcept { return m_id.document(); }

    /// @brief 解析未删除的目标类型活对象
    T* get() const { return m_id.resolve<T>(); }

    /// @brief 解析目标类型对象（含已逻辑删除但未物理 GC）
    T* getIncludingErased() const { return m_id.resolveIncludingErased<T>(); }

    constexpr bool operator==(const DmTypedId&) const noexcept = default;
    constexpr auto operator<=>(const DmTypedId&) const noexcept = default;

    /// @brief 计算哈希值
    std::size_t hash() const noexcept { return m_id.hash(); }

private:
    DmObjectId m_id;  ///< 底层运行时对象标识
};

namespace std
{
template <>
struct hash<DmObjectId>
{
    std::size_t operator()(DmObjectId id) const noexcept
    {
        return id.hash();
    }
};

template <typename T>
struct hash<DmTypedId<T>>
{
    std::size_t operator()(DmTypedId<T> id) const noexcept
    {
        return id.hash();
    }
};
}  // namespace std

#endif  // DMOBJECTID_H
