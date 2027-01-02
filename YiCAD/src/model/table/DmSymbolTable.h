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

/// @file DmSymbolTable.h
/// @brief 泛型符号表基类模板（对齐 AutoCAD AcDbSymbolTable）

#ifndef DMSYMBOLTABLE_H
#define DMSYMBOLTABLE_H

#include <algorithm>
#include <cstdint>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include <QHashFunctions>
#include <QString>

#include "DmSymbolTableRecord.h"
#include "TableBase.h"

class DmBlock;
enum class DmSymbolTableKind : std::uint8_t;

/// @brief 符号表非模板桥接基类：隔离 DmDocument.h 依赖并承接记录改名通知
class DmSymbolTableBase : public IDmObjectTable
{
public:
    /// @brief 记录名称发生变化时重建所属表的按名查找索引
    virtual void onRecordNameChanged(DmSymbolTableRecord* record) = 0;

    /// @brief 检查除 exclude 外是否已存在同名的未删除记录
    virtual bool hasLiveNameConflict(const QString& name, const DmSymbolTableRecord* exclude) const = 0;

protected:
    DmObjectId docBindNew(DmObject* obj) const;
    void docDetachDestroyed(DmObjectId id) const;
    void docRecordAdd(DmObject* obj);
    void docRecordRemove(DmObject* obj);
    void docRecordModify(DmObject* obj);
    void docRecordActivate(DmObject* obj);
    void docTouchTable(DmSymbolTableKind kind) const;
    void docTouchBlock(const DmBlock* block) const;
    void docDestroyBlock(const DmBlock* block) const;
};

/// @brief 泛型符号表模板：统一管理保序存储、按 ID/名称索引、保留保护、激活项与 Undo/GC 衔接
/// @tparam TRecord 继承自 DmSymbolTableRecord 的具体记录类型
template <typename TRecord>
class DmSymbolTable : public DmSymbolTableBase
{
    static_assert(std::is_base_of_v<DmSymbolTableRecord, TRecord>,
                  "DmSymbolTable 的记录类型必须派生自 DmSymbolTableRecord");

public:
    using iterator = FilterIterator<typename std::vector<TRecord*>::iterator>;
    using const_iterator = FilterIterator<typename std::vector<TRecord*>::const_iterator>;

    DmSymbolTable() = default;

    ~DmSymbolTable() override
    {
        // 子类（如 DmBlockTable）应在自身析构函数中先调用 clear_direct()，
        // 此处仅做兜底释放，避免基类析构期触发虚函数分发
        for (TRecord* rec : m_records)
        {
            delete rec;
        }
        m_records.clear();
        m_byId.clear();
        m_byName.clear();
        m_activeId = DmTypedId<TRecord>{};
        m_liveCount = 0;
    }

    // ---- IDmObjectTable 接口实现 ----

    void startModify(DmObject* obj) override
    {
        if (!m_pDoc || !obj)
        {
            return;
        }
        docRecordModify(obj);
        notifyRecordChanged(static_cast<TRecord*>(obj));
    }

    void setObjectErased(DmObject* obj, bool erased) override
    {
        auto* record = static_cast<TRecord*>(obj);
        if (!record || record->isErased() == erased)
        {
            return;
        }
        record->setErased(erased);
        if (erased)
        {
            if (m_liveCount > 0)
            {
                --m_liveCount;
            }
            if (m_activeId == DmTypedId<TRecord>(record->getId()))
            {
                m_activeId = DmTypedId<TRecord>{};
            }
        }
        else
        {
            ++m_liveCount;
        }
        rebuildNameIndex();
        notifyRecordChanged(record);
    }

    void onObjectModified(DmObject* obj) override
    {
        if (!obj)
        {
            return;
        }
        obj->update();
        rebuildNameIndex();
        notifyRecordChanged(static_cast<TRecord*>(obj));
    }

    void destroyObject(DmObject* obj) override
    {
        destroyRecordUnchecked(static_cast<TRecord*>(obj));
    }

    DmObject* getActiveObject() const override
    {
        return m_activeId.get();
    }

    void setActiveObjectDirect(DmObject* obj) override
    {
        m_activeId = obj ? DmTypedId<TRecord>(obj->getId()) : DmTypedId<TRecord>{};
        notifyActiveChanged();
    }

    // ---- 公共增删改查与激活接口 ----

