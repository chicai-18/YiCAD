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


/// @file DmMText.cpp
/// @brief 多行文字实体类实现，管理段落/行/字符的层级结构

#include "TextConsts.h"
#include "DmMText.h"
#include "DmMTextParagraph.h"
#include "DmMTextLine.h"
#include "DmChar.h"
#include "DmSolid.h"
#include "DmFont.h"
#include "DmFontList.h"
#include "DmCharTemplate.h"
#include "DmTextStyle.h"
#include "DmPen.h"
#include "DmEntityGroup.h"
#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "Math2d.h"
#include "DmMTextContentCmd.h"
#include "DmMemento.h"
#include "GeInterop.h"
#include <cassert>
#include <cmath>

TYPESYSTEM_SOURCE(DmMText, DmEntity, 0);

namespace
{
using DmMTextMemento = DmDataMemento<DmEntityBaseState, MTextData>;
}  // namespace

std::unique_ptr<IDmMemento> DmMText::captureMemento() const
{
    MTextData snapshot = m_data ? *m_data : MTextData();
    return std::make_unique<DmMTextMemento>(
        captureEntityBase(),
        std::move(snapshot));
}

void DmMText::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmMTextMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    if (!m_data)
    {
        m_data = std::make_shared<MTextData>();
    }
    swapEntityBase(m->base);
    std::swap(*m_data, m->data);
    if (m_data && m_data->getTextStyle())
    {
        update();
    }
    else
    {
        clear();
        resetBorders();
        bumpRevision();
    }
}

DmMText::DmMText(DmEntity* /*parent*/)
    : DmEntity()
{
}

DmMText::DmMText(DmEntity* /*parent*/, const MTextData& d)
    : DmEntity()
{
    m_data = std::shared_ptr<MTextData>(new MTextData(d));
}

DmMText::DmMText(const DmMText& other)
    : DmEntity(other)
    , m_data(other.m_data ? std::make_shared<MTextData>(*other.m_data) : std::make_shared<MTextData>())
{
}

DmMText::~DmMText() = default;

DM::EntityType DmMText::getEntityType() const
{
    return DM::EntityMText;
}

MTextData DmMText::getData() const
{
    return *m_data;
}

DmEntity* DmMText::clone() const
{
    auto* clonedText = new DmMText(*this);
    clonedText->update();
    return clonedText;
}

bool DmMText::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }

    const GeVector3d oldNormal = m_data->normal();
    GeVector3d ocsX;
    GeVector3d ocsY;
    GeVector3d ocsZ;
    GeVector3d::arbitraryAxisBasis(oldNormal, ocsX, ocsY, ocsZ);

    const GePoint3d oldPos = m_data->position();
    GeVector3d newNormal = oldNormal;
    double newElevation = m_data->elevation();
    transformOcsPlane(xform, newNormal, newElevation, &oldPos);

    GeVector3d newOcsX;
    GeVector3d newOcsY;
    GeVector3d newOcsZ;
    GeVector3d::arbitraryAxisBasis(newNormal, newOcsX, newOcsY, newOcsZ);

    const double oldAngle = m_data->getAngle();
    const GeVector3d oldDir = ocsX * std::cos(oldAngle) + ocsY * std::sin(oldAngle);
    const GeVector3d newDir = xform.transformVector(oldDir);
    const double scaleFactor = newDir.length();
    if (scaleFactor <= GeTol::defaultTol().equalVector)
    {
        return false;
    }

    for (auto& para : m_paragraphs)
    {
        if (para)
        {
            (void)para->transformBy(xform);
        }
    }

    // 修复旧实现 rotate 误用 m_data->getAngle() 以及 scale 误乘 angle * factor.x 的缺陷
    m_data->setPosition(xform.transformPoint(oldPos));
    m_data->setAngle(Math2d::correctAngle(std::atan2(newDir.dot(newOcsY), newDir.dot(newOcsX))));
    if (std::fabs(scaleFactor - 1.0) > 1.0e-12)
    {
        m_data->setLineSpace(m_data->getLineSpace() * scaleFactor);
        m_data->setCharHeight(m_data->getCharHeight() * scaleFactor);
        m_data->setDefineWidth(m_data->getDefineWidth() * scaleFactor);
        m_data->setDefineHeight(m_data->getDefineHeight() * scaleFactor);
    }
    m_data->setNormal(newNormal);
    m_data->setElevation(newElevation);
    calculateBorders();
    return true;
}

void DmMText::moveEntities(const DmVector& offset)
{
    for (auto& para : m_paragraphs)
    {
        if (para)
        {
            para->move(offset);
        }
    }
}

void DmMText::rotateEntities(const DmVector& center, const double& angle)
{
    DmVector angleVector(angle);
    for (auto& para : m_paragraphs)
    {
        if (para)
        {
            para->rotate(center, angleVector);
        }
    }
}

int DmMText::getSelectCharCount(const DmChar* preCharBegin, const DmChar* postCharBegin,
    const DmChar* preCharEnd, const DmChar* postCharEnd)
{
    int index1 = -1;
    int index2 = -1;
    locateCharIndex(preCharBegin, postCharBegin, index1);
    locateCharIndex(preCharEnd, postCharEnd, index2);
    if (index1 < 0)
    {
        return 0;
    }
    const bool hasTrailingEmptyPara = !m_paragraphs.empty() && last() && last()->getCharsCount(true) == 0;
    if (index2 < 0 && preCharEnd == nullptr && postCharEnd == nullptr
        && size() >= 2 && hasTrailingEmptyPara)
    {
        int totalChars = 0;
        for (const auto& para : m_paragraphs)
        {
            if (para)
            {
                totalChars += para->getCharsCount(true);
            }
        }
        index2 = totalChars;
    }
    return index2 > index1 ? (index2 - index1) : 0;
}

int DmMText::indexOf(const DmChar* ch) const
{
    int idx = 0;
    for (const auto& para : m_paragraphs)
    {
        if (!para)
        {
            continue;
        }
        for (const DmMTextLine* line : *para)
        {
            if (!line)
            {
                continue;
            }
            for (const DmChar* c : *line)
            {
                if (c == ch)
                {
                    return idx;
                }
                ++idx;
            }
        }
    }
    return -1;
}

DmChar* DmMText::getCharByIndex(int idx) const
{
    if (idx < 0)
    {
        return nullptr;
    }
    int currentIdx = 0;
    for (const auto& para : m_paragraphs)
    {
        if (!para)
        {
            continue;
        }
        const int lineCount = para->size();
        for (int li = 0; li < lineCount; ++li)
        {
            DmMTextLine* line = para->lineAt(li);
            if (!line)
            {
                continue;
            }
            const int charCount = line->size();
            if (idx < currentIdx + charCount)
            {
                return line->charAt(idx - currentIdx);
            }
            currentIdx += charCount;
        }
    }
    return nullptr;
}

void DmMText::replaceByChars(std::vector<std::unique_ptr<DmChar>> newChars, std::vector<std::unique_ptr<DmChar>>& originChars)
{
    takeAllChars(originChars);

    // 重新构建段落
    DmMTextParagraph* para = nullptr;
    DmMTextLine* line = nullptr;
    for (auto& ch : newChars)
    {
        if (!ch)
        {
            continue;
        }
        if (!para)
        {
            auto created = std::make_unique<DmMTextParagraph>(this);
            para = created.get();
            line = para->first();
            m_paragraphs.emplace_back(std::move(created));
        }
        const bool isNl = ch->isNewLine();
        line->addChar(std::move(ch));
        if (isNl)
        {
            para = nullptr;
            line = nullptr;
        }
    }

    // 保证至少一个段落
    if (m_paragraphs.empty())
    {
        m_paragraphs.emplace_back(std::make_unique<DmMTextParagraph>(this));
    }
    updateTextPosition();
}

void DmMText::takeAllChars(std::vector<std::unique_ptr<DmChar>>& chs)
{
    for (auto& para : m_paragraphs)
    {
        if (para)
        {
            para->takeAllChars(chs);
        }
    }
    m_paragraphs.clear();
}

void DmMText::insertChars(const DmChar* preChar, const DmChar* postChar,
    std::vector<std::unique_ptr<DmChar>> charsToInsert)
{
    DmMTextParagraph* para = getParagraph(preChar, postChar);
    if (!para)
    {
        return;
    }
    para->insertChars(preChar, postChar, std::move(charsToInsert));
}

void DmMText::locateByIndex(int index, DmChar*& preChar, DmChar*& postChar) const
{
    if (index == -1)
    {
        preChar = nullptr;
        postChar = nullptr;
        return;
    }
    postChar = getCharByIndex(index);
    preChar = getCharByIndex(index - 1);
    if (preChar && preChar->isNewLine())
    {
        preChar = nullptr;
    }
}

void DmMText::locateCharIndex(const DmChar* preChar, const DmChar* postChar, int& index)
{
    if (preChar == nullptr && postChar == nullptr)
    {
        index = -1;
        return;
    }
    else
    {
        if (preChar != nullptr)
        {
            index = indexOf(preChar) + 1;
        }
        // postChar != nullptr
        else
        {
            index = indexOf(postChar);
        }
    }
}

