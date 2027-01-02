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
#include <QTemporaryDir>
#include <QWindow>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmCircle.h"
#include "DmDocument.h"
#include "DmEntityGroup.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "DmLineTypeTable.h"
#include "DmMText.h"
#include "DmPolyline.h"
#include "DmSolid.h"
#include "DmTextStyleTable.h"
#include "FilterOcdIO.h"
#include "GsDevice.h"
#include "GsModel.h"
#include "GsView.h"
#include "GuiDocumentView.h"
#include "GuiOverlayPrimitive.h"
#include "GuiPreviewWidget.h"
#include "MTextData.h"
#include "RenderHarness.h"
#include "SolidData.h"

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

TEST(RenderCanvasTest, 嵌套块批量离屏缩略图与保存重读后均包含前景几何)
{
    auto buildDoc = [](DmDocument& doc)
    {
        doc.initDoc();
        DmLayer* layer0 = doc.getLayerTable()->find(QStringLiteral("0"));
        const DmPen byLayerPen(DmColor::byLayer(), DM::WidthByLayer,
                               doc.getLineTypeTable()->getLineTypeByLayer());

        auto* block1 = new DmBlock(&doc, DmBlockData(QStringLiteral("1"), GePoint3d(0.0, 0.0, 0.0), false));
        doc.getBlockTable()->add_direct(block1);

        std::vector<double> lineWeights(8, 0.0);
        auto* poly = new DmPolyline(
            nullptr,
            PolylineData({GePoint3d(-60.0, -40.0, 0.0), GePoint3d(60.0, -40.0, 0.0), GePoint3d(60.0, 40.0, 0.0), GePoint3d(-60.0, 40.0, 0.0)},
                         {0.0, 0.0, 0.0, 0.0}, lineWeights, true));
        poly->setDocument(&doc);
        poly->setLayer(layer0);
        poly->setPen(byLayerPen);
        poly->update();
        ASSERT_TRUE(block1->getEntityTable().add_direct(poly));

        auto* circle = new DmCircle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 50.0));
        circle->setDocument(&doc);
        circle->setLayer(layer0);
        circle->setPen(byLayerPen);
        circle->update();
        ASSERT_TRUE(block1->getEntityTable().add_direct(circle));

        auto* block2 = new DmBlock(&doc, DmBlockData(QStringLiteral("2"), GePoint3d(0.0, 0.0, 0.0), false));
        doc.getBlockTable()->add_direct(block2);

        auto* nestedRef = new DmBlockReference(
            nullptr,
            DmBlockReferenceData(QStringLiteral("1"), GePoint3d(-20.0, -5.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                                 GeVector3d(0.0, 0.0, 0.0)));
        nestedRef->setDocument(&doc);
        nestedRef->setLayer(layer0);
        nestedRef->setPen(byLayerPen);
        nestedRef->update();
        ASSERT_TRUE(block2->getEntityTable().add_direct(nestedRef));

        auto* line1 = new DmLine(nullptr, LineData(GePoint3d(-30.0, 30.0, 0.0), GePoint3d(-45.0, -10.0, 0.0)));
        line1->setDocument(&doc);
        line1->setLayer(layer0);
        line1->setPen(byLayerPen);
        line1->update();
        ASSERT_TRUE(block2->getEntityTable().add_direct(line1));

        auto* line2 = new DmLine(nullptr, LineData(GePoint3d(-45.0, -10.0, 0.0), GePoint3d(0.0, 0.0, 0.0)));
        line2->setDocument(&doc);
        line2->setLayer(layer0);
        line2->setPen(byLayerPen);
        line2->update();
        ASSERT_TRUE(block2->getEntityTable().add_direct(line2));

        auto* topRef = new DmBlockReference(
            nullptr,
            DmBlockReferenceData(QStringLiteral("2"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                                 GeVector3d(0.0, 0.0, 0.0)));
        topRef->setDocument(&doc);
        topRef->setLayer(layer0);
        topRef->setPen(byLayerPen);
        topRef->update();
        ASSERT_TRUE(doc.modelSpace()->add_direct(topRef));
    };

    auto verifyPreviews = [](DmDocument& doc)
    {
        auto model = std::make_shared<GsModel>(doc);
        DmBlock* b1 = doc.getBlockTable()->find(QStringLiteral("1"));
        DmBlock* b2 = doc.getBlockTable()->find(QStringLiteral("2"));
        ASSERT_NE(b1, nullptr);
        ASSERT_NE(b2, nullptr);

        const QSize thumbSize(140, 125);
        const std::vector<QImage> images =
            GuiPreviewWidget::renderBlockPreviews(model, {b1, b2}, thumbSize, 1.0, DmColor(30, 30, 30, 255));
        ASSERT_EQ(images.size(), 2u);

        for (std::size_t i = 0; i < images.size(); ++i)
        {
            const QImage& img = images[i];
            ASSERT_FALSE(img.isNull()) << "block index " << i;
            EXPECT_EQ(img.size(), thumbSize) << "block index " << i;
            int bgCount = 0;
            int fgCount = 0;
            for (int y = 0; y < img.height(); ++y)
            {
                for (int x = 0; x < img.width(); ++x)
                {
                    const QColor c = img.pixelColor(x, y);
                    if (c.red() == 30 && c.green() == 30 && c.blue() == 30)
                    {
                        ++bgCount;
                    }
                    else if (c.red() > 100 && c.green() > 100 && c.blue() > 100)
                    {
                        ++fgCount;
                    }
                }
            }
            EXPECT_GT(bgCount, 10000) << "block index " << i;
            EXPECT_GT(fgCount, 500) << "block index " << i;
        }
    };

    DmDocument doc;
    buildDoc(doc);
    verifyPreviews(doc);

    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QString ycdPath = tempDir.filePath(QStringLiteral("nested_blocks.ycd"));
    ASSERT_TRUE(doc.writeFile(ycdPath, FilterOcdIO::kExportFormat).ok());

    DmDocument reloaded;
    reloaded.initDoc();
    ASSERT_TRUE(reloaded.readNativeFile(ycdPath).ok());
    verifyPreviews(reloaded);
}

