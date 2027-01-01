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

/// @file DraftingSettings.h
/// @brief 全局捕捉模式与正交/方向约束的单一真值

#ifndef DRAFTINGSETTINGS_H
#define DRAFTINGSETTINGS_H

#include <QObject>

#include "ISnapService.h"

class AppEventBus;

/// @brief 持有并持久化全局捕捉模式与正交/方向约束状态
class DraftingSettings : public QObject
{
    Q_OBJECT

public:
    /// @brief 构造草图辅助设置
    /// @param persistToSettings 是否从 DMSETTINGS 的 /Snap 组读取并在变更时写回；单测可传 false
    /// @param eventBus 应用级领域事件总线（可为空）；变更时同步发布 DraftingSettingsChangedEvent
    /// @param parent 父对象
    explicit DraftingSettings(bool persistToSettings = true,
                              AppEventBus* eventBus = nullptr,
                              QObject* parent = nullptr);

    /// @brief 设置或替换草图设置变更事件的发布总线
    /// @param eventBus 应用级领域事件总线（可为空）；非空时生命周期须覆盖本对象
    void setEventBus(AppEventBus* eventBus) noexcept { m_eventBus = eventBus; }

    /// @brief 获取当前绑定的事件总线
    /// @return 事件总线指针，未绑定时返回 nullptr
    AppEventBus* eventBus() const noexcept { return m_eventBus; }

    /// @brief 当前捕捉模式（包含约束）
    /// @return 捕捉模式的只读引用
    const SnapMode& snapMode() const;

    /// @brief 当前方向约束
    /// @return 方向约束枚举值
    DM::SnapRestriction restriction() const;

    /// @brief 整体设置捕捉模式；与当前相同则不写配置、不发信号
    /// @param mode 新的捕捉模式
    void setSnapMode(const SnapMode& mode);

    /// @brief 切换自由捕捉开关
    void toggleSnapFree();

    /// @brief 切换栅格捕捉开关
    void toggleSnapGrid();

    /// @brief 切换端点捕捉开关
    void toggleSnapEndpoint();

    /// @brief 切换实体上点捕捉开关
    void toggleSnapOnEntity();

    /// @brief 切换圆心捕捉开关
    void toggleSnapCenter();

    /// @brief 切换中点捕捉开关
    void toggleSnapMiddle();

    /// @brief 切换交点捕捉开关
    void toggleSnapIntersection();

    /// @brief 设置方向约束
    /// @param restriction 目标约束模式
    void setRestriction(DM::SnapRestriction restriction);

    /// @brief 切换正交约束（若当前为正交则取消约束，否则设为正交）
    /// @return 切换后是否处于正交约束状态
    bool toggleOrthogonal();

signals:
    /// @brief 捕捉模式或方向约束发生变化
    /// @param mode 变更后的捕捉模式
    void snapModeChanged(const SnapMode& mode);

private:
    /// @brief 从 DMSETTINGS 的 /Snap 组读取 6 项常规捕捉开关（保留 snapFree 默认值）
    void loadFromSettings();

    /// @brief 将 6 项常规捕捉开关写回 DMSETTINGS 的 /Snap 组
    void saveToSettings() const;

    SnapMode m_snapMode;
    bool m_persistToSettings = true;
    AppEventBus* m_eventBus = nullptr;
};

#endif  // DRAFTINGSETTINGS_H