void DmMText::locateChar(const DmVector& pos, const bool force, DmChar*& preChar,
    DmChar*& postChar, const bool containNewLine)
{
    preChar = nullptr;
    postChar = nullptr;
    DmMTextParagraph* para = nullptr;

    // 检索每一段落
    for (auto& paraIter : m_paragraphs)
    {
        if (!paraIter)
        {
            continue;
        }
        paraIter->locateChar(pos, false, preChar, postChar, containNewLine);
        if (preChar != nullptr || postChar != nullptr)
        {
            break;
        }
    }

    // 如果没有检索到位置，按需要强制取最后一行
    if (preChar == nullptr && postChar == nullptr)
    {
        if (force)
        {
            // 只有存在段落才检索位置
            if (size() != 0)
            {
                para = paraAt(size() - 1);
                para->locateChar(pos, true, preChar, postChar, containNewLine);
            }
        }
    }
}

DmMTextParagraph* DmMText::getParagraph(const DmChar* preChar, const DmChar* postChar)
{
    DmMTextParagraph* para = nullptr;
    if (preChar == nullptr && postChar == nullptr)
    {
        para = paraAt(size() - 1);
    }
    else
    {
        para = nullptr;
        if (preChar != nullptr)
        {
            para = preChar->ownerParagraph();
        }
        else if (postChar != nullptr)
        {
            para = postChar->ownerParagraph();
        }
    }
    return para;
}

void DmMText::insertChar(const DmChar* preChar, const DmChar* postChar, std::unique_ptr<DmChar> charToInsert)
{
    DmMTextParagraph* para = getParagraph(preChar, postChar);
    if (!para)
    {
        return;
    }
    para->insertChar(preChar, postChar, std::move(charToInsert));
}

void DmMText::updateParas()
{
    // 提取文字，清空原始段落并重建
    std::vector<std::unique_ptr<DmChar>> chs;
    takeAllChars(chs);
    std::vector<std::unique_ptr<DmChar>> nouse;
    replaceByChars(std::move(chs), nouse);
}

void DmMText::updateTextPosition()
{
    // 从起始段落往下更新文字位置（按左上对正），此后的每个段落，每行的高度，文字个数均已确定
    for (std::size_t i = 0; i < m_paragraphs.size(); ++i)
    {
        DmMTextParagraph* para = m_paragraphs[i].get();
        if (i != 0)
        {
            const DmMTextParagraph* lastPara = m_paragraphs[i - 1].get();
            const double lastParaHeight = lastPara->getHeight();
            const DmVector leftTop = lastPara->getLeftTop() + DmVector(0.0, -lastParaHeight);
            para->setLeftTop(leftTop);
        }
        else
        {
            para->setLeftTop(getPosition());
        }
        para->updateTextPosition(m_data->getDefineWidth());
    }

    // 如果不是左上对正，全部段落里的文字水平位置需要重排
    if (getJustification() != EMTextMode::kTextTopLeft)
    {
        updateTextPositionByJustification();
    }
}

void DmMText::updateTextPositionByJustification()
{
    // 求出从顶部往下的偏移
    double height = calculateHeight();
    double defHeight = m_data->getDefineHeight();
    double vOffset = 0.0;
    if (isJustifyAlignVMid())
    {
        vOffset = -(defHeight - height) / 2.0;
    }
    else if (isJustifyAlignVBottom())
    {
        vOffset = -(defHeight - height);
    }
    if (vOffset == 0.0)
    {
        return;
    }

    // 更新每个段落
    double defWidth = m_data->getDefineWidth();
    for (auto& para : m_paragraphs)
    {
        if (para)
        {
            const DmVector leftTop = para->getLeftTop();
            para->setLeftTop(DmVector(leftTop.x, leftTop.y + vOffset));
            para->updateTextPosition(defWidth);
        }
    }
}

DmMTextParagraph* DmMText::newParagraph(const DmChar* preChar, const DmChar* postChar,
    std::unique_ptr<DmChar> newLineChar)
{
    if (!newLineChar)
    {
        return nullptr;
    }
    DmMTextParagraph* newParaRaw = nullptr;
    DmMTextParagraph* lastPara = nullptr;
    bool newParaAfter = true;
    // 在最后段落的最后一行添加新行
    if (postChar == nullptr)
    {
        lastPara = paraAt(size() - 1);
        const double nlHeight = newLineChar->getNominalHeight();
        lastPara->appendLineFeed(std::move(newLineChar));
        auto newPara = std::make_unique<DmMTextParagraph>(this);
        newPara->setAlignent(lastPara->getAlignment());
        newPara->lineAt(0)->setHeight(nlHeight);
        newParaRaw = newPara.get();
        addPara(std::move(newPara));
    }
    // 在非最后段落结尾处添加新行
    else if (postChar->isNewLine())
    {
        lastPara = postChar->ownerParagraph();
        const int lastParaIdx = findPara(lastPara);
        auto newPara = std::make_unique<DmMTextParagraph>(this);
        newPara->setAlignent(lastPara->getAlignment());
        newPara->appendLineFeed(std::move(newLineChar));
        newParaRaw = newPara.get();
        insertPara(lastParaIdx + 1, std::move(newPara));
    }
    // 在段落中间处添加新行
    else
    {
        // 在段落开头处换行
        if (preChar == nullptr)
        {
            lastPara = postChar->ownerParagraph();
            const int lastParaIdx = findPara(lastPara);
            auto newPara = std::make_unique<DmMTextParagraph>(this);
            newPara->setAlignent(lastPara->getAlignment());
            newPara->appendLineFeed(std::move(newLineChar));
            newParaRaw = newPara.get();
            insertPara(lastParaIdx, std::move(newPara));
            newParaAfter = false;
        }
        // 在段落中间处换行
        else
        {
            lastPara = preChar->ownerParagraph();
            const int lastParaIdx = findPara(lastPara);

            auto newPara = std::make_unique<DmMTextParagraph>(this);
            newPara->setAlignent(lastPara->getAlignment());
            DmMTextLine* newLine = newPara->lineAt(0);
            std::vector<std::unique_ptr<DmChar>> removedChs;
            lastPara->removeRange(nullptr, const_cast<DmChar*>(postChar), removedChs);
            for (auto& c : removedChs)
            {
                newLine->addChar(std::move(c));
            }
            newPara->appendLineFeed(std::move(newLineChar));
            newParaRaw = newPara.get();
            insertPara(lastParaIdx, std::move(newPara));
            newParaAfter = false;
        }
    }
    return newParaAfter ? newParaRaw : lastPara;
}

void DmMText::backspace(const DmChar* preChar, const DmChar* postChar,
    DmChar*& newPreChar, DmChar*& newPostChar)
{
    newPreChar = nullptr;
    newPostChar = nullptr;
    // 最后一个空行
    if (nullptr == preChar && nullptr == postChar)
    {
        if (size() == 1)  // 整个文字就只有空行
        {
            return;
        }
        DmMTextParagraph* lastPara = last();
        DmMTextParagraph* preLastPara = getPreParagraph(lastPara);
        DmMTextLine* preLastLine = preLastPara->last();
        newPostChar = nullptr;
        if (preLastLine->size() == 1)  // 前一个段落只有换行
        {
            newPostChar = preLastLine->last();
            newPreChar = nullptr;
            return;
        }
        newPreChar = preLastLine->charAt(preLastLine->size() - 2);
        removePara(last());
        preLastLine->removeChar(preLastLine->last());  // 移除前一段换行
        return;
    }
    // 一行行首
    if (nullptr == preChar)
    {
        DmMTextParagraph* curPara = postChar->ownerParagraph();
        DmMTextLine* curLine = postChar->ownerLine();
        const bool isFirstLine = curPara->findLine(curLine) == 0;
        const bool isFirstPara = findPara(curPara) == 0;
        if (isFirstLine)
        {
            if (isFirstPara)
            {
                newPreChar = const_cast<DmChar*>(preChar);
                newPostChar = const_cast<DmChar*>(postChar);
                return;
            }
            DmMTextParagraph* prePara = getPreParagraph(curPara);
            DmMTextLine* preLastLine = prePara->last();
            preLastLine->removeChar(preLastLine->last());  // 移除前一段换行
            newPreChar = (preLastLine->size() == 0) ? nullptr : preLastLine->last();
            std::vector<std::unique_ptr<DmChar>> temp;
            curPara->removeRange(nullptr, nullptr, temp);
            for (auto& c : temp)
            {
                preLastLine->addChar(std::move(c));
            }
            removePara(curPara);
            newPostChar = const_cast<DmChar*>(postChar);
        }
        else
        {
            DmMTextLine* preLine = curPara->getPreLine(curLine);
            preLine->removeChar(preLine->last());
            newPreChar = preLine->last();
            newPostChar = nullptr;
        }
        return;
    }

    // 一般位置
    DmMTextParagraph* curPara = preChar->ownerParagraph();
    DmMTextLine* curLine = preChar->ownerLine();
    const int curLineIdx = curPara->findLine(curLine);
    const int preCharIdx = curLine->findChar(preChar);
    if (preCharIdx == 0)
    {
        newPreChar = (curLineIdx == 0) ? nullptr : curPara->lineAt(curLineIdx - 1)->last();
    }
    else
    {
        newPreChar = curLine->charAt(preCharIdx - 1);
    }
    curLine->removeChar(const_cast<DmChar*>(preChar));
    if (curLine->isEmpty() && curPara->size() != 1)
    {
        curPara->removeLine(curLine);
    }
    newPostChar = const_cast<DmChar*>(postChar);
}

