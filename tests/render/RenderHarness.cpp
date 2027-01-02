/// @file RenderHarness.cpp
/// @brief 出图测试的公共部分，见 RenderHarness.h

#include "DmXline.h"
#include "DmRay.h"
#include "DmCircle.h"
#include "DmBlockReference.h"
#include "DmArc.h"
#include "RenderHarness.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>

#include <QColor>
#include <QDir>
#include <QFileInfo>

#include "AppRuntimeService.h"
#include "DmDocument.h"
#include "DmEntity.h"
#include "DmFontManager.h"
#include "DmSettings.h"
#include "EntityTable.h"
#include "GuiDocumentView.h"
#include "IHighlightSource.h"
#include "ISelectionSource.h"
#include "support/DxfTestRuntime.h"

#ifndef YICAD_RENDER_SOURCE_DIR
#error "test_render 需要 YICAD_RENDER_SOURCE_DIR（tests/render 源码目录）"
#endif
#ifndef YICAD_RENDER_OUTPUT_DIR
#error "test_render 需要 YICAD_RENDER_OUTPUT_DIR（比对失败时写实际图像的目录）"
#endif
#ifndef YICAD_DEMO_PLUGIN_DLL
#error "test_render 需要 YICAD_DEMO_PLUGIN_DLL（demo 插件 DLL 的绝对路径，插件实体的用例用）"
#endif
#ifndef YICAD_SUPPORT_DIR
#error "test_render 需要 YICAD_SUPPORT_DIR（YiCAD/support，本机的 SHX 字体放在它的 fonts/）"
#endif

namespace yicad_test
{
namespace
{

/// @brief 一个像素的某个通道差值超过它就算这个像素不同
constexpr int kChannelTolerance = 16;
/// @brief 不同的像素占比超过它就算不一致
constexpr double kMaxDifferentRatio = 0.002;

QString drawingsDir()
{
    return QStringLiteral(YICAD_RENDER_SOURCE_DIR "/drawings");
}

QString baselineDir()
{
    return QStringLiteral(YICAD_RENDER_SOURCE_DIR "/baseline");
}

/// @brief 整个测试进程共用一个插件运行时（DXF 插件与 demo 插件，后者给插件实体的用例）；另把本机的 SHX 字体目录交给字体列表，
///        把当前目录设到参考图纸目录（图像实体按当前目录解析相对路径，见 HostApi::createImage）
class RenderEnvironment : public ::testing::Environment
{
public:
    void SetUp() override
    {
        DMSETTINGS->beginGroup(QStringLiteral("/Paths"));
        m_previousFonts = DMSETTINGS->readEntry(QStringLiteral("/Fonts"));
        DMSETTINGS->writeEntry(QStringLiteral("/Fonts"), QStringLiteral(YICAD_SUPPORT_DIR "/fonts"));
        DMSETTINGS->endGroup();
        AppRuntimeService::instance().invalidateFontCache();
        DmFontManager::instance().invalidateCache();

        m_previousDir = QDir::currentPath();
        QDir::setCurrent(drawingsDir());

        s_runtime = std::make_unique<DxfRuntime>(QStringList{QStringLiteral(YICAD_DEMO_PLUGIN_DLL)});
    }

    void TearDown() override
    {
        s_runtime.reset();
        QDir::setCurrent(m_previousDir);
        DMSETTINGS->beginGroup(QStringLiteral("/Paths"));
        DMSETTINGS->writeEntry(QStringLiteral("/Fonts"), m_previousFonts);
        DMSETTINGS->endGroup();
        AppRuntimeService::instance().invalidateFontCache();
        DmFontManager::instance().invalidateCache();
    }

