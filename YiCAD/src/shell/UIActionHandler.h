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

/// @file UIActionHandler.h
/// @brief 操作处理器，负责触发菜单、按钮等CAD操作命令

#ifndef UIACTIONHANDLER_H
#define UIACTIONHANDLER_H

#include "MDIWindow.h"
#include "UITabDrawWidget.h"

class DmLayer;
class SelectionSet;

/// @class UIActionHandler
/// @brief 这个类可以触发操作（菜单、按钮等）
class UIActionHandler : public QObject
{
    Q_OBJECT

public:
    UIActionHandler(QObject* parent);
    virtual ~UIActionHandler() = default;

    /// @brief 按字符串命令 ID 启动命令（Ribbon、命令行别名、扩展共用的入口）。
    /// @details 按注册类型分派（CommandRegistry::kind）：交互命令交给视图的命令总线；
    /// 即时命令直接执行。
    /// @param commandId CommandRegistry 里注册的命令 ID
    /// @param source 触发源，透传为 CommandContext::sender；为空时取 Qt 的 sender()
    void activateCommand(const QString& commandId, QObject* source = nullptr);

    void setMDIWindow(MDIWindow* m);
    void setUITabDrawWidget(UITabDrawWidget* tabDrawWidget);

    /// @brief killAllActions kill all actions
    void killAllActions();

    bool keycode(const QString& code);
    bool command(const QString& cmd);

    void set_view(GuiDocumentView* pDocumentView);
    void set_document(DmDocument* document);
    /// @brief 当前图纸的选择集，随 set_document() 一起设置；没有打开的图纸时为空
    void set_selection(SelectionSet* selection);

signals:
    /// @brief 即时命令执行完成通知（供壳层过渡期刷新与命令状态联动的控件）
    /// @param commandId 已执行的命令 ID
    void commandActivated(const QString& commandId);

public slots:
    /// @brief 撤销（编辑扩展的 ext.edit.undo）；没有打开的图纸时什么也不做
    void slotEditUndo();

private:
    /// @brief 运行 keyconfig.xml 查到的命令（须已注册在 CommandRegistry 中）
    /// @return 运行了时返回 true；命令 ID 为空或没有实现时返回 false
    bool runKeyconfigCommand(const QString& commandId);

    GuiDocumentView*    m_pView = nullptr;
    DmDocument*         m_pDocument = nullptr;
    SelectionSet*       m_pSelection = nullptr;
    MDIWindow*          m_pMdiWin = nullptr;
    UITabDrawWidget*    m_pTabDrawWidget = nullptr;
};

#endif
