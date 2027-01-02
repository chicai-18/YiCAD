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

/// @file BlockEditTool.h
/// @brief 作用域式块编辑模式，取代原 ActionBlocksEdit
///
/// 块编辑是"编辑模式"而不是命令（doc/COMMAND_TOOL_MIGRATION_PLAN.md 第 5 节"命令并存"）：
/// 进入后本工具常驻在业务栈底部，右键询问是否保存并退出，其余鼠标与按键事件让给
/// 选择层，块内的点选、框选、拖动与原先一致；模式里启动的命令叠在它上面，结束后回到块编辑。
/// 单个 BlockEditTool 管理文档的整个嵌套块编辑栈（DmDocument::editBlockStack()），
/// 块内 Undo/Redo 严守会话边界，绝不穿越到父作用域或触发自动重入（doc/UNDO_REFACTOR_PLAN.md D1）。
///
/// 退出的三条路：
///   - 右键、选项条"完成"：用户选择保存或放弃；多层嵌套时仅提交/放弃最内层并退回上一层；
///   - 结束全部命令（Esc/空格未被接受、Ribbon 的结束全部、排他的命令）：弹出与右键相同的
///     对话框，取消即否决，确认后按决定提交或放弃所有剩余编辑层；
///   - 视图关闭（ViewClosing）：不弹对话框，安全放弃所有剩余编辑层并收起界面。

#ifndef BLOCKEDITTOOL_H
#define BLOCKEDITTOOL_H

#include <cstddef>

#include <QCoreApplication>
#include <QPointer>
#include <QString>

#include "IEditMode.h"

class DmBlockReference;
class DmDocument;
class ICommandHost;
class IDocumentView;
class UIBlockEditOptions;

/// @brief 作用域式块编辑模式
class BlockEditTool : public IEditMode
{
    Q_DECLARE_TR_FUNCTIONS(BlockEditTool)

public:
    /// @param host 所在视图；模式退出自己时经它的命令总线请求
    explicit BlockEditTool(ICommandHost& host);
    ~BlockEditTool() override;

    /// @brief 正常进入的第一步：确定要编辑的块（块里嵌套了别的块时让用户选择）
    /// @param blockRef 选中的块参照
    /// @return 用户取消、循环编辑或块定义不存在时返回 false（已在命令行说明）
    bool prepare(DmBlockReference* blockRef);
    /// @brief 正常进入的第二步：以作用域式块编辑会话进入块编辑，适屏显示块内容
    /// @note 在模式交给总线之后调用：会话切换触发的通知要能看到模式已经存在
    /// @return 是否成功进入块编辑会话
    bool beginEditing();
    /// @brief 在已处于块编辑模式时，继续压入一层嵌套块编辑会话
    /// @param blockRef 选中的嵌套块参照
    /// @return 是否成功压入新会话（循环编辑已被阻止）
    bool enterNestedBlock(DmBlockReference* blockRef);

    // ---- 块编辑选项条（UIBlockEditOptions）----

    /// @brief 当前正在编辑的栈顶块名
    QString blockName() const;
    /// @brief 块编辑层级展示路径（例如 "Assembly > Door"）
    QString blockDisplayPath() const;
    /// @brief 当前块编辑嵌套深度（0 表示未在文档编辑会话中）
    std::size_t sessionDepth() const;
    /// @brief 当前块编辑会话自进入以来是否有净修改
    bool hasModifications() const;
    /// @brief 记下保存或放弃；多层嵌套时仅退出最内层，否则请求退出整个编辑模式
    void completeEditing(bool save);

    // ---- IEditMode ----

    /// @brief 结束全部命令时弹出与右键相同的"是否保存"对话框，取消即否决；视图关闭时不问
    bool onEndRequested(CommandEndReason reason) override;
    /// @brief 按决定提交或放弃所有剩余块编辑层，收起选项条
    void onExit() override;
    void suspendMode() override;
    void resumeMode() override;

    // ---- IViewTool ----

    /// @brief 鼠标按下让给选择层
    ViewToolResult mousePressEvent(QMouseEvent* e) override;
    /// @brief 右键询问是否保存并退出（嵌套时仅退出最内层）；其余让给选择层与导航层
    ViewToolResult mouseReleaseEvent(QMouseEvent* e) override;
    ViewToolResult mouseMoveEvent(QMouseEvent* e) override;
    /// @brief 双击到此为止：块编辑中双击实体无反应（清单 B5，既有）
    ViewToolResult mouseDoubleClickEvent(QMouseEvent* e) override;
    /// @brief 按键让给选择层（Esc 清空块内选择）
    ViewToolResult keyPressEvent(QKeyEvent* e) override;
    ViewToolResult keyReleaseEvent(QKeyEvent* e) override;
    /// @brief 命令行坐标被接受但不起作用（原先由块编辑 Action 接受）
    ViewToolResult coordinateEvent(const GePoint3d& pos) override;
    /// @brief 回到画布时刷新提示（模式没有被叠住时）
    void enterEvent() override;

private:
    /// @brief 退出时怎么处理文档
    enum class ExitDecision
    {
        LeaveAsIs, ///< 视图关闭：安全放弃所有剩余编辑层
        Save,      ///< 保存修改并退出
        Discard    ///< 放弃修改并退出
    };

    /// @brief 解析要进入的目标块名，阻止循环编辑已在当前栈中的块
    bool resolveTargetBlock(DmBlockReference* blockRef, QString& outBlockName) const;
    /// @brief 弹出"是否保存并退出"对话框，记下决定
    /// @return 用户取消时返回 false
    bool askSaveAndExit();
    /// @brief 在多层嵌套下提交或放弃最内层，回到上一层块编辑并原地刷新选项条标题
    void exitInnerLayer(bool save);
    void updateHints() const;
    /// @brief 在宿主的选项条区域显示或收起块编辑选项条（UIBlockEditOptions）
    void showOptions(bool on);

    ICommandHost& m_host;
    DmDocument* m_document = nullptr;
    IDocumentView* m_view = nullptr;
    QString m_blockName;                   ///< 当前编辑的块名称（进入会话前作为目标名）
    QPointer<UIBlockEditOptions> m_options;///< 当前显示的选项条（嵌套退回时原地刷新标题）
    ExitDecision m_exitDecision = ExitDecision::LeaveAsIs;
    bool m_suspended = true;               ///< 命令叠在上面；resumeMode() 之前也是
};

#endif // BLOCKEDITTOOL_H