    /// @brief 经 Undo 引擎添加记录
    bool add(TRecord* record)
    {
        if (!m_pDoc || !record)
        {
            return false;
        }
        DmObjectId id = record->getId();
        if (!id.isValid() || id.document() != m_pDoc)
        {
            id = docBindNew(record);
        }
        if (find(id) != nullptr)
        {
            return false;
        }
        // 先记录 AddObjectOp，再执行 add_direct 避免写屏障误报
        docRecordAdd(record);
        return add_direct(record);
    }

    /// @brief 直接添加记录（不产生 Undo 记录）
    bool add_direct(TRecord* record)
    {
        if (!m_pDoc || !record)
        {
            return false;
        }
        DmObjectId id = record->getId();
        if (!id.isValid() || id.document() != m_pDoc)
        {
            id = docBindNew(record);
        }
        if (m_byId.find(id) != m_byId.end())
        {
            return false;
        }
        if (record->getDocument() != m_pDoc)
        {
            record->setDocument(m_pDoc);
        }
        record->setOwnerTable(this);
        m_byId[id] = record;
        m_records.emplace_back(record);
        if (!record->isErased())
        {
            ++m_liveCount;
            m_byName.try_emplace(record->name(), record);
        }
        notifyRecordChanged(record);
        return true;
    }

    /// @brief 通过 ID 逻辑删除记录（保留记录禁止删除）
    void remove(DmObjectId id)
    {
        if (!m_pDoc)
        {
            return;
        }
        auto it = m_byId.find(id);
        if (it == m_byId.end() || isRecordReserved(it->second))
        {
            return;
        }
        docRecordRemove(it->second);
    }

    /// @brief 逻辑删除记录（保留记录禁止删除）
    virtual void remove(TRecord* record)
    {
        if (record)
        {
            remove(record->getId());
        }
    }

    /// @brief 直接物理删除记录（不产生 Undo 记录；保留记录禁止删除）
    bool remove_direct(TRecord* record)
    {
        if (!record || isRecordReserved(record))
        {
            return false;
        }
        return destroyRecordUnchecked(record);
    }

    /// @brief 直接删除全部记录并注销句柄（不产生 Undo 记录）
    void clear_direct()
    {
        // 先拷贝列表再清空，避免 onBeforeDestroyRecord 内访问容器出现不一致
        std::vector<TRecord*> records = std::move(m_records);
        m_records.clear();
        m_byId.clear();
        m_byName.clear();
        m_activeId = DmTypedId<TRecord>{};
        m_liveCount = 0;

        for (TRecord* rec : records)
        {
            if (!rec)
            {
                continue;
            }
            const DmObjectId id = rec->getId();
            onBeforeDestroyRecord(rec);
            docDetachDestroyed(id);
            delete rec;
        }
    }

    /// @brief 仅物理删除非保留记录，保留记录及其 Stub 保持原位
    void clearNonReserved_direct()
    {
        std::vector<TRecord*> kept;
        kept.reserve(m_records.size());
        std::vector<TRecord*> toDelete;
        for (TRecord* rec : m_records)
        {
            if (!rec)
            {
                continue;
            }
            if (isRecordReserved(rec))
            {
                kept.push_back(rec);
            }
            else
            {
                toDelete.push_back(rec);
            }
        }
        m_records = std::move(kept);

        for (TRecord* rec : toDelete)
        {
            const DmObjectId id = rec->getId();
            onBeforeDestroyRecord(rec);
            m_byId.erase(id);
            if (m_activeId == DmTypedId<TRecord>(id))
            {
                m_activeId = DmTypedId<TRecord>{};
            }
            docDetachDestroyed(id);
            delete rec;
        }

        m_liveCount = 0;
        for (TRecord* rec : m_records)
        {
            if (rec && !rec->isErased())
            {
                ++m_liveCount;
            }
        }
        rebuildNameIndex();
    }

    /// @brief 按名称 O(1) 查找未删除活记录
    TRecord* find(const QString& name)
    {
        auto it = m_byName.find(name);
        return (it == m_byName.end()) ? nullptr : it->second;
    }

    /// @brief 按名称 O(1) 查找未删除活记录（只读重载）
    const TRecord* find(const QString& name) const
    {
        auto it = m_byName.find(name);
        return (it == m_byName.end()) ? nullptr : it->second;
    }

    /// @brief 按 ID O(1) 查找记录（包含已逻辑删除但尚未物理 GC 的记录）
    TRecord* find(DmObjectId id)
    {
        auto it = m_byId.find(id);
        return (it == m_byId.end()) ? nullptr : it->second;
    }

