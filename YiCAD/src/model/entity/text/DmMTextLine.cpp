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


/// @file DmMTextLine.cpp
/// @brief 轻量多行文字行排版节点类实现

#include "DmMTextLine.h"

#include <algorithm>
#include <cmath>

#include "Datamodel.h"
#include "DmChar.h"
#include "DmDocument.h"
#include "DmMText.h"
#include "DmMTextParagraph.h"
#include "TextConsts.h"

// 行高间距因子（5/3），来源于 AutoCAD 默认行距
constexpr double LINE_HEIGHT_SPACING_FACTOR = 5.0 / 3.0;

DmMTextLine::DmMTextLine(DmMTextParagraph* ownerPara)
    : m_ownerPara(ownerPara)
{
}

DmMTextLine::~DmMTextLine() = default;

DmDocument* DmMTextLine::ownerDocument() const noexcept
{
    return m_ownerPara ? m_ownerPara->ownerDocument() : nullptr;
}

std::unique_ptr<DmMTextLine> DmMTextLine::clone() const
{
    auto clonedLine = std::make_unique<DmMTextLine>(nullptr);
    clonedLine->m_dHeight = m_dHeight;
    clonedLine->m_dDescender = m_dDescender;
    clonedLine->m_dWidth = m_dWidth;
    clonedLine->m_leftTop = m_leftTop;
    clonedLine->m_bounds = m_bounds;
    clonedLine->m_chars.reserve(m_chars.size());
    for (const auto& c : m_chars)
    {
        if (!c)
        {
            continue;
        }
        auto newC = c->clone();
        newC->setOwnerLine(clonedLine.get());
        clonedLine->m_chars.emplace_back(std::move(newC));
    }
    return clonedLine;
}

void DmMTextLine::updateHeight()
{
    double maxHeight = 0.0;
    double maxDescender = 0.0;
    for (const auto& pc : m_chars)
    {
        if (!pc)
        {
            continue;
        }
        double h = pc->getNominalHeight();
        // 汉字会比名义高度高，取较大者
        if (h < pc->getAscender())
        {
            h = pc->getAscender();
        }
        if (maxHeight < h)
        {
            maxHeight = h;
        }
        const double desc = pc->getDescender();
        if (desc > maxDescender)
        {
            maxDescender = desc;
        }
    }
    m_dHeight = maxHeight;
    m_dDescender = maxDescender;
}

double DmMTextLine::getHeightWithSpace() const
{
    DmMText* mtext = m_ownerPara ? m_ownerPara->ownerMText() : nullptr;
    if (!mtext)
    {
        return LINE_HEIGHT_SPACING_FACTOR * m_dHeight;
    }
    const double heightFactor = mtext->getDataConstPtr()->getLineSpacingFactor();
    return LINE_HEIGHT_SPACING_FACTOR * m_dHeight * heightFactor;
}

void DmMTextLine::updateWidth()
{
    double totalWidth = 0.0;
    for (const auto& pc : m_chars)
    {
        if (!pc || pc->isNewLine())  // 换行符不参与计算宽度
        {
            continue;
        }
        totalWidth += (pc->getWidth() + pc->getNominalHeight() * CHARGAPFACTOR * 2.0);
    }
    m_dWidth = totalWidth;
}

