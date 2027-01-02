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


/// @file DmText.cpp
/// @brief 单行文字实体类实现，管理单行文字的字符

#include <iostream>
#include <cmath>
#include "DmFont.h"
#include "DmText.h"

#include "DmFontList.h"
#include "DmBlockReference.h"
#include "Math2d.h"
#include "Debug.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmCharTemplate.h"
#include "DmChar.h"
#include "DmMemento.h"
#include "GeInterop.h"
#include <cassert>

/// @brief 水平空格因子
constexpr double HORIZONTALSPACEFACTOR = 0.8;

/// @brief 水平字符间隔因子
constexpr double HORIZONTALLETTERSPACEFACTOR = 0.1;

/// @brief 垂直空格因子
constexpr double VERTICALSPACEFACTOR = 1.0;

/// @brief 垂直字符间隔因子
constexpr double VERTICALLETTERSPACEFACTOR = 0.2;

/// @brief 文字宽高比的假设值
constexpr double ASSUMED_TEXT_ASPECT_RATIO = 0.5;

/// @brief Y方向三分之一的常量
constexpr double ONE_THIRD_Y = 1.0 / 3.0;

/// @brief 直径符号Unicode编号
constexpr auto DIAMETER_UNICODE = "%%248";

/// @brief 正负号Unicode编号
constexpr auto PLUSMINUS_UNICODE = "%%177";

/// @brief 度符号Unicode编号
constexpr auto DEGREE_UNICODE = "%%176";

TYPESYSTEM_SOURCE(DmText, DmEntity, 0);

namespace
{
using DmTextMemento = DmDataMemento<DmEntityBaseState, TextData>;

/// @brief 查找所属文档的 Continuous 线型强类型 ID
DmTypedId<DmLineType> findContinuousLineTypeId(const DmEntity* entity)
{
    if (entity)
    {
        if (DmDocument* doc = entity->getDocument())
        {
            if (DmLineTypeTable* table = doc->getLineTypeTable())
            {
                return table->continuousId();
            }
        }
    }
    return DmTypedId<DmLineType>{};
}
}  // namespace

void DmText::captureTextState(TextData& outData) const
{
    outData = m_data ? *m_data : TextData();
}

void DmText::swapTextState(TextData& stateData)
{
    if (!m_data)
    {
        m_data = std::make_shared<TextData>();
    }
    std::swap(*m_data, stateData);
}

std::unique_ptr<IDmMemento> DmText::captureMemento() const
{
    TextData dataSnapshot;
    captureTextState(dataSnapshot);
    return std::make_unique<DmTextMemento>(
        captureEntityBase(), std::move(dataSnapshot));
}

void DmText::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmTextMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapEntityBase(m->base);
    swapTextState(m->data);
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

DmText::DmText() = default;

DmText::DmText(DmEntity* /*parent*/, const TextData& d)
    : DmEntity()
{
    usedTextHeight = 0.0;
    usedTextWidth = 0.0;
    m_data = std::shared_ptr<TextData>(new TextData(d));
    setText(m_data->getTextString());
}

DmText::DmText(const DmText& text)
    : DmEntity(text)
{
    clear();
    usedTextHeight = text.usedTextHeight;
    usedTextWidth = text.usedTextWidth;
    m_data = std::shared_ptr<TextData>(new TextData(*(text.m_data)));
}

DmText::~DmText()
{
    clear();
}

DmEntity* DmText::clone() const
{
    DmText* clonedText = new DmText(*this);
    clonedText->update();
    return clonedText;
}

DM::EntityType DmText::getEntityType() const
{
    return DM::EntityText;
}

void DmText::setText(const QString& t)
{
    m_data->setTextString(t);
}

QString DmText::getText() const
{
    return m_data->getTextString();
}

void DmText::setTextStyleId(DmTypedId<DmTextStyle> styleId)
{
    m_data->setTextStyleId(styleId);
}

DmTypedId<DmTextStyle> DmText::textStyleId() const noexcept
{
    return m_data ? m_data->textStyleId() : DmTypedId<DmTextStyle>{};
}

DmTextStyle* DmText::textStyle() const
{
    return m_data ? m_data->getTextStyle() : nullptr;
}

void DmText::setStyle(DmTextStyle* style)
{
    m_data->setTextStyle(style);
}

void DmText::transferReferences(DmDocumentTransfer& transfer)
{
    m_data->setTextStyleId(transfer.textStyleId(m_data->textStyleId()));
}

void DmText::updateWithStyle(DmTextStyle* style)
{
    bumpRevision();
    clear();
    if (!m_data)
    {
        resetBorders();
        return;
    }
    addEntitiesOfText(m_data->getTextString(), style);
}

