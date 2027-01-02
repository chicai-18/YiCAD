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

/// @file OcdBinaryFiler.cpp
/// @brief YCD2 统一自描述二进制封包归档器实现

#include "OcdBinaryFiler.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <istream>
#include <memory>
#include <ostream>
#include <unordered_map>

#include <QStringList>

#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmCustomEntity.h"
#include "DmCustomEntityRegistry.h"
#include "DmDictionary.h"
#include "DmDimension.h"
#include "DmDimensionStyle.h"
#include "DmDimensionStyleTable.h"
#include "DmDocument.h"
#include "DmEntity.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLayout.h"
#include "DmLeader.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmObject.h"
#include "DmProxyEntity.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "EntityTable.h"
#include "Tools.h"
#include "Type.h"
#include "YiCadLog.h"

namespace
{
constexpr std::uint32_t kMaxStringBytes = 64u * 1024u * 1024u;
constexpr std::uint64_t kMaxPayloadBytes = 256ull * 1024ull * 1024ull;

enum class HeaderVarKind : std::uint8_t
{
    Int = 1,
    Double = 2,
    String = 3,
    Vector = 4
};

struct HeaderVarEntry
{
    std::string name;
    std::int32_t code = 0;
    HeaderVarKind kind = HeaderVarKind::Int;
    std::int32_t intVal = 0;
    double doubleVal = 0.0;
    std::string strVal;
    GePoint3d vecVal = GePoint3d::origin();
};

struct RootHandlesSection
{
    DmPen activePen;
    std::uint64_t activeLineType = 0;
    std::uint64_t activeLayer = 0;
    std::uint64_t activeTextStyle = 0;
    std::uint64_t activeDimStyle = 0;
    std::uint64_t activeBlock = 0;
    std::uint64_t activeLayout = 0;

    std::uint64_t byLayerLineType = 0;
    std::uint64_t byBlockLineType = 0;
    std::uint64_t continuousLineType = 0;
    std::uint64_t modelSpaceBlock = 0;
    std::uint64_t paperSpaceBlock = 0;
    std::uint64_t namedObjectsDict = 0;
    std::uint64_t layoutDict = 0;

