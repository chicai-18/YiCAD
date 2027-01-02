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

/// @file test_undo_manager.cpp
/// @brief Undo 重构阶段 2 专项测试：DmUndoManager、DmTransaction、DmWriteGuard 与 DmDependencyPropagator

#include <gtest/gtest.h>

#include <algorithm>
#include <cassert>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <QHash>
#include <QString>

#include "DmAttribute.h"
#include "DmAttributeDefinition.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmChangeSet.h"
#include "DmColor.h"
#include "DmDependencyPropagator.h"
#include "DmDimLinear.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmDocumentListener.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmMText.h"
#include "DmMemento.h"
#include "DmObject.h"
#include "DmPen.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DmTransaction.h"
#include "DmUndoManager.h"
#include "DmUndoOp.h"
#include "DmVariable.h"
#include "EntityTable.h"
#include "TableBase.h"

namespace
{
constexpr double kTol = 1e-9;

void expectVecNear(const GePoint3d& a, const GePoint3d& b)
{
    EXPECT_NEAR(a.x, b.x, kTol);
    EXPECT_NEAR(a.y, b.y, kTol);
}

void expectVecNear(const std::optional<GePoint3d>& a, const GePoint3d& b)
{
    ASSERT_TRUE(a.has_value());
    expectVecNear(*a, b);
}

/// @brief 轻量 Mock 对象，用于隔离测试 DmUndoManager 各种语义与 GC 规则
class MockObject final : public DmObject
{
public:
    struct Memento final : IDmMemento
    {
        int value = 0;
        QString tag;
        std::size_t extraBytes = 0;

        Memento(int v, QString t, std::size_t extra)
            : value(v)
            , tag(std::move(t))
            , extraBytes(extra)
        {
        }

        std::size_t memoryBytes() const override
        {
            return sizeof(*this) + extraBytes;
        }
    };

    explicit MockObject(int v = 0, QString t = {}, std::string label = {}, int serial = 0)
        : value(v)
        , tag(std::move(t))
        , debugName(std::move(label))
        , serialId(serial)
    {
    }

    std::unique_ptr<IDmMemento> captureMemento() const override
    {
        ++captureCount;
        return std::make_unique<Memento>(value, tag, mementoExtraBytes);
    }

    void swapMemento(IDmMemento& memento) override
    {
        auto* m = dynamic_cast<Memento*>(&memento);
        assert(m != nullptr);
        std::swap(value, m->value);
        std::swap(tag, m->tag);
        bumpRevision();
    }

    void update() override
    {
        ++updateCount;
        DmObject::update();
    }

    int value = 0;
    QString tag;
    std::string debugName;
    int serialId = 0;
    std::size_t mementoExtraBytes = 0;
    mutable int captureCount = 0;
    int updateCount = 0;
};

/// @brief 轻量 Mock 对象表，追踪存活/擦除/销毁顺序与修改回调次数
class MockTable final : public IDmObjectTable
{
public:
    explicit MockTable(DmTableKind kind = DmTableKind::Entity,
                       const DmBlock* ownerBlock = nullptr,
                       std::vector<std::string>* globalDestroyOrder = nullptr)
        : m_kind(kind)
        , m_ownerBlock(ownerBlock)
        , m_globalDestroyOrder(globalDestroyOrder)
    {
    }

    ~MockTable() override
    {
        for (MockObject* obj : m_owned)
        {
            delete obj;
        }
        m_owned.clear();
    }

    MockObject* createAndAdd(int value, QString tag = {}, std::string label = {})
    {
        auto* obj = new MockObject(value, std::move(tag), std::move(label), m_nextSerialId++);
        obj->setOwnerTable(this);
        m_owned.push_back(obj);
        m_liveSet.insert(obj);
        return obj;
    }

    void startModify(DmObject* obj) override
    {
        if (m_undo)
        {
            m_undo->recordModify(this, obj);
        }
    }

    void setObjectErased(DmObject* obj, bool erased) override
    {
        auto* mock = static_cast<MockObject*>(obj);
        if (!mock || mock->isErased() == erased)
        {
            return;
        }
        mock->setErased(erased);
        if (erased)
        {
            m_liveSet.erase(mock);
            m_erasedSet.insert(mock);
            if (m_active == mock)
            {
                m_active = nullptr;
            }
        }
        else
        {
            m_erasedSet.erase(mock);
            m_liveSet.insert(mock);
        }
    }

    void onObjectModified(DmObject* obj) override
    {
        if (!obj)
        {
            return;
        }
        obj->update();
        ++m_modifiedCalls;
    }

    void destroyObject(DmObject* obj) override
    {
        auto* mock = static_cast<MockObject*>(obj);
        if (!mock)
        {
            return;
        }
        ++m_destroyCountById[mock->serialId];
        if (!mock->debugName.empty())
        {
            m_destroyedNames.push_back(mock->debugName);
            if (m_globalDestroyOrder)
            {
                m_globalDestroyOrder->push_back(mock->debugName);
            }
        }
        m_liveSet.erase(mock);
        m_erasedSet.erase(mock);
        if (m_active == mock)
        {
            m_active = nullptr;
        }
        auto it = std::find(m_owned.begin(), m_owned.end(), mock);
        if (it != m_owned.end())
        {
            m_owned.erase(it);
            delete mock;
        }
    }

    DmObject* getActiveObject() const override { return m_active; }

    void setActiveObjectDirect(DmObject* obj) override
    {
        m_active = static_cast<MockObject*>(obj);
    }

    DmTableKind tableKind() const override { return m_kind; }
    const DmBlock* ownerBlock() const override { return m_ownerBlock; }

    void bindUndo(DmUndoManager* undo) { m_undo = undo; }

    std::size_t liveCount() const { return m_liveSet.size(); }
    std::size_t erasedCount() const { return m_erasedSet.size(); }
    std::size_t ownedCount() const { return m_owned.size(); }
    int modifiedCalls() const { return m_modifiedCalls; }
    const std::vector<std::string>& destroyedNames() const { return m_destroyedNames; }
    const std::unordered_map<int, int>& destroyCounts() const { return m_destroyCountById; }

    bool isLive(const MockObject* obj) const { return m_liveSet.count(const_cast<MockObject*>(obj)) > 0; }
    bool isErased(const MockObject* obj) const { return m_erasedSet.count(const_cast<MockObject*>(obj)) > 0; }

private:
    DmTableKind m_kind;
    const DmBlock* m_ownerBlock = nullptr;
    DmUndoManager* m_undo = nullptr;
    std::vector<MockObject*> m_owned;
    std::unordered_set<MockObject*> m_liveSet;
    std::unordered_set<MockObject*> m_erasedSet;
    MockObject* m_active = nullptr;
    int m_modifiedCalls = 0;
    std::vector<std::string> m_destroyedNames;
    std::vector<std::string>* m_globalDestroyOrder = nullptr;
    int m_nextSerialId = 1;
    std::unordered_map<int, int> m_destroyCountById;
};

/// @brief 简单自定义增量步骤（记录 undo/redo 次数与整数累加）
struct CounterStep final : IDmUndoStep
{
    int* target = nullptr;
    int delta = 0;

