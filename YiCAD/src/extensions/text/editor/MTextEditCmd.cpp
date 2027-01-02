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
/// @brief 多行文字编辑器命令实现

#include "MTextEditCmd.h"
#include "DmMText.h"
#include "DmMTextParagraph.h"
#include "DmMTextLine.h"
#include "DmChar.h"
#include "MTextEditor.h"
#include "DmMTextContentCmd.h"
#include "DmFontList.h"

/// @brief 执行添加字符
void MTextEdit_AddCharsCmd::execute()
{
    m_pPara->insertChars(m_iAddIdx, std::move(m_ownedChars));
    m_ownedChars.clear();
    ICmd::execute();
}

/// @brief 撤销添加字符
void MTextEdit_AddCharsCmd::undo()
{
    m_ownedChars.clear();
    m_pPara->removeChars(m_iAddIdx, m_count, m_ownedChars);
    ICmd::undo();
}

/// @brief 重做添加字符
void MTextEdit_AddCharsCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_AddCharsCmd::clear()
{
    m_ownedChars.clear();
}

/// @brief 执行删除字符
void MTextEdit_RemoveCharsCmd::execute()
{
    m_removedChars.clear();
    m_pPara->removeChars(m_iRemoveIdx, m_iRemoveCount, m_removedChars);
    ICmd::execute();
}

/// @brief 撤销删除字符
void MTextEdit_RemoveCharsCmd::undo()
{
    m_pPara->insertChars(m_iRemoveIdx, std::move(m_removedChars));
    m_removedChars.clear();
    ICmd::undo();
}

/// @brief 重做删除字符
void MTextEdit_RemoveCharsCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_RemoveCharsCmd::clear()
{
    m_removedChars.clear();
}

/// @brief 执行跨段落字符转移
void MTextEdit_MoveCharsCmd::execute()
{
    m_movedCount = 0;
    if (m_srcPara && m_dstPara && m_count > 0)
    {
        std::vector<std::unique_ptr<DmChar>> moved;
        m_srcPara->removeChars(m_srcIdx, m_count, moved);
        m_movedCount = static_cast<int>(moved.size());
        if (!moved.empty())
        {
            m_dstPara->insertChars(m_dstIdx, std::move(moved));
        }
    }
    ICmd::execute();
}

/// @brief 撤销跨段落字符转移
void MTextEdit_MoveCharsCmd::undo()
{
    if (m_srcPara && m_dstPara && m_movedCount > 0)
    {
        std::vector<std::unique_ptr<DmChar>> moved;
        m_dstPara->removeChars(m_dstIdx, m_movedCount, moved);
        if (!moved.empty())
        {
            m_srcPara->insertChars(m_srcIdx, std::move(moved));
        }
    }
    ICmd::undo();
}

/// @brief 重做跨段落字符转移
void MTextEdit_MoveCharsCmd::redo()
{
    execute();
}

/// @brief 清理资源（字符所有权始终属于唯一段落，本命令不释放字符）
void MTextEdit_MoveCharsCmd::clear()
{
}