    std::vector<std::uint64_t> lineTypeHandles;
    std::vector<std::uint64_t> layerHandles;
    std::vector<std::uint64_t> textStyleHandles;
    std::vector<std::uint64_t> dimStyleHandles;
    std::vector<std::uint64_t> blockHandles;
    std::vector<std::uint64_t> dictionaryHandles;
    std::vector<std::uint64_t> layoutHandles;
};

void encodeU32LE(std::uint32_t v, std::uint8_t out[4]) noexcept
{
    out[0] = static_cast<std::uint8_t>(v & 0xFFu);
    out[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    out[2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    out[3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
}

std::uint32_t decodeU32LE(const std::uint8_t in[4]) noexcept
{
    return static_cast<std::uint32_t>(in[0])
           | (static_cast<std::uint32_t>(in[1]) << 8)
           | (static_cast<std::uint32_t>(in[2]) << 16)
           | (static_cast<std::uint32_t>(in[3]) << 24);
}

void encodeU64LE(std::uint64_t v, std::uint8_t out[8]) noexcept
{
    for (int i = 0; i < 8; ++i)
    {
        out[i] = static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFu);
    }
}

std::uint64_t decodeU64LE(const std::uint8_t in[8]) noexcept
{
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
    {
        v |= static_cast<std::uint64_t>(in[i]) << (i * 8);
    }
    return v;
}

void writeHandleList(OcdBinaryFiler& filer, const std::vector<std::uint64_t>& handles)
{
    filer.writeUInt32(static_cast<std::uint32_t>(handles.size()));
    for (std::uint64_t h : handles)
    {
        filer.writeUInt64(h);
    }
}

std::vector<std::uint64_t> readHandleList(OcdBinaryFiler& filer)
{
    const std::uint32_t count = filer.readUInt32();
    std::vector<std::uint64_t> handles;
    handles.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        handles.push_back(filer.readUInt64());
    }
    return handles;
}

template <typename Table>
std::uint64_t activeHandleOf(const Table* table) noexcept
{
    return (table && table->getActive()) ? table->getActive()->handle().value : 0;
}

template <typename Table>
void collectTableRecords(const Table* table,
                         std::vector<std::uint64_t>& handles,
                         std::vector<const DmObject*>& objects)
{
    if (!table)
    {
        return;
    }
    for (const auto* rec : *table)
    {
        if (!rec || rec->isErased())
        {
            continue;
        }
        handles.push_back(rec->handle().value);
        objects.push_back(rec);
    }
}

/// @brief 读盘期间的 RAII Bulk 守卫，保证异常退出时对称恢复
struct BulkGuard
{
    DmDocument& doc;

    explicit BulkGuard(DmDocument& d)
        : doc(d)
    {
        doc.undoManager().beginBulk();
        doc.changeTracker().beginBulk();
    }

    ~BulkGuard()
    {
        doc.changeTracker().endBulk();
        doc.undoManager().endBulk();
    }
};

/// @brief 读盘阶段 1~3 的临时对象所有权池；异常或未被引用的孤儿对象析构时先注销句柄再释放
class OwnedObjectPool
{
public:
    explicit OwnedObjectPool(DmDocument& doc)
        : m_doc(doc)
    {
    }

    ~OwnedObjectPool()
    {
        for (auto& [h, obj] : m_objects)
        {
            (void)h;
            if (obj)
            {
                if (!obj->getId().isNull())
                {
                    m_doc.handleTable().detachDestroyed(obj->getId());
                }
                obj.reset();
            }
        }
    }

    void insert(std::uint64_t handle, std::unique_ptr<DmObject> obj)
    {
        if (!obj || handle == 0)
        {
            return;
        }
        auto it = m_objects.find(handle);
        if (it != m_objects.end() && it->second)
        {
            if (!it->second->getId().isNull())
            {
                m_doc.handleTable().detachDestroyed(it->second->getId());
            }
        }
        m_objects[handle] = std::move(obj);
    }

    template <typename T>
    T* takeAs(std::uint64_t handle)
    {
        auto it = m_objects.find(handle);
        if (it == m_objects.end() || !it->second)
        {
            return nullptr;
        }
        T* typed = yicad_dynamic_cast<T>(it->second.get());
        if (!typed)
        {
            return nullptr;
        }
        it->second.release();
        m_objects.erase(it);
        return typed;
    }

private:
    DmDocument& m_doc;
    std::unordered_map<std::uint64_t, std::unique_ptr<DmObject>> m_objects;
};

void writeRawPen(OcdBinaryFiler& filer, const DmPen& pen)
{
    filer.writeBool(pen.isValid());
    filer.writeColor(pen.getColor());
    filer.writeInt32(static_cast<std::int32_t>(pen.getWidth()));
    filer.writeUInt64(pen.lineTypeId().handle().value);
}

DmPen readRawPenWithDoc(OcdBinaryFiler& filer, DmDocument& doc)
{
    const bool valid = filer.readBool();
    const DmColor color = filer.readColor();
    const auto width = static_cast<DM::LineWidth>(filer.readInt32());
    const std::uint64_t ltHandle = filer.readUInt64();
    DmTypedId<DmLineType> ltId;
    if (ltHandle != 0)
    {
        ltId = DmTypedId<DmLineType>(doc.handleTable().getOrCreateStub(&doc, DmHandle{ltHandle}));
    }
    DmPen pen(color, width, ltId);
    pen.setValid(valid);
    return pen;
}
} // namespace

OcdBinaryFiler::OcdBinaryFiler(std::ostream& out,
                               DmDocument* doc,
                               std::uint32_t classVersion,
                               std::uint32_t formatVersion)
    : m_mode(Mode::Write)
    , m_document(doc)
    , m_classVersion(classVersion)
    , m_formatVersion(formatVersion)
    , m_out(&out)
{
}

OcdBinaryFiler::OcdBinaryFiler(std::istream& in,
                               DmDocument* doc,
                               std::uint32_t classVersion,
                               std::uint32_t formatVersion,
                               bool deferPostLoad)
    : m_mode(Mode::Read)
    , m_document(doc)
    , m_classVersion(classVersion)
    , m_formatVersion(formatVersion)
    , m_deferPostLoad(deferPostLoad)
    , m_in(&in)
{
}

OcdBinaryFiler::OcdBinaryFiler(DmDocument* doc,
                               std::uint32_t classVersion,
                               std::uint32_t formatVersion)
    : m_mode(Mode::Write)
    , m_document(doc)
    , m_classVersion(classVersion)
    , m_formatVersion(formatVersion)
    , m_ownedOut(std::ios::out | std::ios::binary)
{
    m_out = &m_ownedOut;
}

OcdBinaryFiler::OcdBinaryFiler(std::span<const std::byte> data,
                               DmDocument* doc,
                               std::uint32_t classVersion,
                               std::uint32_t formatVersion,
                               bool deferPostLoad)
    : m_mode(Mode::Read)
    , m_document(doc)
    , m_classVersion(classVersion)
    , m_formatVersion(formatVersion)
    , m_deferPostLoad(deferPostLoad)
    , m_ownedIn(std::string(reinterpret_cast<const char*>(data.data()), data.size()),
                std::ios::in | std::ios::binary)
{
    m_in = &m_ownedIn;
}

std::string OcdBinaryFiler::takeString()
{
    return m_ownedOut.str();
}

std::vector<std::byte> OcdBinaryFiler::takeBytes()
{
    const std::string s = m_ownedOut.str();
    std::vector<std::byte> out(s.size());
    if (!s.empty())
    {
        std::memcpy(out.data(), s.data(), s.size());
    }
    return out;
}

bool OcdBinaryFiler::atEnd() const
{
    if (!m_in)
    {
        return true;
    }
    return m_in->peek() == std::istream::traits_type::eof();
}

void OcdBinaryFiler::writeRaw(const void* data, std::size_t size)
{
    if (!m_out)
    {
        throw OneException("OcdBinaryFiler is not in write mode");
    }
    if (size == 0)
    {
        return;
    }
    m_out->write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!m_out->good())
    {
        throw OneException("OcdBinaryFiler write error");
    }
}

