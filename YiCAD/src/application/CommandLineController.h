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

/// @file CommandLineController.h
/// @brief 命令行输入解释器：处理空输入、回退、透明命令、活动命令消费与别名解析

#ifndef COMMANDLINECONTROLLER_H
#define COMMANDLINECONTROLLER_H

#include <optional>

#include <QObject>
#include <QString>

class CommandDispatcher;
class Commands;
class IDocumentManager;

/// @brief 命令行一次提交的处理结果
enum class CommandLineOutcome
{
    HandledByActiveCommand, ///< 被当前活动命令或编辑模式消费（含 escape 回退与坐标错误提示）
    Dispatched,             ///< 已解析为命令并派发（含透明命令与空输入重复上条命令）
    ClaimedUnregistered,    ///< keyconfig.xml 认领了该别名但对应命令未注册，保持静默
    EmptyHandled,           ///< 空输入已处理（切换自由捕捉或无上条命令可重复）
    Unknown                 ///< 未识别（由命令行控件决定是否提示 "Unknown command"）
};

/// @brief 应用级命令行输入解释器（零 QWidget / 零 UIView.h 依赖）
class CommandLineController : public QObject
{
    Q_OBJECT

public:
    /// @brief 构造命令行解释器
    /// @param dispatcher 全局命令路由器，生命周期必须覆盖本对象
    /// @param documents 打开图纸管理器（可为空）
    /// @param commands keyconfig 别名映射（可为空，为空时在 submit() 内按需取 COMMANDS）
    /// @param parent 父对象
    explicit CommandLineController(CommandDispatcher& dispatcher,
                                   IDocumentManager* documents = nullptr,
                                   Commands* commands = nullptr,
                                   QObject* parent = nullptr);

    /// @brief 解析并执行一行命令行输入
    /// @param rawInput 原始输入文本
    /// @return 解析与处理结果
    CommandLineOutcome submit(const QString& rawInput);

    /// @brief 覆盖空输入是否切换自由捕捉（供单测隔离 DMSETTINGS）
    /// @param enabled 有值时使用该值，std::nullopt 时从 DMSETTINGS 读取
    void setToggleFreeSnapOnSpaceOverride(std::optional<bool> enabled);

private:
    /// @brief 按 keyconfig.xml 优先、CommandRegistry 别名其次的顺序解析已注册命令 ID
    /// @note 若 keyconfig.xml 认领但未在注册表注册，返回空串且不回退到注册表别名
    QString resolveRegisteredCommandId(const QString& token) const;

    CommandDispatcher& m_dispatcher;
    IDocumentManager* m_documents = nullptr;
    Commands* m_commands = nullptr;
    std::optional<bool> m_toggleFreeSnapOverride;
};

#endif  // COMMANDLINECONTROLLER_H
