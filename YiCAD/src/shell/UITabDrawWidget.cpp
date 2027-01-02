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

/// @file UITabDrawWidget.cpp
/// @brief 绘图选项卡控件，管理多个绘图画布的切换、新建、关闭、保存等操作

#include "UITabDrawWidget.h"

#include <QToolButton>
#include <QPushButton>
#include <QLabel>
#include <QTabWidget>
#include <QTabBar>
#include <QSvgGenerator>
#include <QHBoxLayout>
#include <QMdiSubWindow>
#include <QRegularExpression>

#include "AppDocument.h"
#include "DmDocument.h"
#include "DocumentFileService.h"
#include "DocumentLifecycleCoordinator.h"
#include "DraftingSettings.h"
#include "GuiDocumentView.h"
#include "MDIWindow.h"
#include "CommandDispatcher.h"
#include "UIView.h"
#include "DmPen.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmColor.h"
#include "UIBottomWidget.h"
#include "UIExitDialog.h"
#include "DmSettings.h"
#include "UIFileDialog.h"
#include "AppRuntimeService.h"
#include <QSettings>
#include <QApplication>
#include <QMessageBox>
#include <QImageWriter>
#include <QPainter>
#include <QPointer>
#include <QStyleOptionButton>
#include "SelectionSet.h"
#include "UICurrentActivePen.h"
#include "DmBlockReference.h"

#include <set>
#include "qevent.h"

namespace
{
constexpr int kTabBarHeight = 25;
constexpr int kPenBarHeight = 28;
constexpr int kNewTabButtonWidth = 25;
constexpr int kDefaultTabWidth = 128;
constexpr int kMinimumTabWidth = 78;
constexpr int kTabCloseButtonSize = 20;
constexpr int kTabCloseIconSize = 12;
constexpr int kTabCloseButtonRightMargin = 4;

/// @brief 将图片文件扩展名转换为格式描述（保留 QObject::tr 上下文以复用既有译文）
/// @param ext 图片扩展名（大小写不敏感）
/// @return 格式描述文本
QString extToFormat(const QString& ext)
{
	QString e = ext.toLower();

	if (e == "bmp")
	{
		return QObject::tr("Windows Bitmap");
	}
	else if (e == "jpeg" || e == "jpg")
	{
		return QObject::tr("Joint Photo document Experts Group");
	}
	else if (e == "gif")
	{
		return QObject::tr("Documents Interchange Format");
	}
	else if (e == "mng")
	{
		return QObject::tr("Multiple-image Network Documents");
	}
	else if (e == "pbm")
	{
		return QObject::tr("Portable Bit Map");
	}
	else if (e == "pgm")
	{
		return QObject::tr("Portable Grey Map");
	}
	else if (e == "png")
	{
		return QObject::tr("Portable Network Document");
	}
	else if (e == "ppm")
	{
		return QObject::tr("Portable Pixel Map");
	}
	else if (e == "xbm")
	{
		return QObject::tr("X Bitmap Format");
	}
	else if (e == "xpm")
	{
		return QObject::tr("X Pixel Map");
	}
	else if (e == "svg")
	{
		return QObject::tr("Scalable Vector Documents");
	}
	else if (e == "bw")
	{
		return QObject::tr("SGI Black & White");
	}
	else if (e == "eps")
	{
		return QObject::tr("Encapsulated PostScript");
	}
	else if (e == "epsf")
	{
		return QObject::tr("Encapsulated PostScript Format");
	}
	else if (e == "epsi")
	{
		return QObject::tr("Encapsulated PostScript Interchange");
	}
	else if (e == "ico")
	{
		return QObject::tr("Windows Icon");
	}
	else if (e == "jp2")
	{
		return QObject::tr("JPEG 2000");
	}
	else if (e == "pcx")
	{
		return QObject::tr("ZSoft Paintbrush");
	}
	else if (e == "pic")
	{
		return QObject::tr("PC Paint");
	}
	else if (e == "rgb" || e == "rgba" || e == "sgi")
	{
		return QObject::tr("SGI-Bilddatei");
	}
	else if (e == "tga")
	{
		return QObject::tr("Targa Image File");
	}
	else if (e == "tif" || e == "tiff")
	{
		return QObject::tr("Tagged Image File Format");
	}
	else
	{
		return ext.toUpper();
	}
}
}

UITabDrawWidget::UITabDrawWidget(QWidget* parent, const IDocumentManager& documents,
                                 DocumentLifecycleCoordinator& documentLifecycle,
                                 const DraftingSettings& draftingSettings)
	: m_pWidget(parent)
	, m_documents(documents)
	, m_documentLifecycle(documentLifecycle)
	, m_draftingSettings(draftingSettings)
	, m_currentMdiWindow(nullptr)
	, m_pTabDrawList(new std::vector<SingleTabDrawDataRibbon*>())
	, m_pBackTabDrawWidget(nullptr)
	, m_pPenWidget(nullptr)
	, m_pDrawBackWidget(nullptr)
	, m_commandDispatcher(nullptr)
	, m_pBottomWidget(nullptr)
{
	m_documentSavedSub = m_documentLifecycle.eventBus().subscribe<DocumentSavedEvent>(
		[this](const DocumentSavedEvent& event) { onDocumentSaved(event); });
	m_documentHistoryChangedSub = m_documentLifecycle.eventBus().subscribe<DocumentHistoryChangedEvent>(
		[this](const DocumentHistoryChangedEvent& event) { onDocumentHistoryChanged(event); });
}

UITabDrawWidget::~UITabDrawWidget()
{
	m_documentSavedSub.reset();
	m_documentHistoryChangedSub.reset();
	if (m_pTabDrawList)
	{
		for (SingleTabDrawDataRibbon* tab : *m_pTabDrawList)
		{
			if (tab && tab->mdiWindow)
			{
				m_documentLifecycle.unregisterDocument(tab->mdiWindow->getDocument());
			}
		}
		m_pTabDrawList->clear();
		delete m_pTabDrawList;
		m_pTabDrawList = nullptr;
	}
}

