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

/// @file UIHostUiService.cpp
/// @brief IHostUiService 的 Qt 实现

#include "UIHostUiService.h"

#include <QMessageBox>
#include <QString>

#include "GePoint3d.h"
#include "GeVector3d.h"
#include "IExclusiveCommand.h"
#include "UIBottomWidget.h"
#include "UICommandWidget.h"
#include "UISnapMiddleOptions.h"

/// @brief 构造函数
/// @param parent 用于挂载提示对话框的父窗口
/// @param ow 用于挂载命令/编辑模式/捕捉选项条的容器控件
UIHostUiService::UIHostUiService(QWidget* parent, QWidget* ow)
	: IHostUiService()
	, parent(parent)
{
	setOptionWidget(ow);
}

UIHostUiService::~UIHostUiService()
{
}

void UIHostUiService::setBottomWidget(UIBottomWindow* bw)
{
	bottomWidget = bw;
}

void UIHostUiService::setCommandWidget(UICommandWidget* command)
{
	m_pCommandWidget = command;
}

void UIHostUiService::setOptionWidget(QWidget* ow)
{
	optionWidget = ow;
}

// Shows a message dialog.
void UIHostUiService::requestWarningDialog(const QString& warning)
{
	QMessageBox::information(parent, QMessageBox::tr("Warning"), warning, QMessageBox::Ok);
}

bool UIHostUiService::requestConfirmDialog(const QString& title, const QString& message)
{
	return QMessageBox::critical(parent, title, message, QMessageBox::Ok, QMessageBox::Cancel) == QMessageBox::Ok;
}

DialogAnswer UIHostUiService::requestYesNoCancelDialog(const QString& title, const QString& message)
{
	// 父窗口为空，与原块编辑 Action 里的 QMessageBox::question 一致
	switch (QMessageBox::question(nullptr, title, message, QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel))
	{
	case QMessageBox::Yes:
		return DialogAnswer::Yes;
	case QMessageBox::No:
		return DialogAnswer::No;
	default:
		return DialogAnswer::Cancel;
	}
}

void UIHostUiService::requestCommandOptions(IExclusiveCommand* command, bool on, bool update)
{
	if (!command)
	{
		return;
	}
	// 选项条都随命令注册在 CommandRegistry（CommandInfo::commandOptionsFactory）；原先内置命令
	// 按命令 ID 分派到这里的 request*Options，随内置命令拆进扩展删除（迁移计划 9.4 节）
	const CommandRegistry& registry = CommandRegistry::instance();
	if (ExclusiveCommandOptionsFactory factory = registry.commandOptionsFactory(command->commandId()))
	{
		showOptions(m_pRegisteredOptions, [&](QWidget* parent) { return factory(parent, command, update); }, on,
		            registry.commandOptionsHeight(command->commandId()));
	}
}

void UIHostUiService::requestEditModeOptions(const std::function<QWidget*(QWidget*)>& build, bool on)
{
	showOptions(m_pEditModeOptions, build, on);
}

void UIHostUiService::showOptions(QPointer<QWidget>& slot, const std::function<QWidget*(QWidget*)>& build, bool on,
                                  int height)
{
	if (!optionWidget)
	{
		return;
	}
	if (slot)
	{
		delete slot;
		optionWidget->hide();
	}
	if (on && build)
	{
		slot = build(optionWidget);
		if (slot)
		{
			slot->show();
			optionWidget->resize(slot->width(), height);
			optionWidget->show();
		}
	}
}

// Shows a widget for 'snap to equidistant middle points ' options.
void UIHostUiService::requestSnapMiddleOptions(int& middlePoints, bool on)
{
	if (!on)
	{
		if (m_pSnapMiddleOptions)
		{
			delete m_pSnapMiddleOptions;
			m_pSnapMiddleOptions = nullptr;
			optionWidget->hide();
		}
		return;
	}
	if (optionWidget)
	{
		if (!m_pSnapMiddleOptions)
		{
			m_pSnapMiddleOptions = new UISnapMiddleOptions(middlePoints, optionWidget);
			m_pSnapMiddleOptions->setMiddlePoints(middlePoints);
		}
		else
		{
			m_pSnapMiddleOptions->setMiddlePoints(middlePoints, false);
		}
		m_pSnapMiddleOptions->show();
		optionWidget->resize(m_pSnapMiddleOptions->width(), 23);
		optionWidget->show();
		
	}
}


// Called whenever the mouse position changed.
void UIHostUiService::updateCoordinateWidget(const GePoint3d& abs, const GeVector3d& rel, bool updateFormat)
{
	if (bottomWidget)
	{
		bottomWidget->setCoordinates(abs);
	}
}

void UIHostUiService::updateMouseWidget(const QString& left, const QString& right)
{
	if (m_pCommandWidget)
	{
		m_pCommandWidget->appCmdTempText(left);
	}
}

void UIHostUiService::updateSelectionWidget(int num)
{
	if (bottomWidget)
	{
		bottomWidget->setSelectNumber(num);
	}
}

// Called when an action needs to communicate 'message' to the user.
void UIHostUiService::commandMessage(const QString& message)
{
	if (m_pCommandWidget)
	{
		m_pCommandWidget->appCmdTempText(message);
	}
}

