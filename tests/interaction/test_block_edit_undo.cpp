/// @file test_block_edit_undo.cpp
/// @brief Undo 重构阶段 6 专项回归测试：作用域式块编辑、D1/D2 语义、跨空间样式依赖与 MText D4 改造
///
/// 覆盖 doc/UNDO_REFACTOR_PLAN.md 第 7.1 节第 4 项的全部场景：
///   1. 块内 Undo 抵达会话边界不踢出块编辑且不改动模型空间；
///   2. Discard 彻底回滚块内图元与新建图层并销毁临时对象，且保留主栈 Redo；
///   3. 无修改 Save 及画线后撤回再 Save 均零污染主栈并销毁临时对象；
///   4. 块内 10 步增删改（含临时线 Add+Remove 抵消）压缩为单条原子事务并传递刷新嵌套块参照；
///   5. 3 层嵌套块编辑 Assembly > Door > Handle 交叉 Save/Discard 及循环编辑拦截；
///   6. 块编辑期间 FilterOcdIO 存盘不毁模型空间，并覆盖 D2 全部 4 种 StateToken 脏标记场景；
///   7. 跨空间 TextStyle/DimStyle 依赖刷新在模型空间与块定义及 Undo/Redo 中对称生效；
///   8. 多行文字就地编辑（D4）经 HiddenSet 隐藏、实际修改内容取消零污染/确认单步 Undo/Redo 生效。

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

#include <QCoreApplication>
#include <QLabel>
#include <QPointer>
#include <QTemporaryDir>
#include <QWidget>

#include "BlockEditTool.h"
#include "BlockExtension.h"
#include "DmAttribute.h"
#include "DmAttributeDefinition.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmChangeSet.h"
#include "DmCircle.h"
#include "DmDimLinear.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocumentListener.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmMText.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "DrawMTextCommand.h"
#include "EntityTable.h"
#include "ExtensionManager.h"
#include "FilterOcdIO.h"
#include "GuiDocumentView.h"
#include "GuiPreviewWidget.h"
#include "HiddenSet.h"
#include "MTextEditContext.h"
#include "MTextEditor.h"
#include "TextExtension.h"
#include "Transaction.h"
#include "UIBlockEditOptions.h"
#include "support/CommandTestFixture.h"
#include "support/FakeExtensionHost.h"

using namespace yicad_test;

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
    EXPECT_NEAR(a->x, b.x, kTol);
    EXPECT_NEAR(a->y, b.y, kTol);
}

/// @brief 记录块编辑选项条与命令行消息的宿主 UI 替身
class BlockEditUiRecorder final : public HostUiServiceAdapter
{
public:
    std::vector<QString> messages;
    int questions = 0;
    DialogAnswer answer = DialogAnswer::Cancel;
    std::unique_ptr<QWidget> optionsHost;
    QPointer<UIBlockEditOptions> optionsWidget;

    BlockEditUiRecorder()
        : optionsHost(std::make_unique<QWidget>())
    {
    }

    void commandMessage(const QString& message) override { messages.push_back(message); }

    DialogAnswer requestYesNoCancelDialog(const QString&, const QString&) override
    {
        ++questions;
        return answer;
    }

    void requestEditModeOptions(const std::function<QWidget*(QWidget*)>& build, bool on) override
    {
        if (optionsWidget)
        {
            delete optionsWidget;
            optionsWidget.clear();
        }
        if (on && build)
        {
            optionsWidget = qobject_cast<UIBlockEditOptions*>(build(optionsHost.get()));
        }
    }

    QString currentOptionsLabel() const
    {
        if (!optionsWidget)
        {
            return {};
        }
        auto* label = optionsWidget->findChild<QLabel*>();
        return label ? label->text() : QString();
    }
};

/// @brief 记录文档销毁对象与通知次数的监听者
class DocChangeListener final : public DmDocumentListener
{
public:
    std::vector<const void*> destroyedEntities;
    std::vector<const void*> destroyedBlocks;
    std::vector<DmBlock*> activeSpaces;
    int historyChanges = 0;

    void documentModified() override {}
    void redrawRequested() override {}
    void historyChanged() override { ++historyChanges; }
    void activeSpaceChanged(DmBlock* block) override { activeSpaces.push_back(block); }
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

    bool hasDestroyedEntity(const void* ptr) const
    {
        return std::find(destroyedEntities.begin(), destroyedEntities.end(), ptr) != destroyedEntities.end();
    }

    void clear()
    {
        destroyedEntities.clear();
        destroyedBlocks.clear();
        activeSpaces.clear();
        historyChanges = 0;
    }
};

/// @brief 递归在块参照展开子实体中查找是否存在端点匹配 target 的直线
bool hasSubLineWithEndpoint(const DmBlockReference& ref, const GePoint3d& target)
{
    for (DmEntity* sub : ref.getEntityList())
    {
        if (!sub)
        {
            continue;
        }
        if (sub->getTypeId() == DmLine::getClassTypeId())
        {
            const auto* line = static_cast<const DmLine*>(sub);
            const auto ep = line->getEndpoint();
            if (ep && std::abs(ep->x - target.x) < kTol &&
                std::abs(ep->y - target.y) < kTol)
            {
                return true;
            }
        }
        else if (sub->getTypeId() == DmBlockReference::getClassTypeId())
        {
            if (hasSubLineWithEndpoint(*static_cast<const DmBlockReference*>(sub), target))
            {
                return true;
            }
        }
    }
    return false;
}

/// @brief 递归统计块参照展开子实体里的直线总数
int countSubLines(const DmBlockReference& ref)
{
    int count = 0;
    for (DmEntity* sub : ref.getEntityList())
    {
        if (!sub)
        {
            continue;
        }
        if (sub->getTypeId() == DmLine::getClassTypeId())
        {
            ++count;
        }
        else if (sub->getTypeId() == DmBlockReference::getClassTypeId())
        {
            count += countSubLines(*static_cast<const DmBlockReference*>(sub));
        }
    }
    return count;
}

/// @brief 阶段 6 块编辑与 Undo 回归夹具
struct BlockEditUndoFixture : CommandFixture
{
    FakeExtensionHost extensionHost;
    BlockEditUiRecorder editUi;
    DocChangeListener listener;