DmTextStyle* DmText::getStyle() const
{
    return m_data->getTextStyle();
}

void DmText::setAngle(double a)
{
    m_data->setAngle(a);
}

double DmText::getAngle() const
{
    return m_data->getAngle();
}

bool DmText::getUpsideDown() const
{
    return m_data->getUpsideDown();
}

void DmText::setUpsideDown(const bool& upsideDown)
{
    m_data->setUpsideDown(upsideDown);
}

bool DmText::getReverseDirection() const
{
    return m_data->getReverseDirection();
}

void DmText::setReverseDirection(const bool& reverseDirection)
{
    m_data->setReverseDirection(reverseDirection);
}

double DmText::getWidthFactor() const
{
    return m_data->getWidthFactor();
}

void DmText::setWidthFactor(const double& widthFactor)
{
    m_data->setWidthFactor(widthFactor);
}

double DmText::getSlashAngle() const
{
    return m_data->getSlashAngle();
}

void DmText::setSlashAngle(const double& slashAngle)
{
    m_data->setSlashAngle(slashAngle);
}

double DmText::getUsedTextWidth() const
{
    return usedTextWidth;
}

double DmText::getUsedTextHeight() const
{
    return usedTextHeight;
}

ETextVertMode DmText::getVAlign() const
{
    return m_data->getTextVertMode();
}

void DmText::setVAlign(ETextVertMode va)
{
    m_data->setTextVertMode(va);
}

ETextHorzMode DmText::getHAlign() const
{
    return m_data->getTextHorzMode();
}

void DmText::setHAlign(ETextHorzMode ha)
{
    m_data->setTextHorzMode(ha);
}

DmVector DmText::getPosition() const
{
    return m_data->getPosition();
}

DmVector DmText::getAlignment() const
{
    return m_data->getAlignment();
}

void DmText::setAlignment(const DmVector& pt)
{
    m_data->setAlignment(pt);
}

double DmText::getHeight() const
{
    return m_data->getTextHeight();
}

void DmText::setHeight(double h)
{
    m_data->setTextHeight(h);
}

TextData DmText::getData() const
{
    return *m_data;
}

const TextData* DmText::getDataConstPtr() const
{
    return m_data.get();
}

void DmText::update()
{
    bumpRevision();
    clear();
    QString text = m_data->getTextString();
    if (text.isEmpty())
    {
        return;
    }

    addEntitiesOfText(text);
}

void DmText::calculateBorders()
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

double DmText::getDistanceToPoint(const DmVector& coord, DmEntity** entity, DM::ResolveLevel level) const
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

DmVector DmText::getNearestEndpoint(const DmVector& coord, double* dist) const
{
    if (dist)
    {
        *dist = m_data->getPosition().distanceTo(coord);
    }
    return m_data->getPosition();
}

DmVector DmText::getNearestPointOnEntity(const DmVector& /*coord*/, bool onEntity, double* dist, DmEntity** entity) const
{
    return DmVector(false);
}

DmVector DmText::getNearestCenter(const DmVector& coord, double* dist) const
{
    return DmVector(false);
}

DmVector DmText::getNearestMiddle(const DmVector& coord, double* dist, int middlePoints) const
{
    return DmVector(false);
}

void DmText::clear()
{
    m_chars.clear();
}

void DmText::addChar(std::unique_ptr<DmChar> c)
{
    if (!c)
    {
        return;
    }
    c->setOwnerText(this);
    m_chars.emplace_back(std::move(c));
}

DmVector DmText::getNearestRef(const DmVector& coord, double* dist) const
{
    return DmEntity::getNearestRef(coord, dist);
}

DmVectorSolutions DmText::getRefPoints() const
{
    if (m_data->getTextMode() == ETextMode::kTextLeft)
    {
        // 左对齐的对齐点始终为0，不予显示
        return DmVectorSolutions({ m_data->getPosition() });
    }
    else
    {
        return DmVectorSolutions({ m_data->getAlignment(), m_data->getPosition() });
    }
}

