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

/// @file UiRefreshScheduler.cpp
/// @brief 帧末 UI 合并刷新调度器的实现

#include "UiRefreshScheduler.h"

#include <algorithm>

#include <QPointer>
#include <QTimer>

UiRefreshScheduler::UiRefreshScheduler(QObject* parent)
    : QObject(parent)
{
}

void UiRefreshScheduler::registerTarget(std::uint32_t bit, std::function<void()> callback)
{
    if (bit == 0)
    {
        return;
    }

    auto it = std::find_if(m_targets.begin(), m_targets.end(),
                           [bit](const auto& entry) { return entry.first == bit; });
    if (it != m_targets.end())
    {
        if (!callback)
        {
            m_targets.erase(it);
        }
        else
        {
            it->second = std::move(callback);
        }
        return;
    }

    if (callback)
    {
        m_targets.emplace_back(bit, std::move(callback));
    }
}

void UiRefreshScheduler::unregisterTarget(std::uint32_t bit)
{
    m_targets.erase(
        std::remove_if(m_targets.begin(), m_targets.end(),
                       [bit](const auto& entry) { return entry.first == bit; }),
        m_targets.end());
}

void UiRefreshScheduler::markDirty(std::uint32_t bits)
{
    if (bits == 0)
    {
        return;
    }

    m_dirtyBits |= bits;
    if (!m_flushing)
    {
        scheduleFlush();
    }
}

void UiRefreshScheduler::clearPending(std::uint32_t bits) noexcept
{
    m_dirtyBits &= ~bits;
}

void UiRefreshScheduler::scheduleFlush()
{
    if (m_scheduled || m_dirtyBits == 0)
    {
        return;
    }

    m_scheduled = true;
    // 以 this 作为上下文对象，确保调度器销毁后待执行的回调被 Qt 自动取消。
    QTimer::singleShot(0, this, [this]()
    {
        m_scheduled = false;
        flushNow();
    });
}

void UiRefreshScheduler::flushNow()
{
    if (m_flushing || m_dirtyBits == 0)
    {
        return;
    }

    const std::uint32_t bitsToFlush = m_dirtyBits;
    m_dirtyBits = 0;
    m_flushing = true;

    std::vector<std::uint32_t> order;
    order.reserve(m_targets.size());
    for (const auto& entry : m_targets)
    {
        if ((bitsToFlush & entry.first) != 0)
        {
            order.push_back(entry.first);
        }
    }

    QPointer<UiRefreshScheduler> self(this);
    for (std::uint32_t bit : order)
    {
        if (!self)
        {
            return;
        }
        auto it = std::find_if(m_targets.begin(), m_targets.end(),
                               [bit](const auto& entry) { return entry.first == bit; });
        if (it == m_targets.end() || !it->second)
        {
            continue;
        }
        // 先拷贝回调到局部对象，防止回调期间注销或替换自身造成悬空引用。
        std::function<void()> callback = it->second;
        callback();
    }

    if (!self)
    {
        return;
    }
    m_flushing = false;
    // 冲刷期间新产生的脏位留到下一轮事件循环处理，避免同步无限递归。
    if (m_dirtyBits != 0)
    {
        scheduleFlush();
    }
}