    BlockEditUndoFixture()
    {
        doc.undoManager().setVerifyOverride(true);
        doc.addListener(&listener);
        HostUiService::instance()->setService(&editUi);
        ExtensionManager::instance().Register(std::make_unique<BlockExtension>());
        ExtensionManager::instance().Register(std::make_unique<TextExtension>());
        ExtensionManager::instance().BootAll(extensionHost);
    }

    ~BlockEditUndoFixture() override
    {
        ExtensionManager::instance().Shutdown();
        HostUiService::instance()->setService(&ui);
        doc.removeListener(&listener);
    }

    void pumpExitEditMode()
    {
        for (int i = 0; i < 10 && bus.editMode(); ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    DmBlock* addBlock(const QString& name)
    {
        DmBlockData data;
        data.name = name;
        auto* block = new DmBlock(&doc, data);
        doc.getBlockTable()->add_direct(block);
        return block;
    }

    DmLine* makeLine(const GePoint3d& a, const GePoint3d& b)
    {
        auto* line = new DmLine(nullptr, LineData(GePoint3d(a.x, a.y, a.z), GePoint3d(b.x, b.y, b.z)));
        line->setDocument(&doc);
        line->setLayer(QStringLiteral("0"));
        line->update();
        return line;
    }

    DmBlockReference* makeBlockRef(const QString& name, const GePoint3d& pos = GePoint3d(0.0, 0.0))
    {
        DmBlockReferenceData data(name, GePoint3d(pos.x, pos.y, pos.z), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                                  GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable());
        auto* ref = new DmBlockReference(nullptr, data);
        ref->setDocument(&doc);
        ref->setLayer(QStringLiteral("0"));
        ref->update();
        return ref;
    }
};
}  // namespace

TEST_F(BlockEditUndoFixture, 块内Undo抵达会话边界不踢出块编辑且不改动模型空间)
{
    DmLine* modelLine = makeLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    {
        Transaction tx("ModelAdd", &doc);
        tx.start();
        doc.modelSpace()->add(modelLine);
        tx.commit();
    }
    {
        Transaction tx("ModelMove", &doc);
        tx.start();
        tx.modify(modelLine);
        modelLine->move(GeVector3d(5.0, 0.0, 0.0));
        modelLine->update();
        tx.commit();
    }
    ASSERT_EQ(doc.undoManager().undoCount(), 2u);

    DmBlock* block = addBlock(QStringLiteral("BoundBlk"));
    DmLine* origLine = makeLine(GePoint3d(0.0, 0.0), GePoint3d(4.0, 0.0));
    ASSERT_TRUE(block->getEntityTable().add_direct(origLine));
    DmBlockReference* ref = makeBlockRef(QStringLiteral("BoundBlk"));
    ASSERT_TRUE(doc.modelSpace()->add_direct(ref));

    selection.add(ref);
    ASSERT_TRUE(start("ext.block.edit"));
    auto* mode = dynamic_cast<BlockEditTool*>(bus.editMode());
    ASSERT_NE(mode, nullptr);
    EXPECT_EQ(doc.editSessionDepth(), 1u);

    // 块内执行 3 条事务：新增、修改、删除
    DmLine* addedLine = makeLine(GePoint3d(0.0, 2.0), GePoint3d(4.0, 2.0));
    {
        Transaction tx("BlkAdd", &doc);
        tx.start();
        doc.activeSpace()->add(addedLine);
        tx.commit();
    }
    {
        Transaction tx("BlkMod", &doc);
        tx.start();
        tx.modify(origLine);
        origLine->move(GeVector3d(3.0, 1.0, 0.0));
        origLine->update();
        tx.commit();
    }
    {
        Transaction tx("BlkDel", &doc);
        tx.start();
        doc.activeSpace()->remove(origLine);
        tx.commit();
    }
    ASSERT_EQ(doc.undoManager().undoCount(), 3u);

    // 连撤 3 次抵达边界
    doc.undo();
    doc.undo();
    doc.undo();
    EXPECT_EQ(block->getEntityTable().count(), 1u);
    EXPECT_FALSE(origLine->isErased());
    expectVecNear(origLine->getStartpoint(), GePoint3d(0.0, 0.0));
    EXPECT_FALSE(doc.canUndo());

    // 越界再调 undo 必须无效，绝不踢出块编辑或改动模型空间
    doc.undo();
    EXPECT_EQ(doc.activeEditBlock(), block);
    EXPECT_EQ(doc.editSessionDepth(), 1u);
    EXPECT_EQ(bus.editMode(), mode);
    EXPECT_EQ(doc.modelSpace()->count(), 2u);
    expectVecNear(modelLine->getStartpoint(), GePoint3d(5.0, 0.0));

    // 重做 3 次恢复块内状态
    doc.redo();
    doc.redo();
    doc.redo();
    EXPECT_TRUE(origLine->isErased());
    EXPECT_FALSE(addedLine->isErased());
    EXPECT_EQ(block->getEntityTable().count(), 1u);

    mode->completeEditing(false);
    pumpExitEditMode();
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(doc.undoManager().undoCount(), 2u);
    expectVecNear(modelLine->getStartpoint(), GePoint3d(5.0, 0.0));
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(BlockEditUndoFixture, 块编辑Discard彻底回滚图元与新建图层并销毁临时对象且保留主栈Redo)
{
    DmLine* modelLine = makeLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    {
        Transaction tx("ModelAdd", &doc);
        tx.start();
        doc.modelSpace()->add(modelLine);
        tx.commit();
    }
    {
        Transaction tx("ModelMoveToRedo", &doc);
        tx.start();
        tx.modify(modelLine);
        modelLine->move(GeVector3d(2.0, 0.0, 0.0));
        modelLine->update();
        tx.commit();
    }
    doc.undo();
    ASSERT_TRUE(doc.canRedo());
    ASSERT_EQ(doc.undoManager().undoCount(), 1u);
    doc.markSaved();

    DmBlock* block = addBlock(QStringLiteral("DiscardBlk"));
    DmLine* origLine1 = makeLine(GePoint3d(0.0, 0.0), GePoint3d(5.0, 0.0));
    DmLine* origLine2 = makeLine(GePoint3d(0.0, 5.0), GePoint3d(5.0, 5.0));
    ASSERT_TRUE(block->getEntityTable().add_direct(origLine1));
    ASSERT_TRUE(block->getEntityTable().add_direct(origLine2));
    DmBlockReference* ref = makeBlockRef(QStringLiteral("DiscardBlk"));
    ASSERT_TRUE(doc.modelSpace()->add_direct(ref));

    DmLayer* originActiveLayer = doc.getLayerTable()->getActive();
    ASSERT_NE(originActiveLayer, nullptr);

    selection.add(ref);
    ASSERT_TRUE(start("ext.block.edit"));
    auto* mode = dynamic_cast<BlockEditTool*>(bus.editMode());
    ASSERT_NE(mode, nullptr);
    listener.clear();

    // 事务 1：新建临时图层并激活
    auto* tempLayer = new DmLayer(QStringLiteral("TempBlockLayer"));
    tempLayer->setDocument(&doc);
    DmObjectId tempLayerId;
    {
        Transaction tx("AddTempLayer", &doc);
        tx.start();
        doc.getLayerTable()->add(tempLayer);
        doc.getLayerTable()->activate(tempLayer);
        tempLayerId = tempLayer->getId();
        tx.commit();
    }
    ASSERT_TRUE(tempLayerId.isValid());
    ASSERT_EQ(doc.getLayerTable()->getActive(), tempLayer);

    // 事务 2：修改 origLine1、删除 origLine2、新增 addedLine
    DmLine* addedLine = makeLine(GePoint3d(1.0, 1.0), GePoint3d(8.0, 1.0));
    addedLine->setLayer(tempLayer);
    DmObjectId addedLineId;
    {
        Transaction tx("EditBlkEntities", &doc);
        tx.start();
        tx.modify(origLine1);
        origLine1->move(GeVector3d(4.0, 2.0, 0.0));
        origLine1->update();
        doc.activeSpace()->remove(origLine2);
        doc.activeSpace()->add(addedLine);
        addedLineId = addedLine->getId();
        tx.commit();
    }
    ASSERT_TRUE(addedLineId.isValid());
    EXPECT_TRUE(mode->hasModifications());

    mode->completeEditing(false);
    pumpExitEditMode();

    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(doc.activeEditBlock(), nullptr);
    EXPECT_EQ(block->getEntityTable().count(), 2u);
    expectVecNear(origLine1->getStartpoint(), GePoint3d(0.0, 0.0));
    EXPECT_FALSE(origLine2->isErased());
    EXPECT_TRUE(listener.hasDestroyedEntity(addedLine));
    EXPECT_EQ(doc.findObject(addedLineId), nullptr);
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("TempBlockLayer")), nullptr);
    EXPECT_EQ(doc.findObject(tempLayerId), nullptr);
    EXPECT_EQ(doc.getLayerTable()->getActive(), originActiveLayer);
    EXPECT_EQ(doc.undoManager().undoCount(), 1u);
    EXPECT_TRUE(doc.canRedo());
    EXPECT_FALSE(doc.isModified());
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(BlockEditUndoFixture, 块编辑无修改或编辑后撤回再Save均零污染主栈)
{
    DmLine* modelLine = makeLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    {
        Transaction tx("ModelAdd", &doc);
        tx.start();
        doc.modelSpace()->add(modelLine);
        tx.commit();
    }
    {
        Transaction tx("ModelMoveToRedo", &doc);
        tx.start();
        tx.modify(modelLine);
        modelLine->move(GeVector3d(3.0, 0.0, 0.0));
        modelLine->update();
        tx.commit();
    }
    doc.undo();
    ASSERT_TRUE(doc.canRedo());
    ASSERT_EQ(doc.undoManager().undoCount(), 1u);
    doc.markSaved();

    DmBlock* block = addBlock(QStringLiteral("CleanSaveBlk"));
    DmBlockReference* ref = makeBlockRef(QStringLiteral("CleanSaveBlk"));
    ASSERT_TRUE(doc.modelSpace()->add_direct(ref));

    // 子场景 A：无修改直接 Save
    selection.add(ref);
    ASSERT_TRUE(start("ext.block.edit"));
    auto* mode = dynamic_cast<BlockEditTool*>(bus.editMode());
    ASSERT_NE(mode, nullptr);
    EXPECT_FALSE(mode->hasModifications());
    mode->completeEditing(true);
    pumpExitEditMode();
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(doc.undoManager().undoCount(), 1u);
    EXPECT_TRUE(doc.canRedo());
    EXPECT_FALSE(doc.isModified());

    // 子场景 B：画线后撤回再 Save
    listener.clear();
    selection.add(ref);
    ASSERT_TRUE(start("ext.block.edit"));
    mode = dynamic_cast<BlockEditTool*>(bus.editMode());
    ASSERT_NE(mode, nullptr);
    DmLine* tmpLine = makeLine(GePoint3d(0.0, 0.0), GePoint3d(5.0, 5.0));
    DmObjectId tmpId;
    {
        Transaction tx("DrawTmp", &doc);
        tx.start();
        doc.activeSpace()->add(tmpLine);
        tmpId = tmpLine->getId();
        tx.commit();
    }
    ASSERT_TRUE(tmpId.isValid());
    doc.undo();
    EXPECT_FALSE(doc.hasActiveEditSessionChanges());
    EXPECT_FALSE(mode->hasModifications());

    mode->completeEditing(true);
    pumpExitEditMode();
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_TRUE(listener.hasDestroyedEntity(tmpLine));
    EXPECT_EQ(doc.findObject(tmpId), nullptr);
    EXPECT_EQ(doc.undoManager().undoCount(), 1u);
    EXPECT_TRUE(doc.canRedo());
    EXPECT_FALSE(doc.isModified());
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(BlockEditUndoFixture, 块编辑十步增删改压缩为单条原子事务并传递刷新嵌套块参照且主空间Undo不重入)
{
    DmBlock* inner = addBlock(QStringLiteral("Inner"));
    DmLine* origLine = makeLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    ASSERT_TRUE(inner->getEntityTable().add_direct(origLine));

    DmBlock* outer = addBlock(QStringLiteral("Outer"));
    DmBlockReference* innerInOuter = makeBlockRef(QStringLiteral("Inner"));
    ASSERT_TRUE(outer->getEntityTable().add_direct(innerInOuter));

    DmBlockReference* directInnerRef = makeBlockRef(QStringLiteral("Inner"));
    DmBlockReference* outerRef = makeBlockRef(QStringLiteral("Outer"));
    ASSERT_TRUE(doc.modelSpace()->add_direct(directInnerRef));
    ASSERT_TRUE(doc.modelSpace()->add_direct(outerRef));
    doc.markSaved();

    selection.add(directInnerRef);
    ASSERT_TRUE(start("ext.block.edit"));
    auto* mode = dynamic_cast<BlockEditTool*>(bus.editMode());
    ASSERT_NE(mode, nullptr);
    listener.clear();

    DmLine* keptLine = nullptr;
    DmLine* tempLine = nullptr;
    DmObjectId tempLineId;
    for (int step = 1; step <= 10; ++step)
    {
        Transaction tx("Step_" + std::to_string(step), &doc);
        tx.start();
        if (step == 1)
        {
            keptLine = makeLine(GePoint3d(0.0, 2.0), GePoint3d(6.0, 2.0));
            doc.activeSpace()->add(keptLine);
        }
        else if (step == 2)
        {
            tempLine = makeLine(GePoint3d(0.0, 8.0), GePoint3d(8.0, 8.0));
            doc.activeSpace()->add(tempLine);
            tempLineId = tempLine->getId();
        }
        else if (step == 7)
        {
            doc.activeSpace()->remove(tempLine);
        }
        else
        {
            tx.modify(origLine);
            origLine->setEndpoint(GePoint3d(10.0 + step, 0.0, 0.0));
            origLine->update();
            tx.modify(keptLine);
            keptLine->setEndpoint(GePoint3d(6.0 + step, 2.0, 0.0));
            keptLine->update();
        }
        tx.commit();
    }
    ASSERT_EQ(doc.undoManager().undoCount(), 10u);

    mode->completeEditing(true);
    pumpExitEditMode();

    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(doc.activeEditBlock(), nullptr);
    EXPECT_EQ(doc.undoManager().undoCount(), 1u);
    EXPECT_EQ(doc.undoManager().undoName(), "Edit Block: Inner");
    EXPECT_TRUE(listener.hasDestroyedEntity(tempLine));
    EXPECT_EQ(doc.findObject(tempLineId), nullptr);
    EXPECT_TRUE(doc.isModified());

    // 直接与嵌套块参照均已传递刷新
    EXPECT_EQ(countSubLines(*directInnerRef), 2);
    EXPECT_TRUE(hasSubLineWithEndpoint(*directInnerRef, GePoint3d(20.0, 0.0)));
    EXPECT_TRUE(hasSubLineWithEndpoint(*directInnerRef, GePoint3d(16.0, 2.0)));
    EXPECT_EQ(countSubLines(*outerRef), 2);
    EXPECT_TRUE(hasSubLineWithEndpoint(*outerRef, GePoint3d(20.0, 0.0)));
    EXPECT_TRUE(hasSubLineWithEndpoint(*outerRef, GePoint3d(16.0, 2.0)));

    // 发布历史事件也不得自动重入块编辑
    extensionHost.events.publish(DocumentHistoryChangedEvent{&doc});
    EXPECT_EQ(bus.editMode(), nullptr);

    // 模型空间一步 Undo：全部还原且停留在模型空间
    doc.undo();
    EXPECT_EQ(inner->getEntityTable().count(), 1u);
    EXPECT_TRUE(keptLine->isErased());
    expectVecNear(origLine->getEndpoint(), GePoint3d(10.0, 0.0));
    EXPECT_EQ(countSubLines(*directInnerRef), 1);
    EXPECT_TRUE(hasSubLineWithEndpoint(*directInnerRef, GePoint3d(10.0, 0.0)));
    EXPECT_EQ(countSubLines(*outerRef), 1);
    EXPECT_TRUE(hasSubLineWithEndpoint(*outerRef, GePoint3d(10.0, 0.0)));
    EXPECT_FALSE(doc.isModified());
    EXPECT_EQ(doc.activeEditBlock(), nullptr);
    EXPECT_EQ(bus.editMode(), nullptr);
    extensionHost.events.publish(DocumentHistoryChangedEvent{&doc});
    EXPECT_EQ(bus.editMode(), nullptr);

    // 模型空间一步 Redo：全部恢复且仍停留在模型空间
    doc.redo();
    EXPECT_EQ(inner->getEntityTable().count(), 2u);
    EXPECT_FALSE(keptLine->isErased());
    EXPECT_EQ(countSubLines(*directInnerRef), 2);
    EXPECT_TRUE(hasSubLineWithEndpoint(*directInnerRef, GePoint3d(20.0, 0.0)));
    EXPECT_EQ(countSubLines(*outerRef), 2);
    EXPECT_TRUE(hasSubLineWithEndpoint(*outerRef, GePoint3d(20.0, 0.0)));
    EXPECT_EQ(doc.activeEditBlock(), nullptr);
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(BlockEditUndoFixture, 三层嵌套块编辑AssemblyDoorHandle交叉Save与Discard及循环编辑拦截)
{
    DmBlock* assembly = addBlock(QStringLiteral("Assembly"));
    DmBlock* door = addBlock(QStringLiteral("Door"));
    DmBlock* handle = addBlock(QStringLiteral("Handle"));

    DmLine* handleLine = makeLine(GePoint3d(0.0, 0.0), GePoint3d(5.0, 0.0));
    ASSERT_TRUE(handle->getEntityTable().add_direct(handleLine));

    DmBlockReference* handleRefInDoor = makeBlockRef(QStringLiteral("Handle"));
    ASSERT_TRUE(door->getEntityTable().add_direct(handleRefInDoor));

    DmBlockReference* doorRefInAssembly = makeBlockRef(QStringLiteral("Door"));
    ASSERT_TRUE(assembly->getEntityTable().add_direct(doorRefInAssembly));

    DmBlockReference* assemblyRef = makeBlockRef(QStringLiteral("Assembly"));
    ASSERT_TRUE(doc.modelSpace()->add_direct(assemblyRef));
    doc.markSaved();

    // 嵌套块选择对话框默认选第 0 项（当前目标块自身）
    dialogs.result = QDialog::Accepted;

    // 逐层进入 Assembly -> Door -> Handle
    selection.add(assemblyRef);
    ASSERT_TRUE(start("ext.block.edit"));
    auto* mode = dynamic_cast<BlockEditTool*>(bus.editMode());
    ASSERT_NE(mode, nullptr);
    EXPECT_EQ(mode->sessionDepth(), 1u);
    EXPECT_EQ(mode->blockDisplayPath(), QStringLiteral("Assembly"));

    selection.add(doorRefInAssembly);
    ASSERT_TRUE(start("ext.block.edit"));
    EXPECT_EQ(bus.editMode(), mode);
    EXPECT_EQ(mode->sessionDepth(), 2u);
    EXPECT_EQ(mode->blockDisplayPath(), QStringLiteral("Assembly > Door"));

    selection.add(handleRefInDoor);
    ASSERT_TRUE(start("ext.block.edit"));
    EXPECT_EQ(bus.editMode(), mode);
    EXPECT_EQ(mode->sessionDepth(), 3u);
    EXPECT_EQ(mode->blockDisplayPath(), QStringLiteral("Assembly > Door > Handle"));
    EXPECT_EQ(editUi.currentOptionsLabel(), QStringLiteral("Editing Block: Assembly > Door > Handle"));

    // 深度 3 循环编辑 Assembly 必须被拦截（临时插入 NoUpdate 引用避免构造期无限递归，测毕立即移除保持无环）
    auto* cyclicRef = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Assembly"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                             GeVector3d(0.0, 0.0, 0.0), nullptr, DM::NoUpdate));
    cyclicRef->setDocument(&doc);
    cyclicRef->setLayer(QStringLiteral("0"));
    ASSERT_TRUE(handle->getEntityTable().add_direct(cyclicRef));
    selection.add(cyclicRef);
    EXPECT_FALSE(start("ext.block.edit"));
    EXPECT_EQ(mode->sessionDepth(), 3u);
    ASSERT_FALSE(editUi.messages.empty());
    EXPECT_EQ(editUi.messages.back(), QStringLiteral("Block \"Assembly\" is already being edited."));
    selection.clear();
    handle->getEntityTable().remove_direct(cyclicRef);

    // 交叉 Save + Discard A：Handle 保存 -> Door 新增再放弃 -> 连带回滚 Handle 修改
    {
        Transaction tx("EditHandleA", &doc);
        tx.start();
        tx.modify(handleLine);
        handleLine->setEndpoint(GePoint3d(15.0, 0.0, 0.0));
        handleLine->update();
        tx.commit();
    }
    mode->completeEditing(true);
    EXPECT_EQ(mode->sessionDepth(), 2u);
    EXPECT_EQ(doc.undoManager().undoCount(), 1u);
    EXPECT_EQ(doc.undoManager().undoName(), "Edit Block: Handle");
    EXPECT_TRUE(hasSubLineWithEndpoint(*handleRefInDoor, GePoint3d(15.0, 0.0)));

    listener.clear();
    DmLine* doorTmpLine = makeLine(GePoint3d(0.0, 4.0), GePoint3d(4.0, 4.0));
    DmObjectId doorTmpId;
    {
        Transaction tx("AddDoorTmp", &doc);
        tx.start();
        doc.activeSpace()->add(doorTmpLine);
        doorTmpId = doorTmpLine->getId();
        tx.commit();
    }
    ASSERT_TRUE(doorTmpId.isValid());
    mode->completeEditing(false);
    EXPECT_EQ(mode->sessionDepth(), 1u);
    EXPECT_EQ(mode->blockDisplayPath(), QStringLiteral("Assembly"));
    EXPECT_TRUE(listener.hasDestroyedEntity(doorTmpLine));
    EXPECT_EQ(doc.findObject(doorTmpId), nullptr);
    expectVecNear(handleLine->getEndpoint(), GePoint3d(5.0, 0.0));
    EXPECT_FALSE(doc.hasActiveEditSessionChanges());

    // 交叉 Discard B：进入 Door -> Handle 修改并放弃 Handle
    selection.add(doorRefInAssembly);
    ASSERT_TRUE(start("ext.block.edit"));
    selection.add(handleRefInDoor);
    ASSERT_TRUE(start("ext.block.edit"));
    ASSERT_EQ(mode->sessionDepth(), 3u);
    {
        Transaction tx("EditHandleB", &doc);
        tx.start();
        tx.modify(handleLine);
        handleLine->setEndpoint(GePoint3d(99.0, 0.0, 0.0));
        handleLine->update();
        tx.commit();
    }
    mode->completeEditing(false);
    EXPECT_EQ(mode->sessionDepth(), 2u);
    expectVecNear(handleLine->getEndpoint(), GePoint3d(5.0, 0.0));

    // 三层全 Save：Handle 改端点 (50,25) -> Door 加线 -> Assembly 加线 -> 退出到模型空间
    selection.add(handleRefInDoor);
    ASSERT_TRUE(start("ext.block.edit"));
    ASSERT_EQ(mode->sessionDepth(), 3u);
    {
        Transaction tx("EditHandleFinal", &doc);
        tx.start();
        tx.modify(handleLine);
        handleLine->setEndpoint(GePoint3d(50.0, 25.0, 0.0));
        handleLine->update();
        tx.commit();
    }
    mode->completeEditing(true);
    ASSERT_EQ(mode->sessionDepth(), 2u);
    {
        Transaction tx("AddDoorFinal", &doc);
        tx.start();
        doc.activeSpace()->add(makeLine(GePoint3d(1.0, 1.0), GePoint3d(10.0, 1.0)));
        tx.commit();
    }
    mode->completeEditing(true);
    ASSERT_EQ(mode->sessionDepth(), 1u);
    {
        Transaction tx("AddAssemblyFinal", &doc);
        tx.start();
        doc.activeSpace()->add(makeLine(GePoint3d(2.0, 2.0), GePoint3d(20.0, 2.0)));
        tx.commit();
    }
    mode->completeEditing(true);
    pumpExitEditMode();

    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(doc.editSessionDepth(), 0u);
    EXPECT_EQ(doc.undoManager().undoCount(), 1u);
    EXPECT_EQ(doc.undoManager().undoName(), "Edit Block: Assembly");
    EXPECT_TRUE(hasSubLineWithEndpoint(*assemblyRef, GePoint3d(50.0, 25.0)));
    EXPECT_TRUE(hasSubLineWithEndpoint(*assemblyRef, GePoint3d(10.0, 1.0)));
    EXPECT_TRUE(hasSubLineWithEndpoint(*assemblyRef, GePoint3d(20.0, 2.0)));

    // 根栈一步 Undo 还原三层块及模型空间参照，一步 Redo 恢复
    doc.undo();
    expectVecNear(handleLine->getEndpoint(), GePoint3d(5.0, 0.0));
    EXPECT_EQ(door->getEntityTable().count(), 1u);
    EXPECT_EQ(assembly->getEntityTable().count(), 1u);
    EXPECT_TRUE(hasSubLineWithEndpoint(*assemblyRef, GePoint3d(5.0, 0.0)));
    EXPECT_FALSE(hasSubLineWithEndpoint(*assemblyRef, GePoint3d(50.0, 25.0)));
    EXPECT_FALSE(doc.isModified());

    doc.redo();
    expectVecNear(handleLine->getEndpoint(), GePoint3d(50.0, 25.0));
    EXPECT_EQ(door->getEntityTable().count(), 2u);
    EXPECT_EQ(assembly->getEntityTable().count(), 2u);
    EXPECT_TRUE(hasSubLineWithEndpoint(*assemblyRef, GePoint3d(50.0, 25.0)));
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(BlockEditUndoFixture, 块编辑期间FilterOcdIO存盘不毁模型空间且覆盖D2四种StateToken场景)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("d2_block_edit.ycd"));

    DmLine* modelLine1 = makeLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    DmLine* modelLine2 = makeLine(GePoint3d(0.0, 5.0), GePoint3d(10.0, 5.0));
    auto* modelCircle = new DmCircle(nullptr, CircleData(GePoint3d(3.0, 4.0, 0.0), 2.5));
    modelCircle->setDocument(&doc);
    modelCircle->setLayer(QStringLiteral("0"));
    modelCircle->update();
    ASSERT_TRUE(doc.modelSpace()->add_direct(modelLine1));
    ASSERT_TRUE(doc.modelSpace()->add_direct(modelLine2));
    ASSERT_TRUE(doc.modelSpace()->add_direct(modelCircle));

    DmBlock* blk = addBlock(QStringLiteral("SaveBlk"));
    DmLine* blkLine = makeLine(GePoint3d(0.0, 0.0), GePoint3d(4.0, 0.0));
    ASSERT_TRUE(blk->getEntityTable().add_direct(blkLine));
    DmBlockReference* blkRef = makeBlockRef(QStringLiteral("SaveBlk"));
    ASSERT_TRUE(doc.modelSpace()->add_direct(blkRef));

    const DmHandle handleLine1 = modelLine1->getId().handle();
    const DmHandle handleLine2 = modelLine2->getId().handle();
    const DmHandle handleCircle = modelCircle->getId().handle();
    const DmHandle handleRef = blkRef->getId().handle();

    // 场景 1：模型空间保存 -> 进块编辑 -> 改 E1 -> Discard -> 干净
    doc.markSaved();
    ASSERT_TRUE(doc.beginBlockEdit(blk));
    {
        Transaction tx("E1_S1", &doc);
        tx.start();
        tx.modify(blkLine);
        blkLine->setEndpoint(GePoint3d(8.0, 0.0, 0.0));
        blkLine->update();
        auto* blkCircle = new DmCircle(nullptr, CircleData(GePoint3d(1.0, 1.0, 0.0), 1.0));
        blkCircle->setDocument(&doc);
        blkCircle->setLayer(QStringLiteral("0"));
        blkCircle->update();
        doc.activeSpace()->add(blkCircle);
        tx.commit();
    }

    // 块编辑期间存盘并重新读入，验证模型空间完整无损且含未提交块编辑
    FilterOcdIO exporter;
    ASSERT_TRUE(exporter.fileExport(doc, filePath, FilterOcdIO::kExportFormat));
    {
        DmDocument reloaded;
        FilterOcdIO importer;
        ASSERT_TRUE(importer.fileImport(reloaded, filePath));
        EXPECT_EQ(reloaded.modelSpace()->count(), 4);
        auto* rLine1 = dynamic_cast<DmLine*>(reloaded.findObject(handleLine1));
        auto* rLine2 = dynamic_cast<DmLine*>(reloaded.findObject(handleLine2));
        auto* rCircle = dynamic_cast<DmCircle*>(reloaded.findObject(handleCircle));
        auto* rRef = dynamic_cast<DmBlockReference*>(reloaded.findObject(handleRef));
        ASSERT_NE(rLine1, nullptr);
        ASSERT_NE(rLine2, nullptr);
        ASSERT_NE(rCircle, nullptr);
        ASSERT_NE(rRef, nullptr);
        expectVecNear(rLine1->getEndpoint(), GePoint3d(10.0, 0.0));
        expectVecNear(rLine2->getStartpoint(), GePoint3d(0.0, 5.0));
        EXPECT_NEAR(rCircle->getRadius(), 2.5, kTol);
        DmBlock* rBlk = reloaded.getBlockTable()->find(QStringLiteral("SaveBlk"));
        ASSERT_NE(rBlk, nullptr);
        EXPECT_EQ(rBlk->getEntityTable().count(), 2);
    }

    ASSERT_TRUE(doc.discardBlockEdit());
    EXPECT_FALSE(doc.isModified());

    // 场景 2：进块编辑 -> 改 E1 -> 存盘 markSaved -> Discard -> 脏
    ASSERT_TRUE(doc.beginBlockEdit(blk));
    {
        Transaction tx("E1_S2", &doc);
        tx.start();
        tx.modify(blkLine);
        blkLine->setEndpoint(GePoint3d(9.0, 0.0, 0.0));
        blkLine->update();
        tx.commit();
    }
    ASSERT_TRUE(exporter.fileExport(doc, filePath, FilterOcdIO::kExportFormat));
    doc.markSaved();
    EXPECT_FALSE(doc.isModified());
    ASSERT_TRUE(doc.discardBlockEdit());
    EXPECT_TRUE(doc.isModified());

    // 场景 3：进块编辑 -> 改 E1 -> 存盘 markSaved -> 无新改直接 Commit -> 干净
    ASSERT_TRUE(doc.beginBlockEdit(blk));
    {
        Transaction tx("E1_S3", &doc);
        tx.start();
        tx.modify(blkLine);
        blkLine->setEndpoint(GePoint3d(12.0, 0.0, 0.0));
        blkLine->update();
        tx.commit();
    }
    ASSERT_TRUE(exporter.fileExport(doc, filePath, FilterOcdIO::kExportFormat));
    doc.markSaved();
    EXPECT_FALSE(doc.isModified());
    ASSERT_TRUE(doc.commitBlockEdit());
    EXPECT_FALSE(doc.isModified());

    // 场景 4：进块编辑 -> 改 E1 -> 存盘 markSaved -> 再改 E2 -> Commit -> 脏
    ASSERT_TRUE(doc.beginBlockEdit(blk));
    {
        Transaction tx("E1_S4", &doc);
        tx.start();
        tx.modify(blkLine);
        blkLine->setEndpoint(GePoint3d(14.0, 0.0, 0.0));
        blkLine->update();
        tx.commit();
    }
    ASSERT_TRUE(exporter.fileExport(doc, filePath, FilterOcdIO::kExportFormat));
    doc.markSaved();
    {
        Transaction tx("E2_S4", &doc);
        tx.start();
        tx.modify(blkLine);
        blkLine->setEndpoint(GePoint3d(16.0, 0.0, 0.0));
        blkLine->update();
        tx.commit();
    }
    ASSERT_TRUE(doc.commitBlockEdit());
    EXPECT_TRUE(doc.isModified());
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(BlockEditUndoFixture, 跨空间样式依赖刷新在模型空间与块定义及UndoRedo中对称生效)
{
    auto* propTs = new DmTextStyle(QStringLiteral("PropTS"));
    propTs->setDocument(&doc);
    doc.getTextStyleTable()->add_direct(propTs);

    auto* propDs = new DmDimensionStyle(QStringLiteral("PropDS"), propTs);
    propDs->setDocument(&doc);
    doc.getDimStyleTable()->add_direct(propDs);

    TextData td(GePoint3d(0.0, 0.0, 0.0), 2.5, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                QStringLiteral("ABC"), propTs, 0.0);
    MTextData md(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                 1.0, 20.0, QStringLiteral("MABC"), propTs, 0.0);
    DmDimensionData dd(GePoint3d(0.0, 5.0, 0.0), GePoint3d(5.0, 5.0, 0.0),
                       EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter,
                       1.0, QStringLiteral("<>"), 0.0, propDs);

    // 块内实体
    DmBlock* blk = addBlock(QStringLiteral("StyledBlk"));
    auto* blkText = new DmText(nullptr, td);
    blkText->setDocument(&doc);
    blkText->update();
    blk->getEntityTable().add_direct(blkText);

    auto* blkAttrDef = new DmAttributeDefinition(nullptr, td, AttributeDefinitionData(QStringLiteral("TAG"), QStringLiteral("P")));
    blkAttrDef->setDocument(&doc);
    blkAttrDef->update();
    blk->getEntityTable().add_direct(blkAttrDef);

    auto* blkDim = new DmDimLinear(nullptr, dd, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    blkDim->setDocument(&doc);
    blkDim->update();
    blk->getEntityTable().add_direct(blkDim);

    auto* blkLeader = new DmLeader(nullptr, DmLeaderData(propDs, { GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0) }));
    blkLeader->setDocument(&doc);
    blkLeader->update();
    blk->getEntityTable().add_direct(blkLeader);

    // 模型空间实体与带属性块参照
    auto* modelText = new DmText(nullptr, td);
    modelText->setDocument(&doc);
    modelText->update();
    doc.modelSpace()->add_direct(modelText);

    auto* modelMText = new DmMText(nullptr, md);
    modelMText->setDocument(&doc);
    modelMText->update();
    doc.modelSpace()->add_direct(modelMText);

    auto* modelDim = new DmDimLinear(nullptr, dd, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    modelDim->setDocument(&doc);
    modelDim->update();
    doc.modelSpace()->add_direct(modelDim);

    auto* modelLeader = new DmLeader(nullptr, DmLeaderData(propDs, { GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0) }));
    modelLeader->setDocument(&doc);
    modelLeader->update();
    doc.modelSpace()->add_direct(modelLeader);

    DmBlockReference* blkRef = makeBlockRef(QStringLiteral("StyledBlk"));
    auto* attr = new DmAttribute(blkRef, td, AttributeData(QStringLiteral("TAG")));
    attr->setDocument(&doc);
    attr->update();
    blkRef->addAttributes({ attr });
    doc.modelSpace()->add_direct(blkRef);

    // 1. 修改 TextStyle -> 传播 -> Undo -> Redo
    const double origWidthFactor = propTs->getDataConstPtr()->widthFactor;
    auto checkAllTextRevisions = [&](const std::function<void()>& act)
    {
        const auto rBlkText = blkText->revision();
        const auto rBlkAttrDef = blkAttrDef->revision();
        const auto rBlkDim = blkDim->revision();
        const auto rBlkLeader = blkLeader->revision();
        const auto rModelText = modelText->revision();
        const auto rModelMText = modelMText->revision();
        const auto rModelDim = modelDim->revision();
        const auto rModelLeader = modelLeader->revision();
        const auto rBlkRef = blkRef->revision();
        act();
        EXPECT_GT(blkText->revision(), rBlkText);
        EXPECT_GT(blkAttrDef->revision(), rBlkAttrDef);
        EXPECT_GT(blkDim->revision(), rBlkDim);
        EXPECT_GT(blkLeader->revision(), rBlkLeader);
        EXPECT_GT(modelText->revision(), rModelText);
        EXPECT_GT(modelMText->revision(), rModelMText);
        EXPECT_GT(modelDim->revision(), rModelDim);
        EXPECT_GT(modelLeader->revision(), rModelLeader);
        EXPECT_GT(blkRef->revision(), rBlkRef);
    };

    checkAllTextRevisions([&]()
    {
        Transaction tx("ModifyTextStyle", &doc);
        tx.start();
        tx.modify(propTs);
        DmTextStyleData d = propTs->getData();
        d.widthFactor = origWidthFactor + 0.5;
        propTs->setData(d);
        tx.commit();
    });
    checkAllTextRevisions([&]() { doc.undo(); });
    EXPECT_NEAR(propTs->getDataConstPtr()->widthFactor, origWidthFactor, kTol);
    checkAllTextRevisions([&]() { doc.redo(); });
    EXPECT_NEAR(propTs->getDataConstPtr()->widthFactor, origWidthFactor + 0.5, kTol);

    // 2. 修改 DimStyle -> 传播 -> Undo -> Redo
    const double origArrowSize = propDs->getDataConstRef().arrowSize();
    auto checkAllDimRevisions = [&](const std::function<void()>& act)
    {
        const auto rBlkDim = blkDim->revision();
        const auto rBlkLeader = blkLeader->revision();
        const auto rModelDim = modelDim->revision();
        const auto rModelLeader = modelLeader->revision();
        const auto rBlkRef = blkRef->revision();
        act();
        EXPECT_GT(blkDim->revision(), rBlkDim);
        EXPECT_GT(blkLeader->revision(), rBlkLeader);
        EXPECT_GT(modelDim->revision(), rModelDim);
        EXPECT_GT(modelLeader->revision(), rModelLeader);
        EXPECT_GT(blkRef->revision(), rBlkRef);
    };

    checkAllDimRevisions([&]()
    {
        Transaction tx("ModifyDimStyle", &doc);
        tx.start();
        tx.modify(propDs);
        propDs->getDataRef().setArrowSize(origArrowSize + 3.0);
        tx.commit();
    });
    checkAllDimRevisions([&]() { doc.undo(); });
    EXPECT_NEAR(propDs->getDataConstRef().arrowSize(), origArrowSize, kTol);
    checkAllDimRevisions([&]() { doc.redo(); });
    EXPECT_NEAR(propDs->getDataConstRef().arrowSize(), origArrowSize + 3.0, kTol);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(BlockEditUndoFixture, 多行文字就地编辑D4经HiddenSet隐藏且实际修改内容单步UndoRedo生效)
{
    DmDocument mdoc;
    mdoc.undoManager().setVerifyOverride(true);
    SelectionSet mselection{mdoc};
    GuiDocumentView docView(nullptr, Qt::WindowFlags(), &mdoc);
    docView.resize(800, 600);
    Preview mpreview{&mselection, &docView};
    Snapper msnapper{&mdoc, &docView};
    PanZoomTool mpan{&docView};
    SelectTool mselect{&mdoc, &mselection, &docView, &msnapper, &mpreview, &mpan};
    EditTool medit{&mdoc, &mselection, &docView, &msnapper, &mpreview, &mpan};
    ViewToolControl mcontrol{&docView};
    TestCommandHost mhost{mdoc, mselection, docView, mcontrol, mselect, &medit};
    ExclusiveCommandBus mbus{mhost};
    mcontrol.setNavigationTool(&mpan);
    mcontrol.setSelectionTool(&mselect);
    mhost.attach(mbus);

    DmTextStyle* style = mdoc.getTextStyleTable()->getActive();
    ASSERT_NE(style, nullptr);
    MTextData data(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 1.0, 20.0,
                   QStringLiteral("Hello"), style, 0.0);
    auto* mtext = new DmMText(nullptr, data);
    mtext->setDocument(&mdoc);
    mtext->update();
    ASSERT_TRUE(mdoc.modelSpace()->add_direct(mtext));
    mdoc.markSaved();

    auto startEdit = [&]() -> DrawMTextCommand*
    {
        auto cmd = CommandRegistry::instance().createCommand(
            QStringLiteral("ext.text.edit_mtext"),
            CommandContext{&mdoc, &docView, &mselection, mtext, GePoint3d(1.0, -1.0)});
        EXPECT_NE(cmd, nullptr);
        if (!cmd || !mbus.start(std::move(cmd)))
        {
            return nullptr;
        }
        return dynamic_cast<DrawMTextCommand*>(mbus.activeCommand());
    };

    auto pumpEvents = [&]()
    {
        for (int i = 0; i < 10 && mbus.hasActiveCommand(); ++i)
        {
            QCoreApplication::processEvents();
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    };

    auto hasPreviewWidgetChild = [&docView]()
    {
        for (QWidget* w : docView.findChildren<QWidget*>())
        {
            if (dynamic_cast<GuiPreviewWidget*>(w) != nullptr)
            {
                return true;
            }
        }
        return false;
    };

    // 1. 实际输入文本后取消：HiddenSet 隐藏原文字且 visible==true，取消后无脏无事务且原文不变
    DrawMTextCommand* cmd = startEdit();
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(cmd->getContext(), nullptr);
    EXPECT_TRUE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_TRUE(docView.isTextInputActive());
    EXPECT_TRUE(docView.hasBorrowedPreview());
    EXPECT_TRUE(docView.hasToolOverlays());
    EXPECT_FALSE(hasPreviewWidgetChild());
    EXPECT_FALSE(mdoc.undoManager().hasActiveTransaction());
    EXPECT_FALSE(mdoc.isModified());

    MTextEditor* editor = cmd->editor();
    ASSERT_NE(editor, nullptr);
    editor->insertTextAtCursor(QStringLiteral("CAD"));

    cmd->getContext()->emitEscPressed(false);
    pumpEvents();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(docView.isTextInputActive());
    EXPECT_FALSE(docView.hasBorrowedPreview());
    EXPECT_FALSE(docView.hasToolOverlays());
    EXPECT_FALSE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_EQ(mtext->getContent(), QStringLiteral("Hello"));
    EXPECT_FALSE(mdoc.isModified());
    EXPECT_FALSE(mdoc.canUndo());

    // 2. 实际输入文本后提交：单条 Modify MText 事务，Undo/Redo 往返准确
    cmd = startEdit();
    ASSERT_NE(cmd, nullptr);
    EXPECT_TRUE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_TRUE(docView.isTextInputActive());
    EXPECT_TRUE(docView.hasBorrowedPreview());
    EXPECT_TRUE(docView.hasToolOverlays());
    EXPECT_FALSE(hasPreviewWidgetChild());
    EXPECT_FALSE(mdoc.undoManager().hasActiveTransaction());

    editor = cmd->editor();
    ASSERT_NE(editor, nullptr);
    editor->insertTextAtCursor(QStringLiteral("CAD"));

    cmd->commitAndFinish();
    pumpEvents();
    EXPECT_FALSE(mbus.hasActiveCommand());
    EXPECT_FALSE(docView.isTextInputActive());
    EXPECT_FALSE(docView.hasBorrowedPreview());
    EXPECT_FALSE(docView.hasToolOverlays());
    EXPECT_FALSE(mhost.hidden()->isHidden(*mtext));
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_EQ(mdoc.undoManager().undoCount(), 1u);
    EXPECT_EQ(mdoc.undoManager().undoName(), "Modify MText");

    const QString editedContent = mtext->getContent();
    EXPECT_NE(editedContent, QStringLiteral("Hello"));
    EXPECT_TRUE(editedContent.contains(QStringLiteral("CAD")));

    mdoc.undo();
    EXPECT_EQ(mtext->getContent(), QStringLiteral("Hello"));
    EXPECT_TRUE(mtext->isVisible());

    mdoc.redo();
    EXPECT_EQ(mtext->getContent(), editedContent);
    EXPECT_TRUE(mtext->isVisible());
    EXPECT_EQ(mdoc.undoManager().verifyViolations(), 0u);
}
