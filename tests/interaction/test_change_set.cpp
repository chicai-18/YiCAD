/// @file test_change_set.cpp
/// @brief 文档的变更集（DmChangeTracker、DmChangeSet、DmDocumentListener::entitiesChanged）的单元测试
///
/// 渲染方案第 4.1 步（doc/RENDER_PLAN.md 第 4.3.6 节）：实体表与各符号表在增、删、改时向文档登记，
/// 撤销系统在提交、撤销、重做、回滚之后补登并交出，读盘结束时交出全部重建。覆盖：
/// 没有监听者时不记录；add_direct 等不走命令的路径；事务的提交、撤销、重做与回滚；释放了的实体只给地址；
/// 块内图元的改动同时登记块定义；图层表的修改；读盘的全部重建；修订号的递增；
/// 先于 documentModified() 交出。
///
/// 事务照 test_selection_set 的做法：先 start 再改，最后 commit。

#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

#include <QTemporaryDir>

#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmChangeSet.h"
#include "DmDocument.h"
#include "DmDocumentListener.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "EntityTable.h"
#include "FilterOcdIO.h"
#include "Transaction.h"

namespace
{
/// @brief 记下收到的变更集与通知的先后
struct ChangeRecorder : DmDocumentListener
{
    std::vector<DmChangeSet> changes;
    std::vector<char> order;  ///< 'c' 为 entitiesChanged，'m' 为 documentModified
    int historyChangedCount = 0;

    void documentModified() override { order.push_back('m'); }
    void redrawRequested() override {}
    void historyChanged() override { ++historyChangedCount; }
    void entitiesChanged(const DmChangeSet& c) override
    {
        changes.push_back(c);
        order.push_back('c');
    }

    /// @brief 全部收到的变更里，改动过的实体
    std::vector<DmEntity*> touched() const
    {
        std::vector<DmEntity*> result;
        for (const DmChangeSet& c : changes)
        {
            for (const DmEntityChange& e : c.entities)
            {
                result.push_back(e.entity);
            }
        }
        return result;
    }
};

bool contains(const std::vector<DmEntity*>& list, const DmEntity* e)
{
    return std::find(list.begin(), list.end(), e) != list.end();
}

struct ChangeSetFixture : ::testing::Test
{
    DmDocument doc;
    ChangeRecorder recorder;

    ChangeSetFixture() { doc.addListener(&recorder); }
    ~ChangeSetFixture() override { doc.removeListener(&recorder); }

    DmLine* makeLine(double y)
    {
        auto* line = new DmLine(GePoint3d(0.0, y, 0.0), GePoint3d(10.0, y, 0.0));
        line->setDocument(&doc);
        line->setLayer(QStringLiteral("0"));
        line->calculateBorders();
        return line;
    }
};
}  // namespace

TEST(ChangeSet, 没有监听者时不记录但修订号照样递增)
{
    DmDocument doc;
    auto* line = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0));
    line->setDocument(&doc);
    const std::uint64_t before = line->revision();
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
    EXPECT_GT(line->revision(), before);
    EXPECT_FALSE(doc.changeTracker().hasPendingChanges());
}

TEST_F(ChangeSetFixture, 不走命令的添加在通知修改时交出且先于documentModified)
{
    DmLine* line = makeLine(0.0);
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
    EXPECT_TRUE(doc.changeTracker().isPending(line));
    EXPECT_TRUE(recorder.changes.empty()) << "登记后不立即交出";

    doc.notifyDocumentModified();
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].entity, line);
    EXPECT_EQ(recorder.changes[0].entities[0].ownerBlock, doc.getBlockTable()->modelSpaceBlock()) << "模型空间";
    EXPECT_TRUE(recorder.changes[0].blocks.empty()) << "空间块实体变更不应把空间块加入共享块列表";
    EXPECT_EQ(recorder.order, (std::vector<char>{'c', 'm'}));
    EXPECT_FALSE(doc.changeTracker().hasPendingChanges());

    doc.notifyDocumentModified();
    EXPECT_EQ(recorder.changes.size(), 1u) << "没有变更时不调用 entitiesChanged";
}

