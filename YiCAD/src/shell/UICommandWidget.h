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

/// @file UICommandWidget.h
/// @brief 命令行输入控件，提供命令输入、自动补全和历史记录功能

#ifndef UICOMMANDWIDGETNEW
#define UICOMMANDWIDGETNEW

#include <QWidget>
#include <QLineEdit>
#include <QTextEdit>
#include <QToolButton>
#include <QStringList>
#include "DmVector.h"
#include "MDIWindow.h"
#include "qevent.h"
#include "UITabDrawWidget.h"

class CommandLineController;
class QPropertyAnimation;

class UICommandWidget : public QWidget
{
    Q_OBJECT
public:
    UICommandWidget(QWidget* parent, UITabDrawWidget* tabDrawWidget);
    ~UICommandWidget();

    void createTriangleBtn();
    void createLineEdit();
    void createTempWin(QLineEdit* e);

    /// @brief 重建自动补全列表；CommandRegistry 里的命令别名（扩展命令，以及插件命令的
    /// "pluginId/commandId"）注册完成后由宿主调用一次。keyconfig.xml 重新加载
    /// （Commands::load()，如切换快捷键组）后自动调用。
    void refreshCompleter();
    QWidget* createTempEdit();
    QWidget* getCommandWidget();
    QWidget* getInfoWidget();
    QWidget* getTempWidget();
    QWidget* getTipWidget();

    void appCmdTempText(const QString text);

    /// @brief 注入命令行输入解释器
    /// @param controller 命令行解释器指针（不拥有）
    void setCommandLineController(CommandLineController* controller);

    void doNothing();

    QLineEdit* getEditline();
    QLineEdit* getEdit();
    QTextEdit* getTipWin();

private slots:
    void pressShowTextEdit();
    void pressShowLineEdit();
    void btnShowTextEdit();

private:
    void updateCompleterModel();

    /// @brief 补全列表：keyconfig.xml 的别名加 CommandRegistry 登记的别名，去重
    QStringList completerStrings() const;

    QCompleter*                     m_pCompleter = nullptr;
    QLineEdit*                      m_editline = nullptr;
    QLineEdit*                      m_pEdit = nullptr;                      ///< 输入栏
    QTextEdit*                      m_pTipWin = nullptr;

    QWidget*                        m_pWidget = nullptr;
    QWidget*                        m_cmdWin = nullptr;                     ///< 输入栏背板
    QWidget*                        m_infoWin = nullptr;                    ///< 信息保存栏
    QWidget*                        m_pCmdTempWin = nullptr;                ///< 临时信息显示栏
    QTextEdit*                      m_pTempTextEdit = nullptr;
    QTextEdit*                      m_infoTextEdit = nullptr;
    QString                         m_LineText;
    QString                         m_pLastText;                            ///< 记录上一次输入的值
    QString                         m_cmdInfo;
    CommandLineController*          m_commandLineController = nullptr;
    QWidget*                        editWidget = nullptr;
    QWidget*                        m_pTipWidget = nullptr;
    QString                         m_Coord;
    UITabDrawWidget*                m_pTabDrawWidget = nullptr;
    std::unique_ptr<QPropertyAnimation> m_pAnimation;
    int                             m_reloadListener = -1;                  ///< Commands::addReloadListener 的编号
};
#endif // UICOMMANDWIDGETNEW