void DmMText::del(const DmChar* preChar, const DmChar* postChar,
    DmChar*& newPreChar, DmChar*& newPostChar)
{
    newPreChar = nullptr;
    newPostChar = nullptr;
    if (nullptr == preChar && nullptr == postChar)
    {
        return;
    }
    if (nullptr == postChar)
    {
        DmMTextParagraph* curPara = preChar->ownerParagraph();
        DmMTextLine* curLine = preChar->ownerLine();
        const bool isLastLine = curPara->findLine(curLine) == curPara->size() - 1;
        const bool isLastPara = findPara(curPara) == size() - 1;
        if (isLastLine)
        {
            if (isLastPara)
            {
                newPreChar = const_cast<DmChar*>(preChar);
                newPostChar = const_cast<DmChar*>(postChar);
                return;
            }
            curLine->removeChar(curLine->last());
            DmMTextParagraph* postPara = getPostParagraph(curPara);
            std::vector<std::unique_ptr<DmChar>> temp;
            postPara->removeRange(nullptr, nullptr, temp);
            DmChar* firstMoved = temp.empty() ? nullptr : temp.front().get();
            for (auto& c : temp)
            {
                curLine->addChar(std::move(c));
            }
            removePara(postPara);
            newPreChar = const_cast<DmChar*>(preChar);
            newPostChar = firstMoved;
        }
        else
        {
            DmMTextLine* postLine = curPara->getPostLine(curLine);
            postLine->removeChar(postLine->first());
            newPreChar = const_cast<DmChar*>(preChar);
            newPostChar = nullptr;
        }
        return;
    }

    if (postChar->isNewLine())
    {
        DmMTextParagraph* curPara = postChar->ownerParagraph();
        DmMTextLine* curLine = postChar->ownerLine();
        curLine->removeChar(curLine->last());
        DmMTextParagraph* postPara = getPostParagraph(curPara);
        std::vector<std::unique_ptr<DmChar>> temp;
        postPara->removeRange(nullptr, nullptr, temp);
        DmChar* firstMoved = temp.empty() ? nullptr : temp.front().get();
        for (auto& c : temp)
        {
            curLine->addChar(std::move(c));
        }
        removePara(postPara);
        newPreChar = const_cast<DmChar*>(preChar);
        newPostChar = firstMoved;
    }
    else
    {
        DmMTextLine* curLine = postChar->ownerLine();
        const int postCharIdx = curLine->findChar(postChar);
        curLine->removeChar(const_cast<DmChar*>(postChar));
        newPreChar = const_cast<DmChar*>(preChar);
        newPostChar = curLine->charAt(postCharIdx);
    }
}

void DmMText::getPreviousChar(const DmChar* preChar, const DmChar* postChar,
    DmChar*& newPreChar, DmChar*& newPostChar)
{
    newPreChar = nullptr;
    newPostChar = nullptr;

    // 最后一个空行
    if (nullptr == preChar && nullptr == postChar)
    {
        if (size() == 1) // 整个文字就只有空行
        {
            return;
        }
        DmMTextParagraph* lastPara = static_cast<DmMTextParagraph*>(last());
        DmMTextParagraph* preLastPara = getPreParagraph(lastPara);
        DmMTextLine* preLastLine = static_cast<DmMTextLine*>(preLastPara->last());
        if (preLastLine->size() == 1) // 前一个段落只有换行（换行符不会独立成一行）
        {
            newPostChar = preLastLine->last();
            newPreChar = nullptr;
            return;
        }
        newPreChar = preLastLine->charAt(preLastLine->size() - 2);
        newPostChar = preLastLine->last();
        return;
    }
    // 一行行首
    if (nullptr == preChar)
    {
        DmMTextParagraph* curPara = postChar->ownerParagraph();
        DmMTextLine* curLine = postChar->ownerLine();
        bool isFirstLine = curPara->findLine(curLine) == 0;
        bool isFirstPara = findPara(curPara) == 0;
        // 段落的首行
        if (isFirstLine)
        {
            // 第一个段落
            if (isFirstPara)
            {
                newPreChar = const_cast<DmChar*>(preChar);
                newPostChar = const_cast<DmChar*>(postChar);
                return;
            }
            else
            {
                DmMTextParagraph* prePara = getPreParagraph(curPara);
                DmMTextLine* preParaLastLine = static_cast<DmMTextLine*>(prePara->last());
                newPreChar = preParaLastLine->charAt(preParaLastLine->size() - 2);
                newPostChar = preParaLastLine->last(); // 换行符
            }
        }
        else
        {
            DmMTextLine* preLine = curPara->getPreLine(curLine);
            newPreChar = preLine->last();
            newPostChar = nullptr;
        }
        return;
    }

    // 一般位置（preChar不为空（也不可能是换行））
    DmMTextParagraph* curPara = preChar->ownerParagraph();
    DmMTextLine* curLine = preChar->ownerLine();
    int charIdx = curLine->findChar(preChar);
    newPreChar = curLine->charAt(charIdx - 1);
    newPostChar = const_cast<DmChar*>(preChar);
}

void DmMText::getPostChar(const DmChar* preChar, const DmChar* postChar,
    DmChar*& newPreChar, DmChar*& newPostChar)
{
    newPreChar = nullptr;
    newPostChar = nullptr;
    // 最后的空行
    if (nullptr == preChar && nullptr == postChar)
    {
        return;
    }
    // 一行的末尾
    if (nullptr == postChar)
    {
        DmMTextParagraph* curPara = preChar->ownerParagraph();
        DmMTextLine* curLine = preChar->ownerLine();
        bool isLastLine = curPara->findLine(curLine) == curPara->size() - 1;
        bool isLastPara = findPara(curPara) == size() - 1;
        // 一个段落的最后一行
        if (isLastLine)
        {
            // 最后一个段落
            if (isLastPara)
            {
                newPreChar = const_cast<DmChar*>(preChar);
                newPostChar = const_cast<DmChar*>(postChar);
                return;
            }
            else
            {
                DmMTextParagraph* postPara = getPostParagraph(curPara);
                DmMTextLine* postParaFirstLine = postPara->lineAt(0);
                newPreChar = nullptr;
                newPostChar = postParaFirstLine->charAt(0);
            }
        }
        else
        {
            DmMTextLine* postLine = curPara->getPostLine(curLine);
            newPreChar = nullptr;
            newPostChar = postLine->charAt(0);
        }
        return;
    }

    // 非最后段落的末尾
    if (postChar->isNewLine())
    {
        DmMTextParagraph* curPara = postChar->ownerParagraph();
        DmMTextParagraph* postPara = getPostParagraph(curPara);
        DmMTextLine* postFirstLine = static_cast<DmMTextLine*>(postPara->first());
        newPreChar = nullptr;
        newPostChar = postFirstLine->isEmpty() ? nullptr : static_cast<DmChar*>(postFirstLine->first());
        return;
    }

    // 一般情况（postChar不会是换行或空）
    DmMTextParagraph* curPara = postChar->ownerParagraph();
    DmMTextLine* curLine = postChar->ownerLine();
    int postCharIdx = curLine->findChar(postChar);
    newPreChar = const_cast<DmChar*>(postChar);
    newPostChar = curLine->charAt(postCharIdx + 1);
}