    CounterStep(int* t, int d)
        : target(t)
        , delta(d)
    {
    }

    void undo() override
    {
        if (target)
        {
            *target -= delta;
        }
    }

    void redo() override
    {
        if (target)
        {
            *target += delta;
        }
    }
};

/// @brief 绑定文档变量字典和画笔的辅助宿主
struct MockHostState
{
    DmPen activePen = DmPen(DmColor(255, 0, 0), DM::Width00, nullptr);
    QHash<QString, DmVariable> variables;
    int historyChangedCount = 0;
    int flushCount = 0;
    int propagateCount = 0;

    DmUndoCallbacks makeCallbacks()
    {
        DmUndoCallbacks cb;
        cb.swapActivePen = [this](DmPen& pen) { std::swap(activePen, pen); };
        cb.swapVariables = [this](std::vector<VariableSwapEntry>& entries)
        {
            for (auto& entry : entries)
            {
                auto it = variables.find(entry.key);
                std::optional<DmVariable> prev;
                if (it != variables.end())
                {
                    prev = it.value();
                }
                if (entry.swappedValue.has_value())
                {
                    variables.insert(entry.key, *entry.swappedValue);
                }
                else
                {
                    variables.remove(entry.key);
                }
                entry.swappedValue = std::move(prev);
            }
        };
        cb.propagateDependencies = [this](DmDependencyDirty) { ++propagateCount; };
        cb.flushChanges = [this]() { ++flushCount; };
        cb.historyChanged = [this]() { ++historyChangedCount; };
        return cb;
    }
};
}  // namespace

TEST(UndoManagerTest, NestedTransactionsThreeLevels)
{
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    MockTable table;
    table.bindUndo(&undo);
    MockObject* obj = table.createAndAdd(10, QStringLiteral("init"));

    // 场景 1：3 层全部提交
    {
        DmTransaction t1("L1", &undo, true);
        t1.modify(obj);
        obj->value = 20;
        {
            DmTransaction t2("L2", &undo, true);
            t2.modify(obj);
            obj->value = 30;
            {
                DmTransaction t3("L3", &undo, true);
                t3.modify(obj);
                obj->value = 40;
                t3.commit();
            }
            t2.commit();
        }
        t1.commit();
    }
    EXPECT_EQ(undo.undoCount(), 1u);
    EXPECT_EQ(obj->value, 40);
    EXPECT_TRUE(undo.undo());
    EXPECT_EQ(obj->value, 10);
    EXPECT_TRUE(undo.redo());
    EXPECT_EQ(obj->value, 40);

    // 场景 2：内层回滚、外层提交
    {
        DmTransaction t1("Outer", &undo, true);
        t1.modify(obj);
        obj->value = 50;
        {
            DmTransaction t2("InnerRollback", &undo, true);
            t2.modify(obj);
            obj->value = 999;
            MockObject* temp = table.createAndAdd(77, {}, "tempInInner");
            undo.recordAdd(&table, temp);
            t2.rollback();
            EXPECT_EQ(table.ownedCount(), 1u);
        }
        EXPECT_EQ(obj->value, 50);
        t1.commit();
    }
    EXPECT_EQ(obj->value, 50);
    EXPECT_TRUE(undo.undo());
    EXPECT_EQ(obj->value, 40);

    // 场景 3：内层提交、外层回滚
    {
        DmTransaction t1("OuterRollback", &undo, true);
        MockObject* addedInOuter = table.createAndAdd(1, {}, "addedInOuter");
        undo.recordAdd(&table, addedInOuter);
        {
            DmTransaction t2("InnerCommit", &undo, true);
            t2.modify(addedInOuter);
            addedInOuter->value = 2;
            t2.modify(obj);
            obj->value = 88;
            t2.commit();
        }
        EXPECT_EQ(obj->value, 88);
        t1.rollback();
    }
    EXPECT_EQ(obj->value, 40);
    EXPECT_EQ(table.ownedCount(), 1u);
}

TEST(UndoManagerTest, RaiiAutoRollbackAndWriteGuard)
{
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    MockTable table;
    MockObject* obj = table.createAndAdd(5);

    // 提前 return 自动回滚
    auto earlyReturn = [&]()
    {
        DmTransaction tx("EarlyReturn", &undo, true);
        tx.modify(obj);
        obj->value = 100;
        return;
    };
    earlyReturn();
    EXPECT_FALSE(undo.hasActiveTransaction());
    EXPECT_EQ(obj->value, 5);

    // 抛异常自动回滚，后续事务仍可正常工作
    auto throwPath = [&]()
    {
        DmTransaction tx("ThrowPath", &undo, true);
        tx.modify(obj);
        obj->value = 200;
        throw std::runtime_error("boom");
    };
    EXPECT_THROW(throwPath(), std::runtime_error);
    EXPECT_FALSE(undo.hasActiveTransaction());
    EXPECT_EQ(obj->value, 5);

    // DmWriteGuard：构造记录，析构同步 onObjectModified
    const int beforeModCalls = table.modifiedCalls();
    const int beforeUpdateCount = obj->updateCount;
    {
        DmTransaction tx("WriteGuard", &undo, true);
        {
            auto guard = tx.edit(obj);
            guard->value = 42;
        }
        EXPECT_GT(table.modifiedCalls(), beforeModCalls);
        EXPECT_GT(obj->updateCount, beforeUpdateCount);
        tx.commit();
    }
    EXPECT_EQ(obj->value, 42);
    EXPECT_TRUE(undo.undo());
    EXPECT_EQ(obj->value, 5);
    EXPECT_TRUE(undo.redo());
    EXPECT_EQ(obj->value, 42);
}

TEST(UndoManagerTest, SameTransactionModifyDeduplication)
{
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    MockTable table;
    MockObject* obj = table.createAndAdd(0);

    {
        DmTransaction tx("MultiModify", &undo, true);
        for (int i = 1; i <= 5; ++i)
        {
            tx.modify(obj);
            obj->value = i * 10;
        }
        tx.commit();
    }

    EXPECT_EQ(obj->captureCount, 1);
    EXPECT_EQ(obj->value, 50);
    EXPECT_TRUE(undo.undo());
    EXPECT_EQ(obj->value, 0);
    EXPECT_TRUE(undo.redo());
    EXPECT_EQ(obj->value, 50);
}

