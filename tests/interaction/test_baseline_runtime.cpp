/// @file test_baseline_runtime.cpp
/// @brief 基准图纸的运行期数据（doc/BASELINE.md 第 4 节，渲染方案 RENDER_PLAN.md 0.1 步）
///
/// 设置环境变量 YICAD_BENCHMARK_DIR 指向 tools/gen_benchmark_drawings.py 的输出目录时运行，
/// 否则跳过；CI 不设置它。要在有显卡与显示环境的开发机上跑：用例打开一个真实的 UIView 窗口，
/// 经本机显卡绘制（不是 test_render 的 Mesa 软件渲染）。
///
/// 对每份图纸依次做，用代码调用而不经过鼠标事件：
/// - 经 DmDocument::readFile() 打开（document.open），显示后首帧的整图重建（render.regen）；
/// - 缩放到全图，连续重绘，取稳态帧（render.paintGL、每帧绘制调用与上传字节，以及 GPU 耗时）；
/// - 每帧平移 1 像素，取场景整幅重画的帧（渲染方案阶段 4 加：平移、缩放时每帧都这样，CPU 与 GPU 耗时）；
///   渲染方案阶段 6 起另量按预算渐进绘制的平移（一帧只画预算内的部分）与停下后画完整幅的帧数；
/// - 要求整图重建（REGEN：DmDocument::requestFullRebuild 加 notifyDocumentModified），
///   重绘一帧，取整图重建的耗时（render.regen；渲染方案阶段 2 加：实体里不再缓存顶点，每次整图重建都要重新生成）；
/// - 在事务里移动 20 条直线，每次一条，提交后重绘一帧（渲染方案阶段 4 加：旧渲染器整图重建，
///   图形系统只处理变更集，render.gsChanges 与 render.gsCompile）；
/// - 换 20 次高亮的实体，每次重绘一帧（render.frameAfterHighlight，其中 render.regen 或
///   阶段 1 起的 render.regenHighlight，以及场景底图的重画 render.scene）；
/// - 在 20 条直线的中点点选（snap.catchEntity），选中后重绘一帧（render.frameAfterSelection，
///   其中 render.regen 或阶段 1 起的 render.regenSelection）；
/// - 框选盖住全部实体（selection.selectWindow），重绘一帧；
/// - 从 20 条直线的端点沿直线方向求虚拟交点（snap.nearestVirtualIntersection）。
///
/// 除注明 GPU 的一项外，数值是 CPU 侧的提交耗时（与程序里 YICAD_PROFILE=1 的埋点相同，不等 GPU 完成）。
/// GPU 耗时用 RHI 的时间戳在一帧的命令头尾量得（渲染方案阶段 1 加：稳态帧的 CPU 提交与图纸大小无关，
/// 画整图的开销在 GPU 上；阶段 9 起不再用 GL_TIME_ELAPSED 包住 paintGL，两个后端同一个量法）。
/// 显存占用：GL 用 GL_NVX_gpu_memory_info 量打开图纸前后可用显存之差（渲染方案阶段 4 加；只有 NVIDIA 驱动有这个扩展，
/// 别的显卡上为 0），Vulkan 取 VMA 统计的本设备分配的字节数（只算本进程，不含驱动自己的）。
/// 后端按环境变量 YICAD_GRAPHICS_BACKEND（gl、vulkan），默认 GL，与以前各阶段可比。
/// 结果以表格打印在标准输出，由人抄进 BASELINE.md。

// GLEW 必须先于 Qt 拉入的 gl.h（QOpenGLContext 会带进来）
#include <GL/glew.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QWindow>

#include "AppDocument.h"
#include "DmDocument.h"
#include "DmFontManager.h"
#include "DmLine.h"
#include "DmMText.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "EntityTable.h"
#include "GsDevice.h"
#include "GsGlyphCache.h"
#include "GsModel.h"
#include "HighlightSet.h"
#include "ICommandHost.h"
#include "IDmFont.h"
#include "ScopedTimer.h"
#include "SelectionSet.h"
#include "Snapper.h"
#include "TextConsts.h"
#include "Transaction.h"
#include "UIView.h"
#include "support/DxfTestRuntime.h"
#include "support/FakeDocumentManager.h"