/// @brief 执行删除段落和字符
void MTextEdit_RemoveParasAndCharsCmd::execute()
{
    DmChar* firstChar = m_pMText->getCharByIndex(m_iRemoveIdx);
    DmChar* lastChar = m_pMText->getCharByIndex(m_iRemoveIdx + m_iRemoveCount - 1);
    if (!firstChar || !lastChar)
    {
        ICmd::execute();
        return;
    }
    DmMTextParagraph* firstPara = firstChar->ownerParagraph();
    DmMTextParagraph* lastPara = lastChar->ownerParagraph();
    int firstParaIdx = m_pMText->findPara(firstPara);
    int lastParaIdx = m_pMText->findPara(lastPara);
    const int firstLocalIdx = firstPara->indexOf(firstChar);

    //同一段落
    if (lastParaIdx - firstParaIdx == 0)
    {
        //删除换行
        if (lastChar->isNewLine())
        {
            int paraCharCount = firstPara->getCharsCount(true);
            //删除该段落
            if (m_iRemoveCount == paraCharCount)
            {
                auto cmd = std::make_unique<MTextEdit_RemoveParaCmd>(m_pMText, firstParaIdx);
                cmd->execute();
                m_cmds.emplace_back(std::move(cmd));
            }
            //删除部分文字，包括换行
            else
            {
                //删除本段落后面的文字（包含换行），再将下一段落文字转移到本段落并删除空段落
                auto removeCharsCmds = std::make_unique<MTextEdit_RemoveCharsCmd>(m_pMText, firstPara, firstLocalIdx, m_iRemoveCount);
                removeCharsCmds->execute();
                m_cmds.emplace_back(std::move(removeCharsCmds));

                DmMTextParagraph* nextPara = m_pMText->paraAt(lastParaIdx + 1);
                if (nextPara)
                {
                    const int nextParaCharCount = nextPara->getCharsCount(true);
                    if (nextParaCharCount > 0)
                    {
                        auto moveCharsCmd = std::make_unique<MTextEdit_MoveCharsCmd>(
                            m_pMText, nextPara, 0, nextParaCharCount, firstPara, firstPara->getCharsCount(true));
                        moveCharsCmd->execute();
                        m_cmds.emplace_back(std::move(moveCharsCmd));
                    }
                    auto cmd = std::make_unique<MTextEdit_RemoveParaCmd>(m_pMText, lastParaIdx + 1);
                    cmd->execute();
                    m_cmds.emplace_back(std::move(cmd));
                }
            }
        }
        //仅删除段落内文字（不含换行），同MTextEdit_RemoveCharsCmd
        else
        {
            auto cmd = std::make_unique<MTextEdit_RemoveCharsCmd>(m_pMText, firstPara, firstLocalIdx, m_iRemoveCount);
            cmd->execute();
            m_cmds.emplace_back(std::move(cmd));
        }
    }
    //跨越段落
    else
    {
        DmChar* paraFirstChar = firstPara->getChar(0);
        //从段落开头开始
        if (firstChar == paraFirstChar)
        {
            //从起始到结束全部段落删除
            if (lastChar->isNewLine())
            {
                int count = lastParaIdx - firstParaIdx + 1;
                auto cmd = std::make_unique<MTextEdit_RemoveParasCmd>(m_pMText, firstParaIdx, count);
                cmd->execute();
                m_cmds.emplace_back(std::move(cmd));
            }
            //最后段落剩下字符
            else
            {
                int count = lastParaIdx - firstParaIdx;
                auto cmd = std::make_unique<MTextEdit_RemoveParasCmd>(m_pMText, firstParaIdx, count);
                cmd->execute();
                m_cmds.emplace_back(std::move(cmd));
                int idx = lastPara->indexOf(lastChar);
                auto removeCharsCmd = std::make_unique<MTextEdit_RemoveCharsCmd>(m_pMText, lastPara, 0, idx + 1);
                removeCharsCmd->execute();
                m_cmds.emplace_back(std::move(removeCharsCmd));
            }
        }
        //从段落内开始（起始段落还剩下字符）
        else
        {
            //起始段落还剩下字符，结束段落全部删除
            if (lastChar->isNewLine())
            {
                int idx = firstPara->indexOf(firstChar);
                int totalCount = firstPara->getCharsCount(true);
                int count = totalCount - idx - 1;
                auto removeCharsCmd = std::make_unique<MTextEdit_RemoveCharsCmd>(m_pMText, firstPara, idx, count);
                removeCharsCmd->execute();
                m_cmds.emplace_back(std::move(removeCharsCmd));

                int removeCount = lastParaIdx - firstParaIdx;
                auto cmd = std::make_unique<MTextEdit_RemoveParasCmd>(m_pMText, firstParaIdx + 1, removeCount);
                cmd->execute();
                m_cmds.emplace_back(std::move(cmd));
            }
            //起始段落还剩下字符，结束段落剩下字符
            else
            {
                //删除起始段落部分文字（包括换行）
                int idx = firstPara->indexOf(firstChar);
                int totalCount = firstPara->getCharsCount(true);
                int count = totalCount - idx;
                auto removeCharsCmd = std::make_unique<MTextEdit_RemoveCharsCmd>(m_pMText, firstPara, idx, count);
                removeCharsCmd->execute();
                m_cmds.emplace_back(std::move(removeCharsCmd));

                // 删除中间段落
                int removeCount = lastParaIdx - firstParaIdx - 1;
                if (removeCount > 0)
                {
                    auto cmd = std::make_unique<MTextEdit_RemoveParasCmd>(m_pMText, firstParaIdx + 1, removeCount);
                    cmd->execute();
                    m_cmds.emplace_back(std::move(cmd));
                }

                // 转移结束段落剩下的文字（可能包括换行）到起始段落
                int lastIdx = lastPara->indexOf(lastChar);
                int lastTotalCount = lastPara->getCharsCount(true);
                const int remainCount = lastTotalCount - lastIdx - 1;
                if (remainCount > 0)
                {
                    auto moveCharsCmd = std::make_unique<MTextEdit_MoveCharsCmd>(
                        m_pMText, lastPara, lastIdx + 1, remainCount, firstPara, firstPara->getCharsCount(true));
                    moveCharsCmd->execute();
                    m_cmds.emplace_back(std::move(moveCharsCmd));
                }

                //删除结束段落（仅剩被删文字）
                auto removeParaCmd = std::make_unique<MTextEdit_RemoveParasCmd>(m_pMText, firstParaIdx + 1, 1);
                removeParaCmd->execute();
                m_cmds.emplace_back(std::move(removeParaCmd));
            }
        }
    }

    ICmd::execute();
}

/// @brief 撤销删除段落和字符
void MTextEdit_RemoveParasAndCharsCmd::undo()
{
    for (auto it = m_cmds.rbegin(); it != m_cmds.rend(); ++it)
    {
        (*it)->undo();
    }
    ICmd::undo();
}

