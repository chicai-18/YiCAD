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


/// @file DmMTextParagraph.cpp
/// @brief 轻量多行文字段落排版节点类实现

#include "DmMTextParagraph.h"

#include <algorithm>
#include <cmath>

#include "Datamodel.h"
#include "DmChar.h"
#include "DmDocument.h"
#include "DmMText.h"
#include "DmMTextLine.h"
#include "TextConsts.h"

DmMTextParagraph::DmMTextParagraph(DmMText* ownerMText)
    : m_ownerMText(ownerMText)
{
    addLine(std::make_unique<DmMTextLine>(this));
}

DmMTextParagraph::~DmMTextParagraph() = default;

DmDocument* DmMTextParagraph::ownerDocument() const noexcept
{
    return m_ownerMText ? m_ownerMText->getDocument() : nullptr;
}

std::unique_ptr<DmMTextParagraph> DmMTextParagraph::clone() const
{
    auto clonedPara = std::make_unique<DmMTextParagraph>(nullptr);
    clonedPara->m_eAlign = m_eAlign;
    clonedPara->m_leftTop = m_leftTop;
    clonedPara->m_bounds = m_bounds;
    clonedPara->m_lines.clear();
    clonedPara->m_lines.reserve(m_lines.size());
    for (const auto& line : m_lines)
    {
        if (!line)
        {
            continue;
        }
        auto newLine = line->clone();
        newLine->setOwnerParagraph(clonedPara.get());
        clonedPara->m_lines.emplace_back(std::move(newLine));
    }
    return clonedPara;
}

void DmMTextParagraph::setLeftTop(const GePoint3d& leftTop)
{
    m_leftTop = leftTop;

    double curPos = 0.0;
    for (auto& line : m_lines)
    {
        if (line)
        {
            line->setLeftTop(m_leftTop - GeVector3d(0.0, curPos, 0.0));
            curPos += line->getHeightWithSpace();
        }
    }
}

double DmMTextParagraph::getHeight() const
{
    double totalHeight = 0.0;
    for (const auto& line : m_lines)
    {
        if (line)
        {
            totalHeight += line->getHeightWithSpace();
        }
    }
    return totalHeight;
}

double DmMTextParagraph::getHeightWithoutLastDescenderSpace() const
{
    double totalHeight = 0.0;
    const int count = size();
    for (int i = 0; i < count; ++i)
    {
        const DmMTextLine* line = m_lines[static_cast<std::size_t>(i)].get();
        if (!line)
        {
            continue;
        }
        // 最后一行取 height + descender
        if (i == count - 1)
        {
            totalHeight += (line->getHeight() + line->getDescender());
        }
        else
        {
            totalHeight += line->getHeightWithSpace();
        }
    }
    return totalHeight;
}

double DmMTextParagraph::getWidth() const
{
    const double defWidth = m_ownerMText ? m_ownerMText->getWidth() : 0.0;
    if (m_lines.size() > 1 || m_eAlign == Alignment::Distribute)
    {
        return defWidth;
    }
    if (m_lines.empty() || !m_lines.front())
    {
        return 0.0;
    }
    return m_lines.front()->getWidth();
}

GePoint3d DmMTextParagraph::getStartPosition() const
{
    if (!m_ownerMText)
    {
        return m_leftTop;
    }
    const double defWidth = m_ownerMText->getDataConstPtr()->getDefineWidth();
    const EMTextMode justification = m_ownerMText->getDataConstPtr()->getJustification();
    if (m_eAlign == Alignment::Justify || m_eAlign == Alignment::Left)
    {
        return m_leftTop;
    }
    if (m_eAlign == Alignment::Distribute || m_eAlign == Alignment::Mid)
    {
        return GePoint3d(m_leftTop.x + defWidth / 2.0, m_leftTop.y, m_leftTop.z);
    }
    if (m_eAlign == Alignment::Right)
    {
        return GePoint3d(m_leftTop.x + defWidth, m_leftTop.y, m_leftTop.z);
    }
    if (m_eAlign == Alignment::Default)
    {
        if (justification == EMTextMode::kTextTopCenter
            || justification == EMTextMode::kTextMiddleCenter
            || justification == EMTextMode::kTextBottomCenter)
        {
            return GePoint3d(m_leftTop.x + defWidth / 2.0, m_leftTop.y, m_leftTop.z);
        }
        if (justification == EMTextMode::kTextTopRight
            || justification == EMTextMode::kTextMiddleRight
            || justification == EMTextMode::kTextBottomRight)
        {
            return GePoint3d(m_leftTop.x + defWidth, m_leftTop.y, m_leftTop.z);
        }
    }
    return m_leftTop;
}

