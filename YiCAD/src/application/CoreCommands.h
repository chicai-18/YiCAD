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

/// @file CoreCommands.h
/// @brief 宿主内置命令（结束全部命令、捕捉/约束开关、网格开关）的 RAII 注册守卫

#ifndef CORECOMMANDS_H
#define CORECOMMANDS_H

#include <QStringList>

#include "CommandRegistry.h"

class DraftingSettings;
class IDocumentManager;

/// @brief 在构造时向 CommandRegistry 注册宿主内置的 14 条命令，析构时精确注销
class CoreCommandsScope
{
public:
    /// @brief 注册宿主内置命令
    /// @param draftingSettings 捕捉与约束单一真值，生命周期必须覆盖本对象
    /// @param documents 打开图纸管理器（可为空，供 view.grid 仅重绘同文档视图）
    /// @param registry 目标命令注册表，默认使用全局单例
    explicit CoreCommandsScope(DraftingSettings& draftingSettings,
                               IDocumentManager* documents = nullptr,
                               CommandRegistry& registry = CommandRegistry::instance());

    /// @brief 注销本守卫实际注册成功的命令
    ~CoreCommandsScope();

    CoreCommandsScope(const CoreCommandsScope&) = delete;
    CoreCommandsScope& operator=(const CoreCommandsScope&) = delete;
    CoreCommandsScope(CoreCommandsScope&&) = delete;
    CoreCommandsScope& operator=(CoreCommandsScope&&) = delete;

    /// @brief 本守卫实际注册成功的命令 ID 列表
    /// @return 命令 ID 列表的只读引用
    const QStringList& registeredCommandIds() const;

private:
    CommandRegistry& m_registry;
    QStringList m_registeredIds;
};

#endif  // CORECOMMANDS_H