/// @brief 重做删除段落和字符
void MTextEdit_RemoveParasAndCharsCmd::redo()
{
    for (auto& cmd : m_cmds)
    {
        cmd->redo();
    }
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_RemoveParasAndCharsCmd::clear()
{
    for (auto it = m_cmds.rbegin(); it != m_cmds.rend(); ++it)
    {
        (*it)->clear();
    }
    m_cmds.clear();
}

/// @brief 执行添加段落
void MTextEdit_AddParaCmd::execute()
{
    m_pMText->insertPara(m_iAddIdx, std::move(m_pPara));
    ICmd::execute();
}

/// @brief 撤销添加段落
void MTextEdit_AddParaCmd::undo()
{
    m_pPara = m_pMText->takePara(m_iAddIdx);
    ICmd::undo();
}

/// @brief 重做添加段落
void MTextEdit_AddParaCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_AddParaCmd::clear()
{
    m_pPara.reset();
}

/// @brief 执行删除段落
void MTextEdit_RemoveParaCmd::execute()
{
    m_pPara = m_pMText->takePara(m_iRemoveIdx);
    ICmd::execute();
}

/// @brief 撤销删除段落
void MTextEdit_RemoveParaCmd::undo()
{
    m_pMText->insertPara(m_iRemoveIdx, std::move(m_pPara));
    ICmd::undo();
}

/// @brief 重做删除段落
void MTextEdit_RemoveParaCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_RemoveParaCmd::clear()
{
    m_pPara.reset();
}

/// @brief 执行删除多个段落
void MTextEdit_RemoveParasCmd::execute()
{
    m_pParas.clear();
    m_pMText->takeParas(m_iRemoveIdx, m_iRemoveCount, m_pParas);
    ICmd::execute();
}

/// @brief 撤销删除多个段落
void MTextEdit_RemoveParasCmd::undo()
{
    m_pMText->insertParas(m_iRemoveIdx, std::move(m_pParas));
    m_pParas.clear();
    ICmd::undo();
}

/// @brief 重做删除多个段落
void MTextEdit_RemoveParasCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_RemoveParasCmd::clear()
{
    m_pParas.clear();
}

/// @brief 执行添加换行符
void MTextEdit_AppendNewLineCharCmd::execute()
{
    m_pPara->appendLineFeed(std::move(m_newLineChar));
    ICmd::execute();
}

/// @brief 撤销添加换行符
void MTextEdit_AppendNewLineCharCmd::undo()
{
    m_newLineChar = m_pPara->takeLineFeed();
    ICmd::undo();
}

/// @brief 重做添加换行符
void MTextEdit_AppendNewLineCharCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_AppendNewLineCharCmd::clear()
{
    m_newLineChar.reset();
}

/// @brief 执行删除换行符
void MTextEdit_RemoveNewLineCharCmd::execute()
{
    m_newLineChar = m_pPara->takeLineFeed();
    ICmd::execute();
}

/// @brief 撤销删除换行符
void MTextEdit_RemoveNewLineCharCmd::undo()
{
    m_pPara->appendLineFeed(std::move(m_newLineChar));
    ICmd::undo();
}

/// @brief 重做删除换行符
void MTextEdit_RemoveNewLineCharCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_RemoveNewLineCharCmd::clear()
{
    m_newLineChar.reset();
}

/// @brief 构造清空选中区域命令
MTextEdit_SetSelectBeginEndToNull_Cmd::MTextEdit_SetSelectBeginEndToNull_Cmd(DmMText *mtext, MTextEditor* editor)
    : m_pMText(mtext)
    , m_editor(editor)
{
    m_editor->getSelectionBounds(m_originSelectBeginPreChar, m_originSelectBeginPostChar,
                                 m_originSelectEndPreChar, m_originSelectEndPostChar);
}

/// @brief 执行清空选中区域
void MTextEdit_SetSelectBeginEndToNull_Cmd::execute()
{
    //重置选择的实体
    m_editor->setSelectionBounds(nullptr, nullptr, nullptr, nullptr);
    ICmd::execute();
}

/// @brief 撤销清空选中区域
void MTextEdit_SetSelectBeginEndToNull_Cmd::undo()
{
    m_editor->setSelectionBounds(m_originSelectBeginPreChar, m_originSelectBeginPostChar,
                                 m_originSelectEndPreChar, m_originSelectEndPostChar);
    ICmd::undo();
}

/// @brief 重做清空选中区域
void MTextEdit_SetSelectBeginEndToNull_Cmd::redo()
{
    //重置选择的实体
    m_editor->setSelectionBounds(nullptr, nullptr, nullptr, nullptr);
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_SetSelectBeginEndToNull_Cmd::clear()
{
}

/// @brief 执行修改段落对齐
void MTextEdit_SetParaAlignmentCmd::execute()
{
    m_pPara->setAlignent(m_newAlignment);
    ICmd::execute();
}

/// @brief 撤销修改段落对齐
void MTextEdit_SetParaAlignmentCmd::undo()
{
    m_pPara->setAlignent(m_originAlignment);
    ICmd::undo();
}

/// @brief 重做修改段落对齐
void MTextEdit_SetParaAlignmentCmd::redo()
{
    m_pPara->setAlignent(m_newAlignment);
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_SetParaAlignmentCmd::clear()
{
}

/// @brief 执行插入换行符
void MTextEdit_InsertLineFeedCmd::execute()
{
    QString newLineStr("\n");
    std::unique_ptr<DmChar> newLineChar = m_editor->createChar(newLineStr, m_preChar, m_postChar);
    if (!newLineChar)
    {
        ICmd::execute();
        return;
    }
    const double nlHeight = newLineChar->getNominalHeight();

    DmMTextParagraph* newParaRaw = nullptr;
    DmMTextParagraph* lastPara = nullptr;
    bool newParaAfter = true;   // 是否在当前段落后面追加段落
    DmChar* preChar = m_preChar;
    DmChar* postChar = m_postChar;
    bool isLastParaEnd = false; //是否最后一个段落末尾
    if (postChar == nullptr)
    {
        if (preChar == nullptr)
        {
            isLastParaEnd = true;
        }
        else
        {
            auto line = preChar->ownerLine();
            auto para = line->ownerParagraph();
            int lineIdx = para->findLine(line);
            if (lineIdx == para->size() - 1
                && m_pMText->findPara(para) == m_pMText->size() - 1
                && !para->hasLineFeed())
            {
                isLastParaEnd = true;
            }
        }
    }
    //在最后段落的末尾添加新行
    if (isLastParaEnd)
    {
        //在最后段落添加换行符
        lastPara = m_pMText->paraAt(m_pMText->size() - 1);
        auto appendNECmd = std::make_unique<MTextEdit_AppendNewLineCharCmd>(m_pMText, lastPara, std::move(newLineChar));
        appendNECmd->execute();
        m_cmds.emplace_back(std::move(appendNECmd));

        //后面追加一个空段落
        auto newPara = std::make_unique<DmMTextParagraph>(m_pMText);
        newPara->setAlignent(lastPara->getAlignment());
        newPara->lineAt(0)->setHeight(nlHeight);
        newParaRaw = newPara.get();
        auto addParaCmd = std::make_unique<MTextEdit_AddParaCmd>(m_pMText, std::move(newPara), m_pMText->size());
        addParaCmd->execute();
        m_cmds.emplace_back(std::move(addParaCmd));
    }
    // 在非最后段落结尾处添加新行
    else if (postChar != nullptr && postChar->isNewLine())
    {
        //在该段落后面插入新段落
        lastPara = postChar->ownerParagraph();
        int lastParaIdx = m_pMText->findPara(lastPara);
        auto newPara = std::make_unique<DmMTextParagraph>(m_pMText);
        newPara->setAlignent(lastPara->getAlignment());
        newPara->appendLineFeed(std::move(newLineChar));
        newParaRaw = newPara.get();
        auto addParaCmd = std::make_unique<MTextEdit_AddParaCmd>(m_pMText, std::move(newPara), lastParaIdx + 1);
        addParaCmd->execute();
        m_cmds.emplace_back(std::move(addParaCmd));
    }
    // 在段落中间处添加新行
    else
    {
        //在段落开头处换行
        if (preChar == nullptr)
        {
            //在该段落前面插入空段落
            lastPara = postChar->ownerParagraph();
            int lastParaIdx = m_pMText->findPara(lastPara);
            auto newPara = std::make_unique<DmMTextParagraph>(m_pMText);
            newPara->setAlignent(lastPara->getAlignment());
            newPara->appendLineFeed(std::move(newLineChar));
            newParaRaw = newPara.get();
            auto addParaCmd = std::make_unique<MTextEdit_AddParaCmd>(m_pMText, std::move(newPara), lastParaIdx);
            addParaCmd->execute();
            m_cmds.emplace_back(std::move(addParaCmd));
            newParaAfter = false;
        }
        //在段落中间处换行
        else
        {
            // 分割段落：先插入新段落，再经 MoveCharsCmd 转移字符所有权并追加换行符
            lastPara = preChar->ownerParagraph();
            int lastParaIdx = m_pMText->findPara(lastPara);

            auto newPara = std::make_unique<DmMTextParagraph>(m_pMText);
            newPara->setAlignent(lastPara->getAlignment());
            newParaRaw = newPara.get();
            auto addParaCmd = std::make_unique<MTextEdit_AddParaCmd>(m_pMText, std::move(newPara), lastParaIdx);
            addParaCmd->execute();
            m_cmds.emplace_back(std::move(addParaCmd));

            const int count = lastPara->indexOf(preChar) + 1;
            if (count > 0)
            {
                auto moveCharsCmd = std::make_unique<MTextEdit_MoveCharsCmd>(
                    m_pMText, lastPara, 0, count, newParaRaw, 0);
                moveCharsCmd->execute();
                m_cmds.emplace_back(std::move(moveCharsCmd));
            }

            auto appendNECmd = std::make_unique<MTextEdit_AppendNewLineCharCmd>(m_pMText, newParaRaw, std::move(newLineChar));
            appendNECmd->execute();
            m_cmds.emplace_back(std::move(appendNECmd));
            newParaAfter = false;
        }
    }

    m_afterPara = newParaAfter ? newParaRaw : lastPara; //形成的后面那个段落

    ICmd::execute();
}

/// @brief 撤销插入换行符
void MTextEdit_InsertLineFeedCmd::undo()
{
    for (auto it = m_cmds.rbegin(); it != m_cmds.rend(); ++it)
    {
        (*it)->undo();
    }
    ICmd::undo();
}

/// @brief 重做插入换行符
void MTextEdit_InsertLineFeedCmd::redo()
{
    for (auto& cmd : m_cmds)
    {
        cmd->redo();
    }
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_InsertLineFeedCmd::clear()
{
    for (auto it = m_cmds.rbegin(); it != m_cmds.rend(); ++it)
    {
        (*it)->clear();
    }
    m_cmds.clear();
}

/// @brief 执行粘贴内容
void MTextEdit_ContentPasteCmd::execute()
{
    //参考MTextContentCmdMgr::insertContentAtPos
    MTextContentCmdMgr mgr(m_pMText);
    //解析出命令
    std::vector<std::pair<bool, std::vector<MTextContentCmd*>>> cmdsList;
    mgr.parseContentToCmds(m_strPasteContent, cmdsList);

    //由命令生成文字
    insertEntitiesByCmds(m_originPreChar, m_originPostChar, cmdsList);

    // 释放命令列表
    for (auto item : cmdsList)
    {
        for (auto cmd : item.second)
        {
            delete cmd;
        }
    }

    ICmd::execute();
}

/// @brief 撤销粘贴内容
void MTextEdit_ContentPasteCmd::undo()
{
    for (auto it = m_cmds.rbegin(); it != m_cmds.rend(); ++it)
    {
        (*it)->undo();
    }
    ICmd::undo();
}

/// @brief 重做粘贴内容
void MTextEdit_ContentPasteCmd::redo()
{
    for (auto& cmd : m_cmds)
    {
        cmd->redo();
    }
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_ContentPasteCmd::clear()
{
    for (auto it = m_cmds.rbegin(); it != m_cmds.rend(); ++it)
    {
        (*it)->clear();
    }
    m_cmds.clear();
}

/// @brief 根据命令列表插入实体
void MTextEdit_ContentPasteCmd::insertEntitiesByCmds(const DmChar *preChar, const DmChar *postChar,
                                                     const std::vector<std::pair<bool, std::vector<MTextContentCmd *>>> &cmdsList)
{
    //参考MTextContentCmdMgr::insertEntitiesByCmds
    auto style = m_pMText->getDataConstPtr()->getTextStyle();
    double height = 0.0;
    DmColor color;
    QString fontName;
    bool isBold = false;
    bool isItalic = false;
    double widthFactor = 0.0;
    double slashAngle = 0.0;
    bool hasUnderline = false;
    bool hasStrikethrough = false;
    bool hasOverline = false;
    DmMText::initInfoFromStyle(style, color, height, widthFactor, slashAngle, fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
    height = m_pMText->getDataConstPtr()->getCharHeight();

    // 初始化文字
    if (m_pMText->size() == 0)
    {
        m_pMText->init(height);
    }

    //根据命令生成文字
    DmChar* preCharNew = const_cast<DmChar*>(preChar);
    DmChar* postCharNew = const_cast<DmChar*>(postChar);
    for (auto& cmds : cmdsList)
    {
        for (auto& cmd : cmds.second)
        {
            generateEntitiesByOneCmd(cmd, preCharNew, postCharNew, style, color, height, widthFactor, slashAngle, fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
        }
    }

    m_newPreChar = preCharNew;
    m_newPostChar = postCharNew;
}

/// @brief 处理单个命令（生成实体或设置当前信息）
void
MTextEdit_ContentPasteCmd::generateEntitiesByOneCmd(const MTextContentCmd *cmd, DmChar *&preChar, DmChar *&postChar,
                                                    const DmTextStyle *style, DmColor &color, double &height,
                                                    double &widthFactor, double &slashAngle, QString &fontName,
                                                    bool &isBold, bool &isItalic, bool &hasUnderline,
                                                    bool &hasStrikethrough, bool &hasOverline)
{
    //参考MTextContentCmdMgr::generateEntitiesByOneCmd
    DmMTextParagraph* thePara = nullptr;	//所插入的段落
    if (preChar == nullptr && postChar == nullptr)
    {
        thePara = static_cast<DmMTextParagraph*>(m_pMText->last());
    }
    else if (preChar == nullptr)
    {
        thePara = postChar->ownerParagraph();
    }
    else
    {
        thePara = preChar->ownerParagraph();
    }

    auto cmdType = cmd->getCmdType();
    switch (cmdType)
    {
        case MTextContentCmd::CmdType::Value:
        {
            QString str = cmd->getStrValue();
            insertStringEntities(thePara, str, preChar, postChar, style, color, height, widthFactor, slashAngle, fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
        }
            break;
        case MTextContentCmd::CmdType::UndefinedCmd:
            break;
        case MTextContentCmd::CmdType::FontShx:
        {
            bool nouse;
            int nousei;
            QString name;
            cmd->getFontValue(name, nouse, nouse, nousei, nousei);
            if (nullptr != DMFONTLIST->requestFont(name, false))
            {
                fontName = name;
                isBold = false;
                isItalic = false;
            }
        }
            break;
        case MTextContentCmd::CmdType::FontSystem:
        {
            QString nameNoPost;
            bool bold;
            bool italic;
            int nousei;
            cmd->getFontValue(nameNoPost, bold, italic, nousei, nousei);
            auto& trans = DMFONTLIST->FamilyToTranslateMap();
            auto itTrans = trans.find(nameNoPost);
            if (itTrans != trans.end())
            {
                nameNoPost = itTrans->second;
            }
            if (nullptr != DMFONTLIST->requestSysFontCloset(nameNoPost, bold, italic))
            {
                fontName = nameNoPost;
                isBold = bold;
                isItalic = italic;
            }
        }
            break;
        case MTextContentCmd::CmdType::ColorIndex:
        case MTextContentCmd::CmdType::ColorValue:
        {
            color = cmd->getColor();
        }
            break;
        case MTextContentCmd::CmdType::Height:
        {
            height = cmd->getDoubleValue();
        }
            break;
        case MTextContentCmd::CmdType::HeightFactor:
        {
            height *= cmd->getDoubleValue();
        }
            break;
        case MTextContentCmd::CmdType::OverlineOpen:
        {
            hasOverline = true;
        }
            break;
        case MTextContentCmd::CmdType::OverlineClose:
        {
            hasOverline = false;
        }
            break;
        case MTextContentCmd::CmdType::UnderlineOpen:
        {
            hasUnderline = true;
        }
            break;
        case MTextContentCmd::CmdType::UnderlineClose:
        {
            hasUnderline = false;
        }
            break;
        case MTextContentCmd::CmdType::StrikethroughOpen:
        {
            hasStrikethrough = true;
        }
            break;
        case MTextContentCmd::CmdType::StrikethroughClose:
        {
            hasStrikethrough = false;
        }
            break;
        case MTextContentCmd::CmdType::Oblique:
        {
            slashAngle = cmd->getDoubleValue();
        }
            break;
        case MTextContentCmd::CmdType::WidthFactor:
        {
            widthFactor = cmd->getDoubleValue();
        }
            break;
        case MTextContentCmd::CmdType::AddParagraph:
        {
            //参考：MTextEditor::keyPressEvent_Enter()
            auto insertCmd = std::make_unique<MTextEdit_InsertLineFeedCmd>(m_pMText, preChar, postChar, m_editor);
            insertCmd->execute();
            DmMTextParagraph* afterPara = insertCmd->getAfterPara();
            m_cmds.emplace_back(std::move(insertCmd));
            auto firstLine = afterPara ? afterPara->lineAt(0) : nullptr;
            preChar = nullptr;
            postChar = firstLine ? firstLine->charAt(0) : nullptr;
        }
            break;
        case MTextContentCmd::CmdType::AddSlash:
        {
            QString str("\\");
            insertStringEntities(thePara, str, preChar, postChar, style, color, height, widthFactor, slashAngle, fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
        }
            break;
        case MTextContentCmd::CmdType::AddBraceOpen:
        {
            QString str("{");
            insertStringEntities(thePara, str, preChar, postChar, style, color, height, widthFactor, slashAngle, fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
        }
            break;
        case MTextContentCmd::CmdType::AddBraceClose:
        {
            QString str("}");
            insertStringEntities(thePara, str, preChar, postChar, style, color, height, widthFactor, slashAngle, fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
        }
            break;
        case MTextContentCmd::CmdType::ParagraphAlignCenter:
        {
            auto alignCmd = std::make_unique<MTextEdit_SetParaAlignmentCmd>(m_pMText, thePara, DmMTextParagraph::Alignment::Mid);
            alignCmd->execute();
            m_cmds.emplace_back(std::move(alignCmd));
        }
            break;
        case MTextContentCmd::CmdType::ParagraphAlignRight:
        {
            auto alignCmd = std::make_unique<MTextEdit_SetParaAlignmentCmd>(m_pMText, thePara, DmMTextParagraph::Alignment::Right);
            alignCmd->execute();
            m_cmds.emplace_back(std::move(alignCmd));
        }
            break;
        case MTextContentCmd::CmdType::ParagraphAlignDistribute:
        {
            auto alignCmd = std::make_unique<MTextEdit_SetParaAlignmentCmd>(m_pMText, thePara, DmMTextParagraph::Alignment::Distribute);
            alignCmd->execute();
            m_cmds.emplace_back(std::move(alignCmd));
        }
            break;
        case MTextContentCmd::CmdType::ParagraphAlignLeft:
        {
            auto alignCmd = std::make_unique<MTextEdit_SetParaAlignmentCmd>(m_pMText, thePara, DmMTextParagraph::Alignment::Left);
            alignCmd->execute();
            m_cmds.emplace_back(std::move(alignCmd));
        }
            break;
        case MTextContentCmd::CmdType::ParagraphAlignDefault:
        {
            auto alignCmd = std::make_unique<MTextEdit_SetParaAlignmentCmd>(m_pMText, thePara, DmMTextParagraph::Alignment::Default);
            alignCmd->execute();
            m_cmds.emplace_back(std::move(alignCmd));
        }
            break;
        case MTextContentCmd::CmdType::ParagraphAlignJustify:
        {
            auto alignCmd = std::make_unique<MTextEdit_SetParaAlignmentCmd>(m_pMText, thePara, DmMTextParagraph::Alignment::Justify);
            alignCmd->execute();
            m_cmds.emplace_back(std::move(alignCmd));
        }
            break;
        // 其余暂不处理
        case MTextContentCmd::CmdType::NonBreakingSpace:
            break;
        case MTextContentCmd::CmdType::Stack:
            break;
        case MTextContentCmd::CmdType::CharSpacing:
            break;
        case MTextContentCmd::CmdType::Alignment:
            break;
        case MTextContentCmd::CmdType::LineSpace:
            break;
        case MTextContentCmd::CmdType::ItemNumber:
            break;
        default:
            break;
    }
}

/// @brief 插入字符串实体到段落
void MTextEdit_ContentPasteCmd::insertStringEntities(DmMTextParagraph* para, const QString &str, DmChar *&preChar, DmChar *&postChar,
                                                     const DmTextStyle *style, const DmColor &color,
                                                     const double &height, const double &widthFactor,
                                                     const double &slashAngle, const QString &fontName,
                                                     const bool &isBold, const bool &isItalic, const bool &hasUnderline,
                                                     const bool &hasStrikethrough, const bool &hasOverline)
{
    //创建文字
    std::vector<std::unique_ptr<DmChar>> chs;
    for (auto ch : str)
    {
        QString charStr(ch);
        auto c = DmMText::createChar(charStr, style, color, height, widthFactor, slashAngle, fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
        if (!c)
        {
            continue;
        }
        chs.emplace_back(std::move(c));
    }

    //添加执行命令
    if (!chs.empty())
    {
        int idx = 0;
        para->locateCharIndex(preChar, postChar, idx);
        DmChar* lastRaw = chs.back().get();
        auto cmd = std::make_unique<MTextEdit_AddCharsCmd>(m_pMText, para, std::move(chs), idx);
        cmd->execute();
        m_cmds.emplace_back(std::move(cmd));
        preChar = lastRaw;
    }
}

/// @brief 构造调整大小命令（自动读取编辑器原始右下角世界坐标）
MTextEdit_ResizeCmd::MTextEdit_ResizeCmd(MTextEditor* editor, const GePoint3d& newRightBottom)
    : m_editor(editor)
    , m_originRightBottom(editor ? editor->getRightBottom() : GePoint3d::kOrigin)
    , m_newRightBottom(newRightBottom)
{
}

/// @brief 构造调整大小命令（显式指定起止右下角世界坐标）
MTextEdit_ResizeCmd::MTextEdit_ResizeCmd(MTextEditor* editor, const GePoint3d& originRightBottom, const GePoint3d& newRightBottom)
    : m_editor(editor)
    , m_originRightBottom(originRightBottom)
    , m_newRightBottom(newRightBottom)
{
}

/// @brief 执行调整大小
void MTextEdit_ResizeCmd::execute()
{
    m_editor->setRightBottom(m_newRightBottom);
    m_editor->onBoundsChanged();
    ICmd::execute();
}

/// @brief 撤销调整大小
void MTextEdit_ResizeCmd::undo()
{
    m_editor->setRightBottom(m_originRightBottom);
    m_editor->onBoundsChanged();
    ICmd::undo();
}

/// @brief 重做调整大小
void MTextEdit_ResizeCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_ResizeCmd::clear()
{
}

/// @brief 构造改变文字样式命令
MTextEdit_ChangeStyleCmd::MTextEdit_ChangeStyleCmd(DmMText *mtext, DmTextStyle *textStyle)
    : m_mtext(mtext)
    , m_newTextStyle(textStyle)
{
    m_originTextStyle = mtext->getTextStyle();
    MTextContentCmdMgr mgr(mtext);
    m_content = mgr.generateContent();
}

/// @brief 执行改变文字样式
void MTextEdit_ChangeStyleCmd::execute()
{
    m_stashedParas.clear();
    m_mtext->takeParas(0, m_mtext->size(), m_stashedParas);

    auto data = m_mtext->getData();
    data.setTextStyle(m_newTextStyle);
    data.setTextString(m_content);
    m_mtext->setData(data);
    m_mtext->update();

    ICmd::execute();
}

/// @brief 撤销改变文字样式
void MTextEdit_ChangeStyleCmd::undo()
{
    std::vector<std::unique_ptr<DmMTextParagraph>> currentParas;
    m_mtext->takeParas(0, m_mtext->size(), currentParas);
    m_mtext->setTextStyle(m_originTextStyle);
    m_mtext->insertParas(0, std::move(m_stashedParas));
    m_stashedParas = std::move(currentParas);
    ICmd::undo();
}

/// @brief 重做改变文字样式
void MTextEdit_ChangeStyleCmd::redo()
{
    std::vector<std::unique_ptr<DmMTextParagraph>> currentParas;
    m_mtext->takeParas(0, m_mtext->size(), currentParas);
    m_mtext->setTextStyle(m_newTextStyle);
    m_mtext->insertParas(0, std::move(m_stashedParas));
    m_stashedParas = std::move(currentParas);
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_ChangeStyleCmd::clear()
{
    m_stashedParas.clear();
}

/// @brief 构造缩放字符命令
MTextEdit_ModifyCharCmd::MTextEdit_ModifyCharCmd(DmChar *theChar, double scale)
    : m_char(theChar)
    , m_newData(scale)
    , m_subCmdType(SubCmdType::Scale)
{
}

/// @brief 构造改变颜色命令
MTextEdit_ModifyCharCmd::MTextEdit_ModifyCharCmd(DmChar *theChar, DmColor color)
    : m_char(theChar)
    , m_newData(color)
    , m_subCmdType(SubCmdType::ChangeColor)
{
    m_originData = m_char->color();
}

/// @brief 构造格式修改命令
MTextEdit_ModifyCharCmd::MTextEdit_ModifyCharCmd(DmChar *theChar, MTextEdit_ModifyCharCmd::SubCmdType cmdType)
    : m_char(theChar)
    , m_subCmdType(cmdType)
{
}

/// @brief 执行修改字符格式
void MTextEdit_ModifyCharCmd::execute()
{
    switch (m_subCmdType)
    {
        case SubCmdType::Scale:
        {
            double scale = std::get<double>(m_newData);
            m_char->scale(GePoint3d::kOrigin, GeVector3d(scale, scale, 1.0));
        }
            break;
        case SubCmdType::ChangeColor:
        {
            m_char->setColor(std::get<DmColor>(m_newData));
        }
            break;
        case SubCmdType::AddUnderline:
        {
            m_char->addUnderline();
        }
            break;
        case SubCmdType::RemoveUnderline:
        {
            m_char->removeUnderline();
        }
            break;
        case SubCmdType::AddStrikethrough:
        {
            m_char->addStrikethrough();
        }
            break;
        case SubCmdType::RemoveStrikethrough:
        {
            m_char->removeStrikethrough();
        }
            break;
        case SubCmdType::AddOverline:
        {
            m_char->addOverline();
        }
            break;
        case SubCmdType::RemoveOverline:
        {
            m_char->removeOverline();
        }
            break;
    }

    ICmd::execute();
}

/// @brief 撤销修改字符格式
void MTextEdit_ModifyCharCmd::undo()
{
    switch (m_subCmdType)
    {
        case SubCmdType::Scale:
        {
            double scale = 1.0 / std::get<double>(m_newData);
            m_char->scale(GePoint3d::kOrigin, GeVector3d(scale, scale, 1.0));
        }
            break;
        case SubCmdType::ChangeColor:
        {
            m_char->setColor(std::get<DmColor>(m_originData));
        }
            break;
        case SubCmdType::AddUnderline:
        {
            m_char->removeUnderline();
        }
            break;
        case SubCmdType::RemoveUnderline:
        {
            m_char->addUnderline();
        }
            break;
        case SubCmdType::AddStrikethrough:
        {
            m_char->removeStrikethrough();
        }
            break;
        case SubCmdType::RemoveStrikethrough:
        {
            m_char->addStrikethrough();
        }
            break;
        case SubCmdType::AddOverline:
        {
            m_char->removeOverline();
        }
            break;
        case SubCmdType::RemoveOverline:
        {
            m_char->addOverline();
        }
            break;
    }

    ICmd::undo();
}

/// @brief 重做修改字符格式
void MTextEdit_ModifyCharCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_ModifyCharCmd::clear()
{
}

/// @brief 构造替换字符命令
MTextEdit_ReplaceCharCmd::MTextEdit_ReplaceCharCmd(DmMText *pMText, DmChar *originChar, std::unique_ptr<DmChar> newChar)
    : m_pMText(pMText)
    , m_originChar(originChar)
    , m_pendingNewChar(std::move(newChar))
{
    m_para = originChar->ownerParagraph();
    m_index = m_para->indexOf(originChar);
}

/// @brief 执行替换字符
void MTextEdit_ReplaceCharCmd::execute()
{
    auto cmd = std::make_unique<MTextEdit_RemoveCharsCmd>(m_pMText, m_para, m_index, 1);
    cmd->execute();
    m_cmds.emplace_back(std::move(cmd));

    std::vector<std::unique_ptr<DmChar>> added;
    if (m_pendingNewChar)
    {
        added.emplace_back(std::move(m_pendingNewChar));
    }
    auto addCmd = std::make_unique<MTextEdit_AddCharsCmd>(m_pMText, m_para, std::move(added), m_index);
    addCmd->execute();
    m_cmds.emplace_back(std::move(addCmd));

    ICmd::execute();
}

/// @brief 撤销替换字符
void MTextEdit_ReplaceCharCmd::undo()
{
    for (auto it = m_cmds.rbegin(); it != m_cmds.rend(); ++it)
    {
        (*it)->undo();
    }
    ICmd::undo();
}

/// @brief 重做替换字符
void MTextEdit_ReplaceCharCmd::redo()
{
    for (auto& cmd : m_cmds)
    {
        cmd->redo();
    }
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_ReplaceCharCmd::clear()
{
    m_pendingNewChar.reset();
    for (auto it = m_cmds.rbegin(); it != m_cmds.rend(); ++it)
    {
        (*it)->clear();
    }
    m_cmds.clear();
}

/// @brief 构造修改对正命令
MTextEdit_ModifyJustificationCmd::MTextEdit_ModifyJustificationCmd(DmMText *mtext, EMTextMode justification)
    : m_pMText(mtext)
    , m_newJustification(justification)
{
    m_originJustification = mtext->getJustification();
}

/// @brief 执行修改对正
void MTextEdit_ModifyJustificationCmd::execute()
{
    auto data = m_pMText->getDataConstPtr();
    const_cast<MTextData*>(data)->setJustification(m_newJustification);
    ICmd::execute();
}

/// @brief 撤销修改对正
void MTextEdit_ModifyJustificationCmd::undo()
{
    m_pMText->setJustification(m_originJustification);
    ICmd::undo();
}

/// @brief 重做修改对正
void MTextEdit_ModifyJustificationCmd::redo()
{
    execute();
    ICmd::redo();
}

/// @brief 清理资源
void MTextEdit_ModifyJustificationCmd::clear()
{
}

/// @brief 构造段落对齐命令
MTextEdit_ParasAlignCmd::MTextEdit_ParasAlignCmd(DmMText *mtext, const std::vector<DmMTextParagraph *>& paras,
                                                 DmMTextParagraph::Alignment newAlign)
    : m_pMText(mtext)
    , m_paras(paras)
    , m_newAlign(newAlign)
{
     for (auto para : m_paras)
     {
         m_originAligns.emplace_back(para->getAlignment());
     }
}

/// @brief 执行段落对齐
void MTextEdit_ParasAlignCmd::execute()
{
    for (auto para : m_paras)
    {
        para->setAlignent(m_newAlign);
    }
}

/// @brief 撤销段落对齐
void MTextEdit_ParasAlignCmd::undo()
{
    int count = static_cast<int>(m_paras.size());
    for (int i = 0; i < count; i++)
    {
        m_paras.at(i)->setAlignent(m_originAligns.at(i));
    }
}

/// @brief 重做段落对齐
void MTextEdit_ParasAlignCmd::redo()
{
    execute();
}

/// @brief 清理资源
void MTextEdit_ParasAlignCmd::clear()
{
}