QWidget* UITabDrawWidget::createTabDrawWidget(QMdiArea* drawBackWidget, CommandDispatcher* commandDispatcher, UIBottomWindow* pBottomWidget)
{
 	m_pDrawBackWidget = drawBackWidget;
	m_commandDispatcher = commandDispatcher;
	m_pBottomWidget = pBottomWidget;

	// 底板
	QWidget* tabDrawWidget = new QWidget(m_pWidget);
	m_pBackTabDrawWidget = tabDrawWidget;
	tabDrawWidget->move(1, 160);
	tabDrawWidget->resize(1920, kTabBarHeight);
	tabDrawWidget->setAutoFillBackground(true);
	tabDrawWidget->setObjectName("drawingTabBarWidget");

	// 选项卡
	SingleTabDrawDataRibbon* singleTabDraw = new SingleTabDrawDataRibbon();
	singleTabDraw->tabBack = tabDrawWidget;
	singleTabDraw->name = "Drawing1";
	singleTabDraw->fullPath = "Drawing1.ocd";
	singleTabDraw->number = 1;
	singleTabDraw->mdiWindow = createMdiWindow();
	singleTabDraw->isCurrent = true;
	m_currentMdiWindow = singleTabDraw->mdiWindow;
	newTabDraw(singleTabDraw);

	// 新增按钮
	QToolButton* newDraw = new QToolButton(tabDrawWidget);
	newDraw->setProperty("isDrawingTabNewButton", true);
	newDraw->resize(kNewTabButtonWidth, kTabBarHeight);
	newDraw->setAutoRaise(true);
	newDraw->setFocusPolicy(Qt::NoFocus);
	newDraw->setIcon(QIcon(":/ribbon/tabbar/new.svg"));
	newDraw->setIconSize(QSize(13, 13));
	connect(newDraw, &QToolButton::clicked, this, [this]() {
		if (m_commandDispatcher)
		{
			m_commandDispatcher->dispatch(QStringLiteral("ext.file.new"));
		}
	});

	// docView绘图区域的当前画笔栏
	m_pPenWidget = new QWidget(m_pWidget);
	m_pPenWidget->move(1, 186);
	m_pPenWidget->resize(700, kPenBarHeight);
	m_pPenWidget->setAutoFillBackground(true);
	QHBoxLayout* penLayout = new QHBoxLayout(m_pPenWidget);
	penLayout->setContentsMargins(0, 0, 0, 0);
	penLayout->setSpacing(0);
 	m_pCurrentActivePen = new UICurrentActivePen(m_pPenWidget, m_documents);
	penLayout->addWidget(m_pCurrentActivePen, 0, Qt::AlignLeft | Qt::AlignVCenter);
	penLayout->addStretch();
	m_pCurrentActivePen->setPen(m_currentMdiWindow->getDocument());

	registerMdiDocument(m_currentMdiWindow);
	if (m_currentMdiWindow && m_currentMdiWindow->getDocument())
	{
		m_documentLifecycle.notifyDocumentCreated(*m_currentMdiWindow->getDocument());
	}
	publishActiveDocumentChanged();

	return tabDrawWidget;
}

void UITabDrawWidget::layoutWidgets(int contentTop, int windowWidth, int windowHeight, int bottomHeight)
{
	if (m_pBackTabDrawWidget == nullptr || m_pDrawBackWidget == nullptr)
	{
		return;
	}

	const int safeTop = qMax(0, contentTop);
	const int safeWidth = qMax(0, windowWidth);
	const int safeBottomHeight = qMax(0, bottomHeight);

	m_pBackTabDrawWidget->setGeometry(0, safeTop, safeWidth, kTabBarHeight);

	const int drawingTop = safeTop + kTabBarHeight;
	if (m_pPenWidget)
	{
		const int preferredPenWidth = m_pCurrentActivePen
			? qMax(m_pCurrentActivePen->minimumWidth(), m_pCurrentActivePen->sizeHint().width())
			: m_pPenWidget->sizeHint().width();
		const int penWidth = qMin(safeWidth, qMax(0, preferredPenWidth));
		m_pPenWidget->setGeometry(0, drawingTop, penWidth, kPenBarHeight);
	}

	const int drawingHeight = qMax(0, windowHeight - drawingTop - safeBottomHeight);
	m_pDrawBackWidget->setGeometry(0, drawingTop, safeWidth, drawingHeight);

	for (auto& tabData : *m_pTabDrawList)
	{
		if (tabData->mdiWindow)
		{
			tabData->mdiWindow->resize(m_pDrawBackWidget->size());
		}
	}

	layoutTabButtons();
	m_pBackTabDrawWidget->raise();
	if (m_pPenWidget)
	{
		m_pPenWidget->raise();
	}
}

MDIWindow* UITabDrawWidget::getCurrentMdiWindow()
{
	return m_currentMdiWindow;
}

SingleTabDrawDataRibbon* UITabDrawWidget::getCurrentTabDrawData()
{
	for (auto& item : *m_pTabDrawList)
	{
		if (m_currentMdiWindow == item->mdiWindow)
		{
			return item;
		}
	}

	return nullptr;
}

SingleTabDrawDataRibbon* UITabDrawWidget::getTabDrawDataOfDocument(const DmDocument* document) const
{
	if (!document || !m_pTabDrawList)
	{
		return nullptr;
	}
	for (auto& item : *m_pTabDrawList)
	{
		if (item && item->mdiWindow && item->mdiWindow->getDocument() == document)
		{
			return item;
		}
	}
	return nullptr;
}

MDIWindow* UITabDrawWidget::findWindowOfDocument(const DmDocument* document) const
{
	if (!document)
	{
		return nullptr;
	}
	if (SingleTabDrawDataRibbon* tab = getTabDrawDataOfDocument(document))
	{
		return tab->mdiWindow;
	}
	if (m_openingMdiWindow && m_openingMdiWindow->getDocument() == document)
	{
		return m_openingMdiWindow;
	}
	return nullptr;
}


std::vector<SingleTabDrawDataRibbon*>* UITabDrawWidget::getTabDrawList()
{
	return m_pTabDrawList;
}

