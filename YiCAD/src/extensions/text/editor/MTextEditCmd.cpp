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

/// @file MTextEditCmd.cpp
/// @brief 多行文字编辑器纯值可逆撤销命令实现

#include "MTextEditCmd.h"

#include <algorithm>

#include "DmMText.h"
#include "DmTextStyle.h"
#include "MTextEditor.h"

// ---------------------------------------------------------------------------
// MTextEdit_ReplaceRangeCmd
// ---------------------------------------------------------------------------

MTextEdit_ReplaceRangeCmd::MTextEdit_ReplaceRangeCmd(MTextEditDocument* doc,
                                                     MTextEditor* editor,
                                                     MTextPos start,
                                                     MTextPos end,
                                                     MTextDocFragment replacement,
                                                     MTextPos cursorBefore,
                                                     MTextPos anchorBefore,
                                                     MTextPos activeBefore,
                                                     bool useExplicitAfter,
                                                     MTextPos cursorAfter,
                                                     MTextPos anchorAfter,
                                                     MTextPos activeAfter)
    : m_doc(doc)
    , m_editor(editor)
    , m_start(std::min(start, end))
    , m_endPos(std::max(start, end))
    , m_stashed(std::move(replacement))
    , m_cursorBefore(cursorBefore)
    , m_anchorBefore(anchorBefore)
    , m_activeBefore(activeBefore)
    , m_useExplicitAfter(useExplicitAfter)
    , m_cursorAfter(cursorAfter)
    , m_anchorAfter(anchorAfter)
    , m_activeAfter(activeAfter)
{
}

void MTextEdit_ReplaceRangeCmd::applySwap()
{
    if (!m_doc)
    {
        return;
    }
    MTextEditDocument::ReplaceResult res = m_doc->replaceRange(m_start, m_endPos, m_stashed);
    m_endPos = res.newEndPos;
    m_stashed = std::move(res.removed);
}

void MTextEdit_ReplaceRangeCmd::execute()
{
    if (m_isExecuted)
    {
        return;
    }
    applySwap();
    if (m_editor)
    {
        if (m_useExplicitAfter)
        {
            m_editor->setCursorAndSelection(m_cursorAfter, m_anchorAfter, m_activeAfter);
        }
        else
        {
            m_editor->setCursorAndSelection(m_endPos, m_endPos, m_endPos);
        }
    }
    ICmd::execute();
}

void MTextEdit_ReplaceRangeCmd::undo()
{
    if (!m_isExecuted)
    {
        return;
    }
    applySwap();
    if (m_editor)
    {
        m_editor->setCursorAndSelection(m_cursorBefore, m_anchorBefore, m_activeBefore);
    }
    ICmd::undo();
}

void MTextEdit_ReplaceRangeCmd::redo()
{
    if (m_isExecuted)
    {
        return;
    }
    applySwap();
    if (m_editor)
    {
        if (m_useExplicitAfter)
        {
            m_editor->setCursorAndSelection(m_cursorAfter, m_anchorAfter, m_activeAfter);
        }
        else
        {
            m_editor->setCursorAndSelection(m_endPos, m_endPos, m_endPos);
        }
    }
    ICmd::redo();
}

void MTextEdit_ReplaceRangeCmd::clear()
{
    m_stashed.paragraphs.clear();
}

// ---------------------------------------------------------------------------
// MTextEdit_FormatRangeCmd
// ---------------------------------------------------------------------------

MTextEdit_FormatRangeCmd::MTextEdit_FormatRangeCmd(MTextEditDocument* doc,
                                                   MTextPos start,
                                                   MTextPos end,
                                                   const MTextCharFormat& target,
                                                   std::uint32_t mask)
    : m_doc(doc)
    , m_start(std::min(start, end))
    , m_end(std::max(start, end))
    , m_target(target)
    , m_mask(mask)
{
}