void DmMTextParagraph::locateChar(const GePoint3d& pos, bool force, DmChar*& preChar, DmChar*& postChar, bool containNewLine)
{
    preChar = nullptr;
    postChar = nullptr;

    for (auto& line : m_lines)
    {
        if (!line)
        {
            continue;
        }
        line->locateChar(pos, false, preChar, postChar, containNewLine);
        if (preChar != nullptr || postChar != nullptr)
        {
            break;
        }
    }

    if (preChar == nullptr && postChar == nullptr && force && !m_lines.empty() && m_lines.back())
    {
        m_lines.back()->locateChar(pos, true, preChar, postChar, containNewLine);
    }
}

void DmMTextParagraph::locateCharIndex(const DmChar* preChar, const DmChar* postChar, int& index)
{
    if (preChar == nullptr && postChar == nullptr)
    {
        index = -1;
        return;
    }
    if (preChar != nullptr)
    {
        index = indexOf(preChar) + 1;
    }
    else
    {
        index = indexOf(postChar);
    }
}

int DmMTextParagraph::indexOf(const DmChar* c) const
{
    int idx = 0;
    for (const auto& line : m_lines)
    {
        if (!line)
        {
            continue;
        }
        for (const DmChar* ch : *line)
        {
            if (c == ch)
            {
                return idx;
            }
            ++idx;
        }
    }
    return -1;
}

void DmMTextParagraph::insertChars(int index, std::vector<std::unique_ptr<DmChar>> charsToInsert)
{
    if (charsToInsert.empty())
    {
        return;
    }
    if (index == -1)
    {
        index = 0;
    }
    for (auto& l : m_lines)
    {
        if (!l)
        {
            continue;
        }
        const int lineSize = l->size();
        if (index <= lineSize)
        {
            l->insertChars(index, std::move(charsToInsert));
            break;
        }
        index -= lineSize;
    }
}

void DmMTextParagraph::insertChars(const DmChar* preChar, const DmChar* postChar, std::vector<std::unique_ptr<DmChar>> charsToInsert)
{
    if (charsToInsert.empty())
    {
        return;
    }
    if (preChar == nullptr && postChar == nullptr)
    {
        if (DmMTextLine* firstLine = lineAt(0))
        {
            firstLine->insertChars(0, std::move(charsToInsert));
        }
        return;
    }
    if (preChar != nullptr)
    {
        DmMTextLine* line = preChar->ownerLine();
        const int idx = line ? line->findChar(preChar) : -1;
        if (idx >= 0)
        {
            line->insertChars(idx + 1, std::move(charsToInsert));
        }
    }
    else if (postChar != nullptr)
    {
        DmMTextLine* line = postChar->ownerLine();
        const int idx = line ? line->findChar(postChar) : -1;
        if (idx >= 0)
        {
            line->insertChars(idx, std::move(charsToInsert));
        }
    }
}

void DmMTextParagraph::insertChar(const DmChar* preChar, const DmChar* postChar, std::unique_ptr<DmChar> charToInsert)
{
    if (!charToInsert)
    {
        return;
    }
    if (preChar == nullptr && postChar == nullptr)
    {
        if (DmMTextLine* firstLine = lineAt(0))
        {
            firstLine->insertChar(0, std::move(charToInsert));
        }
        return;
    }
    if (preChar != nullptr)
    {
        DmMTextLine* line = preChar->ownerLine();
        const int idx = line ? line->findChar(preChar) : -1;
        if (idx >= 0)
        {
            line->insertChar(idx + 1, std::move(charToInsert));
        }
    }
    else if (postChar != nullptr)
    {
        DmMTextLine* line = postChar->ownerLine();
        const int idx = line ? line->findChar(postChar) : -1;
        if (idx >= 0)
        {
            line->insertChar(idx, std::move(charToInsert));
        }
    }
}

