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
 * This file is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file DmBlockTable.h
/// @brief 块表，用来维护和管理文档中所有块模板与保留空间块

#ifndef DMBLOCKTABLE_H
#define DMBLOCKTABLE_H

#include <QString>

#include "DmBlock.h"
#include "DmSymbolTable.h"

class DmDocument;

/// @class DmBlockTable
/// @brief 块表（薄派生自泛型 DmSymbolTable<DmBlock>）
/// @details 统一维护用户块定义、标注箭头块以及内置保留空间块（*Model_Space / *Paper_Space）
class DmBlockTable : public DmSymbolTable<DmBlock>
{
public:
    static const QString kModelSpaceName; ///< 模型空间保留块名 "*Model_Space"
    static const QString kPaperSpaceName; ///< 默认图纸空间保留块名 "*Paper_Space"

public:
    DmBlockTable() = default;
    ~DmBlockTable() override;

    void setDocument(DmDocument* pDoc) override;
    DmTableKind tableKind() const override { return DmTableKind::Block; }

    /// @brief 确保内置保留空间块 *Model_Space 与 *Paper_Space 存在且标记正确（幂等）
    void ensureSpaceBlocks();

    /// @brief 读盘挂载后绑定已加载的内置空间块缓存指针与强类型 ID
    void bindSpaceBlocks(DmBlock* modelSpace, DmBlock* paperSpace);

    /// @brief 供导入前清空调用：仅保留 isReserved() 的内置空间块（*Model_Space / *Paper_Space），清除用户块、箭头块与用户布局空间块
    void clearForImport_direct();

    /// @brief 获取模型空间保留块（*Model_Space）
    DmBlock* modelSpaceBlock() const noexcept { return m_modelSpaceBlock; }
    /// @brief 获取默认图纸空间保留块（*Paper_Space）
    DmBlock* paperSpaceBlock() const noexcept { return m_paperSpaceBlock; }

    /// @brief 获取模型空间保留块强类型 ID
    DmTypedId<DmBlock> modelSpaceId() const noexcept { return m_modelSpaceId; }
    /// @brief 获取默认图纸空间保留块强类型 ID
    DmTypedId<DmBlock> paperSpaceId() const noexcept { return m_paperSpaceId; }

    /// @brief 生成新的唯一图纸空间块名（*Paper_Space0, *Paper_Space1, ...）
    QString newPaperSpaceName() const;

    /// @brief 按名称激活块（非事务直写，保持 UI 选块行为不触发写屏障）
    void activate(const QString& name);
    /// @brief 激活块（非事务直写，保持 UI 选块行为不触发写屏障）
    void activate(DmBlock* block) override;

    /// @brief 经 Undo 引擎添加块（若同名活块已存在则失败返回 false）
    virtual bool add(DmBlock* block, bool notify = true);

    /// @brief 重命名块（拒绝保留块、空间块、空名及重名冲突）
    virtual bool rename(DmBlock* block, const QString& name);

    /// @brief 生成一个新的唯一块名
    /// @param suggestion 新块名的建议前缀
    QString newName(const QString& suggestion = QString());

    /// @brief 切换指定名称块的冻结状态
    void toggle(const QString& name);
    /// @brief 切换指定块的冻结状态
    void toggle(DmBlock* block);

protected:
    void notifyRecordChanged(DmBlock* block) const override;
    void notifyActiveChanged() const override {}
    void onBeforeDestroyRecord(DmBlock* block) override;
    bool isRecordReserved(const DmBlock* block) const override;

private:
    DmBlock* m_modelSpaceBlock = nullptr;  ///< 模型空间保留块缓存
    DmBlock* m_paperSpaceBlock = nullptr;  ///< 默认图纸空间保留块缓存
    DmTypedId<DmBlock> m_modelSpaceId;     ///< 模型空间保留块强类型 ID
    DmTypedId<DmBlock> m_paperSpaceId;     ///< 默认图纸空间保留块强类型 ID
};

#endif