namespace
{
/// @brief 取样次数：点选、换高亮、虚拟交点各做这么多次
constexpr int kSamples = 20;
/// @brief 稳态帧：先热身，再计数
constexpr int kWarmupFrames = 5;
constexpr int kSteadyFrames = 30;
/// @brief 文档修改后的整图重建做这么多次（大图纸上一次就要几秒）
constexpr int kModifiedRegens = 3;
/// @brief 窗口的绘图区尺寸（像素）
constexpr int kViewWidth = 1600;
constexpr int kViewHeight = 900;

/// @brief 在作用域内开启埋点，退出时恢复
class ProfilerOn
{
public:
    ProfilerOn()
        : m_previous(yicad::Profiler::isEnabled())
    {
        yicad::Profiler::setEnabled(true);
    }
    ~ProfilerOn() { yicad::Profiler::setEnabled(m_previous); }

private:
    bool m_previous;
};

/// @brief 显卡上可用的显存（KB，GL_NVX_gpu_memory_info）；没有这个扩展时为 0
/// @details 量的是整块显卡，其他进程的分配也算在内；只在同一次运行里前后相减
long long availableVideoMemoryKb()
{
    QOffscreenSurface surface;
    surface.create();
    QOpenGLContext context;
    if (!context.create() || !context.makeCurrent(&surface))
    {
        return 0;
    }
    constexpr GLenum kCurrentAvailableVidMemNvx = 0x9049;
    while (glGetError() != GL_NO_ERROR)
    {
    }
    GLint kb = 0;
    glGetIntegerv(kCurrentAvailableVidMemNvx, &kb);
    const bool ok = glGetError() == GL_NO_ERROR;
    context.doneCurrent();
    return ok ? kb : 0;
}

/// @brief 一份图纸的结果
struct Result
{
    QString name;
    std::string renderer;  ///< 画这份图纸的后端与显卡（RhiCaps），双显卡的机器上看用的是哪一块
    int entities = 0;
    double openMs = 0.0;
    double closeMs = 0.0;                  ///< 关闭文档（释放 AppDocument）耗时
    double firstRegenMs = 0.0;             ///< 显示后首帧的整图重建
    double steadyFrameMs = 0.0;
    double steadyGpuMs = 0.0;
    double steadyDrawCalls = 0.0;
    double steadyUploadBytes = 0.0;
    double panFrameMs = 0.0;               ///< 平移 1 像素后的帧（场景整幅重画）
    double panGpuMs = 0.0;
    double panBudgetGpuMs = 0.0;           ///< 同上，按预算渐进绘制（渲染方案阶段 6）：一帧只画预算内的部分
    double panBudgetCpuMs = 0.0;
    double panBudgetFramesToComplete = 0.0; ///< 停下后画完整幅用的帧数
    double modifiedRegenMs = 0.0;          ///< 要求整图重建（REGEN）后的整图重建
    double videoMemoryMb = 0.0;            ///< 打开图纸、画过稳态帧后少了的可用显存
    double frameAfterModifyMs = 0.0;       ///< 移动一条直线后首帧
    long long modifyRegens = 0;            ///< 移动 20 次的整图重建次数
    double modifyChangesMs = 0.0;          ///< 其中处理变更集 render.gsChanges
    double modifyCompileMs = 0.0;          ///< 其中编译分块 render.gsCompile
    double frameAfterHighlightMs = 0.0;
    double regenMs = 0.0;
    long long highlightRegens = 0;         ///< 换高亮时整图重建的次数
    double regenHighlightMs = 0.0;
    long long highlightSceneRedraws = 0;   ///< 换高亮时场景底图重画的次数
    double frameUploadBytes = 0.0;
    double catchEntityMs = 0.0;
    double frameAfterClickMs = 0.0;
    long long clickRegens = 0;             ///< 点选时整图重建的次数
    double clickRegenSelectionMs = 0.0;
    double selectWindowMs = 0.0;
    int selectedByWindow = 0;
    double frameAfterSelectAllMs = 0.0;
    double selectAllRegenSelectionMs = 0.0;
    double virtualIntersectionMs = 0.0;
};

/// @brief 等窗口真正显示出来（首次绘制会建 GL 上下文与画笔）
void waitExposed(QWidget& widget)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 10000)
    {
        QCoreApplication::processEvents();
        if (widget.windowHandle() && widget.windowHandle()->isExposed())
        {
            break;
        }
    }
    QCoreApplication::processEvents();
}

