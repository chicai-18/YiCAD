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

/// @file CoreCommands.cpp
/// @brief 宿主内置命令注册器的实现

#include "CoreCommands.h"

#include <utility>

#include <QCoreApplication>

#include "DmDocument.h"
#include "DraftingSettings.h"
#include "GuiDocumentView.h"
#include "HostUiService.h"
#include "ICommandHost.h"
#include "IDocumentManager.h"
#include "IDocumentView.h"
#include "SelectionSet.h"

CoreCommandsScope::CoreCommandsScope(DraftingSettings& draftingSettings,
                                     IDocumentManager* documents,
                                     CommandRegistry& registry)
    : m_registry(registry)
{
    auto registerCore = [this](const QString& id, InstantCommand action, CommandInfo info)
    {
        info.instantInterrupt = InstantInterrupt::KeepAll;
        info.recordInHistory = false;
        if (m_registry.registerInstantCommand(id, std::move(action), std::move(info)))
        {
            m_registeredIds.append(id);
        }
    };

    registerCore(
        QStringLiteral("edit.kill_all"),
        [](const CommandContext& ctx)
        {
            if (!ctx.host)
            {
                return;
            }
            // 被命令否决时保持当前命令与选择集不变
            if (!ctx.host->killAllActions())
            {
                return;
            }
            if (ctx.selection)
            {
                SelectionSet::ScopedSelectionReason reason(ctx.selection, SelectionChangeReason::CommandAction);
                ctx.selection->clear();
            }
        },
        {.scope = CommandScope::View});

    registerCore(
        QStringLiteral("snap.free"),
        [&draftingSettings](const CommandContext&) { draftingSettings.toggleSnapFree(); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.snapMode().snapFree; },
        });

    registerCore(
        QStringLiteral("snap.grid"),
        [&draftingSettings](const CommandContext&) { draftingSettings.toggleSnapGrid(); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.snapMode().snapGrid; },
        });

    registerCore(
        QStringLiteral("snap.endpoint"),
        [&draftingSettings](const CommandContext&) { draftingSettings.toggleSnapEndpoint(); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.snapMode().snapEndpoint; },
        });

    registerCore(
        QStringLiteral("snap.on_entity"),
        [&draftingSettings](const CommandContext&) { draftingSettings.toggleSnapOnEntity(); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.snapMode().snapOnEntity; },
        });

    registerCore(
        QStringLiteral("snap.center"),
        [&draftingSettings](const CommandContext&) { draftingSettings.toggleSnapCenter(); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.snapMode().snapCenter; },
        });

    registerCore(
        QStringLiteral("snap.middle"),
        [&draftingSettings](const CommandContext&) { draftingSettings.toggleSnapMiddle(); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.snapMode().snapMiddle; },
        });

    registerCore(
        QStringLiteral("snap.intersection"),
        [&draftingSettings](const CommandContext&) { draftingSettings.toggleSnapIntersection(); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.snapMode().snapIntersection; },
        });

    registerCore(
        QStringLiteral("restrict.nothing"),
        [&draftingSettings](const CommandContext&) { draftingSettings.setRestriction(DM::RestrictNothing); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.restriction() == DM::RestrictNothing; },
        });

    registerCore(
        QStringLiteral("restrict.orthogonal"),
        [&draftingSettings](const CommandContext&) { draftingSettings.setRestriction(DM::RestrictOrthogonal); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.restriction() == DM::RestrictOrthogonal; },
        });

    registerCore(
        QStringLiteral("restrict.horizontal"),
        [&draftingSettings](const CommandContext&) { draftingSettings.setRestriction(DM::RestrictHorizontal); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.restriction() == DM::RestrictHorizontal; },
        });

    registerCore(
        QStringLiteral("restrict.vertical"),
        [&draftingSettings](const CommandContext&) { draftingSettings.setRestriction(DM::RestrictVertical); },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.restriction() == DM::RestrictVertical; },
        });

    registerCore(
        QStringLiteral("restrict.toggle_orthogonal"),
        [&draftingSettings](const CommandContext&)
        {
            const bool enabled = draftingSettings.toggleOrthogonal();
            HOSTUISERVICE->commandMessage(
                enabled ? QCoreApplication::translate("CoreCommands", "orthogonal: open")
                        : QCoreApplication::translate("CoreCommands", "orthogonal: close"));
        },
        {
            .scope = CommandScope::Application,
            .isChecked = [&draftingSettings](const CommandQueryContext&) -> std::optional<bool>
            { return draftingSettings.restriction() == DM::RestrictOrthogonal; },
        });

    registerCore(
        QStringLiteral("view.grid"),
        [documents](const CommandContext& ctx)
        {
            if (!ctx.document)
            {
                return;
            }
            IDocumentView* targetView = ctx.view;
            if (!targetView && documents)
            {
                for (GuiDocumentView* view : documents->documentViews())
                {
                    if (view && view->getDocument() == ctx.document)
                    {
                        targetView = view;
                        break;
                    }
                }
            }
            if (!targetView)
            {
                return;
            }
            const bool nextGrid = !targetView->isGridOn();
            bool updatedAny = false;
            if (documents)
            {
                for (GuiDocumentView* view : documents->documentViews())
                {
                    if (view && view->getDocument() == ctx.document)
                    {
                        view->setGridOn(nextGrid);
                        view->redraw();
                        updatedAny = true;
                    }
                }
            }
            if (!updatedAny && ctx.view && (!ctx.view->getDocument() || ctx.view->getDocument() == ctx.document))
            {
                ctx.view->setGridOn(nextGrid);
                ctx.view->redraw();
            }
        },
        {
            .scope = CommandScope::Document,
            .isChecked = [documents](const CommandQueryContext& qctx) -> std::optional<bool>
            {
                if (qctx.view)
                {
                    return qctx.view->isGridOn();
                }
                if (qctx.document && documents)
                {
                    for (GuiDocumentView* view : documents->documentViews())
                    {
                        if (view && view->getDocument() == qctx.document)
                        {
                            return view->isGridOn();
                        }
                    }
                }
                return false;
            },
        });
}

CoreCommandsScope::~CoreCommandsScope()
{
    for (const QString& id : m_registeredIds)
    {
        m_registry.unregisterCommand(id);
    }
}

const QStringList& CoreCommandsScope::registeredCommandIds() const
{
    return m_registeredIds;
}
