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

/// @file MTextEditor.cpp
/// @brief 无控件多行文字主画布就地编辑器核心实现

#include "MTextEditor.h"
#include "GeInterop.h"

#include <algorithm>
#include <cmath>

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QImage>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QRect>
#include <QSvgRenderer>
#include <QTimer>

#include "DmChar.h"
#include "DmCharTemplate.h"
#include "DmColor.h"
#include "DmEntityGroup.h"
#include "DmFont.h"
#include "DmFontList.h"
#include "DmMText.h"
#include "DmMTextLine.h"
#include "DmMTextParagraph.h"
#include "DmSolid.h"
#include "GuiOverlayPrimitive.h"
#include "IDocumentView.h"
#include "MTextEditCmd.h"
#include "MTextEditContext.h"
#include "TextConsts.h"
#include "UIDialogRunner.h"

namespace
{
constexpr int kBlinkIntervalMs = 500;
constexpr double kEdgeTolerancePx = 10.0;
constexpr double kEdgeClampRatio = 0.25;
constexpr double kEdgeEpsilon = 1e-5;
constexpr double kResizeEpsilon = 1e-9;

const QColor kBackgroundColor(100, 100, 100, 80);
const QColor kBorderColor(210, 210, 210, 200);
const QColor kSelectionColor(121, 144, 169, 100);
const QColor kCursorColor(255, 255, 255, 255);
}  // namespace

MTextEditor::MTextEditor(DmMText* mtext, IDocumentView* view, MTextEditContext* context, QObject* parent)
    : QObject(parent)
    , m_pView(view)
    , m_pMText(mtext)
    , m_pContext(context)
    , m_matchCursor(createSvgCursor(QStringLiteral(":/ribbon/cursor_style/text_match.svg"), QSize(32, 32), QPoint(8, 8)))
{
    if (m_pContext)
    {
        connect(m_pContext, &MTextEditContext::uiStyleChanged, this, &MTextEditor::slotTextStyleChanged);
        connect(m_pContext, &MTextEditContext::uiFontFamilyChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiColorChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiCharHeightChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiBoldChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiItalicChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiStrikethroughChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiUnderlineChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiOverlineChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiJustificationChanged, this, &MTextEditor::slotJustificationChanged);
        connect(m_pContext, &MTextEditContext::uiParaAlignmentChanged, this, &MTextEditor::slotParaAlignmentChanged);
        connect(m_pContext, &MTextEditContext::uiObliqueChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiWidthFactorChanged, this, &MTextEditor::slotFormatChanged);
        connect(m_pContext, &MTextEditContext::uiSymbolActivated, this, &MTextEditor::slotAddSymbol);
        connect(m_pContext, &MTextEditContext::uiMatching, this, &MTextEditor::slotMatch);
        connect(m_pContext, &MTextEditContext::uiUndo, this, &MTextEditor::slotUndo);
        connect(m_pContext, &MTextEditContext::uiRedo, this, &MTextEditor::slotRedo);
    }

    connect(&m_cmdManager, &MTextEditCmdManager::cmdChanged, this, &MTextEditor::slotCmdChanged);

    m_timer = std::make_unique<QTimer>(this);
    m_timer->setInterval(kBlinkIntervalMs);
    connect(m_timer.get(), &QTimer::timeout, this, &MTextEditor::slotTimerTrigger);

    if (m_pView)
    {
        if (QObject* viewObj = m_pView->asQObject())
        {
            if (viewObj->metaObject()->indexOfSignal("viewChanged()") >= 0)
            {
                connect(viewObj, SIGNAL(viewChanged()), this, SLOT(refreshViewOverlays()));
            }
        }
    }
}

MTextEditor::~MTextEditor()
{
    detach();
}

void MTextEditor::detach()
{
    if (m_timer)
    {
        m_timer->stop();
    }
    if (m_pView)
    {
        if (QObject* viewObj = m_pView->asQObject())
        {
            disconnect(viewObj, nullptr, this, nullptr);
        }
        m_pView->clearToolOverlays();
    }
    if (m_pContext)
    {
        disconnect(m_pContext, nullptr, this, nullptr);
    }
    disconnect(&m_cmdManager, nullptr, this, nullptr);

    // 必须在 m_pMText 析构或 update() 重建段落之前释放内部命令栈
    m_cmdManager.clearRedo();
    m_cmdManager.clearUndo();

    m_selectRects.clear();
    m_matchContext.reset();
    m_cursorVisible = false;
    m_pMText = nullptr;
    m_pView = nullptr;
    m_pContext = nullptr;
    m_cursorPreChar = nullptr;
    m_cursorPostChar = nullptr;
    m_selectBeginPreChar = nullptr;
    m_selectBeginPostChar = nullptr;
    m_selectEndPreChar = nullptr;
    m_selectEndPostChar = nullptr;
}

QCursor MTextEditor::createSvgCursor(const QString& svgPath, const QSize& size, const QPoint& hotSpot)
{
    QSvgRenderer renderer(svgPath);
    if (!renderer.isValid())
    {
        return QCursor(Qt::ArrowCursor);
    }

    QImage image(size, QImage::Format_ARGB32);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    renderer.render(&painter, image.rect());
    painter.end();

    return QCursor(QPixmap::fromImage(image), hotSpot.x(), hotSpot.y());
}

void MTextEditor::setCornersForNew(const DmVector& leftTop, const DmVector& rightBottom)
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    normalizeCorners(leftTop, rightBottom);
    m_pMText->init(toGePoint3d(m_leftTop), m_rightBottom.x - m_leftTop.x, m_leftTop.y - m_rightBottom.y,
                   m_pContext->getCurCharHeight());
    notifyTextModified();
    setEditCursorPos(m_leftTop, true);
}

void MTextEditor::setCornersForModify(const DmVector& leftTop, const DmVector& rightBottom, const DmVector& clickPt)
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    normalizeCorners(leftTop, rightBottom);
    if (clickPt.valid)
    {
        setEditCursorPos(clickPt, true);
    }
    else
    {
        setEditCursorPos(true);
    }
}

MTextEditor::Position MTextEditor::hitTestPosition(const DmVector& worldPos) const
{
    if (!worldPos.valid)
    {
        return Position::Outside;
    }
    const double left = m_leftTop.x;
    const double right = m_rightBottom.x;
    const double top = m_leftTop.y;
    const double bottom = m_rightBottom.y;

    const double unitsPerPixel = currentUnitsPerPixel();
    const double borderOut = kEdgeTolerancePx * unitsPerPixel;
    const double borderInX = std::min(borderOut, std::max(0.0, (right - left) * kEdgeClampRatio));
    const double borderInY = std::min(borderOut, std::max(0.0, (top - bottom) * kEdgeClampRatio));

    const bool nearRight = (worldPos.x >= right - borderInX) && (worldPos.x <= right + borderOut);
    const bool nearBottom = (worldPos.y >= bottom - borderOut) && (worldPos.y <= bottom + borderInY);
    const bool inVertSpan = (worldPos.y >= bottom - borderOut) && (worldPos.y <= top);
    const bool inHorzSpan = (worldPos.x >= left) && (worldPos.x <= right + borderOut);

    if (nearRight && nearBottom)
    {
        return Position::BottomRight;
    }
    if (nearRight && inVertSpan)
    {
        return Position::Right;
    }
    if (nearBottom && inHorzSpan)
    {
        return Position::Bottom;
    }
    if (worldPos.x >= left && worldPos.x <= right && worldPos.y >= bottom && worldPos.y <= top)
    {
        return Position::Inside;
    }
    return Position::Outside;
}

MTextEditor::Status MTextEditor::getStatus() const
{
    return m_curStatus;
}

DmVector MTextEditor::getLeftTop() const
{
    return m_leftTop;
}

DmVector MTextEditor::getRightBottom() const
{
    return m_rightBottom;
}