void DmMText::getUpChar(const DmChar* preChar, const DmChar* postChar,
    DmChar*& newPreChar, DmChar*& newPostChar)
{
    newPreChar = nullptr;
    newPostChar = nullptr;

    // 最后一个空行
    if (nullptr == preChar && nullptr == postChar)
    {
        if (size() == 1) // 仅有1个段落
        {
            newPreChar = nullptr;
            newPostChar = nullptr;
            return;
        }
        // 有1个以上段落
        DmMTextParagraph* prePara = paraAt(size() - 2);
        DmMTextLine* preLastLine = static_cast<DmMTextLine*>(prePara->last());
        newPreChar = nullptr;
        newPostChar = static_cast<DmChar*>(preLastLine->first());
        return;
    }

    // 其他情况，用当前光标位置去定位上一行文字
    double x = 0.0;
    DmMTextParagraph* curPara = nullptr;
    DmMTextLine* curLine = nullptr;
    if (nullptr == postChar)
    {
        curPara = preChar->ownerParagraph();
        curLine = preChar->ownerLine();
        x = preChar->getPosition().x + preChar->getWidth() + preChar->getNominalHeight() * CHARGAPFACTOR;
    }
    else
    {
        curPara = postChar->ownerParagraph();
        curLine = postChar->ownerLine();
        x = postChar->getPosition().x - postChar->getNominalHeight() * CHARGAPFACTOR;
    }
    DmMTextLine* preLine = curPara->getPreLine(curLine);
    if (nullptr == preLine)
    {
        DmMTextParagraph* prePara = getPreParagraph(curPara);
        if (nullptr != prePara)
        {
            preLine = static_cast<DmMTextLine*>(prePara->last());
        }
    }
    if (nullptr == preLine)
    {
        newPreChar = const_cast<DmChar*>(preChar);
        newPostChar = const_cast<DmChar*>(postChar);
        return;
    }
    DmVector leftTop = preLine->getLeftTop();
    double height = preLine->getHeightWithSpace();
    DmVector pos(x, leftTop.y - height / 2.0);
    preLine->locateChar(pos, false, newPreChar, newPostChar);
}

void DmMText::getDownChar(const DmChar* preChar, const DmChar* postChar,
    DmChar*& newPreChar, DmChar*& newPostChar)
{
    newPreChar = nullptr;
    newPostChar = nullptr;

    // 最后一个空行
    if (nullptr == preChar && nullptr == postChar)
    {
        newPreChar = const_cast<DmChar*>(preChar);
        newPostChar = const_cast<DmChar*>(postChar);
        return;
    }

    // 其他情况
    double x = 0.0;
    DmMTextParagraph* curPara = nullptr;
    DmMTextLine* curLine = nullptr;
    if (nullptr == postChar)
    {
        curPara = preChar->ownerParagraph();
        curLine = preChar->ownerLine();
        x = preChar->getPosition().x + preChar->getWidth() + preChar->getNominalHeight() * CHARGAPFACTOR;
    }
    else
    {
        curPara = postChar->ownerParagraph();
        curLine = postChar->ownerLine();
        x = postChar->getPosition().x - postChar->getNominalHeight() * CHARGAPFACTOR;
    }
    // 没有后一行，不处理
    DmMTextLine* postLine = curPara->getPostLine(curLine);
    if (nullptr == postLine)
    {
        DmMTextParagraph* postPara = getPostParagraph(curPara);
        if (nullptr != postPara)
        {
            postLine = static_cast<DmMTextLine*>(postPara->first());
        }
    }
    if (nullptr == postLine)
    {
        newPreChar = const_cast<DmChar*>(preChar);
        newPostChar = const_cast<DmChar*>(postChar);
        return;
    }
    // 用当前光标位置去定位下一行文字
    DmVector leftTop = postLine->getLeftTop();
    double height = postLine->getHeightWithSpace();
    DmVector pos(x, leftTop.y - height / 2.0);
    postLine->locateChar(pos, false, newPreChar, newPostChar);
}

std::unique_ptr<DmEntityGroup> DmMText::getSelectedCover(const DmChar* preCharBegin,
    const DmChar* postCharBegin, const DmChar* preCharEnd, const DmChar* postCharEnd)
{
    // 同一个位置
    if (preCharBegin == preCharEnd && postCharBegin == postCharEnd)
    {
        return nullptr;
    }

    // 查找起始终止文字
    DmChar* startChar = nullptr;
    DmChar* endChar = nullptr;
    getStartEndCharByPos(startChar, endChar, preCharBegin, postCharBegin, preCharEnd, postCharEnd);
    if (startChar == nullptr || endChar == nullptr) // 啥也没选中
    {
        return nullptr;
    }

    // 从起始字符生成选择高亮
    auto cover = std::make_unique<DmEntityGroup>(true);
    DmMTextLine* startLine = startChar->ownerLine();
    DmMTextParagraph* startPara = startLine ? startLine->ownerParagraph() : nullptr;
    DmMTextLine* endLine = endChar->ownerLine();
    DmMTextParagraph* endPara = endLine ? endLine->ownerParagraph() : nullptr;
    if (!startLine || !startPara || !endLine || !endPara)
    {
        return nullptr;
    }
    int startLineIdx = startPara->findLine(startLine);
    int startParaIdx = findPara(startPara);
    int endLineIdx = endPara->findLine(endLine);
    int endParaIdx = findPara(endPara);
    if (startParaIdx < 0 || endParaIdx < 0
        || startParaIdx > endParaIdx
        || (startParaIdx == endParaIdx && startLineIdx > endLineIdx))
    {
        return nullptr;
    }

    // 仅选择一行的部分文字
    DmSolid* solid = nullptr;
    if (startPara == endPara && startLine == endLine)
    {
        solid = getSelectedCoverOfLine(startChar, endChar);
        if (solid)
        {
            cover->addEntity(solid);
        }
    }
    else
    {
        DmMTextLine* curLine = startLine;
        DmMTextParagraph* curPara = startPara;
        int curLineIdx = startLineIdx;
        int curParaIdx = startParaIdx;
        bool isStart = false;
        while (curLine && curLine != endLine)
        {
            solid = nullptr;
            // 第一行遮罩从起始字符到最后
            if (!isStart)
            {
                int startIdx = curLine->findChar(startChar);
                if (startIdx >= 0 && startIdx <= (int)curLine->size() - 1)
                {
                    // 添加遮罩
                    solid = getSelectedCoverOfLine(startChar, static_cast<DmChar*>(curLine->last()));
                }
                isStart = true;
            }
            // 中间行遮罩为整行
            else
            {
                solid = getSelectedCoverOfLine(static_cast<DmChar*>(curLine->first()),
                    static_cast<DmChar*>(curLine->last()));
            }
            if (solid)
            {
                cover->addEntity(solid);
            }

            // 迭代下一行
            curLine = curPara->getPostLine(curLineIdx);
            if (nullptr == curLine)
            {
                curPara = getPostParagraph(curParaIdx);
                if (!curPara)
                {
                    curLine = nullptr;
                    break;
                }
                curParaIdx++;
                curLine = static_cast<DmMTextLine*>(curPara->first());
                curLineIdx = 0;
            }
            else
            {
                curLineIdx++;
            }
        }
        // 最后一行遮罩为行首到终止字符
        if (curLine == endLine && curLine && !curLine->isEmpty())
        {
            solid = getSelectedCoverOfLine(static_cast<DmChar*>(curLine->first()), endChar);
            if (solid)
            {
                cover->addEntity(solid);
            }
        }
    }
    if (cover->isEmpty())
    {
        return nullptr;
    }
    return cover;
}

DmSolid* DmMText::getSelectedCoverOfLine(DmChar* startChar, DmChar* endChar)
{
    if (nullptr == startChar || nullptr == endChar)
    {
        return nullptr;
    }
    DmMTextLine* line = startChar->ownerLine();
    DmVector lineTopLeft = line->getLeftTop();
    double heightWidthSpace = line->getHeightWithSpace();
    double x1 = startChar->getPosition().x - startChar->getNominalHeight() * CHARGAPFACTOR;
    double x2 = endChar->getPosition().x + endChar->getWidth() + endChar->getNominalHeight() * CHARGAPFACTOR;
    double topY = lineTopLeft.y;
    DmVector p1(x1, topY);
    DmVector p2(x2, topY);
    DmVector p3(x2, topY - heightWidthSpace);
    DmVector p4(x1, topY - heightWidthSpace);
    std::vector<DmVector> pts{ p1, p2, p3, p4 };
    DmSolid* solid = new DmSolid(nullptr, SolidData(pts));
    // 无效画笔：颜色、线宽、线型都取多行文字（即随块）
    DmPen pen = DmPen::invalid();
    solid->setPen(pen);
    return solid;
}

void DmMText::getOrderedPos(const DmChar* preCharBegin, const DmChar* postCharBegin,
    const DmChar* preCharEnd, const DmChar* postCharEnd,
    const DmChar*& preCharBeginNew, const DmChar*& postCharBeginNew,
    const DmChar*& preCharEndNew, const DmChar*& postCharEndNew)
{
    // 确定文字前后顺序（按全局光标缝隙索引比较，避免跨行/段首反选误判）
    preCharBeginNew = nullptr;
    postCharBeginNew = nullptr;
    preCharEndNew = nullptr;
    postCharEndNew = nullptr;

    int totalChars = 0;
    for (const auto& para : m_paragraphs)
    {
        if (para)
        {
            totalChars += para->getCharsCount(true);
        }
    }
    const bool hasTrailingEmptyPara = !m_paragraphs.empty() && last() && last()->getCharsCount(true) == 0;

    auto gapIndexOf = [this, totalChars, hasTrailingEmptyPara](const DmChar* pre, const DmChar* post) -> int
    {
        if (pre == nullptr && post == nullptr)
        {
            return (size() >= 2 && hasTrailingEmptyPara) ? totalChars : -1;
        }
        if (pre != nullptr)
        {
            const int raw = indexOf(pre);
            return raw < 0 ? -1 : raw + 1;
        }
        const int raw = indexOf(post);
        return raw < 0 ? -1 : raw;
    };

    const int beginGap = gapIndexOf(preCharBegin, postCharBegin);
    const int endGap = gapIndexOf(preCharEnd, postCharEnd);
    if (beginGap < 0 || endGap < 0 || beginGap == endGap)
    {
        return;
    }

    if (beginGap > endGap)
    {
        preCharBeginNew = preCharEnd;
        postCharBeginNew = postCharEnd;
        preCharEndNew = preCharBegin;
        postCharEndNew = postCharBegin;
    }
    else
    {
        preCharBeginNew = preCharBegin;
        postCharBeginNew = postCharBegin;
        preCharEndNew = preCharEnd;
        postCharEndNew = postCharEnd;
    }
}

