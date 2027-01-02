/// @file test_document_listener.cpp
/// @brief 文档监听接口 DmDocumentListener 的单元测试
///
/// 分层重组 S3 让文档不再持有视图，改为通知任意多个监听者（doc/LAYER_RESTRUCTURE_PLAN.md
/// 7.2 节）。覆盖：注册与注销；选择集 SelectionSet 的修改只发自己的 changed()，不通知文档的
/// 监听者（doc/SELECTION_SET_PLAN.md 第 4 步）；DmClipboard::copyFrom 复制
/// 不改选中状态，也不通知；块编辑进入与退出时收到绘制容器切换；画布 GuiDocumentView 关联文档时注册，
/// 换文档或析构时注销。
///
/// 实体用 EntityTable::add_direct 放进表，块编辑通过 DmDocument::beginBlockEdit/discardBlockEdit，
/// 都不经事务。

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmClipboard.h"
#include "DmDocument.h"
#include "DmDocumentListener.h"
#include "DmLine.h"
#include "EntityTable.h"
#include "GuiDocumentView.h"
#include "SelectionSet.h"

namespace
{
/// @brief 记录收到的通知
struct RecordingListener : DmDocumentListener
{
    int modifiedCount = 0;
    int redrawCount = 0;
    int historyChangedCount = 0;
    std::vector<DmBlock*> activeBlocks;

    void documentModified() override { ++modifiedCount; }
    void redrawRequested() override { ++redrawCount; }
    void historyChanged() override { ++historyChangedCount; }
    void activeSpaceChanged(DmBlock* editingBlock) override { activeBlocks.push_back(editingBlock); }
};

/// @brief 一份空文档，注册了一个记录通知的监听者
struct DocumentListenerFixture : ::testing::Test
{
    DmDocument doc;
    RecordingListener listener;

    DocumentListenerFixture() { doc.addListener(&listener); }
    ~DocumentListenerFixture() override { doc.removeListener(&listener); }

    /// @brief 在 "0" 图层上加一条直线
    DmLine* addLine(const GePoint3d& a, const GePoint3d& b)
    {
        auto* line = new DmLine(GePoint3d(a.x, a.y, a.z), GePoint3d(b.x, b.y, b.z));
        line->setDocument(&doc);
        line->setLayer(QStringLiteral("0"));
        line->calculateBorders();
        EXPECT_TRUE(doc.activeSpace()->add_direct(line));
        return line;
    }
};

/// @brief 数重绘次数的画布：文档的重绘通知经 redraw() 到达
class CountingView : public GuiDocumentView
{
public:
    using GuiDocumentView::GuiDocumentView;

    int redrawCount = 0;
    void redraw() override { ++redrawCount; }
};
}  // namespace

TEST_F(DocumentListenerFixture, 重新生成通知全部监听者修改并重绘)
{
    RecordingListener second;
    doc.addListener(&second);

    doc.regenerate();
    EXPECT_EQ(listener.modifiedCount, 1);
    EXPECT_EQ(listener.redrawCount, 1);
    EXPECT_EQ(second.modifiedCount, 1);
    EXPECT_EQ(second.redrawCount, 1);

    doc.removeListener(&second);
}

TEST_F(DocumentListenerFixture, 画笔与实体修改只通知已修改)
{
    doc.specifyPenModified();
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    doc.specifyModifiedEntity(line);

    EXPECT_EQ(listener.modifiedCount, 2);
    EXPECT_EQ(listener.redrawCount, 0);
}

TEST_F(DocumentListenerFixture, 重复注册只通知一次注销后不再通知)
{
    doc.addListener(&listener);
    doc.addListener(nullptr);
    doc.regenerate();
    EXPECT_EQ(listener.modifiedCount, 1);

    doc.removeListener(&listener);
    doc.regenerate();
    EXPECT_EQ(listener.modifiedCount, 1);
    EXPECT_EQ(listener.redrawCount, 1);
}

TEST_F(DocumentListenerFixture, 选择集的各种修改发出changed而不通知文档)
{
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    SelectionSet selection(doc);
    int changed = 0;
    QObject::connect(&selection, &SelectionSet::changed,
                     [&changed](SelectionChangeReason reason)
                     {
                         EXPECT_EQ(reason, SelectionChangeReason::Programmatic);
                         ++changed;
                     });

    selection.toggle(line);
    EXPECT_TRUE(selection.contains(line));
    EXPECT_EQ(changed, 1);

    selection.clear();
    EXPECT_FALSE(selection.contains(line));
    EXPECT_EQ(changed, 2);

    selection.selectWindow(GePoint3d(-1.0, -1.0), GePoint3d(11.0, 1.0));
    EXPECT_TRUE(selection.contains(line));
    EXPECT_EQ(changed, 3);

    selection.selectLayer(QStringLiteral("0"), false);
    EXPECT_FALSE(selection.contains(line));
    EXPECT_EQ(changed, 4);

    selection.add(line);
    EXPECT_TRUE(selection.contains(line));
    EXPECT_EQ(changed, 5);

    selection.remove(line);
    EXPECT_FALSE(selection.contains(line));
    EXPECT_EQ(changed, 6);

    selection.selectAll();
    EXPECT_TRUE(selection.contains(line));
    EXPECT_EQ(changed, 7);

    EXPECT_EQ(listener.modifiedCount, 0);
    EXPECT_EQ(listener.redrawCount, 0);
}

