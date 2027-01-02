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

/// @file HostUiServiceAdapter.h
/// @brief 宿主界面服务默认适配器，提供空操作的回退实现

#ifndef HOSTUISERVICEADAPTER_H
#define HOSTUISERVICEADAPTER_H

#include "IHostUiService.h"

/// @brief 宿主界面服务接口的默认适配器
/// @details 当未设置实际服务对象时使用，所有操作返回默认值或空操作
class HostUiServiceAdapter : public IHostUiService
{
public:
    /// @brief 显示警告对话框（空操作）
    void requestWarningDialog(const QString&) override
    {
    }

    /// @brief 请求确认对话框
    /// @return 始终返回 false
    bool requestConfirmDialog(const QString&, const QString&) override
    {
        return false;
    }

    /// @brief 是/否/取消对话框
    /// @return 始终返回取消（不做任何改变）
    DialogAnswer requestYesNoCancelDialog(const QString&, const QString&) override
    {
        return DialogAnswer::Cancel;
    }

    /// @brief 请求操作选项（空操作）
    void requestCommandOptions(IExclusiveCommand*, bool, bool) override
    {
    }

    /// @brief 编辑模式的选项条（空操作）
    void requestEditModeOptions(const std::function<QWidget*(QWidget*)>&, bool) override
    {
    }

    /// @brief 请求捕捉中点选项（空操作）
    void requestSnapMiddleOptions(int&, bool) override
    {
    }

    /// @brief 更新坐标控件（空操作）
    void updateCoordinateWidget(const GePoint3d&, const GeVector3d&, bool = false) override
    {
    }

    /// @brief 更新鼠标提示控件（空操作）
    void updateMouseWidget(const QString&, const QString&) override
    {
    }

    /// @brief 更新选择数量控件（空操作）
    void updateSelectionWidget(int) override
    {
    }

    /// @brief 显示命令消息（空操作）
    void commandMessage(const QString&) override
    {
    }
};

#endif
