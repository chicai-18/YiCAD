/// @file test_render_incremental.cpp
/// @brief 图形系统的增量更新（doc/RENDER_PLAN.md 第 4.3.6～4.3.9 节）：改实体只处理变更集，选择集只改对象状态，
///        高亮集只重画叠加通道，临时隐藏与预览变换不重新编译，场景底图只在作废时重画，图片纹理跨重新编译复用
///
/// 局部更新的结果与同一状态下整图重建的结果比对：只看计数器会漏掉"没重建、画面没变"的错误，
/// 只看图像会漏掉"又整图重建了一次"的退步，所以两样都查。计数器要开着埋点才计数。
/// （阶段 1 的这组用例测的是旧渲染器的选中组、高亮组；第 4 阶段旧渲染器删除后改测图形系统。）

#include <gtest/gtest.h>

#include <cstdlib>
#include <functional>
#include <vector>

#include <QColor>
#include <QImage>

#include "DmArc.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmCircle.h"
#include "DmDimLinear.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmEntityGroup.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmRay.h"
#include "DmSettings.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DmXline.h"
#include "EntityTable.h"
#include "GiTransform.h"
#include "GsDevice.h"
#include "GsModel.h"
#include "GsView.h"
#include "GuiDocumentView.h"
#include "RenderHarness.h"
#include "ScopedTimer.h"
#include "Transaction.h"

namespace
{
using yicad_test::RenderRequest;
using yicad_test::RenderScene;
using yicad_test::visibleEntitiesOfType;

/// @brief 作用域内临时设置环境变量，析构时恢复原状（原本未设置时清除而非留空）
class ScopedEnvVar
{
public:
    ScopedEnvVar(const char* name, const char* value)
        : m_name(name)
        , m_wasSet(qEnvironmentVariableIsSet(name))
        , m_previous(m_wasSet ? qgetenv(name) : QByteArray())
    {
        qputenv(m_name, value);
    }

    ~ScopedEnvVar()
    {
        if (m_wasSet)
        {
            qputenv(m_name, m_previous);
        }
        else
        {
            qunsetenv(m_name);
        }
    }

    ScopedEnvVar(const ScopedEnvVar&) = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    const char* m_name;
    bool m_wasSet;
    QByteArray m_previous;
};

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

/// @brief 整图重建、局部更新、编译与场景底图重画的次数
struct Counts
{
    long long regen = 0;           ///< GsModel 全部重建
    long long regenSelection = 0;  ///< 选择集变化：改对象状态
    long long regenHighlight = 0;  ///< 高亮集变化：重收集叠加通道的高亮
    long long changes = 0;         ///< 处理变更集
    long long compile = 0;         ///< 编译分块、共享几何
    long long scene = 0;           ///< 场景底图重画

    static Counts now()
    {
        return {yicad::counters::regen().count(),     yicad::counters::regenSelection().count(),
                yicad::counters::regenHighlight().count(), yicad::counters::gsChanges().count(),
                yicad::counters::gsCompile().count(), yicad::counters::scene().count()};
    }

    Counts since(const Counts& before) const
    {
        return {regen - before.regen,     regenSelection - before.regenSelection,
                regenHighlight - before.regenHighlight, changes - before.changes,
                compile - before.compile, scene - before.scene};
    }
};

RenderRequest request(const char* drawing)
{
    RenderRequest r;
    r.drawing = QString::fromUtf8(drawing);
    return r;
}

/// @brief 同一状态下整图重建后的图，作为局部更新结果的对照
QImage fullRebuild(RenderScene& scene)
{
    scene.view().graphicsModel()->invalidate();
    return scene.grab();
}

/// @brief 在一个事务里改文档（提交后变更集交给图形模型）
void inTransaction(DmDocument& document, const std::function<void()>& change)
{
    Transaction t("test", &document);
    t.start();
    change();
    t.commit();
}

}  // namespace

TEST(RenderIncrementalTest, 选择集变化只改对象状态且与整图重建的图一致)
{
    ProfilerOn profiler;
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    const QImage unselected = scene.grab();

    scene.selection().entities = visibleEntitiesOfType(scene.document(), {DmCircle::getClassTypeId(), DmBlockReference::getClassTypeId()});
    ASSERT_FALSE(scene.selection().entities.empty());
    Counts before = Counts::now();
    scene.view().specifySelectChanged();
    const QImage selected = scene.grab();
    Counts done = Counts::now().since(before);
    EXPECT_EQ(done.regen, 0);
    EXPECT_EQ(done.compile, 0) << "选中只改对象状态，不重新编译几何";
    EXPECT_EQ(done.regenSelection, 1);
    EXPECT_EQ(done.scene, 1) << "选中的画在场景里，选择集变了要重画";
    yicad_test::expectSameImage(QStringLiteral("incremental_select"), fullRebuild(scene), selected);

    // 取消选择：对象状态与夹点要清掉
    scene.selection().entities.clear();
    before = Counts::now();
    scene.view().specifySelectChanged();
    const QImage deselected = scene.grab();
    done = Counts::now().since(before);
    EXPECT_EQ(done.regen, 0);
    EXPECT_EQ(done.compile, 0);
    EXPECT_EQ(done.regenSelection, 1);
    yicad_test::expectSameImage(QStringLiteral("incremental_deselect"), unselected, deselected);
}