TEST(RenderCanvasTest, 主画布四层叠色与非持有借用预览)
{
    struct TrackedMText : public DmMText
    {
        bool& destroyed;

        TrackedMText(const MTextData& data, bool& flag)
            : DmMText(nullptr, data)
            , destroyed(flag)
        {
        }

        ~TrackedMText() override { destroyed = true; }
    };

    DmDocument doc;
    doc.initDoc();
    DmLayer* layer0 = doc.getLayerTable()->find(QStringLiteral("0"));
    DmTextStyle* style = doc.getTextStyleTable()->getActive();
    ASSERT_NE(layer0, nullptr);
    ASSERT_NE(style, nullptr);

    // 第 1 层（Scene）：红色实心矩形，覆盖 (120, 100) - (280, 200)
    auto* sceneSolid = new DmSolid(
        nullptr,
        SolidData({GePoint3d(120.0, 100.0, 0.0), GePoint3d(280.0, 100.0, 0.0), GePoint3d(280.0, 200.0, 0.0), GePoint3d(120.0, 200.0, 0.0)}));
    sceneSolid->setDocument(&doc);
    sceneSolid->setLayer(layer0);
    sceneSolid->setPen(DmPen(DmColor(200, 40, 40), DM::Width00, doc.getLineTypeTable()->getLineTypeByLayer()));
    sceneSolid->update();
    ASSERT_TRUE(doc.modelSpace()->add_direct(sceneSolid));

    GuiDocumentView view(nullptr, Qt::WindowFlags(), &doc);
    view.setGridOn(false);
    view.setBackground(QColor(30, 30, 30, 255));
    view.setIsDrawCursor(false);
    view.setDraftMode(true);
    view.resize(400, 300);
    const GePoint3d viewCenter(200.0, 150.0, 0.0);
    view.setView(viewCenter, 1.0);

    const double dpr = view.devicePixelRatioF() > 0.0 ? view.devicePixelRatioF() : 1.0;
    auto worldToPx = [&](const QImage& img, const GePoint3d& world) -> QPoint
    {
        const double logicalW = static_cast<double>(img.width()) / dpr;
        const double logicalH = static_cast<double>(img.height()) / dpr;
        const double lx = (world.x - viewCenter.x) + logicalW * 0.5;
        const double ly = logicalH * 0.5 - (world.y - viewCenter.y);
        return QPoint(std::clamp(static_cast<int>(std::lround(lx * dpr)), 0, img.width() - 1),
                      std::clamp(static_cast<int>(std::lround(ly * dpr)), 0, img.height() - 1));
    };
    auto expectNearColor = [&](const QImage& img, const GePoint3d& world, const QColor& expected, const char* label)
    {
        const QPoint pt = worldToPx(img, world);
        const QColor actual = img.pixelColor(pt);
        EXPECT_NEAR(actual.red(), expected.red(), 4) << label << " at (" << pt.x() << "," << pt.y() << ")";
        EXPECT_NEAR(actual.green(), expected.green(), 4) << label << " at (" << pt.x() << "," << pt.y() << ")";
        EXPECT_NEAR(actual.blue(), expected.blue(), 4) << label << " at (" << pt.x() << "," << pt.y() << ")";
    };
    auto countMatchingInWorldRect = [&](const QImage& img, double x0, double y0, double x1, double y1,
                                        const QColor& target, int tol) -> int
    {
        const QPoint pA = worldToPx(img, GePoint3d(x0, y1, 0.0));
        const QPoint pB = worldToPx(img, GePoint3d(x1, y0, 0.0));
        const int minX = std::min(pA.x(), pB.x());
        const int maxX = std::max(pA.x(), pB.x());
        const int minY = std::min(pA.y(), pB.y());
        const int maxY = std::max(pA.y(), pB.y());
        int count = 0;
        for (int y = minY; y <= maxY; ++y)
        {
            for (int x = minX; x <= maxX; ++x)
            {
                const QColor c = img.pixelColor(x, y);
                if (std::abs(c.red() - target.red()) <= tol && std::abs(c.green() - target.green()) <= tol
                    && std::abs(c.blue() - target.blue()) <= tol)
                {
                    ++count;
                }
            }
        }
        return count;
    };

    // 第 3 层（Transient）：拥有型预览亮绿粗线 + 非持有借用黄色多行文字
    auto* ownedGreenLine = new DmLine(nullptr, LineData(GePoint3d(145.0, 130.0, 0.0), GePoint3d(255.0, 130.0, 0.0)));
    ownedGreenLine->setDocument(&doc);
    ownedGreenLine->setLayer(layer0);
    ownedGreenLine->setPen(DmPen(DmColor(0, 255, 0), DM::Width17, doc.getLineTypeTable()->getLineTypeByLayer()));
    ownedGreenLine->update();
    view.getPreviewContainer()->addEntity(ownedGreenLine);
    view.specifyPreviewModified();

    bool destroyed = false;
    MTextData mtextData(GePoint3d(145.0, 184.0, 0.0), 16.0, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 110.0,
                        QStringLiteral("\\c65535;HHHHHH"), style, 0.0);
    auto borrowedText = std::make_unique<TrackedMText>(mtextData, destroyed);
    borrowedText->setDocument(&doc);
    borrowedText->setLayer(layer0);
    borrowedText->setPen(DmPen(DmColor(255, 255, 0), DM::Width00, doc.getLineTypeTable()->getLineTypeByLayer()));
    borrowedText->update();
    EXPECT_TRUE(std::isfinite(borrowedText->getMin().x));
    EXPECT_TRUE(std::isfinite(borrowedText->getMax().x));
    ASSERT_GT(borrowedText->getMin().y, 145.0) << "单行测试文字不应换行压到下方绿线";
    view.setBorrowedPreviewEntity(borrowedText.get());

    // 第 2 层（Underlay）与第 4 层（Overlay）
    auto makeOverlays = [](bool withCursor) -> std::vector<GuiOverlayItem>
    {
        std::vector<GuiOverlayItem> items;
        // 半透明底板（Underlay）
        items.push_back({GuiOverlayLayer::Underlay, GuiOverlayKind::FillRect, GePoint3d(140.0, 110.0, 0.0),
                         GePoint3d(260.0, 190.0, 0.0), QColor(100, 100, 100, 80)});
        // 1px 细边框（Overlay）
        const QColor borderColor(210, 210, 210, 200);
        items.push_back({GuiOverlayLayer::Overlay, GuiOverlayKind::Line, GePoint3d(140.0, 110.0, 0.0),
                         GePoint3d(260.0, 110.0, 0.0), borderColor, 1.0});
        items.push_back({GuiOverlayLayer::Overlay, GuiOverlayKind::Line, GePoint3d(260.0, 110.0, 0.0),
                         GePoint3d(260.0, 190.0, 0.0), borderColor, 1.0});
        items.push_back({GuiOverlayLayer::Overlay, GuiOverlayKind::Line, GePoint3d(260.0, 190.0, 0.0),
                         GePoint3d(140.0, 190.0, 0.0), borderColor, 1.0});
        items.push_back({GuiOverlayLayer::Overlay, GuiOverlayKind::Line, GePoint3d(140.0, 190.0, 0.0),
                         GePoint3d(140.0, 110.0, 0.0), borderColor, 1.0});
        // 半透明选区遮罩（Overlay）：覆盖绿线与黄字右半部分
        items.push_back({GuiOverlayLayer::Overlay, GuiOverlayKind::FillRect, GePoint3d(200.0, 115.0, 0.0),
                         GePoint3d(255.0, 188.0, 0.0), QColor(121, 144, 169, 100)});
        // 白色光标（Overlay）
        if (withCursor)
        {
            items.push_back({GuiOverlayLayer::Overlay, GuiOverlayKind::Line, GePoint3d(185.0, 118.0, 0.0),
                             GePoint3d(185.0, 185.0, 0.0), QColor(255, 255, 255, 255), 3.0});
        }
        return items;
    };

    view.setToolOverlays(makeOverlays(true));
    const QImage full = view.grabFrame();
    ASSERT_FALSE(full.isNull());

    const QColor pureRed(200, 40, 40);
    const QColor redPlusUnderlay(169, 59, 59);
    const QColor pureGreen(0, 255, 0);
    const QColor greenPlusMask(47, 211, 66);
    const QColor underlayPlusMask(150, 92, 102);
    const QColor pureYellow(255, 255, 0);
    const QColor yellowPlusMask(202, 211, 66);
    const QColor pureWhite(255, 255, 255);

    expectNearColor(full, GePoint3d(130.0, 150.0, 0.0), pureRed, "Scene 裸露区");
    expectNearColor(full, GePoint3d(160.0, 145.0, 0.0), redPlusUnderlay, "Scene + Underlay 底板");
    expectNearColor(full, GePoint3d(165.0, 130.0, 0.0), pureGreen, "拥有型预览绿线左半");
    expectNearColor(full, GePoint3d(225.0, 130.0, 0.0), greenPlusMask, "拥有型预览绿线右半 + Overlay 遮罩");
    expectNearColor(full, GePoint3d(225.0, 145.0, 0.0), underlayPlusMask, "Scene + Underlay + Overlay 遮罩空白区");
    expectNearColor(full, GePoint3d(185.0, 145.0, 0.0), pureWhite, "Overlay 白色光标");

    EXPECT_GT(countMatchingInWorldRect(full, 145.0, 150.0, 195.0, 188.0, pureYellow, 6), 10)
        << "借用 DmMText 左半应在 Underlay 之上呈现纯黄字形";
    EXPECT_GT(countMatchingInWorldRect(full, 205.0, 150.0, 250.0, 188.0, yellowPlusMask, 8), 10)
        << "借用 DmMText 右半应与 Overlay 半透明遮罩混合";
    EXPECT_EQ(countMatchingInWorldRect(full, 205.0, 150.0, 250.0, 188.0, pureYellow, 6), 0)
        << "借用 DmMText 右半不应漏出未混合的纯黄像素";

    // 仅更新叠层（移除光标）不应重画场景底图
    view.setToolOverlays(makeOverlays(false));
    const QImage noCursor = view.grabFrame();
    EXPECT_FALSE(view.graphicsView().lastFrameRedrewScene());
    expectNearColor(noCursor, GePoint3d(185.0, 145.0, 0.0), redPlusUnderlay, "移除光标后恢复底板混合色");

    // 拥有型预览清空不应影响借用预览
    view.getPreviewContainer()->clear();
    view.specifyPreviewModified();
    const QImage noOwnedLine = view.grabFrame();
    expectNearColor(noOwnedLine, GePoint3d(165.0, 130.0, 0.0), redPlusUnderlay, "拥有型预览清空后绿线消失");
    EXPECT_GT(countMatchingInWorldRect(noOwnedLine, 145.0, 150.0, 195.0, 188.0, pureYellow, 6), 10)
        << "拥有型预览清空不应影响借用 DmMText";
    EXPECT_FALSE(destroyed);

    // clearBorrowedPreview() 不 delete 实体
    view.clearBorrowedPreview();
    EXPECT_FALSE(destroyed);
    const QImage noBorrowedText = view.grabFrame();
    EXPECT_EQ(countMatchingInWorldRect(noBorrowedText, 145.0, 150.0, 195.0, 188.0, pureYellow, 6), 0);

    // clearToolOverlays() 不重画场景底图，画面恢复纯红 Scene
    view.clearToolOverlays();
    const QImage sceneOnly = view.grabFrame();
    EXPECT_FALSE(view.graphicsView().lastFrameRedrewScene());
    expectNearColor(sceneOnly, GePoint3d(160.0, 145.0, 0.0), pureRed, "清空叠层后左区恢复纯红 Scene");
    expectNearColor(sceneOnly, GePoint3d(225.0, 145.0, 0.0), pureRed, "清空叠层后右区恢复纯红 Scene");

    // 视图析构不 delete 仍挂接的借用实体
    {
        GuiDocumentView tempView(nullptr, Qt::WindowFlags(), &doc);
        tempView.setBorrowedPreviewEntity(borrowedText.get());
    }
    EXPECT_FALSE(destroyed);
}
