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

/// @file DraftingSettings.cpp
/// @brief 全局捕捉模式与正交/方向约束单一真值的实现

#include "DraftingSettings.h"

#include "AppEventBus.h"
#include "DmSettings.h"

DraftingSettings::DraftingSettings(bool persistToSettings, AppEventBus* eventBus, QObject* parent)
    : QObject(parent)
    , m_persistToSettings(persistToSettings)
    , m_eventBus(eventBus)
{
    // SnapMode 构造默认 snapFree 为 false，此处显式保持默认开启（与原捕捉工具栏一致）
    m_snapMode.snapFree = true;
    if (m_persistToSettings)
    {
        loadFromSettings();
    }
}

const SnapMode& DraftingSettings::snapMode() const
{
    return m_snapMode;
}

DM::SnapRestriction DraftingSettings::restriction() const
{
    return m_snapMode.restriction;
}

void DraftingSettings::setSnapMode(const SnapMode& mode)
{
    if (m_snapMode == mode)
    {
        return;
    }
    m_snapMode = mode;
    if (m_persistToSettings)
    {
        saveToSettings();
    }
    emit snapModeChanged(m_snapMode);
    if (m_eventBus)
    {
        m_eventBus->publish(DraftingSettingsChangedEvent{.snapMode = m_snapMode});
    }
}

void DraftingSettings::toggleSnapFree()
{
    SnapMode next = m_snapMode;
    next.snapFree = !next.snapFree;
    setSnapMode(next);
}

void DraftingSettings::toggleSnapGrid()
{
    SnapMode next = m_snapMode;
    next.snapGrid = !next.snapGrid;
    setSnapMode(next);
}

void DraftingSettings::toggleSnapEndpoint()
{
    SnapMode next = m_snapMode;
    next.snapEndpoint = !next.snapEndpoint;
    setSnapMode(next);
}

void DraftingSettings::toggleSnapOnEntity()
{
    SnapMode next = m_snapMode;
    next.snapOnEntity = !next.snapOnEntity;
    setSnapMode(next);
}

void DraftingSettings::toggleSnapCenter()
{
    SnapMode next = m_snapMode;
    next.snapCenter = !next.snapCenter;
    setSnapMode(next);
}

void DraftingSettings::toggleSnapMiddle()
{
    SnapMode next = m_snapMode;
    next.snapMiddle = !next.snapMiddle;
    setSnapMode(next);
}

void DraftingSettings::toggleSnapIntersection()
{
    SnapMode next = m_snapMode;
    next.snapIntersection = !next.snapIntersection;
    setSnapMode(next);
}

void DraftingSettings::setRestriction(DM::SnapRestriction restriction)
{
    SnapMode next = m_snapMode;
    next.restriction = restriction;
    setSnapMode(next);
}

bool DraftingSettings::toggleOrthogonal()
{
    const bool nextOrthogonal = (m_snapMode.restriction != DM::RestrictOrthogonal);
    setRestriction(nextOrthogonal ? DM::RestrictOrthogonal : DM::RestrictNothing);
    return m_snapMode.restriction == DM::RestrictOrthogonal;
}

void DraftingSettings::loadFromSettings()
{
    DMSETTINGS->beginGroup(QStringLiteral("/Snap"));
    m_snapMode.snapGrid = DMSETTINGS->readNumEntry(QStringLiteral("/SnapGrid"), 0) != 0;
    m_snapMode.snapEndpoint = DMSETTINGS->readNumEntry(QStringLiteral("/SnapEnd"), 0) != 0;
    m_snapMode.snapOnEntity = DMSETTINGS->readNumEntry(QStringLiteral("/SnapOnEntity"), 0) != 0;
    m_snapMode.snapCenter = DMSETTINGS->readNumEntry(QStringLiteral("/SnapCenter"), 0) != 0;
    m_snapMode.snapMiddle = DMSETTINGS->readNumEntry(QStringLiteral("/SnapMiddle"), 0) != 0;
    m_snapMode.snapIntersection = DMSETTINGS->readNumEntry(QStringLiteral("/SnapIntersection"), 0) != 0;
    DMSETTINGS->endGroup();
}

void DraftingSettings::saveToSettings() const
{
    DMSETTINGS->beginGroup(QStringLiteral("/Snap"));
    DMSETTINGS->writeEntry(QStringLiteral("/SnapGrid"), static_cast<int>(m_snapMode.snapGrid));
    DMSETTINGS->writeEntry(QStringLiteral("/SnapEnd"), static_cast<int>(m_snapMode.snapEndpoint));
    DMSETTINGS->writeEntry(QStringLiteral("/SnapOnEntity"), static_cast<int>(m_snapMode.snapOnEntity));
    DMSETTINGS->writeEntry(QStringLiteral("/SnapCenter"), static_cast<int>(m_snapMode.snapCenter));
    DMSETTINGS->writeEntry(QStringLiteral("/SnapMiddle"), static_cast<int>(m_snapMode.snapMiddle));
    DMSETTINGS->writeEntry(QStringLiteral("/SnapIntersection"), static_cast<int>(m_snapMode.snapIntersection));
    DMSETTINGS->endGroup();
}
