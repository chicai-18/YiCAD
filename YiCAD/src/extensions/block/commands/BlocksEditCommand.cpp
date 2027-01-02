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

/// @file BlocksEditCommand.cpp
/// @brief 编辑块命令的实现

#include "BlocksEditCommand.h"

#include <memory>

#include "BlockEditTool.h"
#include "CommandRegistry.h"
#include "DmBlockReference.h"
#include "DmDocument.h"
#include "ExclusiveCommandBus.h"
#include "HostUiService.h"
#include "ICommandHost.h"
#include "SelectionSet.h"

bool BlocksEditCommand::onSelectionReady()
{
    DmBlockReference* selectedRef = nullptr;
    for (auto e : selection()->entities())
    {
        if (e->getTypeId() == DmBlockReference::getClassTypeId())
        {
            selectedRef = static_cast<DmBlockReference*>(e);
            break;
        }
    }
    if (!selectedRef)
    {
        HOSTUISERVICE->commandMessage(tr("No block reference selected. Command cancelled."));
        return false;
    }

    // 已处于块编辑模式时复用现有 BlockEditTool 压入嵌套层（阻止循环编辑已在栈中的块）
    if (auto* existingMode = dynamic_cast<BlockEditTool*>(bus()->editMode()))
    {
        if (!existingMode->enterNestedBlock(selectedRef))
        {
            return false;
        }
        finish();
        return true;
    }

    auto mode = std::make_unique<BlockEditTool>(*host());
    if (!mode->prepare(selectedRef))
    {
        return false;
    }
    // 先把模式交给总线再进入：确保会话切换通知发生时模式已挂载
    BlockEditTool* blockEdit = mode.get();
    bus()->enterEditMode(std::move(mode));
    if (!blockEdit->beginEditing())
    {
        bus()->exitEditMode();
        return false;
    }
    finish();
    return true;
}

std::unique_ptr<IExclusiveCommand> BlocksEditCommand::create(const CommandContext& ctx)
{
    if (!ctx.document)
    {
        return nullptr;
    }
    return std::make_unique<BlocksEditCommand>();
}
