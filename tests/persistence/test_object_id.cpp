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

/// @file test_object_id.cpp
/// @brief AutoCAD 双层 ID 体系（DmHandle / DmObjectStub / DmObjectId / DmTypedId / DmHandleTable）单元测试

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <limits>
#include <set>
#include <sstream>
#include <thread>
#include <type_traits>
#include <unordered_set>
#include <vector>

#include "DmAttribute.h"
#include "DmAttributeDefinition.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmDimLinear.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmHandle.h"
#include "DmHandleTable.h"
#include "OcdBinaryFiler.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmMText.h"
#include "DmObjectId.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "EntityTable.h"
#include "Stream.h"
#include "Transaction.h"

namespace
{
/// @brief 静态契约检查：大小、平凡拷贝、非多态与编译期强类型隔离
static_assert(sizeof(DmHandle) == 8);
static_assert(std::is_trivially_copyable_v<DmHandle>);
static_assert(!std::is_polymorphic_v<DmHandle>);

static_assert(sizeof(DmObjectId) == sizeof(void*));
static_assert(std::is_trivially_copyable_v<DmObjectId>);
static_assert(!std::is_polymorphic_v<DmObjectId>);

static_assert(sizeof(DmTypedId<DmLayer>) == sizeof(void*));
static_assert(std::is_trivially_copyable_v<DmTypedId<DmLayer>>);
static_assert(!std::is_polymorphic_v<DmTypedId<DmLayer>>);
static_assert(!std::is_convertible_v<DmTypedId<DmBlock>, DmTypedId<DmLayer>>);
}  // namespace

TEST(ObjectIdTest, 句柄十六进制格式化与严格解析)
{
    EXPECT_TRUE(DmHandle{}.isNull());
    EXPECT_FALSE(DmHandle{}.isValid());
    EXPECT_EQ(DmHandle{}.toHexString(), "0");

    const DmHandle h1{0x1A2B3CULL};
    EXPECT_FALSE(h1.isNull());
    EXPECT_TRUE(h1.isValid());
    EXPECT_EQ(h1.toHexString(), "1A2B3C");
    EXPECT_EQ(DmHandle::fromHexString("1A2B3C"), h1);
    EXPECT_EQ(DmHandle::fromHexString("1a2b3c"), h1);

    const DmHandle hMax{std::numeric_limits<std::uint64_t>::max()};
    EXPECT_EQ(hMax.toHexString(), "FFFFFFFFFFFFFFFF");
    EXPECT_EQ(DmHandle::fromHexString("FFFFFFFFFFFFFFFF"), hMax);

    // 空串、非法字符、前缀、溢出均返回空句柄
    EXPECT_TRUE(DmHandle::fromHexString("").isNull());
    EXPECT_TRUE(DmHandle::fromHexString("0x1A").isNull());
    EXPECT_TRUE(DmHandle::fromHexString("12G4").isNull());
    EXPECT_TRUE(DmHandle::fromHexString(" 1A").isNull());
    EXPECT_TRUE(DmHandle::fromHexString("10000000000000000").isNull());
}

