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
/// @brief 无控件多行文字主画布就地编辑器核心实现（基于 MTextEditDocument 与 MTextPos）

#include "MTextEditor.h"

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

#include "DmColor.h"
#include "DmDocument.h"
#include "DmFontManager.h"
#include "DmLineTypeTable.h"
#include "DmMText.h"
#include "DmTextStyle.h"
#include "GuiOverlayPrimitive.h"
#include "IDocumentView.h"
#include "IDmFont.h"
#include "MTextEditCmd.h"
#include "MTextEditContext.h"
#include "TextConsts.h"
#include "UIDialogRunner.h"

namespace
{
constexpr int kBlinkIntervalMs = 500;
constexpr double kEdgeTolerancePx = 10.0;
constexpr double kEdgeClampRatio = 0.25;
constexpr double kEdgeEpsilon = 1.0e-5;
constexpr double kResizeEpsilon = 1.0e-9;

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
        connect(m_pContext, &MTextEditContext::uiFontFamilyChanged, this,
                [this]() { applyFormatChange(MTextFmt_Font); });
        connect(m_pContext, &MTextEditContext::uiColorChanged, this,
                [this]() { applyFormatChange(MTextFmt_Color); });
        connect(m_pContext, &MTextEditContext::uiCharHeightChanged, this,
                [this]() { applyFormatChange(MTextFmt_Height); });
        connect(m_pContext, &MTextEditContext::uiBoldChanged, this,
                [this]() { applyFormatChange(MTextFmt_Bold); });
        connect(m_pContext, &MTextEditContext::uiItalicChanged, this,
                [this]() { applyFormatChange(MTextFmt_Italic); });
        connect(m_pContext, &MTextEditContext::uiStrikethroughChanged, this,
                [this]() { applyFormatChange(MTextFmt_Strikethrough); });
        connect(m_pContext, &MTextEditContext::uiUnderlineChanged, this,
                [this]() { applyFormatChange(MTextFmt_Underline); });
        connect(m_pContext, &MTextEditContext::uiOverlineChanged, this,
                [this]() { applyFormatChange(MTextFmt_Overline); });
        connect(m_pContext, &MTextEditContext::uiObliqueChanged, this,
                [this]() { applyFormatChange(MTextFmt_Oblique); });
        connect(m_pContext, &MTextEditContext::uiWidthFactorChanged, this,
                [this]() { applyFormatChange(MTextFmt_WidthFactor); });
        connect(m_pContext, &MTextEditContext::uiJustificationChanged, this, &MTextEditor::slotJustificationChanged);
        connect(m_pContext, &MTextEditContext::uiParaAlignmentChanged, this, &MTextEditor::slotParaAlignmentChanged);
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

    // 必须在 m_pMText 析构之前释放内部命令栈
    m_cmdManager.clearRedo();
    m_cmdManager.clearUndo();

    m_selectRects.clear();
    m_matchContext.reset();
    m_cursorVisible = false;
    m_cursorPos = {};
    m_cursorAtWrappedEnd = false;
    m_selAnchor = {};
    m_selActive = {};
    m_pMText = nullptr;
    m_pView = nullptr;
    m_pContext = nullptr;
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

void MTextEditor::setCornersForNew(const GePoint3d& leftTop, const GePoint3d& rightBottom)
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    normalizeCorners(leftTop, rightBottom);
    m_pMText->setPosition(m_leftTop);
    m_pMText->setWidth(m_rightBottom.x - m_leftTop.x);
    m_pMText->setHeight(m_leftTop.y - m_rightBottom.y);
    m_pMText->setCharHeight(m_pContext->getCurCharHeight());

    m_doc.reset(m_pContext->getParaAlignment());
    m_cursorPos = MTextPos{0, 0};
    m_cursorAtWrappedEnd = false;
    m_selAnchor = m_cursorPos;
    m_selActive = m_cursorPos;

    relayoutAndApplyPreview();
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(true);
}