void DmMTextLine::locateChar(const GePoint3d& pos, bool force, DmChar*& preChar, DmChar*& postChar, bool containNewLine)
{
    preChar = nullptr;
    postChar = nullptr;
    const double topY = m_leftTop.y;
    const double bottomY = m_leftTop.y - getHeightWithSpace();
    if (m_chars.empty())
    {
        return;
    }

    // 命中
    if (pos.y > bottomY && pos.y <= topY)
    {
        // 如果需要定位换行符，特殊处理
        if (containNewLine)
        {
            DmChar* trueLastChar = getLastChar(true);
            const double width = trueLastChar->getWidth();
            if (trueLastChar->isNewLine())
            {
                if (pos.x >= trueLastChar->getPosition().x + width)
                {
                    preChar = trueLastChar;
                    postChar = nullptr;
                    return;
                }
            }
        }

        // 不在换行符位置，或者不需要定位换行符
        DmChar* firstChar = getFirstChar(false);
        if (firstChar == nullptr)  // 没有非换行字符
        {
            preChar = nullptr;
            postChar = getLastChar(true);
            return;
        }
        const GePoint3d firstCharPos = firstChar->getPosition();
        const double firstCharWidth = firstChar->getWidth();
        DmChar* lastChar = getLastChar(false);  // 不含换行
        const GePoint3d lastCharPos = lastChar->getPosition();
        const double lastCharWidth = lastChar->getWidth();
        const bool hasNewLine = hasLineFeed();
        // 开始处
        if (pos.x < firstCharPos.x + firstCharWidth / 2.0)
        {
            preChar = nullptr;
            postChar = firstChar;
        }
        // 结尾处
        else if (pos.x > lastCharPos.x + lastCharWidth / 2.0)
        {
            preChar = lastChar;
            postChar = hasNewLine ? getLastChar(true) : nullptr;
        }
        // 中间处
        else
        {
            const int s = size();
            for (int i = 1; i < s; ++i)
            {
                DmChar* c = charAt(i);
                DmChar* preC = charAt(i - 1);
                const double leftPos = preC->getPosition().x + preC->getWidth() / 2.0;
                const double rightPos = c->getPosition().x + c->getWidth() / 2.0;
                if (pos.x >= leftPos && pos.x < rightPos)
                {
                    preChar = preC;
                    postChar = c;
                    break;
                }
            }
        }
    }
    // 未命中
    else if (force)
    {
        preChar = getLastChar(false);
        postChar = hasLineFeed() ? getLastChar(true) : nullptr;
    }
}

void DmMTextLine::takeAllChars(std::vector<std::unique_ptr<DmChar>>& outChars)
{
    for (auto& c : m_chars)
    {
        if (c)
        {
            c->setOwnerLine(nullptr);
            outChars.emplace_back(std::move(c));
        }
    }
    m_chars.clear();
}

DmChar* DmMTextLine::getLastChar(bool includeLineFeed) const
{
    if (m_chars.empty())
    {
        return nullptr;
    }
    DmChar* lastChar = m_chars.back().get();
    if (includeLineFeed)
    {
        return lastChar;
    }
    if (lastChar && lastChar->isNewLine())
    {
        return m_chars.size() > 1 ? m_chars[m_chars.size() - 2].get() : nullptr;
    }
    return lastChar;
}

DmChar* DmMTextLine::getFirstChar(bool includeLineFeed) const
{
    if (m_chars.empty())
    {
        return nullptr;
    }
    DmChar* firstChar = m_chars.front().get();
    if (includeLineFeed)
    {
        return firstChar;
    }
    return (firstChar && firstChar->isNewLine()) ? nullptr : firstChar;
}

bool DmMTextLine::hasLineFeed() const
{
    if (m_chars.empty())
    {
        return false;
    }
    return m_chars.back() && m_chars.back()->isNewLine();
}

void DmMTextLine::insertChars(int index, std::vector<std::unique_ptr<DmChar>> chs)
{
    if (chs.empty())
    {
        return;
    }
    const int clamped = std::clamp(index, 0, static_cast<int>(m_chars.size()));
    for (auto& c : chs)
    {
        if (c)
        {
            c->setOwnerLine(this);
        }
    }
    m_chars.insert(m_chars.begin() + clamped,
                   std::make_move_iterator(chs.begin()),
                   std::make_move_iterator(chs.end()));
    updateHeight();
    updateWidth();
}

void DmMTextLine::insertChar(int index, std::unique_ptr<DmChar> c)
{
    if (!c)
    {
        return;
    }
    const int clamped = std::clamp(index, 0, static_cast<int>(m_chars.size()));
    c->setOwnerLine(this);
    m_chars.insert(m_chars.begin() + clamped, std::move(c));
    updateHeight();
    updateWidth();
}

void DmMTextLine::addChar(std::unique_ptr<DmChar> c)
{
    if (!c)
    {
        return;
    }
    c->setOwnerLine(this);
    const bool firstChar = m_chars.empty();
    DmChar* raw = c.get();
    m_chars.emplace_back(std::move(c));

    // O(1) 增量更新高度、下沉量与宽度，与 updateHeight()/updateWidth() 口径一致
    double h = raw->getNominalHeight();
    if (h < raw->getAscender())
    {
        h = raw->getAscender();
    }
    if (firstChar)
    {
        m_dHeight = h;
        m_dDescender = raw->getDescender();
        m_dWidth = 0.0;
    }
    else
    {
        if (h > m_dHeight)
        {
            m_dHeight = h;
        }
        if (raw->getDescender() > m_dDescender)
        {
            m_dDescender = raw->getDescender();
        }
    }
    if (!raw->isNewLine())
    {
        m_dWidth += raw->getWidth() + raw->getNominalHeight() * CHARGAPFACTOR * 2.0;
    }
}