TEST(UndoManagerTest, EmptyTransactionAndAddRemoveCancellation)
{
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    MockTable table;

    // 先建立一条可重做记录
    MockObject* base = table.createAndAdd(1);
    {
        DmTransaction tx("Base", &undo, true);
        tx.modify(base);
        base->value = 2;
        tx.commit();
    }
    undo.markSaved();
    EXPECT_TRUE(undo.undo());
    EXPECT_TRUE(undo.canRedo());

    // 空事务：不入栈、不清 Redo、不推进 token
    const std::uint64_t tokenBefore = undo.currentToken();
    {
        DmTransaction emptyTx("Empty", &undo, true);
        emptyTx.commit();
    }
    EXPECT_EQ(undo.undoCount(), 0u);
    EXPECT_TRUE(undo.canRedo());
    EXPECT_EQ(undo.currentToken(), tokenBefore);

    // 同事务 Add + Remove：抵消并立即销毁临时对象，不产生净变更
    {
        DmTransaction cancelTx("AddThenRemove", &undo, true);
        MockObject* tmp = table.createAndAdd(99, {}, "tmpLine");
        undo.recordAdd(&table, tmp);
        cancelTx.modify(tmp);
        tmp->value = 123;
        undo.recordRemove(&table, tmp);
        cancelTx.commit();
    }
    EXPECT_EQ(undo.undoCount(), 0u);
    EXPECT_TRUE(undo.canRedo());
    EXPECT_EQ(undo.currentToken(), tokenBefore);
    EXPECT_EQ(table.ownedCount(), 1u);
    EXPECT_EQ(table.destroyedNames(), (std::vector<std::string>{"tmpLine"}));
}

TEST(UndoManagerTest, StateTokenBranchDirtyDetection)
{
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    MockTable table;
    MockObject* obj = table.createAndAdd(0);

    // 编辑 A -> 保存 -> 撤销 -> 编辑 B -> 仍必须为脏（修复旧 undoCount 误判 Bug）
    {
        DmTransaction tx("EditA", &undo, true);
        tx.modify(obj);
        obj->value = 1;
        tx.commit();
    }
    undo.markSaved();
    EXPECT_FALSE(undo.isModified());

    EXPECT_TRUE(undo.undo());
    EXPECT_TRUE(undo.isModified());

    {
        DmTransaction tx("EditB", &undo, true);
        tx.modify(obj);
        obj->value = 2;
        tx.commit();
    }
    EXPECT_EQ(undo.undoCount(), 1u);
    EXPECT_TRUE(undo.isModified());

    // 从保存点 Undo -> Redo 回到保存点 -> 干净
    undo.markSaved();
    EXPECT_TRUE(undo.undo());
    EXPECT_TRUE(undo.isModified());
    EXPECT_TRUE(undo.redo());
    EXPECT_FALSE(undo.isModified());
}

TEST(UndoManagerTest, CrossScopeSavepointTransferD2AllScenarios)
{
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    MockTable table;
    MockObject* obj = table.createAndAdd(0);

    // 场景 1：模型空间保存 -> 进块编辑 -> 改图 -> Discard -> 干净
    undo.markSaved();
    EXPECT_TRUE(undo.beginScope("Block1"));
    {
        DmTransaction tx("E1", &undo, true);
        tx.modify(obj);
        obj->value = 1;
        tx.commit();
    }
    EXPECT_TRUE(undo.hasActiveScopeChanges());
    EXPECT_TRUE(undo.discardScope());
    EXPECT_EQ(obj->value, 0);
    EXPECT_FALSE(undo.isModified());

    // 场景 2：块编辑改 E1 -> 保存 -> Discard -> 脏（磁盘已有 E1，内存已丢弃）
    EXPECT_TRUE(undo.beginScope("Block2"));
    {
        DmTransaction tx("E1", &undo, true);
        tx.modify(obj);
        obj->value = 10;
        tx.commit();
    }
    undo.markSaved();
    EXPECT_FALSE(undo.isModified());
    EXPECT_TRUE(undo.discardScope());
    EXPECT_EQ(obj->value, 0);
    EXPECT_TRUE(undo.isModified());

    // 场景 3：块编辑改 E1 -> 保存 -> 无新改直接 Commit -> 干净（保存点同步转移）
    EXPECT_TRUE(undo.beginScope("Block3"));
    {
        DmTransaction tx("E1", &undo, true);
        tx.modify(obj);
        obj->value = 20;
        tx.commit();
    }
    undo.markSaved();
    EXPECT_TRUE(undo.commitScope("Edit Block: Block3"));
    EXPECT_EQ(obj->value, 20);
    EXPECT_FALSE(undo.isModified());

    // 场景 4：块编辑改 E1 -> 保存 -> 再改 E2 -> Commit -> 脏
    EXPECT_TRUE(undo.beginScope("Block4"));
    {
        DmTransaction tx("E1", &undo, true);
        tx.modify(obj);
        obj->value = 30;
        tx.commit();
    }
    undo.markSaved();
    {
        DmTransaction tx("E2", &undo, true);
        tx.modify(obj);
        obj->value = 40;
        tx.commit();
    }
    EXPECT_TRUE(undo.commitScope("Edit Block: Block4"));
    EXPECT_EQ(obj->value, 40);
    EXPECT_TRUE(undo.isModified());

    // 3 层嵌套作用域保存点传递：在深度 3 保存后无新改逐层 Commit，回到根仍干净
    EXPECT_TRUE(undo.beginScope("Assembly"));
    EXPECT_TRUE(undo.beginScope("Door"));
    EXPECT_TRUE(undo.beginScope("Handle"));
    {
        DmTransaction tx("NestedEdit", &undo, true);
        tx.modify(obj);
        obj->value = 55;
        tx.commit();
    }
    undo.markSaved();
    EXPECT_TRUE(undo.commitScope("Edit Block: Handle"));
    EXPECT_FALSE(undo.isModified());
    EXPECT_TRUE(undo.commitScope("Edit Block: Door"));
    EXPECT_FALSE(undo.isModified());
    EXPECT_TRUE(undo.commitScope("Edit Block: Assembly"));
    EXPECT_FALSE(undo.isModified());
    EXPECT_EQ(obj->value, 55);
}

