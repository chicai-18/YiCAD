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

/// @file HostUiService.h
/// @brief 宿主界面服务单例入口

#ifndef HOSTUISERVICE_H
#define HOSTUISERVICE_H

#include "HostUiServiceAdapter.h"

class IHostUiService;

/// @brief 便捷宏，用于获取当前宿主界面服务对象
#define HOSTUISERVICE HostUiService::instance()->service()

/// @brief 宿主界面服务管理器
/// @details 管理当前宿主界面服务实现（主窗口实现或测试替身），未设置时回退到空操作适配器
class HostUiService
{
private:
    HostUiService();

public:
    virtual ~HostUiService() = default;

    /// @brief 获取单例实例
    /// @return 宿主界面服务管理器的唯一实例
    static HostUiService* instance();

    /// @brief 设置实际的宿主界面服务对象
    /// @param service 实现了 IHostUiService 的服务对象；传 nullptr 恢复默认空操作适配器
    void setService(IHostUiService* service);

    /// @brief 获取当前宿主界面服务对象
    /// @return 服务对象（永不为 nullptr），未设置时返回默认适配器
    IHostUiService* service();

private:
    IHostUiService*      m_pService;       ///< 实际的宿主界面服务对象
    HostUiServiceAdapter m_defaultAdapter; ///< 默认空操作适配器
};

#endif