std::vector<DmDocument*> UITabDrawWidget::getDocuments() const
{
	std::vector<DmDocument*> docs;
	for (auto doc : *m_pTabDrawList)
	{
		docs.emplace_back(doc->mdiWindow->getDocument());
	}
	return docs;
}

std::vector<GuiDocumentView*> UITabDrawWidget::getDocumentViews() const
{
	std::vector<GuiDocumentView*> views;
	for (QMdiSubWindow* window : m_pDrawBackWidget->subWindowList())
	{
		auto* m = qobject_cast<MDIWindow*>(window);
		if (m && m->getDocumentView())
		{
			views.push_back(m->getDocumentView());
		}
	}
	return views;
}

void UITabDrawWidget::newTabDraw(SingleTabDrawDataRibbon* newTab)
{
	// 选项卡
	QWidget* drawWidget = new QWidget(newTab->tabBack);
	drawWidget->setProperty("isDrawingTab", true);
	drawWidget->resize(kDefaultTabWidth, kTabBarHeight);
	drawWidget->move(static_cast<int>(m_pTabDrawList->size()) * kDefaultTabWidth + kNewTabButtonWidth, 0);
	m_currentBtnWidget = drawWidget;
	m_currentPos = drawWidget->pos();
	if (newTab->isCurrent)
	{
		m_currentMdiWindow = newTab->mdiWindow;
	}

	drawWidget->show();
	newTab->theWidget = drawWidget;

	// 选项卡名字
	QPushButton* textBtn = new QPushButton(drawWidget);
	textBtn->setProperty("isDrawingTabText", true);
	textBtn->setFlat(true);
	textBtn->setFocusPolicy(Qt::NoFocus);
	const int initialCloseX = kDefaultTabWidth - kTabCloseButtonSize - kTabCloseButtonRightMargin;
	textBtn->resize(initialCloseX, kTabBarHeight);
	textBtn->show();
	textBtn->setToolTip(newTab->fullPath);
	connect(textBtn, &QPushButton::clicked, drawWidget, [this, textBtn, drawWidget] {
		// 设置其他按钮为不选中
		for (int i = 0; i < m_pTabDrawList->size(); ++i)
		{
			SingleTabDrawDataRibbon* tabData = (*m_pTabDrawList)[i];
			if (tabData->textBtn == textBtn)
			{
				if (false == tabData->isCurrent)
				{
					tabData->isCurrent = true;

					// 调整当前画布大小
					tabData->mdiWindow->resize(m_pDrawBackWidget->width(), m_pDrawBackWidget->height());
					// 显示画布
					tabData->mdiWindow->show();
					// 将这个画布设为当前
					m_currentMdiWindow = tabData->mdiWindow;
					setChangeTabDrawArea();
				}
			}
			else
			{
				tabData->isCurrent = false;

				// 画布隐藏
				tabData->mdiWindow->hide();
			}

			// 刷新stylesheet
			updateTabStyleSheet(tabData);
		}
	});
	newTab->textBtn = textBtn;
	textBtn->installEventFilter(this);
	// 关闭按钮
	QPushButton* closeDraw = new QPushButton(drawWidget);
	closeDraw->setProperty("isTabCloseButton", true);
	closeDraw->setFlat(true);
	closeDraw->setFocusPolicy(Qt::NoFocus);
	closeDraw->setIcon(QIcon(":/ribbon/tabbar/close.svg"));
	closeDraw->setIconSize(QSize(kTabCloseIconSize, kTabCloseIconSize));
	closeDraw->resize(kTabCloseButtonSize, kTabCloseButtonSize);
	closeDraw->move(initialCloseX, (kTabBarHeight - kTabCloseButtonSize) / 2);
	closeDraw->show();
	connect(closeDraw, &QPushButton::clicked, newTab->tabBack, [this, newTab, drawWidget, closeDraw] {
		closeTab(newTab);
		layoutTabButtons();
	});
	newTab->closeDraw = closeDraw;

	// 初始化画布
	newTab->mdiWindow->resize(m_pDrawBackWidget->width(), m_pDrawBackWidget->height());
	newTab->mdiWindow->setWindowFlags(Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint);

	if (newTab->isCurrent)
	{
		// 设置其他按钮为不选中
		for (int i = 0; i < m_pTabDrawList->size(); ++i)
		{
			SingleTabDrawDataRibbon* tabData = (*m_pTabDrawList)[i];
			if (tabData->isCurrent)
			{
				tabData->isCurrent = false;
				// 刷新stylesheet
				updateTabStyleSheet(tabData);
			}

			// 设置不选中的画布隐藏
			tabData->mdiWindow->hide();
		}
	}
	// 刷新stylesheet
	updateTabStyleSheet(newTab);
	updateTabTitle(newTab);
	m_pTabDrawList->emplace_back(newTab);
	m_btnIndex = static_cast<int>((*m_pTabDrawList).size()) - 1;
	layoutTabButtons();
}

void UITabDrawWidget::renameTabDraw(SingleTabDrawDataRibbon* tab, const QString& fileName, const QString& fullFileName)
{
	if (!tab)
	{
		return;
	}
	QString copyFileName = fileName;
	const int index = copyFileName.lastIndexOf('.');
	if (index >= 0)
	{
		copyFileName.truncate(index);
	}
	tab->name = copyFileName;
	tab->fullPath = fullFileName;

	// 过长名字显示省略号，并保留未保存 * 标记
	if (tab->textBtn)
	{
		tab->textBtn->setToolTip(fullFileName);
		updateTabTitle(tab);
	}
}

void UITabDrawWidget::setDocumentCloseGuard(DocumentCloseGuard guard)
{
	m_documentCloseGuard = std::move(guard);
}