TEST(UndoManagerTest, ScopeIsolationDiscardAndCompactionSquash)
{
    std::vector<std::string> destroyOrder;
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    MockTable layerTable(DmTableKind::Layer, nullptr, &destroyOrder);
    MockTable entTable(DmTableKind::Entity, nullptr, &destroyOrder);

    MockObject* layer0 = layerTable.createAndAdd(0, QStringLiteral("0"), "layer0");
    layerTable.setActiveObjectDirect(layer0);
    MockObject* existing = entTable.createAndAdd(100, {}, "existing");

    // 根作用域留一条 Redo，确保子作用域进出/Discard 不清根 Redo
    {
        DmTransaction tx("RootEdit", &undo, true);
        tx.modify(existing);
        existing->value = 101;
        tx.commit();
    }
    EXPECT_TRUE(undo.undo());
    EXPECT_TRUE(undo.canRedo());
    undo.markSaved();

    // Discard：验证子作用域边界保护与依赖逆序销毁（实体先于图层）
    EXPECT_TRUE(undo.beginScope("BlockDiscard"));
    EXPECT_FALSE(undo.canUndo());
    EXPECT_FALSE(undo.undo());
    {
        DmTransaction tx("AddLayer", &undo, true);
        MockObject* newLayer = layerTable.createAndAdd(1, QStringLiteral("Temp"), "newLayer");
        undo.recordAdd(&layerTable, newLayer);
        undo.recordActivate(&layerTable, newLayer);
        tx.commit();
    }
    {
        DmTransaction tx("AddEntity", &undo, true);
        MockObject* newEnt = entTable.createAndAdd(2, {}, "newEntity");
        undo.recordAdd(&entTable, newEnt);
        tx.commit();
    }
    EXPECT_TRUE(undo.undo());  // 撤销 AddEntity
    EXPECT_TRUE(undo.undo());  // 撤销 AddLayer
    EXPECT_FALSE(undo.canUndo()); // 不可撤出到根作用域
    EXPECT_TRUE(undo.redo());  // 重做 AddLayer
    EXPECT_TRUE(undo.redo());  // 重做 AddEntity
    EXPECT_TRUE(undo.discardScope());
    EXPECT_EQ(layerTable.getActiveObject(), layer0);
    EXPECT_EQ(layerTable.ownedCount(), 1u);
    EXPECT_EQ(entTable.ownedCount(), 1u);
    ASSERT_EQ(destroyOrder.size(), 2u);
    EXPECT_EQ(destroyOrder[0], "newEntity");
    EXPECT_EQ(destroyOrder[1], "newLayer");
    EXPECT_TRUE(undo.canRedo());
    EXPECT_FALSE(undo.isModified());

    // 无变更 Save（画线后撤回再 Save）零污染父栈
    EXPECT_TRUE(undo.beginScope("NoNetChange"));
    {
        DmTransaction tx("DrawTemp", &undo, true);
        MockObject* tmp = entTable.createAndAdd(9, {}, "revertedEnt");
        undo.recordAdd(&entTable, tmp);
        tx.commit();
    }
    EXPECT_TRUE(undo.undo());
    EXPECT_FALSE(undo.hasActiveScopeChanges());
    EXPECT_TRUE(undo.commitScope("Edit Block: NoNetChange"));
    EXPECT_EQ(undo.undoCount(), 0u);
    EXPECT_TRUE(undo.canRedo());
    EXPECT_FALSE(undo.isModified());
    EXPECT_EQ(destroyOrder.back(), "revertedEnt");

    // 10 步增删改（含临时对象 Add+Remove）压缩为父栈 1 条原子事务
    EXPECT_TRUE(undo.beginScope("SquashBlock"));
    MockObject* keptEnt = nullptr;
    MockObject* tempEnt = nullptr;
    for (int step = 1; step <= 10; ++step)
    {
        DmTransaction tx("Step" + std::to_string(step), &undo, true);
        if (step == 1)
        {
            keptEnt = entTable.createAndAdd(10, {}, "keptEnt");
            undo.recordAdd(&entTable, keptEnt);
        }
        else if (step == 2)
        {
            tempEnt = entTable.createAndAdd(20, {}, "squashedTempEnt");
            undo.recordAdd(&entTable, tempEnt);
        }
        else if (step == 7)
        {
            undo.recordRemove(&entTable, tempEnt);
        }
        else
        {
            tx.modify(existing);
            existing->value = 100 + step;
            tx.modify(keptEnt);
            keptEnt->value = 10 + step;
        }
        tx.commit();
    }
    EXPECT_EQ(undo.undoCount(), 10u);
    EXPECT_TRUE(undo.commitScope("Edit Block: SquashBlock"));
    EXPECT_EQ(undo.scopeDepth(), 1u);
    EXPECT_EQ(undo.undoCount(), 1u);
    EXPECT_EQ(undo.undoName(), "Edit Block: SquashBlock");
    EXPECT_EQ(destroyOrder.back(), "squashedTempEnt");
    EXPECT_EQ(existing->value, 110);
    EXPECT_EQ(keptEnt->value, 20);
    EXPECT_TRUE(undo.isModified());

    // 父栈一步撤销 & 一步重做
    EXPECT_TRUE(undo.undo());
    EXPECT_EQ(existing->value, 100);
    EXPECT_TRUE(entTable.isErased(keptEnt));
    EXPECT_FALSE(undo.isModified());
    EXPECT_TRUE(undo.redo());
    EXPECT_EQ(existing->value, 110);
    EXPECT_TRUE(entTable.isLive(keptEnt));
    EXPECT_EQ(keptEnt->value, 20);
}

TEST(UndoManagerTest, CheckpointScopeKeepsSessionOpen)
{
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    MockTable table;
    MockObject* obj = table.createAndAdd(0);

    EXPECT_TRUE(undo.beginScope("BEdit"));
    {
        DmTransaction tx("BeforeCheckpoint", &undo, true);
        tx.modify(obj);
        obj->value = 10;
        tx.commit();
    }
    EXPECT_TRUE(undo.checkpointScope("BSave"));
    EXPECT_TRUE(undo.inChildScope());
    EXPECT_EQ(undo.undoCount(), 0u);
    EXPECT_FALSE(undo.hasActiveScopeChanges());

    {
        DmTransaction tx("AfterCheckpoint", &undo, true);
        tx.modify(obj);
        obj->value = 99;
        tx.commit();
    }
    EXPECT_TRUE(undo.discardScope());
    EXPECT_FALSE(undo.inChildScope());
    // 仅丢弃检查点之后的改动，检查点已压缩到父栈
    EXPECT_EQ(obj->value, 10);
    EXPECT_EQ(undo.undoCount(), 1u);
    EXPECT_EQ(undo.undoName(), "BSave");
    EXPECT_TRUE(undo.undo());
    EXPECT_EQ(obj->value, 0);
}

