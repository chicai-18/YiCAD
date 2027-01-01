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

/// @file ExclusiveCommandBus.cpp
/// @brief ExclusiveCommandBus 的实现

#include "ExclusiveCommandBus.h"

#include <QTimer>

#include "CommandRegistry.h"
#include "HostUiService.h"
#include "ICommandHost.h"
#include "IEditMode.h"
#include "ViewToolControl.h"

ExclusiveCommandBus::DispatchScope::DispatchScope(ExclusiveCommandBus* bus)
    : m_bus(bus)
{
    if (m_bus)
    {
        m_bus->enterScope();
    }
}

ExclusiveCommandBus::DispatchScope::~DispatchScope()
{
    if (m_bus)
    {
        m_bus->leaveScope();
    }
}

namespace
{
/// @brief 将外部结束原因映射为领域事件的命令结束结果
/// @param reason 外部结束原因
/// @return 对应的 CommandFinishOutcome
CommandFinishOutcome toFinishOutcome(CommandEndReason reason) noexcept
{
    switch (reason)
    {
    case CommandEndReason::Replaced:
        return CommandFinishOutcome::Replaced;
    case CommandEndReason::Cancelled:
        return CommandFinishOutcome::Cancelled;
    case CommandEndReason::ViewClosing:
        return CommandFinishOutcome::ViewClosed;
    }
    return CommandFinishOutcome::Completed;
}
}  // namespace

ExclusiveCommandBus::ExclusiveCommandBus(ICommandHost& host, AppEventBus* eventBus)
    : m_host(host)
    , m_eventBus(eventBus)
{
}

ExclusiveCommandBus::~ExclusiveCommandBus()
{
    m_inCallback = false;
    m_callbackEndReason.reset();
    m_pendingOutcome = CommandFinishOutcome::ViewClosed;
    finishActive();
    exitEditMode();
    m_retired.clear();
    m_retiredModes.clear();
}

QString ExclusiveCommandBus::activeCommandId() const
{
    return m_active ? m_active->commandId() : QString();
}

bool ExclusiveCommandBus::start(std::unique_ptr<IExclusiveCommand> command)
{
    if (!command || m_inCallback)
    {
        return false;
    }
    // 先按 5.1 节请当前命令让位，被否决时丢弃新命令；编辑模式不受影响，新命令叠在它上面
    if (!endCommand(CommandEndReason::Replaced))
    {
        return false;
    }

    m_active = std::move(command);
    m_finishPending = false;
    m_pendingOutcome = CommandFinishOutcome::Completed;
    m_optionsVisible = false;
    ++m_generation;
    const unsigned startGeneration = m_generation;
    const QString startingCommandId = m_active->commandId();
    emit commandStarting();
    if (m_eventBus)
    {
        m_eventBus->publish(CommandStartingEvent{
            .document = m_host.document(),
            .view = m_host.view(),
            .commandId = startingCommandId,
            .kind = CommandKind::Exclusive,
        });
    }
    // 回调期间若已结束或替换当前命令，则不再激活旧命令
    if (!m_active || m_generation != startGeneration)
    {
        return false;
    }
    // 编辑模式里启动的命令叠在模式之上：收起模式的界面，命令结束后恢复
    if (m_mode)
    {
        m_mode->suspendMode();
    }

    // 激活期间请求的结束（已有选择集时直接完成的命令）延迟到激活返回后
    enterScope();
    const bool activated = m_active && m_active->activate(m_host) && m_active->isActive();
    if (!activated && m_active)
    {
        m_pendingOutcome = CommandFinishOutcome::Failed;
        m_finishPending = true;
    }
    else if (activated && !m_finishPending && m_active->autoShowOptions())
    {
        showCommandOptions(m_active.get(), false);
    }
    leaveScope();
    return activated;
}

void ExclusiveCommandBus::requestFinish(IExclusiveCommand* command)
{
    if (!command || command != m_active.get())
    {
        return;
    }
    // 若在 onEndRequested(reason) 回调内部自结束，保留外部结束原因而非 Completed
    m_pendingOutcome = m_callbackEndReason.has_value()
        ? toFinishOutcome(*m_callbackEndReason)
        : CommandFinishOutcome::Completed;
    m_finishPending = true;
    if (m_scopeDepth > 0)
    {
        return;
    }
    // 分发范围之外（如选项条按钮）：调用方就是命令自己，不能当场销毁它
    const unsigned generation = m_generation;
    QTimer::singleShot(0, this, [this, generation]()
    {
        if (generation == m_generation && m_finishPending && m_scopeDepth == 0)
        {
            finishActive();
        }
    });
}

void ExclusiveCommandBus::showCommandOptions(IExclusiveCommand* command, bool update)
{
    if (!command || command != m_active.get() || m_finishPending)
    {
        return;
    }
    if (!CommandRegistry::instance().commandOptionsFactory(command->commandId()))
    {
        return;
    }
    m_optionsVisible = true;
    HOSTUISERVICE->requestCommandOptions(command, true, update);
}

void ExclusiveCommandBus::hideCommandOptions(IExclusiveCommand* command)
{
    if (!command || command != m_active.get() || !m_optionsVisible)
    {
        return;
    }
    m_optionsVisible = false;
    HOSTUISERVICE->requestCommandOptions(command, false);
}