void MTextEditor::setCornersForModify(const GePoint3d& leftTop, const GePoint3d& rightBottom,
                                      const std::optional<GePoint3d>& clickPt)
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    normalizeCorners(leftTop, rightBottom);
    m_doc.loadFromMText(*m_pMText);
    relayoutAndApplyPreview();

    if (clickPt.has_value())
    {
        m_cursorPos = m_doc.hitTest(*clickPt, &m_cursorAtWrappedEnd);
    }
    else
    {
        m_cursorPos = m_doc.endPos();
        m_cursorAtWrappedEnd = false;
    }
    m_selAnchor = m_cursorPos;
    m_selActive = m_cursorPos;

    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(true);
}

void MTextEditor::setCursorAndSelection(MTextPos cursor, MTextPos selAnchor, MTextPos selActive)
{
    m_cursorPos = m_doc.clampPos(cursor);
    m_selAnchor = m_doc.clampPos(selAnchor);
    m_selActive = m_doc.clampPos(selActive);
    m_cursorAtWrappedEnd = false;
}

QString MTextEditor::plainText() const
{
    return m_doc.plainText();
}

QString MTextEditor::serializedContent() const
{
    if (!m_pMText)
    {
        return QString();
    }
    return m_doc.serialize(m_pMText->getStyle(), m_pMText->getCharHeight());
}

void MTextEditor::syncContentToMText()
{
    if (!m_pMText)
    {
        return;
    }
    MTextData data = m_pMText->getData();
    data.setTextString(serializedContent());
    m_pMText->setData(data);
}

MTextEditor::Position MTextEditor::hitTestPosition(const GePoint3d& worldPos) const
{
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

GePoint3d MTextEditor::getLeftTop() const
{
    return m_leftTop;
}

GePoint3d MTextEditor::getRightBottom() const
{
    return m_rightBottom;
}

GePoint3d MTextEditor::getCursorPos() const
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
    return m_selAnchor != m_selActive;
}

const std::vector<std::pair<GePoint3d, GePoint3d>>& MTextEditor::selectionRects() const
{
    return m_selectRects;
}

void MTextEditor::setRightBottom(const GePoint3d& rightBottom)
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

bool MTextEditor::handleMousePress(const GePoint3d& worldPos, Qt::MouseButton button)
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
        clearSelection();
        const MTextPos oldPos = m_cursorPos;
        m_cursorPos = m_doc.hitTest(worldPos, &m_cursorAtWrappedEnd);
        m_selAnchor = m_cursorPos;
        m_selActive = m_cursorPos;
        updateCursorGeometryAndContext(m_cursorPos != oldPos);
        drawEditCursorImmediately(true);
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

bool MTextEditor::handleMouseMove(const GePoint3d& worldPos)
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