DmVector MTextEditor::getCursorPos() const
{
    return m_currentCursorPos;
}

bool MTextEditor::isCursorVisible() const
{
    return m_cursorVisible;
}

bool MTextEditor::isMatching() const
{
    return m_matchContext != nullptr;
}

bool MTextEditor::hasSelectedChar() const
{
    return !m_selectRects.empty();
}

const std::vector<std::pair<DmVector, DmVector>>& MTextEditor::selectionRects() const
{
    return m_selectRects;
}

void MTextEditor::getSelectionBounds(DmChar*& beginPre, DmChar*& beginPost,
                                     DmChar*& endPre, DmChar*& endPost) const
{
    beginPre = m_selectBeginPreChar;
    beginPost = m_selectBeginPostChar;
    endPre = m_selectEndPreChar;
    endPost = m_selectEndPostChar;
}

void MTextEditor::setSelectionBounds(DmChar* beginPre, DmChar* beginPost,
                                     DmChar* endPre, DmChar* endPost)
{
    m_selectBeginPreChar = beginPre;
    m_selectBeginPostChar = beginPost;
    m_selectEndPreChar = endPre;
    m_selectEndPostChar = endPost;
}

void MTextEditor::setRightBottom(const DmVector& rightBottom)
{
    m_rightBottom = rightBottom;
}

void MTextEditor::onBoundsChanged()
{
    rebuildOverlays();
}

void MTextEditor::refreshViewOverlays()
{
    if (!m_pMText || !m_pView)
    {
        return;
    }
    rebuildOverlays();
}

void MTextEditor::toggleCursorBlink()
{
    if (!m_pMText || !m_pContext || !m_pView)
    {
        return;
    }
    if (hasSelectedChar())
    {
        m_cursorVisible = false;
        rebuildOverlays();
        return;
    }
    m_cursorVisible = !m_cursorVisible;
    rebuildOverlays();
}

bool MTextEditor::handleMousePress(const DmVector& worldPos, Qt::MouseButton button)
{
    if (!m_pMText || !m_pContext || button != Qt::LeftButton)
    {
        return false;
    }
    const Position pos = hitTestPosition(worldPos);
    if (pos == Position::Outside)
    {
        return false;
    }
    if (pos == Position::Inside)
    {
        removeSelectCover();
        setEditCursorPos(worldPos, false);
        setSelectBegin();
        setSelectEnd();
        m_curStatus = Status::Selecting;
    }
    else
    {
        m_resizeStartRightBottom = m_rightBottom;
        m_resizeStartWidth = m_pMText->getWidth();
        m_resizeStartHeight = m_pMText->getHeight();
        m_curStatus = Status::Resizing;
        m_lastPos = pos;
    }
    return true;
}

bool MTextEditor::handleMouseMove(const DmVector& worldPos)
{
    if (!m_pMText || !m_pContext)
    {
        return false;
    }
    if (m_curStatus == Status::Normal)
    {
        const Position pos = hitTestPosition(worldPos);
        setCursorByPosition(pos);
        return pos != Position::Outside;
    }
    if (m_curStatus == Status::Resizing)
    {
        resizing(worldPos);
        return true;
    }
    if (m_curStatus == Status::Selecting)
    {
        selecting(worldPos);
        return true;
    }
    return false;
}

bool MTextEditor::handleMouseRelease(const DmVector& worldPos, Qt::MouseButton button)
{
    if (!m_pMText || !m_pContext || button != Qt::LeftButton)
    {
        return false;
    }
    if (m_curStatus == Status::Resizing)
    {
        m_curStatus = Status::Normal;
        const DmVector finalRightBottom = m_rightBottom;
        if (finalRightBottom.distanceTo(m_resizeStartRightBottom) > kResizeEpsilon)
        {
            const double finalWidth = finalRightBottom.x - m_leftTop.x;
            const double finalHeight = m_leftTop.y - finalRightBottom.y;

            m_cmdManager.start("Resize edit box");
            // 先回到拖拽起点，确保命令执行与撤销状态严格对称
            m_rightBottom = m_resizeStartRightBottom;
            m_pMText->setWidth(m_resizeStartWidth);
            m_pMText->setHeight(m_resizeStartHeight);
            m_cmdManager.addAndExecuteCmd(new MTextEdit_ResizeCmd(this, m_resizeStartRightBottom, finalRightBottom));
            if (std::abs(finalWidth - m_resizeStartWidth) > kResizeEpsilon)
            {
                m_cmdManager.addAndExecuteCmd(
                    new EntitySetParaCmd2<DmMText, double, const double>(
                        &DmMText::setWidth, m_pMText, finalWidth, m_resizeStartWidth));
            }
            if (std::abs(finalHeight - m_resizeStartHeight) > kResizeEpsilon)
            {
                m_cmdManager.addAndExecuteCmd(
                    new EntitySetParaCmd2<DmMText, double, const double>(
                        &DmMText::setHeight, m_pMText, finalHeight, m_resizeStartHeight));
            }
            m_pMText->updateTextPosition();
            notifyTextModified();
            updateSelectRects();
            updateCursorGeometryAndContext(false);
            rebuildOverlays();
            m_cmdManager.done();
        }
        setCursorByPosition(hitTestPosition(worldPos));
        return true;
    }
    if (m_curStatus == Status::Selecting)
    {
        if (isMatching() && hasSelectedChar())
        {
            m_cmdManager.start("Match text format");
            matchSelectedChars(m_matchContext.get());
            m_pMText->updateTextPosition();
            notifyTextModified();
            m_cmdManager.done();
        }
        if (!hasSelectedChar())
        {
            removeSelectCover();
        }
        drawCursorOrCoverBySelectStateImmediately();
        m_curStatus = Status::Normal;
        setCursorByPosition(hitTestPosition(worldPos));
        return true;
    }
    return false;
}

bool MTextEditor::handleKeyPress(QKeyEvent* e)
{
    if (!e || !m_pMText || !m_pContext)
    {
        return false;
    }

    bool handled = true;
    if (e->matches(QKeySequence::Cut))
    {
        keyPressEvent_Cut();
    }
    else if (e->matches(QKeySequence::Paste))
    {
        keyPressEvent_Paste();
    }
    else if (e->matches(QKeySequence::Copy))
    {
        keyPressEvent_Copy();
    }
    else if (e->matches(QKeySequence::Redo))
    {
        keyPressEvent_Redo();
    }
    else if (e->matches(QKeySequence::Undo))
    {
        keyPressEvent_Undo();
    }
    else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
    {
        keyPressEvent_Enter();
    }
    else if (e->key() == Qt::Key_Left)
    {
        keyPressEvent_Left();
    }
    else if (e->key() == Qt::Key_Right)
    {
        keyPressEvent_Right();
    }
    else if (e->key() == Qt::Key_Down)
    {
        keyPressEvent_Down();
    }
    else if (e->key() == Qt::Key_Up)
    {
        keyPressEvent_Up();
    }
    else if (e->key() == Qt::Key_Delete)
    {
        keyPressEvent_Delete();
    }
    else if (e->key() == Qt::Key_Backspace)
    {
        keyPressEvent_Backspace();
    }
    else if (e->key() == Qt::Key_Escape)
    {
        keyPressEvent_Escape();
    }
    else
    {
        const QString text = e->text();
        const bool allowedMods = !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))
                                 || (e->modifiers() & Qt::AltModifier);
        if (!text.isEmpty() && allowedMods && (text == QLatin1String("\t") || text.at(0).isPrint()))
        {
            insertTextAtCursor(text);
        }
        else
        {
            handled = false;
        }
    }

    if (handled)
    {
        e->accept();
    }
    else
    {
        e->ignore();
    }
    return handled;
}

