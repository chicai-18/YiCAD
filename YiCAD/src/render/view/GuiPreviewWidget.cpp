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

/// @file GuiPreviewWidget.cpp
/// @brief 预览控件的实现

#include "GuiPreviewWidget.h"

#include <algorithm>
#include <cmath>

#include <QColor>
#include <QVBoxLayout>

#include "DmBlock.h"
#include "DmEntity.h"
#include "DmEntityGroup.h"
#include "EntityTable.h"
#include "GsModel.h"
#include "GsView.h"
#include "Math2d.h"

namespace
{
/// @brief 与画布相同的多重采样数（图形系统按表面的采样数画场景）
constexpr int kPreviewSamples = 4;

/// @brief 计算块定义在定义坐标系下的有效包围盒
bool computeBlockBounds(const DmBlock* block, GePoint3d& minCorner, GePoint3d& maxCorner)
{
    if (!block)
    {
        return false;
    }
    bool hasBounds = false;
    for (DmEntity* e : block->getEntityTable())
    {
        if (!e || e->isErased() || !e->isVisible())
        {
            continue;
        }
        const GeBox3d& box = e->boundingBox();
        if (box.isEmpty())
        {
            continue;
        }
        const GePoint3d lo = box.minPoint();
        const GePoint3d hi = box.maxPoint();
        if (!hasBounds)
        {
            minCorner = lo;
            maxCorner = hi;
            hasBounds = true;
        }
        else
        {
            minCorner = GePoint3d(std::min(minCorner.x, lo.x), std::min(minCorner.y, lo.y), std::min(minCorner.z, lo.z));
            maxCorner = GePoint3d(std::max(maxCorner.x, hi.x), std::max(maxCorner.y, hi.y), std::max(maxCorner.z, hi.z));
        }
    }
    return hasBounds;
}

/// @brief 根据包围盒与控件逻辑像素尺寸计算适屏相机参数
bool computeFitCamera(const GePoint3d& lo, const GePoint3d& hi, int width, int height,
                      GePoint3d& center, double& worldPerPixel)
{
    if (width <= 0 || height <= 0)
    {
        return false;
    }
    const double sx = std::max(hi.x - lo.x, 0.0);
    const double sy = std::max(hi.y - lo.y, 0.0);
    if (sx <= DM_TOLERANCE && sy <= DM_TOLERANCE)
    {
        return false;
    }
    // 与原先相同：内容恰好铺满控件，不留边
    center = lo.midPoint(hi);
    worldPerPixel = std::max(sx / width, sy / height);
    return true;
}
}

GuiPreviewWidget::GuiPreviewWidget(QWidget* parent, Qt::WindowFlags f)
    : QWidget(parent, f)
    , m_view(std::make_unique<GsView>())
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
}

GuiPreviewWidget::~GuiPreviewWidget()
{
    // 图形系统的资源放进设备的延迟释放队列，不需要当前上下文；表面最后放（它持有设备）
    m_view->release();
    m_canvas.reset();
    // 容器由使用者负责释放
}

void GuiPreviewWidget::showEvent(QShowEvent* e)
{
    if (!m_canvas)
    {
        m_canvas = GuiCanvasSurface::create(*this, *this, kPreviewSamples);
        layout()->addWidget(m_canvas->widget());
        m_canvas->widget()->show();
        redraw();
    }
    QWidget::showEvent(e);
}

void GuiPreviewWidget::setContainer(DmEntityGroup* container)
{
    m_container = container;
    m_block = nullptr;
    syncContainerModel();
    if (m_model)
    {
        m_model->invalidate();
    }
    redraw();
}

void GuiPreviewWidget::setBlock(std::shared_ptr<GsModel> model, const DmBlock* block)
{
    m_container = nullptr;
    m_modelContainer = nullptr;
    m_block = block;
    m_hasBlockBounds = computeBlockBounds(block, m_blockMin, m_blockMax);
    if (!model && block)
    {
        // 没有文档的图形模型：为这个块建一个只有它的模型（块的共享几何在其中编译）
        model = std::make_shared<GsModel>(static_cast<const DmEntityGroup*>(nullptr));
    }
    m_model = std::move(model);
    m_view->setBlock(m_model, block);
    redraw();
}

