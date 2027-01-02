/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file DrawMTextCommand.h
/// @brief 多行文字命令，取代原 ActionDrawMText：新建（ext.text.mtext，先拉编辑框再编辑）与
///        就地编辑已有的多行文字（ext.text.edit_mtext，双击时由选择层启动）
///
/// 编辑时直接在主画布通过无控件编辑器 MTextEditor 与 IDocumentView 借用预览/叠层就地编辑，
/// 主窗口左上显示选项条（UIMTextOptions），两者经 MTextEditContext 同步。在编辑框外左键按下
/// 提交并结束；编辑中按 Esc 按用户选择提交或放弃。编辑中被外部结束（新命令、结束全部命令、
/// 关闭视图、撤销等即时命令）时弹出"Save the changes?"（5.1 节）。

#ifndef DRAWMTEXTCOMMAND_H
#define DRAWMTEXTCOMMAND_H

#include <memory>

#include <QCoreApplication>
#include <QPointer>

#include "GePoint3d.h"
#include "PlaceCommand.h"

#include <optional>

class DmDocument;
class DmMText;
class MTextEditContext;
class MTextEditor;
class QWidget;
class UIMTextOptions;

/// @brief 多行文字命令；交互由 DrawMTextTool 驱动
class DrawMTextCommand : public PlaceCommand
{
    Q_DECLARE_TR_FUNCTIONS(DrawMTextCommand)

public:
    /// @brief 新建多行文字
    DrawMTextCommand();
    /// @brief 就地编辑已有的多行文字
    /// @param originText 原文字（编辑期间隐藏，提交时写回）
    /// @param clickPt 双击的位置，编辑框按它放置光标
    DrawMTextCommand(DmMText* originText, const std::optional<GePoint3d>& clickPt);
    ~DrawMTextCommand() override;

    // ---- 编辑器与选项条（MTextEditor、UIMTextOptions）----

    /// @brief 编辑上下文；只在编辑时有效
    MTextEditContext* getContext();
    /// @brief 无控件主画布多行文字编辑器；只在编辑中有效
    MTextEditor* editor() const { return m_editor.get(); }
    /// @brief 焦点交还主画布（选项条改了设置之后）
    void focusEditWidget();
    /// @brief 文档
    DmDocument* getDocument() const { return document(); }

    // ---- 工具调用 ----

    /// @brief 预览编辑框的范围
    void previewBox(const GePoint3d& corner1, const GePoint3d& corner2);
    /// @brief 编辑框的两个角点定好后显示选项条与编辑框，进入编辑
    void startEditing(const GePoint3d& topLeft, const GePoint3d& bottomRight);
    /// @brief 编辑中在编辑框外按下：提交并结束
    void commitAndFinish();

    /// @brief 关闭编辑会话与选项条，恢复十字光标（原 freeUI；工具结束时调用）
    void freeUI();

    /// @brief 编辑中不可打断：撤销、删除等即时命令先结束它
    bool isUninterruptible() const override { return true; }
    /// @brief 编辑中被外部结束时询问是否保存（是/否），随后提交或放弃；不否决
    bool onEndRequested(CommandEndReason reason) override;

protected:
    std::unique_ptr<BasePlaceTool> createTool() override;
    /// @brief 就地编辑：直接进入编辑
    bool onStarted() override;

private:
    /// @brief 显示选项条并挂接主画布编辑器（就地编辑时经 HiddenSet 临时隐藏原文字，不开启事务）
    void initDisplayDialogs();
    /// @brief 提交编辑结果（原 trigger()）
    void commit();
    /// @brief 放弃编辑（原 cancel()）
    void cancel();
    /// @brief 编辑框里按了 Esc（原 slotEscPressed）
    void onEscPressed(bool save);
    /// @brief 是否处于编辑中
    bool isEditing() const;

    const bool m_isModify;                        ///< 是否就地编辑已有的文字
    std::optional<GePoint3d> m_pos;               ///< 编辑框左上角
    std::optional<GePoint3d> m_secPos;            ///< 编辑框右下角
    std::optional<GePoint3d> m_clickPt;           ///< 就地编辑时双击的位置
    DmMText* m_pOriginText = nullptr;             ///< 原文字，仅就地编辑时有效
    DmMText* m_pEditingText = nullptr;            ///< 正在编辑的文字
    double m_savedAngle = 0.0;                    ///< 就地编辑前保存的原旋转角（编辑期间临时放正）
    std::unique_ptr<MTextEditContext> m_context;  ///< 编辑上下文
    std::unique_ptr<MTextEditor> m_editor;        ///< 无控件主画布编辑器
    QPointer<QWidget> m_pOptionBack;              ///< 选项条的底板
    bool m_editSessionActive = false;             ///< 是否已开启借用预览/文本输入等主画布编辑会话态
    bool m_done = false;                          ///< 已提交或放弃，只等结束
};

#endif  // DRAWMTEXTCOMMAND_H