void MTextEdit_FormatRangeCmd::execute()
{
    if (m_isExecuted || !m_doc)
    {
        return;
    }
    m_savedFormats = m_doc->applyFormatRange(m_start, m_end, m_target, m_mask);
    ICmd::execute();
}

void MTextEdit_FormatRangeCmd::undo()
{
    if (!m_isExecuted || !m_doc)
    {
        return;
    }
    m_doc->restoreFormatRange(m_start, m_end, m_savedFormats);
    ICmd::undo();
}

void MTextEdit_FormatRangeCmd::redo()
{
    if (m_isExecuted || !m_doc)
    {
        return;
    }
    m_savedFormats = m_doc->applyFormatRange(m_start, m_end, m_target, m_mask);
    ICmd::redo();
}

void MTextEdit_FormatRangeCmd::clear()
{
    m_savedFormats.clear();
}

// ---------------------------------------------------------------------------
// MTextEdit_SetParaAlignCmd
// ---------------------------------------------------------------------------

MTextEdit_SetParaAlignCmd::MTextEdit_SetParaAlignCmd(MTextEditDocument* doc,
                                                     int startPara,
                                                     int endPara,
                                                     DmMTextParagraphAlign newAlign)
    : m_doc(doc)
    , m_startPara(std::min(startPara, endPara))
    , m_endPara(std::max(startPara, endPara))
    , m_newAlign(newAlign)
{
}

void MTextEdit_SetParaAlignCmd::execute()
{
    if (m_isExecuted || !m_doc)
    {
        return;
    }
    m_savedAligns = m_doc->setParagraphAlignments(m_startPara, m_endPara, m_newAlign);
    ICmd::execute();
}

void MTextEdit_SetParaAlignCmd::undo()
{
    if (!m_isExecuted || !m_doc)
    {
        return;
    }
    m_doc->restoreParagraphAlignments(m_startPara, m_savedAligns);
    ICmd::undo();
}

void MTextEdit_SetParaAlignCmd::redo()
{
    if (m_isExecuted || !m_doc)
    {
        return;
    }
    m_savedAligns = m_doc->setParagraphAlignments(m_startPara, m_endPara, m_newAlign);
    ICmd::redo();
}

void MTextEdit_SetParaAlignCmd::clear()
{
    m_savedAligns.clear();
}

// ---------------------------------------------------------------------------
// MTextEdit_ModifyJustificationCmd
// ---------------------------------------------------------------------------

MTextEdit_ModifyJustificationCmd::MTextEdit_ModifyJustificationCmd(DmMText* mtext, EMTextMode justification)
    : m_pMText(mtext)
    , m_originJustification(mtext ? mtext->getJustification() : EMTextMode::kTextTopLeft)
    , m_newJustification(justification)
{
}

void MTextEdit_ModifyJustificationCmd::execute()
{
    if (m_isExecuted || !m_pMText)
    {
        return;
    }
    m_pMText->setJustification(m_newJustification);
    ICmd::execute();
}

void MTextEdit_ModifyJustificationCmd::undo()
{
    if (!m_isExecuted || !m_pMText)
    {
        return;
    }
    m_pMText->setJustification(m_originJustification);
    ICmd::undo();
}

void MTextEdit_ModifyJustificationCmd::redo()
{
    if (m_isExecuted || !m_pMText)
    {
        return;
    }
    m_pMText->setJustification(m_newJustification);
    ICmd::redo();
}

void MTextEdit_ModifyJustificationCmd::clear()
{
}

// ---------------------------------------------------------------------------
// MTextEdit_ChangeStyleCmd
// ---------------------------------------------------------------------------