bool ExclusiveCommandBus::endCommand(CommandEndReason reason)
{
    if (m_inCallback)
    {
        // 回调里弹出的对话框的事件循环中又请求结束：忽略（5.1 节）
        return false;
    }
    if (!approveCommand(reason))
    {
        return false;
    }
    m_pendingOutcome = toFinishOutcome(reason);
    finishActive();
    return true;
}

bool ExclusiveCommandBus::endAll(CommandEndReason reason)
{
    if (m_inCallback)
    {
        return false;
    }
    // 先问命令、再问模式，都同意后才结束：模式否决时命令也继续（命令在回调里已自己结束的除外）
    if (!approveCommand(reason) || !approveMode(reason))
    {
        return false;
    }
    m_pendingOutcome = toFinishOutcome(reason);
    finishActive();
    exitEditMode();
    return true;
}

bool ExclusiveCommandBus::approveCommand(CommandEndReason reason)
{
    if (!m_active)
    {
        return true;
    }
    bool approved = false;
    {
        // 回调里命令自己请求的结束，延迟到回调返回后
        DispatchScope scope(this);
        m_inCallback = true;
        m_callbackEndReason = reason;
        approved = m_active->onEndRequested(reason);
        m_callbackEndReason.reset();
        m_inCallback = false;
    }
    return approved || reason == CommandEndReason::ViewClosing;
}

bool ExclusiveCommandBus::approveMode(CommandEndReason reason)
{
    if (!m_mode)
    {
        return true;
    }
    bool approved = false;
    {
        DispatchScope scope(this);
        m_inCallback = true;
        approved = m_mode->onEndRequested(reason);
        m_inCallback = false;
    }
    return approved || reason == CommandEndReason::ViewClosing;
}

void ExclusiveCommandBus::enterEditMode(std::unique_ptr<IEditMode> mode)
{
    if (!mode)
    {
        return;
    }
    exitEditMode();
    m_mode = std::move(mode);
    m_exitModePending = false;
    m_host.viewToolControl()->activateAtBottom(m_mode.get());
    if (!m_active)
    {
        m_mode->resumeMode();
    }
}

void ExclusiveCommandBus::requestExitEditMode(IEditMode* mode)
{
    if (!mode || mode != m_mode.get())
    {
        return;
    }
    m_exitModePending = true;
    if (m_scopeDepth > 0)
    {
        return;
    }
    // 分发范围之外（如选项条按钮）：调用方就是模式自己，不能当场销毁它
    QTimer::singleShot(0, this, [this]()
    {
        if (m_exitModePending && m_scopeDepth == 0)
        {
            exitEditMode();
        }
    });
}

void ExclusiveCommandBus::exitEditMode()
{
    m_exitModePending = false;
    if (!m_mode)
    {
        return;
    }
    std::unique_ptr<IEditMode> mode = std::move(m_mode);
    m_host.viewToolControl()->deactivate(mode.get());
    mode->onExit();
    if (m_scopeDepth > 0)
    {
        m_retiredModes.push_back(std::move(mode));
    }
}

void ExclusiveCommandBus::finishActive()
{
    m_finishPending = false;
    if (!m_active)
    {
        return;
    }

    const CommandFinishOutcome outcome = m_pendingOutcome;
    m_pendingOutcome = CommandFinishOutcome::Completed;

    // 先收起选项条：选项条析构时可能读取命令保存配置（如 UICloudLineOptions），
    // 必须在命令停用/销毁前完成，且早于 m_mode->resumeMode() 以免隐藏编辑模式的选项条容器
    if (m_optionsVisible)
    {
        m_optionsVisible = false;
        HOSTUISERVICE->requestCommandOptions(m_active.get(), false);
    }

    const QString endedCommandId = m_active->commandId();
    // 先把 m_active 移出再 deactivate()：回调里查询总线时它已不是活动命令
    std::unique_ptr<IExclusiveCommand> command = std::move(m_active);
    command->deactivate();
    emit commandFinished();
    // 回到编辑模式
    if (m_mode)
    {
        m_mode->resumeMode();
    }

    if (m_scopeDepth > 0)
    {
        // 它的工具可能还在这次分发的调用栈上，范围结束时再销毁
        m_retired.push_back(std::move(command));
    }
    else
    {
        command.reset();
    }

    // 在停用、视图回收与编辑模式恢复全部完成后再发布领域事件，避免订阅者重入扰乱状态
    if (m_eventBus)
    {
        m_eventBus->publish(CommandEndedEvent{
            .document = m_host.document(),
            .view = m_host.view(),
            .commandId = endedCommandId,
            .kind = CommandKind::Exclusive,
            .outcome = outcome,
        });
    }
}

void ExclusiveCommandBus::enterScope()
{
    ++m_scopeDepth;
}

void ExclusiveCommandBus::leaveScope()
{
    if (--m_scopeDepth > 0)
    {
        return;
    }
    if (m_finishPending)
    {
        finishActive();
    }
    if (m_exitModePending)
    {
        exitEditMode();
    }
    m_retired.clear();
    m_retiredModes.clear();
}