bool MTextEditor::handleInputMethodEvent(QInputMethodEvent* e)
{
    if (!e || !m_pMText || !m_pContext)
    {
        return false;
    }
    const QString commitStr = e->commitString();
    if (!commitStr.isEmpty())
    {
        insertTextAtCursor(commitStr);
        e->accept();
        return true;
    }
    if (!e->preeditString().isEmpty())
    {
        e->accept();
        return true;
    }
    e->ignore();
    return false;
}

QVariant MTextEditor::handleInputMethodQuery(Qt::InputMethodQuery query) const
{
    if (query == Qt::ImEnabled)
    {
        return m_pMText != nullptr && m_pContext != nullptr;
    }
    if (query == Qt::ImCursorRectangle)
    {
        if (!m_pMText || !m_pContext || !m_pView)
        {
            return QVariant();
        }
        const auto [cursorBottom, cursorTop] = computeCursorSegment();
        const DmVector guiBottom = toDmVector(m_pView->toGui(toGePoint3d(cursorBottom)));
        const DmVector guiTop = toDmVector(m_pView->toGui(toGePoint3d(cursorTop)));
        const double topY = std::min(guiTop.y, guiBottom.y);
        const double bottomY = std::max(guiTop.y, guiBottom.y);
        const int x = static_cast<int>(std::lround(guiTop.x));
        const int y = static_cast<int>(std::lround(topY));
        const int h = std::max(1, static_cast<int>(std::lround(bottomY - topY)));
        return QRect(x, y, 1, h);
    }
    return QVariant();
}

void MTextEditor::insertTextAtCursor(const QString& str)
{
    if (!m_pMText || !m_pContext || str.isEmpty())
    {
        return;
    }
    m_cmdManager.start((QStringLiteral("insert string: ") + str).toStdString());
    if (hasSelectedChar())
    {
        deleteSelected();
    }
    else
    {
        locateChar();
    }

    std::vector<std::unique_ptr<DmChar>> insertChars;
    for (const QChar ch : str)
    {
        QString charStr(ch);
        if (auto c = createChar(charStr))
        {
            insertChars.emplace_back(std::move(c));
        }
    }

    DmChar* lastC = nullptr;
    if (!insertChars.empty())
    {
        DmMTextParagraph* para = m_pMText->getParagraph(m_cursorPreChar, m_cursorPostChar);
        if (para)
        {
            int idx = 0;
            para->locateCharIndex(m_cursorPreChar, m_cursorPostChar, idx);
            lastC = insertChars.back().get();
            auto* addCharsCmd = new MTextEdit_AddCharsCmd(m_pMText, para, std::move(insertChars), idx);
            m_cmdManager.addAndExecuteCmd(addCharsCmd);
        }
        else
        {
            insertChars.clear();
        }
    }

    m_pMText->updateTextPosition();

    if (lastC)
    {
        const double nominalHeight = lastC->getNominalHeight();
        m_currentCursorPos = toDmVector(lastC->getPosition()) + DmVector(lastC->getWidth() + nominalHeight * CHARGAPFACTOR, 0.0);
        locateChar(true);
        updateCursorGeometryAndContext(false);
    }

    setSelectBeginEndToNull(false);
    setSelectBeginEndToNull(true);
    m_selectRects.clear();
    drawEditCursorImmediately(true);
    increaseHeightIfNotEnough();
    notifyTextModified();
    m_cmdManager.done();
}

double MTextEditor::currentUnitsPerPixel() const
{
    if (m_pView)
    {
        const double factor = m_pView->getFactor().x;
        if (factor > 0.0)
        {
            return factor;
        }
    }
    return 1.0;
}

void MTextEditor::normalizeCorners(const DmVector& leftTop, const DmVector& rightBottom)
{
    m_leftTop = DmVector(std::min(leftTop.x, rightBottom.x), std::max(leftTop.y, rightBottom.y));
    m_rightBottom = DmVector(std::max(leftTop.x, rightBottom.x), std::min(leftTop.y, rightBottom.y));
}

std::pair<DmVector, DmVector> MTextEditor::computeCursorSegment() const
{
    const double height = m_pContext ? m_pContext->getCurCharHeight() : 0.0;
    const double unitsPerPixel = currentUnitsPerPixel();
    DmVector cursorPos = m_currentCursorPos;
    if (std::abs(m_leftTop.x - cursorPos.x) < kEdgeEpsilon)
    {
        cursorPos.x = m_leftTop.x + unitsPerPixel;
    }
    else if (std::abs(m_rightBottom.x - cursorPos.x) < kEdgeEpsilon)
    {
        cursorPos.x = m_rightBottom.x - unitsPerPixel;
    }
    return {cursorPos + DmVector(0.0, -height / 3.0), cursorPos + DmVector(0.0, height)};
}

void MTextEditor::rebuildOverlays()
{
    if (!m_pView)
    {
        return;
    }

    std::vector<GuiOverlayItem> items;
    items.reserve(6 + m_selectRects.size());

    // 底层半透明底板（位于文字下方）
    items.push_back(GuiOverlayItem{
        GuiOverlayLayer::Underlay,
        GuiOverlayKind::FillRect,
        toGePoint3d(DmVector(m_leftTop.x, m_rightBottom.y)),
        toGePoint3d(DmVector(m_rightBottom.x, m_leftTop.y)),
        kBackgroundColor,
        1.0,
        false
    });

    // 1px 细边框（上、右、下、左）
    const DmVector topRight(m_rightBottom.x, m_leftTop.y);
    const DmVector bottomLeft(m_leftTop.x, m_rightBottom.y);
    items.push_back(GuiOverlayItem{GuiOverlayLayer::Overlay, GuiOverlayKind::Line, toGePoint3d(m_leftTop), toGePoint3d(topRight), kBorderColor, 1.0, false});
    items.push_back(GuiOverlayItem{GuiOverlayLayer::Overlay, GuiOverlayKind::Line, toGePoint3d(topRight), toGePoint3d(m_rightBottom), kBorderColor, 1.0, false});
    items.push_back(GuiOverlayItem{GuiOverlayLayer::Overlay, GuiOverlayKind::Line, toGePoint3d(m_rightBottom), toGePoint3d(bottomLeft), kBorderColor, 1.0, false});
    items.push_back(GuiOverlayItem{GuiOverlayLayer::Overlay, GuiOverlayKind::Line, toGePoint3d(bottomLeft), toGePoint3d(m_leftTop), kBorderColor, 1.0, false});

    // 半透明选区遮罩（位于文字上方）
    for (const auto& rect : m_selectRects)
    {
        items.push_back(GuiOverlayItem{
            GuiOverlayLayer::Overlay,
            GuiOverlayKind::FillRect,
            toGePoint3d(rect.first),
            toGePoint3d(rect.second),
            kSelectionColor,
            1.0,
            false
        });
    }

    // 1px 白色闪烁光标（存在选区时隐藏）
    if (m_cursorVisible && !hasSelectedChar() && m_pContext)
    {
        const auto [cursorBottom, cursorTop] = computeCursorSegment();
        items.push_back(GuiOverlayItem{
            GuiOverlayLayer::Overlay,
            GuiOverlayKind::Line,
            toGePoint3d(cursorBottom),
            toGePoint3d(cursorTop),
            kCursorColor,
            1.0,
            false
        });
    }

    m_pView->setToolOverlays(std::move(items));
}

void MTextEditor::notifyTextModified()
{
    if (!m_pView)
    {
        return;
    }
    m_pView->specifyPreviewModified();
    m_pView->redraw();
}

void MTextEditor::updateSelectRects()
{
    m_selectRects.clear();
    if (!m_pMText)
    {
        return;
    }
    std::unique_ptr<DmEntityGroup> cover(
        m_pMText->getSelectedCover(m_selectBeginPreChar, m_selectBeginPostChar,
                                   m_selectEndPreChar, m_selectEndPostChar));
    if (!cover)
    {
        return;
    }
    for (DmEntity* ent : *cover)
    {
        auto* solid = dynamic_cast<DmSolid*>(ent);
        if (!solid || solid->getData().getCornerSize() < 4)
        {
            continue;
        }
        // getSelectedCoverOfLine 顺序：0 左上、1 右上、2 右下、3 左下
        m_selectRects.emplace_back(toDmVector(solid->getCorner(3)), toDmVector(solid->getCorner(1)));
    }
}

