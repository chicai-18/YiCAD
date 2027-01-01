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
{
    connect(&m_dispatcher, &CommandDispatcher::commandStatesChanged, this, &UICommandBinder::requestRefresh);

    // 若 draftingSettings 未绑定到同一个事件总线，回退直连 snapModeChanged，避免遗漏或重复刷新
    if (draftingSettings && (!eventBus || draftingSettings->eventBus() != eventBus))
    {
        connect(draftingSettings, &DraftingSettings::snapModeChanged, this, &UICommandBinder::requestRefresh);
    }

    if (eventBus)
    {
        m_subscriptions.push_back(eventBus->subscribe<ActiveDocumentChangedEvent>(
            [this](const ActiveDocumentChangedEvent&) { requestRefresh(); }));
        m_subscriptions.push_back(eventBus->subscribe<DocumentHistoryChangedEvent>(
            [this](const DocumentHistoryChangedEvent&) { requestRefresh(); }));
        m_subscriptions.push_back(eventBus->subscribe<CommandEndedEvent>(
            [this](const CommandEndedEvent&) { requestRefresh(); }));
        m_subscriptions.push_back(eventBus->subscribe<DraftingSettingsChangedEvent>(
            [this](const DraftingSettingsChangedEvent&) { requestRefresh(); }));
    }
}

UICommandBinder::~UICommandBinder()
{
    m_subscriptions.clear();
    if (m_refreshScheduler && m_refreshBit != 0)
    {
        m_refreshScheduler->clearPending(m_refreshBit);
        m_refreshScheduler->unregisterTarget(m_refreshBit);
    }
}

void UICommandBinder::setRefreshScheduler(UiRefreshScheduler* scheduler, std::uint32_t refreshBit)
{
    if (m_refreshScheduler && m_refreshBit != 0)
    {
        m_refreshScheduler->clearPending(m_refreshBit);
        m_refreshScheduler->unregisterTarget(m_refreshBit);
    }

    if (!scheduler || refreshBit == 0)
    {
        m_refreshScheduler.clear();
        m_refreshBit = 0;
        return;
    }

    m_refreshScheduler = scheduler;
    m_refreshBit = refreshBit;
    m_refreshScheduler->registerTarget(m_refreshBit, [this]() { refreshAll(); });
}

void UICommandBinder::requestRefresh()
{
    if (m_refreshScheduler && m_refreshBit != 0)
    {
        m_refreshScheduler->markDirty(m_refreshBit);
        return;
    }
    refreshAll();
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
    if (m_refreshScheduler && m_refreshBit != 0)
    {
        m_refreshScheduler->clearPending(m_refreshBit);
    }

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
