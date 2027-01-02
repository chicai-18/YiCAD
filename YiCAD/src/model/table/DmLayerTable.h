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

/// @file DmLayerTable.h
/// @brief 图层表，管理文档中所有图层对象

#ifndef DMLAYERTABLE_H
#define DMLAYERTABLE_H

#include "DmLayer.h"
#include "DmSymbolTable.h"

/// @brief 图层表（薄派生自泛型 DmSymbolTable<DmLayer>）
/// @details 用来维护文档里的所有图层对象，保留记录为 "0" 层
class DmLayerTable : public DmSymbolTable<DmLayer>
{
public:
    DmLayerTable() = default;
    ~DmLayerTable() override = default;

    void setDocument(DmDocument* pDoc) override;
    DmTableKind tableKind() const override { return DmTableKind::Layer; }

    /// @brief 补上新文档自带而表里缺少的 "0" 图层
    /// @details 已有的同名图层不动并标记为保留；没有当前图层时以 "0" 为当前
    void addMissingDefaults();

protected:
    void notifyTableChanged() const override;
};

#endif