TEST_F(DocumentListenerFixture, 剪贴板复制不改选中状态也不通知)
{
    // 复制接收显式的实体列表，取消选中由调用方决定（doc/SELECTION_SET_PLAN.md 3.1 节）；
    // DmClipboard::copyFrom 只克隆实体到剪贴板，不改来源文档，所以也不通知监听者。
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    SelectionSet selection(doc);
    selection.add(line);

    DMCLIPBOARD->copyFrom(&doc, {line}, GePoint3d(0.0, 0.0, 0.0));

    EXPECT_EQ(DMCLIPBOARD->count(), 1u);
    EXPECT_TRUE(selection.contains(line));
    EXPECT_EQ(listener.modifiedCount, 0);
    EXPECT_EQ(listener.redrawCount, 0);

    DMCLIPBOARD->clear();
}

TEST_F(DocumentListenerFixture, 块编辑进入与退出时切换绘制容器)
{
    DmBlockData data;
    data.name = QStringLiteral("B");
    auto* block = new DmBlock(&doc, data);
    doc.getBlockTable()->add_direct(block);

    ASSERT_TRUE(doc.beginBlockEdit(block));
    EXPECT_EQ(doc.getEditingBlock(), block);
    ASSERT_EQ(listener.activeBlocks.size(), 1u);
    EXPECT_EQ(listener.activeBlocks[0], block);
    EXPECT_EQ(listener.historyChangedCount, 1);
    // 进入后随即重新生成
    EXPECT_EQ(listener.modifiedCount, 1);
    EXPECT_EQ(listener.redrawCount, 1);

    ASSERT_TRUE(doc.discardBlockEdit());
    EXPECT_EQ(doc.getEditingBlock(), nullptr);
    ASSERT_EQ(listener.activeBlocks.size(), 2u);
    EXPECT_EQ(listener.activeBlocks[1], nullptr);
    EXPECT_EQ(listener.historyChangedCount, 2);

    // 多层嵌套块编辑与 commitBlockEdit 同样按栈顶通知 activeSpaceChanged
    DmBlockData childData;
    childData.name = QStringLiteral("Child");
    auto* child = new DmBlock(&doc, childData);
    doc.getBlockTable()->add_direct(child);

    ASSERT_TRUE(doc.beginBlockEdit(block));
    ASSERT_TRUE(doc.beginBlockEdit(child));
    ASSERT_EQ(listener.activeBlocks.size(), 4u);
    EXPECT_EQ(listener.activeBlocks[2], block);
    EXPECT_EQ(listener.activeBlocks[3], child);
    EXPECT_TRUE(doc.isEditingBlock(block));
    EXPECT_TRUE(doc.isEditingBlock(child));

    ASSERT_TRUE(doc.commitBlockEdit());
    ASSERT_EQ(listener.activeBlocks.size(), 5u);
    EXPECT_EQ(listener.activeBlocks[4], block);
    EXPECT_TRUE(doc.isEditingBlock(block));
    EXPECT_FALSE(doc.isEditingBlock(child));

    ASSERT_TRUE(doc.commitBlockEdit());
    ASSERT_EQ(listener.activeBlocks.size(), 6u);
    EXPECT_EQ(listener.activeBlocks[5], nullptr);
}

TEST_F(DocumentListenerFixture, 编辑块不变时不通知活跃空间切换)
{
    doc.setEditBlock(nullptr);
    EXPECT_TRUE(listener.activeBlocks.empty());
}

TEST(DocumentViewListenerTest, 画布关联文档时注册换文档时注销)
{
    DmDocument doc;
    DmDocument other;
    CountingView view(nullptr, Qt::WindowFlags(), &doc);

    doc.regenerate();
    EXPECT_EQ(view.redrawCount, 1);

    view.setDocument(&other);
    doc.regenerate();
    EXPECT_EQ(view.redrawCount, 1);
    other.regenerate();
    EXPECT_EQ(view.redrawCount, 2);

    view.setDocument(nullptr);
    other.regenerate();
    EXPECT_EQ(view.redrawCount, 2);
}

TEST(DocumentViewListenerTest, 画布析构时从文档注销)
{
    DmDocument doc;
    RecordingListener listener;
    doc.addListener(&listener);

    auto view = std::make_unique<CountingView>(nullptr, Qt::WindowFlags(), &doc);
    view.reset();

    // 画布漏注销时这里会调用已释放的对象：Debug 堆把释放的内存填成 0xDD，必然崩溃；
    // Release 下不保证能暴露
    doc.regenerate();
    EXPECT_EQ(listener.redrawCount, 1);

    doc.removeListener(&listener);
}