void MTextEditor::updateCursorGeometryAndContext(bool updateToOption)
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    if (m_cursorPreChar == nullptr && m_cursorPostChar == nullptr)
    {
        DmMTextParagraph* lastPara = m_pMText->paraAt(m_pMText->size() - 1);
        if (lastPara)
        {
            const DmVector startPos = toDmVector(lastPara->getStartPosition());
            const double height = m_pContext->getCurCharHeight();
            m_currentCursorPos = startPos + DmVector(0.0, -height);
        }
    }
    else
    {
        DmChar* theChar = nullptr;
        if (m_cursorPreChar != nullptr)
        {
            theChar = m_cursorPreChar;
            const double nominalHeight = theChar->getNominalHeight();
            m_currentCursorPos = toDmVector(theChar->getPosition())
                                 + DmVector(theChar->getWidth() + nominalHeight * CHARGAPFACTOR, 0.0);
        }
        else
        {
            theChar = m_cursorPostChar;
            const double nominalHeight = theChar->getNominalHeight();
            m_currentCursorPos = toDmVector(theChar->getPosition()) - DmVector(nominalHeight * CHARGAPFACTOR, 0.0);
        }
        if (updateToOption)
        {
            updateCharFormatToContext(theChar);
        }
    }

    if (updateToOption)
    {
        m_pContext->emitDmToOption();
    }
}

void MTextEditor::updateCharFormatToContext(const DmChar* theChar)
{
    if (!theChar || !m_pContext || !m_pMText)
    {
        return;
    }
    const double nominalHeight = theChar->getNominalHeight();
    auto* para = theChar->ownerParagraph();
    DmCharTemplate* charTempl = theChar->getCharTemplate();
    bool isBold = false;
    bool isItalic = false;
    DmCharTemplateList* templList = charTempl->getOwner();
    DmFont* f = templList->getFont();
    const QString fontFamilyName = DMFONTLIST->getFontFamilyName(f, isBold, isItalic);

    m_pContext->setCurFontFamilyName(fontFamilyName);
    m_pContext->setIsBold(theChar->isBold());
    m_pContext->setIsItalic(theChar->isItalic());
    m_pContext->setHasOverline(theChar->getOverline() != nullptr);
    m_pContext->setHasUnderline(theChar->getUnderline() != nullptr);
    m_pContext->setHasStrikethrough(theChar->getStrikethrough() != nullptr);
    m_pContext->setCurCharHeight(nominalHeight);
    m_pContext->setCurColor(theChar->color());
    m_pContext->setOblique(theChar->getSlashAngle());
    m_pContext->setWidthFactor(theChar->getWidthFactor());
    m_pContext->setParaAlignment(para->getAlignment());
    m_pContext->setJustification(m_pMText->getJustification());
}

void MTextEditor::setCursorByPosition(Position pos)
{
    if (!m_pView)
    {
        return;
    }
    if (pos == Position::Bottom)
    {
        m_pView->setCursor(Qt::SizeVerCursor);
    }
    else if (pos == Position::Right)
    {
        m_pView->setCursor(Qt::SizeHorCursor);
    }
    else if (pos == Position::BottomRight)
    {
        m_pView->setCursor(Qt::SizeFDiagCursor);
    }
    else if (pos == Position::Inside)
    {
        m_pView->setCursor(isMatching() ? m_matchCursor : QCursor(Qt::IBeamCursor));
    }
    else
    {
        m_pView->setCursor(Qt::ArrowCursor);
    }
}

std::unique_ptr<DmChar> MTextEditor::createChar(QString& charStr)
{
    const double height = m_pContext->getCurCharHeight();
    const DmTextStyle* style = m_pContext->getCurTextStyle();
    const DmColor color = m_pContext->getCurColor();
    const QString fontName = m_pContext->getCurFontFamilyName();
    const bool isBold = m_pContext->getIsBold();
    const bool isItalic = m_pContext->getIsItalic();
    const double widthFactor = m_pContext->getWidthFactor();
    const double slashAngle = m_pContext->getOblique();
    const bool hasUnderline = m_pContext->getHasUnderline();
    const bool hasStrikethrough = m_pContext->getHasStrikethrough();
    const bool hasOverline = m_pContext->getHasOverline();
    return DmMText::createChar(charStr, style, color, height, widthFactor, slashAngle, fontName,
                               isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
}

std::unique_ptr<DmChar> MTextEditor::createChar(QString& charStr, const DmChar* preChar, const DmChar* postChar)
{
    const DmChar* theChar = preChar ? preChar : postChar;
    if (!theChar)
    {
        return createChar(charStr);
    }
    const double height = theChar->getHeight();
    const DmTextStyle* style = m_pContext->getCurTextStyle();
    const DmColor color = theChar->color();
    const QString fontName = m_pContext->getCurFontFamilyName();
    const bool isBold = theChar->isBold();
    const bool isItalic = theChar->isItalic();
    const double widthFactor = theChar->getWidthFactor();
    const double slashAngle = theChar->getSlashAngle();
    const bool hasUnderline = theChar->hasUnderline();
    const bool hasStrikethrough = theChar->hasStrikethrough();
    const bool hasOverline = theChar->hasOverline();
    return DmMText::createChar(charStr, style, color, height, widthFactor, slashAngle, fontName,
                               isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
}

DmVector MTextEditor::getCursorCenter() const
{
    const double height = m_pContext ? m_pContext->getCurCharHeight() : 0.0;
    return DmVector(m_currentCursorPos.x, m_currentCursorPos.y + height / 2.0);
}

void MTextEditor::locateChar(bool needUndo)
{
    if (!m_pMText)
    {
        return;
    }
    const DmVector cursorCenter = getCursorCenter();
    if (needUndo)
    {
        DmChar* tempPreChar = nullptr;
        DmChar* tempPostChar = nullptr;
        m_pMText->locateChar(toGePoint3d(cursorCenter), true, tempPreChar, tempPostChar);
        m_cmdManager.addAndExecuteCmd(
            new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, tempPreChar, m_cursorPreChar));
        m_cmdManager.addAndExecuteCmd(
            new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, tempPostChar, m_cursorPostChar));
    }
    else
    {
        m_pMText->locateChar(toGePoint3d(cursorCenter), true, m_cursorPreChar, m_cursorPostChar);
    }
}

void MTextEditor::setEditCursorPos(const DmVector& worldPos, bool init)
{
    if (!m_pMText)
    {
        return;
    }
    DmChar* tempPreChar = nullptr;
    DmChar* tempPostChar = nullptr;
    m_pMText->locateChar(toGePoint3d(worldPos), true, tempPreChar, tempPostChar);
    if (init)
    {
        m_cursorPreChar = tempPreChar;
        m_cursorPostChar = tempPostChar;
        setEditCursorPos(true);
    }
    else
    {
        const bool changed = (tempPreChar != m_cursorPreChar || tempPostChar != m_cursorPostChar);
        m_cursorPreChar = tempPreChar;
        m_cursorPostChar = tempPostChar;
        setEditCursorPos(changed);
    }
}

void MTextEditor::setEditCursorPos(bool updateToOption)
{
    updateCursorGeometryAndContext(updateToOption);
    drawEditCursorImmediately(true);
}

void MTextEditor::setSelectBegin()
{
    m_selectBeginPreChar = m_cursorPreChar;
    m_selectBeginPostChar = m_cursorPostChar;
}

void MTextEditor::setSelectEnd()
{
    m_selectEndPreChar = m_cursorPreChar;
    m_selectEndPostChar = m_cursorPostChar;
}