void OcdBinaryFiler::readRaw(void* data, std::size_t size)
{
    if (!m_in)
    {
        throw OneException("OcdBinaryFiler is not in read mode");
    }
    if (size == 0)
    {
        return;
    }
    m_in->read(static_cast<char*>(data), static_cast<std::streamsize>(size));
    if (!m_in->good())
    {
        throw OneException("OcdBinaryFiler unexpected end of stream");
    }
}

void OcdBinaryFiler::writeBool(bool v)
{
    const std::uint8_t b = v ? 1u : 0u;
    writeRaw(&b, 1);
}

void OcdBinaryFiler::writeInt32(std::int32_t v)
{
    writeUInt32(static_cast<std::uint32_t>(v));
}

void OcdBinaryFiler::writeUInt32(std::uint32_t v)
{
    std::uint8_t buf[4];
    encodeU32LE(v, buf);
    writeRaw(buf, 4);
}

void OcdBinaryFiler::writeUInt64(std::uint64_t v)
{
    std::uint8_t buf[8];
    encodeU64LE(v, buf);
    writeRaw(buf, 8);
}

void OcdBinaryFiler::writeDouble(double v)
{
    std::uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    writeUInt64(bits);
}

void OcdBinaryFiler::writeString(const std::string& utf8)
{
    if (utf8.size() > kMaxStringBytes)
    {
        throw OneException("OcdBinaryFiler string exceeds size limit");
    }
    writeUInt32(static_cast<std::uint32_t>(utf8.size()));
    if (!utf8.empty())
    {
        writeRaw(utf8.data(), utf8.size());
    }
}

void OcdBinaryFiler::writeBytes(std::span<const std::byte> bytes)
{
    if (bytes.size() > kMaxPayloadBytes)
    {
        throw OneException("OcdBinaryFiler byte block exceeds size limit");
    }
    writeUInt64(static_cast<std::uint64_t>(bytes.size()));
    if (!bytes.empty())
    {
        writeRaw(bytes.data(), bytes.size());
    }
}

void OcdBinaryFiler::writePoint3d(const GePoint3d& p)
{
    writeDouble(p.x);
    writeDouble(p.y);
    writeDouble(p.z);
}

void OcdBinaryFiler::writeVector3d(const GeVector3d& v)
{
    writeDouble(v.x);
    writeDouble(v.y);
    writeDouble(v.z);
}

void OcdBinaryFiler::writeColor(const DmColor& c)
{
    const std::uint8_t buf[5] = {
        static_cast<std::uint8_t>(c.method()),
        static_cast<std::uint8_t>(c.red()),
        static_cast<std::uint8_t>(c.green()),
        static_cast<std::uint8_t>(c.blue()),
        static_cast<std::uint8_t>(c.alpha())
    };
    writeRaw(buf, 5);
}

bool OcdBinaryFiler::readBool()
{
    std::uint8_t b = 0;
    readRaw(&b, 1);
    return b != 0;
}

std::int32_t OcdBinaryFiler::readInt32()
{
    return static_cast<std::int32_t>(readUInt32());
}

std::uint32_t OcdBinaryFiler::readUInt32()
{
    std::uint8_t buf[4];
    readRaw(buf, 4);
    return decodeU32LE(buf);
}

std::uint64_t OcdBinaryFiler::readUInt64()
{
    std::uint8_t buf[8];
    readRaw(buf, 8);
    return decodeU64LE(buf);
}

