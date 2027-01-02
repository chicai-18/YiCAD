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


/// @file DmBlock.h
/// @brief 图块定义类，块参照使用的模板，包含实体集合

#ifndef DMBLOCK_H
#define DMBLOCK_H

#include <cstdint>
#include <QSet>

#include "DmSymbolTableRecord.h"
#include "EntityTable.h"
#include "IGiDrawable.h"

class DmAttributeDefinition;
class DmDocumentTransfer;
class DmLayout;

/// @brief 块定义种类（对齐 AutoCAD：普通块 / 模型空间块 / 图纸空间块）
enum class DmBlockKind : std::uint8_t
{
    Normal     = 0,  ///< 普通用户/内部块定义
    ModelSpace = 1,  ///< 模型空间保留块（*Model_Space）
    PaperSpace = 2,  ///< 图纸空间保留块（*Paper_Space / *Paper_SpaceN）
};

/// @brief 图块定义数据结构
struct DmBlockData
{
    DmBlockData() = default;

    DmBlockData(const QString& name, const GePoint3d& basePoint, bool frozen, const QString& path = "", const QString& modify = "");

    bool isValid() const;

    QString name;
    GePoint3d basePoint = GePoint3d::kOrigin;

    QString pathName;
    QString modifyDate;
    bool isMidify = false;
    bool frozen = false;               ///< 冻结标志
    bool visibleInBlockList = true;    ///< 是否在块列表中可见
    bool selectedInBlockList = false;  ///< 是否在块列表中被选中
    DmBlockKind kind = DmBlockKind::Normal; ///< 块种类
    DmTypedId<DmLayout> layoutId;           ///< 关联布局 ID（仅空间块使用）
};

/// @brief 图块定义
/// 块参照使用的模板
class DmBlock : public DmSymbolTableRecord, public IGiDrawable
{
    TYPESYSTEM_HEADER();
    friend class DmBlockTable;

public:
    DmBlock();
    /// @param doc 该块所属的文档
    /// @param blockData 块的定义数据
    DmBlock(DmDocument* doc, const DmBlockData& d);

    virtual ~DmBlock();

    DmBlock* clone() const;
    void setDocument(DmDocument* pDoc) override;

    /// @brief 在 transfer 的目标文档里复制一份本块定义
    /// @details 新块属于目标文档，块内图元逐个克隆、换新 id 并改归目标文档（嵌套的块随之复制进目标文档）。
    ///          与 clone() 不同，新块不与本块共用图元。返回的块还没有放进目标文档的块表
    DmBlock* copyInto(DmDocumentTransfer& transfer) const;

    QString getPath() const;
    void setPath(const QString& path);

    QString getModifyDate();
    void setModifyDate(const QString& date);

    bool blockIsModify();
    void setBlockIsModify(bool is);
    /// @return 该块的名称（名称是该块的唯一标识）
    QString name() const override;

    /// @return 该块的基点
    GePoint3d getBasePoint() const;
    void setBasePoint(const GePoint3d& pt);

    //bool save(bool isAutoSave = false);

    //bool saveAs(const QString& filename, const QString& formatType, bool force = false);

    //bool open(const QString&);

    bool loadTemplate(const QString&);

    // 为块设置新名称，仅供块列表调用以保证块名唯一。
    void setName(const QString& n) override;

    /// @brief 获取块种类
    DmBlockKind kind() const noexcept { return data.kind; }
    /// @brief 设置块种类
    void setKind(DmBlockKind k) noexcept { data.kind = k; }
    /// @brief 是否为模型空间保留块（*Model_Space）
    bool isModelSpace() const noexcept { return data.kind == DmBlockKind::ModelSpace; }
    /// @brief 是否为图纸空间保留块（*Paper_Space / *Paper_SpaceN）
    bool isPaperSpace() const noexcept { return data.kind == DmBlockKind::PaperSpace; }
    /// @brief 是否为空间块（模型空间或任意图纸空间）
    bool isSpaceBlock() const noexcept { return data.kind != DmBlockKind::Normal; }

    /// @brief 获取关联布局强类型 ID（仅空间块使用）
    DmTypedId<DmLayout> layoutId() const noexcept { return data.layoutId; }
    /// @brief 设置关联布局强类型 ID
    void setLayoutId(DmTypedId<DmLayout> id) noexcept { data.layoutId = id; }

    /// @retval true 该块已冻结（不可见）
    /// @retval false 该块未冻结（可见）
    bool isFrozen() const;

    // 切换该块的可见状态。
    // 未冻结则冻结，已冻结则解冻。
    void toggle();

    /// 冻结或解冻该块。
    /// @param freeze true 表示冻结，false 表示解冻
    void freeze(bool freeze);

    /// 设置该块在块列表中的可见性
    /// @param v true 表示可见，false 表示不可见
    void visibleInBlockList(bool v);

    /// @brief 返回该块在块列表中的可见性
    bool isVisibleInBlockList() const;

    /// @brief 设置该块在块列表中的选中状态
    /// @param v true 表示选中，false 表示取消选中
    void selectedInBlockList(bool v);

    /// @brief 返回该块在块列表中的选中状态
    bool isSelectedInBlockList() const;

    QStringList findNestedInsert(const QString& bName);

    /// @brief 递归收集当前块及其所有嵌套块的名称（包括自身）
    /// @param[out] names 输出的块名称列表
    /// @param[in,out] visited 已访问的块名称集合，用于防止循环嵌套
    void collectNestedBlockNames(QStringList& names, QSet<QString>& visited);

    /// @brief 是否包含属性定义
    bool hasAttributeDefinitions() const;

    /// @brief 获得块中的属性定义
    std::list<DmAttributeDefinition*> getAttributeDefinitions() const;

    EntityTable& getEntityTable() { return m_entityTable; }
    const EntityTable& getEntityTable() const { return m_entityTable; }

    /// @brief 经 GI 描述块定义（块坐标系）：各实体按自己的属性嵌套绘制
    /// @details 块参照经 drawShared 引用它。属性定义不画，与块参照原先生成子实体时跳过属性定义一致
    void worldDraw(IGiWorldDraw& wd) const override;

    /// @brief 捕获块定义元数据备忘录（仅含 DmBlockData，绝不触碰 m_entityTable）
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与块定义元数据备忘录原位交换（保持块内实体地址与表内容不变）
    void swapMemento(IDmMemento& memento) override;

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;

    /// @brief 取出读盘阶段暂存的所属实体 ID 列表（供 OcdBinaryFiler Phase 3 挂载）
    std::vector<DmObjectId> takePendingEntityIds() { return std::move(m_pendingEntityIds); }
    /// @brief 只读访问读盘阶段暂存的所属实体 ID 列表
    const std::vector<DmObjectId>& pendingEntityIds() const noexcept { return m_pendingEntityIds; }

protected:
    DmBlockData data;

private:
    EntityTable              m_entityTable;      ///< 图块的实体集
    std::vector<DmObjectId>  m_pendingEntityIds; ///< 读盘阶段暂存的块内实体 ID 列表

};

#endif