void DmMText::getStartEndCharByOrderedPos(DmChar*& startChar, DmChar*& endChar,
    const DmChar* preCharBeginNew, const DmChar* postCharBeginNew,
    const DmChar* preCharEndNew, const DmChar* postCharEndNew)
{
    startChar = nullptr;
    endChar = nullptr;

    // 查找起始文字
    // 啥也没选中
    if (nullptr == preCharBeginNew && nullptr == postCharBeginNew)
    {
        return;
    }
    // 一行的末尾
    else if (nullptr == postCharBeginNew)
    {
        DmMTextLine* curLine = preCharBeginNew->ownerLine();
        DmMTextParagraph* curPara = curLine ? curLine->ownerParagraph() : nullptr;
        if (!curLine || !curPara)
        {
            return;
        }
        auto postLine = curPara->getPostLine(curLine);
        if (nullptr == postLine)
        {
            auto postPara = getPostParagraph(curPara);
            if (nullptr == postPara)
            {
                return;
            }
            auto postParaFirstLine = static_cast<DmMTextLine*>(postPara->first());
            if (!postParaFirstLine || postParaFirstLine->isEmpty())
            {
                return;
            }
            startChar = static_cast<DmChar*>(postParaFirstLine->first());
        }
        else
        {
            if (postLine->isEmpty())
            {
                return;
            }
            startChar = static_cast<DmChar*>(postLine->first());
        }
    }
    else
    {
        startChar = const_cast<DmChar*>(postCharBeginNew);
    }

    // 查找终止文字
    // 最后的空行
    if (nullptr == preCharEndNew && nullptr == postCharEndNew)
    {
        if (size() < 2 || !last() || last()->getCharsCount(true) != 0)
        {
            startChar = nullptr;
            endChar = nullptr;
            return;
        }
        DmMTextParagraph* lastPrePara = paraAt(size() - 2);
        DmMTextLine* lastPreParaLastLine = lastPrePara ? static_cast<DmMTextLine*>(lastPrePara->last()) : nullptr;
        if (!lastPreParaLastLine || lastPreParaLastLine->isEmpty())
        {
            startChar = nullptr;
            endChar = nullptr;
            return;
        }
        endChar = static_cast<DmChar*>(lastPreParaLastLine->last());
    }
    // 行的起始
    else if (nullptr == preCharEndNew)
    {
        DmMTextLine* curLine = postCharEndNew->ownerLine();
        DmMTextParagraph* curPara = curLine ? curLine->ownerParagraph() : nullptr;
        if (!curLine || !curPara)
        {
            startChar = nullptr;
            endChar = nullptr;
            return;
        }
        DmMTextLine* preLine = curPara->getPreLine(curLine);
        if (nullptr == preLine)
        {
            auto prePara = getPreParagraph(curPara);
            if (nullptr == prePara)
            {
                startChar = nullptr;
                endChar = nullptr;
                return;
            }
            auto preParaLastLine = static_cast<DmMTextLine*>(prePara->last());
            if (!preParaLastLine || preParaLastLine->isEmpty())
            {
                startChar = nullptr;
                endChar = nullptr;
                return;
            }
            endChar = static_cast<DmChar*>(preParaLastLine->last());
        }
        else
        {
            if (preLine->isEmpty())
            {
                startChar = nullptr;
                endChar = nullptr;
                return;
            }
            endChar = static_cast<DmChar*>(preLine->last());
        }
    }
    else
    {
        endChar = const_cast<DmChar*>(preCharEndNew);
    }

    if (!startChar || !endChar)
    {
        startChar = nullptr;
        endChar = nullptr;
        return;
    }
    const int sIdx = indexOf(startChar);
    const int eIdx = indexOf(endChar);
    if (sIdx < 0 || eIdx < 0 || sIdx > eIdx)
    {
        startChar = nullptr;
        endChar = nullptr;
    }
}

void DmMText::getStartEndCharByPos(DmChar*& startChar, DmChar*& endChar,
    const DmChar* preCharBegin, const DmChar* postCharBegin,
    const DmChar* preCharEnd, const DmChar* postCharEnd)
{
    // 确定位置前后顺序
    const DmChar* preCharBeginNew = nullptr;
    const DmChar* postCharBeginNew = nullptr;
    const DmChar* preCharEndNew = nullptr;
    const DmChar* postCharEndNew = nullptr;
    getOrderedPos(preCharBegin, postCharBegin, preCharEnd, postCharEnd,
        preCharBeginNew, postCharBeginNew, preCharEndNew, postCharEndNew);

    // 查找起始终止文字
    startChar = nullptr;
    endChar = nullptr;
    getStartEndCharByOrderedPos(startChar, endChar,
        preCharBeginNew, postCharBeginNew, preCharEndNew, postCharEndNew);
}

void DmMText::delSelectedChars(const DmChar* preCharBegin, const DmChar* postCharBegin,
    const DmChar* preCharEnd, const DmChar* postCharEnd)
{
    // 同一个位置
    if (preCharBegin == preCharEnd && postCharBegin == postCharEnd)
    {
        return;
    }

    // 查找起始终止文字
    DmChar* startChar = nullptr;
    DmChar* endChar = nullptr;
    getStartEndCharByPos(startChar, endChar, preCharBegin, postCharBegin, preCharEnd, postCharEnd);
    if (startChar == nullptr || endChar == nullptr) // 啥也没选中
    {
        return;
    }

    // 移除文字
    bool paraRemoved = false;
    bool lineRemoved = false;
    bool charRemoved = false;
    // 仅选择了一个文字
    if (startChar == endChar)
    {
        delChar(startChar, paraRemoved, lineRemoved);
    }
    // 选择了多个文字
    else
    {
        bool end = false;
        bool start = false;
        int paraIdx = 0;
        while (paraIdx < static_cast<int>(m_paragraphs.size()))
        {
            DmMTextParagraph* para = m_paragraphs[static_cast<std::size_t>(paraIdx)].get();
            paraRemoved = false;
            int lineIdx = 0;
            while (lineIdx < para->size())
            {
                DmMTextLine* line = para->lineAt(lineIdx);
                lineRemoved = false;
                int cIdx = 0;
                while (cIdx < line->size())
                {
                    DmChar* c = line->charAt(cIdx);
                    charRemoved = false;
                    if (!start)
                    {
                        if (c == startChar)
                        {
                            start = true;
                        }
                    }
                    if (start)
                    {
                        if (!end && c == endChar)
                        {
                            end = true;
                        }
                    }
                    if (start)
                    {
                        delChar(c, paraRemoved, lineRemoved);
                        charRemoved = true;
                    }
                    if (lineRemoved || end)
                    {
                        break;
                    }
                    if (!charRemoved)
                    {
                        cIdx++;
                    }
                }
                if (paraRemoved || end)
                {
                    break;
                }
                if (!lineRemoved)
                {
                    lineIdx++;
                }
            }
            if (end)
            {
                break;
            }
            if (!paraRemoved)
            {
                paraIdx++;
            }
        }
    }
}

void DmMText::delChar(DmChar* theChar, bool& paraRemoved, bool& lineRemoved)
{
    DmMTextLine* line = theChar->ownerLine();
    DmMTextParagraph* para = line->ownerParagraph();
    // 移除换行符，将下一个段落的文字塞入当前段落
    if (theChar->isNewLine())
    {
        const int charCount = line->size();
        const int lineCount = para->size();
        if (lineCount == 1 && charCount == 1)
        {
            removePara(para);
            paraRemoved = true;
            lineRemoved = true;
        }
        else
        {
            line->removeChar(theChar);
            DmMTextParagraph* postPara = getPostParagraph(para);
            if (postPara)
            {
                std::vector<std::unique_ptr<DmChar>> moved;
                postPara->takeAllChars(moved);
                for (auto& ch : moved)
                {
                    line->addChar(std::move(ch));
                }
                removePara(postPara);
            }
            paraRemoved = false;
            lineRemoved = false;
        }
    }
    // 移除一般字符
    else
    {
        line->removeChar(theChar);
        paraRemoved = false;
        lineRemoved = false;
        if (line->size() == 0)
        {
            if (size() > 1 || para->size() > 1)
            {
                para->removeLine(line);
                lineRemoved = true;
            }

            if (size() > 1 && para->size() == 0)
            {
                removePara(para);
                paraRemoved = true;
                lineRemoved = true;
            }
        }
    }
}

