/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */


/// @file DmObject.h
/// @brief CAD 对象基类，提供ID管理、删除标记、文档关联和持久化支持

#ifndef DMOBJECT_H
#define DMOBJECT_H

#include "MetaType.h"
#include "DmObjectId.h"
#include <cstdint>
#include <map>
#include <memory>
#include <vector>
#include <QString>

class DmDocument;
class IDmFiler;
class IDmObjectTable;
struct IDmMemento;
struct DmObjectBaseState;

/// @brief CAD 对象基类，封装标识、删除标记和统一归档接口
class DmObject : public MetaType
{
    TYPESYSTEM_HEADER();

public:
    DmObject() = default;
    /// @brief 拷贝构造：新对象不继承原对象的 ID、所属表指针、删除标记与修订号
    /// @details 加入目标表时由目标表重新分配唯一 ID 并绑定 ownerTable()
    DmObject(const DmObject& other);
    /// @brief 拷贝赋值：保留目标对象自身所属表指针
    DmObject& operator=(const DmObject& other);

    /// @brief 判断对象是否已被标记为删除
    /// @return 已删除返回 true，否则返回 false
    bool isErased() const;

    /// @brief 获取对象运行时标识（8 字节按值返回）
    /// @return 运行时对象标识
    DmObjectId getId() const noexcept;

    /// @brief 获取对象运行时标识（AutoCAD 风格别名）
    /// @return 运行时对象标识
    DmObjectId objectId() const noexcept { return m_objectId; }

    /// @brief 获取对象持久句柄（未入文档时为空句柄）
    /// @return 64 位持久句柄
    DmHandle handle() const noexcept { return m_objectId.handle(); }

    /// @brief 重置对象标识（仅清空运行时引用，不注销文档句柄表）
    void resetId() noexcept;

    /// @brief 获取所属文档指针
    /// @return 文档指针，可能为 nullptr
    DmDocument* getDocument() const;

    /// @brief 设置所属文档
    /// @param pDoc 文档指针
    virtual void setDocument(DmDocument* pDoc)
    {
        m_pDocument = pDoc;
    }

    /// @brief 更新对象状态，由继承类实现具体逻辑
    /// @details 重写的版本开头要递增修订号（bumpRevision），见 revision()
    virtual void update()
    {
        bumpRevision();
    }

    /// @brief 捕获当前对象的内存状态快照（Undo/Redo 专用，不走序列化归档）
    /// @return 堆分配的备忘录对象
    virtual std::unique_ptr<IDmMemento> captureMemento() const;

    /// @brief 与备忘录原位交换对象状态（Undo/Redo/Rollback 统一对称路径）
    /// @param memento 待交换的备忘录；调用后 *this 持有原状态，memento 持有交换前状态
    virtual void swapMemento(IDmMemento& memento);

    /// @brief 获取对象所属的文档对象表（模型空间、某个 DmBlock 的实体表或符号表）
    IDmObjectTable* ownerTable() const { return m_ownerTable; }

    /// @brief 绑定所属对象表（表在加入对象时调用）
    void setOwnerTable(IDmObjectTable* table) { m_ownerTable = table; }

    /// @brief 设置删除标记
    /// @param erased 是否标记为已删除
    void setErased(bool erased);

    /// @brief 修订号：单调递增，登记变更（DmChangeTracker）与 update() 时递增
    /// @details 图形系统记下生成图形时的修订号，校验时（YICAD_GS_VERIFY=1）发现对不上，
    ///          说明有人改了对象却没有登记（RENDER_PLAN.md 第 4.3.6 节）。不存盘
    std::uint64_t revision() const { return m_revision; }

    /// @brief 递增修订号（开启 YICAD_UNDO_VERIFY=1 时同步校验对象是否已登记到活动事务）
    void bumpRevision();

    /// @brief 获取扩展属性（XData）；键不存在时返回空 QString
    QString getUserDefVar(const QString& key) const;

    /// @brief 获取扩展属性的全部键名
    std::vector<QString> getAllKeys() const;

    /// @brief 设置扩展属性（键已存在时覆写）
    void setUserDefVar(QString key, QString val);

    /// @brief 删除指定键的扩展属性
    void delUserDefVar(QString key);

    /// @brief 序列化对象数据到归档器（同时服务于存盘与引用收集）
    /// @param filer 目标归档器
    virtual void filerOut(IDmFiler& filer) const;

    /// @brief 从归档器反序列化对象数据
    /// @param filer 来源归档器
    virtual void filerIn(IDmFiler& filer);

    /// @brief 整文档读盘挂载完所有表后执行的后处理钩子（如重算包围盒、update、解码代理图形）
    virtual void postLoadFinalize() {}

protected:
    /// @brief 捕获 DmObject 基类公共状态
    DmObjectBaseState captureObjectBase() const;

    /// @brief 与基类状态快照原位交换
    void swapObjectBase(DmObjectBaseState& state);

    /// @brief 仅递增修订号，不触发写屏障校验（供变更跟踪器连带标记所属块缓存等场景使用）
    void bumpRevisionUnchecked() { ++m_revision; }

    friend class DmHandleTable;
    friend class DmChangeTracker;

private:
    /// @brief 绑定对象运行时标识（仅友元类 DmHandleTable 可调用）
    /// @param id 新的运行时标识
    void setObjectId(DmObjectId id) noexcept;

protected:
    DmObjectId m_objectId;              ///< 运行时对象标识（8 字节 Stub 指针）
    DmDocument* m_pDocument = nullptr;  ///< 对象所属文档
    IDmObjectTable* m_ownerTable = nullptr; ///< 所属对象表（不拥有）
    bool m_bIsErased = false;           ///< 标记是否已删除，已删除对象不立即从内存释放
    std::uint64_t m_revision = 0;       ///< 修订号，见 revision()
    std::map<QString, QString> m_varList; ///< 对象扩展属性集合（类似于 AutoCAD 的 XData）
};

#endif // DMOBJECT_H
