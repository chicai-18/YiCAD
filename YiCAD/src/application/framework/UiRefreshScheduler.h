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

/// @file UiRefreshScheduler.h
/// @brief 帧末 UI 合并刷新调度器：同一事件循环迭代内对同一脏位只回调一次

#ifndef UI_REFRESH_SCHEDULER_H
#define UI_REFRESH_SCHEDULER_H

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include <QObject>

/// @brief 帧末 UI 合并刷新调度器，仅依赖 QtCore，可在无界面测试中确定性验证
/// @details 各领域事件回调只标记脏位（markDirty），由 QTimer::singleShot(0) 在当前事件循环
///          返回后合并冲刷一次；切换活动文档等需要零闪烁同步的场景可调用 flushNow()。
class UiRefreshScheduler : public QObject
{
    Q_OBJECT

public:
    /// @brief 构造调度器
    /// @param parent 父对象，可为空
    explicit UiRefreshScheduler(QObject* parent = nullptr);

    ~UiRefreshScheduler() override = default;

    /// @brief 注册或更新某一刷新脏位对应的回调
    /// @param bit 刷新位掩码；为 0 时忽略
    /// @param callback 执行 UI 刷新的回调；为空时移除该位已有目标
    void registerTarget(std::uint32_t bit, std::function<void()> callback);

    /// @brief 注销指定刷新脏位的回调；未注册时安全无操作
    /// @param bit 待注销的刷新位掩码
    void unregisterTarget(std::uint32_t bit);

    /// @brief 标记一个或多个脏位，并在尚未排期时安排帧末冲刷
    /// @param bits 待刷新的位掩码组合；为 0 时忽略
    void markDirty(std::uint32_t bits);

    /// @brief 清除指定待冲刷脏位（默认清除全部），不影响已注册的目标
    /// @param bits 待清除的位掩码组合
    void clearPending(std::uint32_t bits = ~std::uint32_t{0}) noexcept;

    /// @brief 立即同步冲刷当前全部脏位（若已在冲刷中则安全忽略，避免重入递归）
    void flushNow();

    /// @brief 当前是否存在待冲刷的脏位
    /// @return 有待冲刷位返回 true
    bool hasPending() const noexcept { return m_dirtyBits != 0; }

    /// @brief 获取当前待冲刷的脏位掩码
    /// @return 脏位掩码
    std::uint32_t pendingBits() const noexcept { return m_dirtyBits; }

private:
    /// @brief 若尚未排期且仍有脏位，则安排一次事件循环零延迟冲刷
    void scheduleFlush();

    std::uint32_t m_dirtyBits = 0;
    bool m_scheduled = false;
    bool m_flushing = false;
    std::vector<std::pair<std::uint32_t, std::function<void()>>> m_targets;
};

#endif  // UI_REFRESH_SCHEDULER_H
