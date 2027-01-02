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

/// @file IDmFiler.h
/// @brief 统一对象序列化与引用收集接口（对齐 AutoCAD AcDbDwgFiler）

#ifndef IDMFILER_H
#define IDMFILER_H

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <QString>

#include "Datamodel.h"
#include "DmColor.h"
#include "DmObjectId.h"
#include "DmPen.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

class DmDocument;
class DmLineType;

/// @brief 统一对象读写与引用收集抽象接口
/// @details 所有 DmObject 派生类仅需实现 filerOut(IDmFiler&) const 与 filerIn(IDmFiler&)，
///          即可同时服务于二进制存盘（OcdBinaryFiler）与零硬编码引用提取（DmReferenceFiler）
class IDmFiler
{
public:
    /// @brief 归档器工作模式
    enum class Mode
    {
        Read,             ///< 反序列化读取模式
        Write,            ///< 序列化写出模式
        ReferenceCollect  ///< 仅收集对象引用 ID 模式
    };

    virtual ~IDmFiler() = default;

    /// @brief 获取当前归档器模式
    virtual Mode mode() const noexcept = 0;

    /// @brief 是否处于读取模式
    bool isReading() const noexcept { return mode() == Mode::Read; }

    /// @brief 是否处于写出模式
    bool isWriting() const noexcept { return mode() == Mode::Write; }

    /// @brief 是否处于引用收集模式
    bool isCollectingReferences() const noexcept { return mode() == Mode::ReferenceCollect; }

    /// @brief 获取当前关联的文档指针（用于读盘时预建前向引用 Stub；单对象往返时可为空）
    virtual DmDocument* document() const noexcept { return nullptr; }

    /// @brief 获取当前记录的类数据版本（主要供自定义实体 restoreData 使用）
    virtual std::uint32_t classVersion() const noexcept { return 0; }

    /// @brief 获取当前封包格式版本
    virtual std::uint32_t formatVersion() const noexcept { return 0; }

    /// @brief 是否将派生状态重建（包围盒、update、代理图形解码）延迟到全文档加载完成后执行
    /// @return 整文档读盘时返回 true，单对象内存往返时返回 false
    virtual bool deferPostLoad() const noexcept { return false; }

    // ---- 标量与基础值写出 ----
    virtual void writeBool(bool v) = 0;
    virtual void writeInt32(std::int32_t v) = 0;
    virtual void writeUInt32(std::uint32_t v) = 0;
    virtual void writeUInt64(std::uint64_t v) = 0;
    virtual void writeDouble(double v) = 0;
    virtual void writeString(const std::string& utf8) = 0;
    virtual void writeBytes(std::span<const std::byte> bytes) = 0;
    virtual void writePoint3d(const GePoint3d& p) = 0;
    virtual void writeVector3d(const GeVector3d& v) = 0;
    virtual void writeColor(const DmColor& c) = 0;

    // ---- 标量与基础值读入 ----
    virtual bool readBool() = 0;
    virtual std::int32_t readInt32() = 0;
    virtual std::uint32_t readUInt32() = 0;
    virtual std::uint64_t readUInt64() = 0;
    virtual double readDouble() = 0;
    virtual std::string readString() = 0;
    virtual std::vector<std::byte> readBytes() = 0;
    virtual GePoint3d readPoint3d() = 0;
    virtual GeVector3d readVector3d() = 0;
    virtual DmColor readColor() = 0;

    // ---- 强语义对象引用（对齐 AutoCAD AcDbDwgFiler） ----
    virtual void writeHardPointerId(DmObjectId id) = 0;
    virtual void writeSoftPointerId(DmObjectId id) = 0;
    virtual void writeHardOwnershipId(DmObjectId id) = 0;
    virtual void writeSoftOwnershipId(DmObjectId id) = 0;

    virtual DmObjectId readHardPointerId() = 0;
    virtual DmObjectId readSoftPointerId() = 0;
    virtual DmObjectId readHardOwnershipId() = 0;
    virtual DmObjectId readSoftOwnershipId() = 0;

    // ---- 非虚便捷包装（统一路由至上述纯虚方法，确保 DmReferenceFiler 完整捕获引用） ----

    /// @brief 以 UTF-8 写出 QString
    void writeQString(const QString& s)
    {
        const QByteArray utf8 = s.toUtf8();
        writeString(std::string(utf8.constData(), static_cast<std::size_t>(utf8.size())));
    }

    /// @brief 按 UTF-8 读回 QString
    QString readQString()
    {
        const std::string utf8 = readString();
        return QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size()));
    }

    /// @brief 写出强类型硬指针引用
    template <typename T>
    void writeHardPointerId(DmTypedId<T> id)
    {
        writeHardPointerId(id.untyped());
    }

    /// @brief 写出强类型软指针引用
    template <typename T>
    void writeSoftPointerId(DmTypedId<T> id)
    {
        writeSoftPointerId(id.untyped());
    }

    /// @brief 写出强类型硬所有权引用
    template <typename T>
    void writeHardOwnershipId(DmTypedId<T> id)
    {
        writeHardOwnershipId(id.untyped());
    }

    /// @brief 写出强类型软所有权引用
    template <typename T>
    void writeSoftOwnershipId(DmTypedId<T> id)
    {
        writeSoftOwnershipId(id.untyped());
    }

    /// @brief 读回强类型硬指针引用
    template <typename T>
    DmTypedId<T> readHardPointerTypedId()
    {
        return DmTypedId<T>(readHardPointerId());
    }

    /// @brief 读回强类型软指针引用
    template <typename T>
    DmTypedId<T> readSoftPointerTypedId()
    {
        return DmTypedId<T>(readSoftPointerId());
    }

    /// @brief 读回强类型硬所有权引用
    template <typename T>
    DmTypedId<T> readHardOwnershipTypedId()
    {
        return DmTypedId<T>(readHardOwnershipId());
    }

    /// @brief 读回强类型软所有权引用
    template <typename T>
    DmTypedId<T> readSoftOwnershipTypedId()
    {
        return DmTypedId<T>(readSoftOwnershipId());
    }

    /// @brief 写出画笔（有效性、颜色、线宽、强类型线型硬指针引用）
    void writePen(const DmPen& pen)
    {
        writeBool(pen.isValid());
        writeColor(pen.getColor());
        writeInt32(static_cast<std::int32_t>(pen.getWidth()));
        writeHardPointerId(pen.lineTypeId());
    }

    /// @brief 读回画笔（线型 ID 走硬指针前向 Stub 解析）
    DmPen readPen()
    {
        const bool valid = readBool();
        const DmColor color = readColor();
        const auto width = static_cast<DM::LineWidth>(readInt32());
        const DmTypedId<DmLineType> lineTypeId = readHardPointerTypedId<DmLineType>();
        DmPen pen(color, width, lineTypeId);
        pen.setValid(valid);
        return pen;
    }
};

#endif // IDMFILER_H
