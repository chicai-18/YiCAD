/// @file test_selection_set.cpp
/// @brief 文档的选择集 SelectionSet（doc/SELECTION_SET_PLAN.md 第 3、4 步）
///
/// 第 3 步锁住的语义，改存 8B DmObjectId 后照样成立：框选可反选（原在 test_geometry_spatial_query，
/// 随 Selection 移来）、锁定图层上的实体选不中、不可见的实体不算选中但记录保留、entities() 按
/// 实体表的顺序。第 4 步新增：只记当前实体表里的实体、取消全部连不可见的一起清掉、已删除的实体
/// 掉出（删除后撤销回来是未选中）、被撤销修改的实体留下、实体释放后不留悬空记录、进出块编辑清空。
/// 修改后发 changed() 而不通知文档，见 test_document_listener.cpp。
///
/// 实体用 EntityTable::add_direct 放进表；删除、修改的用例走事务与撤销，块编辑走
/// DmDocument::beginBlockEdit/discardBlockEdit。

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmDocument.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "EntityTable.h"
#include "SelectionSet.h"
#include "Transaction.h"

namespace
{
/// @brief 一份空文档与它的选择集
struct SelectionSetFixture : ::testing::Test
{
    DmDocument doc;
    SelectionSet selection{doc};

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
}  // namespace

TEST_F(SelectionSetFixture, 框选可反选)
{
    DmLine* line = addLine(GePoint3d(1.0, 1.0), GePoint3d(2.0, 2.0));

    selection.selectWindow(GePoint3d(0.0, 0.0), GePoint3d(5.0, 5.0), true, false);
    EXPECT_EQ(selection.entities(), std::vector<DmEntity*>{line});

    selection.selectWindow(GePoint3d(0.0, 0.0), GePoint3d(5.0, 5.0), false, false);
    EXPECT_TRUE(selection.isEmpty());
}

TEST_F(SelectionSetFixture, 锁定图层上的实体选不中)
{
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    DmLayer* layer = doc.getLayerTable()->find(QStringLiteral("0"));
    ASSERT_NE(layer, nullptr);
    layer->lock(true);

    selection.add(line);
    EXPECT_FALSE(selection.contains(line));
    selection.toggle(line);
    EXPECT_FALSE(selection.contains(line));
    selection.selectAll();
    EXPECT_FALSE(selection.contains(line));
    selection.selectWindow(GePoint3d(-1.0, -1.0), GePoint3d(11.0, 1.0));
    EXPECT_FALSE(selection.contains(line));
    EXPECT_EQ(selection.count(), 0);
}

TEST_F(SelectionSetFixture, 不可见的实体不算选中但重新可见后仍选中)
{
    // 关掉图层后重新打开，实体仍显示为选中（方案第 5 节）
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    selection.add(line);

    line->setVisible(false);
    EXPECT_FALSE(selection.contains(line));
    EXPECT_TRUE(selection.isEmpty());
    EXPECT_TRUE(selection.entities().empty());

    line->setVisible(true);
    EXPECT_TRUE(selection.contains(line));
    EXPECT_EQ(selection.count(), 1);
}

TEST_F(SelectionSetFixture, 选中的实体按实体表的顺序给出)
{
    DmLine* first = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    DmLine* second = addLine(GePoint3d(0.0, 5.0), GePoint3d(10.0, 5.0));
    DmLine* third = addLine(GePoint3d(0.0, 9.0), GePoint3d(10.0, 9.0));

    selection.add(third);
    selection.add(first);
    EXPECT_EQ(selection.entities(), (std::vector<DmEntity*>{first, third}));
    EXPECT_EQ(selection.count(), 2);
    EXPECT_FALSE(selection.contains(second));

    selection.remove(first);
    EXPECT_EQ(selection.entities(), std::vector<DmEntity*>{third});
    selection.clear();
    EXPECT_TRUE(selection.isEmpty());
}

TEST_F(SelectionSetFixture, 只记当前实体表里的实体)
{
    // 不在表里的实体、克隆出来的实体 id 无效，不能记录，否则它们会彼此算作选中
    DmLine loose(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0));
    selection.add(&loose);
    EXPECT_FALSE(selection.contains(&loose));

    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    selection.add(line);
    std::unique_ptr<DmEntity> clone(line->clone());
    EXPECT_TRUE(selection.contains(line));
    EXPECT_FALSE(selection.contains(clone.get()));
    EXPECT_EQ(selection.count(), 1);
}