void DmMTextParagraph::removeChars(int index, int count, std::vector<std::unique_ptr<DmChar>>& originChars)
{
    if (count <= 0)
    {
        return;
    }
    if (index == -1)
    {
        index = 0;
    }
    bool isFirstLine = true;
    int leftCount = count;
    int startLineIdx = 0;
    int endLineIdx = -1;
    int newIndex = 0;
    int counter = 0;
    bool found = false;

    const int lineCount = size();
    while (startLineIdx < lineCount)
    {
        DmMTextLine* l = m_lines[static_cast<std::size_t>(startLineIdx)].get();
        if (l && index < counter + l->size())
        {
            found = true;
            newIndex = index - counter;
            break;
        }
        ++startLineIdx;
        counter += l ? l->size() : 0;
    }
    if (!found)
    {
        return;
    }

    for (int i = startLineIdx; i < lineCount; ++i)
    {
        DmMTextLine* l = m_lines[static_cast<std::size_t>(i)].get();
        if (!l)
        {
            continue;
        }
        if (isFirstLine)
        {
            isFirstLine = false;
            const int c = l->size() - newIndex;
            if (leftCount > c)
            {
                l->removeChars(newIndex, c, originChars);
                leftCount -= c;
            }
            else
            {
                l->removeChars(newIndex, leftCount, originChars);
                endLineIdx = i;
                break;
            }
        }
        else
        {
            const int c = l->size();
            if (leftCount > c)
            {
                l->removeChars(0, c, originChars);
                leftCount -= c;
            }
            else
            {
                l->removeChars(0, leftCount, originChars);
                endLineIdx = i;
                break;
            }
        }
    }
    if (endLineIdx == -1)
    {
        endLineIdx = lineCount - 1;
    }

    // 删除空行；如果全部为空行，保留最后一个空行
    std::vector<int> indices;
    for (int k = startLineIdx; k <= endLineIdx; ++k)
    {
        if (m_lines[static_cast<std::size_t>(k)] && m_lines[static_cast<std::size_t>(k)]->size() == 0)
        {
            indices.emplace_back(k);
        }
    }
    if (indices.size() == m_lines.size())
    {
        if (m_lines.size() > 1)
        {
            m_lines.erase(m_lines.begin(), m_lines.end() - 1);
        }
    }
    else
    {
        for (int k = static_cast<int>(indices.size()) - 1; k >= 0; --k)
        {
            m_lines.erase(m_lines.begin() + indices[static_cast<std::size_t>(k)]);
        }
    }
}

void DmMTextParagraph::updateTextPosition(const double& defineWidth)
{
    std::vector<std::unique_ptr<DmMTextLine>> newLines;
    DmMTextLine* newLine = nullptr;

    for (auto& linePtr : m_lines)
    {
        if (!linePtr)
        {
            continue;
        }
        if (linePtr->size() == 0)  // 保留空行（最后一个正在编辑的行，什么字符都没有）
        {
            auto emptyCopy = linePtr->clone();
            emptyCopy->setOwnerParagraph(this);
            newLines.emplace_back(std::move(emptyCopy));
            continue;
        }

        std::vector<std::unique_ptr<DmChar>> movedChars;
        linePtr->takeAllChars(movedChars);
        for (auto& cPtr : movedChars)
        {
            DmChar* c = cPtr.get();
            const double cWidth = c->getWidth();
            const double cNominalHeight = c->getNominalHeight();
            const double gap = cNominalHeight * CHARGAPFACTOR;
            const double lineWidth = newLine ? newLine->getWidth() : 0.0;

            const bool widthNotEnough = lineWidth + gap * 2.0 + cWidth > defineWidth;
            bool needNewLine = false;
            // 如果不是空段落，即使加上换行符空间不够，换行符不单独成行
            if (newLine != nullptr && c->isNewLine())
            {
                needNewLine = false;
            }
            else if (widthNotEnough || newLine == nullptr)
            {
                needNewLine = true;
            }
            if (needNewLine)
            {
                auto created = std::make_unique<DmMTextLine>(this);
                newLine = created.get();
                c->moveTo(m_leftTop + GeVector3d(gap, 0.0, 0.0));
                newLine->addChar(std::move(cPtr));
                newLines.emplace_back(std::move(created));
            }
            else
            {
                c->moveTo(m_leftTop + GeVector3d(lineWidth + gap, 0.0, 0.0));
                newLine->addChar(std::move(cPtr));
            }
        }
    }

    updateLineXPosition(newLines, defineWidth);

    // 设置排列后的文字 y 坐标
    double total = 0.0;
    for (auto& line : newLines)
    {
        if (!line)
        {
            continue;
        }
        const double h = line->getHeight();
        const double lineHeightWithSpace = line->getHeightWithSpace();
        const double y = m_leftTop.y - total - h;
        const int cCount = line->size();
        for (int i = 0; i < cCount; ++i)
        {
            DmChar* c = line->charAt(i);
            c->moveTo(GePoint3d(c->getPosition().x, y, m_leftTop.z));
        }
        line->setLeftTop(m_leftTop + GeVector3d(0.0, -total, 0.0));
        total += lineHeightWithSpace;
    }

    m_lines = std::move(newLines);
}