DmMTextParagraph* DmMText::getPreParagraph(DmMTextParagraph* para)
{
    return getPrePostParagraph(para, true);
}

DmMTextParagraph* DmMText::getPreParagraph(int paraIdx)
{
    return getPrePostParagraph(paraIdx, true);
}

DmMTextParagraph* DmMText::getPostParagraph(DmMTextParagraph* para)
{
    return getPrePostParagraph(para, false);
}

DmMTextParagraph* DmMText::getPostParagraph(int paraIdx)
{
    return getPrePostParagraph(paraIdx, false);
}

DmChar* DmMText::getPostChar(const DmChar* c, bool containNewLine, bool crossPara)
{
    // 先查找当前行的后一个字符是否存在
    DmMTextLine* line = c->ownerLine();
    DmMTextParagraph* para = line->ownerParagraph();
    DmMText* mtext = para->ownerMText();
    int cIdx = line->findChar(c);
    if (cIdx + 1 < line->size())
    {
        DmChar* nextC = line->charAt(cIdx + 1);
        if (!nextC->isNewLine())
        {
            return nextC;
        }
        if (containNewLine)
        {
            return nextC;
        }
    }

    // 当前行不满足
    DmChar* nextC = nullptr;
    bool found = false;
    while (!found)
    {
        line = para->getPostLine(line);
        if (nullptr == line)
        {
            if (crossPara)
            {
                para = mtext->getPostParagraph(para);
                if (nullptr == para)
                {
                    break;
                }
                else
                {
                    line = static_cast<DmMTextLine*>(para->first());
                }
            }
            else
            {
                break;
            }
        }

        // 验证当前行
        if (!line->isEmpty())
        {
            nextC = static_cast<DmChar*>(line->first());
            if (!nextC->isNewLine())
            {
                found = true;
                break;
            }
            if (containNewLine)
            {
                found = true;
                break;
            }
        }
    }

    // 返回结果
    if (found)
    {
        return nextC;
    }
    else
    {
        return nullptr;
    }
}

const MTextData* DmMText::getDataConstPtr() const
{
    return m_data.get();
}

double DmMText::calculateHeight() const
{
    const DmMTextParagraph* lastPara = last();
    double totalHeight = 0.0;
    for (const auto& para : m_paragraphs)
    {
        if (!para)
        {
            continue;
        }
        if (para.get() == lastPara)
        {
            totalHeight += para->getHeightWithoutLastDescenderSpace();
        }
        else
        {
            totalHeight += para->getHeight();
        }
    }
    return totalHeight;
}

std::unique_ptr<DmChar> DmMText::createChar(const QString& charStr, const DmTextStyle* style,
    const DmColor& color, const double& height, const double& widthFactor,
    const double& slashAngle, const QString& fontName, const bool& bold,
    const bool& italic, const bool& hasUnderline, const bool& hasStrikethrough,
    const bool& hasOverline)
{
    bool isBold = bold;
    bool isItalic = italic;
    DmFont* font = DMFONTLIST->requestFontCloset(fontName, isBold, isItalic);
    if (!font)
    {
        return nullptr;
    }
    return createCharWithFont(charStr, style, font, fontName, color, height, widthFactor,
        slashAngle, bold, italic, hasUnderline, hasStrikethrough, hasOverline);
}

std::unique_ptr<DmChar> DmMText::createCharWithFont(const QString& charStr, const DmTextStyle* style,
    DmFont* primaryFont, const QString& fontName,
    const DmColor& color, const double& height, const double& widthFactor,
    const double& slashAngle, const bool& bold,
    const bool& italic, const bool& hasUnderline, const bool& hasStrikethrough,
    const bool& hasOverline)
{
    if (!primaryFont)
    {
        return nullptr;
    }
    DmDocument* doc = style ? (style->getDocument() ? style->getDocument() : style->getId().document()) : nullptr;
    DmTypedId<DmLineType> lineTypeId = (doc && doc->getLineTypeTable())
        ? doc->getLineTypeTable()->continuousId()
        : DmTypedId<DmLineType>{};
    DmFont* font = primaryFont;
    const bool isShx = font->isShxFont();
    DmCharTemplate* templ = font->findLetter(charStr);
    // 字体不匹配文字，用其他字体替代
    if (!templ)
    {
        // 如果UI选择的是文字样式的shx字体，文字样式有大字体，用大字体再找一遍
        DmFont* asciiFont = style->getDataConstPtr()->pAsciiFont;
        DmFont* bigFont = style->getDataConstPtr()->pBigFont;
        if (isShx && bigFont != nullptr && asciiFont != nullptr && asciiFont->getFileName() == fontName)
        {
            font = bigFont;
            templ = font->findLetter(charStr);
        }

        // 找不到再用预定义的字体
        if (!templ)
        {
            QString predefineFontName = DmFont::getPredefineFontNameOfLetter(charStr);
            if (predefineFontName.isEmpty())
            {
                return nullptr;
            }
            font = DMFONTLIST->requestFont(predefineFontName, false);
            if (!font)
            {
                return nullptr;
            }
            templ = font->findLetter(charStr);
        }
    }
    if (!templ)
    {
        return nullptr;
    }
    std::unique_ptr<DmChar> c = templ->generateChar(widthFactor, slashAngle);
    c->setBold(bold);
    c->setItalic(italic);
    c->setColor(color);
    c->setLineWeight(DM::Width00);
    c->setLineTypeId(lineTypeId);
    if (hasUnderline)
    {
        c->addUnderline();
    }
    if (hasStrikethrough)
    {
        c->addStrikethrough();
    }
    if (hasOverline)
    {
        c->addOverline();
    }
    c->scale(DmVector(0.0, 0.0), DmVector(height, height));  // 高度
    return c;
}

void DmMText::replaceChar(DmChar* originChar, std::unique_ptr<DmChar> replaceChar)
{
    if (!originChar || !replaceChar)
    {
        return;
    }
    DmMTextLine* line = originChar->ownerLine();
    if (!line)
    {
        return;
    }
    const int originIdx = line->findChar(originChar);
    line->removeChar(originChar);
    line->insertChar(originIdx, std::move(replaceChar));
}

void DmMText::initInfoFromStyle(const DmTextStyle* style, DmColor& color, double& height,
    double& widthFactor, double& slashAngle, QString& fontName, bool& isBold, bool& isItalic,
    bool& hasUnderline, bool& hasStrikethrough, bool& hasOverline)
{
    auto styleData = style->getDataConstPtr();
    color = DmColor::byLayer(); // 默认随层，在autocad中，起始字符随层没有"\\C256"命令
    height = styleData->defaultHeight;
    widthFactor = styleData->widhFactor;
    slashAngle = styleData->slashAngle;
    isBold = false;
    isItalic = false;
    hasUnderline = false;
    hasStrikethrough = false;
    hasOverline = false;
    if (styleData->isSystemFont)
    {
        fontName = styleData->sysFontFamily;
        isBold = styleData->isSysFontBold;
        isItalic = styleData->isSysFontItalic;
    }
    else
    {
        if (styleData->pAsciiFont)
        {
            fontName = styleData->pAsciiFont->getFileName();
        }
    }
}

void DmMText::initInfoFromChar(const DmChar* c, DmColor& color, double& height,
    double& widthFactor, double& slashAngle, QString& fontName, bool& isBold, bool& isItalic,
    bool& hasUnderline, bool& hasStrikethrough, bool& hasOverline)
{
    color = c->color();
    height = c->getNominalHeight();
    widthFactor = c->getWidthFactor();
    slashAngle = c->getSlashAngle();
    isBold = c->isBold();
    isItalic = c->isItalic();
    hasUnderline = c->hasUnderline();
    hasStrikethrough = c->hasStrikethrough();
    hasOverline = c->hasOverline();

    bool bold = false;
    bool italic = false;
    DmCharTemplate* charTempl = c->getCharTemplate();
    DmCharTemplateList* templList = charTempl->getOwner();
    DmFont* font = templList->getFont();
    fontName = DMFONTLIST->getFontFamilyName(font, bold, italic);
}

void DmMText::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    for (const auto& para : m_paragraphs)
    {
        if (para)
        {
            para->explode(out);
        }
    }
}

void DmMText::init(const DmVector& pos, const double width, const double height,
    const double charHeight)
{
    setPosition(pos);
    setWidth(width);
    setHeight(height);

    init(charHeight);
}

void DmMText::init(const double charHeight)
{
    // 初始为空的时候添加一个段落
    auto para = std::make_unique<DmMTextParagraph>(this);
    para->setLeftTop(getPosition());
    DmMTextLine* firstLine = para->lineAt(0);
    firstLine->setHeight(charHeight);
    addPara(std::move(para));
}

