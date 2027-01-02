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

/// @file DmDictionary.h
/// @brief 命名字典对象（NOD 与子字典，对齐 AutoCAD AcDbDictionary）及其文档对象表

#ifndef DMDICTIONARY_H
#define DMDICTIONARY_H

#include <cstddef>
#include <map>
#include <unordered_map>
#include <vector>

#include <QString>

#include "DmObject.h"
#include "TableBase.h"

/// @brief 命名字典对象：以字符串键映射 DmObjectId，支撑 NOD 与 ACAD_LAYOUT 等扩展字典树
class DmDictionary : public DmObject
{
    TYPESYSTEM_HEADER();

public:
    static const QString kAcadLayoutKey; ///< 布局子字典在 NOD 中的标准键名 "ACAD_LAYOUT"

    DmDictionary() = default;
    DmDictionary(const DmDictionary& other);
    DmDictionary& operator=(const DmDictionary& other);
    ~DmDictionary() override = default;

    /// @brief 克隆字典（不继承 ID、所属表与保留标记）
    DmDictionary* clone() const;

    /// @brief 查询键对应的对象 ID；不存在时返回空 ID
    DmObjectId getAt(const QString& key) const;

    /// @brief 查询键对应的活对象指针
    template <typename T = DmObject>
    T* getObjectAt(const QString& key) const
    {
        return getAt(key).resolve<T>();
    }

    /// @brief 是否包含指定键
    bool contains(const QString& key) const;

    /// @brief 设置或覆盖键值映射
    /// @return 若值实际发生变化返回 true（空键返回 false）
    bool setAt(const QString& key, DmObjectId objectId);

    /// @brief 移除指定键
    /// @return 若键存在并已移除返回 true
    bool remove(const QString& key);

    /// @brief 清空全部键值映射
    void clear();

    /// @brief 当前条目数量
    std::size_t count() const noexcept { return m_entries.size(); }

    /// @brief 是否为空字典
    bool empty() const noexcept { return m_entries.empty(); }

    /// @brief 获取全部键值映射的只读引用
    const std::map<QString, DmObjectId>& entries() const noexcept { return m_entries; }

    /// @brief 是否为内置保留字典（如 NOD、"ACAD_LAYOUT"）
    bool isReserved() const noexcept { return m_reserved; }

    /// @brief 设置内置保留标记
    void setReserved(bool reserved) noexcept { m_reserved = reserved; }

    /// @brief 获取父字典对象 ID（根字典 NOD 为空）
    DmObjectId ownerDictionaryId() const noexcept { return m_ownerDictId; }

    /// @brief 设置父字典对象 ID
    void setOwnerDictionaryId(DmObjectId id) noexcept { m_ownerDictId = id; }

    std::unique_ptr<IDmMemento> captureMemento() const override;
    void swapMemento(IDmMemento& memento) override;

    void saveStream(OutputStream& wrt) const override;
    void restoreStream(InputStream& reader, const std::vector<PAIR>& revs) override;
    void restoreStreamWithRev(InputStream& rdr, int rev) override;
    void restoreStream(InputStream& rdr) override;

private:
    void notifyChanged();

    std::map<QString, DmObjectId> m_entries; ///< 有序键值映射
    DmObjectId m_ownerDictId;                ///< 父字典对象 ID
    bool m_reserved = false;                 ///< 是否为内置保留字典
};

/// @brief 字典对象表：将文档内所有 DmDictionary 纳入统一 Undo/Redo 与 GC 管理
class DmDictionaryTable : public IDmObjectTable
{
public:
    using iterator = FilterIterator<std::vector<DmDictionary*>::iterator>;
    using const_iterator = FilterIterator<std::vector<DmDictionary*>::const_iterator>;

    DmDictionaryTable() = default;
    ~DmDictionaryTable() override;

    void startModify(DmObject* obj) override;
    void setObjectErased(DmObject* obj, bool erased) override;
    void onObjectModified(DmObject* obj) override;
    void destroyObject(DmObject* obj) override;
    DmTableKind tableKind() const override { return DmTableKind::Dictionary; }

    /// @brief 经 Undo 引擎添加字典
    bool add(DmDictionary* dict);
    /// @brief 直接添加字典（不产生 Undo 记录）
    bool add_direct(DmDictionary* dict);
    /// @brief 通过 ID 逻辑删除字典（保留字典禁止删除）
    void remove(DmObjectId id);
    /// @brief 逻辑删除字典（保留字典禁止删除）
    void remove(DmDictionary* dict);
    /// @brief 直接物理删除字典（保留字典禁止删除）
    bool remove_direct(DmDictionary* dict);
    /// @brief 直接删除全部字典并注销句柄
    void clear_direct();
    /// @brief 仅物理删除非保留字典，保留字典保持原位
    void clearNonReserved_direct();

    /// @brief 按 ID 查找字典（含已逻辑删除但尚未物理 GC 的字典）
    DmDictionary* find(DmObjectId id);
    const DmDictionary* find(DmObjectId id) const;

    /// @brief 获取未删除字典数量（O(1)）
    unsigned int count() const noexcept { return m_liveCount; }

    iterator begin();
    iterator end();
    const_iterator begin() const;
    const_iterator end() const;

private:
    bool destroyUnchecked(DmDictionary* dict);

    std::vector<DmDictionary*> m_dicts;                      ///< 字典列表（含已逻辑删除记录）
    std::unordered_map<DmObjectId, DmDictionary*> m_byId;    ///< ID 索引
    unsigned int m_liveCount = 0;                            ///< 未删除字典计数
};

#endif // DMDICTIONARY_H