bool MTextEditor::handleMouseRelease(const GePoint3d& worldPos, Qt::MouseButton button)
{
    if (!m_pMText || !m_pContext || button != Qt::LeftButton)
    {
        return false;
    }
    if (m_curStatus == Status::Resizing)
    {
        m_curStatus = Status::Normal;
        const GePoint3d finalRightBottom = m_rightBottom;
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
                    new EntitySetParaCmd2<DmMText, double, double>(
                        &DmMText::setWidth, m_pMText, finalWidth, m_resizeStartWidth));
            }
            if (std::abs(finalHeight - m_resizeStartHeight) > kResizeEpsilon)
            {
                m_cmdManager.addAndExecuteCmd(
                    new EntitySetParaCmd2<DmMText, double, double>(
                        &DmMText::setHeight, m_pMText, finalHeight, m_resizeStartHeight));
            }
            relayoutAndApplyPreview();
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
            relayoutAndApplyPreview();
            m_cmdManager.done();
        }
        if (!hasSelectedChar())
        {
            clearSelection();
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
        const GePoint3d guiBottom = m_pView->toGui(cursorBottom);
        const GePoint3d guiTop = m_pView->toGui(cursorTop);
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
    const MTextPos selStart = std::min(m_selAnchor, m_selActive);
    const MTextPos selEnd = std::max(m_selAnchor, m_selActive);
    const MTextPos repStart = hasSelectedChar() ? selStart : m_cursorPos;
    const MTextPos repEnd = hasSelectedChar() ? selEnd : m_cursorPos;

    MTextCharFormat fmt = currentContextFormat(m_pContext);
    MTextDocFragment frag = MTextEditDocument::fragmentFromPlainText(str, fmt);
    if (!frag.paragraphs.empty())
    {
        frag.paragraphs[0].align = m_doc.paragraphAlign(repStart.para);
    }

    m_cmdManager.start((QStringLiteral("insert string: ") + str).toStdString());
    m_cmdManager.addAndExecuteCmd(new MTextEdit_ReplaceRangeCmd(
        &m_doc, this, repStart, repEnd, std::move(frag),
        m_cursorPos, m_selAnchor, m_selActive));
    m_selectRects.clear();
    relayoutAndApplyPreview();
    updateCursorGeometryAndContext(false);
    increaseHeightIfNotEnough();
    drawEditCursorImmediately(true);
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

DmTypedId<DmLineType> MTextEditor::continuousLineTypeId() const
{
    auto tryDoc = [](DmDocument* doc) -> DmTypedId<DmLineType> {
        if (doc && doc->getLineTypeTable())
        {
            return doc->getLineTypeTable()->continuousId();
        }
        return DmTypedId<DmLineType>{};
    };
    if (m_pMText)
    {
        if (const auto id = tryDoc(m_pMText->getDocument()); !id.isNull())
        {
            return id;
        }
        if (DmTextStyle* style = m_pMText->getStyle())
        {
            if (const auto id = tryDoc(style->getDocument()); !id.isNull())
            {
                return id;
            }
            if (const auto id = tryDoc(style->getId().document()); !id.isNull())
            {
                return id;
            }
        }
    }
    return DmTypedId<DmLineType>{};
}

void MTextEditor::normalizeCorners(const GePoint3d& leftTop, const GePoint3d& rightBottom)
{
    m_leftTop = GePoint3d(std::min(leftTop.x, rightBottom.x), std::max(leftTop.y, rightBottom.y), 0.0);
    m_rightBottom = GePoint3d(std::max(leftTop.x, rightBottom.x), std::min(leftTop.y, rightBottom.y), 0.0);
}

std::pair<GePoint3d, GePoint3d> MTextEditor::computeCursorSegment() const
{
    const double height = m_currentCursorHeight > 0.0
        ? m_currentCursorHeight
        : (m_pContext ? m_pContext->getCurCharHeight() : DEFAULT_TEXT_HEIGHT);
    const double unitsPerPixel = currentUnitsPerPixel();
    GePoint3d cursorPos = m_currentCursorPos;
    if (std::abs(m_leftTop.x - cursorPos.x) < kEdgeEpsilon)
    {
        cursorPos.x = m_leftTop.x + unitsPerPixel;
    }
    else if (std::abs(m_rightBottom.x - cursorPos.x) < kEdgeEpsilon)
    {
        cursorPos.x = m_rightBottom.x - unitsPerPixel;
    }
    return {cursorPos + GeVector3d(0.0, -height / 3.0, 0.0), cursorPos + GeVector3d(0.0, height, 0.0)};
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
        GePoint3d(m_leftTop.x, m_rightBottom.y, 0.0),
        GePoint3d(m_rightBottom.x, m_leftTop.y, 0.0),
        kBackgroundColor,
        1.0,
        false
    });

    // 1px 细边框（上、右、下、左）
    const GePoint3d topRight(m_rightBottom.x, m_leftTop.y, 0.0);
    const GePoint3d bottomLeft(m_leftTop.x, m_rightBottom.y, 0.0);
    items.push_back(GuiOverlayItem{GuiOverlayLayer::Overlay, GuiOverlayKind::Line, m_leftTop, topRight, kBorderColor, 1.0, false});
    items.push_back(GuiOverlayItem{GuiOverlayLayer::Overlay, GuiOverlayKind::Line, topRight, m_rightBottom, kBorderColor, 1.0, false});
    items.push_back(GuiOverlayItem{GuiOverlayLayer::Overlay, GuiOverlayKind::Line, m_rightBottom, bottomLeft, kBorderColor, 1.0, false});
    items.push_back(GuiOverlayItem{GuiOverlayLayer::Overlay, GuiOverlayKind::Line, bottomLeft, m_leftTop, kBorderColor, 1.0, false});

    // 半透明选区遮罩（位于文字上方）
    for (const auto& rect : m_selectRects)
    {
        items.push_back(GuiOverlayItem{
            GuiOverlayLayer::Overlay,
            GuiOverlayKind::FillRect,
            rect.first,
            rect.second,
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
            cursorBottom,
            cursorTop,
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

void MTextEditor::relayoutAndApplyPreview()
{
    if (!m_pMText)
    {
        return;
    }
    DmTextLayout layout = m_doc.relayout(*m_pMText->getDataConstPtr(),
                                         m_pMText->getStyle(),
                                         continuousLineTypeId());
    m_pMText->applyPreviewLayout(std::move(layout));
    notifyTextModified();
}

void MTextEditor::updateSelectRects()
{
    m_selectRects = m_doc.selectionRects(m_selAnchor, m_selActive);
}

void MTextEditor::updateCursorGeometryAndContext(bool updateToOption)
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    const double fallbackH = m_pContext->getCurCharHeight() > 0.0
        ? m_pContext->getCurCharHeight()
        : m_pMText->getCharHeight();
    const MTextEditDocument::CursorGeom geom = m_doc.cursorGeometry(m_cursorPos, fallbackH, m_cursorAtWrappedEnd);
    m_currentCursorPos = geom.baselinePos;
    m_currentCursorHeight = geom.height;

    if (updateToOption)
    {
        if (const auto fmt = m_doc.formatAtCursor(m_cursorPos); fmt.has_value())
        {
            syncFormatToContext(*fmt);
        }
        m_pContext->setParaAlignment(m_doc.paragraphAlign(m_cursorPos.para));
        m_pContext->setJustification(m_pMText->getJustification());
        m_pContext->emitDmToOption();
    }
}

void MTextEditor::syncFormatToContext(const MTextCharFormat& fmt)
{
    if (!m_pContext || !m_pMText)
    {
        return;
    }
    m_pContext->setCurFontFamilyName(fmt.fontName);
    m_pContext->setIsBold(fmt.bold);
    m_pContext->setIsItalic(fmt.italic);
    m_pContext->setHasOverline(fmt.overline);
    m_pContext->setHasUnderline(fmt.underline);
    m_pContext->setHasStrikethrough(fmt.strikethrough);
    m_pContext->setCurCharHeight(fmt.height);
    m_pContext->setCurColor(fmt.color);
    m_pContext->setOblique(fmt.slashAngle);
    m_pContext->setWidthFactor(fmt.widthFactor);
    m_pContext->setParaAlignment(m_doc.paragraphAlign(m_cursorPos.para));
    m_pContext->setJustification(m_pMText->getJustification());
}

MTextCharFormat MTextEditor::currentContextFormat(const MTextEditContext* context) const
{
    MTextCharFormat fmt = MTextEditDocument::defaultCharFormat(
        m_pMText ? m_pMText->getStyle() : nullptr,
        m_pMText ? m_pMText->getCharHeight() : DEFAULT_TEXT_HEIGHT);
    if (!context)
    {
        return fmt;
    }

    const QString fontName = context->getCurFontFamilyName();
    if (!fontName.isEmpty())
    {
        fmt.fontName = fontName;
        fmt.isShxFont = fontName.toLower().endsWith(QLatin1String(SHX_POST));
        if (!fmt.isShxFont)
        {
            DmFontManager& fm = DmFontManager::instance();
            if (IDmFont* shx = fm.requestFontByFile(fontName + QLatin1String(SHX_POST), 0, false);
                shx && shx->isShx())
            {
                fmt.isShxFont = true;
            }
        }
    }
    fmt.bold = fmt.isShxFont ? false : context->getIsBold();
    fmt.italic = fmt.isShxFont ? false : context->getIsItalic();
    fmt.color = context->getCurColor();
    if (fmt.color.isByLayer())
    {
        fmt.aciColorIndex = 256;
    }
    else if (fmt.color.isByBlock())
    {
        fmt.aciColorIndex = 0;
    }
    else
    {
        fmt.aciColorIndex.reset();
    }
    fmt.height = std::max(1.0e-9, context->getCurCharHeight());
    fmt.widthFactor = std::max(1.0e-4, context->getWidthFactor());
    fmt.slashAngle = context->getOblique();
    fmt.underline = context->getHasUnderline();
    fmt.strikethrough = context->getHasStrikethrough();
    fmt.overline = context->getHasOverline();
    return fmt;
}

void MTextEditor::applyFormatChange(std::uint32_t mask)
{
    if (!m_pMText || !m_pContext || !hasSelectedChar())
    {
        return;
    }
    const MTextCharFormat target = currentContextFormat(m_pContext);
    m_cmdManager.start("Change text format");
    m_cmdManager.addAndExecuteCmd(
        new MTextEdit_FormatRangeCmd(&m_doc, m_selAnchor, m_selActive, target, mask));
    relayoutAndApplyPreview();
    drawCursorOrCoverBySelectStateImmediately();
    m_cmdManager.done();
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
        updateCursorGeometryAndContext(false);
        drawEditCursorImmediately(true);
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

void MTextEditor::clearSelection()
{
    m_selectRects.clear();
    m_selAnchor = m_cursorPos;
    m_selActive = m_cursorPos;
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
        const GePoint3d newRightBottom(m_rightBottom.x, m_leftTop.y - minHeight, 0.0);
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ResizeCmd(this, newRightBottom));
        m_cmdManager.addAndExecuteCmd(
            new EntitySetParaCmd2<DmMText, double, double>(&DmMText::setHeight, m_pMText, minHeight, defineHeight));
        if (!m_pMText->isJustifyAlignVTop())
        {
            relayoutAndApplyPreview();
        }
    }
}

void MTextEditor::resizing(const GePoint3d& worldPos)
{
    if (!m_pMText)
    {
        return;
    }
    const double minSize = std::max(1.0e-3, currentUnitsPerPixel());
    GePoint3d newRightBottom = m_rightBottom;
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
    relayoutAndApplyPreview();
    if (hasSelectedChar())
    {
        updateSelectRects();
        updateCursorGeometryAndContext(false);
        rebuildOverlays();
    }
    else
    {
        updateCursorGeometryAndContext(false);
        drawEditCursorImmediately(true);
    }
}

void MTextEditor::selecting(const GePoint3d& worldPos)
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    m_selActive = m_doc.hitTest(worldPos, &m_cursorAtWrappedEnd);
    m_cursorPos = m_selActive;
    drawSelectCoverImmediately();
    if (!hasSelectedChar())
    {
        return;
    }
    if (const auto fmt = m_doc.formatOfRangeStart(m_selAnchor, m_selActive); fmt.has_value())
    {
        syncFormatToContext(*fmt);
        m_pContext->emitDmToOption();
    }
}