    static DxfRuntime* runtime() { return s_runtime.get(); }

private:
    QString m_previousFonts;
    QString m_previousDir;
    static std::unique_ptr<DxfRuntime> s_runtime;
};

std::unique_ptr<DxfRuntime> RenderEnvironment::s_runtime;

[[maybe_unused]] ::testing::Environment* const g_environment =
    ::testing::AddGlobalTestEnvironment(new RenderEnvironment);

/// @brief 两张图的差异：不同的像素数、最大通道差，以及标出差异的图
struct ImageDiff
{
    int differing = 0;
    int maxDelta = 0;
    QImage marked;
};

ImageDiff diffImages(const QImage& expected, const QImage& actual)
{
    ImageDiff diff;
    diff.marked = QImage(actual.size(), QImage::Format_RGB32);
    for (int y = 0; y < actual.height(); ++y)
    {
        const auto* e = reinterpret_cast<const QRgb*>(expected.constScanLine(y));
        const auto* a = reinterpret_cast<const QRgb*>(actual.constScanLine(y));
        auto* m = reinterpret_cast<QRgb*>(diff.marked.scanLine(y));
        for (int x = 0; x < actual.width(); ++x)
        {
            const int delta = std::max({std::abs(qRed(e[x]) - qRed(a[x])), std::abs(qGreen(e[x]) - qGreen(a[x])),
                                        std::abs(qBlue(e[x]) - qBlue(a[x]))});
            diff.maxDelta = std::max(diff.maxDelta, delta);
            if (delta > kChannelTolerance)
            {
                ++diff.differing;
                m[x] = qRgb(255, 0, 0);
            }
            else
            {
                const int gray = qGray(a[x]) / 3;
                m[x] = qRgb(gray, gray, gray);
            }
        }
    }
    return diff;
}

/// @brief 把实际图像（与差异图）写到输出目录，返回实际图像的路径
QString writeOutput(const QString& name, const QImage& actual, const QImage* marked)
{
    const QString actualPath = QStringLiteral(YICAD_RENDER_OUTPUT_DIR "/%1.actual.png").arg(name);
    QDir().mkpath(QFileInfo(actualPath).absolutePath());
    actual.save(actualPath);
    if (marked)
    {
        marked->save(QStringLiteral(YICAD_RENDER_OUTPUT_DIR "/%1.diff.png").arg(name));
    }
    return actualPath;
}

}  // namespace

bool requirementMet(RenderRequirement requirement, QString* reason)
{
    switch (requirement)
    {
    case RenderRequirement::None:
        return true;
    case RenderRequirement::ShxFont:
        if (DmFontManager::instance().requestFontByFile(QStringLiteral("txt.shx"), 0, false) == nullptr)
        {
            *reason = QStringLiteral("没有 SHX 字体 txt.shx（放进 YiCAD/support/fonts/ 后运行）");
            return false;
        }
        return true;
    case RenderRequirement::TrueTypeFont:
        if (DmFontManager::instance().requestFontByFile(QStringLiteral("arial.ttf"), 0, false) == nullptr)
        {
            *reason = QStringLiteral("系统没有 Arial 字体");
            return false;
        }
        return true;
    }
    return true;
}

bool ListSelection::isSelected(const DmEntity& entity) const
{
    return std::find(entities.begin(), entities.end(), &entity) != entities.end();
}

bool ListHidden::isHidden(const DmEntity& entity) const
{
    return std::find(entities.begin(), entities.end(), &entity) != entities.end();
}

std::vector<DmEntity*> visibleEntitiesOfType(DmDocument& document, std::initializer_list<Type> types)
{
    std::vector<DmEntity*> found;
    for (DmEntity* entity : *document.activeSpace())
    {
        if (entity->isVisible() && std::find(types.begin(), types.end(), entity->getTypeId()) != types.end())
        {
            found.push_back(entity);
        }
    }
    return found;
}

DxfRuntime* pluginRuntime()
{
    return RenderEnvironment::runtime();
}

RenderScene::RenderScene(const RenderRequest& request)
    : m_document(std::make_unique<DmDocument>())
{
    DxfRuntime* runtime = RenderEnvironment::runtime();
    if (runtime == nullptr || !runtime->loaded())
    {
        m_error = QStringLiteral("DXF 插件没有加载：") + (runtime ? runtime->diagnostics() : QString());
        return;
    }

    const QString path = QDir(drawingsDir()).filePath(request.drawing);
    if (!runtime->readFile(*m_document, path))
    {
        m_error = QStringLiteral("读入失败：%1\n插件消息：%2").arg(path, runtime->messages().join(QLatin1Char('\n')));
        return;
    }
    if (request.selectCircles)
    {
        m_selection.entities = visibleEntitiesOfType(*m_document, {DmCircle::getClassTypeId(), DmBlockReference::getClassTypeId()});
    }
    if (request.highlightArcs)
    {
        m_highlight.entities = visibleEntitiesOfType(*m_document, {DmArc::getClassTypeId()});
    }

    m_view = std::make_unique<GuiDocumentView>(nullptr, Qt::WindowFlags(), m_document.get());
    GuiDocumentView& view = *m_view;
    view.setGridOn(request.grid);
    // 颜色取程序的默认值，不读测试进程的设置
    view.setBackground(QColor(Colors::BACKGROUND));
    view.setGridColor(QColor(Colors::GRID));
    view.setMetaGridColor(QColor(Colors::META_GRID));
    view.setSelectedColor(QColor(Colors::SELECT));
    view.setHighlightColor(QColor(Colors::HIGHLIGHT));
    view.setIsDrawCursor(false);
    view.setDocumentSelectionSource(&m_selection);
    view.setDocumentHighlightSource(&m_highlight);
    view.setHiddenSource(&m_hidden);
    view.resize(request.width, request.height);
    // 不显示在屏幕上，但按可见控件走尺寸流程（尺寸、第一次显示时建后端表面）；取图画进离屏目标再读回（grabFrame），
    // 不经屏幕，GL 与 Vulkan 两个后端是同一条路径
    if (request.onScreen)
    {
        view.setWindowFlags(Qt::FramelessWindowHint);
        view.move(40, 40);
    }
    else
    {
        view.setAttribute(Qt::WA_DontShowOnScreen);
    }
    view.show();
    (void)view.grabFrame();
    // 按有限实体的范围取景：不用 zoomAuto()，射线与构造线会把实体表的范围撑到无穷大
    GeBox3d bounds;
    for (DmEntity* entity : *m_document->activeSpace())
    {
        if (!entity->isVisible() || entity->getTypeId() == DmRay::getClassTypeId() ||
            entity->getTypeId() == DmXline::getClassTypeId())
        {
            continue;
        }
        bounds.merge(entity->boundingBox());
    }
    if (bounds.isEmpty())
    {
        m_error = QStringLiteral("图纸里没有有限大小的实体：") + path;
        return;
    }
    const GePoint3d min = bounds.minPoint();
    const GePoint3d max = bounds.maxPoint();
    const double unitsPerPixel =
        std::max((max.x - min.x) / request.width, (max.y - min.y) / request.height) * request.margin;
    view.setView(min.midPoint(max), unitsPerPixel);
    view.setDraftMode(request.lineWidth);
    // 每帧把场景画完（渐进绘制的预算按实测的 GPU 耗时定，软件渲染慢，会分几帧画；取图只画一帧）
    view.setSceneBudget(std::numeric_limits<std::size_t>::max());
    (void)view.grabFrame();
}

RenderScene::~RenderScene() = default;

QImage RenderScene::grab()
{
    if (!m_view)
    {
        return QImage();
    }
    return m_view->grabFrame();
}

QImage renderDrawing(const RenderRequest& request, QString* error)
{
    RenderScene scene(request);
    if (!scene.error().isEmpty())
    {
        *error = scene.error();
        return QImage();
    }
    QImage image = scene.grab();
    if (image.isNull())
    {
        *error = QStringLiteral("grabFrame 返回空图像");
    }
    return image;
}

void expectMatchesBaseline(const QString& name, const QImage& actual)
{
    ASSERT_FALSE(actual.isNull());
    const QString baselinePath = QDir(baselineDir()).filePath(name + QStringLiteral(".png"));

    if (qEnvironmentVariableIntValue("YICAD_RENDER_UPDATE_BASELINE") != 0)
    {
        QDir().mkpath(QFileInfo(baselinePath).absolutePath());
        ASSERT_TRUE(actual.save(baselinePath)) << baselinePath.toStdString();
        std::printf("已更新基准图像 %s\n", baselinePath.toLocal8Bit().constData());
        return;
    }

    QImage expected(baselinePath);
    if (expected.isNull())
    {
        const QString written = writeOutput(name, actual, nullptr);
        FAIL() << "缺少基准图像 " << baselinePath.toStdString() << "；实际图像已写到 " << written.toStdString()
               << "，确认无误后设 YICAD_RENDER_UPDATE_BASELINE=1 重跑以生成";
    }
    expected = expected.convertToFormat(QImage::Format_RGB32);
    if (expected.size() != actual.size())
    {
        const QString written = writeOutput(name, actual, nullptr);
        FAIL() << "尺寸不同：基准 " << expected.width() << "x" << expected.height() << "，实际 " << actual.width()
               << "x" << actual.height() << "；实际图像见 " << written.toStdString();
    }

    const ImageDiff diff = diffImages(expected, actual);
    const int allowed = static_cast<int>(kMaxDifferentRatio * actual.width() * actual.height());
    if (diff.differing > allowed)
    {
        const QString written = writeOutput(name, actual, &diff.marked);
        ADD_FAILURE() << name.toStdString() << "：" << diff.differing << " 个像素超出容差（允许 " << allowed
                      << "，最大通道差 " << diff.maxDelta << "）；实际图像与差异图见 " << written.toStdString();
    }
}

namespace
{
/// @brief 两张图比对，不同像素超过 allowed 时以 gtest 断言报告并写出图像
void compareImages(const QString& name, const QImage& expected, const QImage& actual, int allowed)
{
    ASSERT_FALSE(expected.isNull());
    ASSERT_FALSE(actual.isNull());
    ASSERT_EQ(expected.size(), actual.size());

    const ImageDiff diff = diffImages(expected, actual);
    if (diff.differing > allowed)
    {
        const QString written = writeOutput(name, actual, &diff.marked);
        expected.save(QStringLiteral(YICAD_RENDER_OUTPUT_DIR "/%1.expected.png").arg(name));
        ADD_FAILURE() << name.toStdString() << "：" << diff.differing << " 个像素超出容差（允许 " << allowed
                      << "，最大通道差 " << diff.maxDelta << "）；实际图像与差异图见 " << written.toStdString();
    }
}
}  // namespace

void expectSameImage(const QString& name, const QImage& expected, const QImage& actual)
{
    compareImages(name, expected, actual, static_cast<int>(kMaxDifferentRatio * actual.width() * actual.height()));
}

void expectIdenticalImage(const QString& name, const QImage& expected, const QImage& actual)
{
    compareImages(name, expected, actual, 0);
}

}  // namespace yicad_test