TEST(UndoManagerTest, BidirectionalGcStressWithSmallLimit)
{
    std::vector<std::string> destroyOrder;
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    undo.setMaxUndoCount(5);

    MockTable layerTable(DmTableKind::Layer, nullptr, &destroyOrder);
    MockTable entTable(DmTableKind::Entity, nullptr, &destroyOrder);

    std::vector<MockObject*> created;
    int serial = 0;

    // 100 轮交替创建/修改/删除/撤销/新编辑压测
    for (int round = 0; round < 100; ++round)
    {
        {
            DmTransaction tx("Create_" + std::to_string(round), &undo, true);
            MockObject* obj = entTable.createAndAdd(round, {}, "obj_" + std::to_string(serial++));
            undo.recordAdd(&entTable, obj);
            created.push_back(obj);
            tx.commit();
        }
        {
            DmTransaction tx("Modify_" + std::to_string(round), &undo, true);
            tx.modify(created.back());
            created.back()->value += 1000;
            tx.commit();
        }
        if (round % 3 == 0 && created.size() >= 2)
        {
            MockObject* victim = created.front();
            created.erase(created.begin());
            DmTransaction tx("Remove_" + std::to_string(round), &undo, true);
            undo.recordRemove(&entTable, victim);
            tx.commit();
        }
        if (round % 5 == 0)
        {
            ASSERT_TRUE(undo.undo());
            // 分支提交触发规则 A 清理 Redo
            DmTransaction tx("Branch_" + std::to_string(round), &undo, true);
            MockObject* branchObj = entTable.createAndAdd(round, {}, "branch_" + std::to_string(serial++));
            undo.recordAdd(&entTable, branchObj);
            tx.commit();
        }
        EXPECT_LE(undo.undoCount(), 5u);
    }

    // 所有被销毁对象都只应被销毁恰好一次（按唯一实例序号统计，避免堆地址复用误判）
    for (const auto& [serial, count] : entTable.destroyCounts())
    {
        EXPECT_EQ(count, 1) << "serialId=" << serial;
    }
    EXPECT_EQ(entTable.liveCount() + entTable.erasedCount(), entTable.ownedCount());
    EXPECT_GT(entTable.destroyCounts().size(), 0u);
    EXPECT_LE(entTable.erasedCount(), 5u);

    // 验证规则 A 清理 Redo 时按依赖逆序销毁（实体先于图层）
    destroyOrder.clear();
    {
        DmTransaction tx("AddLayer", &undo, true);
        MockObject* layer = layerTable.createAndAdd(1, QStringLiteral("L1"), "gcLayer");
        undo.recordAdd(&layerTable, layer);
        tx.commit();
    }
    {
        DmTransaction tx("AddEnt", &undo, true);
        MockObject* ent = entTable.createAndAdd(2, QStringLiteral("E1"), "gcEntity");
        undo.recordAdd(&entTable, ent);
        tx.commit();
    }
    ASSERT_TRUE(undo.undo());
    ASSERT_TRUE(undo.undo());
    {
        DmTransaction tx("ClearRedo", &undo, true);
        MockObject* keep = entTable.createAndAdd(3, QStringLiteral("K1"), "gcKeep");
        undo.recordAdd(&entTable, keep);
        tx.commit();
    }
    ASSERT_GE(destroyOrder.size(), 2u);
    EXPECT_EQ(destroyOrder[0], "gcEntity");
    EXPECT_EQ(destroyOrder[1], "gcLayer");

    // 按内存上限触发 FIFO 淘汰
    {
        DmUndoManager memUndo(host.makeCallbacks());
        MockTable memTable;
        MockObject* bigObj = memTable.createAndAdd(0);
        bigObj->mementoExtraBytes = 1024;
        for (int i = 0; i < 6; ++i)
        {
            DmTransaction tx("Big_" + std::to_string(i), &memUndo, true);
            tx.modify(bigObj);
            bigObj->value = i + 1;
            tx.commit();
        }
        EXPECT_GT(memUndo.approxMemoryBytes(), 4096u);
        memUndo.setMaxMemoryBytes(2500);
        EXPECT_LT(memUndo.undoCount(), 6u);
        EXPECT_GE(memUndo.undoCount(), 1u);
    }

    // 析构 DmUndoManager 绝不调用 destroyObject()
    {
        MockTable dtorTable;
        MockObject* erasedPending = dtorTable.createAndAdd(1, {}, "erasedPending");
        {
            DmUndoManager tempUndo(host.makeCallbacks());
            DmTransaction tx("Del", &tempUndo, true);
            tempUndo.recordRemove(&dtorTable, erasedPending);
            tx.commit();
        }
        EXPECT_EQ(dtorTable.destroyedNames().size(), 0u);
        EXPECT_EQ(dtorTable.ownedCount(), 1u);
    }
}

TEST(UndoManagerTest, AllSevenPrimitivesAndSavepointRollback)
{
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    MockTable table(DmTableKind::Layer);
    MockObject* a = table.createAndAdd(1, QStringLiteral("A"));
    MockObject* b = table.createAndAdd(2, QStringLiteral("B"));
    table.setActiveObjectDirect(a);

    int customValue = 10;
    const DmPen origPen(DmColor(255, 0, 0), DM::Width00, nullptr);
    const DmPen newPen(DmColor(0, 255, 0), DM::Width05, nullptr);
    host.activePen = origPen;
    host.variables.insert(QStringLiteral("K1"), DmVariable(1, 70));

    // 无活动事务时创建保存点
    const DmUndoSavepoint sp0 = undo.createSavepoint();
    ASSERT_TRUE(sp0.valid());

    {
        DmTransaction tx("AllPrimitives", &undo, true);
        // 1. Add
        MockObject* c = table.createAndAdd(3, QStringLiteral("C"), "addedC");
        undo.recordAdd(&table, c);
        // 2. Remove
        undo.recordRemove(&table, b);
        // 3. Modify
        tx.modify(a);
        a->value = 99;
        // 4. Activate
        undo.recordActivate(&table, c);
        // 5. ActivePen
        undo.recordActivePen(newPen);
        // 6. DocVariables（含覆盖、新增、删除、重复键）
        std::vector<VariableSwapEntry> vars;
        vars.push_back({QStringLiteral("K1"), DmVariable(2, 70)});
        vars.push_back({QStringLiteral("K1"), DmVariable(3, 70)});
        vars.push_back({QStringLiteral("K2"), DmVariable(QStringLiteral("hello"), 1)});
        undo.recordVariables(std::move(vars));
        // 7. CustomStep
        undo.recordCustomStep(std::make_unique<CounterStep>(&customValue, 5), true);
        tx.commit();
    }

    EXPECT_EQ(a->value, 99);
    EXPECT_TRUE(table.isErased(b));
    EXPECT_EQ(static_cast<MockObject*>(table.getActiveObject())->tag, QStringLiteral("C"));
    EXPECT_EQ(host.activePen, newPen);
    EXPECT_EQ(host.variables.value(QStringLiteral("K1")).getInt(), 3);
    EXPECT_EQ(host.variables.value(QStringLiteral("K2")).getString(), QStringLiteral("hello"));
    EXPECT_EQ(customValue, 15);

    // Undo 验证全部 7 种原语对称恢复
    ASSERT_TRUE(undo.undo());
    EXPECT_EQ(a->value, 1);
    EXPECT_TRUE(table.isLive(b));
    EXPECT_EQ(table.getActiveObject(), a);
    EXPECT_EQ(host.activePen, origPen);
    EXPECT_EQ(host.variables.value(QStringLiteral("K1")).getInt(), 1);
    EXPECT_FALSE(host.variables.contains(QStringLiteral("K2")));
    EXPECT_EQ(customValue, 10);

    // Redo 验证再次恢复
    ASSERT_TRUE(undo.redo());
    EXPECT_EQ(a->value, 99);
    EXPECT_TRUE(table.isErased(b));
    EXPECT_EQ(host.activePen, newPen);
    EXPECT_EQ(host.variables.value(QStringLiteral("K1")).getInt(), 3);
    EXPECT_EQ(host.variables.value(QStringLiteral("K2")).getString(), QStringLiteral("hello"));
    EXPECT_EQ(customValue, 15);

    // rollbackTo 回滚到保存点并销毁 addedC
    ASSERT_TRUE(undo.rollbackTo(sp0));
    EXPECT_EQ(a->value, 1);
    EXPECT_TRUE(table.isLive(b));
    EXPECT_EQ(table.getActiveObject(), a);
    EXPECT_EQ(host.activePen, origPen);
    EXPECT_EQ(host.variables.value(QStringLiteral("K1")).getInt(), 1);
    EXPECT_FALSE(host.variables.contains(QStringLiteral("K2")));
    EXPECT_EQ(customValue, 10);
    EXPECT_EQ(table.destroyedNames(), (std::vector<std::string>{"addedC"}));

    // 无效保存点被拒绝
    EXPECT_FALSE(undo.rollbackTo(DmUndoSavepoint{}));
    DmUndoSavepoint wrongDepth = sp0;
    wrongDepth.scopeDepth = 99;
    EXPECT_FALSE(undo.rollbackTo(wrongDepth));
}