void MTextEditor::setSelectBeginEndToNull(bool needUndo)
{
    if (needUndo)
    {
        m_cmdManager.addAndExecuteCmd(new MTextEdit_SetSelectBeginEndToNull_Cmd(m_pMText, this));
    }
    else
    {
        m_selectBeginPreChar = nullptr;
        m_selectBeginPostChar = nullptr;
        m_selectEndPreChar = nullptr;
        m_selectEndPostChar = nullptr;
    }
}

void MTextEditor::increaseHeightIfNotEnough()
{
    if (!m_pMText)
    {
        return;
    }
    const double defineHeight = m_pMText->getDataConstPtr()->getDefineHeight();
    const double minHeight = m_pMText->calculateHeight();
    if (defineHeight < minHeight)
    {
        const DmVector newRightBottom(m_rightBottom.x, m_leftTop.y - minHeight);
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ResizeCmd(this, newRightBottom));

        const double originHeight = m_pMText->getHeight();
        m_cmdManager.addAndExecuteCmd(
            new EntitySetParaCmd2<DmMText, double, const double>(&DmMText::setHeight, m_pMText, minHeight, originHeight));
    }
}

void MTextEditor::drawEditCursorImmediately(bool draw)
{
    if (m_timer)
    {
        m_timer->stop();
    }
    if (draw && !hasSelectedChar())
    {
        m_cursorVisible = true;
        rebuildOverlays();
        if (m_timer)
        {
            m_timer->start();
        }
    }
    else
    {
        m_cursorVisible = false;
        rebuildOverlays();
    }
}

void MTextEditor::drawSelectCoverImmediately()
{
    updateSelectRects();
    if (!m_selectRects.empty())
    {
        removeEditCursor(true);
    }
    // 无论选区是否退回零宽，均无条件刷新叠层以立即清除旧遮罩
    rebuildOverlays();
}

void MTextEditor::drawCursorOrCoverBySelectStateImmediately()
{
    if (hasSelectedChar())
    {
        drawSelectCoverImmediately();
    }
    else
    {
        setEditCursorPos(false);
    }
}

void MTextEditor::removeEditCursor(bool stopTimer)
{
    if (stopTimer && m_timer)
    {
        m_timer->stop();
    }
    m_cursorVisible = false;
}

void MTextEditor::removeSelectCover()
{
    m_selectRects.clear();
    m_selectBeginPreChar = nullptr;
    m_selectBeginPostChar = nullptr;
    m_selectEndPreChar = nullptr;
    m_selectEndPostChar = nullptr;
}

void MTextEditor::resizing(const DmVector& worldPos)
{
    if (!m_pMText)
    {
        return;
    }
    const double minSize = std::max(1e-3, currentUnitsPerPixel());
    DmVector newRightBottom = m_rightBottom;
    if (m_lastPos == Position::Bottom || m_lastPos == Position::BottomRight)
    {
        newRightBottom.y = std::min(worldPos.y, m_leftTop.y - minSize);
    }
    if (m_lastPos == Position::Right || m_lastPos == Position::BottomRight)
    {
        newRightBottom.x = std::max(worldPos.x, m_leftTop.x + minSize);
    }
    m_rightBottom = newRightBottom;
    m_pMText->setWidth(m_rightBottom.x - m_leftTop.x);
    m_pMText->setHeight(m_leftTop.y - m_rightBottom.y);
    m_pMText->updateTextPosition();
    notifyTextModified();
    if (hasSelectedChar())
    {
        updateSelectRects();
        updateCursorGeometryAndContext(false);
        rebuildOverlays();
    }
    else
    {
        setEditCursorPos(false);
    }
}

void MTextEditor::selecting(const DmVector& worldPos)
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    DmChar* preChar = nullptr;
    DmChar* postChar = nullptr;
    m_pMText->locateChar(toGePoint3d(worldPos), true, preChar, postChar, true);
    m_selectEndPreChar = preChar;
    m_selectEndPostChar = postChar;

    drawSelectCoverImmediately();
    if (!hasSelectedChar())
    {
        return;
    }

    DmChar* startChar = nullptr;
    DmChar* endChar = nullptr;
    m_pMText->getStartEndCharByPos(startChar, endChar,
                                   m_selectBeginPreChar, m_selectBeginPostChar,
                                   m_selectEndPreChar, m_selectEndPostChar);
    if (!startChar || !endChar)
    {
        return;
    }
    updateCharFormatToContext(startChar);
    m_pContext->emitDmToOption();
}

void MTextEditor::deleteSelected()
{
    if (!hasSelectedChar() || !m_pMText)
    {
        return;
    }

    const DmChar* preCharBeginNew = nullptr;
    const DmChar* postCharBeginNew = nullptr;
    const DmChar* preCharEndNew = nullptr;
    const DmChar* postCharEndNew = nullptr;
    m_pMText->getOrderedPos(m_selectBeginPreChar, m_selectBeginPostChar,
                            m_selectEndPreChar, m_selectEndPostChar,
                            preCharBeginNew, postCharBeginNew, preCharEndNew, postCharEndNew);
    const int charCount = m_pMText->getSelectCharCount(preCharBeginNew, postCharBeginNew, preCharEndNew, postCharEndNew);
    int startIdx = -1;
    m_pMText->locateCharIndex(preCharBeginNew, postCharBeginNew, startIdx);
    if (startIdx < 0 || charCount <= 0)
    {
        removeSelectCover();
        return;
    }

    setSelectBeginEndToNull(true);
    m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveParasAndCharsCmd(m_pMText, startIdx, charCount));

    DmChar* tempPreChar = nullptr;
    DmChar* tempPostChar = nullptr;
    m_pMText->locateByIndex(startIdx, tempPreChar, tempPostChar);
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, tempPreChar, m_cursorPreChar));
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, tempPostChar, m_cursorPostChar));

    removeSelectCover();
}

void MTextEditor::saveSelectedCharsToClipboard() const
{
    if (!m_pMText)
    {
        return;
    }
    DmChar* startChar = nullptr;
    DmChar* endChar = nullptr;
    m_pMText->getStartEndCharByPos(startChar, endChar,
                                   m_selectBeginPreChar, m_selectBeginPostChar,
                                   m_selectEndPreChar, m_selectEndPostChar);
    if (!startChar || !endChar)
    {
        return;
    }
    QClipboard* clip = QApplication::clipboard();
    if (!clip)
    {
        return;
    }
    const QString content = m_pMText->getContentByRange(startChar, endChar);
    auto* mimeData = new QMimeData();
    mimeData->setData(CLIPBOARD_MTEXT_KEY, content.toUtf8());
    clip->setMimeData(mimeData);
}

void MTextEditor::getSelectedParas(std::vector<DmMTextParagraph*>& paras) const
{
    if (!m_pMText)
    {
        return;
    }
    DmChar* startChar = nullptr;
    DmChar* endChar = nullptr;
    m_pMText->getStartEndCharByPos(startChar, endChar,
                                   m_selectBeginPreChar, m_selectBeginPostChar,
                                   m_selectEndPreChar, m_selectEndPostChar);
    if (!startChar || !endChar)
    {
        return;
    }

    auto* startPara = startChar->ownerParagraph();
    auto* endPara = endChar->ownerParagraph();
    if (startPara == endPara)
    {
        paras.emplace_back(startPara);
        return;
    }

    DmMTextParagraph* para = startPara;
    while (para && para != endPara)
    {
        paras.emplace_back(para);
        para = m_pMText->getPostParagraph(para);
    }
    if (para)
    {
        paras.emplace_back(para);
    }
}

