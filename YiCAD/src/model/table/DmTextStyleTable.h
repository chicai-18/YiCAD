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

/// @file DmTextStyleTable.h
/// @brief 文字样式表，管理文档中所有文字样式

#ifndef DMTEXTSTYLETABLE_H
#define DMTEXTSTYLETABLE_H

#include <memory>

#include "DmSymbolTable.h"
#include "DmTextStyle.h"

class DmDocument;

/// @brief 文字样式表（薄派生自泛型 DmSymbolTable<DmTextStyle>）
/// @details 用来管理文档中所有的文字样式，保留记录为 "Standard"
class DmTextStyleTable : public DmSymbolTable<DmTextStyle>
{
public:
    DmTextStyleTable() = default;
    ~DmTextStyleTable() override = default;

    void setDocument(DmDocument* pDoc) override;
    DmTableKind tableKind() const override { return DmTableKind::TextStyle; }

    /// @brief 补上新文档自带而表里缺少的 "Standard" 文字样式
    /// @details 已有的同名样式不动并标记为保留；没有当前文字样式时以 "Standard" 为当前
    void addMissingDefaults();

    /// @brief 获得默认文字样式，可以绘制问号 "?"
    static DmTextStyle* getDefaultStyle();
    /// @brief 初始化默认文字样式，用来绘制问号
    static void initDefaultStyle();
    /// @brief 检查默认样式是否已初始化
    static bool isDefaultStyleInit();

protected:
    void notifyTableChanged() const override;

private:
    /// @brief 用来绘制未知符号 "?" 的文字样式
    static std::unique_ptr<DmTextStyle> g_defaultStyle;
    static bool g_defaultStyleInit;
};

#endif // DMTEXTSTYLETABLE_H
