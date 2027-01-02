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

/// @file DmReferenceFiler.h
/// @brief 引用收集归档器：零硬编码提取 DmObject 的四类对象引用 ID

#ifndef DMREFERENCEFILER_H
#define DMREFERENCEFILER_H

#include <vector>

#include "IDmFiler.h"

class DmDocument;
class DmObject;

/// @brief 仅收集对象引用 ID 的 IDmFiler 实现
/// @details 标量写操作全部为空操作，读操作抛出异常；
///          供跨文档迁移（DmDocumentTransfer）、符号表删除检查、PURGE 与依赖图使用
class DmReferenceFiler final : public IDmFiler
{
public:
    DmReferenceFiler() = default;

    Mode mode() const noexcept override { return Mode::ReferenceCollect; }

    // 标量写出为空操作
    void writeBool(bool) override {}
    void writeInt32(std::int32_t) override {}
    void writeUInt32(std::uint32_t) override {}
    void writeUInt64(std::uint64_t) override {}
    void writeDouble(double) override {}
    void writeString(const std::string&) override {}
    void writeBytes(std::span<const std::byte>) override {}
    void writePoint3d(const GePoint3d&) override {}
    void writeVector3d(const GeVector3d&) override {}
    void writeColor(const DmColor&) override {}

    // 引用收集模式下不允许读取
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

    void writeHardPointerId(DmObjectId id) override;
    void writeSoftPointerId(DmObjectId id) override;
    void writeHardOwnershipId(DmObjectId id) override;
    void writeSoftOwnershipId(DmObjectId id) override;

    DmObjectId readHardPointerId() override;
    DmObjectId readSoftPointerId() override;
    DmObjectId readHardOwnershipId() override;
    DmObjectId readSoftOwnershipId() override;

    /// @brief 清空已收集的全部引用
    void clear();

    /// @brief 获取硬指针引用列表
    const std::vector<DmObjectId>& hardPointers() const noexcept { return m_hardPointers; }
    /// @brief 获取软指针引用列表
    const std::vector<DmObjectId>& softPointers() const noexcept { return m_softPointers; }
    /// @brief 获取硬所有权引用列表
    const std::vector<DmObjectId>& hardOwnerships() const noexcept { return m_hardOwnerships; }
    /// @brief 获取软所有权引用列表
    const std::vector<DmObjectId>& softOwnerships() const noexcept { return m_softOwnerships; }

    /// @brief 返回硬指针与软指针合并列表
    std::vector<DmObjectId> allPointers() const;
    /// @brief 返回全部四类引用合并列表
    std::vector<DmObjectId> allReferences() const;

    /// @brief 是否已收集到指定目标 ID
    bool contains(DmObjectId targetId) const noexcept;

    /// @brief 收集单个对象持有的全部引用 ID
    static DmReferenceFiler collect(const DmObject& obj);

    /// @brief 判断单个对象是否引用了指定目标 ID
    static bool references(const DmObject& obj, DmObjectId targetId);

    /// @brief 判断文档内是否存在除 excludeOwner 外的对象引用了 targetId
    static bool isReferencedInDocument(const DmDocument& doc,
                                       DmObjectId targetId,
                                       const DmObject* excludeOwner = nullptr);

private:
    std::vector<DmObjectId> m_hardPointers;    ///< 硬指针引用
    std::vector<DmObjectId> m_softPointers;    ///< 软指针引用
    std::vector<DmObjectId> m_hardOwnerships;  ///< 硬所有权引用
    std::vector<DmObjectId> m_softOwnerships;  ///< 软所有权引用
};

#endif // DMREFERENCEFILER_H
