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
/// @brief 应用级领域事件总线：用于宿主向扩展与壳层同步发布文档生命周期、变更聚合、选区、命令与草图环境事件

#ifndef APPEVENTBUS_H
#define APPEVENTBUS_H

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

#include <QString>

#include "CommandRegistry.h"
#include "ISnapService.h"

class DmBlock;
struct DmChangeSet;
class DmDocument;
class ICommandHost;
class IDocumentView;
class SelectionSet;

/// @brief 事件订阅句柄
using EventSubscriptionId = std::uint64_t;

/// @brief 无效事件订阅句柄
inline constexpr EventSubscriptionId kInvalidEventSubscriptionId = 0;

/// @brief 选区发生变化的原因，供业务订阅方区分语义
enum class SelectionChangeReason : std::uint8_t
{
    UserIdle,        ///< 空闲态点选/框选/双击等用户主动选择（允许触发多行文字属性面板等空闲态联动）
    SelectionPhase,  ///< 先选后做命令的选择阶段（严禁触发空闲态属性面板联动）
    CommandAction,   ///< 命令内部主动加选/减选/清空（如 ModifyEntity、ModifyMText、edit.kill_all）
    Programmatic,    ///< 代码批量操作或默认原因（selectAll、selectLayer、clear 等）
    DocumentSync,    ///< 文档删除/撤销清理已失效实体
    SpaceChanged,    ///< 进入或退出块编辑导致的自动清空
};

/// @brief 交互命令或即时命令的结束结果
enum class CommandFinishOutcome : std::uint8_t
{
    Completed,   ///< 正常完成（提交、主动 finish、即时命令执行完成）
    Cancelled,   ///< 用户取消（Esc / edit.kill_all / CommandEndReason::Cancelled）
    Replaced,    ///< 被新命令替换
    ViewClosed,  ///< 视图或文档关闭
    Failed,      ///< activate() 返回 false 或工厂失败
};

// ==================== 文档生命周期事件（1–7） ====================

/// @brief 新建文档完成事件
struct DocumentCreatedEvent
{
    DmDocument* document = nullptr;
};

/// @brief 打开文档成功事件
struct DocumentOpenedEvent
{
    DmDocument* document = nullptr;
    QString filePath;
};

/// @brief 活动文档切换（或清空为无文档）事件
/// @note view、selection、host 保留原有顺序以兼容既有调用方；
///       previousDocument、activeView、activeHost 为新增语义字段。
struct ActiveDocumentChangedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    SelectionSet* selection = nullptr;
    ICommandHost* host = nullptr;
    DmDocument* previousDocument = nullptr;
    IDocumentView* activeView = nullptr;
    ICommandHost* activeHost = nullptr;
};

/// @brief 文档保存前事件（可否决）
struct DocumentSavingEvent
{
    DmDocument* document = nullptr;
    QString targetPath;
    bool isAutoSave = false;
    bool cancelled = false;
};

/// @brief 文档保存成功事件
struct DocumentSavedEvent
{
    DmDocument* document = nullptr;
    QString filePath;
    bool isAutoSave = false;
};

/// @brief 文档即将关闭事件（此时 document 指针仍有效）
struct DocumentClosingEvent
{
    DmDocument* document = nullptr;
};

/// @brief 文档已关闭事件
/// @warning documentKey 对应的文档已销毁，仅作地址键匹配使用，严禁解引用。
struct DocumentClosedEvent
{
    const void* documentKey = nullptr;
};

// ==================== 文档变更聚合事件（8–10） ====================

/// @brief 跨文档实体/符号表变更聚合事件
/// @warning changes 指向当次同步派发栈上的临时 DmChangeSet，仅在回调期间有效，禁止缓存指针。
struct DocumentChangedEvent
{
    DmDocument* document = nullptr;
    const DmChangeSet* changes = nullptr;
};

/// @brief 文档撤销/重做栈变化事件
/// @note view、selection、host 为过渡期兼容字段，待 Step 6 清理。
struct DocumentHistoryChangedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    SelectionSet* selection = nullptr;
    ICommandHost* host = nullptr;
};

/// @brief 文档活动编辑空间变化事件（editingBlock 为 nullptr 表示模型空间）
struct ActiveSpaceChangedEvent
{
    DmDocument* document = nullptr;
    DmBlock* editingBlock = nullptr;
};

