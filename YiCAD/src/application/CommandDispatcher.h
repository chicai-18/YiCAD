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

/// @file CommandDispatcher.h
/// @brief 全局命令路由器：按命令作用域、可用性与打断策略统一分派命令

#ifndef COMMANDDISPATCHER_H
#define COMMANDDISPATCHER_H

#include <optional>

#include <QMetaType>
#include <QObject>
#include <QString>

#include "CommandArgs.h"
#include "CommandRegistry.h"

class AppEventBus;
class ICommandHost;
class IDocumentManager;

/// @brief 命令派发结果状态
enum class DispatchStatus
{
    Executed,           ///< 即时命令已执行
    Started,            ///< 交互命令已在目标视图命令总线启动
    NotFound,           ///< 命令 ID 未注册
    Disabled,           ///< 不满足作用域或 canExecute 判定
    NoTargetView,       ///< 交互命令没有可用的目标 ICommandHost
    BlockedByInterrupt, ///< 被前序打断检查否决，或 startCommand 被否决/激活失败
    RejectedByFactory   ///< 交互命令工厂返回空指针
};

Q_DECLARE_METATYPE(DispatchStatus)

/// @brief 一次命令派发请求
struct CommandRequest
{
    QString commandId;                  ///< 命令 ID
    CommandArgs args;                   ///< 结构化参数包
    ICommandHost* targetHost = nullptr; ///< 目标命令宿主；为空时取 IDocumentManager 当前活动上下文
};

/// @brief 应用级全局命令路由器（零 QWidget / 零 UIView.h 依赖）
class CommandDispatcher : public QObject
{
    Q_OBJECT

public:
    /// @brief 构造全局命令路由器
    /// @param documents 打开图纸管理器（可为空，此时仅支持无文档应用级命令或显式 targetHost）
    /// @param eventBus 应用级领域事件总线（可为空）；即时命令起止事件由此总线发布
    /// @param registry 命令注册表，默认使用全局单例
    /// @param parent 父对象
    explicit CommandDispatcher(IDocumentManager* documents = nullptr,
                               AppEventBus* eventBus = nullptr,
                               CommandRegistry& registry = CommandRegistry::instance(),
                               QObject* parent = nullptr);

    /// @brief 设置或替换即时命令起止事件的发布总线
    /// @param eventBus 应用级领域事件总线（可为空）；非空时生命周期须覆盖本对象
    void setEventBus(AppEventBus* eventBus) noexcept { m_eventBus = eventBus; }

    /// @brief 按请求派发命令
    /// @param request 命令请求
    /// @return 派发结果状态
    DispatchStatus dispatch(const CommandRequest& request);

    /// @brief 便捷派发接口
    /// @param commandId 命令 ID
    /// @param args 结构化参数包
    /// @return 派发结果状态
    DispatchStatus dispatch(const QString& commandId, CommandArgs args = {});

    /// @brief 查询命令在当前或指定宿主上下文下是否可执行
    /// @param commandId 命令 ID
    /// @param targetHost 目标命令宿主；为空时取当前活动上下文
    /// @return 可执行返回 true
    bool canExecute(const QString& commandId, ICommandHost* targetHost = nullptr) const;

    /// @brief 查询切换型命令在当前或指定宿主上下文下的勾选状态
    /// @param commandId 命令 ID
    /// @param targetHost 目标命令宿主；为空时取当前活动上下文
    /// @return 非切换型或未注册返回 std::nullopt
    std::optional<bool> isChecked(const QString& commandId, ICommandHost* targetHost = nullptr) const;

    /// @brief 最近一次成功执行且允许记入历史的命令 ID
    /// @return 命令 ID，无记录时为空串
    QString lastCommandId() const;

    /// @brief 获取关联的命令注册表
    /// @return 命令注册表的只读引用
    const CommandRegistry& registry() const;

    /// @brief 通知外部监听器命令可用性/勾选状态可能已变化
    void notifyStatesChanged();

signals:
    /// @brief 命令成功派发后发出
    /// @param commandId 已派发的命令 ID
    /// @param status 派发结果（Started 或 Executed）
    void commandDispatched(const QString& commandId, DispatchStatus status);

    /// @brief 命令可用性或勾选状态可能发生变化时发出
    void commandStatesChanged();

private:
    /// @brief 根据显式宿主或 IDocumentManager 构造只读查询上下文
    CommandQueryContext buildQueryContext(ICommandHost* targetHost) const;

    IDocumentManager* m_documents = nullptr;
    AppEventBus* m_eventBus = nullptr;
    CommandRegistry& m_registry;
    QString m_lastCommandId;
};

#endif  // COMMANDDISPATCHER_H
