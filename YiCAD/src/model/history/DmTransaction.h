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

/// @file DmTransaction.h
/// @brief RAII 嵌套事务守卫 DmTransaction 与对象写守卫 DmWriteGuard

#ifndef DMTRANSACTION_H
#define DMTRANSACTION_H

#include <string>

#include "DmObject.h"
#include "DmUndoManager.h"
#include "TableBase.h"

class DmDocument;

/// @brief RAII 对象写守卫：构造自动记录修改前快照，析构自动同步对象与空间索引
template <typename T>
class DmWriteGuard
{
public:
    DmWriteGuard(DmUndoManager* manager, T* obj)
        : m_obj(obj)
    {
        if (manager && m_obj)
        {
            manager->recordModify(m_obj);
        }
    }

    ~DmWriteGuard() noexcept
    {
        if (m_obj && !m_obj->isErased())
        {
            if (IDmObjectTable* table = m_obj->ownerTable())
            {
                table->onObjectModified(m_obj);
            }
            else
            {
                m_obj->update();
            }
        }
    }

    DmWriteGuard(const DmWriteGuard&) = delete;
    DmWriteGuard& operator=(const DmWriteGuard&) = delete;

    DmWriteGuard(DmWriteGuard&& other) noexcept
        : m_obj(other.m_obj)
    {
        other.m_obj = nullptr;
    }

    DmWriteGuard& operator=(DmWriteGuard&&) = delete;

    T* operator->() const { return m_obj; }
    T& operator*() const { return *m_obj; }
    T* get() const { return m_obj; }
    explicit operator bool() const { return m_obj != nullptr; }

private:
    T* m_obj = nullptr;
};

/// @brief RAII 嵌套事务守卫（取代旧 Transaction/TransactionGroup）
class DmTransaction
{
public:
    /// @brief 构造事务守卫
    /// @param name 事务名称
    /// @param manager 所属 Undo 管理器
    /// @param autoStart 是否立即开启事务
    DmTransaction(std::string name, DmUndoManager* manager, bool autoStart = false);

    /// @brief 构造事务守卫（绑定文档）
    /// @param name 事务名称
    /// @param doc 所属文档
    /// @param autoStart 是否立即开启事务
    DmTransaction(std::string name, DmDocument* doc, bool autoStart = false);

    DmTransaction() = delete;
    DmTransaction(const DmTransaction&) = delete;
    DmTransaction& operator=(const DmTransaction&) = delete;

    /// @brief 析构函数：若仍处于 Started 状态，自动回滚（不抛异常）
    ~DmTransaction() noexcept;

    /// @brief 开启事务（已开启时幂等返回；manager 为空抛异常；已提交/回滚抛异常）
    void start();

    /// @brief 提交事务
    void commit();

    /// @brief 回滚事务
    void rollback();

    /// @brief 事务是否处于活动状态
    bool isActive() const { return m_state == State::Started; }

    /// @brief 声明即将修改任意文档对象（经 obj->ownerTable() 自动定位表，同事务去重）
    void modify(DmObject* obj);

    /// @brief 获取 RAII 写守卫：构造自动 modify(obj)，析构自动 onObjectModified(obj)
    template <typename T>
    DmWriteGuard<T> edit(T* obj)
    {
        return DmWriteGuard<T>(m_manager, obj);
    }

private:
    enum class State
    {
        Invalid,
        Started,
        Suppressed, ///< beginTransaction() 返回 false（如处于 bulk 或 replay 中），静默无副作用
        Committed,
        RolledBack,
    };

    std::string m_name;
    DmUndoManager* m_manager = nullptr;
    DmDocument* m_doc = nullptr;
    State m_state = State::Invalid;
};

using Transaction = DmTransaction;

#endif // DMTRANSACTION_H