double OcdBinaryFiler::readDouble()
{
    const std::uint64_t bits = readUInt64();
    double v = 0.0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

std::string OcdBinaryFiler::readString()
{
    const std::uint32_t len = readUInt32();
    if (len > kMaxStringBytes)
    {
        throw OneException("OcdBinaryFiler string exceeds size limit");
    }
    std::string out(len, '\0');
    if (len > 0)
    {
        readRaw(out.data(), len);
    }
    return out;
}

std::vector<std::byte> OcdBinaryFiler::readBytes()
{
    const std::uint64_t len = readUInt64();
    if (len > kMaxPayloadBytes)
    {
        throw OneException("OcdBinaryFiler byte block exceeds size limit");
    }
    std::vector<std::byte> out(static_cast<std::size_t>(len));
    if (len > 0)
    {
        readRaw(out.data(), static_cast<std::size_t>(len));
    }
    return out;
}

GePoint3d OcdBinaryFiler::readPoint3d()
{
    const double x = readDouble();
    const double y = readDouble();
    const double z = readDouble();
    return GePoint3d(x, y, z);
}

GeVector3d OcdBinaryFiler::readVector3d()
{
    const double x = readDouble();
    const double y = readDouble();
    const double z = readDouble();
    return GeVector3d(x, y, z);
}

DmColor OcdBinaryFiler::readColor()
{
    std::uint8_t buf[5];
    readRaw(buf, 5);
    const auto method = static_cast<DmColorMethod>(buf[0]);
    if (method == DmColorMethod::ByLayer)
    {
        return DmColor::byLayer();
    }
    if (method == DmColorMethod::ByBlock)
    {
        return DmColor::byBlock();
    }
    return DmColor::fromRgb(buf[1], buf[2], buf[3], buf[4]);
}

void OcdBinaryFiler::writeHandle(DmObjectId id)
{
    writeUInt64(id.handle().value);
}

DmObjectId OcdBinaryFiler::readHandle()
{
    const std::uint64_t h = readUInt64();
    if (h == 0 || !m_document)
    {
        return DmObjectId{};
    }
    return m_document->handleTable().getOrCreateStub(m_document, DmHandle{h});
}

void OcdBinaryFiler::writeHardPointerId(DmObjectId id) { writeHandle(id); }
void OcdBinaryFiler::writeSoftPointerId(DmObjectId id) { writeHandle(id); }
void OcdBinaryFiler::writeHardOwnershipId(DmObjectId id) { writeHandle(id); }
void OcdBinaryFiler::writeSoftOwnershipId(DmObjectId id) { writeHandle(id); }

DmObjectId OcdBinaryFiler::readHardPointerId() { return readHandle(); }
DmObjectId OcdBinaryFiler::readSoftPointerId() { return readHandle(); }
DmObjectId OcdBinaryFiler::readHardOwnershipId() { return readHandle(); }
DmObjectId OcdBinaryFiler::readSoftOwnershipId() { return readHandle(); }

OcdObjectRecord OcdBinaryFiler::makeObjectRecord(const DmObject& obj)
{
    OcdObjectRecord rec;
    rec.handle = obj.handle().value;
    if (const auto* custom = yicad_dynamic_cast<const DmCustomEntity>(&obj))
    {
        rec.kind = OcdRecordKind::CustomEntity;
        const QByteArray nameUtf8 = custom->className().toUtf8();
        rec.typeName.assign(nameUtf8.constData(), static_cast<std::size_t>(nameUtf8.size()));
        rec.classVersion = custom->classVersion();
    }
    else
    {
        rec.kind = OcdRecordKind::Standard;
        const char* name = obj.getTypeId().getName();
        rec.typeName = name ? name : "";
        rec.classVersion = 0;
    }

    OcdBinaryFiler payloadFiler(obj.getDocument(), rec.classVersion, kFormatVersion);
    obj.filerOut(payloadFiler);
    rec.payload = payloadFiler.takeBytes();
    return rec;
}

void OcdBinaryFiler::writeRawObjectRecord(std::ostream& out, const OcdObjectRecord& record)
{
    OcdBinaryFiler filer(out);
    filer.writeString(record.typeName);
    const std::uint8_t kindByte = static_cast<std::uint8_t>(record.kind);
    filer.writeRaw(&kindByte, 1);
    filer.writeUInt32(record.classVersion);
    filer.writeUInt64(record.handle);
    filer.writeBytes(record.payload);
}

void OcdBinaryFiler::writeObjectRecord(std::ostream& out, const DmObject& obj)
{
    writeRawObjectRecord(out, makeObjectRecord(obj));
}

bool OcdBinaryFiler::readRawObjectRecord(std::istream& in, OcdObjectRecord& outRecord)
{
    if (in.peek() == std::istream::traits_type::eof())
    {
        return false;
    }
    OcdBinaryFiler filer(in);
    outRecord.typeName = filer.readString();
    std::uint8_t kindByte = 0;
    filer.readRaw(&kindByte, 1);
    outRecord.kind = (kindByte == static_cast<std::uint8_t>(OcdRecordKind::CustomEntity))
                         ? OcdRecordKind::CustomEntity
                         : OcdRecordKind::Standard;
    outRecord.classVersion = filer.readUInt32();
    outRecord.handle = filer.readUInt64();
    outRecord.payload = filer.readBytes();
    return true;
}

void OcdBinaryFiler::writeDocument(std::ostream& out, DmDocument& doc)
{
    OcdBinaryFiler filer(out, &doc, 0, kFormatVersion);

    // 1. 文件头魔数与格式版本
    filer.writeRaw(kMagic, 4);
    filer.writeUInt32(kFormatVersion);

    // 2. HeaderVariables（按键排序保证确定性输出）
    const QHash<QString, DmVariable>& variables = doc.getVariableDict();
    QStringList names = variables.keys();
    names.sort();
    std::vector<HeaderVarEntry> varEntries;
    varEntries.reserve(static_cast<std::size_t>(names.size()));
    for (const QString& name : names)
    {
        const DmVariable& var = variables[name];
        HeaderVarEntry entry;
        const QByteArray nameUtf8 = name.toUtf8();
        entry.name.assign(nameUtf8.constData(), static_cast<std::size_t>(nameUtf8.size()));
        entry.code = static_cast<std::int32_t>(var.getCode());
        switch (var.getType())
        {
        case DM::VariableInt:
            entry.kind = HeaderVarKind::Int;
            entry.intVal = var.getInt();
            break;
        case DM::VariableDouble:
            entry.kind = HeaderVarKind::Double;
            entry.doubleVal = var.getDouble();
            break;
        case DM::VariableString:
        {
            entry.kind = HeaderVarKind::String;
            const QByteArray valUtf8 = var.getString().toUtf8();
            entry.strVal.assign(valUtf8.constData(), static_cast<std::size_t>(valUtf8.size()));
            break;
        }
        case DM::VariableVector:
        {
            entry.kind = HeaderVarKind::Vector;
            const GeVector3d v = var.getVector();
            entry.vecVal = GePoint3d(v.x, v.y, v.z);
            break;
        }
        case DM::VariableVoid:
            continue;
        }
        varEntries.push_back(std::move(entry));
    }

    filer.writeUInt32(static_cast<std::uint32_t>(varEntries.size()));
    for (const HeaderVarEntry& e : varEntries)
    {
        filer.writeString(e.name);
        filer.writeInt32(e.code);
        const auto kindByte = static_cast<std::uint8_t>(e.kind);
        filer.writeRaw(&kindByte, 1);
        switch (e.kind)
        {
        case HeaderVarKind::Int:
            filer.writeInt32(e.intVal);
            break;
        case HeaderVarKind::Double:
            filer.writeDouble(e.doubleVal);
            break;
        case HeaderVarKind::String:
            filer.writeString(e.strVal);
            break;
        case HeaderVarKind::Vector:
            filer.writePoint3d(e.vecVal);
            break;
        }
    }

    // 3. 收集全部活对象与根句柄表
    std::vector<const DmObject*> objects;
    RootHandlesSection roots;
    roots.activePen = doc.getActivePen();
    roots.activeLineType = activeHandleOf(doc.getLineTypeTable());
    roots.activeLayer = activeHandleOf(doc.getLayerTable());
    roots.activeTextStyle = activeHandleOf(doc.getTextStyleTable());
    roots.activeDimStyle = activeHandleOf(doc.getDimStyleTable());
    roots.activeBlock = activeHandleOf(doc.getBlockTable());
    roots.activeLayout = activeHandleOf(doc.getLayoutTable());

    if (DmLineTypeTable* lt = doc.getLineTypeTable())
    {
        roots.byLayerLineType = lt->byLayerId().handle().value;
        roots.byBlockLineType = lt->byBlockId().handle().value;
        roots.continuousLineType = lt->continuousId().handle().value;
    }
    if (DmBlockTable* bt = doc.getBlockTable())
    {
        roots.modelSpaceBlock = bt->modelSpaceId().handle().value;
        roots.paperSpaceBlock = bt->paperSpaceId().handle().value;
    }
    roots.namedObjectsDict = doc.namedObjectsDictionaryId().handle().value;
    roots.layoutDict = doc.layoutDictionaryId().handle().value;

    collectTableRecords(doc.getLineTypeTable(), roots.lineTypeHandles, objects);
    collectTableRecords(doc.getLayerTable(), roots.layerHandles, objects);
    collectTableRecords(doc.getTextStyleTable(), roots.textStyleHandles, objects);
    collectTableRecords(doc.getDimStyleTable(), roots.dimStyleHandles, objects);
    collectTableRecords(doc.getBlockTable(), roots.blockHandles, objects);
    collectTableRecords(doc.getDictionaryTable(), roots.dictionaryHandles, objects);
    collectTableRecords(doc.getLayoutTable(), roots.layoutHandles, objects);

    if (DmBlockTable* bt = doc.getBlockTable())
    {
        for (const DmBlock* block : *bt)
        {
            if (!block || block->isErased())
            {
                continue;
            }
            for (const DmEntity* ent : block->getEntityTable())
            {
                if (!ent || ent->isErased())
                {
                    continue;
                }
                objects.push_back(ent);
            }
        }
    }

    writeRawPen(filer, roots.activePen);
    filer.writeUInt64(roots.activeLineType);
    filer.writeUInt64(roots.activeLayer);
    filer.writeUInt64(roots.activeTextStyle);
    filer.writeUInt64(roots.activeDimStyle);
    filer.writeUInt64(roots.activeBlock);
    filer.writeUInt64(roots.activeLayout);

    filer.writeUInt64(roots.byLayerLineType);
    filer.writeUInt64(roots.byBlockLineType);
    filer.writeUInt64(roots.continuousLineType);
    filer.writeUInt64(roots.modelSpaceBlock);
    filer.writeUInt64(roots.paperSpaceBlock);
    filer.writeUInt64(roots.namedObjectsDict);
    filer.writeUInt64(roots.layoutDict);

    writeHandleList(filer, roots.lineTypeHandles);
    writeHandleList(filer, roots.layerHandles);
    writeHandleList(filer, roots.textStyleHandles);
    writeHandleList(filer, roots.dimStyleHandles);
    writeHandleList(filer, roots.blockHandles);
    writeHandleList(filer, roots.dictionaryHandles);
    writeHandleList(filer, roots.layoutHandles);

    // 4. 对象记录表（内置与自定义完全同构）
    filer.writeUInt64(static_cast<std::uint64_t>(objects.size()));
    for (const DmObject* obj : objects)
    {
        writeObjectRecord(out, *obj);
    }
}

void OcdBinaryFiler::readDocument(std::istream& in, DmDocument& doc)
{
    // 先校验并解析文件头与记录列表；坏文件不会破坏现有文档内容
    OcdBinaryFiler filer(in, &doc, 0, kFormatVersion, true);
    char magic[4] = {};
    filer.readRaw(magic, 4);
    if (std::memcmp(magic, kMagic, 4) != 0)
    {
        throw OneException("Invalid YCD2 file magic");
    }
    const std::uint32_t formatVer = filer.readUInt32();
    if (formatVer != kFormatVersion)
    {
        throw OneException("Unsupported YCD2 format version");
    }

    // HeaderVariables
    const std::uint32_t varCount = filer.readUInt32();
    std::vector<HeaderVarEntry> varEntries;
    varEntries.reserve(varCount);
    for (std::uint32_t i = 0; i < varCount; ++i)
    {
        HeaderVarEntry e;
        e.name = filer.readString();
        e.code = filer.readInt32();
        std::uint8_t kindByte = 0;
        filer.readRaw(&kindByte, 1);
        e.kind = static_cast<HeaderVarKind>(kindByte);
        switch (e.kind)
        {
        case HeaderVarKind::Int:
            e.intVal = filer.readInt32();
            break;
        case HeaderVarKind::Double:
            e.doubleVal = filer.readDouble();
            break;
        case HeaderVarKind::String:
            e.strVal = filer.readString();
            break;
        case HeaderVarKind::Vector:
            e.vecVal = filer.readPoint3d();
            break;
        default:
            throw OneException("Invalid YCD2 header variable kind");
        }
        varEntries.push_back(std::move(e));
    }

    // RootHandles（activePen 的 lineTypeId 句柄延后到清空文档后再预建 Stub）
    const bool activePenValid = filer.readBool();
    const DmColor activePenColor = filer.readColor();
    const auto activePenWidth = static_cast<DM::LineWidth>(filer.readInt32());
    const std::uint64_t activePenLineTypeHandle = filer.readUInt64();

    RootHandlesSection roots;
    roots.activeLineType = filer.readUInt64();
    roots.activeLayer = filer.readUInt64();
    roots.activeTextStyle = filer.readUInt64();
    roots.activeDimStyle = filer.readUInt64();
    roots.activeBlock = filer.readUInt64();
    roots.activeLayout = filer.readUInt64();

    roots.byLayerLineType = filer.readUInt64();
    roots.byBlockLineType = filer.readUInt64();
    roots.continuousLineType = filer.readUInt64();
    roots.modelSpaceBlock = filer.readUInt64();
    roots.paperSpaceBlock = filer.readUInt64();
    roots.namedObjectsDict = filer.readUInt64();
    roots.layoutDict = filer.readUInt64();

    roots.lineTypeHandles = readHandleList(filer);
    roots.layerHandles = readHandleList(filer);
    roots.textStyleHandles = readHandleList(filer);
    roots.dimStyleHandles = readHandleList(filer);
    roots.blockHandles = readHandleList(filer);
    roots.dictionaryHandles = readHandleList(filer);
    roots.layoutHandles = readHandleList(filer);

    const std::uint64_t objectCount = filer.readUInt64();
    std::vector<OcdObjectRecord> records;
    records.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(objectCount, 1024ull * 1024ull)));
    for (std::uint64_t i = 0; i < objectCount; ++i)
    {
        OcdObjectRecord rec;
        if (!readRawObjectRecord(in, rec))
        {
            throw OneException("Truncated YCD2 object record stream");
        }
        records.push_back(std::move(rec));
    }

    BulkGuard bulk(doc);
    doc.clearForImport();

    try
    {
        // 应用文档变量
        for (const HeaderVarEntry& e : varEntries)
        {
            const QString key = QString::fromUtf8(e.name.data(), static_cast<qsizetype>(e.name.size()));
            switch (e.kind)
            {
            case HeaderVarKind::Int:
                doc.addVariable(key, static_cast<int>(e.intVal), e.code);
                break;
            case HeaderVarKind::Double:
                doc.addVariable(key, e.doubleVal, e.code);
                break;
            case HeaderVarKind::String:
                doc.addVariable(key, QString::fromUtf8(e.strVal.data(), static_cast<qsizetype>(e.strVal.size())), e.code);
                break;
            case HeaderVarKind::Vector:
                doc.addVariable(key, GeVector3d(e.vecVal.x, e.vecVal.y, e.vecVal.z), e.code);
                break;
            }
        }

        OwnedObjectPool pool(doc);

        // ---- Phase 1: 顺序无关地实例化并反序列化全部对象记录 ----
        for (const OcdObjectRecord& rec : records)
        {
            if (rec.handle == 0)
            {
                YICAD_LOG(yicad::log::model(), yicad::LogLevel::Warning)
                    << "OcdBinaryFiler 跳过零句柄记录: type=" << rec.typeName;
                continue;
            }

            if (rec.kind == OcdRecordKind::CustomEntity)
            {
                const QString className = QString::fromUtf8(rec.typeName.data(), static_cast<qsizetype>(rec.typeName.size()));
                std::unique_ptr<DmCustomEntity> entity(DmCustomEntityRegistry::instance().create(className));
                if (entity)
                {
                    entity->setDocument(&doc);
                    OcdBinaryFiler payloadFiler(rec.payload, &doc, rec.classVersion, formatVer, true);
                    entity->filerIn(payloadFiler);
                    if (!entity->restoreFailed())
                    {
                        doc.handleTable().bindHandle(&doc, DmHandle{rec.handle}, entity.get());
                        pool.insert(rec.handle, std::move(entity));
                        continue;
                    }
                    // 读回失败：尚未绑定句柄，直接丢弃并降级为 DmProxyEntity
                    entity.reset();
                }

                auto proxy = std::make_unique<DmProxyEntity>(className, DmProxyFlags::None);
                proxy->setDocument(&doc);
                OcdBinaryFiler proxyFiler(rec.payload, &doc, rec.classVersion, formatVer, true);
                proxy->filerIn(proxyFiler);
                doc.handleTable().bindHandle(&doc, DmHandle{rec.handle}, proxy.get());
                pool.insert(rec.handle, std::move(proxy));
                continue;
            }

            const Type type = Type::fromName(rec.typeName.c_str());
            if (type.isBad() || !type.isDerivedFrom(DmObject::getClassTypeId()))
            {
                YICAD_LOG(yicad::log::model(), yicad::LogLevel::Warning)
                    << "OcdBinaryFiler 跳过未知类型记录: type=" << rec.typeName;
                continue;
            }

            void* raw = const_cast<Type&>(type).createInstance();
            if (!raw)
            {
                YICAD_LOG(yicad::log::model(), yicad::LogLevel::Warning)
                    << "OcdBinaryFiler 跳过抽象或无法实例化的类型记录: type=" << rec.typeName;
                continue;
            }

            std::unique_ptr<DmObject> obj(static_cast<DmObject*>(raw));
            obj->setDocument(&doc);
            OcdBinaryFiler payloadFiler(rec.payload, &doc, rec.classVersion, formatVer, true);
            obj->filerIn(payloadFiler);
            doc.handleTable().bindHandle(&doc, DmHandle{rec.handle}, obj.get());
            pool.insert(rec.handle, std::move(obj));
        }

        // ---- Phase 2: 按保序句柄表挂载全部 7 张表与文档根状态 ----
        auto mountTable = [&]<typename Table, typename Record>(Table* table, const std::vector<std::uint64_t>& handles)
        {
            if (!table)
            {
                return;
            }
            for (std::uint64_t h : handles)
            {
                if (auto* rec = pool.takeAs<Record>(h))
                {
                    table->add_direct(rec);
                }
            }
        };

        DmLineTypeTable* ltTable = doc.getLineTypeTable();
        mountTable.template operator()<DmLineTypeTable, DmLineType>(ltTable, roots.lineTypeHandles);
        if (ltTable)
        {
            auto findLt = [&](std::uint64_t h) -> DmLineType*
            {
                return h ? doc.handleTable().findByHandle(DmHandle{h}).resolve<DmLineType>() : nullptr;
            };
            ltTable->bindReservedRecords(
                findLt(roots.byLayerLineType),
                findLt(roots.byBlockLineType),
                findLt(roots.continuousLineType));
            ltTable->ensureReservedRecords();
        }

        DmLayerTable* layerTable = doc.getLayerTable();
        mountTable.template operator()<DmLayerTable, DmLayer>(layerTable, roots.layerHandles);

        DmTextStyleTable* textStyleTable = doc.getTextStyleTable();
        mountTable.template operator()<DmTextStyleTable, DmTextStyle>(textStyleTable, roots.textStyleHandles);

        DmBlockTable* blockTable = doc.getBlockTable();
        mountTable.template operator()<DmBlockTable, DmBlock>(blockTable, roots.blockHandles);
        if (blockTable)
        {
            auto findBlk = [&](std::uint64_t h) -> DmBlock*
            {
                return h ? doc.handleTable().findByHandle(DmHandle{h}).resolve<DmBlock>() : nullptr;
            };
            blockTable->bindSpaceBlocks(
                findBlk(roots.modelSpaceBlock),
                findBlk(roots.paperSpaceBlock));
            blockTable->ensureSpaceBlocks();
        }

        DmDimensionStyleTable* dimStyleTable = doc.getDimStyleTable();
        mountTable.template operator()<DmDimensionStyleTable, DmDimensionStyle>(dimStyleTable, roots.dimStyleHandles);

        DmDictionaryTable* dictTable = doc.getDictionaryTable();
        mountTable.template operator()<DmDictionaryTable, DmDictionary>(dictTable, roots.dictionaryHandles);

        DmLayoutTable* layoutTable = doc.getLayoutTable();
        mountTable.template operator()<DmLayoutTable, DmLayout>(layoutTable, roots.layoutHandles);

        auto typedByHandle = [&]<typename T>(std::uint64_t h) -> DmTypedId<T>
        {
            return h ? DmTypedId<T>(doc.handleTable().getOrCreateStub(&doc, DmHandle{h})) : DmTypedId<T>{};
        };

        doc.restoreRootDictionaryAndLayoutIds(
            typedByHandle.template operator()<DmDictionary>(roots.namedObjectsDict),
            typedByHandle.template operator()<DmDictionary>(roots.layoutDict),
            typedByHandle.template operator()<DmLayout>(roots.activeLayout));

        auto activateByHandle = [&]<typename Table, typename Record>(Table* table, std::uint64_t h)
        {
            if (table && h != 0)
            {
                if (auto* rec = doc.handleTable().findByHandle(DmHandle{h}).resolve<Record>())
                {
                    table->activate_direct(rec);
                }
            }
        };
        activateByHandle.template operator()<DmLineTypeTable, DmLineType>(ltTable, roots.activeLineType);
        activateByHandle.template operator()<DmLayerTable, DmLayer>(layerTable, roots.activeLayer);
        activateByHandle.template operator()<DmTextStyleTable, DmTextStyle>(textStyleTable, roots.activeTextStyle);
        activateByHandle.template operator()<DmDimensionStyleTable, DmDimensionStyle>(dimStyleTable, roots.activeDimStyle);
        activateByHandle.template operator()<DmBlockTable, DmBlock>(blockTable, roots.activeBlock);
        activateByHandle.template operator()<DmLayoutTable, DmLayout>(layoutTable, roots.activeLayout);

        DmTypedId<DmLineType> activeLtId;
        if (activePenLineTypeHandle != 0)
        {
            activeLtId = DmTypedId<DmLineType>(doc.handleTable().getOrCreateStub(&doc, DmHandle{activePenLineTypeHandle}));
        }
        DmPen activePen(activePenColor, activePenWidth, activeLtId);
        activePen.setValid(activePenValid);
        doc.setActivePen(activePen);

        // 先补齐缺失的默认表项、保留记录与箭头块，确保 Phase 3 实体 update() 均能找到依赖
        doc.addMissingDefaults();

        // ---- Phase 3: 实体后处理（计算包围盒、解码代理图形）并挂载至所属块 ----
        struct PendingItem
        {
            DmBlock* block = nullptr;
            DmEntity* entity = nullptr;
        };
        std::vector<PendingItem> normalPlainEnts;
        std::vector<PendingItem> normalDimsAndLeaders;
        std::vector<PendingItem> normalRefs;
        std::vector<PendingItem> spaceNonRefs;
        std::vector<PendingItem> spaceRefs;

        if (blockTable)
        {
            for (DmBlock* block : *blockTable)
            {
                if (!block)
                {
                    continue;
                }
                const bool isSpace = block->isSpaceBlock();
                const std::vector<DmObjectId> pending = block->takePendingEntityIds();
                for (DmObjectId eid : pending)
                {
                    if (eid.isNull())
                    {
                        continue;
                    }
                    DmEntity* ent = pool.takeAs<DmEntity>(eid.handle().value);
                    if (!ent)
                    {
                        continue;
                    }
                    const bool isRef = ent->isDerivedFrom(DmBlockReference::getClassTypeId());
                    if (isSpace)
                    {
                        (isRef ? spaceRefs : spaceNonRefs).push_back({block, ent});
                    }
                    else if (isRef)
                    {
                        normalRefs.push_back({block, ent});
                    }
                    else if (ent->isDerivedFrom(DmDimension::getClassTypeId())
                             || ent->isDerivedFrom(DmLeader::getClassTypeId()))
                    {
                        normalDimsAndLeaders.push_back({block, ent});
                    }
                    else
                    {
                        normalPlainEnts.push_back({block, ent});
                    }
                }
            }
        }

        auto finalizeAndAttach = [](std::vector<PendingItem>& items)
        {
            for (PendingItem& item : items)
            {
                item.entity->postLoadFinalize();
                item.block->getEntityTable().add_direct(item.entity);
            }
        };

        finalizeAndAttach(normalPlainEnts);
        finalizeAndAttach(normalDimsAndLeaders);
        finalizeAndAttach(spaceNonRefs);
        finalizeAndAttach(normalRefs);
        if (normalRefs.size() > 1)
        {
            // 若普通块存在嵌套块参照，追加一轮 update 确保外层参照获得内层完整包围盒与图元
            for (PendingItem& item : normalRefs)
            {
                item.entity->update();
                item.block->getEntityTable().notifyEntityModified(item.entity);
            }
        }
        finalizeAndAttach(spaceRefs);
    }
    catch (...)
    {
        doc.addMissingDefaults();
        throw;
    }
}
