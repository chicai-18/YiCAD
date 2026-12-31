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

/// @file DmTransaction.cpp
/// @brief RAII 嵌套事务守卫 DmTransaction 实现

#include "DmTransaction.h"

#include <stdexcept>

#include "DmDocument.h"

DmTransaction::DmTransaction(std::string name, DmUndoManager* manager, bool autoStart)
    : m_name(std::move(name))
    , m_manager(manager)
    , m_state(State::Invalid)
{
    if (autoStart)
    {
        start();
    }
}

DmTransaction::DmTransaction(std::string name, DmDocument* doc, bool autoStart)
    : m_name(std::move(name))
    , m_manager(doc ? doc->undoManagerPtr() : nullptr)
    , m_doc(doc)
    , m_state(State::Invalid)
{
    if (autoStart)
    {
        start();
    }
}

DmTransaction::~DmTransaction() noexcept
{
    if (m_state == State::Started && m_manager)
    {
        try
        {
            m_manager->rollbackTransaction();
        }
        catch (...)
        {
            // 析构函数绝不向外抛异常
        }
        m_state = State::RolledBack;
    }
}

void DmTransaction::start()
{
    if (!m_manager)
    {
        throw std::runtime_error("DmTransaction start with null DmUndoManager.");
    }
    if (m_state == State::Started)
    {
        return;
    }
    if (m_state != State::Invalid)
    {
        throw std::logic_error("DmTransaction cannot be restarted after commit or rollback.");
    }
    m_state = m_manager->beginTransaction(m_name) ? State::Started : State::Suppressed;
}

void DmTransaction::commit()
{
    if (m_state == State::Suppressed)
    {
        m_state = State::Committed;
        return;
    }
    if (m_state != State::Started)
    {
        throw std::logic_error("DmTransaction has not started.");
    }
    m_state = State::Committed;
    m_manager->commitTransaction();
    // 仅最外层事务提交后刷新视图，与旧 Transaction/TransactionGroup::commit() 语义保持一致
    if (m_doc && !m_manager->hasActiveTransaction())
    {
        m_doc->regenerate();
    }
}

void DmTransaction::rollback()
{
    if (m_state == State::Suppressed)
    {
        m_state = State::RolledBack;
        return;
    }
    if (m_state != State::Started)
    {
        throw std::logic_error("DmTransaction has not started.");
    }
    m_state = State::RolledBack;
    m_manager->rollbackTransaction();
}

void DmTransaction::modify(DmObject* obj)
{
    if (m_manager && obj)
    {
        m_manager->recordModify(obj);
    }
}