TEST(ObjectIdTest, 句柄单调递增分配且跨表唯一)
{
    DmDocument doc;
    std::unordered_set<DmHandle> handles;
    std::uint64_t prevHandle = 0;

    for (int i = 0; i < 32; ++i)
    {
        auto* line = new DmLine(nullptr, GePoint3d(0.0, i, 0.0), GePoint3d(10.0, i, 0.0));
        line->setDocument(&doc);
        ASSERT_TRUE(doc.modelSpace()->add_direct(line));
        const DmHandle h = line->getId().handle();
        ASSERT_TRUE(h.isValid());
        EXPECT_GT(h.value, prevHandle);
        EXPECT_TRUE(handles.insert(h).second);
        prevHandle = h.value;
    }

    auto* layer = new DmLayer(QStringLiteral("MonoLayer"));
    layer->setDocument(&doc);
    ASSERT_TRUE(doc.getLayerTable()->add_direct(layer));
    EXPECT_GT(layer->getId().handle().value, prevHandle);
    EXPECT_TRUE(handles.insert(layer->getId().handle()).second);
    prevHandle = layer->getId().handle().value;

    auto* block = new DmBlock(&doc, DmBlockData(QStringLiteral("MonoBlock"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(block);
    EXPECT_GT(block->getId().handle().value, prevHandle);
    EXPECT_TRUE(handles.insert(block->getId().handle()).second);
}

TEST(ObjectIdTest, 前向引用预建Stub后绑定自动生效并推进nextHandle)
{
    DmDocument doc;
    const DmHandle forwardHandle{0x10000ULL};
    const DmObjectId preId = doc.handleTable().getOrCreateStub(&doc, forwardHandle);

    EXPECT_FALSE(preId.isNull());
    EXPECT_FALSE(preId.isValid());
    EXPECT_TRUE(preId.isErased());
    EXPECT_EQ(preId.handle(), forwardHandle);
    EXPECT_EQ(preId.document(), &doc);
    EXPECT_EQ(preId.resolve(), nullptr);
    EXPECT_GT(doc.handleTable().nextHandleValue(), forwardHandle.value);

    // 重复预建返回完全相同的 Stub
    EXPECT_EQ(doc.handleTable().getOrCreateStub(&doc, forwardHandle), preId);

    // 目标对象加载后绑定同一句柄，旧 preId 自动生效
    auto* line = new DmLine(nullptr, GePoint3d(1.0, 2.0, 0.0), GePoint3d(3.0, 4.0, 0.0));
    line->setDocument(&doc);
    const DmObjectId boundId = doc.handleTable().bindHandle(&doc, forwardHandle, line);
    EXPECT_EQ(boundId, preId);
    EXPECT_EQ(line->getId(), preId);
    EXPECT_TRUE(preId.isValid());
    EXPECT_FALSE(preId.isErased());
    EXPECT_EQ(preId.resolve<DmLine>(), line);
    EXPECT_TRUE(doc.modelSpace()->add_direct(line));
    EXPECT_EQ(doc.findObject(forwardHandle), line);
}

TEST(ObjectIdTest, 逻辑删除与物理销毁语义及防ABA复活)
{
    DmDocument doc;
    auto* line = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0));
    line->setDocument(&doc);
    ASSERT_TRUE(doc.modelSpace()->add_direct(line));
    const DmObjectId id = line->getId();
    const DmHandle handle = id.handle();
    const DmTypedId<DmLine> typedId(id);

    // 逻辑删除：resolve() 返回 nullptr，resolveIncludingErased() 与 findObject() 仍可取到
    doc.modelSpace()->setObjectErased(line, true);
    EXPECT_TRUE(id.isValid());
    EXPECT_TRUE(id.isErased());
    EXPECT_EQ(id.resolve(), nullptr);
    EXPECT_EQ(id.resolveIncludingErased(), line);
    EXPECT_EQ(typedId.get(), nullptr);
    EXPECT_EQ(typedId.getIncludingErased(), line);
    EXPECT_EQ(doc.findObject(id), line);

    // 物理销毁：Stub 保留但 object 置空且从 m_byHandle 移出
    doc.modelSpace()->remove_direct(line);
    EXPECT_FALSE(id.isNull());
    EXPECT_FALSE(id.isValid());
    EXPECT_TRUE(id.isErased());
    EXPECT_EQ(id.handle(), handle);
    EXPECT_EQ(id.document(), &doc);
    EXPECT_EQ(id.resolve(), nullptr);
    EXPECT_EQ(id.resolveIncludingErased(), nullptr);
    EXPECT_EQ(doc.findObject(id), nullptr);
    EXPECT_EQ(doc.findObject(handle), nullptr);

    // 复用同号句柄绑定新对象时必须生成新 Stub，旧 ID 不得复活（无 ABA）
    auto* replacement = new DmLine(nullptr, GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0));
    replacement->setDocument(&doc);
    const DmObjectId newId = doc.handleTable().bindHandle(&doc, handle, replacement);
    EXPECT_EQ(newId.handle(), handle);
    EXPECT_NE(newId, id);
    EXPECT_FALSE(id.isValid());
    EXPECT_EQ(id.resolve(), nullptr);
    EXPECT_EQ(newId.resolve<DmLine>(), replacement);
    ASSERT_TRUE(doc.modelSpace()->add_direct(replacement));
}