bool DmText::transformBy(const GeMatrix3d& xform)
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
    const GeVector3d oldPerp = ocsX * (-std::sin(oldAngle)) + ocsY * std::cos(oldAngle);
    const GeVector3d newDir = xform.transformVector(oldDir);
    const GeVector3d newPerp = xform.transformVector(oldPerp);
    const double scaleU = newDir.length();
    const double scaleV = newPerp.length();
    if (scaleU <= GeTol::defaultTol().equalVector || scaleV <= GeTol::defaultTol().equalVector)
    {
        return false;
    }

    const bool flipped = newDir.cross(newPerp).dot(newNormal) < 0.0;
    const double newAngleRaw = std::atan2(newDir.dot(newOcsY), newDir.dot(newOcsX));

    if (flipped)
    {
        const bool readable = Math2d::isAngleReadable(oldAngle);
        bool corr = false;
        const double finalAngle = Math2d::makeAngleReadable(geNormalizeAngle(newAngleRaw), readable, &corr);
        m_data->setAngle(finalAngle);

        if (corr)
        {
            m_data->setAlignment(xform.transformPoint(m_data->alignment()));
            m_data->setPosition(xform.transformPoint(oldPos));
            if (m_data->getTextHorzMode() == ETextHorzMode::kTextLeft)
            {
                m_data->setTextHorzMode(ETextHorzMode::kTextRight);
            }
            else if (m_data->getTextHorzMode() == ETextHorzMode::kTextRight)
            {
                m_data->setTextHorzMode(ETextHorzMode::kTextLeft);
                m_data->setAlignment(GePoint3d::kOrigin);
            }
        }
        else
        {
            const DmVector oldMin = getMin();
            DmVector minP = DmVector(oldMin.x, getMax().y);
            minP = toDmVector(xform.transformPoint(toGePoint3d(minP)));
            const GeVector3d imgX = xform.transformVector(ocsX);
            const double mirrAngle = std::atan2(imgX.dot(newOcsY), imgX.dot(newOcsX));
            if (m_data->getTextMode() != ETextMode::kTextLeft)
            {
                DmVector aligned = getAlignment().move(minP - oldMin);
                aligned = aligned.rotate(minP, mirrAngle);
                m_data->setAlignment(aligned);
            }
            DmVector movedPos = getPosition().move(minP - oldMin);
            movedPos = movedPos.rotate(minP, mirrAngle);
            m_data->setPosition(movedPos);
        }

        if (std::fabs(scaleU - 1.0) > 1.0e-12)
        {
            m_data->setTextHeight(m_data->getTextHeight() * scaleU);
        }
        m_data->setNormal(newNormal);
        m_data->setElevation(newElevation);
        update();
        return true;
    }

    if (m_data->getTextMode() != ETextMode::kTextLeft)
    {
        m_data->setAlignment(xform.transformPoint(m_data->alignment()));
    }
    m_data->setPosition(xform.transformPoint(oldPos));
    m_data->setAngle(Math2d::correctAngle(newAngleRaw));
    m_data->setNormal(newNormal);
    m_data->setElevation(newElevation);

    const bool isRigid2d = oldNormal.isEqualTo(newNormal)
        && std::fabs(scaleU - 1.0) <= 1.0e-12
        && std::fabs(scaleV - 1.0) <= 1.0e-12
        && std::fabs(newDir.dot(newPerp)) <= 1.0e-9 * scaleU * scaleV;
    if (isRigid2d)
    {
        for (auto& c : m_chars)
        {
            if (c)
            {
                (void)c->transformBy(xform);
            }
        }
        calculateBorders();
    }
    else
    {
        m_data->setTextHeight(m_data->getTextHeight() * scaleU);
        update();
    }
    return true;
}

void DmText::moveRef(const DmVector& ref, const DmVector& offset)
{
    ETextMode alignMode = m_data->getTextMode();
    // 对齐及布满的拖拽关键点效果
    if (alignMode == ETextMode::kTextAligned || alignMode == ETextMode::kTextFit)
    {
        DmVector alignPt = m_data->getAlignment();
        DmVector pos = m_data->getPosition();
        if (pos.distanceTo(ref) < 1e-4)
        {
            m_data->setPosition(pos.move(offset));
            update();
        }
        else if (alignPt.distanceTo(ref) < 1e-4)
        {
            m_data->setAlignment(alignPt.move(offset));
            update();
        }
    }
    else
    {
        // 不是对齐及布满的情况，拖动关键点均是移动。
        // 说明：DmEntityGroup::moveRef 是递归对所有子实体调用 moveRef，最基本的实体 moveRef 是拖动一个端点，会产生变形效果，
        // 比如，对于 DmSolid 拖拽产生不同的填充三角形，对于 DmLine 拖拽使一个端点变化。
        // 所以正确的做法是调用 move()，而不是 DmEntityGroup::moveRef()
        move(offset);
    }
}

bool DmText::hasEndpointsWithinWindow(const DmVector& /*v1*/, const DmVector& /*v2*/)
{
    return false;
}

void DmText::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    for (const auto& c : m_chars)
    {
        if (c)
        {
            c->explode(out);
        }
    }
}

void DmText::addEntitiesOfText(const QString& text, DmTextStyle* overrideStyle)
{
    usedTextWidth = 0.0;
    usedTextHeight = 0.0;

    DmTextStyle* pStyle = overrideStyle ? overrideStyle : getStyle();
    if (!pStyle)
    {
        resetBorders();
        return;
    }
    DmTextStyleData styleData = pStyle->getData();

    if (styleData.isVertical)
    {
        createTextVertical(text, pStyle);
    }
    else
    {
        createTextHorizontal(text, pStyle);
    }
}

