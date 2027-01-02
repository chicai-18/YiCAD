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

/// @file OcdBinaryFiler.h
/// @brief YCD2 统一自描述二进制封包归档器（IDmFiler 实现）

#ifndef OCDBINARYFILER_H
#define OCDBINARYFILER_H

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "IDmFiler.h"

class DmDocument;
class DmObject;

/// @brief 对象封包记录种类
enum class OcdRecordKind : std::uint8_t
{
    Standard = 0,     ///< 内置对象（按 MetaType::fromName 构造）
    CustomEntity = 1  ///< 自定义/代理/插件实体（按 DmCustomEntityRegistry 构造或降级为 DmProxyEntity）
};

/// @brief 单条自描述对象封包记录
/// @details 布局：[TypeName string][RecordKind u8][ClassVersion u32][DmHandle u64][PayloadByteLen u64][PayloadBytes...]
struct OcdObjectRecord
{
    std::string typeName;
    OcdRecordKind kind = OcdRecordKind::Standard;
    std::uint32_t classVersion = 0;
    std::uint64_t handle = 0;
    std::vector<std::byte> payload;
};

/// @brief 固定小端二进制 IDmFiler 与 YCD2 整文档封包读写器
class OcdBinaryFiler final : public IDmFiler
{
public:
    static constexpr char kMagic[4] = {'Y', 'C', 'D', '2'};
    static constexpr std::uint32_t kFormatVersion = 2;

    /// @brief 构造写模式归档器（输出到外部流）
    explicit OcdBinaryFiler(std::ostream& out,
                            DmDocument* doc = nullptr,
                            std::uint32_t classVersion = 0,
                            std::uint32_t formatVersion = kFormatVersion);

    /// @brief 构造读模式归档器（从外部输入流读取）
    explicit OcdBinaryFiler(std::istream& in,
                            DmDocument* doc = nullptr,
                            std::uint32_t classVersion = 0,
                            std::uint32_t formatVersion = kFormatVersion,
                            bool deferPostLoad = false);

    /// @brief 构造内存写缓冲归档器（配合 takeBuffer() 使用）
    explicit OcdBinaryFiler(DmDocument* doc = nullptr,
                            std::uint32_t classVersion = 0,
                            std::uint32_t formatVersion = kFormatVersion);

    /// @brief 构造只读字节切片归档器
    OcdBinaryFiler(std::span<const std::byte> data,
                   DmDocument* doc = nullptr,
                   std::uint32_t classVersion = 0,
                   std::uint32_t formatVersion = kFormatVersion,
                   bool deferPostLoad = false);

    Mode mode() const noexcept override { return m_mode; }
    DmDocument* document() const noexcept override { return m_document; }
    std::uint32_t classVersion() const noexcept override { return m_classVersion; }
    std::uint32_t formatVersion() const noexcept override { return m_formatVersion; }
    bool deferPostLoad() const noexcept override { return m_deferPostLoad; }

    /// @brief 内存写模式下取出已写入字节串
    std::string takeString();
    /// @brief 内存写模式下取出已写入字节向量
    std::vector<std::byte> takeBytes();
    /// @brief 读模式下是否已到达输入末尾
    bool atEnd() const;

    // ---- 标量与基础值写出 ----
    void writeBool(bool v) override;
    void writeInt32(std::int32_t v) override;
    void writeUInt32(std::uint32_t v) override;
    void writeUInt64(std::uint64_t v) override;
    void writeDouble(double v) override;
    void writeString(const std::string& utf8) override;
    void writeBytes(std::span<const std::byte> bytes) override;
    void writePoint3d(const GePoint3d& p) override;
    void writeVector3d(const GeVector3d& v) override;
    void writeColor(const DmColor& c) override;

    // ---- 标量与基础值读入 ----
    bool readBool() override;
    std::int32_t readInt32() override;
    std::uint32_t readUInt32() override;
    std::uint64_t readUInt64() override;
    double readDouble() override;
    std::string readString() override;
    std::vector<std::byte> readBytes() override;
    GePoint3d readPoint3d() override;
    GeVector3d readVector3d() override;
    DmColor readColor() override;

    // ---- 对象引用读写 ----
    void writeHardPointerId(DmObjectId id) override;
    void writeSoftPointerId(DmObjectId id) override;
    void writeHardOwnershipId(DmObjectId id) override;
    void writeSoftOwnershipId(DmObjectId id) override;

    DmObjectId readHardPointerId() override;
    DmObjectId readSoftPointerId() override;
    DmObjectId readHardOwnershipId() override;
    DmObjectId readSoftOwnershipId() override;

    // ---- 单条自描述对象记录读写 ----

    /// @brief 序列化单个对象为带长度前缀的自描述记录
    static OcdObjectRecord makeObjectRecord(const DmObject& obj);

    /// @brief 向输出流写出单个自描述对象记录
    static void writeObjectRecord(std::ostream& out, const DmObject& obj);

    /// @brief 向输出流写出原始记录结构体
    static void writeRawObjectRecord(std::ostream& out, const OcdObjectRecord& record);

    /// @brief 从输入流读取一条原始记录结构体
    /// @return 若到达流末尾返回 false；数据截断或损坏抛 OneException
    static bool readRawObjectRecord(std::istream& in, OcdObjectRecord& outRecord);

    // ---- YCD2 整文档读写 ----

    /// @brief 将整份文档写出为 YCD2 自描述二进制封包
    static void writeDocument(std::ostream& out, DmDocument& doc);

    /// @brief 从 YCD2 自描述二进制封包读入整份文档（顺序无关三阶段加载）
    static void readDocument(std::istream& in, DmDocument& doc);

private:
    void writeHandle(DmObjectId id);
    DmObjectId readHandle();

    void writeRaw(const void* data, std::size_t size);
    void readRaw(void* data, std::size_t size);

    Mode m_mode = Mode::Write;
    DmDocument* m_document = nullptr;
    std::uint32_t m_classVersion = 0;
    std::uint32_t m_formatVersion = kFormatVersion;
    bool m_deferPostLoad = false;

    std::ostream* m_out = nullptr;
    std::istream* m_in = nullptr;
    std::ostringstream m_ownedOut;
    std::istringstream m_ownedIn;
};

#endif // OCDBINARYFILER_H
