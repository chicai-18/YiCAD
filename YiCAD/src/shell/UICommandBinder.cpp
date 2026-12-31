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

/// @file UICommandBinder.cpp
/// @brief 壳层统一命令绑定器的实现

#include "UICommandBinder.h"

#include <algorithm>
#include <optional>
#include <utility>

#include <QAbstractButton>
#include <QAction>
#include <QSignalBlocker>

#include "CommandDispatcher.h"
#include "DraftingSettings.h"

UICommandBinder::UICommandBinder(CommandDispatcher& dispatcher,
                                 DraftingSettings* draftingSettings,
                                 AppEventBus* eventBus,
                                 QObject* parent)
    : QObject(parent)
    , m_dispatcher(dispatcher)
    , m_eventBus(eventBus)
{
    connect(&m_dispatcher, &CommandDispatcher::commandStatesChanged, this, &UICommandBinder::refreshAll);

    if (draftingSettings)
    {
        connect(draftingSettings, &DraftingSettings::snapModeChanged, this, &UICommandBinder::refreshAll);
    }

    if (m_eventBus)
    {
        m_activeDocumentChangedSub = m_eventBus->subscribeActiveDocumentChanged(
            [this](const ActiveDocumentChangedEvent&) { refreshAll(); });
        m_historyChangedSub = m_eventBus->subscribeDocumentHistoryChanged(
            [this](const DocumentHistoryChangedEvent&) { refreshAll(); });
    }
}

UICommandBinder::~UICommandBinder()
{
    if (m_eventBus)
    {
        if (m_activeDocumentChangedSub != kInvalidEventSubscriptionId)
        {
            m_eventBus->unsubscribe(m_activeDocumentChangedSub);
            m_activeDocumentChangedSub = kInvalidEventSubscriptionId;
        }
        if (m_historyChangedSub != kInvalidEventSubscriptionId)
        {
            m_eventBus->unsubscribe(m_historyChangedSub);
            m_historyChangedSub = kInvalidEventSubscriptionId;
        }
    }
}

void UICommandBinder::bindAction(QAction* action, QString commandId, ArgsProvider argsProvider)
{
    if (!action || commandId.isEmpty())
    {
        return;
    }

    Entry entry{action, commandId};
    m_entries.push_back(entry);
    refreshEntry(entry);

    QPointer<QAction> weakAction(action);
    connect(action, &QAction::triggered, this,
            [this, weakAction, id = std::move(commandId), provider = std::move(argsProvider)]()
            {
                const CommandArgs args = provider ? provider() : CommandArgs{};
                const DispatchStatus status = m_dispatcher.dispatch(id, args);
                if (status != DispatchStatus::Executed && status != DispatchStatus::Started && weakAction)
                {
                    // 命令未执行（未注册、禁用或被否决）时恢复可勾选动作的视觉状态
                    refreshEntry(Entry{weakAction.data(), id});
                }
            });
}

void UICommandBinder::bindButton(QAbstractButton* button, QString commandId, ArgsProvider argsProvider)
{
    if (!button || commandId.isEmpty())
    {
        return;
    }

    Entry entry{button, commandId};
    m_entries.push_back(entry);
    refreshEntry(entry);

    QPointer<QAbstractButton> weakButton(button);
    // 只连接 clicked 而非 toggled，配合 refreshEntry 的 QSignalBlocker 杜绝刷新回调循环
    connect(button, &QAbstractButton::clicked, this,
            [this, weakButton, id = std::move(commandId), provider = std::move(argsProvider)]()
            {
                const CommandArgs args = provider ? provider() : CommandArgs{};
                const DispatchStatus status = m_dispatcher.dispatch(id, args);
                if (status != DispatchStatus::Executed && status != DispatchStatus::Started && weakButton)
                {
                    // 命令未执行（未注册、禁用或被否决）时恢复可勾选按钮的视觉状态
                    refreshEntry(Entry{weakButton.data(), id});
                }
            });
}

void UICommandBinder::refreshAll()
{
    m_entries.erase(
        std::remove_if(m_entries.begin(), m_entries.end(), [](const Entry& entry) { return entry.target.isNull(); }),
        m_entries.end());

    for (const Entry& entry : m_entries)
    {
        refreshEntry(entry);
    }

    emit refreshed();
}

void UICommandBinder::refreshEntry(const Entry& entry) const
{
    if (!entry.target)
    {
        return;
    }

    const bool enabled = m_dispatcher.canExecute(entry.commandId);
    const std::optional<bool> checked = m_dispatcher.isChecked(entry.commandId);

    if (auto* action = qobject_cast<QAction*>(entry.target.data()))
    {
        const QSignalBlocker blocker(action);
        action->setEnabled(enabled);
        if (checked.has_value())
        {
            action->setCheckable(true);
            action->setChecked(*checked);
        }
    }
    else if (auto* button = qobject_cast<QAbstractButton*>(entry.target.data()))
    {
        const QSignalBlocker blocker(button);
        button->setEnabled(enabled);
        if (checked.has_value())
        {
            button->setCheckable(true);
            button->setChecked(*checked);
        }
    }
}