TEST(ObjectIdTest, 句柄冲突保护不覆写活对象Stub)
{
    DmDocument doc;
    auto* existing = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0));
    existing->setDocument(&doc);
    ASSERT_TRUE(doc.modelSpace()->add_direct(existing));
    const DmObjectId existingId = existing->getId();
    const DmHandle existingHandle = existingId.handle();

    auto* newcomer = new DmLine(nullptr, GePoint3d(2.0, 0.0, 0.0), GePoint3d(3.0, 0.0, 0.0));
    newcomer->setDocument(&doc);
    const DmObjectId newcomerId = doc.handleTable().bindHandle(&doc, existingHandle, newcomer);

    EXPECT_NE(newcomerId, existingId);
    EXPECT_NE(newcomerId.handle(), existingHandle);
    EXPECT_EQ(existingId.resolve<DmLine>(), existing);
    EXPECT_EQ(newcomerId.resolve<DmLine>(), newcomer);
    ASSERT_TRUE(doc.modelSpace()->add_direct(newcomer));
}

TEST(ObjectIdTest, 跨文档隔离与强类型解析检查)
{
    DmDocument docA;
    DmDocument docB;

    auto* lineA = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0));
    lineA->setDocument(&docA);
    const DmHandle sharedHandle{0x4200ULL};
    const DmObjectId idA = docA.handleTable().bindHandle(&docA, sharedHandle, lineA);
    ASSERT_TRUE(docA.modelSpace()->add_direct(lineA));

    auto* lineB = new DmLine(nullptr, GePoint3d(2.0, 2.0, 0.0), GePoint3d(3.0, 3.0, 0.0));
    lineB->setDocument(&docB);
    const DmObjectId idB = docB.handleTable().bindHandle(&docB, sharedHandle, lineB);
    ASSERT_TRUE(docB.modelSpace()->add_direct(lineB));

    EXPECT_EQ(idA.handle(), idB.handle());
    EXPECT_NE(idA, idB);
    EXPECT_EQ(docA.findObject(idB), nullptr);
    EXPECT_EQ(docB.findObject(idA), nullptr);
    EXPECT_EQ(docA.findObject(sharedHandle), lineA);
    EXPECT_EQ(docB.findObject(sharedHandle), lineB);

    // 强类型解析：正确类型命中，错误类型返回 nullptr
    EXPECT_EQ(DmTypedId<DmLine>(idA).get(), lineA);
    EXPECT_EQ(DmTypedId<DmLayer>(idA).get(), nullptr);

    // std::set / std::unordered_set 可正常工作
    std::set<DmObjectId> ordered{idA, idB, idA};
    EXPECT_EQ(ordered.size(), 2u);
    std::unordered_set<DmObjectId> hashed{idA, idB, idA};
    EXPECT_EQ(hashed.size(), 2u);
}

TEST(ObjectIdTest, 对象基类二进制流按64位句柄往返)
{
    DmDocument srcDoc;
    auto* srcLine = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 5.0, 0.0));
    srcLine->setDocument(&srcDoc);
    ASSERT_TRUE(srcDoc.modelSpace()->add_direct(srcLine));
    const DmHandle srcHandle = srcLine->getId().handle();
    ASSERT_TRUE(srcHandle.isValid());

    std::stringstream buffer(std::ios::in | std::ios::out | std::ios::binary);
    OcdBinaryFiler::writeObjectRecord(buffer, *srcLine);
    buffer.seekg(0, std::ios::beg);

    DmDocument dstDoc;
    auto* dstLine = new DmLine();
    dstLine->setDocument(&dstDoc);
    OcdObjectRecord rec;
    ASSERT_TRUE(OcdBinaryFiler::readRawObjectRecord(buffer, rec));
    EXPECT_EQ(rec.handle, srcHandle.value);
    EXPECT_EQ(rec.typeName, "DmLine");
    {
        OcdBinaryFiler payloadFiler(rec.payload, &dstDoc, rec.classVersion, OcdBinaryFiler::kFormatVersion, false);
        dstLine->filerIn(payloadFiler);
        EXPECT_TRUE(payloadFiler.atEnd());
    }
    dstDoc.handleTable().bindHandle(&dstDoc, DmHandle{rec.handle}, dstLine);
    EXPECT_EQ(dstLine->getId().handle(), srcHandle);
    EXPECT_NE(dstLine->getId(), srcLine->getId());
    EXPECT_EQ(dstDoc.findObject(srcHandle), dstLine);
    ASSERT_TRUE(dstDoc.modelSpace()->add_direct(dstLine));
}

