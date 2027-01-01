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

#include <cstdint>
#include <limits>
#include <set>
#include <sstream>
#include <type_traits>
#include <unordered_set>
#include <vector>

#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmDocument.h"
#include "DmHandle.h"
#include "DmHandleTable.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "DmObjectId.h"
#include "EntityTable.h"
#include "Stream.h"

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
        auto* line = new DmLine(nullptr, DmVector(0.0, i), DmVector(10.0, i));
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

    auto* block = new DmBlock(&doc, DmBlockData(QStringLiteral("MonoBlock"), DmVector(0.0, 0.0), false));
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
    auto* line = new DmLine(nullptr, DmVector(1.0, 2.0), DmVector(3.0, 4.0));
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
    auto* line = new DmLine(nullptr, DmVector(0.0, 0.0), DmVector(5.0, 5.0));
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
    auto* replacement = new DmLine(nullptr, DmVector(1.0, 1.0), DmVector(2.0, 2.0));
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
    auto* existing = new DmLine(nullptr, DmVector(0.0, 0.0), DmVector(1.0, 0.0));
    existing->setDocument(&doc);
    ASSERT_TRUE(doc.modelSpace()->add_direct(existing));
    const DmObjectId existingId = existing->getId();
    const DmHandle existingHandle = existingId.handle();

    auto* newcomer = new DmLine(nullptr, DmVector(2.0, 0.0), DmVector(3.0, 0.0));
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

    auto* lineA = new DmLine(nullptr, DmVector(0.0, 0.0), DmVector(1.0, 1.0));
    lineA->setDocument(&docA);
    const DmHandle sharedHandle{0x4200ULL};
    const DmObjectId idA = docA.handleTable().bindHandle(&docA, sharedHandle, lineA);
    ASSERT_TRUE(docA.modelSpace()->add_direct(lineA));

    auto* lineB = new DmLine(nullptr, DmVector(2.0, 2.0), DmVector(3.0, 3.0));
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
    auto* srcLine = new DmLine(nullptr, DmVector(0.0, 0.0), DmVector(10.0, 5.0));
    srcLine->setDocument(&srcDoc);
    ASSERT_TRUE(srcDoc.modelSpace()->add_direct(srcLine));
    const DmHandle srcHandle = srcLine->getId().handle();
    ASSERT_TRUE(srcHandle.isValid());

    std::stringstream buffer(std::ios::in | std::ios::out | std::ios::binary);
    {
        OutputStream out(buffer);
        srcLine->DmObject::saveStream(out);
    }
    buffer.seekg(0, std::ios::beg);

    DmDocument dstDoc;
    auto* dstLine = new DmLine();
    dstLine->setDocument(&dstDoc);
    {
        InputStream in(buffer);
        dstLine->DmObject::restoreStream(in);
        EXPECT_TRUE(in.end());
    }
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
