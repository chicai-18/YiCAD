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

/// @file test_symbol_table_and_layout.cpp
/// @brief Model 架构重构 S7 专项测试：泛型符号表、统一空间块、NOD 字典与多布局体系

#include <gtest/gtest.h>

#include <unordered_set>
#include <vector>

#include <QTemporaryDir>

#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmChangeSet.h"
#include "DmDictionary.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmDocumentListener.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLayout.h"
#include "DmLine.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "EntityTable.h"
#include "FilterOcdIO.h"
#include "Transaction.h"

namespace
{
/// @brief 记录文档变更集与空间切换事件的监听者
struct SpaceAndChangeListener final : DmDocumentListener
{
    std::vector<DmChangeSet> changes;
    std::vector<DmBlock*> spaceChanges;

    void documentModified() override {}
    void redrawRequested() override {}
    void entitiesChanged(const DmChangeSet& cs) override { changes.push_back(cs); }
    void activeSpaceChanged(DmBlock* editingBlock) override { spaceChanges.push_back(editingBlock); }

    void clear()
    {
        changes.clear();
        spaceChanges.clear();
    }
};
} // namespace

TEST(SymbolTableAndLayout, 保留记录禁止删除与校验改名且按名索引随撤销同步)
{
    DmDocument doc;
    doc.undoManager().setVerifyOverride(true);

    // 1. 各表保留记录齐全且标记 isReserved()
    DmLayer* layer0 = doc.getLayerTable()->find(QStringLiteral("0"));
    DmLineType* ltByLayer = doc.getLineTypeTable()->getLineTypeByLayer();
    DmLineType* ltByBlock = doc.getLineTypeTable()->getLineTypeByBlock();
    DmLineType* ltCont = doc.getLineTypeTable()->getLineTypeContinuous();
    DmTextStyle* tsStd = doc.getTextStyleTable()->find(QStringLiteral("Standard"));
    DmDimensionStyle* dsIso = doc.getDimStyleTable()->find(QStringLiteral("ISO-25"));
    DmBlock* msBlk = doc.getBlockTable()->modelSpaceBlock();
    DmBlock* psBlk = doc.getBlockTable()->paperSpaceBlock();

    ASSERT_NE(layer0, nullptr);
    ASSERT_NE(ltByLayer, nullptr);
    ASSERT_NE(ltByBlock, nullptr);
    ASSERT_NE(ltCont, nullptr);
    ASSERT_NE(tsStd, nullptr);
    ASSERT_NE(dsIso, nullptr);
    ASSERT_NE(msBlk, nullptr);
    ASSERT_NE(psBlk, nullptr);

    EXPECT_TRUE(layer0->isReserved());
    EXPECT_TRUE(ltByLayer->isReserved());
    EXPECT_TRUE(ltByBlock->isReserved());
    EXPECT_TRUE(ltCont->isReserved());
    EXPECT_TRUE(tsStd->isReserved());
    EXPECT_TRUE(dsIso->isReserved());
    EXPECT_TRUE(msBlk->isReserved());
    EXPECT_TRUE(psBlk->isReserved());

    // 保留记录拒绝 remove / remove_direct / setNameValidated
    EXPECT_FALSE(doc.getLayerTable()->remove_direct(layer0));
    EXPECT_FALSE(doc.getLineTypeTable()->remove_direct(ltByLayer));
    EXPECT_FALSE(doc.getLineTypeTable()->remove_direct(ltByBlock));
    EXPECT_FALSE(doc.getLineTypeTable()->remove_direct(ltCont));
    EXPECT_FALSE(doc.getTextStyleTable()->remove_direct(tsStd));
    EXPECT_FALSE(doc.getDimStyleTable()->remove_direct(dsIso));
    EXPECT_FALSE(doc.getBlockTable()->remove_direct(msBlk));
    EXPECT_FALSE(doc.getBlockTable()->remove_direct(psBlk));

    EXPECT_FALSE(layer0->setNameValidated(QStringLiteral("Renamed0")));
    EXPECT_FALSE(tsStd->setNameValidated(QStringLiteral("RenamedStd")));
    EXPECT_FALSE(dsIso->setNameValidated(QStringLiteral("RenamedIso")));
    EXPECT_FALSE(msBlk->setNameValidated(QStringLiteral("RenamedMS")));
    EXPECT_EQ(layer0->getName(), QStringLiteral("0"));

    // 事务内 remove 保留记录同样被拦截
    {
        Transaction tx("TryRemoveReserved", &doc);
        tx.start();
        doc.getLayerTable()->remove(layer0);
        doc.getLineTypeTable()->remove(ltCont);
        doc.getTextStyleTable()->remove(tsStd);
        doc.getDimStyleTable()->remove(dsIso);
        doc.getBlockTable()->remove(msBlk);
        doc.getBlockTable()->remove(psBlk);
        tx.commit();
    }
    EXPECT_FALSE(layer0->isErased());
    EXPECT_FALSE(ltCont->isErased());
    EXPECT_FALSE(tsStd->isErased());
    EXPECT_FALSE(dsIso->isErased());
    EXPECT_FALSE(msBlk->isErased());
    EXPECT_FALSE(psBlk->isErased());

    // 2. 普通记录校验改名（拒绝空名与重名），合法改名与 Undo/Redo 同步按名索引
    auto* l1 = new DmLayer(QStringLiteral("Walls"));
    auto* l2 = new DmLayer(QStringLiteral("Doors"));
    {
        Transaction tx("AddLayers", &doc);
        tx.start();
        ASSERT_TRUE(doc.getLayerTable()->add(l1));
        ASSERT_TRUE(doc.getLayerTable()->add(l2));
        tx.commit();
    }
    EXPECT_FALSE(l1->setNameValidated(QStringLiteral("")));
    EXPECT_FALSE(l1->setNameValidated(QStringLiteral("   ")));
    EXPECT_FALSE(l1->setNameValidated(QStringLiteral("Doors")));
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("Walls")), l1);

    {
        Transaction tx("RenameLayer", &doc);
        tx.start();
        doc.getLayerTable()->startModify(l1);
        ASSERT_TRUE(l1->setNameValidated(QStringLiteral("ExtWalls")));
        tx.commit();
    }
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("Walls")), nullptr);
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("ExtWalls")), l1);

    ASSERT_TRUE(doc.undoManager().undo());
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("Walls")), l1);
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("ExtWalls")), nullptr);

    ASSERT_TRUE(doc.undoManager().redo());
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("Walls")), nullptr);
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("ExtWalls")), l1);

    // 克隆保留记录产生的新对象不继承保留标记
    std::unique_ptr<DmLayer> cloned0(layer0->clone());
    EXPECT_FALSE(cloned0->isReserved());

    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST(SymbolTableAndLayout, 空间块统一建模与forEachEntityTable不重不漏)
{
    DmDocument doc;
    doc.undoManager().setVerifyOverride(true);

    DmBlock* ms = doc.getBlockTable()->find(DmBlockTable::kModelSpaceName);
    DmBlock* ps = doc.getBlockTable()->find(DmBlockTable::kPaperSpaceName);
    ASSERT_NE(ms, nullptr);
    ASSERT_NE(ps, nullptr);
    EXPECT_EQ(ms, doc.getBlockTable()->modelSpaceBlock());
    EXPECT_EQ(ps, doc.getBlockTable()->paperSpaceBlock());
    EXPECT_TRUE(ms->isModelSpace());
    EXPECT_FALSE(ms->isPaperSpace());
    EXPECT_TRUE(ms->isSpaceBlock());
    EXPECT_TRUE(ps->isPaperSpace());
    EXPECT_FALSE(ps->isModelSpace());
    EXPECT_TRUE(ps->isSpaceBlock());
    EXPECT_FALSE(ms->isVisibleInBlockList());
    EXPECT_FALSE(ps->isVisibleInBlockList());

    EXPECT_EQ(doc.modelSpace(), &ms->getEntityTable());
    EXPECT_EQ(doc.paperSpace(), &ps->getEntityTable());

    // 空间块拒绝重命名与进入块编辑会话
    EXPECT_FALSE(doc.getBlockTable()->rename(ms, QStringLiteral("MyModel")));
    EXPECT_FALSE(doc.getBlockTable()->rename(ps, QStringLiteral("MyPaper")));
    EXPECT_FALSE(doc.beginBlockEdit(ms));
    EXPECT_FALSE(doc.beginBlockEdit(ps));

    // forEachEntityTable 精确遍历每个空间与普通块一次且不重复
    DmBlock* userBlock = new DmBlock(&doc, DmBlockData(QStringLiteral("UserBlk"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(userBlock);

    std::unordered_set<const EntityTable*> seen;
    unsigned int visitCount = 0;
    doc.forEachEntityTable([&](const EntityTable& table)
    {
        EXPECT_TRUE(seen.insert(&table).second) << "实体表被重复遍历";
        ++visitCount;
    });
    EXPECT_EQ(visitCount, doc.getBlockTable()->count());
    EXPECT_TRUE(seen.count(doc.modelSpace()) == 1u);
    EXPECT_TRUE(seen.count(doc.paperSpace()) == 1u);
    EXPECT_TRUE(seen.count(&userBlock->getEntityTable()) == 1u);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST(SymbolTableAndLayout, 命名字典NOD与子字典支持完整UndoRedoRollback与GC)
{
    DmDocument doc;
    doc.undoManager().setVerifyOverride(true);

    DmDictionary* nod = doc.namedObjectsDictionary();
    DmDictionary* layoutDict = doc.layoutDictionary();
    ASSERT_NE(nod, nullptr);
    ASSERT_NE(layoutDict, nullptr);
    EXPECT_TRUE(nod->isReserved());
    EXPECT_TRUE(layoutDict->isReserved());
    EXPECT_EQ(nod->getObjectAt<DmDictionary>(DmDictionary::kAcadLayoutKey), layoutDict);
    EXPECT_EQ(layoutDict->ownerDictionaryId(), nod->getId());

    // 保留字典不可删除
    EXPECT_FALSE(doc.getDictionaryTable()->remove_direct(nod));
    EXPECT_FALSE(doc.getDictionaryTable()->remove_direct(layoutDict));

    // 事务内新增自定义子字典、写入键值与 XData
    auto* customDict = new DmDictionary();
    customDict->setDocument(&doc);
    customDict->setOwnerDictionaryId(nod->getId());
    DmObjectId customDictId;
    auto* targetLayer = doc.getLayerTable()->find(QStringLiteral("0"));
    ASSERT_NE(targetLayer, nullptr);
    {
        Transaction tx("AddCustomDict", &doc);
        tx.start();
        ASSERT_TRUE(doc.getDictionaryTable()->add(customDict));
        customDictId = customDict->getId();
        doc.getDictionaryTable()->startModify(nod);
        ASSERT_TRUE(nod->setAt(QStringLiteral("APP_CONFIG"), customDictId));
        customDict->setAt(QStringLiteral("DEFAULT_LAYER"), targetLayer->getId());
        customDict->setUserDefVar(QStringLiteral("author"), QStringLiteral("yicad"));
        tx.commit();
    }
    EXPECT_EQ(nod->getObjectAt<DmDictionary>(QStringLiteral("APP_CONFIG")), customDict);
    EXPECT_EQ(customDict->getAt(QStringLiteral("DEFAULT_LAYER")), targetLayer->getId());
    EXPECT_EQ(customDict->getUserDefVar(QStringLiteral("author")), QStringLiteral("yicad"));

    // Undo / Redo 完整对称
    ASSERT_TRUE(doc.undoManager().undo());
    EXPECT_FALSE(nod->contains(QStringLiteral("APP_CONFIG")));
    EXPECT_TRUE(customDict->isErased());

    ASSERT_TRUE(doc.undoManager().redo());
    EXPECT_EQ(nod->getObjectAt<DmDictionary>(QStringLiteral("APP_CONFIG")), customDict);
    EXPECT_FALSE(customDict->isErased());
    EXPECT_EQ(customDict->getUserDefVar(QStringLiteral("author")), QStringLiteral("yicad"));

    // Rollback 销毁事务内新建字典（GC 路径）
    auto* rolledBackDict = new DmDictionary();
    rolledBackDict->setDocument(&doc);
    DmObjectId rolledBackId;
    {
        Transaction tx("RollbackDict", &doc);
        tx.start();
        ASSERT_TRUE(doc.getDictionaryTable()->add(rolledBackDict));
        rolledBackId = rolledBackDict->getId();
        tx.rollback();
    }
    EXPECT_EQ(doc.findObject(rolledBackId), nullptr);

    // 键值修改与删除 Undo / Redo
    {
        Transaction tx("ModifyCustomDict", &doc);
        tx.start();
        doc.getDictionaryTable()->startModify(customDict);
        EXPECT_TRUE(customDict->remove(QStringLiteral("DEFAULT_LAYER")));
        EXPECT_TRUE(customDict->setAt(QStringLiteral("EXTRA"), nod->getId()));
        tx.commit();
    }
    EXPECT_FALSE(customDict->contains(QStringLiteral("DEFAULT_LAYER")));
    EXPECT_EQ(customDict->getAt(QStringLiteral("EXTRA")), nod->getId());

    ASSERT_TRUE(doc.undoManager().undo());
    EXPECT_EQ(customDict->getAt(QStringLiteral("DEFAULT_LAYER")), targetLayer->getId());
    EXPECT_FALSE(customDict->contains(QStringLiteral("EXTRA")));

    ASSERT_TRUE(doc.undoManager().redo());
    EXPECT_FALSE(customDict->contains(QStringLiteral("DEFAULT_LAYER")));
    EXPECT_EQ(customDict->getAt(QStringLiteral("EXTRA")), nod->getId());

    // Redo GC：撤销后再开启新事务丢弃 Redo 栈，临时字典应被物理销毁
    auto* gcDict = new DmDictionary();
    gcDict->setDocument(&doc);
    DmObjectId gcDictId;
    {
        Transaction tx("AddGcDict", &doc);
        tx.start();
        ASSERT_TRUE(doc.getDictionaryTable()->add(gcDict));
        gcDictId = gcDict->getId();
        tx.commit();
    }
    ASSERT_TRUE(doc.undoManager().undo());
    ASSERT_NE(doc.findObject(gcDictId), nullptr);
    {
        Transaction tx("OverwriteRedo", &doc);
        tx.start();
        doc.getDictionaryTable()->startModify(customDict);
        customDict->setUserDefVar(QStringLiteral("author"), QStringLiteral("updated"));
        tx.commit();
    }
    EXPECT_EQ(doc.findObject(gcDictId), nullptr);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST(SymbolTableAndLayout, 布局全生命周期与空间路由及UndoRedo往返)
{
    DmDocument doc;
    doc.undoManager().setVerifyOverride(true);
    SpaceAndChangeListener listener;
    doc.addListener(&listener);

    // 1. 默认 Model 与 Layout1 校验
    DmLayout* modelLayout = doc.findLayout(DmLayout::kModelLayoutName);
    DmLayout* layout1 = doc.findLayout(DmLayout::kDefaultPaperLayoutName);
    ASSERT_NE(modelLayout, nullptr);
    ASSERT_NE(layout1, nullptr);
    EXPECT_TRUE(modelLayout->isModelLayout());
    EXPECT_TRUE(layout1->isPaperLayout());
    EXPECT_TRUE(modelLayout->isReserved());
    EXPECT_TRUE(layout1->isReserved());
    EXPECT_EQ(doc.activeLayout(), modelLayout);
    EXPECT_EQ(modelLayout->block(), doc.getBlockTable()->modelSpaceBlock());
    EXPECT_EQ(layout1->block(), doc.getBlockTable()->paperSpaceBlock());
    EXPECT_EQ(doc.layoutDictionary()->getObjectAt<DmLayout>(DmLayout::kModelLayoutName), modelLayout);
    EXPECT_EQ(doc.layoutDictionary()->getObjectAt<DmLayout>(DmLayout::kDefaultPaperLayoutName), layout1);

    // 保留布局禁止删除，Model 禁止重命名
    EXPECT_FALSE(doc.removeLayout(DmLayout::kModelLayoutName));
    EXPECT_FALSE(doc.removeLayout(DmLayout::kDefaultPaperLayoutName));
    EXPECT_FALSE(doc.renameLayout(DmLayout::kModelLayoutName, QStringLiteral("ModelX")));

    // 2. 创建新布局 Layout2 -> 自动生成 *Paper_Space0 并双向绑定
    DmLayout* layout2 = doc.createLayout(QStringLiteral("Layout2"));
    ASSERT_NE(layout2, nullptr);
    DmBlock* ps0 = doc.getBlockTable()->find(QStringLiteral("*Paper_Space0"));
    ASSERT_NE(ps0, nullptr);
    EXPECT_TRUE(ps0->isPaperSpace());
    EXPECT_EQ(layout2->block(), ps0);
    EXPECT_EQ(ps0->layoutId().get(), layout2);
    EXPECT_EQ(doc.layoutDictionary()->getObjectAt<DmLayout>(QStringLiteral("Layout2")), layout2);
    // 外部直接删除用户布局空间块也应被拒绝
    EXPECT_FALSE(doc.getBlockTable()->remove_direct(ps0));

    // 3. 切换激活布局并写入实体：实体必须落在 *Paper_Space0 而非 *Model_Space
    listener.clear();
    ASSERT_TRUE(doc.setActiveLayout(QStringLiteral("Layout2")));
    EXPECT_EQ(doc.activeLayout(), layout2);
    EXPECT_EQ(doc.activeSpace(), &ps0->getEntityTable());
    ASSERT_FALSE(listener.spaceChanges.empty());

    auto* paperLine = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    paperLine->setDocument(&doc);
    {
        Transaction tx("AddPaperLine", &doc);
        tx.start();
        doc.activeSpace()->add(paperLine);
        tx.commit();
    }
    EXPECT_EQ(doc.modelSpace()->count(), 0);
    EXPECT_EQ(ps0->getEntityTable().count(), 1);
    EXPECT_TRUE(doc.layouts().size() == 3u);
    EXPECT_EQ(doc.layouts()[2], layout2);

    // 4. 重命名布局 Layout2 -> PlanSheet（同步字典键）
    ASSERT_TRUE(doc.renameLayout(QStringLiteral("Layout2"), QStringLiteral("PlanSheet")));
    EXPECT_EQ(doc.findLayout(QStringLiteral("Layout2")), nullptr);
    EXPECT_EQ(doc.findLayout(QStringLiteral("PlanSheet")), layout2);
    EXPECT_FALSE(doc.layoutDictionary()->contains(QStringLiteral("Layout2")));
    EXPECT_EQ(doc.layoutDictionary()->getObjectAt<DmLayout>(QStringLiteral("PlanSheet")), layout2);

    // 5. 删除当前激活的用户布局 -> 自动切回 Model 并软删布局与 *Paper_Space0
    ASSERT_TRUE(doc.removeLayout(QStringLiteral("PlanSheet")));
    EXPECT_EQ(doc.activeLayout(), modelLayout);
    EXPECT_EQ(doc.activeSpace(), doc.modelSpace());
    EXPECT_EQ(doc.findLayout(QStringLiteral("PlanSheet")), nullptr);
    EXPECT_TRUE(layout2->isErased());
    EXPECT_TRUE(ps0->isErased());
    EXPECT_FALSE(doc.layoutDictionary()->contains(QStringLiteral("PlanSheet")));

    // 6. 逆序 Undo 验证完整恢复（删除 -> 重命名 -> 加线 -> 切布局 -> 创建布局）
    ASSERT_TRUE(doc.undoManager().undo()); // Undo RemoveLayout
    EXPECT_EQ(doc.activeLayout(), layout2);
    EXPECT_FALSE(layout2->isErased());
    EXPECT_FALSE(ps0->isErased());
    EXPECT_EQ(doc.findLayout(QStringLiteral("PlanSheet")), layout2);

    ASSERT_TRUE(doc.undoManager().undo()); // Undo RenameLayout
    EXPECT_EQ(doc.findLayout(QStringLiteral("Layout2")), layout2);
    EXPECT_EQ(doc.layoutDictionary()->getObjectAt<DmLayout>(QStringLiteral("Layout2")), layout2);

    ASSERT_TRUE(doc.undoManager().undo()); // Undo AddPaperLine
    EXPECT_EQ(ps0->getEntityTable().count(), 0);

    ASSERT_TRUE(doc.undoManager().undo()); // Undo SwitchLayout
    EXPECT_EQ(doc.activeLayout(), modelLayout);

    ASSERT_TRUE(doc.undoManager().undo()); // Undo CreateLayout
    EXPECT_EQ(doc.findLayout(QStringLiteral("Layout2")), nullptr);
    EXPECT_TRUE(ps0->isErased());

    // Redo CreateLayout 恢复
    ASSERT_TRUE(doc.undoManager().redo());
    EXPECT_EQ(doc.findLayout(QStringLiteral("Layout2")), layout2);
    EXPECT_FALSE(ps0->isErased());

    doc.removeListener(&listener);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST(SymbolTableAndLayout, 图纸空间下块编辑退出回到原布局且依赖传播覆盖图纸空间)
{
    DmDocument doc;
    doc.undoManager().setVerifyOverride(true);
    SpaceAndChangeListener listener;
    doc.addListener(&listener);

    // 切到 Layout1
    DmLayout* layout1 = doc.findLayout(DmLayout::kDefaultPaperLayoutName);
    ASSERT_NE(layout1, nullptr);
    ASSERT_TRUE(doc.setActiveLayout(layout1));
    EXPECT_EQ(doc.activeSpace(), doc.paperSpace());

    // 创建普通块并在模型空间与图纸空间各放一个块参照
    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("TitleBlk"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* blkLine = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0));
    blkLine->setDocument(&doc);
    blk->getEntityTable().add_direct(blkLine);
    doc.getBlockTable()->add_direct(blk);

    auto* modelRef = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("TitleBlk"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0),
                             0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable()));
    modelRef->setDocument(&doc);
    doc.modelSpace()->add_direct(modelRef);

    auto* paperRef = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("TitleBlk"), GePoint3d(10.0, 10.0, 0.0), GeVector3d(1.0, 1.0, 1.0),
                             0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable()));
    paperRef->setDocument(&doc);
    doc.paperSpace()->add_direct(paperRef);

    const std::uint64_t modelRefRevBefore = modelRef->revision();
    const std::uint64_t paperRefRevBefore = paperRef->revision();

    // 在 Layout1 下进入并提交块编辑，退出后 activeSpace 必须仍为 Layout1
    ASSERT_TRUE(doc.beginBlockEdit(blk));
    EXPECT_EQ(doc.activeSpace(), &blk->getEntityTable());
    {
        Transaction tx("EditBlk", &doc);
        tx.start();
        blk->getEntityTable().startModify(blkLine);
        blkLine->setEndpoint(GePoint3d(20.0, 0.0, 0.0));
        tx.commit();
    }
    ASSERT_TRUE(doc.commitBlockEdit());
    EXPECT_EQ(doc.activeLayout(), layout1);
    EXPECT_EQ(doc.activeSpace(), doc.paperSpace());
    EXPECT_GT(modelRef->revision(), modelRefRevBefore);
    EXPECT_GT(paperRef->revision(), paperRefRevBefore);

    // 在空间块内新增实体不应把空间块放进 DmChangeSet::blocks
    doc.flushChanges();
    listener.clear();
    auto* extraPaperLine = new DmLine(nullptr, GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0));
    extraPaperLine->setDocument(&doc);
    ASSERT_TRUE(doc.paperSpace()->add_direct(extraPaperLine));
    doc.flushChanges();
    ASSERT_EQ(listener.changes.size(), 1u);
    EXPECT_TRUE(listener.changes[0].blocks.empty());
    ASSERT_EQ(listener.changes[0].entities.size(), 1u);
    EXPECT_EQ(listener.changes[0].entities[0].ownerBlock, doc.getBlockTable()->paperSpaceBlock());

    doc.removeListener(&listener);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST(SymbolTableAndLayout, 导入导出不重复创建空间块并重置额外布局与字典)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("s7_roundtrip.ycd"));

    DmDocument source;
    auto* line = new DmLine(nullptr, GePoint3d(1.0, 2.0, 0.0), GePoint3d(3.0, 4.0, 0.0));
    line->setDocument(&source);
    ASSERT_TRUE(source.modelSpace()->add_direct(line));
    FilterOcdIO exporter;
    ASSERT_TRUE(exporter.fileExport(source, filePath, FilterOcdIO::kExportFormat));

    DmDocument target;
    DmLayout* extraLayout = target.createLayout(QStringLiteral("TempSheet"));
    ASSERT_NE(extraLayout, nullptr);
    const DmObjectId extraLayoutId = extraLayout->getId();
    auto* customDict = new DmDictionary();
    customDict->setDocument(&target);
    target.getDictionaryTable()->add_direct(customDict);
    const DmObjectId customDictId = customDict->getId();
    target.namedObjectsDictionary()->setAt(QStringLiteral("CUSTOM"), customDictId);

    FilterOcdIO importer;
    ASSERT_TRUE(importer.fileImport(target, filePath));

    EXPECT_EQ(target.modelSpace()->count(), 1);
    EXPECT_NE(target.getBlockTable()->modelSpaceBlock(), nullptr);
    EXPECT_NE(target.getBlockTable()->paperSpaceBlock(), nullptr);
    EXPECT_EQ(target.findObject(extraLayoutId), nullptr);
    EXPECT_EQ(target.findObject(customDictId), nullptr);
    EXPECT_EQ(target.findLayout(QStringLiteral("TempSheet")), nullptr);
    EXPECT_FALSE(target.namedObjectsDictionary()->contains(QStringLiteral("CUSTOM")));
    EXPECT_NE(target.namedObjectsDictionary()->getObjectAt<DmDictionary>(DmDictionary::kAcadLayoutKey), nullptr);
    EXPECT_EQ(target.layouts().size(), 2u);
    EXPECT_EQ(target.activeLayout(), target.findLayout(DmLayout::kModelLayoutName));

    // 确保块表中仅各有一份 *Model_Space 与 *Paper_Space
    int modelSpaceCount = 0;
    int paperSpaceCount = 0;
    for (DmBlock* blk : *target.getBlockTable())
    {
        if (blk && blk->isModelSpace())
        {
            ++modelSpaceCount;
        }
        if (blk && blk->isPaperSpace())
        {
            ++paperSpaceCount;
        }
    }
    EXPECT_EQ(modelSpaceCount, 1);
    EXPECT_EQ(paperSpaceCount, 1);
}