void DmMTextParagraph::removeRange(DmChar* beginC, DmChar* endC, std::vector<std::unique_ptr<DmChar>>& removedCollect)
{
    bool isBegin = (beginC == nullptr);
    bool isStop = false;
    std::vector<DmChar*> toRemove;
    for (auto& line : m_lines)
    {
        if (!line)
        {
            continue;
        }
        for (DmChar* c : *line)
        {
            if (isBegin && c == endC)
            {
                isStop = true;
                break;
            }
            if (isBegin)
            {
                toRemove.emplace_back(c);
            }
            else if (c == beginC)
            {
                isBegin = true;
                toRemove.emplace_back(c);
            }
        }
        if (isStop)
        {
            break;
        }
    }

    for (DmChar* c : toRemove)
    {
        DmMTextLine* line = c->ownerLine();
        if (!line)
        {
            continue;
        }
        if (auto taken = line->takeChar(c))
        {
            removedCollect.emplace_back(std::move(taken));
        }
        if (line->size() == 0)
        {
            if (DmMTextParagraph* para = line->ownerParagraph())
            {
                para->removeLine(line);
            }
        }
    }
}

DmChar* DmMTextParagraph::getChar(int index) const
{
    std::vector<DmChar*> temp;
    getCharsByRange(index, 1, temp);
    return temp.size() == 1 ? temp.front() : nullptr;
}

void DmMTextParagraph::getCharsByRange(int index, int count, std::vector<DmChar*>& chars) const
{
    if (index == -1)
    {
        index = 0;
    }
    const int charCount = getCharsCount(true);
    if (count <= 0 || index < 0 || index + count > charCount)
    {
        return;
    }

    bool isFirstLine = true;
    int leftCount = count;
    int startLineIdx = 0;
    int newIndex = 0;
    int counter = 0;
    bool found = false;
    const int lineCount = size();
    while (startLineIdx < lineCount)
    {
        const DmMTextLine* l = m_lines[static_cast<std::size_t>(startLineIdx)].get();
        if (l && index < counter + l->size())
        {
            found = true;
            newIndex = index - counter;
            break;
        }
        ++startLineIdx;
        counter += l ? l->size() : 0;
    }
    if (!found)
    {
        return;
    }

    for (int i = startLineIdx; i < lineCount; ++i)
    {
        const DmMTextLine* l = m_lines[static_cast<std::size_t>(i)].get();
        if (!l)
        {
            continue;
        }
        if (isFirstLine)
        {
            isFirstLine = false;
            const int c = l->size() - newIndex;
            if (leftCount > c)
            {
                l->getCharsByRange(newIndex, c, chars);
                leftCount -= c;
            }
            else
            {
                l->getCharsByRange(newIndex, leftCount, chars);
                break;
            }
        }
        else
        {
            const int c = l->size();
            if (leftCount > c)
            {
                l->getCharsByRange(0, c, chars);
                leftCount -= c;
            }
            else
            {
                l->getCharsByRange(0, leftCount, chars);
                break;
            }
        }
    }
}

int DmMTextParagraph::getCharsCount(bool countLineFeed) const
{
    int c = 0;
    for (const auto& l : m_lines)
    {
        if (l)
        {
            c += l->size();
        }
    }
    if (!countLineFeed && hasLineFeed())
    {
        --c;
    }
    return c;
}

DmMTextLine* DmMTextParagraph::getPreLine(DmMTextLine* line)
{
    return getPrePostLine(line, true);
}

DmMTextLine* DmMTextParagraph::getPreLine(int lineIdx)
{
    return getPrePostLine(lineIdx, true);
}

DmMTextLine* DmMTextParagraph::getPostLine(DmMTextLine* line)
{
    return getPrePostLine(line, false);
}

DmMTextLine* DmMTextParagraph::getPostLine(int lineIdx)
{
    return getPrePostLine(lineIdx, false);
}

