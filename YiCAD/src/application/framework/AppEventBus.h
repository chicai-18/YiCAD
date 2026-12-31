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

/// @file AppEventBus.h
/// @brief 应用级领域事件总线：用于宿主向扩展与壳层同步发布文档、选区与历史变化事件

#ifndef APPEVENTBUS_H
#define APPEVENTBUS_H

#include <cstdint>
#include <functional>
#include <vector>

class DmDocument;
class ICommandHost;
class IDocumentView;
class SelectionSet;

/// @brief 事件订阅句柄
using EventSubscriptionId = std::uint64_t;

/// @brief 无效事件订阅句柄
inline constexpr EventSubscriptionId kInvalidEventSubscriptionId = 0;

/// @brief 活动文档切换（或清空为无文档）事件
struct ActiveDocumentChangedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    SelectionSet* selection = nullptr;
    ICommandHost* host = nullptr;
};

/// @brief 当前视图选区变化事件
struct SelectionChangedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    SelectionSet* selection = nullptr;
    ICommandHost* host = nullptr;
};

/// @brief 文档撤销/重做栈变化事件
struct DocumentHistoryChangedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    SelectionSet* selection = nullptr;
    ICommandHost* host = nullptr;
};

/// @brief 文档即将关闭事件
struct DocumentClosingEvent
{
    DmDocument* document = nullptr;
};

/// @brief 强类型同步领域事件总线
/// @details publish() 会先拷贝当前订阅列表快照再遍历，且每次派发前校验订阅仍有效，
///          保证回调内新增订阅或退订不会引发迭代器失效或误触发已退订回调。
/// @note 仅限 UI 主线程访问，无内部同步。
class AppEventBus
{
public:
    AppEventBus() = default;
    ~AppEventBus() = default;

    AppEventBus(const AppEventBus&) = delete;
    AppEventBus& operator=(const AppEventBus&) = delete;

    /// @brief 订阅活动文档切换事件
    /// @param handler 事件回调；为空时忽略并返回 kInvalidEventSubscriptionId
    /// @return 可用于 unsubscribe() 的订阅句柄
    EventSubscriptionId subscribeActiveDocumentChanged(
        std::function<void(const ActiveDocumentChangedEvent&)> handler);

    /// @brief 订阅选区变化事件
    /// @param handler 事件回调；为空时忽略并返回 kInvalidEventSubscriptionId
    /// @return 可用于 unsubscribe() 的订阅句柄
    EventSubscriptionId subscribeSelectionChanged(
        std::function<void(const SelectionChangedEvent&)> handler);

    /// @brief 订阅文档撤销/重做历史变化事件
    /// @param handler 事件回调；为空时忽略并返回 kInvalidEventSubscriptionId
    /// @return 可用于 unsubscribe() 的订阅句柄
    EventSubscriptionId subscribeDocumentHistoryChanged(
        std::function<void(const DocumentHistoryChangedEvent&)> handler);

    /// @brief 订阅文档关闭事件
    /// @param handler 事件回调；为空时忽略并返回 kInvalidEventSubscriptionId
    /// @return 可用于 unsubscribe() 的订阅句柄
    EventSubscriptionId subscribeDocumentClosing(
        std::function<void(const DocumentClosingEvent&)> handler);

    /// @brief 取消指定句柄的订阅；无效或已取消的句柄会被安全忽略
    /// @param id 订阅句柄
    void unsubscribe(EventSubscriptionId id);

    /// @brief 同步发布活动文档切换事件
    void publish(const ActiveDocumentChangedEvent& event);

    /// @brief 同步发布选区变化事件
    void publish(const SelectionChangedEvent& event);

    /// @brief 同步发布文档撤销/重做历史变化事件
    void publish(const DocumentHistoryChangedEvent& event);

    /// @brief 同步发布文档关闭事件
    void publish(const DocumentClosingEvent& event);

private:
    template <typename Event>
    struct Entry
    {
        EventSubscriptionId id = kInvalidEventSubscriptionId;
        std::function<void(const Event&)> handler;
    };

    EventSubscriptionId m_nextId = 1;
    std::vector<Entry<ActiveDocumentChangedEvent>> m_activeDocumentChanged;
    std::vector<Entry<SelectionChangedEvent>> m_selectionChanged;
    std::vector<Entry<DocumentHistoryChangedEvent>> m_documentHistoryChanged;
    std::vector<Entry<DocumentClosingEvent>> m_documentClosing;
};

#endif  // APPEVENTBUS_H