TEST(RenderIncrementalTest, 高亮集变化不重新编译且不重画场景底图)
{
    ProfilerOn profiler;
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();

    scene.highlight().entities = visibleEntitiesOfType(scene.document(), {DmArc::getClassTypeId()});
    ASSERT_FALSE(scene.highlight().entities.empty());
    const Counts before = Counts::now();
    scene.view().specifyHighlightChanged();
    const QImage highlighted = scene.grab();
    const Counts done = Counts::now().since(before);
    EXPECT_EQ(done.regen, 0);
    EXPECT_EQ(done.compile, 0);
    EXPECT_EQ(done.regenSelection, 0);
    EXPECT_EQ(done.regenHighlight, 1);
    EXPECT_EQ(done.scene, 0) << "高亮画在叠加通道，场景底图不作废";
    yicad_test::expectSameImage(QStringLiteral("incremental_highlight"), fullRebuild(scene), highlighted);
}

TEST(RenderIncrementalTest, 选中的实体不再高亮)
{
    // 选中优先：已选中的按选中色画在场景里，叠加通道不再重画它
    ProfilerOn profiler;
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    const std::vector<DmEntity*> arcs = visibleEntitiesOfType(scene.document(), {DmArc::getClassTypeId()});
    ASSERT_FALSE(arcs.empty());
    scene.highlight().entities = arcs;
    scene.view().specifyHighlightChanged();
    (void)scene.grab();

    scene.selection().entities = arcs;
    const Counts before = Counts::now();
    scene.view().specifySelectChanged();
    const QImage selected = scene.grab();
    const Counts done = Counts::now().since(before);
    EXPECT_EQ(done.regen, 0);
    EXPECT_EQ(done.regenSelection, 1);
    yicad_test::expectSameImage(QStringLiteral("incremental_select_highlighted"), fullRebuild(scene), selected);
}

TEST(RenderIncrementalTest, 没有变化时不重画场景底图)
{
    // 只移动光标的帧就是这样：叠加层变了，场景没变
    ProfilerOn profiler;
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    const QImage first = scene.grab();

    const Counts before = Counts::now();
    const QImage second = scene.grab();
    const Counts done = Counts::now().since(before);
    EXPECT_EQ(done.regen, 0);
    EXPECT_EQ(done.compile, 0);
    EXPECT_EQ(done.scene, 0);
    EXPECT_FALSE(scene.view().graphicsView().lastFrameRedrewScene());
    yicad_test::expectSameImage(QStringLiteral("incremental_unchanged"), first, second);
}

TEST(RenderIncrementalTest, 视图与显示设置改变时重画场景底图)
{
    ProfilerOn profiler;
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    GuiDocumentView& view = scene.view();

    auto sceneRedraws = [&scene](const std::function<void()>& change) {
        const long long before = yicad::counters::scene().count();
        change();
        (void)scene.grab();
        return yicad::counters::scene().count() - before;
    };

    EXPECT_EQ(sceneRedraws([&view]() { view.zoomPan(10, 5); }), 1) << "平移";
    EXPECT_EQ(sceneRedraws([&view]() { view.zoomIn(1.5, GePoint3d(0.0, 0.0, 0.0)); }), 1) << "缩放";
    EXPECT_EQ(sceneRedraws([&view]() { view.setDraftMode(true); }), 1) << "线宽显示";
    EXPECT_EQ(sceneRedraws([&view]() { view.setBackground(QColor(Qt::white)); }), 1) << "背景色";
    EXPECT_EQ(sceneRedraws([&view]() { view.setSelectedColor(QColor(Qt::red)); }), 1) << "选中色";
    EXPECT_EQ(sceneRedraws([&view]() { view.setHighlightColor(QColor(Qt::red)); }), 0) << "高亮色：高亮在叠加通道";
    EXPECT_EQ(sceneRedraws([&view]() { view.resize(view.width() + 8, view.height()); }), 1) << "尺寸";
}

TEST(RenderIncrementalTest, 网格开关改变时重画场景底图)
{
    // 网格开关是文档变量，改它的地方不通知画布，画布每帧比对
    ProfilerOn profiler;
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();

    const long long before = yicad::counters::scene().count();
    scene.view().setGridOn(true);
    const QImage withGrid = scene.grab();
    EXPECT_EQ(yicad::counters::scene().count() - before, 1);
    yicad_test::expectMatchesBaseline(QStringLiteral("entities_grid"), withGrid);
}

TEST(RenderIncrementalTest, 网格线落在两列像素正中间时也画)
{
    // 画布宽为偶数、视点正在一条网格线上、间距为整数像素时，竖线都恰好落在两列像素的正中间。
    // 原先按"到线的距离 < 0.5 像素"判断，两边都不画，浮点误差又一侧偏正一侧偏负，半个画面的竖线都不见了
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    scene.view().setGridOn(true);
    scene.view().setView(GePoint3d(0.0, 0.0, 0.0), 1.0);
    const QImage image = scene.grab();
    ASSERT_EQ(image.width() % 2, 0);

    // 最上面一行：数网格色的像素列，左右两半应当一样多（实体压住的个别像素不算）
    const QRgb minor = QColor(Colors::GRID).rgb();
    const QRgb major = QColor(Colors::META_GRID).rgb();
    int left = 0;
    int right = 0;
    for (int x = 0; x < image.width(); ++x)
    {
        const QRgb c = image.pixel(x, 0) | 0xFF000000u;
        if (c == (minor | 0xFF000000u) || c == (major | 0xFF000000u))
        {
            (x < image.width() / 2 ? left : right) += 1;
        }
    }
    EXPECT_GT(left, 5);
    EXPECT_GT(right, 5);
    EXPECT_LE(std::abs(left - right), 2) << "左半 " << left << " 列，右半 " << right << " 列";
}