void DmMTextParagraph::takeAllChars(std::vector<std::unique_ptr<DmChar>>& outChars)
{
    for (auto& line : m_lines)
    {
        if (line)
        {
            line->takeAllChars(outChars);
        }
    }
    m_lines.clear();
}

bool DmMTextParagraph::appendLineFeed(std::unique_ptr<DmChar> newLineChar)
{
    if (!newLineChar || hasLineFeed())
    {
        return false;
    }
    DmMTextLine* lastLine = lineAt(size() - 1);
    if (!lastLine)
    {
        return false;
    }
    newLineChar->setPosition(lastLine->getLeftTop() + GeVector3d(lastLine->getWidth(), -lastLine->getHeight(), 0.0));
    lastLine->addChar(std::move(newLineChar));
    return true;
}

std::unique_ptr<DmChar> DmMTextParagraph::takeLineFeed()
{
    if (!hasLineFeed())
    {
        return nullptr;
    }
    DmMTextLine* lastLine = lineAt(size() - 1);
    if (!lastLine)
    {
        return nullptr;
    }
    return lastLine->takeChar(lastLine->last());
}

bool DmMTextParagraph::hasLineFeed() const
{
    const DmMTextLine* lastLine = lineAt(size() - 1);
    if (!lastLine)
    {
        return false;
    }
    const DmChar* lastChar = lastLine->getLastChar(true);
    return lastChar != nullptr && lastChar->isNewLine();
}

bool DmMTextParagraph::isEmptyParagraph() const
{
    if (m_lines.size() == 1 && m_lines.back())
    {
        const DmMTextLine* line = m_lines.back().get();
        if (line->size() == 1)
        {
            const DmChar* lastChar = line->last();
            return lastChar && lastChar->isNewLine();
        }
        return line->size() == 0;
    }
    return false;
}

void DmMTextParagraph::addLine(std::unique_ptr<DmMTextLine> line)
{
    if (!line)
    {
        return;
    }
    line->setOwnerParagraph(this);
    m_lines.emplace_back(std::move(line));
}

DmMTextLine* DmMTextParagraph::lineAt(int index) const
{
    if (index >= 0 && index < static_cast<int>(m_lines.size()))
    {
        return m_lines[static_cast<std::size_t>(index)].get();
    }
    return nullptr;
}

void DmMTextParagraph::removeLine(DmMTextLine* line)
{
    if (!line)
    {
        return;
    }
    auto it = std::find_if(m_lines.begin(), m_lines.end(), [line](const auto& ptr) { return ptr.get() == line; });
    if (it != m_lines.end())
    {
        m_lines.erase(it);
    }
}

int DmMTextParagraph::findLine(DmMTextLine* line) const
{
    auto it = std::find_if(m_lines.begin(), m_lines.end(), [line](const auto& ptr) { return ptr.get() == line; });
    return it == m_lines.end() ? -1 : static_cast<int>(it - m_lines.begin());
}

DmMTextLine* DmMTextParagraph::first() const
{
    return m_lines.empty() ? nullptr : m_lines.front().get();
}

DmMTextLine* DmMTextParagraph::last() const
{
    return m_lines.empty() ? nullptr : m_lines.back().get();
}

void DmMTextParagraph::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    for (const auto& line : m_lines)
    {
        if (line)
        {
            line->explode(out);
        }
    }
}

void DmMTextParagraph::calculateBorders()
{
    m_bounds.reset();
    for (auto& line : m_lines)
    {
        if (line)
        {
            line->calculateBorders();
            m_bounds.merge(line->boundingBox());
        }
    }
}

double DmMTextParagraph::getDistanceToPoint(const GePoint3d& coord) const
{
    if (!m_bounds.isEmpty()
        && coord.x < m_bounds.maxPoint().x && coord.y < m_bounds.maxPoint().y
        && coord.x > m_bounds.minPoint().x && coord.y > m_bounds.minPoint().y)
    {
        double minDist = DM_MAXDOUBLE;
        for (const auto& e : m_lines)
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

bool DmMTextParagraph::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTextLayoutTransform(xform))
    {
        return false;
    }
    for (auto& e : m_lines)
    {
        if (e)
        {
            (void)e->transformBy(xform);
        }
    }
    calculateBorders();
    return true;
}

void DmMTextParagraph::move(const GeVector3d& offset)
{
    (void)transformBy(GeMatrix3d::translation(offset));
}