QImage GuiPreviewWidget::renderBlockPreview(std::shared_ptr<GsModel> model, const DmBlock* block,
                                            const QSize& size, double dpr, const DmColor& background)
{
    const std::vector<QImage> images =
        renderBlockPreviews(std::move(model), {block}, size, dpr, background);
    return images.empty() ? QImage() : images.front();
}

std::vector<QImage> GuiPreviewWidget::renderBlockPreviews(std::shared_ptr<GsModel> model,
                                                          const std::vector<const DmBlock*>& blocks,
                                                          const QSize& size, double dpr,
                                                          const DmColor& background)
{
    std::vector<QImage> results(blocks.size());
    if (blocks.empty() || size.width() <= 0 || size.height() <= 0)
    {
        return results;
    }

    const double effectiveDpr = dpr > 0.0 ? dpr : 1.0;
    const auto pixelW = static_cast<std::uint32_t>(std::max(1L, std::lround(size.width() * effectiveDpr)));
    const auto pixelH = static_cast<std::uint32_t>(std::max(1L, std::lround(size.height() * effectiveDpr)));

    if (!model)
    {
        model = std::make_shared<GsModel>(static_cast<const DmEntityGroup*>(nullptr));
    }

    GsViewStyle style;
    style.background = QColor(background.red(), background.green(), background.blue(), background.alpha());

    GsView view;
    for (std::size_t i = 0; i < blocks.size(); ++i)
    {
        const DmBlock* block = blocks[i];
        GePoint3d center = GePoint3d::kOrigin;
        double worldPerPixel = 1.0;
        GePoint3d lo;
        GePoint3d hi;
        if (computeBlockBounds(block, lo, hi))
        {
            computeFitCamera(lo, hi, size.width(), size.height(), center, worldPerPixel);
        }
        view.setBlock(model, block);
        view.setStyle(style);
        view.setCamera(center, worldPerPixel);
        view.overlay().clear();
        QImage image = view.renderImage(pixelW, pixelH, kPreviewSamples, effectiveDpr);
        if (!image.isNull())
        {
            image.setDevicePixelRatio(effectiveDpr);
        }
        results[i] = std::move(image);
    }
    view.release();
    return results;
}

void GuiPreviewWidget::syncContainerModel()
{
    if (m_block)
    {
        return;
    }
    if (m_container != m_modelContainer || !m_model)
    {
        m_modelContainer = m_container;
        m_model = std::make_shared<GsModel>(m_container);
        m_view->setModel(m_model, false);
    }
}

void GuiPreviewWidget::zoomAuto()
{
    redraw();
}

void GuiPreviewWidget::redraw()
{
    if (m_canvas)
    {
        m_canvas->requestUpdate();
    }
}

void GuiPreviewWidget::specifyModified()
{
    if (m_model && !m_block)
    {
        m_model->invalidate();
    }
    redraw();
}

bool GuiPreviewWidget::contentBounds(GePoint3d& minCorner, GePoint3d& maxCorner) const
{
    if (m_block)
    {
        minCorner = m_blockMin;
        maxCorner = m_blockMax;
        return m_hasBlockBounds;
    }
    if (!m_container)
    {
        return false;
    }
    const GeBox3d& box = m_container->boundingBox();
    if (box.isEmpty())
    {
        return false;
    }
    minCorner = box.minPoint();
    maxCorner = box.maxPoint();
    return true;
}

void GuiPreviewWidget::fitCamera()
{
    GePoint3d lo;
    GePoint3d hi;
    if (!contentBounds(lo, hi))
    {
        return;
    }
    computeFitCamera(lo, hi, width(), height(), m_center, m_worldPerPixel);
}

void GuiPreviewWidget::renderCanvas(RhiSurface& surface, double dpr)
{
    syncContainerModel();
    fitCamera();
    GsViewStyle style;
    style.background = QColor(m_background.red(), m_background.green(), m_background.blue(), m_background.alpha());
    m_view->setStyle(style);
    m_view->setCamera(m_center, m_worldPerPixel);
    m_view->overlay().clear();
    m_view->render(surface, dpr);
}

void GuiPreviewWidget::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    redraw();
}