    /// @brief 按 ID O(1) 查找记录（只读重载）
    const TRecord* find(DmObjectId id) const
    {
        auto it = m_byId.find(id);
        return (it == m_byId.end()) ? nullptr : it->second;
    }

    /// @brief 获取当前激活记录指针
    TRecord* getActive() const
    {
        return m_activeId.get();
    }

    /// @brief 获取当前激活记录强类型 ID
    DmTypedId<TRecord> activeId() const noexcept
    {
        return m_activeId;
    }

    /// @brief 按名称激活记录
    void activate(const QString& name)
    {
        activate(find(name));
    }

    /// @brief 经 Undo 引擎激活记录
    virtual void activate(TRecord* record)
    {
        if (!m_pDoc || !record || !find(record->getId()))
        {
            return;
        }
        docRecordActivate(record);
    }

    /// @brief 直接按名称激活记录（不产生 Undo 记录）
    void activate_direct(const QString& name)
    {
        activate_direct(find(name));
    }

    /// @brief 直接激活记录（不产生 Undo 记录）
    void activate_direct(TRecord* record)
    {
        m_activeId = record ? DmTypedId<TRecord>(record->getId()) : DmTypedId<TRecord>{};
    }

    /// @brief 获取未删除活记录数量（O(1)）
    unsigned int count() const noexcept
    {
        return m_liveCount;
    }

    iterator begin() { return iterator(m_records.begin(), m_records.end()); }
    iterator end() { return iterator(m_records.end()); }
    const_iterator begin() const { return const_iterator(m_records.begin(), m_records.end()); }
    const_iterator end() const { return const_iterator(m_records.end()); }

protected:
    /// @brief 表级别变更通知钩子
    virtual void notifyTableChanged() const {}

    /// @brief 单条记录变更通知钩子（默认转发至表级别）
    virtual void notifyRecordChanged(TRecord* /*record*/) const { notifyTableChanged(); }

    /// @brief 激活项变化通知钩子（默认转发至表级别）
    virtual void notifyActiveChanged() const { notifyTableChanged(); }

    /// @brief 记录物理销毁前的清理钩子（此时 record 仍有效，尚未 detachDestroyed 与 delete）
    virtual void onBeforeDestroyRecord(TRecord* record) { notifyRecordChanged(record); }

    /// @brief 判断记录是否为保留记录
    virtual bool isRecordReserved(const TRecord* record) const
    {
        return record && record->isReserved();
    }

    /// @brief 重建按名查找索引（同名冲突时保持首条活记录优先）
    void rebuildNameIndex()
    {
        m_byName.clear();
        for (TRecord* rec : m_records)
        {
            if (rec && !rec->isErased())
            {
                m_byName.try_emplace(rec->name(), rec);
            }
        }
    }

    void onRecordNameChanged(DmSymbolTableRecord* /*record*/) override
    {
        rebuildNameIndex();
    }

    bool hasLiveNameConflict(const QString& name, const DmSymbolTableRecord* exclude) const override
    {
        for (const TRecord* rec : m_records)
        {
            if (rec && rec != exclude && !rec->isErased() && rec->name() == name)
            {
                return true;
            }
        }
        return false;
    }

    /// @brief 严格按第 5 节第 2 条顺序销毁记录（不拦截保留标记，供 GC 与 remove_direct 共用）
    bool destroyRecordUnchecked(TRecord* record)
    {
        if (!record)
        {
            return false;
        }
        const DmObjectId id = record->getId();
        onBeforeDestroyRecord(record);
        auto it = std::find(m_records.begin(), m_records.end(), record);
        if (it != m_records.end())
        {
            m_records.erase(it);
        }
        m_byId.erase(id);
        if (!record->isErased() && m_liveCount > 0)
        {
            --m_liveCount;
        }
        if (m_activeId == DmTypedId<TRecord>(id))
        {
            m_activeId = DmTypedId<TRecord>{};
        }
        rebuildNameIndex();
        docDetachDestroyed(id);
        delete record;
        return true;
    }

protected:
    std::vector<TRecord*> m_records;                    ///< 保序记录列表（含已逻辑删除记录）
    std::unordered_map<DmObjectId, TRecord*> m_byId;    ///< 运行时 ID 索引（含已逻辑删除记录）
    std::unordered_map<QString, TRecord*> m_byName;     ///< 名称索引（仅含未删除活记录）
    DmTypedId<TRecord> m_activeId;                      ///< 当前激活记录强类型 ID
    unsigned int m_liveCount = 0;                       ///< 未删除活记录计数
};

#endif // DMSYMBOLTABLE_H