TEST_F(ChangeSetFixture, 事务的提交撤销重做都交出改动的实体)
{
    DmLine* line = makeLine(0.0);
    {
        Transaction t("Add", &doc);
        t.start();
        doc.activeSpace()->add(line);
        t.commit();
    }
    ASSERT_FALSE(recorder.changes.empty());
    EXPECT_TRUE(contains(recorder.touched(), line));
    EXPECT_FALSE(line->isErased());

    recorder.changes.clear();
    doc.undo();
    EXPECT_TRUE(contains(recorder.touched(), line)) << "撤销添加：实体被删除，接收方按 isErased 判断";
    EXPECT_TRUE(line->isErased());

    recorder.changes.clear();
    doc.redo();
    EXPECT_TRUE(contains(recorder.touched(), line));
    EXPECT_FALSE(line->isErased());
}

TEST_F(ChangeSetFixture, 修改与删除经事务登记修改递增修订号)
{
    DmLine* line = makeLine(0.0);
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
    doc.flushChanges();
    recorder.changes.clear();

    const std::uint64_t before = line->revision();
    {
        Transaction t("Move", &doc);
        t.start();
        doc.activeSpace()->startModify(line);
        line->move(GeVector3d(0.0, 5.0, 0.0));
        t.commit();
    }
    EXPECT_TRUE(contains(recorder.touched(), line));
    EXPECT_GT(line->revision(), before);

    recorder.changes.clear();
    {
        Transaction t("Delete", &doc);
        t.start();
        doc.activeSpace()->remove(line);
        t.commit();
    }
    EXPECT_TRUE(contains(recorder.touched(), line));
    EXPECT_TRUE(line->isErased());
}

TEST_F(ChangeSetFixture, 回滚交出被撤回的实体)
{
    // 1. 新建实体在同一事务内回滚：按规则 A 永久销毁，只给地址，entities 不留悬空指针
    DmLine* added = makeLine(0.0);
    const void* addedAddr = added;
    {
        Transaction t("Add", &doc);
        t.start();
        doc.activeSpace()->add(added);
        t.rollback();
    }
    EXPECT_EQ(doc.activeSpace()->count(), 0);
    EXPECT_FALSE(contains(recorder.touched(), added));
    bool foundDestroyed = false;
    for (const DmChangeSet& cs : recorder.changes)
    {
        if (std::find(cs.destroyedEntities.begin(), cs.destroyedEntities.end(), addedAddr) != cs.destroyedEntities.end())
        {
            foundDestroyed = true;
            break;
        }
    }
    EXPECT_TRUE(foundDestroyed);

    // 2. 对已有实体执行删除/修改后回滚：实体存活并还原状态，且登记到 touched()
    DmLine* existing = makeLine(1.0);
    ASSERT_TRUE(doc.activeSpace()->add_direct(existing));
    doc.flushChanges();
    recorder.changes.clear();
    {
        Transaction t("ModifyAndRemove", &doc);
        t.start();
        doc.activeSpace()->startModify(existing);
        existing->move(GeVector3d(5.0, 0.0, 0.0));
        doc.activeSpace()->remove(existing);
        t.rollback();
    }
    EXPECT_EQ(doc.activeSpace()->count(), 1);
    EXPECT_FALSE(existing->isErased());
    ASSERT_TRUE(existing->getStartpoint().has_value());
    EXPECT_DOUBLE_EQ(existing->getStartpoint()->x, 0.0);
    EXPECT_TRUE(contains(recorder.touched(), existing));
}

