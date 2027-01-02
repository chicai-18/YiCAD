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

/// @file DmDimensionStyleTable.h
/// @brief 标注样式表，管理文档中所有标注样式

#ifndef DMDIMENSIONSTYLETABLE_H
#define DMDIMENSIONSTYLETABLE_H

#include "DmBlockTable.h"
#include "DmDimensionStyle.h"
#include "DmPen.h"
#include "DmSymbolTable.h"

class DmBlock;
class DmDocument;

/// @brief 标注样式表（薄派生自泛型 DmSymbolTable<DmDimensionStyle>）
/// @details 表中可能包含名字相同但 id 不同的样式，但相同名字的样式只能有一个是未删除的，这需要外部保证；
///          保留记录为 "ISO-25"
class DmDimensionStyleTable : public DmSymbolTable<DmDimensionStyle>
{
public:
    DmDimensionStyleTable() = default;
    ~DmDimensionStyleTable() override = default;

    void setDocument(DmDocument* pDoc) override;
    DmTableKind tableKind() const override { return DmTableKind::DimensionStyle; }

    /// @brief 补上新文档自带而表里缺少的条目：标注箭头块与 "ISO-25" 标注样式
    /// @details 已有的同名条目不动；没有当前标注样式时以 "ISO-25" 为当前。"ISO-25" 取
    ///          "Standard" 文字样式，所以要在文字样式表补齐之后调用
    void addMissingDefaults();

    /// @brief 获取箭头块表
    DmBlockTable* getArrowBlocks();

protected:
    void notifyTableChanged() const override;

private:
    /// @brief 初始化箭头块（块表里已有的同名块保留）
    void initArrowBlocks();
    /// @brief 把箭头块放进块表；块表里已有同名的块时丢弃它
    void addArrowBlock(DmBlock* blk);
    /// @brief 创建填充圆
    void createFillCircle(DmBlock* blk, const DmPen& pen, const GePoint3d& center, double r);
};

#endif
