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

/// @file DmSymbolTableRecord.h
/// @brief 符号表记录抽象基类（对齐 AutoCAD AcDbSymbolTableRecord）

#ifndef DMSYMBOLTABLERECORD_H
#define DMSYMBOLTABLERECORD_H

#include <QString>

#include "DmObject.h"

/// @brief 符号表记录统一抽象基类：统一名称访问、校验与保留记录标记
class DmSymbolTableRecord : public DmObject
{
    TYPESYSTEM_HEADER();

public:
    DmSymbolTableRecord() = default;

    /// @brief 拷贝构造：克隆产生的新对象不继承原记录的保留标记
    DmSymbolTableRecord(const DmSymbolTableRecord& other);

    /// @brief 拷贝赋值：保留目标对象自身的保留标记
    DmSymbolTableRecord& operator=(const DmSymbolTableRecord& other);

    ~DmSymbolTableRecord() override = default;

    /// @brief 获取记录名称
    virtual QString name() const = 0;

    /// @brief 设置记录名称（子类实现需在修改后调用 notifyOwnerNameChanged()）
    virtual void setName(const QString& newName) = 0;

    /// @brief 兼容旧命名的名称访问器
    QString getName() const { return name(); }

    /// @brief 是否为文档内置保留记录（保留记录禁止删除与改名）
    virtual bool isReserved() const noexcept { return m_reserved; }

    /// @brief 设置内置保留标记
    void setReserved(bool reserved) noexcept { m_reserved = reserved; }

    /// @brief 带校验的重命名：拒绝保留记录、空名及同表活记录重名冲突
    /// @param newName 目标新名称
    /// @return 重命名成功（或与原名相同）返回 true，否则返回 false
    virtual bool setNameValidated(const QString& newName);

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;

protected:
    /// @brief 通知所属符号表重建按名查找索引
    void notifyOwnerNameChanged();

private:
    bool m_reserved = false; ///< 是否为表内保留记录
};

#endif // DMSYMBOLTABLERECORD_H
