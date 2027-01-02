/**
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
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

/// @file DmMTextContentCmd.cpp
/// @brief S5 过渡空壳：DmMText 已迁移至 DmMTextParser + DmTextLayoutEngine + MTextEditDocument，
///        全仓已无调用方。按 S5 禁区暂保留本文件以维持构建，待 S6 统一删除。

#include "DmMTextContentCmd.h"

MTextContentCmd::MTextContentCmd(MTextContentCmd::CmdType cmdType, const QString& fullCmdString)
    : m_cmdType(cmdType)
    , m_strFullCmdString(fullCmdString)
    , m_strVal()
    , m_iVal(0)
    , m_dVal(0.0)
    , m_strFontName()
    , m_bBold(false)
    , m_bItalic(false)
    , m_iCodePage(0)
    , m_iPitch(0)
{
}

void MTextContentCmd::getFontValue(QString& fontName, bool& isBold, bool& isItalic, int& codePage, int& pitch) const
{
    fontName = m_strFontName;
    isBold = m_bBold;
    isItalic = m_bItalic;
    codePage = m_iCodePage;
    pitch = m_iPitch;
}

void MTextContentCmd::setFontValue(const QString& fontName, const bool& isBold, const bool& isItalic,
                                   const int& codePage, const int& pitch)
{
    m_strFontName = fontName;
    m_bBold = isBold;
    m_bItalic = isItalic;
    m_iCodePage = codePage;
    m_iPitch = pitch;
}

QString MTextContentCmd::computeCmdString()
{
    return QString();
}

bool MTextContentCmd::CmdNeedSemicolon(MTextContentCmd::CmdType /*cmdType*/)
{
    return false;
}

MTextContentCmd::CmdType MTextContentCmd::ParaAlignTypeToCmdType(DmMTextParagraph::Alignment /*align*/)
{
    return MTextContentCmd::CmdType::UndefinedCmd;
}

MTextContentCmdMgr::MTextContentCmdMgr(DmMText* mtext)
    : m_pMText(mtext)
{
}

QString MTextContentCmdMgr::generateContent()
{
    return QString();
}

void MTextContentCmdMgr::generateEntities()
{
}

void MTextContentCmdMgr::freeCmdList(std::vector<std::pair<bool, std::vector<MTextContentCmd*>>>& cmdsList)
{
    for (auto& group : cmdsList)
    {
        for (MTextContentCmd* cmd : group.second)
        {
            delete cmd;
        }
    }
    cmdsList.clear();
}

QString MTextContentCmdMgr::generateContentOfRange(const DmChar* /*startChar*/, const DmChar* /*endChar*/)
{
    return QString();
}

DmChar* MTextContentCmdMgr::insertContentAtPos(const DmChar* /*preChar*/, const DmChar* /*postChar*/,
                                               const QString& /*content*/)
{
    return nullptr;
}

void MTextContentCmdMgr::parseContentToCmds(const QString& /*content*/,
                                            std::vector<std::pair<bool, std::vector<MTextContentCmd*>>>& /*cmds*/)
{
}

MTextContentCmd::CmdType MTextContentCmdMgr::getCmdTypeOfChar(const QString& /*c*/)
{
    return MTextContentCmd::CmdType::UndefinedCmd;
}

MTextContentCmd* MTextContentCmdMgr::generateCmd(const QString& /*cmdStr*/, MTextContentCmd::CmdType /*preprocessedType*/)
{
    return nullptr;
}

QStringList MTextContentCmdMgr::splitContent(const QString& /*content*/) const
{
    return QStringList();
}

void MTextContentCmdMgr::parseSubContent(const QString& /*subContent*/, std::vector<MTextContentCmd*>& /*cmds*/)
{
}

void MTextContentCmdMgr::generateEntitiesByCmds(const std::vector<std::pair<bool, std::vector<MTextContentCmd*>>>& /*cmdsList*/)
{
}

DmChar* MTextContentCmdMgr::insertEntitiesByCmds(const DmChar* /*preChar*/, const DmChar* /*postChar*/,
                                                 const std::vector<std::pair<bool, std::vector<MTextContentCmd*>>>& /*cmdsList*/)
{
    return nullptr;
}