void MTextEditor::matchSelectedChars(const MTextEditContext* context)
{
    if (!context || !hasSelectedChar() || !m_pMText)
    {
        return;
    }

    DmChar* startChar = nullptr;
    DmChar* endChar = nullptr;
    m_pMText->getStartEndCharByPos(startChar, endChar,
                                   m_selectBeginPreChar, m_selectBeginPostChar,
                                   m_selectEndPreChar, m_selectEndPostChar);
    if (!startChar || !endChar)
    {
        return;
    }

    const double height = context->getCurCharHeight();
    const DmTextStyle* style = context->getCurTextStyle();
    const DmColor color = context->getCurColor();
    const QString fontName = context->getCurFontFamilyName();
    const bool isBold = context->getIsBold();
    const bool isItalic = context->getIsItalic();
    const double widthFactor = context->getWidthFactor();
    const double slashAngle = context->getOblique();
    const bool hasUnderline = context->getHasUnderline();
    const bool hasStrikethrough = context->getHasStrikethrough();
    const bool hasOverline = context->getHasOverline();

    DmChar* oldCursorPreChar = m_cursorPreChar;
    DmChar* oldCursorPostChar = m_cursorPostChar;
    DmChar* oldSelectBeginPreChar = m_selectBeginPreChar;
    DmChar* oldSelectBeginPostChar = m_selectBeginPostChar;
    DmChar* oldSelectEndPreChar = m_selectEndPreChar;
    DmChar* oldSelectEndPostChar = m_selectEndPostChar;

    const std::initializer_list<DmChar**> refChars{
        &m_cursorPreChar, &m_cursorPostChar,
        &m_selectBeginPreChar, &m_selectBeginPostChar,
        &m_selectEndPreChar, &m_selectEndPostChar
    };
    matchChars(startChar, endChar, refChars, style, color, height, widthFactor, slashAngle,
               fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);

    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, m_cursorPreChar, oldCursorPreChar));
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, m_cursorPostChar, oldCursorPostChar));
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_selectBeginPreChar>(this, m_selectBeginPreChar, oldSelectBeginPreChar));
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_selectBeginPostChar>(this, m_selectBeginPostChar, oldSelectBeginPostChar));
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_selectEndPreChar>(this, m_selectEndPreChar, oldSelectEndPreChar));
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_selectEndPostChar>(this, m_selectEndPostChar, oldSelectEndPostChar));
}

bool MTextEditor::charShouldBeReplacedInMatching(DmChar* c, double widthFactor, double slashAngle,
                                                 const QString& fontName, bool isBold, bool isItalic) const
{
    if (!c)
    {
        return false;
    }
    DmCharTemplateList* templList = c->getCharTemplate()->getOwner();
    if (!templList)
    {
        return false;
    }
    DmFont* originFont = templList->getFont();
    if (!originFont)
    {
        return false;
    }

    bool bold = isBold;
    bool italic = isItalic;
    DmFont* f = DMFONTLIST->requestFontCloset(fontName, bold, italic);
    if (f != originFont)
    {
        return true;
    }
    return (widthFactor != c->getWidthFactor()) || (slashAngle != c->getSlashAngle());
}

void MTextEditor::matchChar(std::unordered_map<DmChar*, DmChar*>& originReplacedMap, DmChar* originChar,
                            const DmTextStyle* style, const DmColor& color, double height,
                            double widthFactor, double slashAngle, const QString& fontName,
                            bool bold, bool italic, bool hasUnderline, bool hasStrikethrough, bool hasOverline)
{
    if (charShouldBeReplacedInMatching(originChar, widthFactor, slashAngle, fontName, bold, italic))
    {
        auto c = DmMText::createChar(originChar->getName(), style, color, height, widthFactor, slashAngle,
                                     fontName, bold, italic, hasUnderline, hasStrikethrough, hasOverline);
        DmChar* rawNew = c.get();
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ReplaceCharCmd(m_pMText, originChar, std::move(c)));
        originReplacedMap.insert(std::make_pair(originChar, rawNew));
        return;
    }

    const double originHeight = originChar->getNominalHeight();
    if (originHeight != height && originHeight > 0.0)
    {
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ModifyCharCmd(originChar, height / originHeight));
    }
    const DmColor originColor = originChar->color();
    if (originColor != color)
    {
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ModifyCharCmd(originChar, color));
    }
    if (originChar->hasUnderline() != hasUnderline)
    {
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ModifyCharCmd(
            originChar, hasUnderline ? MTextEdit_ModifyCharCmd::SubCmdType::AddUnderline
                                     : MTextEdit_ModifyCharCmd::SubCmdType::RemoveUnderline));
    }
    if (originChar->hasStrikethrough() != hasStrikethrough)
    {
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ModifyCharCmd(
            originChar, hasStrikethrough ? MTextEdit_ModifyCharCmd::SubCmdType::AddStrikethrough
                                         : MTextEdit_ModifyCharCmd::SubCmdType::RemoveStrikethrough));
    }
    if (originChar->hasOverline() != hasOverline)
    {
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ModifyCharCmd(
            originChar, hasOverline ? MTextEdit_ModifyCharCmd::SubCmdType::AddOverline
                                    : MTextEdit_ModifyCharCmd::SubCmdType::RemoveOverline));
    }
}

void MTextEditor::matchChars(DmChar* startChar, DmChar* endChar,
                             const std::initializer_list<DmChar**>& refChars,
                             const DmTextStyle* style, const DmColor& color, double height,
                             double widthFactor, double slashAngle, const QString& fontName,
                             bool isBold, bool isItalic, bool hasUnderline, bool hasStrikethrough, bool hasOverline)
{
    std::unordered_map<DmChar*, DmChar*> originReplacedMap;
    if (startChar == endChar)
    {
        matchChar(originReplacedMap, startChar, style, color, height, widthFactor, slashAngle,
                  fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
    }
    else
    {
        matchChar(originReplacedMap, startChar, style, color, height, widthFactor, slashAngle,
                  fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
        auto it = originReplacedMap.find(startChar);
        DmChar* c = (it != originReplacedMap.end()) ? it->second : startChar;
        c = DmMText::getPostChar(c, true, true);
        while (c && c != endChar)
        {
            matchChar(originReplacedMap, c, style, color, height, widthFactor, slashAngle,
                      fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
            auto it2 = originReplacedMap.find(c);
            if (it2 != originReplacedMap.end())
            {
                c = it2->second;
            }
            c = DmMText::getPostChar(c, true, true);
        }
        if (c && c == endChar)
        {
            matchChar(originReplacedMap, c, style, color, height, widthFactor, slashAngle,
                      fontName, isBold, isItalic, hasUnderline, hasStrikethrough, hasOverline);
        }
    }

    for (DmChar** refChar : refChars)
    {
        if (*refChar)
        {
            auto it = originReplacedMap.find(*refChar);
            if (it != originReplacedMap.end())
            {
                *refChar = it->second;
            }
        }
    }
}

void MTextEditor::keyPressEvent_Undo()
{
    bool canUndo = false;
    bool canRedo = false;
    m_cmdManager.getCmdData(canUndo, canRedo);
    if (!canUndo)
    {
        return;
    }
    removeSelectCover();
    m_cmdManager.undo();
    m_pMText->updateTextPosition();
    notifyTextModified();
    updateSelectRects();
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(!hasSelectedChar());
}

void MTextEditor::keyPressEvent_Redo()
{
    bool canUndo = false;
    bool canRedo = false;
    m_cmdManager.getCmdData(canUndo, canRedo);
    if (!canRedo)
    {
        return;
    }
    removeSelectCover();
    m_cmdManager.redo();
    m_pMText->updateTextPosition();
    notifyTextModified();
    updateSelectRects();
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(!hasSelectedChar());
}

void MTextEditor::keyPressEvent_Copy()
{
    if (!hasSelectedChar())
    {
        return;
    }
    saveSelectedCharsToClipboard();
}

void MTextEditor::keyPressEvent_Cut()
{
    if (!hasSelectedChar())
    {
        return;
    }
    saveSelectedCharsToClipboard();
    m_cmdManager.start("cut");
    deleteSelected();
    m_cmdManager.done();

    m_pMText->updateTextPosition();
    notifyTextModified();
    setEditCursorPos();
}

void MTextEditor::keyPressEvent_Paste()
{
    QClipboard* clip = QApplication::clipboard();
    if (!clip)
    {
        return;
    }
    const QMimeData* data = clip->mimeData();
    QString content;
    if (data && data->hasFormat(CLIPBOARD_MTEXT_KEY))
    {
        content = QString::fromUtf8(data->data(CLIPBOARD_MTEXT_KEY));
    }
    else
    {
        content = clip->text();
    }
    if (content.isEmpty())
    {
        return;
    }

    m_cmdManager.start("paste");
    if (hasSelectedChar())
    {
        deleteSelected();
    }
    else
    {
        removeSelectCover();
    }
    updateCursorGeometryAndContext(false);

    auto* cmd = new MTextEdit_ContentPasteCmd(m_pMText, m_cursorPreChar, m_cursorPostChar, content, this);
    m_cmdManager.addAndExecuteCmd(cmd);
    DmChar* newPreChar = cmd->getNewPreChar();
    DmChar* newPostChar = cmd->getNewPostChar();
    if (newPreChar != m_cursorPreChar)
    {
        m_cmdManager.addAndExecuteCmd(
            new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, newPreChar, m_cursorPreChar));
    }
    if (newPostChar != m_cursorPostChar)
    {
        m_cmdManager.addAndExecuteCmd(
            new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, newPostChar, m_cursorPostChar));
    }

    m_pMText->updateTextPosition();
    setEditCursorPos();
    increaseHeightIfNotEnough();
    notifyTextModified();
    m_cmdManager.done();
}

void MTextEditor::keyPressEvent_Enter()
{
    m_cmdManager.start("enter");
    deleteSelected();

    auto* cmd = new MTextEdit_InsertLineFeedCmd(m_pMText, m_cursorPreChar, m_cursorPostChar, this);
    m_cmdManager.addAndExecuteCmd(cmd);
    DmMTextParagraph* afterPara = cmd->getAfterPara();
    DmMTextLine* firstLine = afterPara ? afterPara->lineAt(0) : nullptr;
    DmChar* nextPost = firstLine ? firstLine->charAt(0) : nullptr;

    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, nullptr, m_cursorPreChar));
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, nextPost, m_cursorPostChar));

    m_pMText->updateTextPosition();
    setSelectBeginEndToNull(false);
    setSelectBeginEndToNull(true);
    m_selectRects.clear();
    setEditCursorPos();
    increaseHeightIfNotEnough();
    notifyTextModified();
    m_cmdManager.done();
}