/// @brief 画一帧：请求重绘并处理事件，直到画布的绘制回调真的执行了一次
/// @details 不用 repaint()：Qt 6 在合成窗口上把一个刷新周期内的多次 repaint() 合并成一次
///          （QWidgetRepaintManager 的节流），连续调用只画一帧。程序里也是 redraw() 后由事件循环画。
///          要求埋点开着（靠 render.paintGL 的次数判断画完）。
void renderFrame(GuiDocumentView& view)
{
    const long long before = yicad::counters::paintGL().count();
    view.redraw();
    QElapsedTimer timer;
    timer.start();
    while (yicad::counters::paintGL().count() == before && timer.elapsed() < 5000)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    EXPECT_GT(yicad::counters::paintGL().count(), before) << "5 秒内没有画出一帧";
}

/// @brief 图纸里均匀分布的若干条直线
std::vector<DmLine*> sampleLines(DmDocument& document, int wanted)
{
    std::vector<DmLine*> all;
    for (DmEntity* entity : *document.activeSpace())
    {
        if (auto* line = dynamic_cast<DmLine*>(entity))
        {
            all.push_back(line);
        }
    }
    std::vector<DmLine*> result;
    if (all.empty())
    {
        return result;
    }
    const std::size_t step = std::max<std::size_t>(1, all.size() / static_cast<std::size_t>(wanted));
    for (std::size_t i = 0; i < all.size() && static_cast<int>(result.size()) < wanted; i += step)
    {
        result.push_back(all[i]);
    }
    return result;
}

