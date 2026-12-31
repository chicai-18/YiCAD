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

/// @file UISnapWidget.h
/// @brief 捕捉模式选择控件（纯视图，状态真值归 DraftingSettings）

#ifndef UISNAPWIDGETNEW
#define UISNAPWIDGETNEW

#include <functional>

#include <QBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QWidget>

#include "ISnapService.h"

class DraftingSettings;

/// @brief 底部捕捉模式弹出面板，仅转发 snap.* 命令并按 DraftingSettings 刷新勾选态
class UISnapWidget : public QWidget
{
    Q_OBJECT

public:
    using CommandActivator = std::function<void(const QString& commandId)>;

    /// @brief 构造捕捉面板
    /// @param parent 父控件
    /// @param draftingSettings 全局捕捉与约束状态，生命周期必须覆盖本控件
    /// @param activateCommand 按命令 ID 触发 snap.* 命令的回调
    UISnapWidget(QWidget* parent, DraftingSettings& draftingSettings, CommandActivator activateCommand);
    ~UISnapWidget() override;

private slots:
    /// @brief 按捕捉模式同步按钮勾选状态与打勾图标（使用 QSignalBlocker 防止回调循环）
    /// @param mode 最新捕捉模式
    void syncFromSnapMode(const SnapMode& mode);

private:
    /// @brief 绑定单个捕捉按钮点击到指定命令 ID
    void bindSnapButton(QPushButton* button, const char* commandId);

    DraftingSettings&   m_draftingSettings;
    CommandActivator    m_activateCommand;
    QPushButton*        m_pSnapGrid = nullptr;
    QPushButton*        m_pSnapEnd = nullptr;
    QPushButton*        m_pSnapOnEntity = nullptr;
    QPushButton*        m_pSnapCenter = nullptr;
    QPushButton*        m_pSnapMiddle = nullptr;
    QPushButton*        m_pSnapIntersection = nullptr;
    QHBoxLayout*        layout1 = nullptr;
    QHBoxLayout*        layout2 = nullptr;
    QHBoxLayout*        layout3 = nullptr;
    QHBoxLayout*        layout4 = nullptr;
    QHBoxLayout*        layout5 = nullptr;
    QHBoxLayout*        layout6 = nullptr;
    QVBoxLayout*        layout = nullptr;
    QLabel*             m_pTextLable = nullptr;
    QLabel*             m_pIconLable = nullptr;
    QLabel*             m_pCheckGridLable = nullptr;
    QLabel*             m_pCheckEndLable = nullptr;
    QLabel*             m_pCheckEntityLable = nullptr;
    QLabel*             m_pCheckCenterLable = nullptr;
    QLabel*             m_pCheckMiddleLable = nullptr;
    QLabel*             m_pCheckIntersectionLable = nullptr;
};

#endif