void UITabDrawWidget::closeTab(SingleTabDrawDataRibbon* newTab)
{
	if (!newTab || !m_pTabDrawList)
	{
		return;
	}
	DmDocument* closingCandidate = newTab->mdiWindow ? newTab->mdiWindow->getDocument() : nullptr;
	if (m_documentCloseGuard && !m_documentCloseGuard(closingCandidate))
	{
		return;
	}
	bool isCancel = slotFileClosing(newTab->mdiWindow);
	if (isCancel)
	{
		return;
	}

	// 移动受影响的选项卡
	int numb = -1;
	for (int i = 0; i < m_pTabDrawList->size(); ++i)
	{
		SingleTabDrawDataRibbon* tabData = (*m_pTabDrawList)[i];
		if (tabData == newTab)
		{
			numb = i;
		}

		if (numb != -1 && i > numb)
		{
			auto pos_x = tabData->theWidget->pos().x();
			auto width = tabData->theWidget->width();
			tabData->theWidget->move(pos_x - width, 0);
		}
	}

	if (numb == -1)
	{
		return;
	}

	// 如果关闭的是当前选中的选项卡清空当前画布
	const bool closedWasCurrent = (*m_pTabDrawList)[numb]->isCurrent;
	if (closedWasCurrent)
	{
		m_currentMdiWindow = nullptr;
	}

	// 删除数组对应元素：销毁前发 DocumentClosing 并摘除桥接，销毁后发 DocumentClosed
	DmDocument* closingDoc = newTab->mdiWindow ? newTab->mdiWindow->getDocument() : nullptr;
	const void* closedDocKey = closingDoc;
	if (closingDoc)
	{
		m_documentLifecycle.notifyDocumentClosing(*closingDoc);
	}

	// 释放资源
	delete newTab->mdiWindow;
	delete newTab->textBtn;
	delete newTab->closeDraw;
	if (newTab->theWidget)
	{
		newTab->theWidget->hide();
		if (m_pTabDrawList->size() == 1)
		{
			delete newTab->theWidget;
		}
	}
	delete newTab;

	(*m_pTabDrawList).erase((*m_pTabDrawList).begin() + numb);

	if (closedDocKey)
	{
		m_documentLifecycle.notifyDocumentClosed(closedDocKey);
	}

	// 如果还有选项卡,选中状态移动到前一个选项卡
	if (m_currentMdiWindow == nullptr && (*m_pTabDrawList).size() > 0)
	{
		if (numb == 0)
		{
			numb = 1;
		}

		SingleTabDrawDataRibbon* preTabData = (*m_pTabDrawList)[(size_t)numb - 1];
		preTabData->isCurrent = true;
		updateTabStyleSheet(preTabData);
		// 调整当前画布大小
		preTabData->mdiWindow->resize(m_pDrawBackWidget->width(), m_pDrawBackWidget->height());
		// 显示画布
		preTabData->mdiWindow->show();
		// 将这个画布设为当前
		m_currentMdiWindow = preTabData->mdiWindow;
		setChangeTabDrawArea();
	}
	else if (m_currentMdiWindow == nullptr && (*m_pTabDrawList).size() == 0)
	{
		// 底部状态栏置灰
		tabClearEvent();
	}
}

MDIWindow* UITabDrawWidget::createMdiWindow()
{
	MDIWindow* w = new MDIWindow(m_documents, m_pDrawBackWidget, Qt::WindowType::Widget,
	                             &m_documentLifecycle.eventBus());
	if (GuiDocumentView* view = w->getDocumentView())
	{
		view->setDefaultSnapMode(m_draftingSettings.snapMode());
	}
	return w;
}

void UITabDrawWidget::registerMdiDocument(MDIWindow* w)
{
	if (!w || !w->getAppDocument())
	{
		return;
	}
	GuiDocumentView* view = w->getDocumentView();
	m_documentLifecycle.registerDocument(*w->getAppDocument(), view, qobject_cast<UIView*>(view));
}

void UITabDrawWidget::onDocumentSaved(const DocumentSavedEvent& event)
{
	if (event.isAutoSave || !event.document)
	{
		return;
	}
	SingleTabDrawDataRibbon* tabData = getTabDrawDataOfDocument(event.document);
	if (!tabData || !tabData->mdiWindow)
	{
		return;
	}
	const QString savedPath = !event.filePath.isEmpty()
		? event.filePath
		: (tabData->mdiWindow->getAppDocument() ? tabData->mdiWindow->getAppDocument()->fileService().filename() : QString());
	if (savedPath.isEmpty())
	{
		updateTabTitle(tabData);
		return;
	}
	const QString fileName = QFileInfo(savedPath).fileName();
	MDIWindow* w = tabData->mdiWindow;
	w->setWindowTitle(fileName + "[*]");
	if (w->getDocumentView() && w->getDocumentView()->isDraftMode())
	{
		w->setWindowTitle(w->windowTitle() + " [" + tr("Draft Mode") + "]");
	}
	renameTabDraw(tabData, fileName, savedPath);
}

void UITabDrawWidget::onDocumentHistoryChanged(const DocumentHistoryChangedEvent& event)
{
	if (!event.document)
	{
		return;
	}
	if (SingleTabDrawDataRibbon* tabData = getTabDrawDataOfDocument(event.document))
	{
		updateTabTitle(tabData);
	}
}

void UITabDrawWidget::updateTabTitle(SingleTabDrawDataRibbon* tabData)
{
	if (!tabData)
	{
		return;
	}
	const bool modified = (tabData->mdiWindow && tabData->mdiWindow->getDocument())
		? tabData->mdiWindow->getDocument()->isModified()
		: false;
	if (tabData->mdiWindow)
	{
		tabData->mdiWindow->setWindowModified(modified);
	}
	if (!tabData->textBtn)
	{
		return;
	}

	// 扣除 QSS padding 等内容边距，避免右侧文字和未保存 * 标记被裁切
	QStyleOptionButton opt;
	opt.initFrom(tabData->textBtn);
	const QRect contentRect = tabData->textBtn->style()->subElementRect(
		QStyle::SE_PushButtonContents, &opt, tabData->textBtn);
	constexpr int kTextSafetyMarginPx = 2;
	int availableWidth = contentRect.width();
	if (availableWidth <= 0 && tabData->textBtn->width() > 0)
	{
		availableWidth = tabData->textBtn->width();
	}
	availableWidth = qMax(0, availableWidth - kTextSafetyMarginPx);

	const QFontMetrics elideFont = tabData->textBtn->fontMetrics();
	const QString suffix = modified ? QStringLiteral("*") : QString();
	const int suffixWidth = modified ? elideFont.horizontalAdvance(suffix) : 0;
	const int nameMaxWidth = qMax(0, availableWidth - suffixWidth);
	const QString displayText =
		elideFont.elidedText(tabData->name, Qt::ElideMiddle, nameMaxWidth) + suffix;
	tabData->textBtn->setText(displayText);
}