void DmText::moveChars(const DmVector& offset)
{
    for (auto& c : m_chars)
    {
        if (c)
        {
            c->move(offset);
        }
    }
}

void DmText::rotateChars(const DmVector& center, const double& angle)
{
    DmVector angleVector(angle);
    for (auto& c : m_chars)
    {
        if (c)
        {
            c->rotate(center, angleVector);
        }
    }
}

void DmText::mirrorChars(const DmVector& axisPoint1, const DmVector& axisPoint2)
{
    for (auto& c : m_chars)
    {
        if (c)
        {
            c->mirror(axisPoint1, axisPoint2);
        }
    }
}

void DmText::scaleChars(const DmVector& center, const DmVector& factor)
{
    for (auto& c : m_chars)
    {
        if (c)
        {
            c->scale(center, factor);
        }
    }
}

void DmText::createTextVertical(const QString& text, DmTextStyle* pStyle)
{
    double widthFactor = m_data->getWidthFactor();
    ETextMode alignMode = m_data->getTextMode();
    constexpr double vSize = 1.0; // 所有文字块"A"基线以上不留白高度是1.0
    // 计算原始文字高度
    double height = getTextHeightVertical(text, pStyle);
    double trueHeight = height * m_data->getTextHeight();
    // 布满，对齐的特殊处理
    if (alignMode == ETextMode::kTextFit || alignMode == ETextMode::kTextAligned)
    {
        DmVector vec = m_data->getAlignment() - m_data->getPosition();
        double dist = vec.magnitude();
        double scale = dist / trueHeight;
        // 布满
        if (alignMode == ETextMode::kTextFit)
        {
            double newWidthFactor = widthFactor / scale;
            createTextVertical(text, pStyle, newWidthFactor);
            m_data->setWidthFactor(newWidthFactor);
            double newHeight = m_data->getTextHeight() * scale;
            m_data->setTextHeight(newHeight);
        }
        // 对齐
        else if (alignMode == ETextMode::kTextAligned)
        {
            double newHeight = m_data->getTextHeight() * scale;
            createTextVertical(text, pStyle, widthFactor);
            m_data->setTextHeight(newHeight);
        }
        m_data->setAngle(Math2d::correctAngle(vec.angle() + M_PI_2)); // 初始文字是竖直的
        DmVector textSize = getWidthHeight();
        if (m_data->getUpsideDown() ^ m_data->getReverseDirection()) // 颠倒或反向有一个为true，则镜像
        {
            DmVector basePt(0.0, 0.0);
            mirrorChars(basePt, basePt + DmVector(0.0, 1.0));
        }
        // Scale:
        scaleChars(DmVector(0.0, 0.0), DmVector(m_data->getTextHeight() / vSize, m_data->getTextHeight() / vSize));
        // Update actual text size (before rotating, after scaling!):
        usedTextWidth = m_data->getTextHeight() * ASSUMED_TEXT_ASPECT_RATIO; // 假设宽高比为0.5
        usedTextHeight = trueHeight;
        // Rotate:
        rotateChars(DmVector(0.0, 0.0), m_data->getAngle());
        moveChars(m_data->getPosition());
    }
    // 其他对齐方式
    else
    {
        createTextVertical(text, pStyle, widthFactor);
        DmVector textSize = getWidthHeight();
        DmVector offset(0.0, 0.0);
        switch (m_data->getTextVertMode())
        {
        case ETextVertMode::kTextTop:
            offset.move(DmVector(0.0, 0.0));
            break;
        case ETextVertMode::kTextVertMid:
            offset.move(DmVector(0.0, textSize.y / 2.0));
            break;

        case ETextVertMode::kTextBottom:
        case ETextVertMode::kTextBase:
            offset.move(DmVector(0.0, textSize.y));
            break;

        default:
            break;
        }

        // Horizontal Align:
        switch (m_data->getTextHorzMode())
        {
        case ETextHorzMode::kTextMid: // 中间（前面ETextVertMode::kTextBase移动多了）
            offset.move(DmVector(0.0, -textSize.y / 2.0));
            offset.move(DmVector(-textSize.x / 2.0, 0.0));
            break;
        case ETextHorzMode::kTextCenter:
        {
            offset.move(DmVector(-textSize.x / 2.0, 0.0));
            break;
        }
        case ETextHorzMode::kTextRight:
            offset.move(DmVector(-textSize.x, 0.0));
            break;

        default:
            break;
        }
        moveChars(offset);
        DmVector pos = offset; // 待设置的位置点
        if (m_data->getUpsideDown())
        {
            mirrorChars(DmVector(0.0, 0.0), DmVector(1.0, 0.0));
            pos.mirror(DmVector(0.0, 0.0), DmVector(1.0, 0.0));
        }
        if (m_data->getReverseDirection())
        {
            mirrorChars(DmVector(0.0, 0.0), DmVector(0.0, 1.0));
            pos.mirror(DmVector(0.0, 0.0), DmVector(0.0, 1.0));
        }
        // Scale:
        DmVector scaleVec(m_data->getTextHeight() / vSize, m_data->getTextHeight() / vSize);
        scaleChars(DmVector(0.0, 0.0), scaleVec);
        pos.scale(DmVector(0.0, 0.0), scaleVec);
        // Update actual text size (before rotating, after scaling!):
        usedTextWidth = m_data->getTextHeight() * ASSUMED_TEXT_ASPECT_RATIO; // 假设宽高比为0.5
        usedTextHeight = trueHeight;
        // Rotate:
        rotateChars(DmVector(0.0, 0.0), m_data->getAngle());
        pos.rotate(DmVector(0.0, 0.0), m_data->getAngle());
        // 左对齐的对齐点坐标全为0，文字位置由Position确定
        if (alignMode == ETextMode::kTextLeft)
        {
            moveChars(m_data->getPosition());
            m_data->setAlignment(DmVector(0.0, 0.0));
        }
        // 其他情况Position按对齐点确定
        else
        {
            moveChars(m_data->getAlignment());
            pos.move(m_data->getAlignment());
            m_data->setPosition(pos);
        }
    }
    calculateBorders();
}

