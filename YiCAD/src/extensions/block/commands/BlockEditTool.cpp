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

/// @file BlockEditTool.cpp
/// @brief 块编辑模式的实现；进入与退出的文档操作原样来自 ActionBlocksEdit

#include "BlockEditTool.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QSet>
#include <QStringList>

#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmDocument.h"
#include "ExclusiveCommandBus.h"
#include "ICommandHost.h"
#include "HostUiService.h"
#include "IDocumentView.h"
#include "UIBlockEditOptions.h"
#include "UIDialogRunner.h"
#include "UINestedBlockSelectDialog.h"

BlockEditTool::BlockEditTool(ICommandHost& host)
    : m_host(host)
    , m_document(host.document())
    , m_view(host.view())
{
}

BlockEditTool::~BlockEditTool() = default;

bool BlockEditTool::resolveTargetBlock(DmBlockReference* blockRef, QString& outBlockName) const
{
    if (!blockRef || !m_document)
    {
        return false;
    }

    const QString targetName = blockRef->getName();
    DmBlockTable* blockTable = m_document->getBlockTable();
    if (!blockTable)
    {
        return false;
    }

    DmBlock* block = blockTable->find(targetName);
    if (!block)
    {
        HOSTUISERVICE->commandMessage(tr("Block definition not found: %1").arg(targetName));
        return false;
    }
    if (m_document->isEditingBlock(block))
    {
        HOSTUISERVICE->commandMessage(tr("Block \"%1\" is already being edited.").arg(block->getName()));
        return false;
    }

    // 检查是否存在嵌套块，并排除已在当前编辑栈中的祖先块（阻止循环编辑）
    QStringList nestedNames;
    QSet<QString> visited;
    block->collectNestedBlockNames(nestedNames, visited);

    QStringList availableNames;
    for (const QString& name : nestedNames)
    {
        DmBlock* nested = blockTable->find(name);
        if (nested && !m_document->isEditingBlock(nested))
        {
            availableNames.append(name);
        }
    }
    if (availableNames.isEmpty())
    {
        HOSTUISERVICE->commandMessage(tr("Block \"%1\" is already being edited.").arg(block->getName()));
        return false;
    }

    QString selectedName = availableNames.front();
    if (availableNames.size() > 1)
    {
        // 弹出嵌套块选择对话框（无父窗口，与原先一致）
        UINestedBlockSelectDialog dlg(m_document, m_view ? m_view->graphicsModel() : nullptr, availableNames, nullptr);
        if (UIDialogRunner::exec(dlg) != QDialog::Accepted)
        {
            return false;
        }
        selectedName = dlg.selectedBlockName();
        if (selectedName.isEmpty())
        {
            return false;
        }
    }

    DmBlock* selectedBlock = blockTable->find(selectedName);
    if (!selectedBlock)
    {
        HOSTUISERVICE->commandMessage(tr("Block definition not found: %1").arg(selectedName));
        return false;
    }
    if (m_document->isEditingBlock(selectedBlock))
    {
        HOSTUISERVICE->commandMessage(tr("Block \"%1\" is already being edited.").arg(selectedBlock->getName()));
        return false;
    }

    outBlockName = selectedBlock->getName();
    return true;
}

bool BlockEditTool::prepare(DmBlockReference* blockRef)
{
    return resolveTargetBlock(blockRef, m_blockName);
}

bool BlockEditTool::beginEditing()
{
    DmBlockTable* blockTable = m_document ? m_document->getBlockTable() : nullptr;
    DmBlock* block = blockTable ? blockTable->find(m_blockName) : nullptr;
    if (!block || !m_document->beginBlockEdit(block))
    {
        return false;
    }

    m_blockName = block->getName();
    m_view->zoomAuto();
    HOSTUISERVICE->commandMessage(tr("Editing block: %1").arg(blockDisplayPath()));
    return true;
}

bool BlockEditTool::enterNestedBlock(DmBlockReference* blockRef)
{
    QString targetName;
    if (!resolveTargetBlock(blockRef, targetName))
    {
        return false;
    }

    DmBlockTable* blockTable = m_document ? m_document->getBlockTable() : nullptr;
    DmBlock* block = blockTable ? blockTable->find(targetName) : nullptr;
    if (!block || !m_document->beginBlockEdit(block))
    {
        return false;
    }

    m_blockName = block->getName();
    m_view->zoomAuto();
    HOSTUISERVICE->commandMessage(tr("Editing block: %1").arg(blockDisplayPath()));
    return true;
}

QString BlockEditTool::blockName() const
{
    if (m_document)
    {
        if (DmBlock* active = m_document->activeEditBlock())
        {
            return active->getName();
        }
    }
    return m_blockName;
}

QString BlockEditTool::blockDisplayPath() const
{
    if (m_document)
    {
        const auto& stack = m_document->editBlockStack();
        if (!stack.empty())
        {
            QStringList names;
            names.reserve(static_cast<qsizetype>(stack.size()));
            for (const DmBlock* block : stack)
            {
                if (block)
                {
                    names.append(block->getName());
                }
            }
            if (!names.isEmpty())
            {
                return names.join(QStringLiteral(" > "));
            }
        }
    }
    return m_blockName;
}