QWidget* UITabDrawWidget::getBackTabDrawWidget()
{
	return m_pBackTabDrawWidget;
}

void UITabDrawWidget::closeTabAll()
{
	slotFileCloseAll();

	// 顶部/左右菜单栏关闭或置灰
	tabClearEvent();
}

UICurrentActivePen* UITabDrawWidget::getCurrentActivePen()
{
	return m_pCurrentActivePen;
}

void UITabDrawWidget::slotFileNew(const QString& fileName)
{
	SingleTabDrawDataRibbon* addSingleTabDraw = new SingleTabDrawDataRibbon();
	addSingleTabDraw->tabBack = m_pBackTabDrawWidget;

	// 为空表示新建文档
	if (fileName.isEmpty())
	{
		addSingleTabDraw->name = "Drawing" + QString::number(m_pTabDrawList->size() + 1);
		addSingleTabDraw->fullPath = addSingleTabDraw->name;
	}
	// 不为空表示（打开文件前）新建文档（后面填入数据）
	else
	{
		QFileInfo fileInfo(fileName);
		if (fileInfo.exists())
		{
			QString name = fileInfo.fileName();
			int index = name.lastIndexOf(".");
			name.truncate(index);
			addSingleTabDraw->name = name;
		}
		else
		{
			addSingleTabDraw->name = fileName;
		}
		addSingleTabDraw->fullPath = fileName;
	}
	addSingleTabDraw->number = m_pTabDrawList->size();
	addSingleTabDraw->mdiWindow = createMdiWindow();
	addSingleTabDraw->isCurrent = true;
	m_currentMdiWindow = addSingleTabDraw->mdiWindow;

	newTabDraw(addSingleTabDraw);
	m_currentMdiWindow->show();
	if (m_pCurrentActivePen)
	{
		m_pCurrentActivePen->setPen(m_currentMdiWindow->getDocument());
	}
	registerMdiDocument(m_currentMdiWindow);
	if (m_currentMdiWindow && m_currentMdiWindow->getDocument())
	{
		m_documentLifecycle.notifyDocumentCreated(*m_currentMdiWindow->getDocument());
	}
	tabChangeEvent();
}

void UITabDrawWidget::soltSetDrawingTabName(const QString& fileName)
{
	QFileInfo file(fileName);
	auto name = file.fileName();
	QString copyName = name;
	int index = copyName.lastIndexOf(".");
	if (index >= 0)
	{
		copyName.truncate(index);
	}
	for (int i = 0; i < m_pTabDrawList->size(); ++i)
	{
		SingleTabDrawDataRibbon* tabData = (*m_pTabDrawList)[i];
		if (tabData->isCurrent == true)
		{
			tabData->name = copyName;
			tabData->fullPath = fileName;
			if (tabData->textBtn)
			{
				tabData->textBtn->setToolTip(fileName);
			}
			updateTabTitle(tabData);
		}
	}
}

void UITabDrawWidget::slotFileOpen()
{
	UIFileDialog dlg(this);
	QString fileName = dlg.getOpenFile();
	slotFileOpen(fileName);
}

void UITabDrawWidget::slotFileExportImage()
{
	MDIWindow* w = m_currentMdiWindow;
	QString fn;
	if (w)
	{
		auto view = w->getDocumentView();
		view->setIsDrawCursor(false);

		// read default settings:
		DMSETTINGS->beginGroup("/Export");
		QString defDir = DMSETTINGS->readEntry("/ExportImage", AppRuntimeService::instance().homeDir());
		QString defFilter = DMSETTINGS->readEntry("/ExportImageFilter", QString("%1 (%2)(*.%2)").arg(extToFormat("png")).arg("png"));
		DMSETTINGS->endGroup();

		bool cancel = false;

		QStringList filters;
		QList<QByteArray> supportedImageFormats = QImageWriter::supportedImageFormats();

		for (QString format : supportedImageFormats)
		{
			format = format.toLower();
			QString st;
			if (format == "jpeg" || format == "tiff")
			{
				// Don't add the aliases
			}
			else
			{
				st = QString("%1 (%2)(*.%2)")
					.arg(extToFormat(format))
					.arg(format);
			}
			if (st.length() > 0)
			{
				filters.push_back(st);
			}
		}
		// revise list of filters
		filters.removeDuplicates();
		filters.sort();

		// set dialog options: filters, mode, accept, directory, filename
		QFileDialog fileDlg(this, tr("Export as"));

		fileDlg.setNameFilters(filters);
		fileDlg.setFileMode(QFileDialog::AnyFile);
		fileDlg.selectNameFilter(defFilter);
		fileDlg.setAcceptMode(QFileDialog::AcceptSave);
		fileDlg.setDirectory(defDir);
		fn = QFileInfo(w->getAppDocument() ? w->getAppDocument()->fileService().filename() : QString()).baseName();
		if (nullptr == fn)
		{
			fn = "unnamed";
		}
		fileDlg.selectFile(fn);

		if (fileDlg.exec() == QDialog::Accepted)
		{
			QStringList files = fileDlg.selectedFiles();
			if (!files.isEmpty())
			{
				fn = files[0];
			}
			cancel = false;
		}
		else
		{
			cancel = true;
		}

		// store new default settings:
		if (!cancel)
		{
			DMSETTINGS->beginGroup("/Export");
			DMSETTINGS->writeEntry("/ExportImage", QFileInfo(fn).absolutePath());
			DMSETTINGS->writeEntry("/ExportImageFilter", fileDlg.selectedNameFilter());
			DMSETTINGS->endGroup();

			// find out extension:
			QString filter = fileDlg.selectedNameFilter();
			QString format = "";
			int i = filter.indexOf("(*.");
			if (i != -1)
			{
				int i2 = filter.indexOf(QRegularExpression("[) ]"), i);
				format = filter.mid(i + 3, i2 - (i + 3));
				format = format.toUpper();
			}

			// append extension to file:
			if (!QFileInfo(fn).fileName().contains("."))
			{
				fn.push_back("." + format.toLower());
			}

			slotFileExport(fn, format, QSize(), QSize(), 0, 0);
		}

		view->setIsDrawCursor(true);
	}
}