TEST(DocumentListenerReentrancyTest, 回调内注销自身不崩溃且其他监听者仍收到通知)
{
    struct UnsubscribingListener : DmDocumentListener
    {
        DmDocument* doc = nullptr;
        enum class EventKind
        {
            EntitiesChanged,
            DocumentModified,
            RedrawRequested,
            HistoryChanged,
            ActiveSpaceChanged,
        };
        EventKind target = EventKind::DocumentModified;
        int callCount = 0;

        void maybeUnsubscribe(EventKind kind)
        {
            if (doc && kind == target)
            {
                ++callCount;
                doc->removeListener(this);
            }
        }

        void entitiesChanged(const DmChangeSet&) override { maybeUnsubscribe(EventKind::EntitiesChanged); }
        void documentModified() override { maybeUnsubscribe(EventKind::DocumentModified); }
        void redrawRequested() override { maybeUnsubscribe(EventKind::RedrawRequested); }
        void historyChanged() override { maybeUnsubscribe(EventKind::HistoryChanged); }
        void activeSpaceChanged(DmBlock*) override { maybeUnsubscribe(EventKind::ActiveSpaceChanged); }
    };

    DmDocument doc;
    RecordingListener survivor;
    doc.addListener(&survivor);

    // 1. documentModified
    {
        UnsubscribingListener self;
        self.doc = &doc;
        self.target = UnsubscribingListener::EventKind::DocumentModified;
        doc.addListener(&self);
        doc.notifyDocumentModified();
        EXPECT_EQ(self.callCount, 1);
        EXPECT_EQ(survivor.modifiedCount, 1);
        doc.notifyDocumentModified();
        EXPECT_EQ(self.callCount, 1);
        EXPECT_EQ(survivor.modifiedCount, 2);
    }

    // 2. entitiesChanged
    {
        UnsubscribingListener self;
        self.doc = &doc;
        self.target = UnsubscribingListener::EventKind::EntitiesChanged;
        doc.addListener(&self);
        auto* line = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0));
        line->setDocument(&doc);
        line->setLayer(QStringLiteral("0"));
        ASSERT_TRUE(doc.activeSpace()->add_direct(line));
        doc.flushChanges();
        EXPECT_EQ(self.callCount, 1);
        doc.activeSpace()->notifyEntityModified(line);
        doc.flushChanges();
        EXPECT_EQ(self.callCount, 1);
    }

    // 3. redrawRequested
    {
        UnsubscribingListener self;
        self.doc = &doc;
        self.target = UnsubscribingListener::EventKind::RedrawRequested;
        doc.addListener(&self);
        const int before = survivor.redrawCount;
        doc.requestRedraw();
        EXPECT_EQ(self.callCount, 1);
        EXPECT_EQ(survivor.redrawCount, before + 1);
        doc.requestRedraw();
        EXPECT_EQ(self.callCount, 1);
        EXPECT_EQ(survivor.redrawCount, before + 2);
    }

    // 4. historyChanged 与 activeSpaceChanged
    {
        DmBlockData data;
        data.name = QStringLiteral("ReentBlock");
        auto* block = new DmBlock(&doc, data);
        doc.getBlockTable()->add_direct(block);

        UnsubscribingListener selfHistory;
        selfHistory.doc = &doc;
        selfHistory.target = UnsubscribingListener::EventKind::HistoryChanged;
        doc.addListener(&selfHistory);
        ASSERT_TRUE(doc.beginBlockEdit(block));
        EXPECT_EQ(selfHistory.callCount, 1);
        doc.removeListener(&selfHistory);

        UnsubscribingListener selfSpace;
        selfSpace.doc = &doc;
        selfSpace.target = UnsubscribingListener::EventKind::ActiveSpaceChanged;
        doc.addListener(&selfSpace);
        ASSERT_TRUE(doc.discardBlockEdit());
        EXPECT_EQ(selfSpace.callCount, 1);
        EXPECT_EQ(survivor.activeBlocks.back(), nullptr);
        doc.removeListener(&selfSpace);
    }

    doc.removeListener(&survivor);
}

TEST(DocumentListenerReentrancyTest, 监听者A回调内注销尚未通知的监听者B则B不会被调用)
{
    struct CancellingListener : DmDocumentListener
    {
        DmDocument* doc = nullptr;
        DmDocumentListener* target = nullptr;
        int callCount = 0;

        void documentModified() override
        {
            ++callCount;
            if (doc && target)
            {
                doc->removeListener(target);
            }
        }
        void redrawRequested() override
        {
            ++callCount;
            if (doc && target)
            {
                doc->removeListener(target);
            }
        }
    };

    DmDocument doc;
    CancellingListener listenerA;
    RecordingListener listenerB;
    listenerA.doc = &doc;
    listenerA.target = &listenerB;

    doc.addListener(&listenerA);
    doc.addListener(&listenerB);

    doc.notifyDocumentModified();
    EXPECT_EQ(listenerA.callCount, 1);
    EXPECT_EQ(listenerB.modifiedCount, 0);

    doc.addListener(&listenerB);
    doc.requestRedraw();
    EXPECT_EQ(listenerA.callCount, 2);
    EXPECT_EQ(listenerB.redrawCount, 0);

    doc.removeListener(&listenerA);
}