// ==================== Editor / 交互域事件（11–14） ====================

/// @brief 选区变化事件
/// @note view、selection、host 保留原有顺序以兼容既有调用方；
///       reason、sourceView、sourceHost 为新增语义字段（sourceView/sourceHost 可空）。
struct SelectionChangedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    SelectionSet* selection = nullptr;
    ICommandHost* host = nullptr;
    SelectionChangeReason reason = SelectionChangeReason::Programmatic;
    IDocumentView* sourceView = nullptr;
    ICommandHost* sourceHost = nullptr;
};

/// @brief 命令即将启动事件
struct CommandStartingEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    QString commandId;
    CommandKind kind = CommandKind::None;
};

/// @brief 命令已结束事件
struct CommandEndedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    QString commandId;
    CommandKind kind = CommandKind::None;
    CommandFinishOutcome outcome = CommandFinishOutcome::Completed;
};

/// @brief 草图捕捉/约束设置变更事件
struct DraftingSettingsChangedEvent
{
    SnapMode snapMode;
};

class AppEventBus;

/// @brief RAII 事件订阅句柄；移动唯一所有权，析构或 reset() 时自动退订
/// @details 持有事件总线的 weak_ptr 存活令牌：即使总线先于订阅方销毁，
///          句柄析构也不会发生悬空指针写入。
class ScopedEventSubscription
{
public:
    ScopedEventSubscription() = default;
    ~ScopedEventSubscription() { reset(); }

    ScopedEventSubscription(const ScopedEventSubscription&) = delete;
    ScopedEventSubscription& operator=(const ScopedEventSubscription&) = delete;

    /// @brief 移动构造，接管源句柄的订阅所有权
    ScopedEventSubscription(ScopedEventSubscription&& other) noexcept;

    /// @brief 移动赋值，先释放当前订阅再接管源句柄的订阅所有权
    ScopedEventSubscription& operator=(ScopedEventSubscription&& other) noexcept;

    /// @brief 是否仍处于有效订阅状态
    explicit operator bool() const noexcept { return isActive(); }

    /// @brief 检查所属总线是否仍存活且本句柄尚未退订
    /// @return 有效返回 true
    bool isActive() const noexcept;

    /// @brief 获取底层订阅 ID；无效句柄仍可能保留原 ID，有效性请以 isActive() 为准
    /// @return 订阅 ID 或 kInvalidEventSubscriptionId
    EventSubscriptionId id() const noexcept { return m_id; }

    /// @brief 主动退订并置为无效；幂等
    void reset() noexcept;

private:
    friend class AppEventBus;

    /// @brief 由 AppEventBus 构造有效订阅句柄
    ScopedEventSubscription(std::weak_ptr<bool> busAlive,
                            EventSubscriptionId id,
                            std::function<void(EventSubscriptionId)> unsubscribe);

    std::weak_ptr<bool> m_busAlive;
    EventSubscriptionId m_id = kInvalidEventSubscriptionId;
    std::function<void(EventSubscriptionId)> m_unsubscribe;
};

/// @brief 泛型强类型同步领域事件总线
/// @details publish() / publishVetoable() 会先拷贝当前订阅列表快照再遍历，
///          且每次派发前校验总线存活与订阅仍在活表中，保证回调内新增、退订或销毁总线均安全。
/// @note 仅限 UI 主线程访问，无内部同步。
class AppEventBus
{
public:
    AppEventBus();
    ~AppEventBus();

    AppEventBus(const AppEventBus&) = delete;
    AppEventBus& operator=(const AppEventBus&) = delete;
    AppEventBus(AppEventBus&&) = delete;
    AppEventBus& operator=(AppEventBus&&) = delete;

    /// @brief 订阅任意领域事件，返回 RAII 句柄（推荐使用）
    /// @tparam Event 事件类型（须为非 const 非引用值类型）
    /// @param handler 事件回调；为空时忽略并返回无效句柄
    /// @return RAII 订阅句柄
    template <typename Event>
    [[nodiscard]] ScopedEventSubscription subscribe(std::function<void(const Event&)> handler)
    {
        static_assert(!std::is_const_v<Event> && !std::is_reference_v<Event>,
                      "Event type must be a non-const, non-reference value type");
        const EventSubscriptionId id = subscribeRaw<Event>(std::move(handler), m_channels);
        return makeScopedSubscription(id);
    }

