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

/// @file GuiCanvasSurface.cpp
/// @brief 画布后端表面的 GL 与 Vulkan 实现

// GLEW 必须先于 Qt 拉入的 gl.h（QOpenGLWidget 会带进来）
#include "GLRhiDevice.h"
#include "GLRhiSurface.h"

#include "GuiCanvasSurface.h"

#include <QCoreApplication>
#include <QCursor>
#include <QMouseEvent>
#include <QOpenGLWidget>
#include <QPlatformSurfaceEvent>
#include <QWheelEvent>
#include <QWidget>
#include <QWindow>

#include "GsDevice.h"
#ifdef YICAD_WITH_VULKAN
#include "VulkanRhiDevice.h"
#include "VulkanRhiSurface.h"
#endif

GuiCanvasSurface::GuiCanvasSurface(std::shared_ptr<GsDevice> device)
    : m_device(std::move(device))
{
}

GuiCanvasSurface::~GuiCanvasSurface() = default;

namespace
{

// ---------------------------------------------------------------------------
// GL：QOpenGLWidget
// ---------------------------------------------------------------------------

/// @brief 在 paintGL 里回调宿主的 QOpenGLWidget；不接收鼠标、不拿焦点，事件直接落在宿主上
class GuiGLCanvas final : public QOpenGLWidget
{
public:
    GuiGLCanvas(QWidget& host, GuiCanvasHost& renderer, int samples)
        : QOpenGLWidget(&host)
        , m_renderer(renderer)
    {
        // 与程序的其他 GL 上下文同一格式（4.3 core，RENDER_PLAN.md 第 4.7.3 节）
        QSurfaceFormat format = GLRhiDevice::surfaceFormat();
        format.setSamples(samples);
        setFormat(format);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintGL() override
    {
        GLRhiWidgetSurface surface(*this);
        m_renderer.renderCanvas(surface, devicePixelRatioF());
    }

private:
    GuiCanvasHost& m_renderer;
};

class GLCanvasSurface final : public GuiCanvasSurface
{
public:
    GLCanvasSurface(std::shared_ptr<GsDevice> device, QWidget& host, GuiCanvasHost& renderer, int samples)
        : GuiCanvasSurface(std::move(device))
        , m_widget(new GuiGLCanvas(host, renderer, samples))
    {
    }

    ~GLCanvasSurface() override { delete m_widget; }