TEST_F(ChangeSetFixture, 释放的实体只给地址且作废之前的登记)
{
    DmLine* line = makeLine(0.0);
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
    const void* address = line;
    doc.activeSpace()->remove_direct(line);  // 释放
    doc.flushChanges();

    ASSERT_EQ(recorder.changes.size(), 1u);
    EXPECT_TRUE(recorder.changes[0].entities.empty()) << "释放前的登记作废，不能再解引用";
    ASSERT_EQ(recorder.changes[0].destroyedEntities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].destroyedEntities[0], address);
}

TEST_F(ChangeSetFixture, 块内图元的改动同时登记块定义)
{
    auto* block = new DmBlock(&doc, DmBlockData(QStringLiteral("B"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(block);
    doc.flushChanges();
    recorder.changes.clear();

    DmLine* line = makeLine(0.0);
    ASSERT_TRUE(block->getEntityTable().add_direct(line));
    doc.flushChanges();

    ASSERT_EQ(recorder.changes.size(), 1u);
    const DmChangeSet& c = recorder.changes[0];
    ASSERT_EQ(c.entities.size(), 1u);
    EXPECT_EQ(c.entities[0].entity, line);
    EXPECT_EQ(c.entities[0].ownerBlock, block);
    EXPECT_EQ(c.blocks, (std::vector<const DmBlock*>{block}));
}

TEST_F(ChangeSetFixture, 释放块定义时作废块内图元的登记)
{
    auto* block = new DmBlock(&doc, DmBlockData(QStringLiteral("B"), GePoint3d(0.0, 0.0, 0.0), false));
    DmLine* line = makeLine(0.0);
    ASSERT_TRUE(block->getEntityTable().add_direct(line));
    const void* address = block;
    delete block;  // 块没进块表，图元随实体表析构直接释放
    doc.flushChanges();

    ASSERT_EQ(recorder.changes.size(), 1u);
    EXPECT_TRUE(recorder.changes[0].entities.empty());
    EXPECT_TRUE(recorder.changes[0].blocks.empty());
    EXPECT_EQ(recorder.changes[0].destroyedBlocks, (std::vector<const void*>{address}));
}

TEST_F(ChangeSetFixture, 图层的增改登记图层表)
{
    {
        Transaction t("Layer", &doc);
        t.start();
        auto* layer = new DmLayer(QStringLiteral("L1"));
        layer->setDocument(&doc);
        doc.getLayerTable()->add(layer);
        t.commit();
    }
    ASSERT_FALSE(recorder.changes.empty());
    EXPECT_TRUE(recorder.changes.back().layersChanged);

    recorder.changes.clear();
    doc.undo();
    ASSERT_FALSE(recorder.changes.empty()) << "撤销时由撤销系统按命令类型补登";
    EXPECT_TRUE(recorder.changes.back().layersChanged);
}

TEST_F(ChangeSetFixture, 读盘交出全部重建而不逐个列出实体)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString file = dir.filePath(QStringLiteral("a.ycd"));
    {
        DmDocument source;
        for (int i = 0; i < 3; ++i)
        {
            auto* line = new DmLine(GePoint3d(0.0, i, 0.0), GePoint3d(1.0, i, 0.0));
            line->setDocument(&source);
            line->setLayer(QStringLiteral("0"));
            ASSERT_TRUE(source.activeSpace()->add_direct(line));
        }
        FilterOcdIO filter;
        ASSERT_TRUE(filter.fileExport(source, file, QString()));
    }

    ASSERT_TRUE(doc.readNativeFile(file).ok());
    ASSERT_EQ(recorder.changes.size(), 1u);
    EXPECT_TRUE(recorder.changes[0].fullRebuild);
    EXPECT_TRUE(recorder.changes[0].entities.empty());
    EXPECT_EQ(doc.activeSpace()->count(), 3);
}

TEST_F(ChangeSetFixture, 文档变量的修改登记)
{
    doc.addVariable(QStringLiteral("$LTSCALE"), 2.0, 40);
    doc.flushChanges();
    ASSERT_EQ(recorder.changes.size(), 1u);
    EXPECT_TRUE(recorder.changes[0].variablesChanged);
}

TEST_F(ChangeSetFixture, 经命令修改文档变量时提交撤销重做都登记)
{
    // 线型管理器改 LTSCALE 走 modifyVariablesTransactional（可撤销）
    {
        Transaction t("LTSCALE", &doc);
        t.start();
        QHash<QString, DmVariable> variables;
        variables.insert(QStringLiteral("$LTSCALE"), DmVariable(2.0, 40));
        doc.modifyVariablesTransactional(variables);
        t.commit();
    }
    ASSERT_FALSE(recorder.changes.empty());
    EXPECT_TRUE(recorder.changes.back().variablesChanged);
    EXPECT_DOUBLE_EQ(doc.getVariableDouble(QStringLiteral("$LTSCALE"), 1.0), 2.0);

    recorder.changes.clear();
    doc.undo();
    ASSERT_FALSE(recorder.changes.empty());
    EXPECT_TRUE(recorder.changes.back().variablesChanged);
    EXPECT_DOUBLE_EQ(doc.getVariableDouble(QStringLiteral("$LTSCALE"), 1.0), 1.0);

    recorder.changes.clear();
    doc.redo();
    ASSERT_FALSE(recorder.changes.empty());
    EXPECT_TRUE(recorder.changes.back().variablesChanged);
}

TEST_F(ChangeSetFixture, 事务修改当前画笔登记activePenChanged并通知historyChanged)
{
    const DmPen originPen = doc.getActivePen();
    const DmPen newPen(DmColor(255, 0, 0), DM::Width05, doc.getLineTypeTable()->getLineTypeContinuous());
    recorder.changes.clear();
    recorder.historyChangedCount = 0;

    {
        Transaction t("ActivePen", &doc);
        t.start();
        doc.setActivePenTransactional(newPen);
        t.commit();
    }
    ASSERT_FALSE(recorder.changes.empty());
    EXPECT_TRUE(recorder.changes.back().activePenChanged);
    EXPECT_GT(recorder.historyChangedCount, 0);
    EXPECT_EQ(doc.getActivePen().getColor().red(), 255);

    recorder.changes.clear();
    recorder.historyChangedCount = 0;
    doc.undo();
    ASSERT_FALSE(recorder.changes.empty());
    EXPECT_TRUE(recorder.changes.back().activePenChanged);
    EXPECT_GT(recorder.historyChangedCount, 0);
    EXPECT_EQ(doc.getActivePen().getColor(), originPen.getColor());

    recorder.changes.clear();
    recorder.historyChangedCount = 0;
    doc.redo();
    ASSERT_FALSE(recorder.changes.empty());
    EXPECT_TRUE(recorder.changes.back().activePenChanged);
    EXPECT_GT(recorder.historyChangedCount, 0);
    EXPECT_EQ(doc.getActivePen().getColor().red(), 255);
}

TEST_F(ChangeSetFixture, 实体变更标志位运算与辅助函数)
{
    DmEntityChangeFlag flags = DmEntityChangeFlag::None;
    EXPECT_FALSE(hasFlag(flags, DmEntityChangeFlag::Added));
    EXPECT_FALSE(hasFlag(flags, DmEntityChangeFlag::Modified));

    flags = DmEntityChangeFlag::Added | DmEntityChangeFlag::Modified;
    EXPECT_TRUE(hasFlag(flags, DmEntityChangeFlag::Added));
    EXPECT_TRUE(hasFlag(flags, DmEntityChangeFlag::Modified));
    EXPECT_FALSE(hasFlag(flags, DmEntityChangeFlag::Erased));
    EXPECT_EQ(flags & DmEntityChangeFlag::Added, DmEntityChangeFlag::Added);
    EXPECT_EQ(flags & DmEntityChangeFlag::Erased, DmEntityChangeFlag::None);

    flags |= DmEntityChangeFlag::Erased;
    EXPECT_TRUE(hasFlag(flags, DmEntityChangeFlag::Erased));
    EXPECT_TRUE(hasFlag(flags, DmEntityChangeFlag::Added));
}

TEST_F(ChangeSetFixture, 添加修改删除恢复携带正确的变更标志位)
{
    // add_direct -> Added
    DmLine* directLine = makeLine(0.0);
    ASSERT_TRUE(doc.activeSpace()->add_direct(directLine));
    doc.flushChanges();
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::Added);

    // notifyEntityModified -> Modified
    recorder.changes.clear();
    doc.activeSpace()->notifyEntityModified(directLine);
    doc.flushChanges();
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::Modified);

    // 事务 add -> Added；undo -> Erased；redo -> UnErased
    recorder.changes.clear();
    DmLine* txLine = makeLine(2.0);
    {
        Transaction t("Add", &doc);
        t.start();
        doc.activeSpace()->add(txLine);
        t.commit();
    }
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].entity, txLine);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::Added);

    recorder.changes.clear();
    doc.undo();
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].entity, txLine);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::Erased);

    recorder.changes.clear();
    doc.redo();
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].entity, txLine);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::UnErased);

    // 事务 startModify -> Modified；undo -> Modified；redo -> Modified
    recorder.changes.clear();
    {
        Transaction t("Move", &doc);
        t.start();
        doc.activeSpace()->startModify(txLine);
        txLine->move(GeVector3d(1.0, 0.0, 0.0));
        t.commit();
    }
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::Modified);

    recorder.changes.clear();
    doc.undo();
    ASSERT_EQ(recorder.changes.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::Modified);

    recorder.changes.clear();
    doc.redo();
    ASSERT_EQ(recorder.changes.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::Modified);

    // 事务 remove -> Erased；undo -> UnErased；redo -> Erased
    recorder.changes.clear();
    {
        Transaction t("Delete", &doc);
        t.start();
        doc.activeSpace()->remove(txLine);
        t.commit();
    }
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::Erased);

    recorder.changes.clear();
    doc.undo();
    ASSERT_EQ(recorder.changes.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::UnErased);

    recorder.changes.clear();
    doc.redo();
    ASSERT_EQ(recorder.changes.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags, DmEntityChangeFlag::Erased);
}