TEST(ObjectIdTest, 句柄池万级扩容Stub地址稳定)
{
    DmDocument doc;
    constexpr std::size_t kCount = 20000;
    std::vector<DmObjectId> ids;
    std::vector<DmHandle> handles;
    std::vector<DmLine> objects(kCount);
    ids.reserve(kCount);
    handles.reserve(kCount);

    for (std::size_t i = 0; i < kCount; ++i)
    {
        DmObjectId id;
        if ((i % 3) == 0)
        {
            const DmHandle fwd{1000000ULL + i};
            const DmObjectId pre = doc.handleTable().getOrCreateStub(&doc, fwd);
            id = doc.handleTable().bindHandle(&doc, fwd, &objects[i]);
            EXPECT_EQ(id, pre);
        }
        else
        {
            id = doc.handleTable().bindNew(&doc, &objects[i]);
        }
        ids.push_back(id);
        handles.push_back(id.handle());
    }

    for (std::size_t i = 0; i < kCount; ++i)
    {
        ASSERT_TRUE(ids[i].isValid());
        EXPECT_EQ(ids[i].handle(), handles[i]);
        EXPECT_EQ(ids[i].document(), &doc);
        EXPECT_EQ(ids[i].resolve<DmLine>(), &objects[i]);
        EXPECT_EQ(doc.handleTable().findByHandle(handles[i]), ids[i]);
        doc.handleTable().detachDestroyed(ids[i]);
    }
}

