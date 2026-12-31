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

/// @file DmUndoOp.h
/// @brief 统一 Undo/Redo 引擎的 7 个封闭原子操作原语与局部增量扩展口

#ifndef DMUNDOOP_H
#define DMUNDOOP_H

#include <cstddef>
#include <memory>
#include <optional>
#include <type_traits>
#include <variant>
#include <vector>

#include <QString>

#include "DmMemento.h"
#include "DmPen.h"
#include "DmVariable.h"

class DmObject;
class IDmObjectTable;

/// @brief 可扩展的局部增量逆操作接口（Partial Undo，如大对象局部顶点修改）
struct IDmUndoStep
{
    virtual ~IDmUndoStep() = default;

    /// @brief 撤销本步操作
    virtual void undo() = 0;

    /// @brief 重做本步操作
    virtual void redo() = 0;

    /// @brief 估算本步操作占用的堆内存字节数
    virtual std::size_t memoryBytes() const { return sizeof(*this); }
};

/// @brief 新增对象原语：Undo 逻辑删除，Redo 恢复
struct AddObjectOp
{
    IDmObjectTable* table = nullptr;
    DmObject* object = nullptr;
};

/// @brief 删除对象原语：Undo 恢复，Redo 逻辑删除
struct RemoveObjectOp
{
    IDmObjectTable* table = nullptr;
    DmObject* object = nullptr;
};

/// @brief 修改对象原语：Undo/Redo/Rollback 统一与 memento 原位对称交换
struct ModifyObjectOp
{
    IDmObjectTable* table = nullptr;
    DmObject* object = nullptr;
    std::unique_ptr<IDmMemento> memento;
};

/// @brief 符号表激活项原语：Undo/Redo/Rollback 与表当前激活项原位交换
struct ActivateObjectOp
{
    IDmObjectTable* table = nullptr;
    DmObject* swappedActive = nullptr;
};

/// @brief 文档当前画笔原语：Undo/Redo/Rollback 与文档当前画笔原位交换
struct ActivePenOp
{
    DmPen swappedPen;

    /// @brief 构造函数
    explicit ActivePenOp(DmPen pen = DmPen())
        : swappedPen(std::move(pen))
    {
    }

    // DmPen 含虚析构函数而无 noexcept 移动构造；此处显式声明 noexcept 移动，
    // 确保 std::vector<DmUndoOp> 扩容时不退化到拷贝构造（DmUndoOp 含 unique_ptr 不可拷贝）。
    ActivePenOp(ActivePenOp&& other) noexcept
        : swappedPen(other.swappedPen)
    {
    }

    ActivePenOp& operator=(ActivePenOp&& other) noexcept
    {
        if (this != &other)
        {
            swappedPen = other.swappedPen;
        }
        return *this;
    }

    ActivePenOp(const ActivePenOp&) = default;
    ActivePenOp& operator=(const ActivePenOp&) = default;
};

/// @brief 单条文档变量交换项（nullopt 表示该键此前不存在）
struct VariableSwapEntry
{
    QString key;
    std::optional<DmVariable> swappedValue;
};

/// @brief 文档变量批量变更原语：Undo/Rollback 逆序交换，Redo 正序交换
struct DocVariablesOp
{
    std::vector<VariableSwapEntry> entries;
};

/// @brief 自定义局部增量操作原语
struct CustomStepOp
{
    std::unique_ptr<IDmUndoStep> step;
};

/// @brief 封闭原子操作变体
using DmUndoOp = std::variant<
    AddObjectOp,
    RemoveObjectOp,
    ModifyObjectOp,
    ActivateObjectOp,
    ActivePenOp,
    DocVariablesOp,
    CustomStepOp>;

static_assert(std::is_nothrow_move_constructible_v<DmUndoOp>, "DmUndoOp 必须支持 noexcept 移动");
static_assert(std::is_nothrow_move_assignable_v<DmUndoOp>, "DmUndoOp 必须支持 noexcept 移动赋值");

/// @brief 估算单条原子操作占用的内存字节数（供按内存上限淘汰历史时统计）
/// @param op 待估算的操作
/// @return 近似字节数
inline std::size_t estimateOpBytes(const DmUndoOp& op)
{
    std::size_t bytes = sizeof(DmUndoOp);
    if (const auto* modify = std::get_if<ModifyObjectOp>(&op))
    {
        if (modify->memento)
        {
            bytes += modify->memento->memoryBytes();
        }
    }
    else if (const auto* vars = std::get_if<DocVariablesOp>(&op))
    {
        bytes += vars->entries.capacity() * sizeof(VariableSwapEntry);
        for (const auto& entry : vars->entries)
        {
            bytes += static_cast<std::size_t>(entry.key.capacity()) * sizeof(QChar);
        }
    }
    else if (const auto* custom = std::get_if<CustomStepOp>(&op))
    {
        if (custom->step)
        {
            bytes += custom->step->memoryBytes();
        }
    }
    return bytes;
}

#endif // DMUNDOOP_H