Result measure(yicad_test::DxfRuntime& runtime, const QString& path)
{
    Result result;
    result.name = QFileInfo(path).fileName();

    yicad_test::FakeDocumentManager documents;
    auto appDocumentPtr = std::make_unique<AppDocument>(documents);
    AppDocument& appDocument = *appDocumentPtr;
    DmDocument& document = appDocument.document();

    // 打开
    yicad::Profiler::resetAll();
    EXPECT_TRUE(runtime.readFile(document, path)) << path.toStdString();
    result.openMs = yicad::counters::openDocument().averageMs();
    result.entities = document.activeSpace()->count();

    const bool vulkan = GsDevice::preferredBackend() == GsBackendPreference::Vulkan;
    const long long memoryBefore = vulkan ? 0 : availableVideoMemoryKb();
    {
        UIView view(nullptr, Qt::WindowFlags(), &appDocument);
        view.setFrameTiming(true);
        // 每帧画完整幅场景（与以前各阶段可比）；按预算渐进绘制另量一行，见下面的平移
        view.setSceneBudget(std::numeric_limits<std::size_t>::max());
        view.resize(kViewWidth, kViewHeight);
        view.show();
        waitExposed(view);
        renderFrame(view);
        result.firstRegenMs = yicad::counters::regen().averageMs();
        if (const std::shared_ptr<GsDevice> device = GsDevice::current())
        {
            result.renderer = device->rhi().caps().backend + " " + device->rhi().caps().renderer;
        }
        view.zoomAuto();

        // 稳态帧
        for (int i = 0; i < kWarmupFrames; ++i)
        {
            renderFrame(view);
        }
        yicad::Profiler::resetAll();
        double gpuMs = 0.0;
        for (int i = 0; i < kSteadyFrames; ++i)
        {
            renderFrame(view);
            gpuMs += view.lastFrameGpuMs();
        }
        result.steadyFrameMs = yicad::counters::paintGL().averageMs();
        result.steadyGpuMs = gpuMs / kSteadyFrames;
        result.steadyDrawCalls = yicad::counters::drawCalls().average();
        result.steadyUploadBytes = yicad::counters::uploadBytes().average();
        // 平移：每帧移 1 像素，场景整幅重画
        yicad::Profiler::resetAll();
        gpuMs = 0.0;
        for (int i = 0; i < kSteadyFrames; ++i)
        {
            view.zoomPan(1, 0);
            renderFrame(view);
            gpuMs += view.lastFrameGpuMs();
        }
        result.panFrameMs = yicad::counters::paintGL().averageMs();
        result.panGpuMs = gpuMs / kSteadyFrames;
        // 按预算渐进绘制（渲染方案阶段 6，第 4.3.10 节）：预算按实测的 GPU 耗时定（每帧约 10 毫秒），
        // 超出时一帧只画先粗后细的前一部分；停下后接着画完。上面一行每帧都画完整幅，与以前各阶段可比
        view.setSceneBudget(0);
        for (int i = 0; i < kWarmupFrames; ++i)
        {
            view.zoomPan(i % 2 == 0 ? 1 : -1, 0);
            renderFrame(view);
        }
        yicad::Profiler::resetAll();
        gpuMs = 0.0;
        for (int i = 0; i < kSteadyFrames; ++i)
        {
            view.zoomPan(i % 2 == 0 ? 1 : -1, 0);
            renderFrame(view);
            gpuMs += view.lastFrameGpuMs();
        }
        result.panBudgetCpuMs = yicad::counters::paintGL().averageMs();
        result.panBudgetGpuMs = gpuMs / kSteadyFrames;
        int framesToComplete = 0;
        while (!view.isSceneComplete() && framesToComplete < 1000)
        {
            renderFrame(view);
            ++framesToComplete;
        }
        result.panBudgetFramesToComplete = framesToComplete + 1;
        view.setSceneBudget(std::numeric_limits<std::size_t>::max());
        if (vulkan)
        {
            const std::shared_ptr<GsDevice> device = GsDevice::current();
            result.videoMemoryMb = device ? device->rhi().diagnostics().deviceMemoryBytes / (1024.0 * 1024.0) : 0.0;
        }
        else
        {
            const long long memoryAfter = availableVideoMemoryKb();
            result.videoMemoryMb = memoryBefore > 0 && memoryAfter > 0 ? (memoryBefore - memoryAfter) / 1024.0 : 0.0;
        }

        // 要求整图重建（REGEN）：图形模型收到 fullRebuild 的变更集时整图重建
        yicad::Profiler::resetAll();
        for (int i = 0; i < kModifiedRegens; ++i)
        {
            document.requestFullRebuild();
            document.notifyDocumentModified();
            renderFrame(view);
        }
        result.modifiedRegenMs = yicad::counters::regen().averageMs();

        const std::vector<DmLine*> lines = sampleLines(document, kSamples);
        EXPECT_FALSE(lines.empty());

        // 修改一个实体：在事务里移动一条直线，提交后画一帧
        yicad::Profiler::resetAll();
        long long modifyFrames = 0;
        double modifyFrameMs = 0.0;
        for (DmLine* line : lines)
        {
            Transaction t("benchmark move", &document);
            t.start();
            document.activeSpace()->startModify(line);
            line->move(GeVector3d(1.0, 0.0, 0.0));
            line->update();
            t.commit();
            const long long beforeNs = yicad::counters::paintGL().totalNs();
            const long long beforeCount = yicad::counters::paintGL().count();
            renderFrame(view);
            modifyFrameMs += (yicad::counters::paintGL().totalNs() - beforeNs) / 1.0e6;
            modifyFrames += yicad::counters::paintGL().count() - beforeCount;
        }
        result.frameAfterModifyMs = modifyFrames > 0 ? modifyFrameMs / modifyFrames : 0.0;
        result.modifyRegens = yicad::counters::regen().count();
        result.modifyChangesMs = yicad::counters::gsChanges().averageMs();
        result.modifyCompileMs = yicad::counters::gsCompile().averageMs();

        // 换高亮：相当于命令里光标从一个候选实体移到另一个上
        HighlightSet& highlight = *static_cast<ICommandHost&>(view).highlight();
        yicad::Profiler::resetAll();
        for (DmLine* line : lines)
        {
            highlight.clear();
            highlight.add(line);
            renderFrame(view);
        }
        highlight.clear();
        result.frameAfterHighlightMs = yicad::counters::frameAfterHighlight().averageMs();
        result.regenMs = yicad::counters::regen().averageMs();
        result.highlightRegens = yicad::counters::regen().count();
        result.regenHighlightMs = yicad::counters::regenHighlight().averageMs();
        result.highlightSceneRedraws = yicad::counters::scene().count();
        result.frameUploadBytes = yicad::counters::uploadBytes().average();
        renderFrame(view);

        // 点选：在直线中点拾取，选中后重绘
        SelectionSet& selection = appDocument.selection();
        Snapper snapper(&document, &view);
        yicad::Profiler::resetAll();
        for (DmLine* line : lines)
        {
            const auto mid = line->getMiddlePoint();
            DmEntity* picked = mid ? snapper.catchEntity(*mid) : nullptr;
            selection.clear();
            if (picked)
            {
                selection.add(picked);
            }
            renderFrame(view);
        }
        result.catchEntityMs = yicad::counters::catchEntity().averageMs();
        result.frameAfterClickMs = yicad::counters::frameAfterSelection().averageMs();
        result.clickRegens = yicad::counters::regen().count();
        result.clickRegenSelectionMs = yicad::counters::regenSelection().averageMs();

        // 全选：框选盖住全部实体
        selection.clear();
        renderFrame(view);
        GePoint3d min;
        GePoint3d max;
        const bool hasBounds = document.activeSpace()->getSearchBounds(min, max);
        EXPECT_TRUE(hasBounds);
        if (!hasBounds)
        {
            return result;
        }
        const GeVector3d margin = (max - min) * 0.01 + GeVector3d(1.0, 1.0, 0.0);
        const GePoint3d winMin = min - margin;
        const GePoint3d winMax = max + margin;
        yicad::Profiler::resetAll();
        selection.selectWindow(GePoint3d(winMin.x, winMin.y, winMin.z), GePoint3d(winMax.x, winMax.y, winMax.z));
        renderFrame(view);
        result.selectWindowMs = yicad::counters::selectWindow().averageMs();
        result.selectedByWindow = selection.count();
        result.frameAfterSelectAllMs = yicad::counters::frameAfterSelection().averageMs();
        result.selectAllRegenSelectionMs = yicad::counters::regenSelection().averageMs();
        selection.clear();
        renderFrame(view);

        // 虚拟交点：从直线端点沿直线方向
        yicad::Profiler::resetAll();
        for (DmLine* line : lines)
        {
            const auto startOpt = line->getStartpoint();
            const auto endOpt = line->getEndpoint();
            if (!startOpt || !endOpt)
            {
                continue;
            }
            const GePoint3d start = *startOpt;
            const GePoint3d end = *endOpt;
            const double angle = std::atan2(end.y - start.y, end.x - start.x);
            double dist = 0.0;
            document.activeSpace()->getNearestVirtualIntersection(end, angle, &dist);
        }
        result.virtualIntersectionMs = yicad::counters::nearestVirtualIntersection().averageMs();

        view.hide();
    }

    QElapsedTimer closeTimer;
    closeTimer.start();
    appDocumentPtr.reset();
    result.closeMs = closeTimer.nsecsElapsed() / 1.0e6;
    return result;
}