void MTextEditor::deleteSelectedIntoCurrentCmd()
{
    if (!hasSelectedChar())
    {
        return;
    }
    const MTextPos selStart = std::min(m_selAnchor, m_selActive);
    const MTextPos selEnd = std::max(m_selAnchor, m_selActive);
    MTextDocFragment empty;
    MTextEditParagraph p;
    p.align = m_doc.paragraphAlign(selStart.para);
    empty.paragraphs.push_back(std::move(p));
    m_cmdManager.addAndExecuteCmd(new MTextEdit_ReplaceRangeCmd(
        &m_doc, this, selStart, selEnd, std::move(empty),
        m_cursorPos, m_selAnchor, m_selActive));
    m_selectRects.clear();
}

void MTextEditor::saveSelectedCharsToClipboard() const
{
    if (!m_pMText || !hasSelectedChar())
    {
        return;
    }
    QClipboard* clip = QApplication::clipboard();
    if (!clip)
    {
        return;
    }
    const QString rich = m_doc.serializeRange(m_selAnchor, m_selActive,
                                              m_pMText->getStyle(), m_pMText->getCharHeight());
    const QString plain = m_doc.plainTextRange(m_selAnchor, m_selActive);
    auto* mimeData = new QMimeData();
    mimeData->setData(CLIPBOARD_MTEXT_KEY, rich.toUtf8());
    mimeData->setText(plain);
    clip->setMimeData(mimeData);
}

