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

/// @file UIBlockListWidget.cpp
/// @brief 块列表控件实现

#include "UIBlockListWidget.h"

#include <QLabel>
#include <QPixmap>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

#include "DmBlock.h"
#include "DmBlockTable.h"
#include "Debug.h"
#include "GuiPreviewWidget.h"

namespace
{
    constexpr int PREVIEW_PANEL_SIZE = 150;
    constexpr int PREVIEW_WIDGET_WIDTH = 140;
    constexpr int PREVIEW_WIDGET_HEIGHT = 125;
    constexpr int PREVIEW_LABEL_Y_OFFSET = 125;
    constexpr int PANEL_SPACING = 5;
    constexpr int BACK_WIDGET_WIDTH = 300;
    constexpr int BACK_WIDGET_INITIAL_HEIGHT = 600;
    constexpr int COL_COUNT = 2;
    const QColor PREVIEW_BACKGROUND(30, 30, 30);
}

ModelWidget::ModelWidget(QWidget* parent)
    : QWidget(parent)
{
}

void ModelWidget::mouseReleaseEvent(QMouseEvent* ev)
{
    Q_UNUSED(ev);
    emit clicked();
}

UIBlockListWidget::UIBlockListWidget(std::function<void(DmBlock*)> onChosen, QWidget* parent, const char* name, Qt::WindowFlags f)
    : QWidget(parent, f)
    , m_pBlockList(nullptr)
    , m_onChosen(std::move(onChosen))
    , m_pScrollArea(new QScrollArea(this))
    , m_pBackWidget(nullptr)
{
    Q_UNUSED(name);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_pScrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff); // 屏蔽滑动条
    m_pScrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_pScrollArea->setFrameShape(QFrame::NoFrame);
    layout->addWidget(m_pScrollArea);
}

UIBlockListWidget::~UIBlockListWidget()
{
}

void UIBlockListWidget::setBlockList(DmBlockTable* blockTable, std::shared_ptr<GsModel> graphics)
{
    m_pBlockList = blockTable;
    m_graphics = std::move(graphics);
    update();
}

DmBlockTable* UIBlockListWidget::getBlockTable()
{
    return m_pBlockList;
}

void UIBlockListWidget::update()
{
    // QScrollArea::setWidget() 会接管并自动销毁旧的内部控件，避免重复创建滚动区造成泄漏
    m_pBackWidget = new QWidget();
    m_pBackWidget->resize(BACK_WIDGET_WIDTH, BACK_WIDGET_INITIAL_HEIGHT);
    m_pScrollArea->setWidget(m_pBackWidget);
    if (!m_pBlockList)
    {
        return;
    }

    std::vector<DmBlock*> visibleBlocks;
    std::vector<const DmBlock*> previewBlocks;
    for (auto block : *m_pBlockList)
    {
        if (!block || block->isErased() || block->isSpaceBlock() || block->isReserved())
        {
            continue;
        }
        const QString blockName = block->getName();
        // 过滤匿名块
        if (blockName.contains(QLatin1Char('*')))
        {
            continue;
        }
        // 过滤以 _ 开头的内部块（如标注箭头块）
        if (blockName.startsWith(QLatin1Char('_')))
        {
            continue;
        }
        visibleBlocks.push_back(block);
        previewBlocks.push_back(block);
    }

    // 批量离屏渲染块缩略图，避免在 QScrollArea 中嵌入多个原生窗口表面
    const double dpr = devicePixelRatioF() > 0.0 ? devicePixelRatioF() : 1.0;
    const std::vector<QImage> thumbnails = GuiPreviewWidget::renderBlockPreviews(
        m_graphics, previewBlocks, QSize(PREVIEW_WIDGET_WIDTH, PREVIEW_WIDGET_HEIGHT), dpr);

    int num = 0;
    for (std::size_t i = 0; i < visibleBlocks.size(); ++i)
    {
        DmBlock* block = visibleBlocks[i];
        ModelWidget* pan = new ModelWidget(m_pBackWidget);
        pan->setObjectName(QStringLiteral("blockItem_%1").arg(block->getName()));
        pan->resize(PREVIEW_PANEL_SIZE, PREVIEW_PANEL_SIZE);
        pan->show();

        if (num % COL_COUNT == 0)
        {
            pan->move(0, (num / COL_COUNT) * PREVIEW_PANEL_SIZE);
        }
        else
        {
            pan->move(PREVIEW_PANEL_SIZE, ((num - 1) / COL_COUNT) * PREVIEW_PANEL_SIZE);
        }

        // 预览缩略图
        auto* preview = new QLabel(pan);
        preview->setObjectName(QStringLiteral("blockPreview_%1").arg(block->getName()));
        preview->resize(PREVIEW_WIDGET_WIDTH, PREVIEW_WIDGET_HEIGHT);
        preview->move(PANEL_SPACING, 0);
        if (i < thumbnails.size() && !thumbnails[i].isNull())
        {
            preview->setPixmap(QPixmap::fromImage(thumbnails[i]));
        }
        else
        {
            QPixmap fallback(PREVIEW_WIDGET_WIDTH, PREVIEW_WIDGET_HEIGHT);
            fallback.fill(PREVIEW_BACKGROUND);
            preview->setPixmap(fallback);
        }
        preview->show();

        // 标题
        QLabel* name = new QLabel(block->getName(), pan);
        name->move(PANEL_SPACING, PREVIEW_LABEL_Y_OFFSET);
        name->show();

        connect(pan, &ModelWidget::clicked, this, [this, block]
        {
            m_pBlockList->activate(block);
            if (m_onChosen)
            {
                m_onChosen(block);
            }
        });

        num++;
    }

    m_pBackWidget->resize(BACK_WIDGET_WIDTH, ((num + 1) / COL_COUNT) * PREVIEW_PANEL_SIZE);
}