void DmMTextParagraph::rotate(const GePoint3d& center, const GeVector3d& angleVector)
{
    if (angleVector.length2dSq() <= 1.0e-24)
    {
        return;
    }
    (void)transformBy(GeMatrix3d::rotationZ(std::atan2(angleVector.y, angleVector.x), center));
}

DmMTextLine* DmMTextParagraph::getPrePostLine(DmMTextLine* line, bool getPre)
{
    if (!line)
    {
        return nullptr;
    }
    return getPrePostLine(findLine(line), getPre);
}

DmMTextLine* DmMTextParagraph::getPrePostLine(int lineIdx, bool getPre)
{
    if (lineIdx < 0)
    {
        return nullptr;
    }
    const int targetIdx = getPre ? (lineIdx - 1) : (lineIdx + 1);
    return lineAt(targetIdx);
}

void DmMTextParagraph::updateLineXPosition(std::vector<std::unique_ptr<DmMTextLine>>& targetLines, const double& defineWidth)
{
    if (!m_ownerMText)
    {
        return;
    }
    if (m_eAlign == Alignment::Mid || (m_eAlign == Alignment::Default && m_ownerMText->isJustifyAlignHCenter()))
    {
        updateLineXPosition_Mid(targetLines, defineWidth);
    }
    else if (m_eAlign == Alignment::Right || (m_eAlign == Alignment::Default && m_ownerMText->isJustifyAlignHRight()))
    {
        updateLineXPosition_Right(targetLines, defineWidth);
    }
    else if (m_eAlign == Alignment::Distribute)
    {
        updateLineXPosition_Distribute(targetLines, defineWidth);
    }
}

void DmMTextParagraph::updateLineXPosition_Mid(std::vector<std::unique_ptr<DmMTextLine>>& targetLines, const double& defineWidth)
{
    const double newMidX = m_leftTop.x + defineWidth / 2.0;
    for (auto& line : targetLines)
    {
        if (!line)
        {
            continue;
        }
        const double originMidX = m_leftTop.x + line->getWidth() / 2.0;
        const GeVector3d offsetVec(newMidX - originMidX, 0.0, 0.0);
        for (DmChar* c : *line)
        {
            c->move(offsetVec);
        }
    }
}

void DmMTextParagraph::updateLineXPosition_Right(std::vector<std::unique_ptr<DmMTextLine>>& targetLines, const double& defineWidth)
{
    for (auto& line : targetLines)
    {
        if (!line)
        {
            continue;
        }
        const double width = line->getWidth();
        const double newMidX = m_leftTop.x + defineWidth - width / 2.0;
        const double originMidX = m_leftTop.x + width / 2.0;
        const GeVector3d offsetVec(newMidX - originMidX, 0.0, 0.0);
        for (DmChar* c : *line)
        {
            c->move(offsetVec);
        }
    }
}

void DmMTextParagraph::updateLineXPosition_Distribute(std::vector<std::unique_ptr<DmMTextLine>>& targetLines, const double& defineWidth)
{
    const double paraCenterX = m_leftTop.x + defineWidth / 2.0;
    for (auto& line : targetLines)
    {
        if (!line)
        {
            continue;
        }
        const double width = line->getWidth();
        const double originMidX = m_leftTop.x + width / 2.0;
        int charNum = line->size();
        if (line->hasLineFeed())
        {
            --charNum;
        }
        if (charNum == 0 || charNum == 1)
        {
            if (line->size() == 0)
            {
                continue;
            }
            const GeVector3d offsetVec(paraCenterX - originMidX, 0.0, 0.0);
            for (DmChar* c : *line)
            {
                c->move(offsetVec);
            }
        }
        else
        {
            const double charGap = (defineWidth - width) / (charNum - 1);
            DmChar* lastChar = nullptr;
            bool isFirst = true;
            for (DmChar* c : *line)
            {
                if (isFirst)
                {
                    isFirst = false;
                    lastChar = c;
                    continue;
                }
                const double cNominalHeight = c->getNominalHeight();
                const GePoint3d lastPos = lastChar->getPosition();
                const double lastWidth = lastChar->getWidth();
                const double lastNominalHeight = lastChar->getNominalHeight();
                const double curX = lastPos.x + lastWidth + lastNominalHeight * CHARGAPFACTOR + charGap + cNominalHeight * CHARGAPFACTOR;
                c->moveTo(GePoint3d(curX, c->getPosition().y, c->getPosition().z));
                lastChar = c;
            }
        }
    }
}