    /// @brief 订阅可否决事件；回调返回 false 即否决本次操作并中止后续派发
    /// @tparam Event 事件类型（须为非 const 非引用值类型）
    /// @param handler 否决回调；为空时忽略并返回无效句柄
    /// @return RAII 订阅句柄
    template <typename Event>
    [[nodiscard]] ScopedEventSubscription subscribeVetoable(std::function<bool(Event&)> handler)
    {
        static_assert(!std::is_const_v<Event> && !std::is_reference_v<Event>,
                      "Event type must be a non-const, non-reference value type");
        const EventSubscriptionId id = subscribeRaw<Event>(std::move(handler), m_vetoChannels);
        return makeScopedSubscription(id);
    }

    /// @brief 同步快照发布普通事件
    /// @tparam Event 事件类型
    /// @param event 事件载荷
    template <typename Event>
    void publish(const Event& event)
    {
        static_assert(!std::is_reference_v<Event>, "Event type must not be a reference");
        using DecayEvent = std::remove_cv_t<Event>;
        using Handler = std::function<void(const DecayEvent&)>;

        const auto alive = m_alive;
        if (!alive || !*alive)
        {
            return;
        }
        auto* channel = findChannel<Handler>(m_channels, std::type_index(typeid(DecayEvent)));
        if (!channel || channel->entries.empty())
        {
            return;
        }

        const auto snapshot = channel->entries;
        for (const auto& entry : snapshot)
        {
            if (!*alive)
            {
                return;
            }
            if (channel->contains(entry.id))
            {
                (*entry.handler)(event);
            }
        }
    }

    /// @brief 同步快照发布可否决事件；任一回调返回 false 或将 cancelled 置为 true 时立即短路返回 false
    /// @tparam Event 事件类型
    /// @param event 可变事件载荷
    /// @return 全部订阅者允许（或无订阅者）返回 true；被否决或派发中总线销毁返回 false
    template <typename Event>
    bool publishVetoable(Event& event)
    {
        static_assert(!std::is_const_v<Event> && !std::is_reference_v<Event>,
                      "Event type must be a non-const, non-reference value type");
        using Handler = std::function<bool(Event&)>;

        if constexpr (requires(const Event& e) { static_cast<bool>(e.cancelled); })
        {
            if (static_cast<bool>(event.cancelled))
            {
                return false;
            }
        }

        const auto alive = m_alive;
        if (!alive || !*alive)
        {
            return false;
        }
        auto* channel = findChannel<Handler>(m_vetoChannels, std::type_index(typeid(Event)));
        if (!channel || channel->entries.empty())
        {
            return true;
        }

        const auto snapshot = channel->entries;
        for (const auto& entry : snapshot)
        {
            if (!*alive)
            {
                return false;
            }
            if (!channel->contains(entry.id))
            {
                continue;
            }

            const bool allow = (*entry.handler)(event);
            bool cancelled = !allow;
            if constexpr (requires(const Event& e) { static_cast<bool>(e.cancelled); })
            {
                cancelled = cancelled || static_cast<bool>(event.cancelled);
            }
            if (cancelled)
            {
                if constexpr (requires(Event& e) { e.cancelled = true; })
                {
                    event.cancelled = true;
                }
                return false;
            }
        }
        return true;
    }

    // ---- 过渡期兼容接口（待 Step 3–6 全部调用方迁移至 ScopedEventSubscription 后清理） ----

    /// @brief 订阅活动文档切换事件（兼容接口）
    /// @param handler 事件回调；为空时忽略并返回 kInvalidEventSubscriptionId
    /// @return 可用于 unsubscribe() 的订阅句柄
    EventSubscriptionId subscribeActiveDocumentChanged(
        std::function<void(const ActiveDocumentChangedEvent&)> handler);

    /// @brief 订阅选区变化事件（兼容接口）
    /// @param handler 事件回调；为空时忽略并返回 kInvalidEventSubscriptionId
    /// @return 可用于 unsubscribe() 的订阅句柄
    EventSubscriptionId subscribeSelectionChanged(
        std::function<void(const SelectionChangedEvent&)> handler);