void MTextEditor::matchSelectedChars(const MTextEditContext* context)
{
    if (!context || !hasSelectedChar())
    {
        return;
    }
    const MTextCharFormat target = currentContextFormat(context);
    m_cmdManager.addAndExecuteCmd(
        new MTextEdit_FormatRangeCmd(&m_doc, m_selAnchor, m_selActive, target, MTextFmt_All));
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
    m_selectRects.clear();
    m_cmdManager.undo();
    relayoutAndApplyPreview();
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
    m_selectRects.clear();
    m_cmdManager.redo();
    relayoutAndApplyPreview();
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
    deleteSelectedIntoCurrentCmd();
    m_cmdManager.done();

    relayoutAndApplyPreview();
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(true);
}

void MTextEditor::keyPressEvent_Paste()
{
    QClipboard* clip = QApplication::clipboard();
    if (!clip || !m_pMText)
    {
        return;
    }
    const QMimeData* data = clip->mimeData();
    MTextDocFragment frag;
    if (data && data->hasFormat(CLIPBOARD_MTEXT_KEY))
    {
        const QString content = QString::fromUtf8(data->data(CLIPBOARD_MTEXT_KEY));
        if (content.isEmpty())
        {
            return;
        }
        frag = MTextEditDocument::fragmentFromMTextContent(
            content, m_pMText->getStyle(), m_pMText->getCharHeight(),
            m_doc.paragraphAlign(std::min(m_selAnchor, m_selActive).para));
    }
    else
    {
        const QString content = clip->text();
        if (content.isEmpty())
        {
            return;
        }
        frag = MTextEditDocument::fragmentFromPlainText(content, currentContextFormat(m_pContext));
        if (!frag.paragraphs.empty())
        {
            frag.paragraphs[0].align = m_doc.paragraphAlign(std::min(m_selAnchor, m_selActive).para);
        }
    }

    const MTextPos repStart = hasSelectedChar() ? std::min(m_selAnchor, m_selActive) : m_cursorPos;
    const MTextPos repEnd = hasSelectedChar() ? std::max(m_selAnchor, m_selActive) : m_cursorPos;
    m_cmdManager.start("paste");
    m_cmdManager.addAndExecuteCmd(new MTextEdit_ReplaceRangeCmd(
        &m_doc, this, repStart, repEnd, std::move(frag),
        m_cursorPos, m_selAnchor, m_selActive));
    m_selectRects.clear();
    relayoutAndApplyPreview();
    updateCursorGeometryAndContext(true);
    increaseHeightIfNotEnough();
    drawEditCursorImmediately(true);
    m_cmdManager.done();
}