void UITabDrawWidget::slotFileSave()
{
	if (slotFileSave(m_currentMdiWindow))
	{
		// 更新最近文件菜单
		// recentFiles->updateRecentFilesMenu();
	}
}

void UITabDrawWidget::slotFileSaveAs()
{
	if (slotFileSave(m_currentMdiWindow, true))
	{
		// 更新最近文件菜单
		// recentFiles->updateRecentFilesMenu();
	}
}

void UITabDrawWidget::slotFileSaveAll()
{
	for (auto item : *m_pTabDrawList)
	{
		auto w = item->mdiWindow;
		if (w && w->getDocument()->isModified())
		{
			if (!slotFileSave(w))
			{
				break;
			}
		}
	}

	// 更新最近打开文件栏
	//recentFiles->updateRecentFilesMenu();
}

void UITabDrawWidget::slotFileCloseAll()
{
	if (m_pTabDrawList)
	{
		for (auto it = m_pTabDrawList->size(); it > 0; --it)
		{
			closeTab((*m_pTabDrawList)[it - 1]);
		}
	}
}

int UITabDrawWidget::showCloseDialog(MDIWindow* w, bool showSaveAll)
{
	UIExitDialog dlg(this);
	dlg.setShowSaveAll(showSaveAll);
	dlg.setTitle(QObject::tr("Closing Drawing"));
	if (w && w->getDocument()->isModified())
	{
		QString fn = w->getAppDocument() ? w->getAppDocument()->fileService().filename() : QString();
		if (fn.isEmpty())
		{
			fn = w->windowTitle();
		}
		else if (fn.length() > 50)
		{
			fn = QString("%1...%2").arg(fn.left(24)).arg(fn.right(24));
		}

		dlg.setText(QObject::tr("Save changes to the following item?\n%1").arg(fn));
		return dlg.exec();
	}
	return -1; // should never get here; please send only modified documents
}

void UITabDrawWidget::slotFileOpen(const QString& fileName)
{
	if (fileName.isEmpty())
	{
		return;
	}

	QSettings settings;

	QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));

	// 检查文件是否已经打开，如果是则切换到现有标签页
	QFileInfo openFileInfo(fileName);
	QString openFilePath = openFileInfo.canonicalFilePath();
	if (!openFilePath.isEmpty())
	{
		for (int i = 0; i < m_pTabDrawList->size(); ++i)
		{
			SingleTabDrawDataRibbon* tabData = (*m_pTabDrawList)[i];
			QString existingPath = QFileInfo(tabData->fullPath).canonicalFilePath();
			if (!existingPath.isEmpty() && existingPath == openFilePath)
			{
				// 文件已打开，切换到该标签页
				for (int j = 0; j < m_pTabDrawList->size(); ++j)
				{
					SingleTabDrawDataRibbon* td = (*m_pTabDrawList)[j];
					td->isCurrent = (td == tabData);
					if (td->isCurrent)
					{
						td->mdiWindow->resize(m_pDrawBackWidget->width(), m_pDrawBackWidget->height());
						td->mdiWindow->show();
						m_currentMdiWindow = td->mdiWindow;
					}
					else
					{
						td->mdiWindow->hide();
					}
					updateTabStyleSheet(td);
				}
				QApplication::restoreOverrideCursor();
				setChangeTabDrawArea();
				return;
			}
		}
	}

	if (!openFileInfo.exists())
	{
		QApplication::restoreOverrideCursor();
		return;
	}

	// 先在独立隐藏窗口中完成读盘；失败时直接静默销毁，避免产生虚假标签页与生命周期事件
	MDIWindow* w = createMdiWindow();
	m_openingMdiWindow = w;
	const bool res = w->slotFileOpen(fileName);
	m_openingMdiWindow = nullptr;
	if (!res)
	{
		delete w;
		QApplication::restoreOverrideCursor();
		return;
	}

	// 兼容打开备份后改名为带时间戳副本的情况
	const QString loadedFileName = w->getAppDocument() ? w->getAppDocument()->fileService().filename() : QString();
	const QString actualFullPath = !loadedFileName.isEmpty() ? loadedFileName : fileName;
	const QString actualFileName = QFileInfo(actualFullPath).fileName();

	SingleTabDrawDataRibbon* addSingleTabDraw = new SingleTabDrawDataRibbon();
	addSingleTabDraw->tabBack = m_pBackTabDrawWidget;
	addSingleTabDraw->name = actualFileName;
	addSingleTabDraw->fullPath = actualFullPath;
	addSingleTabDraw->number = static_cast<int>(m_pTabDrawList->size());
	addSingleTabDraw->mdiWindow = w;
	addSingleTabDraw->isCurrent = true;
	m_currentMdiWindow = w;
	newTabDraw(addSingleTabDraw);
	w->show();

	w->setWindowTitle(actualFileName + "[*]");
	if (GuiDocumentView* view = w->getDocumentView())
	{
		view->zoomAuto();
		DMSETTINGS->beginGroup("/CADPreferences");
		if (DMSETTINGS->readNumEntry("/AutoZoomDrawing"))
		{
			view->zoomAuto();
		}
		DMSETTINGS->endGroup();

		if (settings.value("Appearance/DraftMode", 0).toBool())
		{
			QString draft_string = " [" + tr("Draft Mode") + "]";
			view->setDraftMode(true);
			view->redraw();
			w->setWindowTitle(w->windowTitle() + draft_string);
		}
	}

	QApplication::restoreOverrideCursor();

	// QApplication::restoreOverrideCursor() 之后再刷新标签文本与省略号
	renameTabDraw(addSingleTabDraw, actualFileName, actualFullPath);

	registerMdiDocument(w);
	if (w->getDocument())
	{
		m_documentLifecycle.notifyDocumentOpened(*w->getDocument(), actualFullPath);
	}
	setChangeTabDrawArea();
}