    /// @brief 订阅文档撤销/重做历史变化事件（兼容接口）
    /// @param handler 事件回调；为空时忽略并返回 kInvalidEventSubscriptionId
    /// @return 可用于 unsubscribe() 的订阅句柄
    EventSubscriptionId subscribeDocumentHistoryChanged(
        std::function<void(const DocumentHistoryChangedEvent&)> handler);

    /// @brief 订阅文档关闭事件（兼容接口）
    /// @param handler 事件回调；为空时忽略并返回 kInvalidEventSubscriptionId
    /// @return 可用于 unsubscribe() 的订阅句柄
    EventSubscriptionId subscribeDocumentClosing(
        std::function<void(const DocumentClosingEvent&)> handler);

    /// @brief 取消指定句柄的订阅；无效或已取消的句柄会被安全忽略
    /// @param id 订阅句柄
    void unsubscribe(EventSubscriptionId id);

private:
    /// @brief 类型擦除的事件频道基类
    struct IChannel
    {
        virtual ~IChannel() = default;

        /// @brief 按 ID 移除订阅条目
        /// @return 找到并移除返回 true
        virtual bool erase(EventSubscriptionId id) = 0;
    };

    /// @brief 指定回调签名的事件频道实现
    template <typename Handler>
    struct TypedChannel final : IChannel
    {
        struct Entry
        {
            EventSubscriptionId id = kInvalidEventSubscriptionId;
            std::shared_ptr<Handler> handler;
        };

        std::vector<Entry> entries;

        bool erase(EventSubscriptionId id) override
        {
            auto it = std::find_if(entries.begin(), entries.end(),
                                   [id](const Entry& entry) { return entry.id == id; });
            if (it == entries.end())
            {
                return false;
            }
            // 先把回调移出容器并删除槽位，再于退出作用域时销毁回调，
            // 防止回调析构期间重入修改同一个 entries 向量。
            std::shared_ptr<Handler> released = std::move(it->handler);
            entries.erase(it);
            return true;
        }

        bool contains(EventSubscriptionId id) const
        {
            return std::any_of(entries.begin(), entries.end(),
                               [id](const Entry& entry) { return entry.id == id; });
        }
    };

    using ChannelMap = std::unordered_map<std::type_index, std::unique_ptr<IChannel>>;

    /// @brief 查找已存在的强类型频道
    template <typename Handler>
    static TypedChannel<Handler>* findChannel(const ChannelMap& channels, const std::type_index& key)
    {
        auto it = channels.find(key);
        if (it == channels.end())
        {
            return nullptr;
        }
        return static_cast<TypedChannel<Handler>*>(it->second.get());
    }

    /// @brief 查找或创建指定事件类型的强类型频道
    template <typename Handler>
    static TypedChannel<Handler>& getOrCreateChannel(ChannelMap& channels, const std::type_index& key)
    {
        auto it = channels.find(key);
        if (it == channels.end())
        {
            auto channel = std::make_unique<TypedChannel<Handler>>();
            auto* raw = channel.get();
            channels.emplace(key, std::move(channel));
            return *raw;
        }
        return *static_cast<TypedChannel<Handler>*>(it->second.get());
    }

    /// @brief 向指定频道表注册回调并返回底层 ID
    template <typename Event, typename Handler>
    EventSubscriptionId subscribeRaw(Handler handler, ChannelMap& channels)
    {
        if (!handler || !m_alive || !*m_alive)
        {
            return kInvalidEventSubscriptionId;
        }
        const EventSubscriptionId id = m_nextId++;
        auto& channel = getOrCreateChannel<Handler>(channels, std::type_index(typeid(Event)));
        channel.entries.push_back({id, std::make_shared<Handler>(std::move(handler))});
        m_idToChannel.emplace(id, &channel);
        return id;
    }

    /// @brief 将底层订阅 ID 包装为受存活令牌保护的 RAII 句柄
    ScopedEventSubscription makeScopedSubscription(EventSubscriptionId id);

    std::shared_ptr<bool> m_alive;
    EventSubscriptionId m_nextId = 1;
    ChannelMap m_channels;
    ChannelMap m_vetoChannels;
    std::unordered_map<EventSubscriptionId, IChannel*> m_idToChannel;
};

#endif  // APPEVENTBUS_H