std::string fixed(double value, int decimals)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
    return buffer;
}

/// @brief 以 Markdown 表格打印，可直接贴进 BASELINE.md
void print(const std::vector<Result>& results)
{
    std::string out = "\n基准图纸运行期数据（毫秒，另有注明的除外）\n\n| 指标 |";
    for (const Result& r : results)
    {
        out += " " + r.name.toStdString() + " |";
    }
    out += "\n|------|";
    for (std::size_t i = 0; i < results.size(); ++i)
    {
        out += "------:|";
    }
    out += "\n";
    auto row = [&](const char* label, auto value) {
        out += std::string("| ") + label + " |";
        for (const Result& r : results)
        {
            out += " " + value(r) + " |";
        }
        out += "\n";
    };
    row("后端与显卡", [](const Result& r) { return r.renderer; });
    row("顶层实体数", [](const Result& r) { return std::to_string(r.entities); });
    row("打开文档 `document.open`", [](const Result& r) { return fixed(r.openMs, 1); });
    row("关闭文档 `~AppDocument`", [](const Result& r) { return fixed(r.closeMs, 1); });
    row("显示后首帧的整图重建 `render.regen`", [](const Result& r) { return fixed(r.firstRegenMs, 2); });
    row("稳态帧 `render.paintGL`", [](const Result& r) { return fixed(r.steadyFrameMs, 2); });
    row("稳态帧 GPU 耗时（RHI 时间戳）", [](const Result& r) { return fixed(r.steadyGpuMs, 2); });
    row("稳态帧绘制调用（次/帧）", [](const Result& r) { return fixed(r.steadyDrawCalls, 0); });
    row("稳态帧上传（字节/帧）", [](const Result& r) { return fixed(r.steadyUploadBytes, 0); });
    row("平移一帧 `render.paintGL`（场景整幅重画）", [](const Result& r) { return fixed(r.panFrameMs, 2); });
    row("平移一帧 GPU 耗时（RHI 时间戳）", [](const Result& r) { return fixed(r.panGpuMs, 2); });
    row("按预算平移一帧 `render.paintGL`", [](const Result& r) { return fixed(r.panBudgetCpuMs, 2); });
    row("按预算平移一帧 GPU 耗时", [](const Result& r) { return fixed(r.panBudgetGpuMs, 2); });
    row("按预算停下后画完整幅的帧数", [](const Result& r) { return fixed(r.panBudgetFramesToComplete, 0); });
    row("显存占用（MB，GL：`GL_NVX_gpu_memory_info`，Vulkan：VMA）", [](const Result& r) { return fixed(r.videoMemoryMb, 1); });
    row("要求整图重建后的整图重建 `render.regen`", [](const Result& r) { return fixed(r.modifiedRegenMs, 2); });
    row("移动一条直线后首帧 `render.paintGL`", [](const Result& r) { return fixed(r.frameAfterModifyMs, 2); });
    row("移动 20 次的整图重建次数", [](const Result& r) { return std::to_string(r.modifyRegens); });
    row("其中处理变更集 `render.gsChanges`", [](const Result& r) { return fixed(r.modifyChangesMs, 3); });
    row("其中编译分块 `render.gsCompile`", [](const Result& r) { return fixed(r.modifyCompileMs, 3); });
    row("换高亮后首帧 `render.frameAfterHighlight`", [](const Result& r) { return fixed(r.frameAfterHighlightMs, 2); });
    row("其中整图重建 `render.regen`", [](const Result& r) { return fixed(r.regenMs, 2); });
    row("换高亮 20 次的整图重建次数", [](const Result& r) { return std::to_string(r.highlightRegens); });
    row("其中局部重建 `render.regenHighlight`", [](const Result& r) { return fixed(r.regenHighlightMs, 3); });
    row("换高亮 20 次的场景底图重画次数 `render.scene`",
        [](const Result& r) { return std::to_string(r.highlightSceneRedraws); });
    row("换高亮后首帧上传（字节）", [](const Result& r) { return fixed(r.frameUploadBytes, 0); });
    row("点选 `snap.catchEntity`", [](const Result& r) { return fixed(r.catchEntityMs, 3); });
    row("点选后首帧 `render.frameAfterSelection`", [](const Result& r) { return fixed(r.frameAfterClickMs, 2); });
    row("点选 20 次的整图重建次数", [](const Result& r) { return std::to_string(r.clickRegens); });
    row("其中局部重建 `render.regenSelection`", [](const Result& r) { return fixed(r.clickRegenSelectionMs, 3); });
    row("全选框选 `selection.selectWindow`", [](const Result& r) { return fixed(r.selectWindowMs, 2); });
    row("框选选中数", [](const Result& r) { return std::to_string(r.selectedByWindow); });
    row("全选后首帧 `render.frameAfterSelection`", [](const Result& r) { return fixed(r.frameAfterSelectAllMs, 2); });
    row("其中局部重建 `render.regenSelection`",
        [](const Result& r) { return fixed(r.selectAllRegenSelectionMs, 2); });
    row("虚拟交点 `snap.nearestVirtualIntersection`", [](const Result& r) { return fixed(r.virtualIntersectionMs, 3); });
    std::fputs(out.c_str(), stdout);
    std::fflush(stdout);
}
}  // namespace

