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

/// @file DmTypeRegistry.h
/// @brief Model 层纯 C++ 类型与原生格式注册器（零 Qt GUI / DirectWrite / 宿主路径依赖）

#ifndef DMTYPEREGISTRY_H
#define DMTYPEREGISTRY_H

/// @brief 负责 Model 层内置 MetaType 继承树与原生 YCD2 格式的幂等注册与销毁
class DmTypeRegistry
{
public:
    /// @brief 初始化全部内置 MetaType 类型（幂等；可安全在无 GUI 环境中调用）
    static void initialize();

    /// @brief 向 FilterRegistry 注册原生 YCD2 导入导出过滤器（幂等）
    static void registerNativeFilters();

    /// @brief 是否已完成类型初始化
    /// @return 已初始化返回 true
    static bool isInitialized() noexcept;

    /// @brief 销毁类型系统并重置初始化标志（仅在进程退出前调用）
    static void shutdown();

private:
    /// @brief 初始化全部内置实体类型
    static void initializeEntities();
};

#endif // DMTYPEREGISTRY_H