TEST_F(SelectionSetFixture, 取消全部连不可见的实体一起清掉)
{
    // 原 selectAll(false) 只取消可见实体，关掉图层再取消全部、重新打开后实体仍选中（方案第 5 节）
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    selection.add(line);
    line->setVisible(false);

    selection.clear();
    line->setVisible(true);
    EXPECT_FALSE(selection.contains(line));
}

TEST_F(SelectionSetFixture, 已删除的实体掉出选择集撤销删除后回来是未选中)
{
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    DmLine* other = addLine(GePoint3d(0.0, 5.0), GePoint3d(10.0, 5.0));
    selection.add(line);
    selection.add(other);
    std::vector<SelectionChangeReason> reasons;
    QObject::connect(&selection, &SelectionSet::changed,
                     [&reasons](SelectionChangeReason reason) { reasons.push_back(reason); });

    Transaction t("Delete", &doc);
    t.start();
    doc.activeSpace()->remove(line);
    t.commit();
    ASSERT_TRUE(line->isErased());
    // 提交时文档通知修改，选择集剔除已删除的实体并发一次 DocumentSync
    EXPECT_EQ(selection.entities(), std::vector<DmEntity*>{other});
    EXPECT_EQ(reasons, (std::vector<SelectionChangeReason>{SelectionChangeReason::DocumentSync}));

    doc.undo();
    ASSERT_FALSE(line->isErased());
    EXPECT_FALSE(selection.contains(line));
    EXPECT_TRUE(selection.contains(other));
}

