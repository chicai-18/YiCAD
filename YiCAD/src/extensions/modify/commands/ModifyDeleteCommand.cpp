/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file ModifyDeleteCommand.cpp
/// @brief 删除命令的实现

#include "ModifyDeleteCommand.h"

#include "ModifyCommands.h"
#include "DmDocument.h"
#include "DmEntity.h"
#include "EntityTable.h"
#include "HostUiService.h"
#include "IDocumentView.h"
#include "ProxyPermissions.h"
#include "SelectionSet.h"
#include "Transaction.h"

ModifyDeleteCommand::ModifyDeleteCommand()
    : SelectFirstCommand(SelectionEntry::Always)
{
}

void ModifyDeleteCommand::deleteSelection(DmDocument* doc, SelectionSet* selection, IDocumentView* view)
{
    if (!doc || !selection || !view)
    {
        return;
    }
    // 不允许删除的代理留在图里
    const std::vector<DmEntity*> ents = allowedForProxies(selection->entities(), DmProxyFlags::Erase);
    if (!ents.empty())
    {
        Transaction t(tr("Delete Entities").toStdString(), doc);
        t.start();
        EntityTable* table = doc->getEntityTable();
        for (DmEntity* e : ents)
        {
            if (e)
            {
                table->remove(e->getId());
            }
        }
        t.commit();
    }
    HOSTUISERVICE->updateSelectionWidget(selection->count());
}

bool ModifyDeleteCommand::onSelectionReady()
{
    deleteSelection(document(), selection(), view());
    finish();
    return true;
}

ExclusiveCommandFactory ModifyCommands::remove()
{
    return exclusiveCommandFactory<ModifyDeleteCommand>();
}

InstantCommand ModifyCommands::deleteSelection()
{
    return [](const CommandContext& ctx)
    { ModifyDeleteCommand::deleteSelection(ctx.document, ctx.selection, ctx.view); };
}
