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

/// @file MTextEditUndoBase.h
/// @brief 多行文字编辑器私有撤销命令基础设施（从 model/history/ 迁出，仅服务 MTextEditWidget）

#ifndef MTEXTEDITUNDOBASE_H
#define MTEXTEDITUNDOBASE_H

#include <cstddef>
#include <string>
#include <vector>

/// @brief 多行文字编辑器内部撤销命令基类
class ICmd
{
public:
    virtual ~ICmd() = default;

    /// @brief 检查命令是否已执行
    bool isExecuted() const { return m_isExecuted; }

    /// @brief 第一次执行命令
    virtual void execute() { m_isExecuted = true; }

    /// @brief 撤销命令
    virtual void undo() { m_isExecuted = false; }

    /// @brief 重做命令
    virtual void redo() { m_isExecuted = true; }

    /// @brief 回滚命令（若已执行则撤销）
    virtual void rollback()
    {
        if (m_isExecuted)
        {
            undo();
        }
    }

    /// @brief 清空 redo 列表和释放命令时调用
    virtual void clear() = 0;

protected:
    bool m_isExecuted = false; ///< 是否已执行
};

/// @brief 多行文字编辑器宏命令，将连续子命令组合为单个撤销单元
class MacroCmd : public ICmd
{
public:
    explicit MacroCmd(const std::string& name)
        : m_name(name)
    {
    }

    ~MacroCmd() override
    {
        clear();
    }

    /// @brief 获取命令名称
    std::string getName() const { return m_name; }

    /// @brief 添加子命令（所有权转移给 MacroCmd）
    void addCmd(ICmd* cmd) { m_cmds.emplace_back(cmd); }

    void execute() override
    {
        for (ICmd* cmd : m_cmds)
        {
            cmd->execute();
        }
        m_isExecuted = true;
    }

    void undo() override
    {
        for (auto it = m_cmds.end(); it != m_cmds.begin();)
        {
            --it;
            (*it)->undo();
        }
        m_isExecuted = false;
    }

    void redo() override
    {
        for (ICmd* cmd : m_cmds)
        {
            cmd->redo();
        }
        m_isExecuted = true;
    }

    void rollback() override
    {
        for (auto it = m_cmds.end(); it != m_cmds.begin();)
        {
            --it;
            if ((*it)->isExecuted())
            {
                (*it)->undo();
            }
        }
        m_isExecuted = false;
    }

    void clear() override
    {
        for (ICmd* cmd : m_cmds)
        {
            cmd->clear();
            delete cmd;
        }
        m_cmds.clear();
    }

    std::size_t size() const { return m_cmds.size(); }

private:
    std::vector<ICmd*> m_cmds;  ///< 子命令列表
    std::string m_name;         ///< 命令名称
};

/// @brief 单属性变更命令模板（成员指针）
template <typename EntityClass, typename DataType, DataType EntityClass::*memberName>
class EntityChangeCmd : public ICmd
{
public:
    EntityChangeCmd(EntityClass* ent, const DataType& newData, const DataType& originData)
        : m_newData(newData)
        , m_originData(originData)
        , m_ent(ent)
    {
    }

    void execute() override
    {
        if (m_isExecuted)
        {
            return;
        }
        (*m_ent).*memberName = m_newData;
        ICmd::execute();
    }

    void undo() override
    {
        if (!m_isExecuted)
        {
            return;
        }
        (*m_ent).*memberName = m_originData;
        ICmd::undo();
    }

    void redo() override
    {
        if (m_isExecuted)
        {
            return;
        }
        (*m_ent).*memberName = m_newData;
        ICmd::redo();
    }

    void clear() override {}

protected:
    DataType m_newData;         ///< 新数据值
    DataType m_originData;      ///< 原始数据值
    EntityClass* m_ent;         ///< 目标对象指针
};

/// @brief 成员函数参数设置命令模板
template <typename EntityClass, typename DataType, typename... Args>
class EntitySetParaCmd2 : public ICmd
{
public:
    using FunctionPtr = void (EntityClass::*)(Args...);

    explicit EntitySetParaCmd2(FunctionPtr setParaFuncPtr, EntityClass* ent,
                               const DataType& newParaValue, const DataType& originParaValue)
        : m_newParaValue(newParaValue)
        , m_originParaValue(originParaValue)
        , m_ent(ent)
        , m_setParaFuncPtr(setParaFuncPtr)
    {
    }

    void execute() override
    {
        if (m_isExecuted)
        {
            return;
        }
        ((*m_ent).*m_setParaFuncPtr)(m_newParaValue);
        ICmd::execute();
    }

    void undo() override
    {
        if (!m_isExecuted)
        {
            return;
        }
        ((*m_ent).*m_setParaFuncPtr)(m_originParaValue);
        ICmd::undo();
    }

    void redo() override
    {
        if (m_isExecuted)
        {
            return;
        }
        ((*m_ent).*m_setParaFuncPtr)(m_newParaValue);
        ICmd::redo();
    }

    void clear() override {}

protected:
    DataType m_newParaValue;            ///< 新参数值
    DataType m_originParaValue;         ///< 原始参数值
    EntityClass* m_ent;                 ///< 目标对象指针
    FunctionPtr m_setParaFuncPtr;       ///< 设置参数的成员函数指针
};

#endif // MTEXTEDITUNDOBASE_H