void MTextEditor::keyPressEvent_Left()
{
    removeSelectCover();
    DmChar* newPreChar = nullptr;
    DmChar* newPostChar = nullptr;
    m_pMText->getPreviousChar(m_cursorPreChar, m_cursorPostChar, newPreChar, newPostChar);
    m_cursorPreChar = newPreChar;
    m_cursorPostChar = newPostChar;
    setEditCursorPos();
}

void MTextEditor::keyPressEvent_Right()
{
    removeSelectCover();
    DmChar* newPreChar = nullptr;
    DmChar* newPostChar = nullptr;
    m_pMText->getPostChar(m_cursorPreChar, m_cursorPostChar, newPreChar, newPostChar);
    m_cursorPreChar = newPreChar;
    m_cursorPostChar = newPostChar;
    setEditCursorPos();
}

void MTextEditor::keyPressEvent_Down()
{
    removeSelectCover();
    DmChar* newPreChar = nullptr;
    DmChar* newPostChar = nullptr;
    m_pMText->getDownChar(m_cursorPreChar, m_cursorPostChar, newPreChar, newPostChar);
    m_cursorPreChar = newPreChar;
    m_cursorPostChar = newPostChar;
    setEditCursorPos();
}

void MTextEditor::keyPressEvent_Up()
{
    removeSelectCover();
    DmChar* newPreChar = nullptr;
    DmChar* newPostChar = nullptr;
    m_pMText->getUpChar(m_cursorPreChar, m_cursorPostChar, newPreChar, newPostChar);
    m_cursorPreChar = newPreChar;
    m_cursorPostChar = newPostChar;
    setEditCursorPos();
}

void MTextEditor::keyPressEvent_Delete()
{
    if (hasSelectedChar())
    {
        m_cmdManager.start("\"delete\" delete selected");
        deleteSelected();
        m_cmdManager.done();
    }
    else
    {
        removeSelectCover();
        DmChar* targetChar = m_cursorPostChar;
        if (!targetChar && m_cursorPreChar)
        {
            auto* curLine = m_cursorPreChar->ownerLine();
            auto* curPara = curLine ? curLine->ownerParagraph() : nullptr;
            if (curPara)
            {
                const int preIdx = curPara->indexOf(m_cursorPreChar);
                if (preIdx >= 0)
                {
                    targetChar = curPara->getChar(preIdx + 1);
                }
            }
        }
        if (!targetChar)
        {
            rebuildOverlays();
            return;
        }
        const int targetIdx = m_pMText->indexOf(targetChar);
        if (targetIdx < 0)
        {
            rebuildOverlays();
            return;
        }
        m_cmdManager.start("delete");
        m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveParasAndCharsCmd(m_pMText, targetIdx, 1));
        DmChar* newPreChar = nullptr;
        DmChar* newPostChar = nullptr;
        m_pMText->locateByIndex(targetIdx, newPreChar, newPostChar);
        m_cmdManager.addAndExecuteCmd(
            new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, newPreChar, m_cursorPreChar));
        m_cmdManager.addAndExecuteCmd(
            new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, newPostChar, m_cursorPostChar));
        m_cmdManager.done();
    }
    m_pMText->updateTextPosition();
    notifyTextModified();
    setEditCursorPos();
}