bool DmMTextLine::removeChar(DmChar* c)
{
    if (!c)
    {
        return false;
    }
    auto it = std::find_if(m_chars.begin(), m_chars.end(), [c](const auto& ptr) { return ptr.get() == c; });
    if (it == m_chars.end())
    {
        return false;
    }
    m_chars.erase(it);
    return true;
}

std::unique_ptr<DmChar> DmMTextLine::takeChar(DmChar* c)
{
    if (!c)
    {
        return nullptr;
    }
    auto it = std::find_if(m_chars.begin(), m_chars.end(), [c](const auto& ptr) { return ptr.get() == c; });
    if (it == m_chars.end())
    {
        return nullptr;
    }
    std::unique_ptr<DmChar> taken = std::move(*it);
    m_chars.erase(it);
    if (taken)
    {
        taken->setOwnerLine(nullptr);
    }
    return taken;
}

void DmMTextLine::removeChars(int index, int count, std::vector<std::unique_ptr<DmChar>>& originChars)
{
    if (count <= 0 || index < 0 || index >= static_cast<int>(m_chars.size()))
    {
        return;
    }
    const int endIndex = std::min(index + count, static_cast<int>(m_chars.size()));
    for (int i = index; i < endIndex; ++i)
    {
        if (m_chars[static_cast<std::size_t>(i)])
        {
            m_chars[static_cast<std::size_t>(i)]->setOwnerLine(nullptr);
        }
        originChars.emplace_back(std::move(m_chars[static_cast<std::size_t>(i)]));
    }
    m_chars.erase(m_chars.begin() + index, m_chars.begin() + endIndex);
}

void DmMTextLine::getCharsByRange(int index, int count, std::vector<DmChar*>& gotChars) const
{
    if (count <= 0 || index < 0 || index >= static_cast<int>(m_chars.size()))
    {
        return;
    }
    const int endIndex = std::min(index + count, static_cast<int>(m_chars.size()));
    for (int i = index; i < endIndex; ++i)
    {
        gotChars.emplace_back(m_chars[static_cast<std::size_t>(i)].get());
    }
}

DmChar* DmMTextLine::charAt(int index) const
{
    if (index >= 0 && index < static_cast<int>(m_chars.size()))
    {
        return m_chars[static_cast<std::size_t>(index)].get();
    }
    return nullptr;
}

int DmMTextLine::findChar(const DmChar* c) const
{
    auto it = std::find_if(m_chars.begin(), m_chars.end(), [c](const auto& ptr) { return ptr.get() == c; });
    return it == m_chars.end() ? -1 : static_cast<int>(it - m_chars.begin());
}

DmChar* DmMTextLine::first() const
{
    return m_chars.empty() ? nullptr : m_chars.front().get();
}

DmChar* DmMTextLine::last() const
{
    return m_chars.empty() ? nullptr : m_chars.back().get();
}

void DmMTextLine::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    for (const auto& c : m_chars)
    {
        if (c)
        {
            c->explode(out);
        }
    }
}

void DmMTextLine::calculateBorders()
{
    m_bounds.reset();
    for (auto& c : m_chars)
    {
        if (c)
        {
            c->calculateBorders();
            m_bounds.merge(c->boundingBox());
        }
    }
}

double DmMTextLine::getDistanceToPoint(const GePoint3d& coord) const
{
    if (!m_bounds.isEmpty()
        && coord.x < m_bounds.maxPoint().x && coord.y < m_bounds.maxPoint().y
        && coord.x > m_bounds.minPoint().x && coord.y > m_bounds.minPoint().y)
    {
        double minDist = DM_MAXDOUBLE;
        for (const auto& e : m_chars)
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

bool DmMTextLine::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTextLayoutTransform(xform))
    {
        return false;
    }
    for (auto& e : m_chars)
    {
        if (e)
        {
            (void)e->transformBy(xform);
        }
    }
    calculateBorders();
    return true;
}