bool UITabDrawWidget::slotFileExport(const QString& name, const QString& format, QSize size, QSize borders, bool black, bool bw)
{
	MDIWindow* w = m_currentMdiWindow;
	if (w == nullptr)
	{
		return false;
	}

	DmDocument* document = w->getDocument();
	if (document == nullptr)
	{
		return false;
	}

	QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));

	bool ret = false;

	// 按当前视图画一帧取图（画进离屏目标再读回）：Vulkan 的画布是原生窗口，QWidget::grab() 取不到它的内容
	const QImage picture = w->getDocumentView()->grabFrame();

	// end the picture output
	if (format.toLower() != "svg")
	{
		QImageWriter iio;
		const QImage& img = picture;
		iio.setFileName(name);
		iio.setFormat(format.toLatin1());
		if (iio.write(img))
		{
			ret = true;
		}
	}
	QApplication::restoreOverrideCursor();

	if (ret)
	{
		//statusBar()->showMessage(tr("Export complete"), 2000);
	}
	else
	{
		//statusBar()->showMessage(tr("Export failed!"), 2000);
	}

	return ret;
}

bool UITabDrawWidget::slotFileSave(MDIWindow* w, bool forceSaveAs)
{
	QString name, msg;
	bool cancelled;
	if (!w)
	{
		return false;
	}

	if (w->getDocument()->isModified() || forceSaveAs)
	{
		name = w->getAppDocument() ? w->getAppDocument()->fileService().filename() : QString();

		msg = name.isEmpty() ? tr("Saving drawing...") : tr("Saving drawing: %1").arg(name);
		//statusBar()->showMessage(msg);
		bool res = forceSaveAs ? w->slotFileSaveAs(cancelled) : w->slotFileSave(cancelled);
		if (res)
		{
			if (cancelled)
			{
				// 用户取消文件对话框或保存前事件被否决
				return false;
			}
			// 标签页名与窗口标题统一由 onDocumentSaved() 订阅 DocumentSavedEvent 更新
		}
		else
		{
			const QString curName = w->getAppDocument() ? w->getAppDocument()->fileService().filename() : QString();
			msg = tr("Cannot save the file ") + curName
				+ tr(" , please check the filename and permissions.");
			//statusBar()->showMessage(msg, 2000);
			//commandWidget->appendHistory(msg);
			return slotFileSave(w, true);
		}
	}
	return true;
}

bool UITabDrawWidget::slotFileClosing(MDIWindow* pMdiWin)
{
	bool cancel = false;
	if (pMdiWin && pMdiWin->getDocument()->isModified())
	{
		switch (showCloseDialog(pMdiWin))
		{
		case UIExitDialog::Save:
			cancel = !doSave(pMdiWin);
			break;
		case UIExitDialog::Cancel:
			cancel = true;
			break;
		}
	}
	if (!cancel)
	{
		doClose(pMdiWin);
	}

	return cancel;
}

bool UITabDrawWidget::doSave(MDIWindow* w, bool forceSaveAs)
{
	QString name, msg;
	bool cancelled;
	if (!w)
	{
		return false;
	}

	if (w->getDocument()->isModified() || forceSaveAs)
	{
		name = w->getAppDocument() ? w->getAppDocument()->fileService().filename() : QString();
		if (name.isEmpty())
		{
			//doActivate(w); // show the user the drawing for save as
		}
		msg = name.isEmpty() ? tr("Saving drawing...") : tr("Saving drawing: %1").arg(name);
		//statusBar()->showMessage(msg);
		bool res = forceSaveAs ? w->slotFileSaveAs(cancelled) : w->slotFileSave(cancelled);
		if (res)
		{
			if (cancelled)
			{
				//statusBar()->showMessage(tr("Save cancelled"), 2000);
				return false;
			}
			name = w->getAppDocument() ? w->getAppDocument()->fileService().filename() : QString();
			msg = tr("Saved drawing: %1").arg(name);
			//statusBar()->showMessage(msg, 2000);
			//commandWidget->appendHistory(msg);
		}
		else
		{
			const QString curName = w->getAppDocument() ? w->getAppDocument()->fileService().filename() : QString();
			msg = tr("Cannot save the file ") + curName + tr(" , please check the filename and permissions.");
			//statusBar()->showMessage(msg, 2000);
			//commandWidget->appendHistory(msg);
			return doSave(w, true);
		}
	}
	return true;
}

void UITabDrawWidget::doClose(MDIWindow* w, bool activateNext)
{
	Q_UNUSED(activateNext);
	if (!w)
	{
		return;
	}
	if (GuiDocumentView* view = w->getDocumentView())
	{
		view->killAllActionsOnClose();
	}
}

void UITabDrawWidget::setChangeTabDrawArea()
{
	if (m_pCurrentActivePen && m_currentMdiWindow)
	{
		m_pCurrentActivePen->setPen(m_currentMdiWindow->getDocument());
	}

	tabChangeEvent();
}

void UITabDrawWidget::tabClearEvent()
{
	// 底部状态栏置灰
	if (m_pBottomWidget && m_pBottomWidget->getWidget())
	{
		m_pBottomWidget->getWidget()->setEnabled(false);
	}
	publishActiveDocumentChanged();
}

void UITabDrawWidget::publishActiveDocumentChanged()
{
	if (!m_currentMdiWindow)
	{
		m_documentLifecycle.notifyActiveDocumentChanged(nullptr, nullptr, nullptr, nullptr);
		return;
	}
	GuiDocumentView* view = m_currentMdiWindow->getDocumentView();
	m_documentLifecycle.notifyActiveDocumentChanged(
		m_currentMdiWindow->getDocument(),
		view,
		qobject_cast<UIView*>(view),
		m_currentMdiWindow->getSelection());
}