TEST(ObjectIdTest, 跨表引用在重命名与撤销及彻底销毁下零悬空)
{
    DmDocument doc;

    auto* lt = new DmLineType(DmLineTypeData(QStringLiteral("LT_ORIG"), QStringLiteral("dash"), QStringLiteral("--"), {2.0, -1.0}));
    ASSERT_TRUE(doc.getLineTypeTable()->add_direct(lt));
    const DmTypedId<DmLineType> ltId(lt->getId());
    const DmHandle ltHandle = ltId.handle();

    auto* layer = new DmLayer();
    layer->setDocument(&doc);
    layer->setData(DmLayerData(QStringLiteral("LAYER_ORIG"), DmPen(DmColor(255, 0, 0), DM::Width05, ltId), false, false));
    ASSERT_TRUE(doc.getLayerTable()->add_direct(layer));
    const DmTypedId<DmLayer> layerId(layer->getId());
    const DmHandle layerHandle = layerId.handle();

    DmTextStyle* stdTs = doc.getTextStyleTable()->find(QStringLiteral("Standard"));
    ASSERT_NE(stdTs, nullptr);
    auto* ts = new DmTextStyle(*stdTs, QStringLiteral("TS_ORIG"));
    ASSERT_TRUE(doc.getTextStyleTable()->add_direct(ts));
    const DmTypedId<DmTextStyle> tsId(ts->getId());
    const DmHandle tsHandle = tsId.handle();

    auto* ds = new DmDimensionStyle(QStringLiteral("DS_ORIG"), tsId);
    ds->getDataRef().setDimLineTypeId(ltId);
    ds->getDataRef().setBoundLineTypeId(ltId);
    ASSERT_TRUE(doc.getDimStyleTable()->add_direct(ds));
    const DmTypedId<DmDimensionStyle> dsId(ds->getId());
    const DmHandle dsHandle = dsId.handle();

    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("BLK_ORIG"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(blk);
    const DmTypedId<DmBlock> blkId(blk->getId());
    ASSERT_TRUE(blkId.isValid());
    const DmHandle blkHandle = blkId.handle();

    auto* blkLine = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0));
    blkLine->setDocument(&doc);
    blkLine->setLayerId(layerId);
    blkLine->setPen(DmPen(DmColor::byLayer(), DM::WidthByLayer, ltId));
    ASSERT_TRUE(blk->getEntityTable().add_direct(blkLine));

    auto* attDef = new DmAttributeDefinition(
        nullptr,
        TextData(GePoint3d(0.0, 1.0, 0.0), 1.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft, QStringLiteral("DEF"), tsId,
                 0.0, EUpdateMode::NoUpdate),
        AttributeDefinitionData(QStringLiteral("TAG"), QStringLiteral("PROMPT")));
    attDef->setDocument(&doc);
    attDef->setLayerId(layerId);
    ASSERT_TRUE(blk->getEntityTable().add_direct(attDef));

    auto* line = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    line->setDocument(&doc);
    line->setLayerId(layerId);
    line->setPen(DmPen(DmColor(0, 255, 0), DM::Width02, ltId));
    ASSERT_TRUE(doc.modelSpace()->add_direct(line));

    auto* text = new DmText(
        nullptr,
        TextData(GePoint3d(0.0, 2.0, 0.0), 1.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft, QStringLiteral("Hello"), tsId,
                 0.0, EUpdateMode::NoUpdate));
    text->setDocument(&doc);
    text->setLayerId(layerId);
    text->setPen(DmPen(DmColor(0, 0, 255), DM::Width00, ltId));
    ASSERT_TRUE(doc.modelSpace()->add_direct(text));

    MTextData mtd(GePoint3d(0.0, 4.0, 0.0), 1.0, EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextLeft,
                  1.0, 10.0, QStringLiteral("World"), tsId, 0.0, EUpdateMode::NoUpdate);
    auto* mtext = new DmMText(nullptr, mtd);
    mtext->setDocument(&doc);
    mtext->setLayerId(layerId);
    ASSERT_TRUE(doc.modelSpace()->add_direct(mtext));

    const DmDimensionData dimData(GePoint3d(0.0, 5.0, 0.0), GePoint3d(5.0, 5.0, 0.0), EMTextVertMode::kTextVertMid,
                                  EMTextHorzMode::kTextCenter, 1.0, QStringLiteral("<>"), 0.0, dsId);
    auto* dim = new DmDimLinear(nullptr, dimData, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)));
    dim->setDocument(&doc);
    dim->setLayerId(layerId);
    ASSERT_TRUE(doc.modelSpace()->add_direct(dim));

    DmLeaderData leaderData(dsId, {GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0)});
    auto* leader = new DmLeader(nullptr, leaderData);
    leader->setDocument(&doc);
    leader->setLayerId(layerId);
    ASSERT_TRUE(doc.modelSpace()->add_direct(leader));

    auto* ref = new DmBlockReference(
        nullptr, DmBlockReferenceData(QStringLiteral("BLK_ORIG"), GePoint3d(20.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                                      GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable(), DM::NoUpdate));
    ref->setDocument(&doc);
    ref->setLayerId(layerId);
    ref->setBlockId(blkId);
    auto* attr = new DmAttribute(
        ref,
        TextData(GePoint3d(20.0, 1.0, 0.0), 1.0, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft, QStringLiteral("VAL"), tsId,
                 0.0, EUpdateMode::NoUpdate),
        AttributeData(QStringLiteral("TAG")));
    attr->setDocument(&doc);
    attr->setLayerId(layerId);
    ref->addAttributes({attr});
    ASSERT_TRUE(doc.modelSpace()->add_direct(ref));

    // 1. 事务中重命名 5 条符号表记录：强类型 ID 引用自动跟随新名称
    {
        Transaction tx("RenameRecords", &doc);
        tx.start();
        doc.getLineTypeTable()->startModify(lt);
        lt->setLineTypeName(QStringLiteral("LT_NEW"));
        doc.getLayerTable()->startModify(layer);
        layer->setName(QStringLiteral("LAYER_NEW"));
        doc.getTextStyleTable()->startModify(ts);
        ts->setName(QStringLiteral("TS_NEW"));
        doc.getDimStyleTable()->startModify(ds);
        ds->setName(QStringLiteral("DS_NEW"));
        doc.getBlockTable()->startModify(blk);
        blk->setName(QStringLiteral("BLK_NEW"));
        tx.commit();
    }

    EXPECT_EQ(line->layer(), layer);
    EXPECT_EQ(line->layer()->getName(), QStringLiteral("LAYER_NEW"));
    EXPECT_EQ(line->getPen(false).getLineType(), lt);
    EXPECT_EQ(line->getPen(false).getLineType()->getLineTypeName(), QStringLiteral("LT_NEW"));
    EXPECT_EQ(layer->lineType(), lt);
    EXPECT_EQ(text->textStyle(), ts);
    EXPECT_EQ(text->textStyle()->getName(), QStringLiteral("TS_NEW"));
    EXPECT_EQ(mtext->textStyle(), ts);
    EXPECT_EQ(attDef->textStyle(), ts);
    EXPECT_EQ(attr->textStyle(), ts);
    EXPECT_EQ(ds->getDataConstRef().textStyle(), ts);
    EXPECT_EQ(dim->getStyle(), ds);
    EXPECT_EQ(dim->getStyle()->getName(), QStringLiteral("DS_NEW"));
    EXPECT_EQ(leader->dimStyle(), ds);
    EXPECT_EQ(ref->block(), blk);
    EXPECT_EQ(ref->getName(), QStringLiteral("BLK_NEW"));

    // 2. 事务中软删除 + Undo 恢复不断链
    {
        Transaction tx("EraseRecords", &doc);
        tx.start();
        doc.getLayerTable()->remove(layer);
        doc.getLineTypeTable()->remove(lt);
        doc.getTextStyleTable()->remove(ts);
        doc.getDimStyleTable()->remove(ds);
        doc.getBlockTable()->remove(blk);
        tx.commit();
    }
    EXPECT_TRUE(layer->isErased());
    EXPECT_TRUE(lt->isErased());
    EXPECT_TRUE(ts->isErased());
    EXPECT_TRUE(ds->isErased());
    EXPECT_TRUE(blk->isErased());

    doc.undo();
    EXPECT_FALSE(layer->isErased());
    EXPECT_FALSE(lt->isErased());
    EXPECT_FALSE(ts->isErased());
    EXPECT_FALSE(ds->isErased());
    EXPECT_FALSE(blk->isErased());
    EXPECT_EQ(line->layer(), layer);
    EXPECT_EQ(line->getPen(false).getLineType(), lt);
    EXPECT_EQ(text->textStyle(), ts);
    EXPECT_EQ(mtext->textStyle(), ts);
    EXPECT_EQ(dim->getStyle(), ds);
    EXPECT_EQ(leader->dimStyle(), ds);
    EXPECT_EQ(ref->block(), blk);

    // 3. 彻底销毁后：Stub 仍在且 handle() 安全可读，所有 DmTypedId<T> 均失效并返回 nullptr（零悬空）
    doc.getBlockTable()->remove_direct(blk);
    ASSERT_TRUE(doc.getDimStyleTable()->remove_direct(ds));
    ASSERT_TRUE(doc.getTextStyleTable()->remove_direct(ts));
    ASSERT_TRUE(doc.getLayerTable()->remove_direct(layer));
    ASSERT_TRUE(doc.getLineTypeTable()->remove_direct(lt));

    EXPECT_FALSE(layerId.isValid());
    EXPECT_EQ(layerId.get(), nullptr);
    EXPECT_EQ(layerId.handle(), layerHandle);
    EXPECT_FALSE(ltId.isValid());
    EXPECT_EQ(ltId.get(), nullptr);
    EXPECT_EQ(ltId.handle(), ltHandle);
    EXPECT_FALSE(tsId.isValid());
    EXPECT_EQ(tsId.get(), nullptr);
    EXPECT_EQ(tsId.handle(), tsHandle);
    EXPECT_FALSE(dsId.isValid());
    EXPECT_EQ(dsId.get(), nullptr);
    EXPECT_EQ(dsId.handle(), dsHandle);
    EXPECT_FALSE(blkId.isValid());
    EXPECT_EQ(blkId.get(), nullptr);
    EXPECT_EQ(blkId.handle(), blkHandle);

    EXPECT_EQ(line->layer(), nullptr);
    EXPECT_EQ(line->getPen(false).getLineType(), nullptr);
    EXPECT_EQ(text->textStyle(), nullptr);
    EXPECT_EQ(mtext->textStyle(), nullptr);
    EXPECT_EQ(attr->textStyle(), nullptr);
    EXPECT_EQ(dim->getStyle(), nullptr);
    EXPECT_EQ(leader->dimStyle(), nullptr);
    EXPECT_EQ(ref->block(), nullptr);
}