void MTextContentCmdMgr::generateEntitiesByOneCmd(const MTextContentCmd* /*cmd*/, bool /*insert*/,
                                                  DmChar*& /*preChar*/, DmChar*& /*postChar*/,
                                                  const DmTextStyle* /*style*/, DmColor& /*color*/,
                                                  double& /*height*/, double& /*widthFactor*/, double& /*slashAngle*/,
                                                  QString& /*fontName*/, bool& /*isBold*/, bool& /*isItalic*/,
                                                  bool& /*hasUnderline*/, bool& /*hasStrikethrough*/, bool& /*hasOverline*/)
{
}

void MTextContentCmdMgr::addStringEntities(const QString& /*str*/, const DmTextStyle* /*style*/,
                                           const DmColor& /*color*/, const double& /*height*/,
                                           const double& /*widthFactor*/, const double& /*slashAngle*/,
                                           const QString& /*fontName*/, const bool& /*isBold*/, const bool& /*isItalic*/,
                                           const bool& /*hasUnderline*/, const bool& /*hasStrikethrough*/,
                                           const bool& /*hasOverline*/)
{
}

void MTextContentCmdMgr::insertStringEntities(const QString& /*str*/, DmChar*& /*preChar*/, DmChar*& /*postChar*/,
                                              const DmTextStyle* /*style*/, const DmColor& /*color*/,
                                              const double& /*height*/, const double& /*widthFactor*/,
                                              const double& /*slashAngle*/, const QString& /*fontName*/,
                                              const bool& /*isBold*/, const bool& /*isItalic*/,
                                              const bool& /*hasUnderline*/, const bool& /*hasStrikethrough*/,
                                              const bool& /*hasOverline*/)
{
}

bool MTextContentCmdMgr::isCharMatchTextStyle(const DmChar* /*c*/)
{
    return false;
}

void MTextContentCmdMgr::parseMTextToCmds(std::vector<std::pair<bool, std::vector<MTextContentCmd*>>>& /*cmds*/)
{
}

void MTextContentCmdMgr::parseMTextRangeToCmds(std::vector<std::vector<MTextContentCmd*>>& /*cmds*/,
                                              const DmChar* /*startChar*/, const DmChar* /*endChar*/)
{
}

void MTextContentCmdMgr::generateNoFormatCmdsOfChar(const DmChar* /*c*/, std::vector<MTextContentCmd*>& /*cmds*/)
{
}

QString MTextContentCmdMgr::parseCmdsToContent(const std::vector<std::pair<bool, std::vector<MTextContentCmd*>>>& /*cmdsList*/)
{
    return QString();
}

void MTextContentCmdMgr::generateCmdsOfCharFormat(const DmChar* /*c*/, const bool& /*init*/,
                                                  std::vector<MTextContentCmd*>& /*cmds*/, DmColor& /*color*/,
                                                  double& /*height*/, double& /*widthFactor*/, double& /*slashAngle*/,
                                                  QString& /*fontName*/, bool& /*isBold*/, bool& /*isItalic*/,
                                                  bool& /*hasUnderline*/, bool& /*hasStrikethrough*/,
                                                  bool& /*hasOverline*/)
{
}

void MTextContentCmdMgr::generateCmdsOfDataChange(const bool& /*init*/, std::vector<MTextContentCmd*>& /*cmds*/,
                                                  const DmColor& /*newColor*/, const double& /*newHeight*/,
                                                  const double& /*newWidthFactor*/, const double& /*newSlashAngle*/,
                                                  const bool& /*newHasUnderline*/, const bool& /*newHasStrikethrough*/,
                                                  const bool& /*newHasOverline*/, DmColor& /*color*/,
                                                  double& /*height*/, double& /*widthFactor*/, double& /*slashAngle*/,
                                                  bool& /*hasUnderline*/, bool& /*hasStrikethrough*/,
                                                  bool& /*hasOverline*/)
{
}

void MTextContentCmdMgr::generateCmdsOfFormatChangeToTextStyle(std::vector<MTextContentCmd*>& /*cmds*/,
                                                               DmColor& /*color*/, double& /*height*/,
                                                               double& /*widthFactor*/, double& /*slashAngle*/,
                                                               QString& /*fontName*/, bool& /*isBold*/,
                                                               bool& /*isItalic*/, bool& /*hasUnderline*/,
                                                               bool& /*hasStrikethrough*/, bool& /*hasOverline*/)
{
}

void MTextContentCmdMgr::combineContinuousValueCmds(std::vector<MTextContentCmd*>& /*cmds*/)
{
}