void UITabDrawWidget::layoutTabButtons()
{
	if (m_pBackTabDrawWidget == nullptr || m_pTabDrawList == nullptr || m_pTabDrawList->empty())
	{
		return;
	}

	const int tabCount = static_cast<int>(m_pTabDrawList->size());
	const int availableWidth = qMax(0, m_pBackTabDrawWidget->width() - kNewTabButtonWidth);
	int tabWidth = kDefaultTabWidth;
	if (tabCount * kDefaultTabWidth > availableWidth)
	{
		tabWidth = tabCount > 0 ? availableWidth / tabCount : kDefaultTabWidth;
	}
	tabWidth = qMax(kMinimumTabWidth, tabWidth);

	for (int i = 0; i < tabCount; ++i)
	{
		SingleTabDrawDataRibbon* tabData = (*m_pTabDrawList)[i];
		if (tabData == nullptr || tabData->theWidget == nullptr)
		{
			continue;
		}

		tabData->theWidget->resize(tabWidth, kTabBarHeight);
		tabData->theWidget->move(i * tabWidth + kNewTabButtonWidth, 0);

		if (m_currentBtnWidget == tabData->theWidget)
		{
			m_currentPos = tabData->theWidget->pos();
		}

		if (tabData->textBtn)
		{
			const int textWidth = qMax(0, tabWidth - kTabCloseButtonSize - kTabCloseButtonRightMargin);
			tabData->textBtn->resize(textWidth, kTabBarHeight);
			updateTabTitle(tabData);
		}

		if (tabData->closeDraw)
		{
			const int closeX = qMax(0, tabWidth - kTabCloseButtonSize - kTabCloseButtonRightMargin);
			tabData->closeDraw->setIconSize(QSize(kTabCloseIconSize, kTabCloseIconSize));
			tabData->closeDraw->resize(kTabCloseButtonSize, kTabCloseButtonSize);
			tabData->closeDraw->move(closeX, (kTabBarHeight - kTabCloseButtonSize) / 2);
			tabData->closeDraw->raise();
		}
	}
}

void UITabDrawWidget::updateTabStyleSheet(SingleTabDrawDataRibbon* tabData)
{
	if (tabData->isCurrent)
	{
		tabData->theWidget->setProperty("isCurrentTab", true);
	}
	else
	{
		tabData->theWidget->setProperty("isCurrentTab", false);
	}
	tabData->theWidget->style()->unpolish(tabData->theWidget);
	tabData->theWidget->style()->polish(tabData->theWidget);
	tabData->textBtn->style()->unpolish(tabData->textBtn);
	tabData->textBtn->style()->polish(tabData->textBtn);
	tabData->closeDraw->style()->unpolish(tabData->closeDraw);
	tabData->closeDraw->style()->polish(tabData->closeDraw);
}

void UITabDrawWidget::updateUICurrentActivePen()
{
	if (m_pCurrentActivePen && m_currentMdiWindow)
	{
		m_pCurrentActivePen->update(m_currentMdiWindow->getDocument());
	}
}

bool UITabDrawWidget::eventFilter(QObject* obj, QEvent* e)
{
	QEvent::Type eventNow = e->type();
	auto classname = obj->metaObject()->className();
	QString objName = obj->objectName();
	if (QEvent::MouseButtonPress == eventNow)
	{
		QMouseEvent* evev = dynamic_cast<QMouseEvent*>(e);
		QPushButton* btn = dynamic_cast<QPushButton*>(obj);

		if (Qt::LeftButton == evev->button())
		{
			for (int i = 0; i < m_pTabDrawList->size(); ++i)
			{
				if ((*m_pTabDrawList)[i]->textBtn == btn)
				{
					m_currentBtnWidget = (*m_pTabDrawList)[i]->theWidget;
					m_currentPos = (*m_pTabDrawList)[i]->theWidget->pos();
					m_btnIndex = i;
				}
			}

			m_isPress = true;
			m_startPos = evev->globalPosition().toPoint();
			m_tmpPos = m_currentPos;
		}
	}
	else if (QEvent::MouseButtonRelease == eventNow)
	{
		m_isPress = false;
		m_currentBtnWidget->move(m_currentPos);
	}
	else if (QEvent::MouseMove == eventNow)
	{
		QMouseEvent* evev = dynamic_cast<QMouseEvent*>(e);
		if (true == m_isPress)
		{
			QPoint movePoint = evev->globalPosition().toPoint() - m_startPos;
			m_currentBtnWidget->move(m_tmpPos.x() + movePoint.x(), 0);
			double left_right = m_currentPos.x() - m_currentBtnWidget->pos().x();
			if (left_right < 0 && (*m_pTabDrawList).size() > m_btnIndex + 1)
			{
				double dist = std::abs(m_currentBtnWidget->x() - (*m_pTabDrawList)[m_btnIndex + 1]->theWidget->x());
				if (dist < m_currentBtnWidget->width() / 2)
				{
					swapBtnWidget(m_btnIndex, m_btnIndex + 1);
				}				
			}
			else if (left_right > 0 && m_btnIndex > 0)
			{
				double dist = std::abs(m_currentBtnWidget->x() - (*m_pTabDrawList)[m_btnIndex - 1]->theWidget->x());
				if (dist < m_currentBtnWidget->width() / 2)
				{
					swapBtnWidget(m_btnIndex, m_btnIndex - 1);
				}			
			}
		}
	}
	return QWidget::eventFilter(obj, e);
}

void UITabDrawWidget::swapBtnWidget(int currentIndex, int index)
{
	QPoint pos = (*m_pTabDrawList)[index]->theWidget->pos();
	(*m_pTabDrawList)[index]->theWidget->move(m_currentPos);

	SingleTabDrawDataRibbon* ribbon = (*m_pTabDrawList)[currentIndex];
	(*m_pTabDrawList)[currentIndex] = (*m_pTabDrawList)[index];
	(*m_pTabDrawList)[index] = ribbon;
	
	m_currentPos = pos;
	m_btnIndex = index;
}

void UITabDrawWidget::tabChangeEvent()
{
	if (m_pBottomWidget)
	{
		if (QWidget* bottomBar = m_pBottomWidget->getWidget())
		{
			bottomBar->setEnabled(m_currentMdiWindow != nullptr);
		}
		m_pBottomWidget->redrawBottomWidget(m_currentMdiWindow);
	}
	publishActiveDocumentChanged();
}
