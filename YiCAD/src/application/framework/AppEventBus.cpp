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
/// @brief AppEventBus 与 ScopedEventSubscription 的实现

#include "AppEventBus.h"

ScopedEventSubscription::ScopedEventSubscription(std::weak_ptr<bool> busAlive,
                                                 EventSubscriptionId id,
                                                 std::function<void(EventSubscriptionId)> unsubscribe)
    : m_busAlive(std::move(busAlive)), m_id(id), m_unsubscribe(std::move(unsubscribe))
{
}

ScopedEventSubscription::ScopedEventSubscription(ScopedEventSubscription&& other) noexcept
    : m_busAlive(std::move(other.m_busAlive)),
      m_id(other.m_id),
      m_unsubscribe(std::move(other.m_unsubscribe))
{
    other.m_busAlive.reset();
    other.m_id = kInvalidEventSubscriptionId;
    other.m_unsubscribe = nullptr;
}

ScopedEventSubscription& ScopedEventSubscription::operator=(ScopedEventSubscription&& other) noexcept
{
    if (this == &other)
    {
        return *this;
    }
    reset();
    m_busAlive = std::move(other.m_busAlive);
    m_id = other.m_id;
    m_unsubscribe = std::move(other.m_unsubscribe);
    other.m_busAlive.reset();
    other.m_id = kInvalidEventSubscriptionId;
    other.m_unsubscribe = nullptr;
    return *this;
}

bool ScopedEventSubscription::isActive() const noexcept
{
    if (m_id == kInvalidEventSubscriptionId || !m_unsubscribe)
    {
        return false;
    }
    const auto alive = m_busAlive.lock();
    return alive && *alive;
}

void ScopedEventSubscription::reset() noexcept
{
    // 先将成员移入局部变量并清空自身，避免退订回调重入时二次触发。
    std::weak_ptr<bool> busAlive = std::move(m_busAlive);
    const EventSubscriptionId id = m_id;
    std::function<void(EventSubscriptionId)> unsubscribe = std::move(m_unsubscribe);
    m_busAlive.reset();
    m_id = kInvalidEventSubscriptionId;
    m_unsubscribe = nullptr;

    if (id == kInvalidEventSubscriptionId || !unsubscribe)
    {
        return;
    }
    const auto alive = busAlive.lock();
    if (alive && *alive)
    {
        unsubscribe(id);
    }
}

AppEventBus::AppEventBus()
    : m_alive(std::make_shared<bool>(true))
{
}

AppEventBus::~AppEventBus()
{
    if (m_alive)
    {
        *m_alive = false;
        m_alive.reset();
    }
    m_idToChannel.clear();
    // 移至局部变量再销毁，确保回调 lambda 析构触发 ScopedEventSubscription::reset()
    // 时不会访问正在拆解的频道映射表。
    ChannelMap channels = std::move(m_channels);
    ChannelMap vetoChannels = std::move(m_vetoChannels);
    channels.clear();
    vetoChannels.clear();
}

ScopedEventSubscription AppEventBus::makeScopedSubscription(EventSubscriptionId id)
{
    if (id == kInvalidEventSubscriptionId)
    {
        return {};
    }
    return ScopedEventSubscription(m_alive, id, [this](EventSubscriptionId subId) { unsubscribe(subId); });
}

EventSubscriptionId AppEventBus::subscribeActiveDocumentChanged(
    std::function<void(const ActiveDocumentChangedEvent&)> handler)
{
    return subscribeRaw<ActiveDocumentChangedEvent>(std::move(handler), m_channels);
}

EventSubscriptionId AppEventBus::subscribeSelectionChanged(
    std::function<void(const SelectionChangedEvent&)> handler)
{
    return subscribeRaw<SelectionChangedEvent>(std::move(handler), m_channels);
}

EventSubscriptionId AppEventBus::subscribeDocumentHistoryChanged(
    std::function<void(const DocumentHistoryChangedEvent&)> handler)
{
    return subscribeRaw<DocumentHistoryChangedEvent>(std::move(handler), m_channels);
}

EventSubscriptionId AppEventBus::subscribeDocumentClosing(
    std::function<void(const DocumentClosingEvent&)> handler)
{
    return subscribeRaw<DocumentClosingEvent>(std::move(handler), m_channels);
}

void AppEventBus::unsubscribe(EventSubscriptionId id)
{
    if (id == kInvalidEventSubscriptionId || !m_alive || !*m_alive)
    {
        return;
    }
    auto it = m_idToChannel.find(id);
    if (it == m_idToChannel.end())
    {
        return;
    }
    IChannel* channel = it->second;
    m_idToChannel.erase(it);
    if (channel)
    {
        channel->erase(id);
    }
}
