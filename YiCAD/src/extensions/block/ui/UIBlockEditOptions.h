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

/// @file UIBlockEditOptions.h
/// @brief 块在位编辑选项栏
/// 显示正在编辑的块名称和"完成"按钮；块编辑模式（BlockEditTool）经
/// IHostUiService::requestEditModeOptions 把它放进宿主的选项条区域

#ifndef UIBLOCKEDITOPTIONS_H
#define UIBLOCKEDITOPTIONS_H

#include <QWidget>

class QLabel;
class QPushButton;
class BlockEditTool;

/// @class UIBlockEditOptions
/// @brief 块在位编辑选项栏
/// 显示正在编辑的块名称和"完成"按钮
class UIBlockEditOptions : public QWidget
{
    Q_OBJECT

public:
    /// @brief 构造函数
    /// @param [in] parent 父窗口指针
    /// @param [in] fl 窗口标志
    UIBlockEditOptions(QWidget* parent = nullptr, Qt::WindowFlags fl = Qt::WindowFlags());

    /// @brief 析构函数
    ~UIBlockEditOptions() override;

public slots:
    /// @brief 设置块编辑模式
    /// @param [in] session 块编辑模式，可为空
    void setSession(BlockEditTool* session);

    /// @brief 按当前块编辑栈原地刷新标题文本与容器尺寸（嵌套层退回时避免重建选项条）
    void updateTitle();

private slots:
    /// @brief 完成按钮点击槽
    void onCompleteClicked();

private:
    BlockEditTool* m_session;            ///< 块编辑模式
    QLabel* m_label;                     ///< 当前编辑块名称标签
    QPushButton* m_completeButton;       ///< 完成按钮
};

#endif // UIBLOCKEDITOPTIONS_H