TEST_F(SelectionSetFixture, 被撤销修改的实体仍然选中)
{
    // 原先修改的撤销命令构造时取消选中，撤销后实体总是未选中（方案第 5 节，D2）
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    selection.add(line);

    Transaction t("Move", &doc);
    t.start();
    doc.activeSpace()->startModify(line);
    line->move(GeVector3d(5.0, 0.0, 0.0));
    t.commit();
    ASSERT_EQ(line->getStartpoint(), GePoint3d(5.0, 0.0, 0.0));
    EXPECT_TRUE(selection.contains(line));

    doc.undo();
    ASSERT_EQ(line->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    EXPECT_TRUE(selection.contains(line));
    doc.redo();
    EXPECT_TRUE(selection.contains(line));
}

TEST_F(SelectionSetFixture, 实体释放后不留悬空记录)
{
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    selection.add(line);

    // 撤销栈清理时实体表真正释放实体，不经文档通知
    ASSERT_TRUE(doc.activeSpace()->remove_direct(line));
    EXPECT_EQ(selection.count(), 0);
    EXPECT_TRUE(selection.isEmpty());
    EXPECT_TRUE(selection.entities().empty());
    EXPECT_FALSE(selection.nearestRef(GePoint3d(0.0, 0.0, 0.0)).has_value());

    // 新实体即使分配在同一地址也不算选中：选择集按 id 记录
    DmLine* another = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    EXPECT_FALSE(selection.contains(another));
}

TEST_F(SelectionSetFixture, 进出块编辑时清空)
{
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    selection.add(line);
    DmBlockData data;
    data.name = QStringLiteral("B");
    auto* block = new DmBlock(&doc, data);
    doc.getBlockTable()->add_direct(block);
    std::vector<SelectionChangeReason> reasons;
    QObject::connect(&selection, &SelectionSet::changed,
                     [&reasons](SelectionChangeReason reason) { reasons.push_back(reason); });

    ASSERT_TRUE(doc.beginBlockEdit(block));
    EXPECT_TRUE(selection.isEmpty());
    ASSERT_EQ(reasons.size(), 1u);
    EXPECT_EQ(reasons.back(), SelectionChangeReason::SpaceChanged);

    // 块编辑时当前实体表是块的，选的是块里的实体
    DmLine* inner = addLine(GePoint3d(0.0, 0.0), GePoint3d(1.0, 1.0));
    selection.add(inner);
    EXPECT_EQ(selection.entities(), std::vector<DmEntity*>{inner});
    ASSERT_EQ(reasons.size(), 2u);
    EXPECT_EQ(reasons.back(), SelectionChangeReason::Programmatic);

    ASSERT_TRUE(doc.discardBlockEdit());
    EXPECT_TRUE(selection.isEmpty());
    EXPECT_FALSE(selection.contains(line));
    ASSERT_EQ(reasons.size(), 3u);
    EXPECT_EQ(reasons.back(), SelectionChangeReason::SpaceChanged);

    // 选区本为空时进出块编辑不发信号
    ASSERT_TRUE(doc.beginBlockEdit(block));
    EXPECT_EQ(reasons.size(), 3u);
    ASSERT_TRUE(doc.discardBlockEdit());
    EXPECT_EQ(reasons.size(), 3u);

    // commitBlockEdit 同样清空选区，仅发一次 SpaceChanged
    selection.add(line);
    ASSERT_EQ(reasons.size(), 4u);
    ASSERT_TRUE(doc.beginBlockEdit(block));
    EXPECT_TRUE(selection.isEmpty());
    ASSERT_EQ(reasons.size(), 5u);
    EXPECT_EQ(reasons.back(), SelectionChangeReason::SpaceChanged);
    DmLine* inner2 = addLine(GePoint3d(1.0, 1.0), GePoint3d(2.0, 2.0));
    selection.add(inner2);
    ASSERT_EQ(reasons.size(), 6u);
    ASSERT_TRUE(doc.commitBlockEdit());
    EXPECT_TRUE(selection.isEmpty());
    ASSERT_EQ(reasons.size(), 7u);
    EXPECT_EQ(reasons.back(), SelectionChangeReason::SpaceChanged);
}

TEST_F(SelectionSetFixture, 无实质变化时不重复发射changed)
{
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    int changed = 0;
    QObject::connect(&selection, &SelectionSet::changed, [&changed](SelectionChangeReason) { ++changed; });

    // 空选择集上的清空、移除、无命中框选/图层选均不发射信号
    selection.clear();
    selection.remove(line);
    selection.selectWindow(GePoint3d(50.0, 50.0), GePoint3d(60.0, 60.0));
    selection.selectLayer(QStringLiteral("missing"), true);
    selection.selectLayer(QStringLiteral("0"), false);
    EXPECT_EQ(changed, 0);

    // 重复添加、重复全选、重复按图层选中只发射一次
    selection.add(line);
    selection.add(line);
    selection.selectAll();
    selection.selectLayer(QStringLiteral("0"), true);
    selection.selectWindow(GePoint3d(-1.0, -1.0), GePoint3d(11.0, 1.0), true, false);
    EXPECT_EQ(changed, 1);

    // 锁定图层上的实体尝试 toggle/add/selectAll 不发射信号
    DmLayer* layer = doc.getLayerTable()->find(QStringLiteral("0"));
    ASSERT_NE(layer, nullptr);
    layer->lock(true);
    selection.toggle(line);
    selection.selectAll();
    EXPECT_EQ(changed, 1);
    layer->lock(false);

    // 再次移除已选实体发射一次；重复移除不发
    selection.remove(line);
    selection.remove(line);
    EXPECT_EQ(changed, 2);

    // 未选中状态调 selectWindow 反选不发
    selection.selectWindow(GePoint3d(-1.0, -1.0), GePoint3d(11.0, 1.0), false, false);
    EXPECT_EQ(changed, 2);

    // 全部可见实体都已取消时 clear 不发
    selection.clear();
    EXPECT_EQ(changed, 2);
}

TEST_F(SelectionSetFixture, ScopedSelectionReason嵌套与空指针安全且不覆盖文档同步原因)
{
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    std::vector<SelectionChangeReason> reasons;
    QObject::connect(&selection, &SelectionSet::changed,
                     [&reasons](SelectionChangeReason reason) { reasons.push_back(reason); });

    // 空指针安全
    {
        SelectionSet* nullSel = nullptr;
        SelectionSet::ScopedSelectionReason guard(nullSel, SelectionChangeReason::UserIdle);
        (void)guard;
    }

    // 嵌套覆盖与恢复
    {
        SelectionSet::ScopedSelectionReason outer(selection, SelectionChangeReason::UserIdle);
        selection.add(line);
        {
            SelectionSet::ScopedSelectionReason inner(&selection, SelectionChangeReason::SelectionPhase);
            selection.remove(line);
        }
        selection.add(line);
    }
    selection.remove(line);

    EXPECT_EQ(reasons, (std::vector<SelectionChangeReason>{
                           SelectionChangeReason::UserIdle,
                           SelectionChangeReason::SelectionPhase,
                           SelectionChangeReason::UserIdle,
                           SelectionChangeReason::Programmatic,
                       }));

    // 即使处在 ScopedSelectionReason(UserIdle) 内，文档删除仍发射 DocumentSync
    reasons.clear();
    selection.add(line);
    reasons.clear();
    {
        SelectionSet::ScopedSelectionReason idle(selection, SelectionChangeReason::UserIdle);
        Transaction t("Delete", &doc);
        t.start();
        doc.activeSpace()->remove(line);
        t.commit();
    }
    EXPECT_EQ(reasons, (std::vector<SelectionChangeReason>{SelectionChangeReason::DocumentSync}));

    // 即使处在 ScopedSelectionReason(UserIdle) 内，进出块编辑仍发射 SpaceChanged
    reasons.clear();
    doc.undo();
    selection.add(line);
    reasons.clear();
    DmBlockData data;
    data.name = QStringLiteral("ReasonBlock");
    auto* block = new DmBlock(&doc, data);
    doc.getBlockTable()->add_direct(block);
    {
        SelectionSet::ScopedSelectionReason idle(selection, SelectionChangeReason::UserIdle);
        ASSERT_TRUE(doc.beginBlockEdit(block));
    }
    EXPECT_EQ(reasons, (std::vector<SelectionChangeReason>{SelectionChangeReason::SpaceChanged}));
}

TEST_F(SelectionSetFixture, BatchGuard合并变更支持嵌套空操作静默与重入安全)
{
    DmLine* a = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    DmLine* b = addLine(GePoint3d(0.0, 5.0), GePoint3d(10.0, 5.0));
    std::vector<SelectionChangeReason> reasons;
    bool triggerReentrantAdd = false;
    QObject::connect(&selection, &SelectionSet::changed,
                     [&](SelectionChangeReason reason)
                     {
                         reasons.push_back(reason);
                         if (triggerReentrantAdd)
                         {
                             triggerReentrantAdd = false;
                             // 若 BatchGuard 在 emit 前已恢复 depth=0 与 m_currentReason，
                             // 此处重入 add(b) 必须立即以默认 Programmatic 发射
                             selection.add(b);
                         }
                     });

    // 空指针安全
    {
        SelectionSet* nullSel = nullptr;
        SelectionSet::BatchGuard g1(nullSel);
        SelectionSet::BatchGuard g2(nullSel, SelectionChangeReason::CommandAction);
        (void)g1;
        (void)g2;
    }

    // 批量内无实际变化时不发射
    {
        SelectionSet::BatchGuard batch(selection, SelectionChangeReason::CommandAction);
        selection.clear();
        selection.remove(a);
    }
    EXPECT_TRUE(reasons.empty());

    // 嵌套批量仅在最外层结束时发射一次
    {
        SelectionSet::BatchGuard outer(selection, SelectionChangeReason::UserIdle);
        selection.add(a);
        {
            SelectionSet::BatchGuard inner(&selection, SelectionChangeReason::CommandAction);
            selection.add(b);
        }
        EXPECT_TRUE(reasons.empty());
    }
    EXPECT_EQ(reasons, (std::vector<SelectionChangeReason>{SelectionChangeReason::CommandAction}));

    // 析构发射前已恢复批处理深度与原因，保证槽内重入行为正确
    selection.clear();
    reasons.clear();
    triggerReentrantAdd = true;
    {
        SelectionSet::BatchGuard batch(selection, SelectionChangeReason::CommandAction);
        selection.add(a);
    }
    EXPECT_EQ(reasons, (std::vector<SelectionChangeReason>{
                           SelectionChangeReason::CommandAction,
                           SelectionChangeReason::Programmatic,
                       }));
}

TEST_F(SelectionSetFixture, 八字节对象ID增删与撤销及GC销毁安全剔除)
{
    static_assert(sizeof(DmObjectId) == sizeof(void*));
    DmLine* a = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    DmLine* b = addLine(GePoint3d(0.0, 5.0), GePoint3d(10.0, 5.0));
    const DmObjectId idA = a->getId();
    const DmObjectId idB = b->getId();
    ASSERT_TRUE(idA.isValid());
    ASSERT_TRUE(idB.isValid());
    EXPECT_NE(idA, idB);

    selection.add(a);
    selection.add(b);
    EXPECT_EQ(selection.count(), 2);
    EXPECT_TRUE(selection.contains(a));
    EXPECT_TRUE(selection.contains(b));

    selection.remove(a);
    EXPECT_EQ(selection.count(), 1);
    EXPECT_FALSE(selection.contains(a));
    EXPECT_TRUE(selection.contains(b));

    // 删除选中实体后撤销：选择集自动剔除且撤销恢复后不会自动重选
    {
        Transaction tx("DeleteB", &doc);
        tx.start();
        doc.activeSpace()->remove(b);
        tx.commit();
    }
    EXPECT_EQ(selection.count(), 0);
    doc.undo();
    EXPECT_EQ(selection.count(), 0);
    EXPECT_FALSE(selection.contains(b));

    // 物理销毁（Undo GC 路径）后选择集安全失效，无悬空访问
    selection.add(a);
    ASSERT_TRUE(selection.contains(a));
    doc.activeSpace()->remove_direct(a);
    EXPECT_FALSE(idA.isValid());
    EXPECT_EQ(idA.resolve(), nullptr);
    EXPECT_EQ(selection.count(), 0);
    EXPECT_TRUE(selection.selectedEntities().empty());
}
