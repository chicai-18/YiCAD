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

/// @file CommandDispatcher.cpp
/// @brief 全局命令路由器的实现

#include "CommandDispatcher.h"

#include <utility>

#include "AppEventBus.h"
#include "GuiDocumentView.h"
#include "ICommandHost.h"
#include "IDocumentManager.h"
#include "IExclusiveCommand.h"

CommandDispatcher::CommandDispatcher(IDocumentManager* documents,
                                     AppEventBus* eventBus,
                                     CommandRegistry& registry,
                                     QObject* parent)
    : QObject(parent)
    , m_documents(documents)
    , m_eventBus(eventBus)
    , m_registry(registry)
{
}

CommandQueryContext CommandDispatcher::buildQueryContext(ICommandHost* targetHost) const
{
    CommandQueryContext qctx;
    if (targetHost)
    {
        qctx.host = targetHost;
        qctx.document = targetHost->document();
        qctx.view = targetHost->view();
        qctx.selection = targetHost->selection();
        return qctx;
    }

    if (m_documents)
    {
        qctx.document = m_documents->currentDocument();
        qctx.view = m_documents->currentDocumentView();
        qctx.selection = m_documents->currentSelection();
        qctx.host = m_documents->currentCommandHost();
        if (qctx.host)
        {
            if (!qctx.document)
            {
                qctx.document = qctx.host->document();
            }
            if (!qctx.view)
            {
                qctx.view = qctx.host->view();
            }
            if (!qctx.selection)
            {
                qctx.selection = qctx.host->selection();
            }
        }
    }
    return qctx;
}

DispatchStatus CommandDispatcher::dispatch(const CommandRequest& request)
{
    const CommandKind cmdKind = m_registry.kind(request.commandId);
    if (cmdKind == CommandKind::None)
    {
        return DispatchStatus::NotFound;
    }

    const CommandQueryContext qctx = buildQueryContext(request.targetHost);
    if (!m_registry.canExecute(request.commandId, qctx))
    {
        return DispatchStatus::Disabled;
    }

    CommandContext ctx;
    ctx.document = qctx.document;
    ctx.view = qctx.view;
    ctx.selection = qctx.selection;
    ctx.args = request.args;
    ctx.host = qctx.host;

    const bool shouldRecord = m_registry.recordInHistory(request.commandId);

    switch (cmdKind)
    {
    case CommandKind::Exclusive:
    {
        if (!ctx.host)
        {
            return DispatchStatus::NoTargetView;
        }
        if (m_registry.exclusiveInterrupt(request.commandId) == ExclusiveInterrupt::EndAll &&
            !ctx.host->prepareInstantCommand(InstantInterrupt::EndAll))
        {
            return DispatchStatus::BlockedByInterrupt;
        }
        std::unique_ptr<IExclusiveCommand> cmd = m_registry.createCommand(request.commandId, ctx);
        if (!cmd)
        {
            return DispatchStatus::RejectedByFactory;
        }
        if (!ctx.host->startCommand(std::move(cmd)))
        {
            return DispatchStatus::BlockedByInterrupt;
        }
        if (shouldRecord)
        {
            m_lastCommandId = request.commandId;
        }
        emit commandDispatched(request.commandId, DispatchStatus::Started);
        emit commandStatesChanged();
        return DispatchStatus::Started;
    }

    case CommandKind::Instant:
    {
        if (ctx.host && !ctx.host->prepareInstantCommand(m_registry.instantInterrupt(request.commandId)))
        {
            return DispatchStatus::BlockedByInterrupt;
        }
        if (m_eventBus)
        {
            m_eventBus->publish(CommandStartingEvent{
                .document = ctx.document,
                .view = ctx.view,
                .commandId = request.commandId,
                .kind = CommandKind::Instant,
            });
        }
        const bool ran = m_registry.runInstant(request.commandId, ctx);
        if (m_eventBus)
        {
            m_eventBus->publish(CommandEndedEvent{
                .document = ctx.document,
                .view = ctx.view,
                .commandId = request.commandId,
                .kind = CommandKind::Instant,
                .outcome = ran ? CommandFinishOutcome::Completed : CommandFinishOutcome::Failed,
            });
        }
        if (!ran)
        {
            return DispatchStatus::NotFound;
        }
        if (shouldRecord)
        {
            m_lastCommandId = request.commandId;
        }
        emit commandDispatched(request.commandId, DispatchStatus::Executed);
        emit commandStatesChanged();
        return DispatchStatus::Executed;
    }

    case CommandKind::None:
        break;
    }

    return DispatchStatus::NotFound;
}

DispatchStatus CommandDispatcher::dispatch(const QString& commandId, CommandArgs args)
{
    CommandRequest request;
    request.commandId = commandId;
    request.args = std::move(args);
    return dispatch(request);
}

bool CommandDispatcher::canExecute(const QString& commandId, ICommandHost* targetHost) const
{
    return m_registry.canExecute(commandId, buildQueryContext(targetHost));
}

std::optional<bool> CommandDispatcher::isChecked(const QString& commandId, ICommandHost* targetHost) const
{
    return m_registry.isChecked(commandId, buildQueryContext(targetHost));
}

QString CommandDispatcher::lastCommandId() const
{
    return m_lastCommandId;
}

const CommandRegistry& CommandDispatcher::registry() const
{
    return m_registry;
}

void CommandDispatcher::notifyStatesChanged()
{
    emit commandStatesChanged();
}