void DmText::createTextVertical(const QString& text, DmTextStyle* pStyle, const double& widthFactor)
{
    DmVector letterPos = DmVector(0.0, 0.0);
    double space = VERTICALSPACEFACTOR;
    DmVector spaceVec(0.0, space);
    double letterSpace = VERTICALLETTERSPACEFACTOR;

    const DmTypedId<DmLineType> lineTypeId = findContinuousLineTypeId(this);
    int i = 0;
    while (i < (int)text.length())
    {
        QChar ch = text.at(i);
        QString letterText(ch);
        handlePercentChar(ch, text, spaceVec, letterText, letterPos, i);
        // 生成字符
        if (letterText.trimmed() != "")
        {
            std::unique_ptr<DmChar> c = pStyle->findOrCreateLetter(letterText, widthFactor, true);
            if (!c)
            {
                continue;
            }
            c->move(letterPos);
            c->setColor(DmColor::byBlock());
            c->setLineWeight(DM::Width00);
            c->setLineTypeId(lineTypeId);
            double letterHeight = c->getHeight();
            c->move(DmVector(0.0, -letterHeight));
            addChar(std::move(c));
            letterPos.y -= letterHeight;

            letterPos.y -= VERTICALLETTERSPACEFACTOR;
        }
    }
    calculateBorders();
}

double DmText::getTextHeightVertical(const QString& text, DmTextStyle* pStyle)
{
    DmVector spaceVec(0.0, VERTICALSPACEFACTOR);
    DmVector letterPos(0.0, 0.0);

    int i = 0;
    while (i < (int)text.length())
    {
        QChar ch = text.at(i);
        QString letterText(ch);
        handlePercentChar(ch, text, spaceVec, letterText, letterPos, i);
        // 直接查模板算高度，避免创建并销毁临时 DmChar
        if (letterText.trimmed() != "")
        {
            DmCharTemplate* templ = pStyle->findLetterTemplate(letterText, true);
            if (templ == nullptr)
            {
                continue;
            }
            letterPos.y -= templ->getHeight();
            letterPos.y -= VERTICALLETTERSPACEFACTOR;
        }
    }
    if (letterPos.y < 0)
    {
        // 去掉最后多加的字符间隔
        double dist = letterPos.y + VERTICALLETTERSPACEFACTOR;
        return abs(dist);
    }
    else
    {
        return 0.0;
    }
}