TEST(UndoManagerTest, FallbackWithoutTransactionBulkAndWriteBarrier)
{
    MockHostState host;
    DmUndoManager undo(host.makeCallbacks());
    undo.setStrictOverride(false);
    undo.setVerifyOverride(true);

    MockTable table;
    MockObject* obj = table.createAndAdd(1);

    // 无事务容错执行不崩溃
    undo.recordModify(obj);
    undo.recordRemove(&table, obj);
    EXPECT_TRUE(table.isErased(obj));
    table.setObjectErased(obj, false);
    EXPECT_EQ(undo.undoCount(), 0u);

    // Bulk 模式免录，DmTransaction 进入 Suppressed 状态且 commit/析构安全无副作用
    undo.beginBulk();
    EXPECT_FALSE(undo.beginTransaction("IgnoredInBulk"));
    {
        DmTransaction bulkTx("BulkSuppressed", &undo, true);
        EXPECT_FALSE(bulkTx.isActive());
        bulkTx.modify(obj);
        bulkTx.commit();
    }
    EXPECT_TRUE(undo.verifyObjectRecorded(obj));
    undo.recordModify(obj);
    undo.endBulk();
    EXPECT_EQ(undo.undoCount(), 0u);

    // 写屏障检查与活动事务期间 canUndo/canRedo 对齐
    {
        DmTransaction seedTx("Seed", &undo, true);
        seedTx.modify(obj);
        obj->value = 2;
        seedTx.commit();
    }
    EXPECT_TRUE(undo.canUndo());

    DmTransaction tx("Barrier", &undo, true);
    EXPECT_FALSE(undo.canUndo());
    EXPECT_FALSE(undo.canRedo());
    EXPECT_FALSE(undo.verifyObjectRecorded(obj));
    tx.modify(obj);
    EXPECT_TRUE(undo.verifyObjectRecorded(obj));
    // 重复 recordRemove 幂等忽略，不产生双记录
    undo.recordRemove(&table, obj);
    undo.recordRemove(&table, obj);
    tx.commit();
    EXPECT_TRUE(table.isErased(obj));
    EXPECT_TRUE(undo.undo());
    EXPECT_TRUE(table.isLive(obj));
}

