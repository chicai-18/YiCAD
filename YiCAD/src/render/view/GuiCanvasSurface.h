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

/// @file GuiCanvasSurface.h
/// @brief 画布的后端表面（RENDER_PLAN.md 第 4.7.6 节"视图宿主"）
///
/// 画布拆成两部分：宿主是普通的 QWidget（GuiDocumentView、GuiPreviewWidget），负责事件、相机与 IDocumentView；
/// 后端表面是宿主里铺满它的子控件，只负责"什么时候画、画到哪里"：
/// - GL：QOpenGLWidget，在 paintGL 里画到它的帧缓冲。不接收鼠标（WA_TransparentForMouseEvents），鼠标直接落到宿主上；
/// - Vulkan：VulkanSurface 类型的 QWindow 经 QWidget::createWindowContainer 嵌入，画到它的交换链。窗口带
///   Qt::WindowTransparentForInput 与 Qt::WindowDoesNotAcceptFocus：Qt 的 Windows 平台插件把它收到的鼠标、滚轮
///   交给不带这个标志的父窗口，再按控件分派到容器、传到宿主；它不拿键盘焦点，按键与输入法照旧落在宿主（或主窗口）上。
///   容器开着鼠标跟踪，悬停的移动也传得到宿主。宿主的光标同步到窗口上。
/// 全部画布共用进程里的一个图形系统设备（GsDevice），表面的种类按它的后端定。

#ifndef GUICANVASSURFACE_H
#define GUICANVASSURFACE_H

#include <memory>

class QWidget;
class GsDevice;
class RhiSurface;

/// @brief 宿主：表面要画一帧时回调它
class GuiCanvasHost
{
public:
    virtual ~GuiCanvasHost() = default;
    /// @brief 画一帧到这个表面（GL 在 paintGL 里，上下文已是当前的）
    /// @param dpr 设备像素比
    virtual void renderCanvas(RhiSurface& surface, double dpr) = 0;
};

/// @brief 画布的后端表面，见文件说明
class GuiCanvasSurface
{
public:
    /// @brief 按图形系统设备的后端建表面，作为 host 的子控件；samples 是多重采样数
    /// @details 先取设备（GsDevice::acquire）定后端并持有它；取不到时建 GL 表面（画的时候照样失败、不画）
    static std::unique_ptr<GuiCanvasSurface> create(QWidget& host, GuiCanvasHost& renderer, int samples);

    virtual ~GuiCanvasSurface();
    GuiCanvasSurface(const GuiCanvasSurface&) = delete;
    GuiCanvasSurface& operator=(const GuiCanvasSurface&) = delete;

    /// @brief 放进宿主布局的子控件
    virtual QWidget* widget() const = 0;
    /// @brief 请求画下一帧（合并到事件循环里）
    virtual void requestUpdate() = 0;
    /// @brief 让表面的上下文成为当前（GL 读本表面帧里写的时间戳要它）；Vulkan 什么也不做
    virtual void makeCurrent() = 0;
    virtual void doneCurrent() = 0;
    /// @brief 是不是 Vulkan 表面
    virtual bool isVulkan() const = 0;

protected:
    explicit GuiCanvasSurface(std::shared_ptr<GsDevice> device);

    std::shared_ptr<GsDevice> m_device;  ///< 定后端时取的设备，表面在时一直持有
};

#endif // GUICANVASSURFACE_H
