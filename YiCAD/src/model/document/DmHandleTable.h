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

/// @file DmHandleTable.h
/// @brief 文档稳定句柄池与持久句柄映射表（取代旧 DmIdManager）

#ifndef DMHANDLETABLE_H
#define DMHANDLETABLE_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <unordered_map>

#include "DmHandle.h"
#include "DmObjectId.h"

class DmDocument;
class DmObject;

/// @brief 文档级稳定对象桩池与持久句柄表
/// @details 使用 std::deque 存储 DmObjectStub，保证任意扩容都不会使已有 DmObjectStub* 地址失效；
///          Undo GC 销毁对象时仅从 m_byHandle 移出并清空 stub->object，避免 ABA 误复活。
///          必须在 DmDocument 中作为最先构造、最后析构的成员。
class DmHandleTable
{
public:
    DmHandleTable() = default;
    ~DmHandleTable() = default;

    DmHandleTable(const DmHandleTable&) = delete;
    DmHandleTable& operator=(const DmHandleTable&) = delete;
    DmHandleTable(DmHandleTable&&) = delete;
    DmHandleTable& operator=(DmHandleTable&&) = delete;

    /// @brief 为对象分配新的单调递增持久句柄并绑定到该对象
    /// @param doc 所属文档指针
    /// @param obj 目标对象指针（为空时返回空 ID）
    /// @return 新绑定的运行时对象标识
    DmObjectId bindNew(DmDocument* doc, DmObject* obj);

    /// @brief 为前向引用获取或预建空桩节点（目标对象尚未加载时使用）
    /// @param doc 所属文档指针
    /// @param handle 目标持久句柄（为空句柄时返回空 ID）
    /// @return 稳定的运行时对象标识
    DmObjectId getOrCreateStub(DmDocument* doc, DmHandle handle);

    /// @brief 将对象绑定到指定持久句柄（读盘路径使用）
    /// @param doc 所属文档指针
    /// @param handle 期望绑定的持久句柄（为空时转调 bindNew）
    /// @param obj 目标对象指针（为空时返回空 ID）
    /// @return 实际绑定的运行时对象标识；若同号句柄已被另一活对象占用则记录警告并分配新句柄
    DmObjectId bindHandle(DmDocument* doc, DmHandle handle, DmObject* obj);

    /// @brief 按持久句柄查找当前活跃的运行时对象标识
    /// @param handle 持久句柄
    /// @return 命中的 DmObjectId；未找到或已销毁返回空 ID
    DmObjectId findByHandle(DmHandle handle) const noexcept;

    /// @brief 在 Undo GC 或表清理物理 delete 对象前注销句柄并清空桩指针（防止 ABA 复活）
    /// @param id 待注销对象的运行时标识
    void detachDestroyed(DmObjectId id) noexcept;

    /// @brief 仅解除对象与桩节点的绑定，保留 m_byHandle 条目以便同句柄后继代理对象复用
    /// @param id 待解绑的运行时标识
    /// @param expectedObj 预期当前绑定的对象指针，仅匹配时清零
    void unbindObject(DmObjectId id, const DmObject* expectedObj) noexcept;

    /// @brief 下一个待分配的句柄值（诊断与单测用）
    std::uint64_t nextHandleValue() const noexcept { return m_nextHandle; }

    /// @brief 桩节点池当前总节点数（诊断与单测用）
    std::size_t stubCount() const noexcept { return m_pool.size(); }

    /// @brief 当前活跃句柄映射条数（诊断与单测用）
    std::size_t activeHandleCount() const noexcept { return m_byHandle.size(); }

private:
    std::deque<DmObjectStub> m_pool;                              ///< 稳定桩节点池（扩容不使地址失效）
    std::unordered_map<std::uint64_t, DmObjectStub*> m_byHandle;  ///< 持久句柄值 -> 活跃桩节点
    std::uint64_t m_nextHandle = 1;                               ///< 下一个单调递增句柄值（0 保留为空句柄）
};

#endif  // DMHANDLETABLE_H