void MTextEditor::keyPressEvent_Enter()
{
    const MTextPos repStart = hasSelectedChar() ? std::min(m_selAnchor, m_selActive) : m_cursorPos;
    const MTextPos repEnd = hasSelectedChar() ? std::max(m_selAnchor, m_selActive) : m_cursorPos;
    const DmMTextParagraphAlign align = m_doc.paragraphAlign(repStart.para);

    MTextDocFragment frag;
    MTextEditParagraph p0;
    p0.align = align;
    MTextEditParagraph p1;
    p1.align = align;
    frag.paragraphs.push_back(std::move(p0));
    frag.paragraphs.push_back(std::move(p1));

    m_cmdManager.start("enter");
    m_cmdManager.addAndExecuteCmd(new MTextEdit_ReplaceRangeCmd(
        &m_doc, this, repStart, repEnd, std::move(frag),
        m_cursorPos, m_selAnchor, m_selActive));
    m_selectRects.clear();
    relayoutAndApplyPreview();
    updateCursorGeometryAndContext(true);
    increaseHeightIfNotEnough();
    drawEditCursorImmediately(true);
    m_cmdManager.done();
}

void MTextEditor::keyPressEvent_Left()
{
    clearSelection();
    m_cursorPos = m_doc.moveLeft(m_cursorPos);
    m_cursorAtWrappedEnd = false;
    m_selAnchor = m_cursorPos;
    m_selActive = m_cursorPos;
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(true);
}

void MTextEditor::keyPressEvent_Right()
{
    clearSelection();
    m_cursorPos = m_doc.moveRight(m_cursorPos);
    m_cursorAtWrappedEnd = false;
    m_selAnchor = m_cursorPos;
    m_selActive = m_cursorPos;
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(true);
}

void MTextEditor::keyPressEvent_Down()
{
    clearSelection();
    m_cursorPos = m_doc.moveDown(m_cursorPos, m_currentCursorPos.x, m_cursorAtWrappedEnd);
    m_cursorAtWrappedEnd = false;
    m_selAnchor = m_cursorPos;
    m_selActive = m_cursorPos;
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(true);
}

