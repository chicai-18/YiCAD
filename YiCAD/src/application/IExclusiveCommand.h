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

/// @file IExclusiveCommand.h
/// @brief 交互命令接口，对应 DS 的 Application/IExclusiveCommand.h
///
/// 命令管生命周期（启动、预览、提交、结束），事件由它激活的放置工具
/// （IViewTool）处理。同一视图同一时刻最多一个活动命令，由
/// ExclusiveCommandBus 管理（doc/COMMAND_TOOL_MIGRATION_PLAN.md 第 1 节）。
///
/// 与 DS 的差异：
///   - activate() 拿到的是宿主 ICommandHost 而不是 UIView：命令与工具只能经
///     IDocumentView 认识视图（tools/check_layering.py），UIView 实现 ICommandHost；
///   - 总线持有命令（CommandRegistry 每次启动都新建实例）；
///   - 增加 onEndRequested()：命令被外部结束前的回调（5.1 节）。
///
/// 命令不叠加，也不会被挂起：启动新命令先结束当前命令，命令进行中的平移只有
/// 中键平移（导航层 PanZoomTool），不打断命令。

#ifndef IEXCLUSIVECOMMAND_H
#define IEXCLUSIVECOMMAND_H

#include <QString>

class ICommandHost;
class ISnapService;

/// @brief 命令被外部结束的原因（doc/COMMAND_TOOL_MIGRATION_PLAN.md 5.1 节）
enum class CommandEndReason
{
    Replaced,    ///< 启动了新命令
    Cancelled,   ///< 用户结束全部命令
    ViewClosing, ///< 视图或文档关闭
};

/// @brief 交互命令接口
/// @details 生命周期：activate() → 任一结束路径上由总线调用一次 deactivate()，
///          随后总线销毁命令。结束路径：命令自己请求结束、被新命令替换、
///          结束全部命令、视图关闭、激活失败。
class IExclusiveCommand
{
public:
    virtual ~IExclusiveCommand() = default;

    /// @brief 命令 ID（CommandRegistry 里的字符串 ID）
    virtual const QString& commandId() const = 0;
    /// @brief 记录命令 ID，只由 CommandRegistry::createCommand 调用
    virtual void setCommandId(const QString& commandId) = 0;

    /// @brief 进入活动态
    /// @param host 所在视图
    /// @return false 表示启动失败，总线随即调用 deactivate() 并销毁命令
    /// @note 允许在激活期间直接完成（如已有选择集时的分解）：命令请求结束后
    ///       返回 true，总线在激活返回后结束它
    virtual bool activate(ICommandHost& host) = 0;
    /// @brief 离开活动态，由总线在任一结束路径上调用
    virtual void deactivate() = 0;
    /// @brief 是否处于活动态
    virtual bool isActive() const = 0;

    /// @brief 命令被外部结束前调用，命令在此保存或放弃未提交的修改
    /// @param reason 结束原因
    /// @return false 表示否决：命令继续运行；ViewClosing 时返回值被忽略
    /// @note 可以弹模态对话框；回调期间总线忽略新的启动与结束请求
    virtual bool onEndRequested(CommandEndReason reason)
    {
        (void)reason;
        return true;
    }

    /// @brief 命令当前使用的捕捉器，画布的捕捉标记与捕捉提示读它
    /// @return 没有捕捉器时返回 nullptr
    virtual ISnapService* snapService() const { return nullptr; }

    /// @brief 即时命令（撤销、删除等）执行前是否要结束本命令（原 canBeInterrupt() 为 false
    ///        的 Action：多行文字编辑、多行文字属性面板）。结束前照常调用 onEndRequested
    virtual bool isUninterruptible() const { return false; }

    /// @brief 命令激活成功后是否由命令总线自动显示选项条（前提是在 CommandRegistry 注册了
    ///        commandOptionsFactory）
    /// @details 默认返回 true。分阶段才显示选项条的命令（如插入块：选块阶段不显示，选定块后才显示）
    ///          覆写返回 false，自行经 BaseExclusiveCommand::showOptions()/hideOptions() 控制时机；
    ///          命令结束时若选项条仍打开，总线仍会自动收起。
    virtual bool autoShowOptions() const { return true; }
};

#endif // IEXCLUSIVECOMMAND_H
