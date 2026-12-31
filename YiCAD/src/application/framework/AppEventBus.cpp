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

/// @file AppEventBus.cpp
/// @brief AppEventBus 的实现

#include "AppEventBus.h"

#include <algorithm>
#include <utility>

namespace
{
/// @brief 在订阅表中移除指定 ID
template <typename EntryList>
bool eraseById(EntryList& entries, EventSubscriptionId id)
{
    auto it = std::find_if(entries.begin(), entries.end(),
                           [id](const auto& entry) { return entry.id == id; });
    if (it == entries.end())
    {
        return false;
    }
    entries.erase(it);
    return true;
}

/// @brief 判断订阅 ID 是否仍在活表中
template <typename EntryList>
bool containsId(const EntryList& entries, EventSubscriptionId id)
{
    return std::any_of(entries.begin(), entries.end(),
                       [id](const auto& entry) { return entry.id == id; });
}

/// @brief 快照发布：避免回调内新增或退订引发迭代器失效，且跳过本次已被退订的条目
template <typename EntryList, typename Event>
void publishEntries(const EntryList& entries, const Event& event)
{
    const EntryList snapshot = entries;
    for (const auto& entry : snapshot)
    {
        if (containsId(entries, entry.id))
        {
            entry.handler(event);
        }
    }
}
}  // namespace

EventSubscriptionId AppEventBus::subscribeActiveDocumentChanged(
    std::function<void(const ActiveDocumentChangedEvent&)> handler)
{
    if (!handler)
    {
        return kInvalidEventSubscriptionId;
    }
    const EventSubscriptionId id = m_nextId++;
    m_activeDocumentChanged.push_back({id, std::move(handler)});
    return id;
}

EventSubscriptionId AppEventBus::subscribeSelectionChanged(
    std::function<void(const SelectionChangedEvent&)> handler)
{
    if (!handler)
    {
        return kInvalidEventSubscriptionId;
    }
    const EventSubscriptionId id = m_nextId++;
    m_selectionChanged.push_back({id, std::move(handler)});
    return id;
}

EventSubscriptionId AppEventBus::subscribeDocumentHistoryChanged(
    std::function<void(const DocumentHistoryChangedEvent&)> handler)
{
    if (!handler)
    {
        return kInvalidEventSubscriptionId;
    }
    const EventSubscriptionId id = m_nextId++;
    m_documentHistoryChanged.push_back({id, std::move(handler)});
    return id;
}

EventSubscriptionId AppEventBus::subscribeDocumentClosing(
    std::function<void(const DocumentClosingEvent&)> handler)
{
    if (!handler)
    {
        return kInvalidEventSubscriptionId;
    }
    const EventSubscriptionId id = m_nextId++;
    m_documentClosing.push_back({id, std::move(handler)});
    return id;
}

void AppEventBus::unsubscribe(EventSubscriptionId id)
{
    if (id == kInvalidEventSubscriptionId)
    {
        return;
    }
    if (eraseById(m_activeDocumentChanged, id))
    {
        return;
    }
    if (eraseById(m_selectionChanged, id))
    {
        return;
    }
    if (eraseById(m_documentHistoryChanged, id))
    {
        return;
    }
    eraseById(m_documentClosing, id);
}

void AppEventBus::publish(const ActiveDocumentChangedEvent& event)
{
    publishEntries(m_activeDocumentChanged, event);
}

void AppEventBus::publish(const SelectionChangedEvent& event)
{
    publishEntries(m_selectionChanged, event);
}

void AppEventBus::publish(const DocumentHistoryChangedEvent& event)
{
    publishEntries(m_documentHistoryChanged, event);
}

void AppEventBus::publish(const DocumentClosingEvent& event)
{
    publishEntries(m_documentClosing, event);
}