bool DmMText::isEmptyText() const
{
    for (const auto& para : m_paragraphs)
    {
        if (!para)
        {
            continue;
        }
        for (const DmMTextLine* line : *para)
        {
            if (!line)
            {
                continue;
            }
            for (const DmChar* ch : *line)
            {
                if (ch && !ch->isSpace() && !ch->isNewLine() && !ch->isTab())
                {
                    return false;
                }
            }
        }
    }
    return true;
}

bool DmMText::isJustifyAlignHLeft() const
{
    EMTextMode justify = getJustification();
    bool justifyAlignLeft = justify == EMTextMode::kTextTopLeft
        || justify == EMTextMode::kTextMiddleLeft
        || justify == EMTextMode::kTextBottomLeft;
    return justifyAlignLeft;
}

bool DmMText::isJustifyAlignHCenter() const
{
    EMTextMode justify = getJustification();
    bool justifyAlignCenter = justify == EMTextMode::kTextTopCenter
        || justify == EMTextMode::kTextMiddleCenter
        || justify == EMTextMode::kTextBottomCenter;
    return justifyAlignCenter;
}

bool DmMText::isJustifyAlignHRight() const
{
    EMTextMode justify = getJustification();
    bool justifyAlignRight = justify == EMTextMode::kTextTopRight
        || justify == EMTextMode::kTextMiddleRight
        || justify == EMTextMode::kTextBottomRight;
    return justifyAlignRight;
}

bool DmMText::isJustifyAlignVTop() const
{
    EMTextMode justify = getJustification();
    bool justifyAlignTop = justify == EMTextMode::kTextTopLeft
        || justify == EMTextMode::kTextTopCenter
        || justify == EMTextMode::kTextTopRight;
    return justifyAlignTop;
}

bool DmMText::isJustifyAlignVMid() const
{
    EMTextMode justify = getJustification();
    bool justifyAlignMid = justify == EMTextMode::kTextMiddleLeft
        || justify == EMTextMode::kTextMiddleCenter
        || justify == EMTextMode::kTextMiddleRight;
    return justifyAlignMid;
}

bool DmMText::isJustifyAlignVBottom() const
{
    EMTextMode justify = getJustification();
    bool justifyAlignBottom = justify == EMTextMode::kTextBottomLeft
        || justify == EMTextMode::kTextBottomCenter
        || justify == EMTextMode::kTextBottomRight;
    return justifyAlignBottom;
}

DmVector DmMText::getPosition() const
{
    return m_data->getPosition();
}

void DmMText::setPosition(const DmVector& pos)
{
    m_data->setPosition(pos);
}

double DmMText::getWidth() const
{
    return m_data->getDefineWidth();
}

void DmMText::setWidth(const double width)
{
    m_data->setDefineWidth(width);
}

double DmMText::calculateWidth() const
{
    double maxWidth = 0.0;
    double temp = 0.0;
    for (const auto& para : m_paragraphs)
    {
        if (!para)
        {
            continue;
        }
        temp = para->getWidth();
        if (temp > maxWidth)
        {
            maxWidth = temp;
        }
    }

    // 不能大于定义宽度
    if (maxWidth > m_data->getDefineWidth())
    {
        return m_data->getDefineWidth();
    }
    else
    {
        return maxWidth;
    }
}

double DmMText::getHeight() const
{
    return m_data->getDefineHeight();
}

void DmMText::setHeight(const double height)
{
    m_data->setDefineHeight(height);
}

double DmMText::getCharHeight() const
{
    return m_data->getCharHeight();
}

void DmMText::setCharHeight(const double height)
{
    m_data->setCharHeight(height);
}

EMTextMode DmMText::getJustification() const
{
    return m_data->getJustification();
}

void DmMText::setJustification(EMTextMode justification)
{
    m_data->setJustification(justification);
}

DmTypedId<DmTextStyle> DmMText::textStyleId() const noexcept
{
    return m_data ? m_data->textStyleId() : DmTypedId<DmTextStyle>{};
}

void DmMText::setTextStyleId(DmTypedId<DmTextStyle> styleId)
{
    m_data->setTextStyleId(styleId);
}

DmTextStyle* DmMText::textStyle() const
{
    return m_data ? m_data->getTextStyle() : nullptr;
}

DmTextStyle* DmMText::getTextStyle() const
{
    return m_data->getTextStyle();
}

void DmMText::setTextStyle(DmTextStyle* style)
{
    m_data->setTextStyle(style);
}

void DmMText::transferReferences(DmDocumentTransfer& transfer)
{
    m_data->setTextStyleId(transfer.textStyleId(m_data->textStyleId()));
}

double DmMText::getLineSpacingFactor() const
{
    return m_data->getLineSpacingFactor();
}

void DmMText::setLineSpacingFactor(const double factor)
{
    m_data->setLineSpacingFactor(factor);
}

double DmMText::getAngle() const
{
    return m_data->getAngle();
}

void DmMText::setAngle(const double angle)
{
    m_data->setAngle(angle);
}

double DmMText::getLineSpace() const
{
    return m_data->getLineSpace();
}

void DmMText::setLineSpace(const double lineSpace)
{
    m_data->setLineSpace(lineSpace);
}

void DmMText::update()
{
    bumpRevision();
    clear();
    MTextContentCmdMgr mgr(this);
    mgr.generateEntities();

    // Rotate: 角度为零时跳过三遍无意义遍历
    const double angle = m_data->getAngle();
    if (std::abs(angle) > DM_TOLERANCE)
    {
        const DmVector pos = m_data->getPosition();
        const DmVector angleVector(angle);
        for (auto& para : m_paragraphs)
        {
            if (para)
            {
                para->move(-pos);
            }
        }
        for (auto& para : m_paragraphs)
        {
            if (para)
            {
                para->rotate(DmVector(0.0, 0.0), angleVector);
            }
        }
        for (auto& para : m_paragraphs)
        {
            if (para)
            {
                para->move(pos);
            }
        }
    }

    calculateBorders();
}

void DmMText::updateContent()
{
    MTextContentCmdMgr mgr(this);
    QString content = mgr.generateContent();
    m_data->setTextString(content);
}

QString DmMText::getContent() const
{
    return m_data->getTextString();
}

QString DmMText::getContentByRange(const DmChar* startChar, const DmChar* endChar) const
{
    DmMText* mtext = const_cast<DmMText*>(this);
    MTextContentCmdMgr mgr(mtext);
    QString content = mgr.generateContentOfRange(startChar, endChar);
    return content;
}

DmChar* DmMText::insertContentAtPos(const DmChar* preChar, const DmChar* postChar,
    const QString& content)
{
    MTextContentCmdMgr mgr(this);
    return mgr.insertContentAtPos(preChar, postChar, content);
}

void DmMText::setContent(const QString& content)
{
    m_data->setTextString(content);
    update();
}

void DmMText::setStyle(DmTextStyle* pStyle)
{
    m_data->setTextStyle(pStyle);
}

DmTextStyle* DmMText::getStyle() const
{
    return m_data->getTextStyle();
}

int DmMText::size() const
{
    return static_cast<int>(m_paragraphs.size());
}

DmMTextParagraph* DmMText::first() const
{
    return m_paragraphs.empty() ? nullptr : m_paragraphs.front().get();
}

DmMTextParagraph* DmMText::last() const
{
    return m_paragraphs.empty() ? nullptr : m_paragraphs.back().get();
}

DmMTextParagraph* DmMText::paraAt(int index) const
{
    if (index >= 0 && index < static_cast<int>(m_paragraphs.size()))
    {
        return m_paragraphs[static_cast<std::size_t>(index)].get();
    }
    return nullptr;
}

void DmMText::addPara(std::unique_ptr<DmMTextParagraph> para)
{
    if (!para)
    {
        return;
    }
    para->setOwnerMText(this);
    m_paragraphs.emplace_back(std::move(para));
}

int DmMText::findPara(const DmMTextParagraph* para) const
{
    auto it = std::find_if(m_paragraphs.begin(), m_paragraphs.end(),
                           [para](const auto& ptr) { return ptr.get() == para; });
    return it == m_paragraphs.end() ? -1 : static_cast<int>(it - m_paragraphs.begin());
}

void DmMText::insertPara(int index, std::unique_ptr<DmMTextParagraph> para)
{
    if (!para)
    {
        return;
    }
    const int clamped = std::clamp(index, 0, static_cast<int>(m_paragraphs.size()));
    para->setOwnerMText(this);
    m_paragraphs.insert(m_paragraphs.begin() + clamped, std::move(para));
}

void DmMText::insertParas(int index, std::vector<std::unique_ptr<DmMTextParagraph>> paras)
{
    if (paras.empty())
    {
        return;
    }
    const int clamped = std::clamp(index, 0, static_cast<int>(m_paragraphs.size()));
    for (auto& para : paras)
    {
        if (para)
        {
            para->setOwnerMText(this);
        }
    }
    m_paragraphs.insert(m_paragraphs.begin() + clamped,
                        std::make_move_iterator(paras.begin()),
                        std::make_move_iterator(paras.end()));
}

