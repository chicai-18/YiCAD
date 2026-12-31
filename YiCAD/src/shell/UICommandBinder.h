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

/// @file UICommandBinder.h
/// @brief 壳层统一命令绑定器：把 QAction / QAbstractButton 绑定到 CommandDispatcher 并自动同步可用性与勾选态

#ifndef UICOMMANDBINDER_H
#define UICOMMANDBINDER_H

#include <functional>
#include <vector>

#include <QObject>
#include <QPointer>
#include <QString>

#include "AppEventBus.h"
#include "CommandArgs.h"

class CommandDispatcher;
class DraftingSettings;
class QAbstractButton;
class QAction;

/// @brief 壳层控件与命令元数据（canExecute / isChecked）的薄绑定器
class UICommandBinder : public QObject
{
    Q_OBJECT

public:
    /// @brief 触发时动态构造结构化参数的回调
    using ArgsProvider = std::function<CommandArgs()>;

    /// @brief 构造命令绑定器
    /// @param dispatcher 全局命令路由器，生命周期必须覆盖本对象
    /// @param draftingSettings 全局捕捉与正交状态（可为空）
    /// @param eventBus 应用级领域事件总线（可为空）
    /// @param parent 父对象
    explicit UICommandBinder(CommandDispatcher& dispatcher,
                             DraftingSettings* draftingSettings = nullptr,
                             AppEventBus* eventBus = nullptr,
                             QObject* parent = nullptr);
    ~UICommandBinder() override;

    /// @brief 把 QAction 绑定到指定命令 ID，并立即同步其启用态与勾选态
    /// @param action 目标动作（为空时忽略）
    /// @param commandId 命令 ID（为空时忽略）
    /// @param argsProvider 每次触发时动态生成参数的回调（可为空）
    void bindAction(QAction* action, QString commandId, ArgsProvider argsProvider = {});

    /// @brief 把 QAbstractButton 绑定到指定命令 ID（仅连接 clicked），并立即同步其启用态与勾选态
    /// @param button 目标按钮（为空时忽略）
    /// @param commandId 命令 ID（为空时忽略）
    /// @param argsProvider 每次触发时动态生成参数的回调（可为空）
    void bindButton(QAbstractButton* button, QString commandId, ArgsProvider argsProvider = {});

public slots:
    /// @brief 清理已销毁控件并按命令元数据刷新全部绑定项的启用态与勾选态
    void refreshAll();

signals:
    /// @brief refreshAll() 完成一轮全量刷新后发出，供 Ribbon 等联动重算
    void refreshed();

private:
    struct Entry
    {
        QPointer<QObject> target;
        QString commandId;
    };

    /// @brief 使用 QSignalBlocker 安全同步单个绑定项的状态
    void refreshEntry(const Entry& entry) const;

    CommandDispatcher& m_dispatcher;
    AppEventBus* m_eventBus = nullptr;
    EventSubscriptionId m_activeDocumentChangedSub = kInvalidEventSubscriptionId;
    EventSubscriptionId m_historyChangedSub = kInvalidEventSubscriptionId;
    std::vector<Entry> m_entries;
};

#endif  // UICOMMANDBINDER_H