void DmText::createTextHorizontal(const QString& text, DmTextStyle* pStyle)
{
    double widthFactor = m_data->getWidthFactor();
    ETextMode alignMode = m_data->getTextMode();
    constexpr double vSize = 1.0; // 所有文字块"A"基线以上不留白高度是1.0
    double width = 0.0;
    // 布满，对齐的特殊处理
    if (alignMode == ETextMode::kTextFit || alignMode == ETextMode::kTextAligned)
    {
        // 计算原始文字宽度
        width = getTextWidthHorizontal(text, pStyle, widthFactor);
        double trueWidth = width * m_data->getTextHeight(); // 前面的文字没有经过放缩，高度为1.0左右，乘文字高度才为真实文字宽度;
        // 按照宽度设置宽度系数
        DmVector vec = m_data->getAlignment() - m_data->getPosition();
        double dist = vec.magnitude();
        double scale = dist / trueWidth;
        // 布满
        if (alignMode == ETextMode::kTextFit)
        {
            double newWidthFactor = widthFactor * scale;
            createTextHorizontal(text, pStyle, newWidthFactor);
            m_data->setWidthFactor(newWidthFactor);
        }
        // 对齐
        else if (alignMode == ETextMode::kTextAligned)
        {
            double newHeight = m_data->getTextHeight() * scale;
            createTextHorizontal(text, pStyle, widthFactor);
            m_data->setTextHeight(newHeight);
        }
        m_data->setAngle(vec.angle());
        DmVector textSize = getWidthHeight();
        if (m_data->getUpsideDown() ^ m_data->getReverseDirection()) // 颠倒或反向有一个为true，则镜像
        {
            DmVector basePt(0.0, 0.0);
            mirrorChars(basePt, basePt + DmVector(1.0, 0.0));
        }
        // Scale:
        scaleChars(DmVector(0.0, 0.0), DmVector(m_data->getTextHeight() / vSize, m_data->getTextHeight() / vSize));
        // Update actual text size (before rotating, after scaling!):
        usedTextWidth = trueWidth;
        usedTextHeight = m_data->getTextHeight();
        // Rotate:
        if (std::abs(m_data->getAngle()) > DM_TOLERANCE)
        {
            rotateChars(DmVector(0.0, 0.0), m_data->getAngle());
        }
        moveChars(m_data->getPosition());
    }
    // 其他对齐方式：单遍建字，若对齐需要原始宽度则按旧宽度口径同步累计
    else
    {
        createTextHorizontal(text, pStyle, widthFactor);
        const bool needWidth =
            m_data->getTextHorzMode() == ETextHorzMode::kTextMid ||
            m_data->getTextHorzMode() == ETextHorzMode::kTextCenter ||
            m_data->getTextHorzMode() == ETextHorzMode::kTextRight;
        if (widthFactor == 1.0)
        {
            double letterSpace = HORIZONTALLETTERSPACEFACTOR * widthFactor;
            double totalWidth = 0.0;
            // 无空格差异时直接利用已生成的字符计算宽度（不含末尾间隔）
            if (!text.contains(QLatin1Char(' ')))
            {
                for (const auto& c : m_chars)
                {
                    if (c)
                    {
                        totalWidth += c->getWidth() + letterSpace;
                    }
                }
                width = totalWidth > 0.0 ? (totalWidth - letterSpace) : 0.0;
            }
            else
            {
                width = getTextWidthHorizontal(text, pStyle, widthFactor);
            }
        }
        else if (needWidth || !text.isEmpty())
        {
            width = getTextWidthHorizontal(text, pStyle, widthFactor);
        }
        double trueWidth = width * m_data->getTextHeight();
        DmVector textSize = getWidthHeight();
        DmVector offset(0.0, 0.0);
        switch (m_data->getTextVertMode())
        {
        case ETextVertMode::kTextTop:
            offset.move(DmVector(0.0, -vSize));
            break;
        case ETextVertMode::kTextVertMid:
            offset.move(DmVector(0.0, -textSize.y / 2.0));
            break;

        case ETextVertMode::kTextBottom:
            offset.move(DmVector(0.0, ONE_THIRD_Y));
            break;

        case ETextVertMode::kTextBase:
            offset.move(DmVector(0.0, 0.0));
            break;

        default:
            break;
        }

        // Horizontal Align:
        switch (m_data->getTextHorzMode())
        {
        case ETextHorzMode::kTextMid: // 中间
            offset.move(DmVector(-width / 2.0, 0.0));
            offset.move(DmVector(0.0, -textSize.y / 2.0)); // 中间的Y在此处理
            break;
        case ETextHorzMode::kTextCenter:
            offset.move(DmVector(-width / 2.0, 0.0));
            break;
        case ETextHorzMode::kTextRight:
            offset.move(DmVector(-width, 0.0));
            break;
        case ETextHorzMode::kTextLeft:
        default:
            break;
        }
        if (offset.x != 0.0 || offset.y != 0.0)
        {
            moveChars(offset);
        }
        DmVector pos = offset; // 待设置的位置点
        if (m_data->getUpsideDown())
        {
            mirrorChars(DmVector(0.0, 0.0), DmVector(1.0, 0.0));
            pos.mirror(DmVector(0.0, 0.0), DmVector(1.0, 0.0));
        }
        if (m_data->getReverseDirection())
        {
            mirrorChars(DmVector(0.0, 0.0), DmVector(0.0, 1.0));
            pos.mirror(DmVector(0.0, 0.0), DmVector(0.0, 1.0));
        }
        // Scale:
        DmVector scaleVec(m_data->getTextHeight() / vSize, m_data->getTextHeight() / vSize);
        scaleChars(DmVector(0.0, 0.0), scaleVec);
        pos.scale(DmVector(0.0, 0.0), scaleVec);
        // Update actual text size (before rotating, after scaling!):
        usedTextWidth = trueWidth;
        usedTextHeight = m_data->getTextHeight();
        // Rotate:
        if (std::abs(m_data->getAngle()) > DM_TOLERANCE)
        {
            rotateChars(DmVector(0.0, 0.0), m_data->getAngle());
            pos.rotate(DmVector(0.0, 0.0), m_data->getAngle());
        }
        // 左对齐的对齐点坐标全为0，文字位置由Position确定
        if (alignMode == ETextMode::kTextLeft)
        {
            moveChars(m_data->getPosition());
            m_data->setAlignment(DmVector(0.0, 0.0));
        }
        // 其他情况Position按对齐点确定
        else
        {
            moveChars(m_data->getAlignment());
            pos.move(m_data->getAlignment());
            m_data->setPosition(pos);
        }
    }
    calculateBorders();
}