void MTextEditor::keyPressEvent_Up()
{
    clearSelection();
    m_cursorPos = m_doc.moveUp(m_cursorPos, m_currentCursorPos.x, m_cursorAtWrappedEnd);
    m_cursorAtWrappedEnd = false;
    m_selAnchor = m_cursorPos;
    m_selActive = m_cursorPos;
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(true);
}

void MTextEditor::keyPressEvent_Delete()
{
    if (hasSelectedChar())
    {
        m_cmdManager.start("\"delete\" delete selected");
        deleteSelectedIntoCurrentCmd();
        m_cmdManager.done();
    }
    else
    {
        const MTextPos next = m_doc.moveRight(m_cursorPos);
        if (next == m_cursorPos)
        {
            clearSelection();
            rebuildOverlays();
            return;
        }
        MTextDocFragment empty;
        MTextEditParagraph p;
        p.align = m_doc.paragraphAlign(m_cursorPos.para);
        empty.paragraphs.push_back(std::move(p));
        m_cmdManager.start("delete");
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ReplaceRangeCmd(
            &m_doc, this, m_cursorPos, next, std::move(empty),
            m_cursorPos, m_selAnchor, m_selActive));
        m_cmdManager.done();
    }
    m_selectRects.clear();
    relayoutAndApplyPreview();
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(true);
}

void MTextEditor::keyPressEvent_Backspace()
{
    if (hasSelectedChar())
    {
        m_cmdManager.start("\"backspace\" delete selected");
        deleteSelectedIntoCurrentCmd();
        m_cmdManager.done();
    }
    else
    {
        const MTextPos prev = m_doc.moveLeft(m_cursorPos);
        if (prev == m_cursorPos)
        {
            clearSelection();
            rebuildOverlays();
            return;
        }
        MTextDocFragment empty;
        MTextEditParagraph p;
        p.align = m_doc.paragraphAlign(prev.para);
        empty.paragraphs.push_back(std::move(p));
        m_cmdManager.start("backspace");
        m_cmdManager.addAndExecuteCmd(new MTextEdit_ReplaceRangeCmd(
            &m_doc, this, prev, m_cursorPos, std::move(empty),
            m_cursorPos, m_selAnchor, m_selActive));
        m_cmdManager.done();
    }
    m_selectRects.clear();
    relayoutAndApplyPreview();
    updateCursorGeometryAndContext(true);
    drawEditCursorImmediately(true);
}

void MTextEditor::keyPressEvent_Escape()
{
    if (isMatching())
    {
        m_matchContext.reset();
        m_pContext->setIsMatching(false);
        m_pContext->emitDmToOption();
        updateCursorGeometryAndContext(false);
        drawEditCursorImmediately(true);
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

void MTextEditor::slotTextStyleChanged()
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    m_cmdManager.start("Change text style");
    m_cmdManager.addAndExecuteCmd(new MTextEdit_ChangeStyleCmd(
        m_pMText, &m_doc, this, m_pContext->getCurTextStyle(),
        m_cursorPos, m_selAnchor, m_selActive));
    m_selectRects.clear();
    relayoutAndApplyPreview();
    updateCursorGeometryAndContext(true);
    increaseHeightIfNotEnough();
    drawEditCursorImmediately(true);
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
    relayoutAndApplyPreview();
    if (hasSelectedChar())
    {
        drawSelectCoverImmediately();
    }
    else
    {
        updateCursorGeometryAndContext(false);
        drawEditCursorImmediately(true);
    }
    m_cmdManager.done();
}

void MTextEditor::slotParaAlignmentChanged()
{
    if (!m_pMText || !m_pContext)
    {
        return;
    }
    const int p0 = hasSelectedChar() ? std::min(m_selAnchor.para, m_selActive.para) : m_cursorPos.para;
    const int p1 = hasSelectedChar() ? std::max(m_selAnchor.para, m_selActive.para) : m_cursorPos.para;

    m_cmdManager.start("Change paragraphs alignment");
    m_cmdManager.addAndExecuteCmd(
        new MTextEdit_SetParaAlignCmd(&m_doc, p0, p1, m_pContext->getParaAlignment()));
    relayoutAndApplyPreview();
    if (hasSelectedChar())
    {
        drawSelectCoverImmediately();
    }
    else
    {
        updateCursorGeometryAndContext(false);
        drawEditCursorImmediately(true);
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