std::unique_ptr<DmMTextParagraph> DmMText::takePara(int index)
{
    if (index < 0 || index >= static_cast<int>(m_paragraphs.size()))
    {
        return nullptr;
    }
    std::unique_ptr<DmMTextParagraph> removed = std::move(m_paragraphs[static_cast<std::size_t>(index)]);
    m_paragraphs.erase(m_paragraphs.begin() + index);
    if (removed)
    {
        removed->setOwnerMText(nullptr);
    }
    return removed;
}

void DmMText::takeParas(int index, int count, std::vector<std::unique_ptr<DmMTextParagraph>>& paras)
{
    if (count <= 0 || index < 0 || index >= static_cast<int>(m_paragraphs.size()))
    {
        return;
    }
    const int endIdx = std::min(index + count, static_cast<int>(m_paragraphs.size()));
    for (int i = index; i < endIdx; ++i)
    {
        if (m_paragraphs[static_cast<std::size_t>(i)])
        {
            m_paragraphs[static_cast<std::size_t>(i)]->setOwnerMText(nullptr);
        }
        paras.emplace_back(std::move(m_paragraphs[static_cast<std::size_t>(i)]));
    }
    m_paragraphs.erase(m_paragraphs.begin() + index, m_paragraphs.begin() + endIdx);
}

void DmMText::getParas(int index, int count, std::vector<DmMTextParagraph*>& paras) const
{
    if (count <= 0 || index < 0 || index >= static_cast<int>(m_paragraphs.size()))
    {
        return;
    }
    const int endIdx = std::min(index + count, static_cast<int>(m_paragraphs.size()));
    for (int i = index; i < endIdx; ++i)
    {
        paras.emplace_back(m_paragraphs[static_cast<std::size_t>(i)].get());
    }
}

void DmMText::removePara(DmMTextParagraph* para)
{
    auto it = std::find_if(m_paragraphs.begin(), m_paragraphs.end(),
                           [para](const auto& ptr) { return ptr.get() == para; });
    if (it != m_paragraphs.end())
    {
        m_paragraphs.erase(it);
    }
}

void DmMText::clear()
{
    m_paragraphs.clear();
}

DmMText::const_iterator DmMText::begin() const noexcept
{
    return const_iterator(m_paragraphs.cbegin());
}

DmMText::const_iterator DmMText::end() const noexcept
{
    return const_iterator(m_paragraphs.cend());
}

DmMText::iterator DmMText::begin() noexcept
{
    return iterator(m_paragraphs.begin());
}

DmMText::iterator DmMText::end() noexcept
{
    return iterator(m_paragraphs.end());
}

void DmMText::calculateBorders()
{
    m_bounds.reset();
    for (auto& para : m_paragraphs)
    {
        if (para)
        {
            para->calculateBorders();
            m_bounds.merge(para->boundingBox());
        }
    }
}

double DmMText::getDistanceToPoint(const DmVector& coord, DmEntity** entity,
    DM::ResolveLevel level) const
{
    if (!m_bounds.isEmpty()
        && coord.x < m_bounds.maxPoint().x && coord.y < m_bounds.maxPoint().y
        && coord.x > m_bounds.minPoint().x && coord.y > m_bounds.minPoint().y)
    {
        double minDist = DM_MAXDOUBLE;
        for (const auto& e : m_paragraphs)
        {
            if (e)
            {
                const double curDist = e->getDistanceToPoint(coord);
                if (curDist < minDist)
                {
                    minDist = curDist;
                }
            }
        }
        return minDist;
    }
    return DM_MAXDOUBLE;
}

DmVector DmMText::getNearestEndpoint(const DmVector& coord, double* dist) const
{
    return DmVector(false);
}

DmVector DmMText::getNearestPointOnEntity(const DmVector& /*coord*/, bool onEntity,
    double* dist, DmEntity** entity) const
{
    return DmVector(false);
}

DmVector DmMText::getNearestCenter(const DmVector& coord, double* dist) const
{
    return DmVector(false);
}

DmVector DmMText::getNearestMiddle(const DmVector& coord, double* dist,
    int middlePoints) const
{
    return DmVector(false);
}

void DmMText::saveStream(OutputStream& str) const
{
    DmEntity::saveStream(str);

    std::string content = m_data->getTextString().toStdString();
    DmTextStyle* ts = m_data->getTextStyle();
    std::string style = ts ? ts->getName().toStdString() : std::string();
    double angle = m_data->getAngle();
    DmVector pos = m_data->getPosition();
    int hMode = (int)m_data->getTextHorzMode();
    int vMode = (int)m_data->getTextVertMode();
    double lineSpacingFactor = m_data->getLineSpacingFactor();
    double lineSpace = m_data->getLineSpace();
    double charHeight = m_data->getCharHeight();
    int justification = (int)m_data->getJustification();
    double defWidth = m_data->getDefineWidth();
    double defHeight = m_data->getDefineHeight();
    int updateMode = (int)m_data->getUpdateMode();
    str << (std::string)content << (std::string)style << (double)angle << (double)pos.x
        << (double)pos.y << (int)hMode << (int)vMode << (double)lineSpacingFactor
        << (double)lineSpace << (double)charHeight << (int)justification << (double)defWidth
        << (double)defHeight << (int)updateMode;
}

void DmMText::restoreStream(InputStream& str, const std::vector<PAIR>& revs)
{
    int fileRev = getRevisionId("DmMText", revs);
    if (revId > fileRev)
    {
        DmEntity::restoreStream(str, revs);
        // 老文件格式
        restoreStreamWithRev(str, fileRev);
    }
    else
    {
        restoreStream(str);
    }
}

void DmMText::restoreStreamWithRev(InputStream& rdr, int rev)
{
    if (rev == 0)
    {
        // TODO:  - rev==0时无操作，需要确认是否应该实现
    }
    else // big change, e.g. change supper class of DmText
    {
        // step1.
        // read all legacy data one by one
        // TODO:  - 需要实现旧版本数据读取逻辑
    }
}

void DmMText::restoreStream(InputStream& rdr)
{
    DmEntity::restoreStream(rdr);

    std::string content;
    std::string style;
    double angle = 0.0;
    DmVector pos(true);
    int hMode = 0;
    int vMode = 0;
    double lineSpacingFactor = 1.0;
    double lineSpace = 0.0;
    double charHeight = 0.0;
    int justification = 0;
    double defWidth = 0.0;
    double defHeight = 0.0;
    int updateMode = 0;
    rdr >> (std::string&)content >> (std::string&)style >> (double&)angle >> (double&)pos.x
        >> (double&)pos.y >> (int&)hMode >> (int&)vMode >> (double&)lineSpacingFactor
        >> (double&)lineSpace >> (double&)charHeight >> (int&)justification >> (double&)defWidth
        >> (double&)defHeight >> (int&)updateMode;

    DmTextStyleTable* textStyleTable = getDocument()->getTextStyleTable();
    m_data.reset(new MTextData());
    m_data->setTextString(QString::fromStdString(content));
    DmTextStyle* pStyle = textStyleTable->find(QString::fromStdString(style));
    m_data->setTextStyle(pStyle);
    m_data->setAngle(angle);
    m_data->setPosition(pos);
    m_data->setTextHorzMode((EMTextHorzMode)hMode);
    m_data->setTextVertMode((EMTextVertMode)vMode);
    m_data->setLineSpacingFactor(lineSpacingFactor);
    m_data->setLineSpace(lineSpace);
    m_data->setCharHeight(charHeight);
    m_data->setJustification(EMTextMode(justification));
    m_data->setDefineWidth(defWidth);
    m_data->setDefineHeight(defHeight);
    m_data->setUpdateMode((EUpdateMode)updateMode);
    update();
}

DmMTextParagraph* DmMText::getPrePostParagraph(DmMTextParagraph* para, bool getPre)
{
    if (nullptr == para)
    {
        return nullptr;
    }
    int foundIdx = findPara(para);
    return getPrePostParagraph(foundIdx, getPre);
}

DmMTextParagraph* DmMText::getPrePostParagraph(int paraIdx, bool getPre)
{
    if (paraIdx < 0)
    {
        return nullptr;
    }
    const int targetIdx = getPre ? (paraIdx - 1) : (paraIdx + 1);
    return paraAt(targetIdx);
}

void DmMText::worldDraw(IGiWorldDraw& wd) const
{
    // 各段各行的字符连成一串：相邻且属性、字体相同的字符合成一个字形串
    std::vector<const DmChar*> all;
    for (const auto& para : m_paragraphs)
    {
        if (!para)
        {
            continue;
        }
        for (const DmMTextLine* line : *para)
        {
            if (line)
            {
                all.insert(all.end(), line->begin(), line->end());
            }
        }
    }
    DmChar::drawChars(wd, all);
}