void DmText::createTextHorizontal(const QString& text, DmTextStyle* pStyle, const double& widthFactor)
{
    DmVector letterPos = DmVector(0.0, 0.0);
    double space = HORIZONTALSPACEFACTOR * widthFactor;
    DmVector spaceVec(space, 0.0);
    double letterSpace = HORIZONTALLETTERSPACEFACTOR * widthFactor;

    const DmTypedId<DmLineType> lineTypeId = findContinuousLineTypeId(this);
    int i = 0;
    while (i < (int)text.length())
    {
        QChar ch = text.at(i);
        QString letterText(ch);
        handlePercentChar(ch, text, spaceVec, letterText, letterPos, i);
        // 生成字符
        if (letterText.trimmed() != "")
        {
            std::unique_ptr<DmChar> c = pStyle->findOrCreateLetter(letterText, widthFactor, true);
            if (!c)
            {
                continue;
            }
            c->move(letterPos);
            c->setColor(DmColor::byBlock());
            c->setLineWeight(DM::Width00);
            c->setLineTypeId(lineTypeId);
            double letterWidth = c->getWidth();
            addChar(std::move(c));
            letterPos.x += letterWidth;
            letterPos += DmVector(letterSpace, 0.0);
        }
    }
    calculateBorders();
}

double DmText::getTextWidthHorizontal(const QString& text, DmTextStyle* pStyle, const double& widthFactor)
{
    DmVector spaceVec(HORIZONTALSPACEFACTOR, 0.0);
    double letterSpace = HORIZONTALLETTERSPACEFACTOR * widthFactor;
    DmVector letterPos(0.0, 0.0);

    int i = 0;
    while (i < (int)text.length())
    {
        QChar ch = text.at(i);
        QString letterText(ch);
        handlePercentChar(ch, text, spaceVec, letterText, letterPos, i);
        // 直接查模板算宽度，避免创建并销毁临时 DmChar
        if (letterText.trimmed() != "")
        {
            DmCharTemplate* templ = pStyle->findLetterTemplate(letterText, true);
            if (templ == nullptr)
            {
                continue;
            }
            double letterWidth = templ->getWHFactor() * templ->getHeight() * widthFactor;
            letterPos.x += letterWidth;
            letterPos += DmVector(letterSpace, 0.0);
        }
    }
    if (letterPos.x > 0)
    {
        // 去掉最后多加的字符间隔
        double dist = letterPos.x - letterSpace;
        return dist;
    }
    else
    {
        return 0.0;
    }
}