MTextEdit_ChangeStyleCmd::MTextEdit_ChangeStyleCmd(DmMText* mtext,
                                                   MTextEditDocument* doc,
                                                   MTextEditor* editor,
                                                   DmTextStyle* newStyle,
                                                   MTextPos cursorBefore,
                                                   MTextPos anchorBefore,
                                                   MTextPos activeBefore)
    : m_pMText(mtext)
    , m_doc(doc)
    , m_editor(editor)
    , m_originStyle(mtext ? mtext->getStyle() : nullptr)
    , m_newStyle(newStyle)
    , m_cursorBefore(cursorBefore)
    , m_anchorBefore(anchorBefore)
    , m_activeBefore(activeBefore)
    , m_cursorAfter(cursorBefore)
{
}

void MTextEdit_ChangeStyleCmd::execute()
{
    if (m_isExecuted || !m_pMText || !m_doc)
    {
        return;
    }
    const int linearIdx = m_doc->posToLinearIndex(m_cursorBefore);
    const QString serialized = m_doc->serialize(m_originStyle, m_pMText->getCharHeight());
    m_stashedParagraphs = m_doc->paragraphs();
    m_pMText->setStyle(m_newStyle);
    m_doc->loadFromContent(serialized, m_newStyle, m_pMText->getCharHeight());
    m_cursorAfter = m_doc->linearIndexToPos(linearIdx);
    if (m_editor)
    {
        m_editor->setCursorAndSelection(m_cursorAfter, m_cursorAfter, m_cursorAfter);
    }
    ICmd::execute();
}

void MTextEdit_ChangeStyleCmd::undo()
{
    if (!m_isExecuted || !m_pMText || !m_doc)
    {
        return;
    }
    m_doc->swapParagraphs(m_stashedParagraphs);
    m_pMText->setStyle(m_originStyle);
    if (m_editor)
    {
        m_editor->setCursorAndSelection(m_cursorBefore, m_anchorBefore, m_activeBefore);
    }
    ICmd::undo();
}

void MTextEdit_ChangeStyleCmd::redo()
{
    if (m_isExecuted || !m_pMText || !m_doc)
    {
        return;
    }
    m_doc->swapParagraphs(m_stashedParagraphs);
    m_pMText->setStyle(m_newStyle);
    if (m_editor)
    {
        m_editor->setCursorAndSelection(m_cursorAfter, m_cursorAfter, m_cursorAfter);
    }
    ICmd::redo();
}

void MTextEdit_ChangeStyleCmd::clear()
{
    m_stashedParagraphs.clear();
}

// ---------------------------------------------------------------------------
// MTextEdit_ResizeCmd
// ---------------------------------------------------------------------------

MTextEdit_ResizeCmd::MTextEdit_ResizeCmd(MTextEditor* editor, const GePoint3d& newRightBottom)
    : m_editor(editor)
    , m_originRightBottom(editor ? editor->getRightBottom() : GePoint3d::kOrigin)
    , m_newRightBottom(newRightBottom)
{
}

MTextEdit_ResizeCmd::MTextEdit_ResizeCmd(MTextEditor* editor,
                                         const GePoint3d& originRightBottom,
                                         const GePoint3d& newRightBottom)
    : m_editor(editor)
    , m_originRightBottom(originRightBottom)
    , m_newRightBottom(newRightBottom)
{
}

void MTextEdit_ResizeCmd::execute()
{
    if (m_isExecuted || !m_editor)
    {
        return;
    }
    m_editor->setRightBottom(m_newRightBottom);
    m_editor->onBoundsChanged();
    ICmd::execute();
}

void MTextEdit_ResizeCmd::undo()
{
    if (!m_isExecuted || !m_editor)
    {
        return;
    }
    m_editor->setRightBottom(m_originRightBottom);
    m_editor->onBoundsChanged();
    ICmd::undo();
}

void MTextEdit_ResizeCmd::redo()
{
    if (m_isExecuted || !m_editor)
    {
        return;
    }
    m_editor->setRightBottom(m_newRightBottom);
    m_editor->onBoundsChanged();
    ICmd::redo();
}

void MTextEdit_ResizeCmd::clear()
{
}