TEST(ObjectIdTest, 符号表记录支持XData读写与克隆和撤销重做)
{
    DmDocument doc;

    auto* layer = new DmLayer(QStringLiteral("XDATA_LAYER"));
    layer->setDocument(&doc);
    ASSERT_TRUE(doc.getLayerTable()->add_direct(layer));

    auto* block = new DmBlock(&doc, DmBlockData(QStringLiteral("XDATA_BLK"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(block);

    // 读写、覆盖写入、删除、getAllKeys
    layer->setUserDefVar(QStringLiteral("k1"), QStringLiteral("v1"));
    layer->setUserDefVar(QStringLiteral("k2"), QStringLiteral("v2"));
    layer->setUserDefVar(QStringLiteral("k1"), QStringLiteral("v1_new"));
    EXPECT_EQ(layer->getUserDefVar(QStringLiteral("k1")), QStringLiteral("v1_new"));
    EXPECT_EQ(layer->getUserDefVar(QStringLiteral("k2")), QStringLiteral("v2"));
    EXPECT_EQ(layer->getAllKeys().size(), 2u);
    layer->delUserDefVar(QStringLiteral("k2"));
    EXPECT_EQ(layer->getAllKeys().size(), 1u);
    EXPECT_TRUE(layer->getUserDefVar(QStringLiteral("k2")).isEmpty());

    block->setUserDefVar(QStringLiteral("app"), QStringLiteral("yicad"));
    EXPECT_EQ(block->getUserDefVar(QStringLiteral("app")), QStringLiteral("yicad"));

    // clone 深拷贝互不影响
    std::unique_ptr<DmLayer> layerCopy(layer->clone());
    ASSERT_NE(layerCopy, nullptr);
    EXPECT_EQ(layerCopy->getUserDefVar(QStringLiteral("k1")), QStringLiteral("v1_new"));
    layerCopy->setUserDefVar(QStringLiteral("k1"), QStringLiteral("copy_only"));
    EXPECT_EQ(layer->getUserDefVar(QStringLiteral("k1")), QStringLiteral("v1_new"));

    std::unique_ptr<DmBlock> blockCopy(block->clone());
    ASSERT_NE(blockCopy, nullptr);
    EXPECT_EQ(blockCopy->getUserDefVar(QStringLiteral("app")), QStringLiteral("yicad"));
    blockCopy->setUserDefVar(QStringLiteral("app"), QStringLiteral("other"));
    EXPECT_EQ(block->getUserDefVar(QStringLiteral("app")), QStringLiteral("yicad"));

    // Transaction + Undo/Redo 往返
    {
        Transaction tx("ModifyXData", &doc);
        tx.start();
        doc.getLayerTable()->startModify(layer);
        layer->setUserDefVar(QStringLiteral("k1"), QStringLiteral("v1_tx"));
        layer->setUserDefVar(QStringLiteral("k3"), QStringLiteral("v3_tx"));
        doc.getBlockTable()->startModify(block);
        block->setUserDefVar(QStringLiteral("app"), QStringLiteral("yicad_tx"));
        block->setUserDefVar(QStringLiteral("ver"), QStringLiteral("3"));
        tx.commit();
    }
    EXPECT_EQ(layer->getUserDefVar(QStringLiteral("k1")), QStringLiteral("v1_tx"));
    EXPECT_EQ(layer->getUserDefVar(QStringLiteral("k3")), QStringLiteral("v3_tx"));
    EXPECT_EQ(block->getUserDefVar(QStringLiteral("app")), QStringLiteral("yicad_tx"));
    EXPECT_EQ(block->getUserDefVar(QStringLiteral("ver")), QStringLiteral("3"));

    doc.undo();
    EXPECT_EQ(layer->getUserDefVar(QStringLiteral("k1")), QStringLiteral("v1_new"));
    EXPECT_TRUE(layer->getUserDefVar(QStringLiteral("k3")).isEmpty());
    EXPECT_EQ(block->getUserDefVar(QStringLiteral("app")), QStringLiteral("yicad"));
    EXPECT_TRUE(block->getUserDefVar(QStringLiteral("ver")).isEmpty());

    doc.redo();
    EXPECT_EQ(layer->getUserDefVar(QStringLiteral("k1")), QStringLiteral("v1_tx"));
    EXPECT_EQ(layer->getUserDefVar(QStringLiteral("k3")), QStringLiteral("v3_tx"));
    EXPECT_EQ(block->getUserDefVar(QStringLiteral("app")), QStringLiteral("yicad_tx"));
    EXPECT_EQ(block->getUserDefVar(QStringLiteral("ver")), QStringLiteral("3"));
}

TEST(ObjectIdTest, 多线程并发只读解析DmTypedId无竞态)
{
    DmDocument doc;
    auto* lt = new DmLineType(DmLineTypeData(QStringLiteral("DASH"), QStringLiteral("dash"), QStringLiteral("--"), {2.0, -1.0}));
    ASSERT_TRUE(doc.getLineTypeTable()->add_direct(lt));
    const DmTypedId<DmLineType> ltId(lt->getId());
    const DmTypedId<DmLineType> byLayerId = doc.getLineTypeTable()->byLayerId();
    const DmTypedId<DmLineType> byBlockId = doc.getLineTypeTable()->byBlockId();

    auto* layer = new DmLayer();
    layer->setDocument(&doc);
    layer->setData(DmLayerData(QStringLiteral("CONC"), DmPen(DmColor(10, 20, 30), DM::Width05, ltId), false, false));
    ASSERT_TRUE(doc.getLayerTable()->add_direct(layer));
    const DmTypedId<DmLayer> layerId(layer->getId());

    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("CONC_BLK"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(blk);
    const DmTypedId<DmBlock> blkId(blk->getId());
    ASSERT_TRUE(blkId.isValid());

    auto* line = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    line->setDocument(&doc);
    line->setLayerId(layerId);
    line->setPen(DmPen(DmColor(255, 0, 0), DM::Width00, ltId));
    ASSERT_TRUE(doc.modelSpace()->add_direct(line));

    auto* ref = new DmBlockReference(
        nullptr, DmBlockReferenceData(QStringLiteral("CONC_BLK"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                                      GeVector3d(0.0, 0.0, 0.0), doc.getBlockTable(), DM::NoUpdate));
    ref->setDocument(&doc);
    ref->setLayerId(layerId);
    ref->setBlockId(blkId);
    ASSERT_TRUE(doc.modelSpace()->add_direct(ref));

    std::atomic<bool> ok{true};
    std::vector<std::thread> threads;
    constexpr int kThreads = 6;
    constexpr int kIterations = 2000;
    threads.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&]() {
            for (int i = 0; i < kIterations; ++i)
            {
                if (layerId.get() != layer || ltId.get() != lt || blkId.get() != blk)
                {
                    ok.store(false, std::memory_order_relaxed);
                    break;
                }
                if (line->layer() != layer || line->getPen(false).getLineType() != lt)
                {
                    ok.store(false, std::memory_order_relaxed);
                    break;
                }
                if (ref->getBlockForInsert() != blk || ref->getName() != QStringLiteral("CONC_BLK"))
                {
                    ok.store(false, std::memory_order_relaxed);
                    break;
                }
                if (!DmLineTypeTable::isByLayer(byLayerId) || !DmLineTypeTable::isByBlock(byBlockId) ||
                    DmLineTypeTable::isByLayer(ltId) || DmLineTypeTable::isByBlock(ltId))
                {
                    ok.store(false, std::memory_order_relaxed);
                    break;
                }
            }
        });
    }
    for (auto& th : threads)
    {
        th.join();
    }
    EXPECT_TRUE(ok.load());
}
