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

/// @file CommandLineController.cpp
/// @brief 命令行输入解释器的实现

#include "CommandLineController.h"

#include "CommandDispatcher.h"
#include "CommandRegistry.h"
#include "Commands.h"
#include "DmSettings.h"
#include "ExclusiveCommandBus.h"
#include "GuiCommandEvent.h"
#include "ICommandHost.h"
#include "IDocumentManager.h"

CommandLineController::CommandLineController(CommandDispatcher& dispatcher,
                                             IDocumentManager* documents,
                                             Commands* commands,
                                             QObject* parent)
    : QObject(parent)
    , m_dispatcher(dispatcher)
    , m_documents(documents)
    , m_commands(commands)
{
}

void CommandLineController::setToggleFreeSnapOnSpaceOverride(std::optional<bool> enabled)
{
    m_toggleFreeSnapOverride = enabled;
}

QString CommandLineController::resolveRegisteredCommandId(const QString& token) const
{
    Commands* cmds = m_commands ? m_commands : COMMANDS;
    const CommandRegistry& registry = m_dispatcher.registry();

    const QString configured = cmds ? cmds->cmdToCommand(token) : QString();
    if (!configured.isEmpty())
    {
        return registry.hasCommand(configured) ? configured : QString();
    }
    return registry.commandForAlias(token);
}

CommandLineOutcome CommandLineController::submit(const QString& rawInput)
{
    ICommandHost* host = m_documents ? m_documents->currentCommandHost() : nullptr;

    // 1. 空输入策略：切换自由捕捉或重复上一条命令
    if (rawInput.isEmpty())
    {
        const bool toggleFreeSnap = m_toggleFreeSnapOverride.has_value()
                                        ? *m_toggleFreeSnapOverride
                                        : (DMSETTINGS->readNumEntry("/Keyboard/ToggleFreeSnapOnSpace", true) != 0);
        if (toggleFreeSnap)
        {
            m_dispatcher.dispatch(QStringLiteral("snap.free"));
            return CommandLineOutcome::EmptyHandled;
        }

        ExclusiveCommandBus* bus = host ? host->commandBus() : nullptr;
        const bool hasActiveCommand = bus && bus->hasActiveCommand();
        const QString lastId = m_dispatcher.lastCommandId();
        if (host && !hasActiveCommand && !lastId.isEmpty())
        {
            m_dispatcher.dispatch(lastId);
            return CommandLineOutcome::Dispatched;
        }
        return CommandLineOutcome::EmptyHandled;
    }

    // 2. escape 回退当前活动命令或编辑模式步骤
    const QString lower = rawInput.toLower();
    const QString translatedEscape = tr("escape", "escape, go back from action steps").toLower();
    if (lower == QLatin1String("escape") || lower == translatedEscape)
    {
        if (host)
        {
            host->back();
        }
        return CommandLineOutcome::HandledByActiveCommand;
    }

    // 3. 透明命令前缀 (')：仅放行 Instant + KeepAll 命令，跳过活动命令消费且不打断当前命令
    if (rawInput.startsWith(QLatin1Char('\'')) && rawInput.size() > 1)
    {
        const QString inner = rawInput.mid(1);
        const QString transparentId = resolveRegisteredCommandId(inner);
        const CommandRegistry& registry = m_dispatcher.registry();
        if (!transparentId.isEmpty() &&
            registry.kind(transparentId) == CommandKind::Instant &&
            registry.instantInterrupt(transparentId) == InstantInterrupt::KeepAll)
        {
            m_dispatcher.dispatch(transparentId);
            return CommandLineOutcome::Dispatched;
        }
    }

    // 4. 交给当前活动命令或编辑模式消费
    if (host)
    {
        GuiCommandEvent e(rawInput);
        host->commandEvent(&e);
        if (e.isAccepted())
        {
            return CommandLineOutcome::HandledByActiveCommand;
        }
    }

    // 5. 解析新命令：keyconfig.xml 优先于注册表别名；被 keyconfig 认领但未注册时保持静默
    Commands* cmds = m_commands ? m_commands : COMMANDS;
    const CommandRegistry& registry = m_dispatcher.registry();
    const QString configured = cmds ? cmds->cmdToCommand(rawInput) : QString();
    if (!configured.isEmpty())
    {
        if (registry.hasCommand(configured))
        {
            m_dispatcher.dispatch(configured);
            return CommandLineOutcome::Dispatched;
        }
        return CommandLineOutcome::ClaimedUnregistered;
    }

    const QString aliasId = registry.commandForAlias(rawInput);
    if (!aliasId.isEmpty())
    {
        m_dispatcher.dispatch(aliasId);
        return CommandLineOutcome::Dispatched;
    }

    return CommandLineOutcome::Unknown;
}
