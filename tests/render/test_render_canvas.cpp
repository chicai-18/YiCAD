/// @file test_render_canvas.cpp
/// @brief 画布的后端表面（doc/RENDER_PLAN.md 第 4.7.6 节"视图宿主"，第 9 阶段）
///
/// 画布 GuiDocumentView 是普通的 QWidget（宿主），画到屏幕上的是它里面的后端表面：GL 是 QOpenGLWidget，
/// Vulkan 是 QWindow 加窗口容器、经交换链呈现（画好的图像按 GL 的行序存，复制到交换链图像时上下翻过来）。
/// 出图比对一律经 grabFrame() 画进离屏目标再读回，不经屏幕；这里核对：
/// - 表面的种类跟着图形系统设备的后端走；
/// - 真的显示在屏幕上时，窗口呈现出来的画面与 grabFrame() 的取图一致（PrintWindow 取本窗口的合成内容比对）。
///   要真窗口与桌面合成，CI 的会话里不保证有，只在本机手动跑：YICAD_RENDER_ON_SCREEN=1（GL 与 Vulkan 各一遍）。

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QWindow>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "GsDevice.h"
#include "GuiDocumentView.h"
#include "RenderHarness.h"

using namespace yicad_test;

namespace
{
RenderRequest request(const char* drawing)
{
    RenderRequest r;
    r.drawing = QString::fromUtf8(drawing);
    return r;
}

/// @brief 窗口自己呈现出来的内容（PrintWindow 加 PW_RENDERFULLCONTENT：取桌面合成器里这个窗口的内容，
///        含交换链与 GL 的内容）；不截屏幕，被别的窗口挡住也只取到本窗口，不会取到别的程序的画面
QImage captureWindow(QWidget& widget)
{
#ifdef _WIN32
    const HWND hwnd = reinterpret_cast<HWND>(widget.winId());
    const int width = widget.width();
    const int height = widget.height();
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ old = SelectObject(memory, bitmap);
    constexpr UINT kRenderFullContent = 0x00000002;  // PW_RENDERFULLCONTENT（Windows 8.1 起）
    const bool ok = PrintWindow(hwnd, memory, kRenderFullContent) != FALSE;
    SelectObject(memory, old);
    QImage image = ok ? QImage::fromHBITMAP(bitmap).convertToFormat(QImage::Format_RGB32) : QImage();
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return image;
#else
    (void)widget;
    return QImage();
#endif
}

/// @brief 处理事件约 ms 毫秒（窗口露出、交换链呈现、桌面合成都要走一遍事件循环）
void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
}
}  // namespace

TEST(RenderCanvasTest, 后端表面跟着图形系统的后端)
{
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    const std::shared_ptr<GsDevice> device = GsDevice::current();
    ASSERT_TRUE(device);
    // RenderScene 已经 show() 过，后端表面在第一次显示时建
    EXPECT_EQ(scene.view().hasVulkanSurface(), device->backend() == GsBackend::Vulkan);
}

TEST(RenderCanvasTest, 屏幕上呈现的与取图一致)
{
    if (qEnvironmentVariableIntValue("YICAD_RENDER_ON_SCREEN") == 0)
    {
        GTEST_SKIP() << "要真窗口与截屏，本机手动跑：YICAD_RENDER_ON_SCREEN=1";
    }
    RenderRequest r = request("entities.dxf");
    r.onScreen = true;
    RenderScene scene(r);
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    GuiDocumentView& view = scene.view();
    pump(300);
    ASSERT_TRUE(view.windowHandle() && view.windowHandle()->isExposed()) << "窗口没有露出来";
    // 画几帧，等呈现与桌面合成
    for (int i = 0; i < 5; ++i)
    {
        view.redraw();
        pump(100);
    }
    const QImage onScreen = captureWindow(view);
    ASSERT_FALSE(onScreen.isNull()) << "PrintWindow 失败";
    const QImage grabbed = view.grabFrame();
    ASSERT_EQ(onScreen.size(), grabbed.size());
    // 呈现与取图是同一个 GsView、同样的采样数：上下翻转错了、交换链格式换错了颜色通道都会大面积对不上
    expectSameImage(QStringLiteral("canvas_on_screen"), grabbed, onScreen);
}