    QWidget* widget() const override { return m_widget; }
    void requestUpdate() override { m_widget->update(); }
    void makeCurrent() override { m_widget->makeCurrent(); }
    void doneCurrent() override { m_widget->doneCurrent(); }
    bool isVulkan() const override { return false; }

private:
    GuiGLCanvas* m_widget;
};

// ---------------------------------------------------------------------------
// Vulkan：QWindow 加窗口容器
// ---------------------------------------------------------------------------

#ifdef YICAD_WITH_VULKAN

/// @brief Vulkan 画布的原生窗口：露出、要画时回调宿主
/// @details 不接收输入、不拿焦点（见 GuiCanvasSurface.h 的说明）。平台插件没有转走、仍落到本窗口的鼠标与滚轮
///          （例如数位板合成的）按宿主的坐标转给宿主。宿主的光标变了跟着设
class GuiVulkanCanvasWindow final : public QWindow
{
public:
    GuiVulkanCanvasWindow(VulkanRhiDevice& device, QWidget& host, GuiCanvasHost& renderer, int samples)
        : m_host(host)
        , m_renderer(renderer)
    {
        setSurfaceType(QSurface::VulkanSurface);
        setFlags(Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
        m_surface = std::make_unique<VulkanRhiWindowSurface>(device, *this, static_cast<std::uint32_t>(samples));
        host.installEventFilter(this);
        setCursor(host.cursor());
    }

    ~GuiVulkanCanvasWindow() override
    {
        // 交换链与 VkSurfaceKHR 要在窗口的本地资源（QWindow 析构）之前销毁
        m_surface.reset();
    }

protected:
    void exposeEvent(QExposeEvent* /*event*/) override
    {
        if (isExposed())
        {
            render();
        }
    }

    bool event(QEvent* event) override
    {
        switch (event->type())
        {
        case QEvent::UpdateRequest:
            render();
            return true;
        case QEvent::Resize:
            if (isExposed() && width() > 0 && height() > 0)
            {
                requestUpdate();
            }
            break;
        case QEvent::PlatformSurface:
            if (static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType()
                == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            {
                m_surface->releaseSwapchain();
            }
            break;
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
        {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            const QPointF local = m_host.mapFromGlobal(mouse->globalPosition());
            QMouseEvent forwarded(mouse->type(), local, local, mouse->globalPosition(), mouse->button(),
                                  mouse->buttons(), mouse->modifiers(), mouse->pointingDevice());
            QCoreApplication::sendEvent(&m_host, &forwarded);
            return true;
        }
        case QEvent::Wheel:
        {
            const auto* wheel = static_cast<QWheelEvent*>(event);
            const QPointF local = m_host.mapFromGlobal(wheel->globalPosition());
            QWheelEvent forwarded(local, wheel->globalPosition(), wheel->pixelDelta(), wheel->angleDelta(),
                                  wheel->buttons(), wheel->modifiers(), wheel->phase(), wheel->inverted(),
                                  wheel->source(), wheel->pointingDevice());
            QCoreApplication::sendEvent(&m_host, &forwarded);
            return true;
        }
        default:
            break;
        }
        return QWindow::event(event);
    }

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == &m_host && event->type() == QEvent::CursorChange)
        {
            setCursor(m_host.cursor());
        }
        return false;
    }

private:
    void render()
    {
        if (isExposed())
        {
            m_renderer.renderCanvas(*m_surface, devicePixelRatio());
        }
    }

    QWidget& m_host;
    GuiCanvasHost& m_renderer;
    std::unique_ptr<VulkanRhiWindowSurface> m_surface;
};

class VulkanCanvasSurface final : public GuiCanvasSurface
{
public:
    VulkanCanvasSurface(std::shared_ptr<GsDevice> device, VulkanRhiDevice& vulkan, QWidget& host,
                        GuiCanvasHost& renderer, int samples)
        : GuiCanvasSurface(std::move(device))
    {
        m_window = new GuiVulkanCanvasWindow(vulkan, host, renderer, samples);
        // 容器接管窗口；开鼠标跟踪：平台插件转给容器的悬停移动要能（经 QWidget 的默认处理不接受）传到宿主
        m_container = QWidget::createWindowContainer(m_window, &host);
        m_container->setMouseTracking(true);
        m_container->setFocusPolicy(Qt::NoFocus);
    }

    ~VulkanCanvasSurface() override
    {
        // 容器析构时删除窗口，窗口先放掉交换链；设备（基类持有）这时还在
        delete m_container;
    }

    QWidget* widget() const override { return m_container; }
    void requestUpdate() override { m_window->requestUpdate(); }
    void makeCurrent() override {}
    void doneCurrent() override {}
    bool isVulkan() const override { return true; }

private:
    GuiVulkanCanvasWindow* m_window = nullptr;
    QWidget* m_container = nullptr;
};

#endif  // YICAD_WITH_VULKAN

}  // namespace

std::unique_ptr<GuiCanvasSurface> GuiCanvasSurface::create(QWidget& host, GuiCanvasHost& renderer, int samples)
{
    std::shared_ptr<GsDevice> device = GsDevice::acquire();
#ifdef YICAD_WITH_VULKAN
    if (device && device->backend() == GsBackend::Vulkan)
    {
        auto& vulkan = static_cast<VulkanRhiDevice&>(device->rhi());
        return std::make_unique<VulkanCanvasSurface>(std::move(device), vulkan, host, renderer, samples);
    }
#endif
    return std::make_unique<GLCanvasSurface>(std::move(device), host, renderer, samples);
}
