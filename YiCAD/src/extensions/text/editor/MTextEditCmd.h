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

/// @file MTextEditCmd.h
/// @brief 多行文字编辑器纯值可逆撤销命令（基于 MTextEditDocument 与 MTextPos，零裸 DmChar*）

#ifndef MTEXTEDITCMD_H
#define MTEXTEDITCMD_H

#include <cstdint>
#include <vector>

#include "DmEntityEnums.h"
#include "DmMTextParser.h"
#include "GePoint3d.h"
#include "MTextEditDocument.h"
#include "MTextEditUndoBase.h"

class DmMText;
class DmTextStyle;
class MTextEditor;

/// @brief 对合式区间替换命令（涵盖插入、换行、退格、Delete、删选区、剪切、粘贴）
class MTextEdit_ReplaceRangeCmd : public ICmd
{
public:
    /// @brief 构造区间替换命令
    /// @param doc 目标编辑文档（非持有）
    /// @param editor 可选编辑器指针，用于对称同步光标与选区
    /// @param start 替换起始位置
    /// @param end 替换结束位置
    /// @param replacement 待插入的富文本片段
    /// @param cursorBefore 执行前光标位置
    /// @param anchorBefore 执行前选区锚点
    /// @param activeBefore 执行前选区活动点
    /// @param cursorAfter 执行后光标位置（默认取 replaceRange 返回的新末尾）
    /// @param anchorAfter 执行后选区锚点
    /// @param activeAfter 执行后选区活动点
    MTextEdit_ReplaceRangeCmd(MTextEditDocument* doc,
                              MTextEditor* editor,
                              MTextPos start,
                              MTextPos end,
                              MTextDocFragment replacement,
                              MTextPos cursorBefore = {},
                              MTextPos anchorBefore = {},
                              MTextPos activeBefore = {},
                              bool useExplicitAfter = false,
                              MTextPos cursorAfter = {},
                              MTextPos anchorAfter = {},
                              MTextPos activeAfter = {});

    void execute() override;
    void undo() override;
    void redo() override;
    void clear() override;

    /// @brief 获取替换后的新末尾位置
    MTextPos newEndPos() const noexcept { return m_endPos; }

private:
    void applySwap();

    MTextEditDocument* m_doc = nullptr;
    MTextEditor* m_editor = nullptr;
    MTextPos m_start;
    MTextPos m_endPos;
    MTextDocFragment m_stashed;
    MTextPos m_cursorBefore;
    MTextPos m_anchorBefore;
    MTextPos m_activeBefore;
    bool m_useExplicitAfter = false;
    MTextPos m_cursorAfter;
    MTextPos m_anchorAfter;
    MTextPos m_activeAfter;
};

/// @brief 按掩码修改选区字符格式命令（含格式刷全量覆盖）
class MTextEdit_FormatRangeCmd : public ICmd
{
public:
    /// @brief 构造格式修改命令
    MTextEdit_FormatRangeCmd(MTextEditDocument* doc,
                             MTextPos start,
                             MTextPos end,
                             const MTextCharFormat& target,
                             std::uint32_t mask);

    void execute() override;
    void undo() override;
    void redo() override;
    void clear() override;

private:
    MTextEditDocument* m_doc = nullptr;
    MTextPos m_start;
    MTextPos m_end;
    MTextCharFormat m_target;
    std::uint32_t m_mask = MTextFmt_All;
    std::vector<MTextCharFormat> m_savedFormats;
};

/// @brief 修改段落对齐方式命令
class MTextEdit_SetParaAlignCmd : public ICmd
{
public:
    /// @brief 构造段落对齐命令
    MTextEdit_SetParaAlignCmd(MTextEditDocument* doc,
                              int startPara,
                              int endPara,
                              DmMTextParagraphAlign newAlign);

    void execute() override;
    void undo() override;
    void redo() override;
    void clear() override;

private:
    MTextEditDocument* m_doc = nullptr;
    int m_startPara = 0;
    int m_endPara = 0;
    DmMTextParagraphAlign m_newAlign = DmMTextParagraphAlign::Default;
    std::vector<DmMTextParagraphAlign> m_savedAligns;
};

/// @brief 修改多行文字整体对正方式命令
class MTextEdit_ModifyJustificationCmd : public ICmd
{
public:
    /// @brief 构造修改对正命令
    MTextEdit_ModifyJustificationCmd(DmMText* mtext, EMTextMode justification);

    void execute() override;
    void undo() override;
    void redo() override;
    void clear() override;

private:
    DmMText* m_pMText = nullptr;
    EMTextMode m_originJustification = EMTextMode::kTextTopLeft;
    EMTextMode m_newJustification = EMTextMode::kTextTopLeft;
};

/// @brief 切换文字样式命令（对称交换样式与编辑文档段落快照）
class MTextEdit_ChangeStyleCmd : public ICmd
{
public:
    /// @brief 构造切换样式命令
    MTextEdit_ChangeStyleCmd(DmMText* mtext,
                             MTextEditDocument* doc,
                             MTextEditor* editor,
                             DmTextStyle* newStyle,
                             MTextPos cursorBefore,
                             MTextPos anchorBefore,
                             MTextPos activeBefore);

    void execute() override;
    void undo() override;
    void redo() override;
    void clear() override;

private:
    DmMText* m_pMText = nullptr;
    MTextEditDocument* m_doc = nullptr;
    MTextEditor* m_editor = nullptr;
    DmTextStyle* m_originStyle = nullptr;
    DmTextStyle* m_newStyle = nullptr;
    std::vector<MTextEditParagraph> m_stashedParagraphs;
    MTextPos m_cursorBefore;
    MTextPos m_anchorBefore;
    MTextPos m_activeBefore;
    MTextPos m_cursorAfter;
};

/// @brief 编辑框调整大小命令
class MTextEdit_ResizeCmd : public ICmd
{
public:
    /// @brief 构造调整大小命令（自动读取编辑器当前右下角作为起点）
    MTextEdit_ResizeCmd(MTextEditor* editor, const GePoint3d& newRightBottom);

    /// @brief 构造调整大小命令（显式指定起止右下角）
    MTextEdit_ResizeCmd(MTextEditor* editor,
                        const GePoint3d& originRightBottom,
                        const GePoint3d& newRightBottom);

    void execute() override;
    void undo() override;
    void redo() override;
    void clear() override;

private:
    MTextEditor* m_editor = nullptr;
    GePoint3d m_originRightBottom;
    GePoint3d m_newRightBottom;
};

#endif // MTEXTEDITCMD_H