TEST(RenderIncrementalTest, 修改实体只处理变更集且与整图重建的图一致)
{
    ProfilerOn profiler;
    ScopedEnvVar gsVerify("YICAD_GS_VERIFY", "1");
    ScopedEnvVar undoVerify("YICAD_UNDO_VERIFY", "1");
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    DmDocument& document = scene.document();
    EntityTable& table = *document.activeSpace();
    const std::vector<DmEntity*> lines = visibleEntitiesOfType(document, {DmLine::getClassTypeId()});
    const std::vector<DmEntity*> circles = visibleEntitiesOfType(document, {DmCircle::getClassTypeId()});
    ASSERT_FALSE(lines.empty());
    ASSERT_FALSE(circles.empty());

    // 移动一条直线
    Counts before = Counts::now();
    inTransaction(document, [&]() {
        table.startModify(lines.front());
        lines.front()->move(GeVector3d(3.0, 2.0, 0.0));
        lines.front()->update();
    });
    const QImage moved = scene.grab();
    Counts done = Counts::now().since(before);
    EXPECT_EQ(done.regen, 0) << "改一个实体不整图重建";
    EXPECT_GE(done.changes, 1);
    EXPECT_EQ(done.scene, 1);
    yicad_test::expectSameImage(QStringLiteral("incremental_modify"), fullRebuild(scene), moved);
    EXPECT_EQ(scene.view().graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    // 删除一个圆，撤销，重做
    before = Counts::now();
    inTransaction(document, [&]() { table.remove(circles.front()); });
    const QImage erased = scene.grab();
    EXPECT_EQ(Counts::now().since(before).regen, 0);
    yicad_test::expectSameImage(QStringLiteral("incremental_erase"), fullRebuild(scene), erased);
    EXPECT_EQ(scene.view().graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    document.undo();
    const QImage undone = scene.grab();
    yicad_test::expectSameImage(QStringLiteral("incremental_undo"), fullRebuild(scene), undone);
    yicad_test::expectSameImage(QStringLiteral("incremental_undo_moved"), moved, undone);
    EXPECT_EQ(scene.view().graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    document.redo();
    const QImage redone = scene.grab();
    yicad_test::expectSameImage(QStringLiteral("incremental_redo"), erased, redone);
    EXPECT_EQ(scene.view().graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    // 加一条直线
    before = Counts::now();
    inTransaction(document, [&]() {
        auto* line = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(40.0, 30.0, 0.0));
        table.add(line);
    });
    const QImage added = scene.grab();
    EXPECT_EQ(Counts::now().since(before).regen, 0);
    yicad_test::expectSameImage(QStringLiteral("incremental_add"), fullRebuild(scene), added);
    // 补抓多帧，确保 kVerifyBatch=64 的抽查覆盖全部实体槽位
    (void)scene.grab();
    (void)scene.grab();
    EXPECT_EQ(scene.view().graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);
}

TEST(RenderIncrementalTest, 重新编译时复用图片纹理)
{
    ProfilerOn profiler;
    RenderScene scene(request("image.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();

    // 画过一帧，设备还活着（视图持有），acquire() 取到的就是它
    const std::shared_ptr<GsDevice> device = GsDevice::acquire();
    ASSERT_NE(device, nullptr);
    ASSERT_GE(device->imageLoads(), 2u) << "image.dxf 有两张图片";
    const std::uint64_t loads = device->imageLoads();
    const QImage rebuilt = fullRebuild(scene);
    // 整图重建期间原先的纹理留着（GsModel 的 m_retainedTextures），设备的缓存里找得到，不再解码、上传
    EXPECT_EQ(device->imageLoads(), loads) << "整图重建又解码了图片";
    yicad_test::expectMatchesBaseline(QStringLiteral("image"), rebuilt);
}

TEST(RenderIncrementalTest, 临时隐藏的实体不画且不重新编译)
{
    ProfilerOn profiler;
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    const QImage original = scene.grab();
    const std::vector<DmEntity*> arcs = visibleEntitiesOfType(scene.document(), {DmArc::getClassTypeId()});
    ASSERT_FALSE(arcs.empty());

    scene.hidden().entities = arcs;
    const Counts before = Counts::now();
    scene.view().specifyHiddenChanged();
    const QImage hidden = scene.grab();
    const Counts done = Counts::now().since(before);
    EXPECT_EQ(done.regen, 0);
    EXPECT_EQ(done.compile, 0) << "临时隐藏在每视图的状态位图里，不改几何";
    EXPECT_EQ(done.scene, 1);
    for (DmEntity* arc : arcs)
    {
        EXPECT_TRUE(arc->isVisible()) << "不改实体的可见性（P18）";
    }

    // 恢复显示：与原图相同
    scene.hidden().entities.clear();
    scene.view().specifyHiddenChanged();
    yicad_test::expectSameImage(QStringLiteral("incremental_unhide"), original, scene.grab());

    // 对照：真的删掉这些圆弧
    inTransaction(scene.document(), [&]() {
        for (DmEntity* arc : arcs)
        {
            scene.document().activeSpace()->remove(arc);
        }
    });
    yicad_test::expectSameImage(QStringLiteral("incremental_hidden"), fullRebuild(scene), hidden);
}

TEST(RenderIncrementalTest, 预览变换只改实例记录)
{
    ProfilerOn profiler;
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    GuiDocumentView& view = scene.view();
    const std::vector<DmEntity*> sources =
        visibleEntitiesOfType(scene.document(), {DmCircle::getClassTypeId(), DmArc::getClassTypeId(), DmBlockReference::getClassTypeId()});
    ASSERT_FALSE(sources.empty());
    const GeVector3d offset(7.0, -4.0, 0.0);

    // 预览几何生成一次，拖动只改变换
    DmEntityGroup* preview = view.getPreviewContainer();
    for (DmEntity* e : sources)
    {
        DmEntity* clone = e->clone();
        preview->addEntity(clone);
    }
    view.specifyPreviewModified();
    (void)scene.grab();
    const Counts before = Counts::now();
    view.setPreviewTransform(GiTransform::translation(offset));
    const QImage transformed = scene.grab();
    const Counts done = Counts::now().since(before);
    EXPECT_EQ(done.compile, 0) << "预览变换不重新编译";
    EXPECT_EQ(done.scene, 0) << "预览画在叠加通道";

    // 对照：预览实体真的移过去，变换为恒等
    preview->clear();
    for (DmEntity* e : sources)
    {
        DmEntity* clone = e->clone();
        clone->move(offset);
        clone->update();
        preview->addEntity(clone);
    }
    view.specifyPreviewModified();
    view.setPreviewTransform(GiTransform());
    yicad_test::expectSameImage(QStringLiteral("incremental_preview_transform"), scene.grab(), transformed);
    preview->clear();
    view.specifyPreviewModified();
}

TEST(RenderIncrementalTest, 高亮集很大时改走状态位图)
{
    // 超过阈值（1000 个对象）时逐个重画太贵，改在场景里按状态位图画，场景底图作废
    ProfilerOn profiler;
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    DmDocument& document = scene.document();
    std::vector<DmEntity*> lines;
    inTransaction(document, [&]() {
        for (int i = 0; i < 1200; ++i)
        {
            auto* line = new DmLine(nullptr, GePoint3d(i * 0.05, -5.0, 0.0), GePoint3d(i * 0.05, -4.0, 0.0));
            document.activeSpace()->add(line);
            lines.push_back(line);
        }
    });
    (void)scene.grab();

    scene.highlight().entities = lines;
    const Counts before = Counts::now();
    scene.view().specifyHighlightChanged();
    const QImage highlighted = scene.grab();
    const Counts done = Counts::now().since(before);
    EXPECT_EQ(done.regen, 0);
    EXPECT_EQ(done.compile, 0);
    EXPECT_EQ(done.scene, 1) << "高亮走状态位图，画在场景里";
    yicad_test::expectSameImage(QStringLiteral("incremental_highlight_bitmap"), fullRebuild(scene), highlighted);
}

TEST(RenderIncrementalTest, 抽查修订号找得到没有登记的修改)
{
    // YICAD_GS_VERIFY=1：每帧抽查节点的修订号，实体改了却没有登记变更时报告（RENDER_PLAN.md 第 4.3.6 节）
    // YICAD_UNDO_VERIFY=1：活动事务内改对象却没有登记到事务时报告写屏障违规
    ScopedEnvVar gsVerify("YICAD_GS_VERIFY", "1");
    ScopedEnvVar undoVerify("YICAD_UNDO_VERIFY", "1");
    RenderScene scene(request("entities.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    DmDocument& document = scene.document();
    const std::vector<DmEntity*> lines = visibleEntitiesOfType(document, {DmLine::getClassTypeId()});
    const std::vector<DmEntity*> circles = visibleEntitiesOfType(document, {DmCircle::getClassTypeId()});
    ASSERT_FALSE(lines.empty());
    ASSERT_FALSE(circles.empty());
    const std::shared_ptr<GsModel> model = scene.view().graphicsModel();

    // 经事务的修改、撤销、重做都已登记
    inTransaction(document, [&]() {
        document.activeSpace()->startModify(lines.front());
        lines.front()->move(GeVector3d(1.0, 0.0, 0.0));
        lines.front()->update();
    });
    document.undo();
    document.redo();
    (void)scene.grab();
    (void)scene.grab();
    EXPECT_EQ(model->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    // 在活动事务内故意漏调 startModify 直接改：写屏障与 GS 修订号校验同时捕获
    inTransaction(document, [&]() {
        circles.front()->move(GeVector3d(1.0, 0.0, 0.0));
        circles.front()->update();
    });
    (void)scene.grab();
    (void)scene.grab();
    EXPECT_GE(document.undoManager().verifyViolations(), 1u);
    EXPECT_GE(model->verifyMismatches(), 1u);
}

TEST(RenderIncrementalTest, 块编辑放弃回滚与保存后撤销重做逐像素一致)
{
    ProfilerOn profiler;
    ScopedEnvVar gsVerify("YICAD_GS_VERIFY", "1");
    ScopedEnvVar undoVerify("YICAD_UNDO_VERIFY", "1");
    RenderScene scene(request("blocks.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    DmDocument& document = scene.document();
    const QImage before = scene.grab();

    DmBlock* inner = document.getBlockTable()->find(QStringLiteral("INNER"));
    ASSERT_NE(inner, nullptr);
    DmCircle* origCircle = nullptr;
    DmLine* origLine = nullptr;
    for (DmEntity* e : inner->getEntityTable())
    {
        if (!e || e->isErased())
        {
            continue;
        }
        if (e->getTypeId() == DmCircle::getClassTypeId() && !origCircle)
        {
            origCircle = static_cast<DmCircle*>(e);
        }
        else if (e->getTypeId() == DmLine::getClassTypeId() && !origLine)
        {
            origLine = static_cast<DmLine*>(e);
        }
    }
    ASSERT_NE(origCircle, nullptr);
    ASSERT_NE(origLine, nullptr);

    // 1. Discard 路径：块内增删改后放弃，回到模型空间与编辑前逐像素一致
    ASSERT_TRUE(document.beginBlockEdit(inner));
    (void)scene.grab();
    inTransaction(document, [&]() {
        document.activeSpace()->startModify(origCircle);
        origCircle->setRadius(0.85);
        origCircle->move(GeVector3d(0.15, 0.1, 0.0));
        origCircle->update();
    });
    inTransaction(document, [&]() {
        document.activeSpace()->remove(origLine);
    });
    inTransaction(document, [&]() {
        auto* added = new DmLine(nullptr, GePoint3d(-0.45, -0.45, 0.0), GePoint3d(0.45, 0.45, 0.0));
        added->setDocument(&document);
        added->setLayer(QStringLiteral("0"));
        added->update();
        document.activeSpace()->add(added);
    });
    (void)scene.grab();

    ASSERT_TRUE(document.discardBlockEdit());
    const QImage afterDiscard = scene.grab();
    EXPECT_EQ(document.activeEditBlock(), nullptr);
    EXPECT_FALSE(document.canUndo());
    yicad_test::expectIdenticalImage(QStringLiteral("incremental_block_edit_discard"), before, afterDiscard);
    EXPECT_EQ(scene.view().graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    // 2. Save 路径：块内多步增删改（含临时圆 Add+Remove 抵消）保存后与整图重建逐像素一致
    ASSERT_TRUE(document.beginBlockEdit(inner));
    (void)scene.grab();
    inTransaction(document, [&]() {
        document.activeSpace()->startModify(origCircle);
        origCircle->setRadius(0.85);
        origCircle->move(GeVector3d(0.15, 0.1, 0.0));
        origCircle->update();
    });
    inTransaction(document, [&]() {
        document.activeSpace()->remove(origLine);
    });
    DmCircle* tempCircle = nullptr;
    inTransaction(document, [&]() {
        auto* keptLine = new DmLine(nullptr, GePoint3d(-0.45, -0.45, 0.0), GePoint3d(0.45, 0.45, 0.0));
        keptLine->setDocument(&document);
        keptLine->setLayer(QStringLiteral("0"));
        keptLine->update();
        document.activeSpace()->add(keptLine);

        tempCircle = new DmCircle(nullptr, CircleData(GePoint3d(0.2, -0.2, 0.0), 0.3));
        tempCircle->setDocument(&document);
        tempCircle->setLayer(QStringLiteral("0"));
        tempCircle->update();
        document.activeSpace()->add(tempCircle);
    });
    inTransaction(document, [&]() {
        document.activeSpace()->remove(tempCircle);
    });
    (void)scene.grab();

    ASSERT_TRUE(document.commitBlockEdit());
    const QImage afterSave = scene.grab();
    EXPECT_EQ(document.activeEditBlock(), nullptr);
    EXPECT_EQ(document.undoManager().undoCount(), 1u);
    EXPECT_NE(before, afterSave);
    yicad_test::expectIdenticalImage(QStringLiteral("incremental_block_edit_save"), fullRebuild(scene), afterSave);
    EXPECT_EQ(scene.view().graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    // 3. 模型空间 Undo：走增量更新（regen == 0），与编辑前及整图重建均逐像素一致
    Counts beforeUndo = Counts::now();
    document.undo();
    const QImage afterUndo = scene.grab();
    Counts doneUndo = Counts::now().since(beforeUndo);
    EXPECT_EQ(doneUndo.regen, 0);
    EXPECT_GE(doneUndo.changes, 1);
    EXPECT_EQ(doneUndo.scene, 1);
    yicad_test::expectIdenticalImage(QStringLiteral("incremental_block_edit_undo_before"), before, afterUndo);
    yicad_test::expectIdenticalImage(QStringLiteral("incremental_block_edit_undo_full"), fullRebuild(scene), afterUndo);
    (void)scene.grab();
    EXPECT_EQ(scene.view().graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    // 4. 模型空间 Redo：走增量更新（regen == 0），与保存后及整图重建均逐像素一致
    Counts beforeRedo = Counts::now();
    document.redo();
    const QImage afterRedo = scene.grab();
    Counts doneRedo = Counts::now().since(beforeRedo);
    EXPECT_EQ(doneRedo.regen, 0);
    EXPECT_GE(doneRedo.changes, 1);
    EXPECT_EQ(doneRedo.scene, 1);
    yicad_test::expectIdenticalImage(QStringLiteral("incremental_block_edit_redo_saved"), afterSave, afterRedo);
    yicad_test::expectIdenticalImage(QStringLiteral("incremental_block_edit_redo_full"), fullRebuild(scene), afterRedo);
    (void)scene.grab();
    EXPECT_EQ(scene.view().graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);
}

TEST(RenderIncrementalTest, 多线程GsModel编译与跨表引用增量变更零偏差)
{
    ProfilerOn profiler;
    ScopedEnvVar gsVerify("YICAD_GS_VERIFY", "1");
    ScopedEnvVar undoVerify("YICAD_UNDO_VERIFY", "1");
    RenderScene scene(request("blocks.dxf"));
    ASSERT_TRUE(scene.error().isEmpty()) << scene.error().toStdString();
    DmDocument& document = scene.document();
    std::shared_ptr<GsModel> model = scene.view().graphicsModel();
    ASSERT_NE(model, nullptr);

    // 准备自定义线型、图层、文字样式、标注样式与块定义
    auto* dashed = new DmLineType(DmLineTypeData(QStringLiteral("S3_DASH"), QStringLiteral("dash"), QStringLiteral("--"), {2.0, -1.0}));
    ASSERT_TRUE(document.getLineTypeTable()->add_direct(dashed));
    const DmTypedId<DmLineType> dashedId(dashed->getId());

    auto* customLayer = new DmLayer();
    customLayer->setDocument(&document);
    customLayer->setData(DmLayerData(QStringLiteral("S3_LAYER"), DmPen(DmColor(255, 80, 0), DM::Width05, dashedId), false, false));
    ASSERT_TRUE(document.getLayerTable()->add_direct(customLayer));
    const DmTypedId<DmLayer> layerId(customLayer->getId());

    DmTextStyle* stdTs = document.getTextStyleTable()->find(QStringLiteral("Standard"));
    ASSERT_NE(stdTs, nullptr);
    auto* customTs = new DmTextStyle(*stdTs, QStringLiteral("S3_TS"));
    ASSERT_TRUE(document.getTextStyleTable()->add_direct(customTs));
    const DmTypedId<DmTextStyle> tsId(customTs->getId());

    auto* customDs = new DmDimensionStyle(QStringLiteral("S3_DS"), tsId);
    customDs->getDataRef().setDimLineTypeId(dashedId);
    customDs->getDataRef().setBoundLineTypeId(dashedId);
    ASSERT_TRUE(document.getDimStyleTable()->add_direct(customDs));
    const DmTypedId<DmDimensionStyle> dsId(customDs->getId());

    auto* customBlk = new DmBlock(&document, DmBlockData(QStringLiteral("S3_BLK"), GePoint3d(0.0, 0.0, 0.0), false));
    document.getBlockTable()->add_direct(customBlk);
    const DmTypedId<DmBlock> blkId(customBlk->getId());
    ASSERT_TRUE(blkId.isValid());
    auto* blkLine = new DmLine(nullptr, GePoint3d(-1.5, -1.5, 0.0), GePoint3d(1.5, 1.5, 0.0));
    blkLine->setDocument(&document);
    blkLine->setLayerId(layerId);
    blkLine->setPen(DmPen(DmColor::byBlock(), DM::WidthByBlock, document.getLineTypeTable()->byBlockId()));
    ASSERT_TRUE(customBlk->getEntityTable().add_direct(blkLine));

    // 在 20x16 网格放置 320 个多类型实体（跨多个空间分块，触发 GsModel 并行录制与分块编译）
    std::vector<DmLine*> createdLines;
    std::vector<DmEntity*> toRemove;
    for (int gy = 0; gy < 16; ++gy)
    {
        for (int gx = 0; gx < 20; ++gx)
        {
            const double x = static_cast<double>(gx) * 10.0;
            const double y = static_cast<double>(gy) * 10.0;
            const int idx = gy * 20 + gx;
            if ((idx % 4) == 0)
            {
                auto* l = new DmLine(nullptr, GePoint3d(x, y, 0.0), GePoint3d(x + 6.0, y + 3.0, 0.0));
                l->setDocument(&document);
                l->setLayerId(layerId);
                l->setPen(DmPen(DmColor::byLayer(), DM::WidthByLayer, document.getLineTypeTable()->byLayerId()));
                ASSERT_TRUE(document.modelSpace()->add_direct(l));
                createdLines.push_back(l);
                if (toRemove.size() < 4)
                {
                    toRemove.push_back(l);
                }
            }
            else if ((idx % 4) == 1)
            {
                auto* t = new DmText(
                    nullptr,
                    TextData(GePoint3d(x, y, 0.0), 1.5, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                             QStringLiteral("A"), tsId, 0.0, EUpdateMode::Update));
                t->setDocument(&document);
                t->setLayerId(layerId);
                t->setPen(DmPen(DmColor(0, 200, 255), DM::Width00, dashedId));
                t->update();
                ASSERT_TRUE(document.modelSpace()->add_direct(t));
            }
            else if ((idx % 4) == 2)
            {
                const DmDimensionData dimData(GePoint3d(x, y + 4.0, 0.0), GePoint3d(x + 3.0, y + 4.0, 0.0),
                                              EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter, 1.0,
                                              QStringLiteral("6"), 0.0, dsId);
                auto* d = new DmDimLinear(nullptr, dimData, DmDimLinearData(GePoint3d(x, y, 0.0), GePoint3d(x + 6.0, y, 0.0)));
                d->setDocument(&document);
                d->setLayerId(layerId);
                d->update();
                ASSERT_TRUE(document.modelSpace()->add_direct(d));
            }
            else
            {
                auto* ref = new DmBlockReference(
                    nullptr, DmBlockReferenceData(QStringLiteral("S3_BLK"), GePoint3d(x + 3.0, y + 3.0, 0.0),
                                                  GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0),
                                                  document.getBlockTable(), DM::Update));
                ref->setDocument(&document);
                ref->setLayerId(layerId);
                ref->setBlockId(blkId);
                ref->setPen(DmPen(DmColor(255, 255, 0), DM::Width02, dashedId));
                ref->update();
                ASSERT_TRUE(document.modelSpace()->add_direct(ref));
            }
        }
    }
    ASSERT_GE(createdLines.size(), 80u);

    scene.view().setView(GePoint3d(100.0, 80.0, 0.0), 0.4);
    const QImage initial = fullRebuild(scene);
    const QImage initialAgain = scene.grab();
    yicad_test::expectIdenticalImage(QStringLiteral("s3_parallel_initial"), initial, initialAgain);
    EXPECT_EQ(model->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    // 事务：改图层颜色与名、改线型名、改块名、改部分实体、删部分实体
    inTransaction(document, [&]() {
        document.getLayerTable()->startModify(customLayer);
        customLayer->setName(QStringLiteral("S3_LAYER_RENAMED"));
        DmPen lp = customLayer->getPen();
        lp.setColor(DmColor(0, 255, 120));
        customLayer->setPen(lp);

        document.getLineTypeTable()->startModify(dashed);
        dashed->setLineTypeName(QStringLiteral("S3_DASH_RENAMED"));

        document.getBlockTable()->startModify(customBlk);
        customBlk->setName(QStringLiteral("S3_BLK_RENAMED"));

        for (std::size_t i = 4; i < 8 && i < createdLines.size(); ++i)
        {
            document.modelSpace()->startModify(createdLines[i]);
            createdLines[i]->move(GeVector3d(2.0, 2.0, 0.0));
            createdLines[i]->update();
        }
        for (DmEntity* e : toRemove)
        {
            document.modelSpace()->remove(e);
        }
    });

    const QImage afterTx = scene.grab();
    EXPECT_NE(initial, afterTx);
    yicad_test::expectIdenticalImage(QStringLiteral("s3_parallel_after_tx"), fullRebuild(scene), afterTx);
    EXPECT_EQ(model->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    // Undo / Redo 均与整图重建逐像素一致
    document.undo();
    const QImage afterUndo = scene.grab();
    yicad_test::expectIdenticalImage(QStringLiteral("s3_parallel_after_undo"), initial, afterUndo);
    yicad_test::expectIdenticalImage(QStringLiteral("s3_parallel_after_undo_full"), fullRebuild(scene), afterUndo);
    EXPECT_EQ(model->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);

    document.redo();
    const QImage afterRedo = scene.grab();
    yicad_test::expectIdenticalImage(QStringLiteral("s3_parallel_after_redo"), afterTx, afterRedo);
    yicad_test::expectIdenticalImage(QStringLiteral("s3_parallel_after_redo_full"), fullRebuild(scene), afterRedo);
    EXPECT_EQ(model->verifyMismatches(), 0u);
    EXPECT_EQ(document.undoManager().verifyViolations(), 0u);
}

TEST(RenderIncrementalTest, 实体组直接作为GsModel根渲染非背景像素)
{
    DmDocument doc;
    DmEntityGroup group(true);
    auto* line = new DmLine(GePoint3d(-10.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    line->setDocument(&doc);
    line->setPen(DmPen(DmColor(255, 0, 0), DM::Width05, doc.getLineTypeTable()->continuousId()));
    group.addEntity(line);

    auto model = std::make_shared<GsModel>(&group);
    GsView view;
    GsViewStyle style;
    style.background = QColor(0, 0, 0, 255);
    view.setModel(model, false);
    view.setStyle(style);
    view.setCamera(GePoint3d(0.0, 0.0, 0.0), 0.25);
    const QImage img = view.renderImage(120, 80, 1, 1.0);
    view.release();

    ASSERT_FALSE(img.isNull());
    int redPixels = 0;
    for (int y = 0; y < img.height(); ++y)
    {
        for (int x = 0; x < img.width(); ++x)
        {
            const QColor c = img.pixelColor(x, y);
            if (c.red() > 180 && c.green() < 40 && c.blue() < 40)
            {
                ++redPixels;
            }
        }
    }
    EXPECT_GT(redPixels, 20) << "DmEntityGroup 直接作为 GsModel 根应渲染出红色水平线";
}

TEST(RenderIncrementalTest, 空白文档射线与构造线预览及增量创建渲染)
{
    ScopedEnvVar gsVerify("YICAD_GS_VERIFY", "1");
    ScopedEnvVar undoVerify("YICAD_UNDO_VERIFY", "1");

    DmDocument doc;
    doc.initDoc();
    DmLayer* layer0 = doc.getLayerTable()->find(QStringLiteral("0"));
    ASSERT_NE(layer0, nullptr);
    const DmTypedId<DmLineType> contId = doc.getLineTypeTable()->continuousId();

    GuiDocumentView view(nullptr, Qt::WindowFlags(), &doc);
    view.setGridOn(false);
    view.setBackground(QColor(0, 0, 0, 255));
    view.setIsDrawCursor(false);
    view.setDraftMode(true);
    view.resize(200, 200);
    view.setView(GePoint3d(0.0, 0.0, 0.0), 1.0);

    auto countColor = [](const QImage& img, int x0, int y0, int x1, int y1,
                         const std::function<bool(const QColor&)>& match)
    {
        int count = 0;
        for (int y = y0; y < y1; ++y)
        {
            for (int x = x0; x < x1; ++x)
            {
                if (match(img.pixelColor(x, y)))
                {
                    ++count;
                }
            }
        }
        return count;
    };
    const auto isRed = [](const QColor& c) { return c.red() > 100 && c.green() < 40 && c.blue() < 40; };
    const auto isGreen = [](const QColor& c) { return c.green() > 100 && c.red() < 40 && c.blue() < 40; };

    // 空白画布基线（含原点坐标轴标记），后续清空预览/撤销均与此逐像素比对
    const QImage empty = view.grabFrame();
    ASSERT_FALSE(empty.isNull());

    // 1. 空白文档中预览射线（基点 (0,-30.5) 避开原点标记，+x 方向，红色）
    {
        DmEntityGroup* preview = view.getPreviewContainer();
        auto* ray = new DmRay(nullptr, RayData(GePoint3d(0.0, -30.5, 0.0), GeVector3d(1.0, 0.0, 0.0)));
        ray->setDocument(&doc);
        ray->setLayer(layer0);
        ray->setPen(DmPen(DmColor(255, 0, 0), DM::Width00, contId));
        preview->addEntity(ray);
        view.specifyPreviewModified();

        const QImage img = view.grabFrame();
        ASSERT_FALSE(img.isNull());
        EXPECT_GT(countColor(img, 105, 110, 200, 150, isRed), 80) << "射线预览应在 +x 侧可见";
        EXPECT_EQ(countColor(img, 0, 110, 95, 150, isRed), 0) << "射线预览不应延伸到 -x 侧";

        preview->clear();
        view.specifyPreviewModified();
        const QImage cleared = view.grabFrame();
        yicad_test::expectIdenticalImage(QStringLiteral("incremental_infinite_ray_cleared"), empty, cleared);
    }

    // 2. 空白文档中预览构造线（基点 (-30.5,0) 避开原点标记，y 方向，绿色）
    {
        DmEntityGroup* preview = view.getPreviewContainer();
        auto* xline = new DmXline(nullptr, XLineData(GePoint3d(-30.5, 0.0, 0.0), GeVector3d(0.0, 1.0, 0.0)));
        xline->setDocument(&doc);
        xline->setLayer(layer0);
        xline->setPen(DmPen(DmColor(0, 255, 0), DM::Width00, contId));
        preview->addEntity(xline);
        view.specifyPreviewModified();

        const QImage img = view.grabFrame();
        ASSERT_FALSE(img.isNull());
        EXPECT_GT(countColor(img, 50, 0, 90, 95, isGreen), 80) << "构造线预览应在 +y 侧可见";
        EXPECT_GT(countColor(img, 50, 105, 90, 200, isGreen), 80) << "构造线预览应在 -y 侧可见";

        preview->clear();
        view.specifyPreviewModified();
        const QImage cleared = view.grabFrame();
        yicad_test::expectIdenticalImage(QStringLiteral("incremental_infinite_xline_cleared"), empty, cleared);
    }

    // 3. 增量提交射线与构造线到空白文档，验证与整图重建一致以及撤销/重做
    DmRay* docRay = nullptr;
    DmXline* docXline = nullptr;
    inTransaction(doc, [&]() {
        docRay = new DmRay(nullptr, RayData(GePoint3d(0.0, -30.5, 0.0), GeVector3d(1.0, 0.0, 0.0)));
        docRay->setDocument(&doc);
        docRay->setLayer(layer0);
        docRay->setPen(DmPen(DmColor(255, 0, 0), DM::Width00, contId));
        doc.activeSpace()->add(docRay);

        docXline = new DmXline(nullptr, XLineData(GePoint3d(-30.5, 0.0, 0.0), GeVector3d(0.0, 1.0, 0.0)));
        docXline->setDocument(&doc);
        docXline->setLayer(layer0);
        docXline->setPen(DmPen(DmColor(0, 255, 0), DM::Width00, contId));
        doc.activeSpace()->add(docXline);
    });

    const QImage created = view.grabFrame();
    EXPECT_GT(countColor(created, 105, 110, 200, 150, isRed), 80);
    EXPECT_EQ(countColor(created, 0, 110, 95, 150, isRed), 0);
    EXPECT_GT(countColor(created, 50, 0, 90, 95, isGreen), 80);
    EXPECT_GT(countColor(created, 50, 105, 90, 200, isGreen), 80);

    view.graphicsModel()->invalidate();
    const QImage rebuilt = view.grabFrame();
    yicad_test::expectIdenticalImage(QStringLiteral("incremental_infinite_create"), rebuilt, created);
    EXPECT_EQ(view.graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);

    doc.undo();
    const QImage undone = view.grabFrame();
    yicad_test::expectIdenticalImage(QStringLiteral("incremental_infinite_undo"), empty, undone);
    EXPECT_EQ(view.graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);

    doc.redo();
    const QImage redone = view.grabFrame();
    yicad_test::expectIdenticalImage(QStringLiteral("incremental_infinite_redo"), created, redone);
    EXPECT_EQ(view.graphicsModel()->verifyMismatches(), 0u);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST(RenderIncrementalTest, 仅含有限包围框块参照时仍渲染块内无限线)
{
    DmDocument doc;
    doc.initDoc();
    DmLayer* layer0 = doc.getLayerTable()->find(QStringLiteral("0"));
    ASSERT_NE(layer0, nullptr);
    const DmTypedId<DmLineType> contId = doc.getLineTypeTable()->continuousId();

    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("INF_BLK"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(blk);
    const DmTypedId<DmBlock> blkId(blk->getId());
    ASSERT_TRUE(blkId.isValid());

    // 偏移到世界 y = -30.5（经 1e-4 缩放后），避开原点坐标轴标记
    auto* xline = new DmXline(nullptr, XLineData(GePoint3d(0.0, -3.05e5, 0.0), GeVector3d(1.0, 0.0, 0.0)));
    xline->setDocument(&doc);
    xline->setLayer(layer0);
    xline->setPen(DmPen(DmColor(255, 0, 0), DM::Width00, contId));
    ASSERT_TRUE(blk->getEntityTable().add_direct(xline));

    auto* finiteLine = new DmLine(nullptr, GePoint3d(-10.0, -10.0, 0.0), GePoint3d(10.0, 10.0, 0.0));
    finiteLine->setDocument(&doc);
    finiteLine->setLayer(layer0);
    finiteLine->setPen(DmPen(DmColor(0, 0, 255), DM::Width00, contId));
    ASSERT_TRUE(blk->getEntityTable().add_direct(finiteLine));

    // 极小缩放使块参照自身包围框（1e10 * 1e-4 = 1e6）落在有限分块而非全局分块 m_cells[0]
    auto* ref = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("INF_BLK"), GePoint3d(0.0, 0.0, 0.0),
                             GeVector3d(1.0e-4, 1.0e-4, 1.0e-4), 0.0, 1, 1,
                             GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable(), DM::Update));
    ref->setDocument(&doc);
    ref->setLayer(layer0);
    ref->setBlockId(blkId);
    ref->setPen(DmPen(DmColor(255, 255, 255), DM::Width00, contId));
    ref->update();
    ASSERT_TRUE(doc.modelSpace()->add_direct(ref));

    GuiDocumentView view(nullptr, Qt::WindowFlags(), &doc);
    view.setGridOn(false);
    view.setBackground(QColor(0, 0, 0, 255));
    view.setIsDrawCursor(false);
    view.setDraftMode(true);
    view.resize(200, 200);
    view.setView(GePoint3d(0.0, 0.0, 0.0), 1.0);

    const QImage img = view.grabFrame();
    ASSERT_FALSE(img.isNull());
    int redPixels = 0;
    for (int y = 110; y < 150; ++y)
    {
        for (int x = 0; x < img.width(); ++x)
        {
            const QColor c = img.pixelColor(x, y);
            if (c.red() > 100 && c.green() < 40 && c.blue() < 40)
            {
                ++redPixels;
            }
        }
    }
    EXPECT_GT(redPixels, 180) << "即使 m_cells[0] 为空，块参照内的红色构造线也应渲染出来";
}