TEST_F(ChangeSetFixture, 同批次重复登记实体时变更标志按位或合并)
{
    // 1. add_direct + notifyEntityModified -> Added | Modified
    DmLine* addedAndModified = makeLine(0.0);
    ASSERT_TRUE(doc.activeSpace()->add_direct(addedAndModified));
    doc.activeSpace()->notifyEntityModified(addedAndModified);
    doc.flushChanges();
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags,
              DmEntityChangeFlag::Added | DmEntityChangeFlag::Modified);

    // 2. 已有实体同事务 startModify + remove -> Modified | Erased
    recorder.changes.clear();
    {
        Transaction t("ModifyAndRemove", &doc);
        t.start();
        doc.activeSpace()->startModify(addedAndModified);
        addedAndModified->move(GeVector3d(0.0, 3.0, 0.0));
        doc.activeSpace()->remove(addedAndModified);
        t.commit();
    }
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags,
              DmEntityChangeFlag::Modified | DmEntityChangeFlag::Erased);

    // 3. add_direct + 软删 + 恢复 -> Added | Erased | UnErased
    recorder.changes.clear();
    DmLine* toggled = makeLine(5.0);
    ASSERT_TRUE(doc.activeSpace()->add_direct(toggled));
    doc.activeSpace()->setObjectErased(toggled, true);
    doc.activeSpace()->setObjectErased(toggled, false);
    doc.flushChanges();
    ASSERT_EQ(recorder.changes.size(), 1u);
    ASSERT_EQ(recorder.changes[0].entities.size(), 1u);
    EXPECT_EQ(recorder.changes[0].entities[0].flags,
              DmEntityChangeFlag::Added | DmEntityChangeFlag::Erased | DmEntityChangeFlag::UnErased);
}