void MTextEditor::keyPressEvent_Backspace()
{
    if (hasSelectedChar())
    {
        m_cmdManager.start("\"backspace\" delete selected");
        deleteSelected();
        m_cmdManager.done();
    }
    else
    {
        removeSelectCover();
        DmChar* newPreChar = nullptr;
        DmChar* newPostChar = nullptr;
        bool postPreCharChanged = false;
        DmChar* preChar = m_cursorPreChar;
        DmChar* postChar = m_cursorPostChar;

        if (!preChar && !postChar)
        {
            if (m_pMText->size() <= 1)
            {
                rebuildOverlays();
                return;
            }
            m_cmdManager.start("backspace");
            auto* lastPara = static_cast<DmMTextParagraph*>(m_pMText->last());
            DmMTextParagraph* preLastPara = m_pMText->getPreParagraph(lastPara);
            newPostChar = nullptr;
            if (preLastPara->getCharsCount(true) == 1)
            {
                newPreChar = nullptr;
                m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveParaCmd(m_pMText, m_pMText->size() - 2));
            }
            else
            {
                const int preCount = preLastPara->getCharsCount(true);
                newPreChar = preCount >= 2 ? preLastPara->getChar(preCount - 2) : nullptr;
                m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveParaCmd(m_pMText, m_pMText->size() - 1));
                m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveNewLineCharCmd(m_pMText, m_pMText->last()));
                postPreCharChanged = true;
            }
            if (postPreCharChanged)
            {
                m_cmdManager.addAndExecuteCmd(
                    new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, newPreChar, m_cursorPreChar));
                m_cmdManager.addAndExecuteCmd(
                    new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, newPostChar, m_cursorPostChar));
            }
            m_cmdManager.done();
        }
        else if (!preChar)
        {
            auto* curPara = postChar->ownerParagraph();
            auto* curLine = postChar->ownerLine();
            const bool isFirstLine = curPara->findLine(curLine) == 0;
            const bool isFirstPara = m_pMText->findPara(curPara) == 0;
            if (isFirstLine && isFirstPara)
            {
                rebuildOverlays();
                return;
            }
            m_cmdManager.start("backspace");
            if (isFirstLine)
            {
                DmMTextParagraph* prePara = m_pMText->getPreParagraph(curPara);
                if (prePara->getCharsCount(true) == 1)
                {
                    newPostChar = postChar;
                    newPreChar = preChar;
                    m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveParaCmd(m_pMText, m_pMText->findPara(prePara)));
                }
                else
                {
                    m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveNewLineCharCmd(m_pMText, prePara));
                    const int preRemain = prePara->getCharsCount(true);
                    newPreChar = preRemain > 0 ? prePara->getChar(preRemain - 1) : nullptr;
                    const int curCharCount = curPara->getCharsCount(true);
                    if (curCharCount > 0)
                    {
                        m_cmdManager.addAndExecuteCmd(new MTextEdit_MoveCharsCmd(
                            m_pMText, curPara, 0, curCharCount, prePara, prePara->getCharsCount(true)));
                    }
                    m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveParaCmd(m_pMText, m_pMText->findPara(curPara)));
                    newPostChar = postChar;
                    postPreCharChanged = true;
                }
            }
            else
            {
                DmMTextLine* preLine = curPara->getPreLine(curLine);
                const int removeIdx = curPara->indexOf(preLine->last());
                m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveCharsCmd(m_pMText, curPara, removeIdx, 1));
                const int newPreCharIdx = removeIdx - 1;
                newPreChar = (newPreCharIdx >= 0) ? curPara->getChar(newPreCharIdx) : nullptr;
                newPostChar = curPara->getChar(removeIdx);
                postPreCharChanged = true;
            }
            if (postPreCharChanged)
            {
                m_cmdManager.addAndExecuteCmd(
                    new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, newPreChar, m_cursorPreChar));
                m_cmdManager.addAndExecuteCmd(
                    new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, newPostChar, m_cursorPostChar));
            }
            m_cmdManager.done();
        }
        else
        {
            m_cmdManager.start("backspace");
            auto* curPara = preChar->ownerParagraph();
            auto* curLine = preChar->ownerLine();
            const int curLineIdx = curPara->findLine(curLine);
            const int preCharIdx = curLine->findChar(preChar);
            if (preCharIdx == 0)
            {
                if (curLineIdx == 0)
                {
                    newPreChar = nullptr;
                }
                else
                {
                    DmMTextLine* prevLine = curPara->lineAt(curLineIdx - 1);
                    newPreChar = static_cast<DmChar*>(prevLine->last());
                }
            }
            else
            {
                newPreChar = curLine->charAt(preCharIdx - 1);
            }
            const int cIndex = curPara->indexOf(preChar);
            m_cmdManager.addAndExecuteCmd(new MTextEdit_RemoveCharsCmd(m_pMText, curPara, cIndex, 1));
            newPostChar = postChar;

            m_cmdManager.addAndExecuteCmd(
                new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, newPreChar, m_cursorPreChar));
            m_cmdManager.addAndExecuteCmd(
                new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, newPostChar, m_cursorPostChar));
            m_cmdManager.done();
        }
    }
    m_pMText->updateTextPosition();
    notifyTextModified();
    setEditCursorPos();
}

void MTextEditor::keyPressEvent_Escape()
{
    if (isMatching())
    {
        m_matchContext.reset();
        m_pContext->setIsMatching(false);
        m_pContext->emitDmToOption();
        setEditCursorPos();
        m_curStatus = Status::Normal;
        setCursorByPosition(Position::Inside);
        return;
    }

    QMessageBox msgBox(QMessageBox::Critical,
                       QCoreApplication::translate("DrawMTextCommand", "Tips"),
                       QCoreApplication::translate("DrawMTextCommand", "Save the changes?"),
                       QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
                       UIDialogRunner::parentOf(m_pView));
    msgBox.setDefaultButton(QMessageBox::Yes);
    const int btn = UIDialogRunner::exec(msgBox);
    if (btn == QMessageBox::Yes)
    {
        m_pContext->emitEscPressed(true);
    }
    else if (btn == QMessageBox::No)
    {
        m_pContext->emitEscPressed(false);
    }
}

void MTextEditor::slotTimerTrigger()
{
    toggleCursorBlink();
}

void MTextEditor::slotFormatChanged()
{
    if (!m_pMText || !m_pContext || !hasSelectedChar())
    {
        return;
    }
    m_cmdManager.start("Change text format");
    matchSelectedChars(m_pContext);
    m_pMText->updateTextPosition();
    notifyTextModified();
    drawCursorOrCoverBySelectStateImmediately();
    m_cmdManager.done();
}

void MTextEditor::slotTextStyleChanged()
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    int idx = 0;
    m_pMText->locateCharIndex(m_cursorPreChar, m_cursorPostChar, idx);
    DmChar* oldPreChar = m_cursorPreChar;
    DmChar* oldPostChar = m_cursorPostChar;

    m_cmdManager.start("Change text style");
    m_cmdManager.addAndExecuteCmd(new MTextEdit_ChangeStyleCmd(m_pMText, m_pContext->getCurTextStyle()));
    m_pMText->locateByIndex(idx, m_cursorPreChar, m_cursorPostChar);
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPreChar>(this, m_cursorPreChar, oldPreChar));
    m_cmdManager.addAndExecuteCmd(
        new EntityChangeCmd<MTextEditor, DmChar*, &MTextEditor::m_cursorPostChar>(this, m_cursorPostChar, oldPostChar));

    m_pMText->updateTextPosition();
    setSelectBeginEndToNull(false);
    setSelectBeginEndToNull(true);
    m_selectRects.clear();
    setEditCursorPos(true);
    increaseHeightIfNotEnough();
    notifyTextModified();
    m_cmdManager.done();
}

void MTextEditor::slotJustificationChanged()
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    m_cmdManager.start("Change text justification");
    m_cmdManager.addAndExecuteCmd(new MTextEdit_ModifyJustificationCmd(m_pMText, m_pContext->getJustification()));
    m_pMText->updateTextPosition();
    notifyTextModified();
    if (hasSelectedChar())
    {
        drawSelectCoverImmediately();
    }
    else
    {
        setEditCursorPos();
    }
    m_cmdManager.done();
}

void MTextEditor::slotParaAlignmentChanged()
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    std::vector<DmMTextParagraph*> paras;
    const bool hasSelect = hasSelectedChar();
    if (hasSelect)
    {
        getSelectedParas(paras);
    }
    else if (DmMTextParagraph* para = m_pMText->getParagraph(m_cursorPreChar, m_cursorPostChar))
    {
        paras.emplace_back(para);
    }
    if (paras.empty())
    {
        return;
    }

    m_cmdManager.start("Change paragraphs alignment");
    m_cmdManager.addAndExecuteCmd(new MTextEdit_ParasAlignCmd(m_pMText, paras, m_pContext->getParaAlignment()));
    m_pMText->updateTextPosition();
    notifyTextModified();
    if (hasSelect)
    {
        drawSelectCoverImmediately();
    }
    else
    {
        setEditCursorPos();
    }
    m_cmdManager.done();
}

void MTextEditor::slotAddSymbol(const QString& symbol)
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    insertTextAtCursor(symbol);
}

void MTextEditor::slotMatch()
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    if (m_pContext->getIsMatching())
    {
        if (!m_matchContext)
        {
            m_matchContext = std::make_unique<MTextEditContext>(*m_pContext);
        }
    }
    else
    {
        m_matchContext.reset();
    }
}

void MTextEditor::slotUndo()
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    keyPressEvent_Undo();
}

void MTextEditor::slotRedo()
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    keyPressEvent_Redo();
}

void MTextEditor::slotCmdChanged()
{
    if (!m_pContext)
    {
        return;
    }
    bool hasUndo = false;
    bool hasRedo = false;
    m_cmdManager.getCmdData(hasUndo, hasRedo);
    m_pContext->emitUndoToOption(hasUndo, hasRedo);
}