std::size_t BlockEditTool::sessionDepth() const
{
    return m_document ? m_document->editSessionDepth() : 0;
}

bool BlockEditTool::hasModifications() const
{
    return m_document && m_document->hasActiveEditSessionChanges();
}

void BlockEditTool::exitInnerLayer(bool save)
{
    if (!m_document || m_document->editSessionDepth() <= 1)
    {
        return;
    }

    const bool ok = save ? m_document->commitBlockEdit() : m_document->discardBlockEdit();
    if (!ok)
    {
        return;
    }

    m_blockName = blockName();
    if (m_options)
    {
        // 原地刷新标题与容器尺寸，避免在选项条按钮槽函数调用栈内销毁选项条自身
        m_options->updateTitle();
    }
    else if (!m_suspended)
    {
        showOptions(true);
    }

    m_view->zoomAuto();
    m_view->redraw();
    HOSTUISERVICE->commandMessage(tr("Editing block: %1").arg(blockDisplayPath()));
}

void BlockEditTool::completeEditing(bool save)
{
    if (m_document && m_document->editSessionDepth() > 1)
    {
        exitInnerLayer(save);
        return;
    }
    m_exitDecision = save ? ExitDecision::Save : ExitDecision::Discard;
    m_host.commandBus()->requestExitEditMode(this);
}

bool BlockEditTool::askSaveAndExit()
{
    switch (HOSTUISERVICE->requestYesNoCancelDialog(tr("Block Edit"), tr("Finish editing and save changes?")))
    {
    case DialogAnswer::Yes:
        m_exitDecision = ExitDecision::Save;
        return true;
    case DialogAnswer::No:
        m_exitDecision = ExitDecision::Discard;
        return true;
    default:
        // 取消：继续编辑
        return false;
    }
}

bool BlockEditTool::onEndRequested(CommandEndReason reason)
{
    if (reason == CommandEndReason::ViewClosing)
    {
        // 视图关闭时不提问，随后在 onExit() 中安全放弃所有未提交的块编辑会话
        m_exitDecision = ExitDecision::LeaveAsIs;
        return true;
    }
    return askSaveAndExit();
}

void BlockEditTool::onExit()
{
    while (m_document && m_document->editSessionDepth() > 0)
    {
        const bool ok = (m_exitDecision == ExitDecision::Save)
                            ? m_document->commitBlockEdit()
                            : m_document->discardBlockEdit();
        if (!ok)
        {
            break;
        }
    }

    m_options.clear();
    showOptions(false);
    if (m_exitDecision != ExitDecision::LeaveAsIs)
    {
        m_view->setMouseCursor(DM::CadCursor);
    }
    m_view->redraw();
}

void BlockEditTool::suspendMode()
{
    m_suspended = true;
    showOptions(false);
}

void BlockEditTool::resumeMode()
{
    m_suspended = false;
    updateHints();
    showOptions(true);
}

void BlockEditTool::showOptions(bool on)
{
    if (!on)
    {
        m_options.clear();
    }
    HOSTUISERVICE->requestEditModeOptions(
        [this](QWidget* parent) -> QWidget*
        {
            auto* options = new UIBlockEditOptions(parent);
            m_options = options;
            options->setSession(this);
            return options;
        },
        on);
}

ViewToolResult BlockEditTool::mousePressEvent(QMouseEvent*)
{
    return ViewToolResult::NotHandled;
}

ViewToolResult BlockEditTool::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() != Qt::RightButton)
    {
        return ViewToolResult::NotHandled;
    }
    if (askSaveAndExit())
    {
        if (m_document && m_document->editSessionDepth() > 1)
        {
            const bool save = (m_exitDecision == ExitDecision::Save);
            m_exitDecision = ExitDecision::LeaveAsIs;
            exitInnerLayer(save);
        }
        else
        {
            m_host.commandBus()->requestExitEditMode(this);
        }
    }
    return ViewToolResult::Handled;
}

ViewToolResult BlockEditTool::mouseMoveEvent(QMouseEvent*)
{
    return ViewToolResult::NotHandled;
}

ViewToolResult BlockEditTool::mouseDoubleClickEvent(QMouseEvent*)
{
    return ViewToolResult::Handled;
}

ViewToolResult BlockEditTool::keyPressEvent(QKeyEvent*)
{
    return ViewToolResult::NotHandled;
}

ViewToolResult BlockEditTool::keyReleaseEvent(QKeyEvent* e)
{
    e->ignore();
    return ViewToolResult::Handled;
}

ViewToolResult BlockEditTool::coordinateEvent(const GePoint3d&)
{
    return ViewToolResult::Handled;
}

void BlockEditTool::enterEvent()
{
    if (!m_suspended)
    {
        updateHints();
    }
}

void BlockEditTool::updateHints() const
{
    HOSTUISERVICE->updateMouseWidget(tr("Edit block entities"), tr("Finish / Cancel"));
}