TEST(BaselineRuntimeTest, 基准图纸运行期数据)
{
    const QString dir = qEnvironmentVariable("YICAD_BENCHMARK_DIR");
    if (dir.isEmpty())
    {
        GTEST_SKIP() << "未设置 YICAD_BENCHMARK_DIR（tools/gen_benchmark_drawings.py 的输出目录），跳过";
    }

    yicad_test::DxfRuntime runtime;
    ASSERT_TRUE(runtime.loaded()) << runtime.diagnostics().toStdString();
    ProfilerOn profiler;

    std::vector<Result> results;
    for (const char* size : {"small", "medium", "large"})
    {
        const QString path = QDir(dir).filePath(QStringLiteral("benchmark_%1.dxf").arg(QLatin1String(size)));
        if (!QFileInfo::exists(path))
        {
            std::printf("缺少 %s，跳过\n", path.toLocal8Bit().constData());
            continue;
        }
        results.push_back(measure(runtime, path));
    }
    ASSERT_FALSE(results.empty()) << "YICAD_BENCHMARK_DIR 里没有基准图纸：" << dir.toStdString();
    print(results);
    yicad::Profiler::resetAll();
}

TEST(BaselineRuntimeTest, 大段中文图纸运行期数据)
{
    const QString dir = qEnvironmentVariable("YICAD_BENCHMARK_DIR");
    if (dir.isEmpty())
    {
        GTEST_SKIP() << "未设置 YICAD_BENCHMARK_DIR（tools/gen_benchmark_drawings.py 的输出目录），跳过";
    }

    IDmFont* cjkFont = DmFontManager::instance().requestSystemFont(QStringLiteral("SimSun"), false, false, true);
    if (!cjkFont)
    {
        cjkFont = DmFontManager::instance().requestSystemFont(QStringLiteral("Microsoft YaHei"), false, false, true);
    }
    if (!cjkFont)
    {
        GTEST_SKIP() << "系统缺少宋体/微软雅黑中文字体，跳过";
    }

    yicad_test::DxfRuntime runtime;
    ASSERT_TRUE(runtime.loaded()) << runtime.diagnostics().toStdString();
    ProfilerOn profiler;

    // 确定性生成含 2,500 个不同汉字（U+4E00..U+57C3）的基准图纸并经 DXF 往返
    const QString cjkPath = QDir(dir).filePath(QStringLiteral("benchmark_cjk_2500.dxf"));
    constexpr int kTotalChars = 2500;
    constexpr int kCharsPerBlock = 100;
    constexpr int kBlocks = kTotalChars / kCharsPerBlock;
    constexpr double kCharHeight = 2.5;
    {
        DmDocument buildDoc;
        DmTextStyle* style = buildDoc.getTextStyleTable()->getActive();
        ASSERT_NE(style, nullptr);
        DmTextStyleData styleData = style->getData();
        styleData.isSystemFont = true;
        styleData.isUseBigfont = false;
        styleData.sysFontFamily = cjkFont->descriptor().familyName;
        styleData.sysFontFileName = cjkFont->descriptor().fileName;
        styleData.sysFontFaceIndex = cjkFont->descriptor().faceIndex;
        styleData.invalidSysFontFamily.clear();
        styleData.invalidAsciiFont.clear();
        styleData.invalidBigFont.clear();
        style->setData(styleData);

        for (int b = 0; b < kBlocks; ++b)
        {
            QString text;
            text.reserve(kCharsPerBlock);
            for (int i = 0; i < kCharsPerBlock; ++i)
            {
                const char16_t ch = static_cast<char16_t>(0x4E00 + b * kCharsPerBlock + i);
                text.append(QChar(ch));
            }
            const double y = 300.0 - static_cast<double>(b) * 10.0;
            MTextData data(GePoint3d(0.0, y, 0.0), kCharHeight,
                           EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                           kCharHeight * LINE_HEIGHT_PER_CHAR_HEIGHT, 260.0, text, style, 0.0);
            auto* mtext = new DmMText(nullptr, data);
            mtext->setDocument(&buildDoc);
            mtext->update();
            mtext->calculateBorders();
            ASSERT_TRUE(buildDoc.activeSpace()->add_direct(mtext));
        }
        ASSERT_TRUE(runtime.exportFile(buildDoc, cjkPath)) << cjkPath.toStdString();
    }

    yicad_test::FakeDocumentManager documents;
    auto appDocumentPtr = std::make_unique<AppDocument>(documents);
    AppDocument& appDocument = *appDocumentPtr;
    DmDocument& document = appDocument.document();

    yicad::Profiler::resetAll();
    ASSERT_TRUE(runtime.readFile(document, cjkPath)) << cjkPath.toStdString();
    const double openMs = yicad::counters::openDocument().averageMs();
    const int entityCount = document.activeSpace()->count();

    const bool vulkan = GsDevice::preferredBackend() == GsBackendPreference::Vulkan;
    const long long memoryBefore = vulkan ? 0 : availableVideoMemoryKb();
    {
        UIView view(nullptr, Qt::WindowFlags(), &appDocument);
        view.setFrameTiming(true);
        view.setSceneBudget(std::numeric_limits<std::size_t>::max());
        view.resize(kViewWidth, kViewHeight);
        view.show();
        waitExposed(view);
        renderFrame(view);
        const double firstRegenMs = yicad::counters::regen().averageMs();

        std::string renderer;
        if (const std::shared_ptr<GsDevice> device = GsDevice::current())
        {
            renderer = device->rhi().caps().backend + " " + device->rhi().caps().renderer;
        }

        // 将视图缩放到字高约 15 px（2.5 / 0.165 ≈ 15.15 px > 2 px LOD 阈值，确保 Slug 完整光栅化）
        const double wpp = kCharHeight / 15.0;
        view.setView(GePoint3d(130.0, 180.0, 0.0), wpp);
        for (int i = 0; i < kWarmupFrames; ++i)
        {
            renderFrame(view);
        }
        yicad::Profiler::resetAll();
        double gpuMs = 0.0;
        for (int i = 0; i < kSteadyFrames; ++i)
        {
            renderFrame(view);
            gpuMs += view.lastFrameGpuMs();
        }
        const double steadyFrameMs = yicad::counters::paintGL().averageMs();
        const double steadyGpuMs = gpuMs / kSteadyFrames;

        yicad::Profiler::resetAll();
        gpuMs = 0.0;
        for (int i = 0; i < kSteadyFrames; ++i)
        {
            view.zoomPan(i % 2 == 0 ? 1 : -1, 0);
            renderFrame(view);
            gpuMs += view.lastFrameGpuMs();
        }
        const double panFrameMs = yicad::counters::paintGL().averageMs();
        const double panGpuMs = gpuMs / kSteadyFrames;

        double videoMemoryMb = 0.0;
        std::uint32_t cachedGlyphs = 0;
        if (const std::shared_ptr<GsDevice> device = GsDevice::current())
        {
            cachedGlyphs = device->glyphCache().glyphCount();
            if (vulkan)
            {
                videoMemoryMb = device->rhi().diagnostics().deviceMemoryBytes / (1024.0 * 1024.0);
            }
            else
            {
                const long long memoryAfter = availableVideoMemoryKb();
                videoMemoryMb = memoryBefore > 0 && memoryAfter > 0 ? (memoryBefore - memoryAfter) / 1024.0 : 0.0;
            }
        }

        // 检查全图在有效字高 LOD 下的间接绘制命令数量
        GsDrawList drawList;
        GsLod lod;
        lod.textHeight = 2.0 * wpp;
        view.graphicsModel()->collectVisible(GePoint3d(-1000.0, -1000.0), GePoint3d(1000.0, 1000.0), lod, drawList);
        const auto& glyphCmds = drawList.commands[static_cast<std::size_t>(GsClass::Glyph)];
        std::uint64_t glyphInstances = 0;
        for (const RhiDrawIndirectArgs& args : glyphCmds)
        {
            glyphInstances += args.vertexCount / 6u;
        }
        std::size_t totalIndirectCmds = drawList.smallArcs.size() + drawList.images.size();
        for (const auto& cmds : drawList.commands)
        {
            totalIndirectCmds += cmds.size();
        }

        std::string out = "\n大段中文图纸运行期数据（2,500 不同汉字，Slug 合批）\n\n";
        out += "| 指标 | 实测值 |\n|------|------:|\n";
        out += "| 后端与显卡 | " + renderer + " |\n";
        out += "| 顶层实体数 | " + std::to_string(entityCount) + " |\n";
        out += "| 打开文档 `document.open` (ms) | " + fixed(openMs, 2) + " |\n";
        out += "| 首帧整图重建 `render.regen` (ms) | " + fixed(firstRegenMs, 2) + " |\n";
        out += "| 稳态帧 `render.paintGL` (ms) | " + fixed(steadyFrameMs, 2) + " |\n";
        out += "| 稳态帧 GPU 耗时 (ms) | " + fixed(steadyGpuMs, 2) + " |\n";
        out += "| 平移一帧 `render.paintGL` (ms) | " + fixed(panFrameMs, 2) + " |\n";
        out += "| 平移一帧 GPU 耗时 (ms) | " + fixed(panGpuMs, 2) + " |\n";
        out += "| 显存占用 (MB) | " + fixed(videoMemoryMb, 1) + " |\n";
        out += "| `GsGlyphCache` 唯一字形数 | " + std::to_string(cachedGlyphs) + " |\n";
        out += "| 空间分块数 (`drawList.chunks.size()`) | " + std::to_string(drawList.chunks.size()) + " |\n";
        out += "| `GsClass::Glyph` 间接命令数 (`RhiDrawIndirectArgs`) | " + std::to_string(glyphCmds.size()) + " |\n";
        out += "| `GsClass::Glyph` 字形实例数 (`vertexCount / 6`) | " + std::to_string(glyphInstances) + " |\n";
        out += "| 全部 `GsClass` 间接命令总数 | " + std::to_string(totalIndirectCmds) + " |\n";
        std::fputs(out.c_str(), stdout);
        std::fflush(stdout);

        const std::size_t maxExpectedCmds = std::max<std::size_t>(1u, drawList.chunks.size());
        EXPECT_LE(glyphCmds.size(), maxExpectedCmds) << "每个空间分块最多应只发出 1 条 GsClass::Glyph RhiDrawIndirectArgs";
        EXPECT_GE(glyphInstances, 2000u);
        view.hide();
    }
    yicad::Profiler::resetAll();
}