TEST(DependencyPropagatorTest, TextStyleDimStyleAndNestedBlocks)
{
    DmDocument doc;

    auto* textStyle = doc.getTextStyleTable()->getActive();
    ASSERT_NE(textStyle, nullptr);
    auto* dimStyle = doc.getDimStyleTable()->getActive();
    ASSERT_NE(dimStyle, nullptr);

    // 3 层嵌套块：Assembly -> Door -> Handle
    auto* handleBlock = new DmBlock(&doc, DmBlockData(QStringLiteral("Handle"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* handleLine = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    handleLine->setDocument(&doc);
    handleBlock->getEntityTable().add_direct(handleLine);
    doc.getBlockTable()->add_direct(handleBlock);

    auto* doorBlock = new DmBlock(&doc, DmBlockData(QStringLiteral("Door"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* handleRefInDoor = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Handle"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable()));
    handleRefInDoor->setDocument(&doc);
    doorBlock->getEntityTable().add_direct(handleRefInDoor);
    doc.getBlockTable()->add_direct(doorBlock);

    auto* assemblyBlock = new DmBlock(&doc, DmBlockData(QStringLiteral("Assembly"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* doorRefInAssembly = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Door"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable()));
    doorRefInAssembly->setDocument(&doc);
    assemblyBlock->getEntityTable().add_direct(doorRefInAssembly);
    doc.getBlockTable()->add_direct(assemblyBlock);

    auto* assemblyRefInModel = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Assembly"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable()));
    assemblyRefInModel->setDocument(&doc);
    doc.modelSpace()->add_direct(assemblyRefInModel);

    // 模型空间文字、多行文字、标注、引线 + 块内属性定义
    TextData td(GePoint3d(0.0, 0.0, 0.0), 2.5, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                QStringLiteral("TXT"), textStyle, 0.0);
    auto* text = new DmText(nullptr, td);
    text->setDocument(&doc);
    text->update();
    doc.modelSpace()->add_direct(text);

    auto* attrDef = new DmAttributeDefinition(nullptr, td, AttributeDefinitionData(QStringLiteral("TAG"), QStringLiteral("P")));
    attrDef->setDocument(&doc);
    attrDef->update();
    handleBlock->getEntityTable().add_direct(attrDef);

    MTextData md(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                 1.0, 20.0, QStringLiteral("MTXT"), textStyle, 0.0);
    auto* mtext = new DmMText(nullptr, md);
    mtext->setDocument(&doc);
    mtext->update();
    doc.modelSpace()->add_direct(mtext);

    DmDimensionData dd(GePoint3d(0.0, 5.0, 0.0), GePoint3d(5.0, 5.0, 0.0),
                       EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter,
                       1.0, QStringLiteral("<>"), 0.0, dimStyle);
    auto* dim = new DmDimLinear(nullptr, dd, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    dim->setDocument(&doc);
    dim->update();
    doc.modelSpace()->add_direct(dim);

    auto* leader = new DmLeader(nullptr, DmLeaderData(dimStyle, {GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0)}));
    leader->setDocument(&doc);
    leader->update();
    doc.modelSpace()->add_direct(leader);

    // 1. TextStyle 传播
    const auto revTextBefore = text->revision();
    const auto revAttrDefBefore = attrDef->revision();
    const auto revMTextBefore = mtext->revision();
    const auto revDimBefore = dim->revision();
    const auto revLeaderBefore = leader->revision();
    {
        DmDependencyDirty dirty;
        dirty.textStyles.insert(textStyle);
        DmDependencyPropagator::propagate(doc, std::move(dirty));
    }
    EXPECT_GT(text->revision(), revTextBefore);
    EXPECT_GT(attrDef->revision(), revAttrDefBefore);
    EXPECT_GT(mtext->revision(), revMTextBefore);
    EXPECT_GT(dim->revision(), revDimBefore);
    EXPECT_GT(leader->revision(), revLeaderBefore);

    // 2. DimStyle 传播
    const auto revDimBefore2 = dim->revision();
    const auto revLeaderBefore2 = leader->revision();
    {
        DmDependencyDirty dirty;
        dirty.dimStyles.insert(dimStyle);
        DmDependencyPropagator::propagate(doc, std::move(dirty));
    }
    EXPECT_GT(dim->revision(), revDimBefore2);
    EXPECT_GT(leader->revision(), revLeaderBefore2);

    // 3. 3 层嵌套块自底向上传播：改 Handle 内线段端点 -> Assembly 展开子实体精确更新
    handleLine->setEndpoint(GePoint3d(42.0, 17.0, 0.0));
    {
        DmDependencyDirty dirty;
        dirty.blocks.insert(handleBlock);
        DmDependencyPropagator::propagate(doc, std::move(dirty));
    }
    bool foundUpdatedLine = false;
    auto scanBlockRef = [&](const DmBlockReference& ref, auto&& self) -> void {
        for (DmEntity* sub : ref.getEntityList())
        {
            if (!sub)
            {
                continue;
            }
            if (sub->getTypeId() == DmLine::getClassTypeId())
            {
                auto* line = static_cast<DmLine*>(sub);
                expectVecNear(line->getEndpoint(), GePoint3d(42.0, 17.0, 0.0));
                foundUpdatedLine = true;
            }
            else if (sub->getTypeId() == DmBlockReference::getClassTypeId())
            {
                self(*static_cast<const DmBlockReference*>(sub), self);
            }
        }
    };
    scanBlockRef(*assemblyRefInModel, scanBlockRef);
    EXPECT_TRUE(foundUpdatedLine);

    // 4. 循环嵌套块 CycleA <-> CycleB：不死循环、不栈溢出
    auto* cycleA = new DmBlock(&doc, DmBlockData(QStringLiteral("CycleA"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* cycleB = new DmBlock(&doc, DmBlockData(QStringLiteral("CycleB"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(cycleA);
    doc.getBlockTable()->add_direct(cycleB);

    auto* refToB = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("CycleB"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable(), DM::NoUpdate));
    refToB->setDocument(&doc);
    cycleA->getEntityTable().add_direct(refToB);

    auto* refToA = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("CycleA"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable(), DM::NoUpdate));
    refToA->setDocument(&doc);
    cycleB->getEntityTable().add_direct(refToA);

    DmDependencyDirty cycleDirty;
    cycleDirty.blocks.insert(cycleA);
    EXPECT_NO_THROW(DmDependencyPropagator::propagate(doc, std::move(cycleDirty)));
}

TEST(UndoManagerTest, RealDocumentBidirectionalGcStress)
{
    struct GcChangeListener final : DmDocumentListener
    {
        std::vector<const void*> destroyedEntities;
        std::vector<const void*> destroyedBlocks;

        void documentModified() override {}
        void redrawRequested() override {}
        void entitiesChanged(const DmChangeSet& changes) override
        {
            for (const void* p : changes.destroyedEntities)
            {
                destroyedEntities.push_back(p);
            }
            for (const void* p : changes.destroyedBlocks)
            {
                destroyedBlocks.push_back(p);
            }
        }

        void clear()
        {
            destroyedEntities.clear();
            destroyedBlocks.clear();
        }
    };

    DmDocument doc;
    doc.undoManager().setVerifyOverride(true);
    doc.undoManager().setMaxUndoCount(5);
    const std::size_t initialBlockCount = doc.getBlockTable()->count();

    GcChangeListener listener;
    doc.addListener(&listener);

    std::unordered_map<const void*, DmObjectId> liveEntities;
    std::vector<DmEntity*> liveEntityOrder;
    std::unordered_map<const void*, DmObjectId> erasedEntities;

    std::unordered_map<const void*, DmObjectId> liveBlocks;
    std::vector<DmBlock*> liveBlockOrder;
    std::unordered_map<const void*, DmObjectId> erasedBlocks;
    std::unordered_map<const void*, DmObjectId> erasedBlockChildren;

    std::unordered_map<DmBlock*, std::pair<DmEntity*, DmObjectId>> blockChildMap;

    std::size_t destroyedEntityCount = 0;
    std::size_t destroyedBlockCount = 0;

    auto drainDestroyed = [&]()
    {
        for (const void* ptr : listener.destroyedEntities)
        {
            EXPECT_EQ(liveEntities.count(ptr), 0u) << "活实体被误删！";
            auto itEnt = erasedEntities.find(ptr);
            if (itEnt != erasedEntities.end())
            {
                EXPECT_EQ(doc.findObject(itEnt->second), nullptr) << "已销毁实体仍可经 DmObjectId 解析";
                erasedEntities.erase(itEnt);
                ++destroyedEntityCount;
                continue;
            }
            auto itChild = erasedBlockChildren.find(ptr);
            if (itChild != erasedBlockChildren.end())
            {
                EXPECT_EQ(doc.findObject(itChild->second), nullptr) << "已销毁块内实体仍可经 DmObjectId 解析";
                erasedBlockChildren.erase(itChild);
                ++destroyedEntityCount;
            }
        }
        for (const void* ptr : listener.destroyedBlocks)
        {
            EXPECT_EQ(liveBlocks.count(ptr), 0u) << "活块被误删！";
            auto itBlk = erasedBlocks.find(ptr);
            if (itBlk != erasedBlocks.end())
            {
                EXPECT_EQ(doc.findObject(itBlk->second), nullptr) << "已销毁块仍可经 DmObjectId 解析";
                erasedBlocks.erase(itBlk);
                ++destroyedBlockCount;
            }
        }
        listener.clear();
    };

    auto makeModelLine = [&](double y) -> DmLine*
    {
        auto* line = new DmLine(nullptr, GePoint3d(0.0, y, 0.0), GePoint3d(10.0, y, 0.0));
        line->setDocument(&doc);
        line->setLayer(QStringLiteral("0"));
        line->update();
        return line;
    };

    auto makeBlockWithLine = [&](const QString& name) -> std::pair<DmBlock*, DmLine*>
    {
        auto* blk = new DmBlock(&doc, DmBlockData(name, GePoint3d(0.0, 0.0, 0.0), false));
        auto* child = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(2.0, 2.0, 0.0));
        child->setDocument(&doc);
        child->setLayer(QStringLiteral("0"));
        child->update();
        blk->getEntityTable().add_direct(child);
        return { blk, child };
    };

    // 1. 专项验证规则 A：清 Redo 立即销毁新建实体与新建块（含块内子图元）并注销句柄
    {
        DmLine* ruleALine = makeModelLine(-10.0);
        auto [ruleABlk, ruleAChild] = makeBlockWithLine(QStringLiteral("RuleABlock"));
        DmObjectId ruleALineId;
        DmObjectId ruleABlkId;
        DmObjectId ruleAChildId;
        {
            DmTransaction tx("RuleA_Add", &doc, true);
            doc.modelSpace()->add(ruleALine);
            doc.getBlockTable()->add(ruleABlk);
            ruleALineId = ruleALine->getId();
            ruleABlkId = ruleABlk->getId();
            ruleAChildId = ruleAChild->getId();
            tx.commit();
        }
        ASSERT_TRUE(ruleALineId.isValid());
        ASSERT_TRUE(ruleABlkId.isValid());
        ASSERT_TRUE(ruleAChildId.isValid());
        drainDestroyed();

        // Undo 后变为墓碑
        doc.undo();
        ASSERT_TRUE(ruleALine->isErased());
        ASSERT_TRUE(ruleABlk->isErased());
        erasedEntities.emplace(ruleALine, ruleALineId);
        erasedBlocks.emplace(ruleABlk, ruleABlkId);
        erasedBlockChildren.emplace(ruleAChild, ruleAChildId);
        drainDestroyed();

        // 提交分支新增事务触发规则 A 清理 Redo
        DmLine* keepLine = makeModelLine(0.0);
        {
            DmTransaction tx("RuleA_Branch", &doc, true);
            doc.modelSpace()->add(keepLine);
            tx.commit();
        }
        liveEntities.emplace(keepLine, keepLine->getId());
        liveEntityOrder.push_back(keepLine);
        drainDestroyed();

        EXPECT_TRUE(erasedEntities.empty()) << "规则 A 未销毁被清 Redo 的新建实体";
        EXPECT_TRUE(erasedBlocks.empty()) << "规则 A 未销毁被清 Redo 的新建块";
        EXPECT_TRUE(erasedBlockChildren.empty()) << "规则 A 未销毁被清 Redo 的块内子实体";
        EXPECT_EQ(doc.findObject(ruleALineId), nullptr);
        EXPECT_EQ(doc.findObject(ruleABlkId), nullptr);
        EXPECT_EQ(doc.findObject(ruleAChildId), nullptr);
    }

    // 2. 100 轮压测：创建 / 修改 / 删除 + 块创建删除 + 交替 Undo 分支清 Redo
    for (int round = 0; round < 100; ++round)
    {
        // 创建实体
        {
            DmLine* ent = makeModelLine(static_cast<double>(round + 1));
            DmTransaction tx("Create_" + std::to_string(round), &doc, true);
            doc.modelSpace()->add(ent);
            tx.commit();
            liveEntities.emplace(ent, ent->getId());
            liveEntityOrder.push_back(ent);
            drainDestroyed();
        }

        // 修改最近活实体
        {
            DmEntity* target = liveEntityOrder.back();
            DmTransaction tx("Modify_" + std::to_string(round), &doc, true);
            tx.modify(target);
            target->move(GeVector3d(1.0, 0.5, 0.0));
            target->update();
            tx.commit();
            drainDestroyed();
        }

        // 每 3 轮删除最早活实体
        if (round % 3 == 0 && liveEntityOrder.size() >= 2)
        {
            DmEntity* victim = liveEntityOrder.front();
            liveEntityOrder.erase(liveEntityOrder.begin());
            const DmObjectId victimId = victim->getId();
            {
                DmTransaction tx("Remove_" + std::to_string(round), &doc, true);
                doc.modelSpace()->remove(victim);
                tx.commit();
            }
            liveEntities.erase(victim);
            erasedEntities.emplace(victim, victimId);
            drainDestroyed();
        }

        // 每 4 轮创建含 1 条直线的块，超过 2 个活块时删除最早活块
        if (round % 4 == 0)
        {
            auto [blk, child] = makeBlockWithLine(QStringLiteral("GcBlk_%1").arg(round));
            {
                DmTransaction tx("AddBlock_" + std::to_string(round), &doc, true);
                doc.getBlockTable()->add(blk);
                tx.commit();
            }
            liveBlocks.emplace(blk, blk->getId());
            liveBlockOrder.push_back(blk);
            blockChildMap.emplace(blk, std::make_pair(child, child->getId()));
            drainDestroyed();

            if (liveBlockOrder.size() > 2)
            {
                DmBlock* victimBlk = liveBlockOrder.front();
                liveBlockOrder.erase(liveBlockOrder.begin());
                const DmObjectId victimBlkId = victimBlk->getId();
                const auto childEntry = blockChildMap.at(victimBlk);
                blockChildMap.erase(victimBlk);
                {
                    DmTransaction tx("RemoveBlock_" + std::to_string(round), &doc, true);
                    doc.getBlockTable()->remove(victimBlk);
                    tx.commit();
                }
                liveBlocks.erase(victimBlk);
                erasedBlocks.emplace(victimBlk, victimBlkId);
                erasedBlockChildren.emplace(childEntry.first, childEntry.second);
                drainDestroyed();
            }
        }

        // 每 5 轮：新建临时实体 -> Undo -> 新分支修改覆盖 Redo（触发规则 A）
        if (round % 5 == 0)
        {
            DmLine* branchEnt = makeModelLine(-static_cast<double>(round + 100));
            DmObjectId branchId;
            {
                DmTransaction tx("BranchTmp_" + std::to_string(round), &doc, true);
                doc.modelSpace()->add(branchEnt);
                branchId = branchEnt->getId();
                tx.commit();
            }
            drainDestroyed();

            doc.undo();
            erasedEntities.emplace(branchEnt, branchId);
            drainDestroyed();

            DmEntity* keepTarget = liveEntityOrder.back();
            {
                DmTransaction tx("BranchCommit_" + std::to_string(round), &doc, true);
                tx.modify(keepTarget);
                keepTarget->move(GeVector3d(0.25, 0.0, 0.0));
                keepTarget->update();
                tx.commit();
            }
            drainDestroyed();
        }

        EXPECT_LE(doc.undoManager().undoCount(), 5u);
    }

    EXPECT_GT(destroyedEntityCount, 0u);
    EXPECT_GT(destroyedBlockCount, 0u);
    EXPECT_EQ(static_cast<std::size_t>(doc.modelSpace()->count()), liveEntities.size());
    EXPECT_EQ(static_cast<std::size_t>(doc.getBlockTable()->count()), initialBlockCount + liveBlocks.size());

    for (const auto& [ptr, id] : liveEntities)
    {
        auto* ent = static_cast<DmEntity*>(const_cast<void*>(ptr));
        EXPECT_FALSE(ent->isErased());
        EXPECT_EQ(doc.findObject(id), ent);
    }
    for (const auto& [ptr, id] : liveBlocks)
    {
        auto* blk = static_cast<DmBlock*>(const_cast<void*>(ptr));
        EXPECT_FALSE(blk->isErased());
        EXPECT_EQ(doc.findObject(id), blk);
    }

    // 3. 追加 6 条修改活实体的事务（超过上限 5），逼迫剩余墓碑 100% 经规则 B FIFO 淘汰
    ASSERT_FALSE(liveEntityOrder.empty());
    DmEntity* survivor = liveEntityOrder.back();
    for (int i = 0; i < 6; ++i)
    {
        DmTransaction tx("FlushTombstones_" + std::to_string(i), &doc, true);
        tx.modify(survivor);
        survivor->move(GeVector3d(0.1, 0.1, 0.0));
        survivor->update();
        tx.commit();
        drainDestroyed();
    }
    EXPECT_TRUE(erasedEntities.empty()) << "规则 B FIFO 淘汰后仍残留已删除实体墓碑";
    EXPECT_TRUE(erasedBlocks.empty()) << "规则 B FIFO 淘汰后仍残留已删除块墓碑";
    EXPECT_TRUE(erasedBlockChildren.empty()) << "规则 B FIFO 淘汰后仍残留已删除块内子实体墓碑";
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);

    doc.removeListener(&listener);
}