void DmText::handlePercentChar(const QChar& ch, const QString& text, const DmVector& spaceVec, QString& letterText, DmVector& letterPos, int& currentIdx)
{
    if (ch == '%')
    {
        bool find = false;
        int k = currentIdx + 2;
        // 匹配特殊字符
        if (k < text.length())
        {
            QString tempStr = text.mid(currentIdx, 3);
            if (tempStr == "%%c" || tempStr == "%%C")
            {
                letterText = DIAMETER_UNICODE; // 直径，数值为unicode编号
                find = true;
            }
            else if (tempStr == "%%p" || tempStr == "%%P")
            {
                letterText = PLUSMINUS_UNICODE; // 正负号，数值为unicode编号
                find = true;
            }
            else if (tempStr == "%%d" || tempStr == "%%D")
            {
                letterText = DEGREE_UNICODE; // 度，数值为unicode编号
                find = true;
            }
            if (find)
            {
                currentIdx += 3;
            }
            else
            {
                // 匹配编码
                if (k < text.length() && text.at(currentIdx + 1) == '%' && text.at(currentIdx + 2).isDigit())
                {
                    // 可能要连续取字符
                    int numStartIdx = k;
                    for (; k < text.length(); k++)
                    {
                        QChar tempCh = text.at(k);
                        if (!tempCh.isDigit())
                        {
                            if (tempCh.unicode() == 0x20) // 丢弃一个空格
                            {
                                k++;
                            }
                            break;
                        }
                    }
                    if (k < text.length()) // 提前结束（后面有空格或非数字字符）
                    {
                        letterText = text.mid(currentIdx, k - currentIdx);
                        currentIdx = k;
                    }
                    else
                    {
                        // 直到结尾都是数字
                        letterText = text.mid(currentIdx);
                        currentIdx = text.length();
                    }
                }
                else
                {
                    // 无匹配，直接打印%字符
                    currentIdx++;
                }
            }
        }
        else
        {
            // 长度不够，直接打印%字符
            currentIdx++;
        }
    }
    else
    {
        currentIdx++;
        if (ch.unicode() == 0x20)
        {
            letterPos += spaceVec;
        }
    }
}

void DmText::saveStream(OutputStream& wrt) const
{
    DmEntity::saveStream(wrt);

    DmVector position = m_data->getPosition();
    double height = m_data->getTextHeight();
    double angle = m_data->getAngle();
    DmTextStyle* ts = m_data->getTextStyle();
    std::string style = ts ? ts->getName().toStdString() : std::string();
    int textHorzMode = (int)m_data->getTextHorzMode();
    int textVertMode = (int)m_data->getTextVertMode();
    bool isMirrorInX = m_data->getUpsideDown();
    bool isMirrorInY = m_data->getReverseDirection();
    double widthFactor = m_data->getWidthFactor();
    double oblique = m_data->getSlashAngle();
    DmVector alignment = m_data->getAlignment();
    std::string textString = m_data->getTextString().toStdString();

    wrt << (double)position.x << (double)position.y << (double)height << (double)angle << (std::string)style << (int)textHorzMode << (int)textVertMode << (bool)isMirrorInX << (bool)isMirrorInY << (double)widthFactor << (double)oblique << (double)alignment.x << (double)alignment.y << (std::string)textString;
}

void DmText::restoreStream(InputStream& rdr, const std::vector<PAIR>& revs)
{
    int fileRev = getRevisionId("DmText", revs);
    if (revId > fileRev)
    {
        DmEntity::restoreStream(rdr, revs);
        // 老文件格式
        restoreStreamWithRev(rdr, fileRev);
    }
    else
    {
        restoreStream(rdr);
    }
}

void DmText::restoreStreamWithRev(InputStream& rdr, int rev)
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

void DmText::restoreStream(InputStream& rdr)
{
    DmEntity::restoreStream(rdr);

    DmVector position(true);
    double height = 0.0;
    double angle = 0.0;
    std::string style;
    int textHorzMode = 0;
    int textVertMode = 0;
    bool isMirrorInX = false;
    bool isMirrorInY = false;
    double widthFactor = 1.0;
    double oblique = 0.0;
    DmVector alignment(true);
    std::string textString;

    rdr >> (double&)position.x >> (double&)position.y >> (double&)height >> (double&)angle >> (std::string&)style >> (int&)textHorzMode >> (int&)textVertMode >> (bool&)isMirrorInX >> (bool&)isMirrorInY >> (double&)widthFactor >> (double&)oblique >> (double&)alignment.x >> (double&)alignment.y >> (std::string&)textString;

    DmTextStyleTable* textStyleTable = getDocument()->getTextStyleTable();
    DmTextStyle* pStyle = textStyleTable->find(QString::fromStdString(style));
    m_data.reset(new TextData());
    m_data->setPosition(position);
    m_data->setTextHeight(height);
    m_data->setAngle(angle);
    m_data->setTextStyle(pStyle);
    m_data->setTextHorzMode((ETextHorzMode)textHorzMode);
    m_data->setTextVertMode((ETextVertMode)textVertMode);
    m_data->setUpsideDown(isMirrorInX);
    m_data->setReverseDirection(isMirrorInY);
    m_data->setWidthFactor(widthFactor);
    m_data->setSlashAngle(oblique);
    m_data->setAlignment(alignment);
    m_data->setTextString(QString::fromStdString(textString));
    update();
}

void DmText::worldDraw(IGiWorldDraw& wd) const
{
    std::vector<const DmChar*> rawChars;
    rawChars.reserve(m_chars.size());
    for (const auto& c : m_chars)
    {
        rawChars.push_back(c.get());
    }
    DmChar::drawChars(wd, rawChars);
}
