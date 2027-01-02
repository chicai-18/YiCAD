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

/// @file ApplicationWindow.cpp
/// @brief 应用程序主窗口实现，管理Ribbon界面、绘图区域、图层面板和事件分发

#include "ApplicationWindow.h"
#include <QFile>
#include <QTextEdit>
#include <QAbstractButton>
#include <QFileDialog>
#include "SARibbonBar.h"
#include "SARibbonCategory.h"
#include <QPushButton>
#include <QMessageBox>
#include "SARibbonPannel.h"
#include "SARibbonToolButton.h"
#include <QAction>
#include <QMenu>
#include <QStatusBar>
#include <QDebug>
#include <QElapsedTimer>
#include <QRadioButton>
#include <QButtonGroup>
#include <QWidgetAction>
#include "SARibbonMenu.h"
#include "SARibbonComboBox.h"
#include "SARibbonLineEdit.h"
#include "SARibbonGallery.h"
#include "SARibbonCheckBox.h"
#include "SARibbonQuickAccessBar.h"
#include "SARibbonButtonGroupWidget.h"
#include "SARibbonApplicationButton.h"
#include "SARibbonCustomizeWidget.h"
#include "SAWindowButtonGroup.h"
#include <QCalendarWidget>
#include "SARibbonCustomizeDialog.h"
#include <QXmlStreamWriter>
#include <QTextStream>
#include <QFontComboBox>
#include <QLabel>
#include "SAFramelessHelper.h"
#include "CustomComboboxItem.h"
#include <QListWidget>
#include <QMdiArea>
#include <QString>
#include <QApplication>
#include <QToolBar>
#include <QDockWidget>
#include <QToolButton>
#include <QTabWidget>
#include <QGridLayout>
#include <QVBoxLayout>
#include <QSettings>
#include <QVariant>
#include <QVector>

#include <functional>

#include "UITabDrawWidget.h"
#include "UIBottomWidget.h"
#include "CommandDispatcher.h"
#include "CommandLineController.h"
#include "UICommandBinder.h"
#include "UICommandWidget.h"
#include "UIHostUiService.h"
#include "UICurrentActivePen.h"
#include "UILineTypeBox.h"

#include "CommandRegistry.h"
#include "CoreCommands.h"
#include "DmChangeSet.h"
#include "DocumentLifecycleCoordinator.h"
#include "DraftingSettings.h"
#include "ExtensionManager.h"
#include "IDocumentManager.h"
#include "IExtensionHost.h"
#include "UIRibbonManager.h"
#include "UIRibbonRegistry.h"
#include "UiRefreshScheduler.h"

#include "MDIWindow.h"
#include "GuiDocumentView.h"
#include "UIView.h"
#include "DmSettings.h"
#include "DmDocument.h"
#include "DmLayer.h"
#include "DmColor.h"
#include "DmPen.h"
#include "HostUiService.h"
#include "SelectionSet.h"
#include "AppRuntimeService.h"
#include "DmTypeRegistry.h"
#include "Debug.h"
#include "Commands.h"
#include "DmFontList.h"

#include "HostApi.h"
#include "PluginManager.h"
#include "PluginRegistry.h"
#include "PluginUiAdapter.h"
#include "PluginFormatRegistration.h"

#include "DmLine.h"
#include "DmCircle.h"
#include "DmArc.h"
#include "DmSolid.h"
#include "DmPoint.h"
#include "DmEllipse.h"
#include "DmRay.h"
#include "DmXline.h"
#include "DmSpline.h"

/// @brief 将插件宿主服务限制在主窗口公开的文档和消息接口内。
class ApplicationPluginHostContext final : public PluginHostContext
{
public:
    explicit ApplicationPluginHostContext(ApplicationWindow& window) noexcept
        : m_window(window)
    {
    }

    void showPluginMessage(const QString& message) override
    {
        m_window.showStatusNotice(message);
    }

    DmDocument* currentDocument() const noexcept override
    {
        return m_window.getDocument();
    }

    bool isDocumentOpen(const DmDocument* document) const noexcept override
    {
        const auto* tabs = m_window.getTabDrawWidget();
        return document != nullptr && tabs != nullptr &&
               tabs->findWindowOfDocument(document) != nullptr;
    }

    GuiDocumentView* documentView(
        const DmDocument* document) const noexcept override
    {
        auto* tabs = m_window.getTabDrawWidget();
        auto* mdi = tabs == nullptr ? nullptr : tabs->findWindowOfDocument(document);
        return mdi == nullptr ? nullptr : mdi->getDocumentView();
    }

private:
    ApplicationWindow& m_window;
};

/// @brief 宿主管理的打开图纸：IDocumentManager 的实现，全部委托给图纸选项卡。
///
/// 在主窗口构造函数的最开头创建，比选项卡早（第一张图纸的文档文件服务与画笔栏在创建选项卡时就要它），
/// 所以持有主窗口、每次经 getTabDrawWidget() 取选项卡；选项卡还没建好时如同没有打开的图纸。
///
/// 不放进匿名命名空间：要与 ApplicationWindow.h 里的前置声明是同一个类型
/// （与 ApplicationPluginHostContext 同一做法）。
class ApplicationWindowDocumentManager final : public IDocumentManager
{
public:
    explicit ApplicationWindowDocumentManager(const ApplicationWindow& window) noexcept
        : m_window(window)
    {
    }

    DmDocument* currentDocument() const override
    {
        MDIWindow* window = currentWindow();
        return window ? window->getDocument() : nullptr;
    }

    GuiDocumentView* currentDocumentView() const override
    {
        MDIWindow* window = currentWindow();
        return window ? window->getDocumentView() : nullptr;
    }

    ICommandHost* currentCommandHost() const override
    {
        return qobject_cast<UIView*>(currentDocumentView());
    }

    ICommandHost* commandHost(const GuiDocumentView* view) const override
    {
        if (!view)
        {
            return nullptr;
        }
        if (GuiDocumentView* current = currentDocumentView(); current == view)
        {
            return qobject_cast<UIView*>(current);
        }
        if (UITabDrawWidget* tabs = m_window.getTabDrawWidget())
        {
            for (GuiDocumentView* openView : tabs->getDocumentViews())
            {
                if (openView == view)
                {
                    return qobject_cast<UIView*>(openView);
                }
            }
        }
        return nullptr;
    }

    std::vector<DmDocument*> documents() const override
    {
        UITabDrawWidget* tabs = m_window.getTabDrawWidget();
        return tabs ? tabs->getDocuments() : std::vector<DmDocument*>();
    }

    std::vector<GuiDocumentView*> documentViews() const override
    {
        UITabDrawWidget* tabs = m_window.getTabDrawWidget();
        return tabs ? tabs->getDocumentViews() : std::vector<GuiDocumentView*>();
    }

    SelectionSet* selection(const DmDocument* document) const override
    {
        UITabDrawWidget* tabs = m_window.getTabDrawWidget();
        SingleTabDrawDataRibbon* tab = tabs && document ? tabs->getTabDrawDataOfDocument(document) : nullptr;
        return tab && tab->mdiWindow ? tab->mdiWindow->getSelection() : nullptr;
    }

    void newDocument() override
    {
        if (UITabDrawWidget* tabs = m_window.getTabDrawWidget())
        {
            tabs->slotFileNew(QString());
        }
    }

    void openDocument() override
    {
        if (UITabDrawWidget* tabs = m_window.getTabDrawWidget())
        {
            tabs->slotFileOpen();
        }
    }

    void saveDocument() override
    {
        if (UITabDrawWidget* tabs = m_window.getTabDrawWidget())
        {
            tabs->slotFileSave();
        }
    }

    void saveDocumentAs() override
    {
        if (UITabDrawWidget* tabs = m_window.getTabDrawWidget())
        {
            tabs->slotFileSaveAs();
        }
    }

    void exportImage() override
    {
        if (UITabDrawWidget* tabs = m_window.getTabDrawWidget())
        {
            tabs->slotFileExportImage();
        }
    }

    QString untitledDocumentName(const DmDocument* document) const override
    {
        UITabDrawWidget* tabs = m_window.getTabDrawWidget();
        SingleTabDrawDataRibbon* tab = tabs ? tabs->getTabDrawDataOfDocument(document) : nullptr;
        return tab ? tab->name : QString();
    }

private:
    /// @brief 当前图纸窗口；选项卡还没建好或没有打开的图纸时为空
    MDIWindow* currentWindow() const
    {
        UITabDrawWidget* tabs = m_window.getTabDrawWidget();
        return tabs ? tabs->getCurrentMdiWindow() : nullptr;
    }

    const ApplicationWindow& m_window;
};

/// @brief ApplicationWindow 侧的扩展宿主服务。
///
/// 作为 ApplicationWindow 的成员，存活到 ExtensionManager::Shutdown() 之后。
/// 设置页入口与扩展的 Ribbon 条目都进同一个 Ribbon 注册表，扩展拿到的
/// Ribbon 入口按扩展 ID 限定命名空间。
///
/// 不放进匿名命名空间：要与 ApplicationWindow.h 里的前置声明是同一个类型
/// （与 ApplicationPluginHostContext 同一做法）。
class ApplicationWindowExtensionHost final : public IExtensionHost
{
public:
    ApplicationWindowExtensionHost(UIRibbonRegistry& ribbon, ApplicationWindow& window,
                                   IDocumentManager& documents, AppEventBus& eventBus,
                                   CommandDispatcher& dispatcher)
        : m_ribbon(ribbon)
        , m_window(window)
        , m_documents(documents)
        , m_eventBus(eventBus)
        , m_dispatcher(dispatcher)
    {
    }

    UIRibbonRegistrar& ribbonFor(std::string_view extensionId) override
    {
        auto& registrar = m_scopedRibbons[std::string(extensionId)];
        if (!registrar)
        {
            registrar = std::make_unique<UIRibbonScopedRegistrar>(m_ribbon, extensionId);
        }
        return *registrar;
    }

    QWidget* mainWindow() override { return &m_window; }
    DmDocument* currentDocument() const override { return m_window.getDocument(); }
    GuiDocumentView* currentDocumentView() const override { return m_window.getDocumentView(); }
    IDocumentManager* documentManager() override { return &m_documents; }
    AppEventBus* eventBus() override { return &m_eventBus; }

    bool registerSettingsPage(const QString& id, const QString& title, const QString& iconPath,
                              std::function<void()> open) override
    {
        return m_ribbon.addAction(UIRibbonActionDef{
            .id = id,
            .panelId = UIRibbonIds::kPanelOptionsSettings,
            .text = title,
            .iconPath = iconPath.isEmpty() ? QStringLiteral(":/ribbon/options/settings.svg") : iconPath,
            .trigger = std::move(open),
        });
    }

    bool activateCommand(const QString& commandId) override
    {
        return m_dispatcher.dispatch(commandId) != DispatchStatus::NotFound;
    }

private:
    UIRibbonRegistry& m_ribbon;
    ApplicationWindow& m_window;
    IDocumentManager& m_documents;
    AppEventBus& m_eventBus;
    CommandDispatcher& m_dispatcher;
    std::map<std::string, std::unique_ptr<UIRibbonScopedRegistrar>> m_scopedRibbons;
};

// TODO: 以下宏为性能调试用函数式宏，无法直接转换为constexpr，建议后续改为内联函数
#define PRINT_COST_START()                                                                                             \
    QElapsedTimer __TMP_COST;                                                                                          \
    int __TMP_LASTTIMES = 0

#define PRINT_COST(STR)                                                                                                \
    do {                                                                                                               \
        int ___TMP_INT = __TMP_COST.elapsed();                                                                         \
        qDebug() << STR << " cost " << ___TMP_INT - __TMP_LASTTIMES << " ms (" << ___TMP_INT << ")";                   \
        __TMP_LASTTIMES = ___TMP_INT;                                                                                  \
    } while (0)

namespace
{
void applyLightThemeStyle(QWidget* rootWidget)
{
	QFile styleFile(QStringLiteral(":/styles/light.qss"));
	if (!styleFile.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		return;
	}

	const QString styleSheet = QString::fromUtf8(styleFile.readAll());
	qApp->setStyleSheet(styleSheet);
	if (rootWidget)
	{
		rootWidget->setStyleSheet(rootWidget->styleSheet() + QStringLiteral("\n") + styleSheet);
	}
}
}

ApplicationWindow* ApplicationWindow::appWindow = nullptr;

ApplicationWindow::ApplicationWindow(ExtensionRegistrar extensionRegistrar, QWidget* par)
	: SARibbonMainWindow(par)
	, m_customizeWidget(nullptr)
	, m_pLayerTable(nullptr)
	, m_pLayerTableWidget(nullptr)
	, m_pCurrentLayerItem(new ComboBoxData())
	, m_pLibraryList(nullptr)
	, m_extensionRegistrar(std::move(extensionRegistrar))
{
	appWindow = this;
	// 打开的图纸：选项卡的图纸窗口、画笔栏与此后构造的线型框都经它取当前文档
	m_documentManager = std::make_unique<ApplicationWindowDocumentManager>(*this);
	m_eventBus = std::make_unique<AppEventBus>();
	m_documentLifecycle = std::make_unique<DocumentLifecycleCoordinator>(*m_eventBus);
	m_uiRefresh = std::make_unique<UiRefreshScheduler>(this);
	m_uiRefresh->registerTarget(RefreshSelectionCount, [this]() { updateSelectionCount(); });
	m_uiRefresh->registerTarget(RefreshLayerTable, [this]() { updateLayerTable(); });
	m_uiRefresh->registerTarget(RefreshCurrentPen, [this]() { updateCurrentPenWidget(); });
	m_uiRefresh->registerTarget(RefreshUndoRedo, [this]() { applyUndoRedoTexts(); });
	m_draftingSettings = std::make_unique<DraftingSettings>(true, m_eventBus.get());
	m_coreCommands = std::make_unique<CoreCommandsScope>(*m_draftingSettings, m_documentManager.get());
	m_commandDispatcher = std::make_unique<CommandDispatcher>(m_documentManager.get(), m_eventBus.get());
	m_commandLineController =
		std::make_unique<CommandLineController>(*m_commandDispatcher, m_documentManager.get(), COMMANDS);
	m_commandBinder =
		std::make_unique<UICommandBinder>(*m_commandDispatcher, m_draftingSettings.get(), m_eventBus.get());
	m_commandBinder->setRefreshScheduler(m_uiRefresh.get(), RefreshCommandStates);
	connect(m_commandBinder.get(), &UICommandBinder::refreshed, this,
		[this]()
		{
			if (m_ribbonManager)
			{
				m_ribbonManager->evaluateActivation();
			}
		});
	m_draftingSettingsChangedSub = m_eventBus->subscribe<DraftingSettingsChangedEvent>(
		[this](const DraftingSettingsChangedEvent& event)
		{
			for (GuiDocumentView* view : m_documentManager->documentViews())
			{
				if (view)
				{
					view->setDefaultSnapMode(event.snapMode);
				}
			}
		});
	UILineTypeBox::setDocumentManager(m_documentManager.get());
	// 状态栏选中实体数、图层下拉框、画笔栏、Undo/Redo 与命令状态均经 UiRefreshScheduler 合并刷新；
	// 选项卡切换与插件导入回滚保持同步执行。
	m_selectionChangedSub = m_eventBus->subscribe<SelectionChangedEvent>(
		[this](const SelectionChangedEvent& event)
		{
			if (!event.document || event.document != getDocument())
			{
				return;
			}
			m_uiRefresh->markDirty(RefreshSelectionCount | RefreshLayerTable);
		});
	m_activeDocumentChangedSub = m_eventBus->subscribe<ActiveDocumentChangedEvent>(
		[this](const ActiveDocumentChangedEvent&)
		{
			slotsTabChangeEvent();
		});
	m_documentChangedSub = m_eventBus->subscribe<DocumentChangedEvent>(
		[this](const DocumentChangedEvent& event)
		{
			if (!event.document || !event.changes || event.document != getDocument())
			{
				return;
			}
			// changes 指向栈上临时 DmChangeSet，只同步提取所需脏位，严禁缓存指针。
			std::uint32_t dirtyBits = 0;
			if (event.changes->layersChanged)
			{
				dirtyBits |= RefreshLayerTable;
			}
			if (event.changes->activePenChanged || event.changes->lineTypesChanged)
			{
				dirtyBits |= RefreshCurrentPen;
			}
			if (dirtyBits != 0)
			{
				m_uiRefresh->markDirty(dirtyBits);
			}
		});
	m_documentHistoryChangedSub = m_eventBus->subscribe<DocumentHistoryChangedEvent>(
		[this](const DocumentHistoryChangedEvent& event)
		{
			if (!event.document || event.document != getDocument())
			{
				return;
			}
			m_uiRefresh->markDirty(RefreshUndoRedo | RefreshCommandStates);
		});
	m_documentClosingSub = m_eventBus->subscribe<DocumentClosingEvent>(
		[this](const DocumentClosingEvent& event)
		{
			if (m_pluginHostApi != nullptr && event.document != nullptr)
			{
				m_pluginHostApi->rollbackImportsForDocument(event.document);
			}
		});
	PRINT_COST_START();
	SAFramelessHelper* helper = framelessHelper();
	helper->setRubberBandOnResize(false);
	setWindowTitle("YiCAD");
	// 底部状态栏
	m_pBottomWidget = new UIBottomWindow(this);

	// 添加绘图区域底板
	m_pDrawingArea = new QMdiArea(this);
	m_pDrawingArea->move(0, 185);
	m_pDrawingArea->setAutoFillBackground(true);

	// actions过程中弹出的配置框
	QWidget* pDialogBackWidget = new QWidget(this);
	pDialogBackWidget->move(1, 212);
	pDialogBackWidget->setObjectName("actionOptionsBackWidget");

	m_pHostUiService = new UIHostUiService(this, pDialogBackWidget);
	HostUiService::instance()->setService(m_pHostUiService);
	pDialogBackWidget->hide();

	// 绘图区域选项卡
	m_pTabDrawWidget = new UITabDrawWidget(this, *m_documentManager, *m_documentLifecycle, *m_draftingSettings);
	m_pTabDrawWidget->createTabDrawWidget(m_pDrawingArea, m_commandDispatcher.get(), m_pBottomWidget);
	// 获取当前绘图画布
	m_pCurrentMdiWin = m_pTabDrawWidget->getCurrentMdiWindow();

	// 底部状态栏
	m_pBottomWidget->createBottomWindow(
		*m_draftingSettings,
		*m_commandBinder,
		[this](const QString& commandId) { m_commandDispatcher->dispatch(commandId); },
		m_pCurrentMdiWin);
	m_pHostUiService->setBottomWidget(m_pBottomWidget);

	// Command窗口
	m_cmdWin = new UICommandWidget(this, m_pTabDrawWidget);
	m_cmdWin->setCommandLineController(m_commandLineController.get());
	m_editLine = m_cmdWin->createTempEdit();
	// 将事件和状态链接起来
	m_pHostUiService->setCommandWidget(m_cmdWin);
	m_cmdWin->getCommandWidget()->setFixedWidth(400);
	m_cmdWin->getInfoWidget()->resize(400, 100);

	// 基类
	m_pRibbon = ribbonBar();
	applyLightThemeStyle(this);
	PRINT_COST("setCentralWidget & setWindowTitle");
	m_pRibbon->applicationButton()->hide();            // 隐藏父标签
	
	// 主窗口导航条
	SARibbonQuickAccessBar* quickAccessBar = m_pRibbon->quickAccessBar();
	createQuickAccessBar(quickAccessBar);
	PRINT_COST("add quick access bar");

	// Ribbon：内置类目先注册，扩展在 OnRegister 里接着注册（类目按注册顺序
	// 排列，扩展的设置页排在内置设置按钮之后），插件最后，全部注册完再冻结并装配。
	m_ribbonRegistry = std::make_unique<UIRibbonRegistry>();
	registerBuiltinRibbon(*m_ribbonRegistry);
	registerExtensions();
	loadPlugins();
	m_ribbonRegistry->finalize();
	m_ribbonManager = std::make_unique<UIRibbonManager>(
		*m_pRibbon, *m_ribbonRegistry,
		[this](const QString& commandId) { m_commandDispatcher->dispatch(commandId); },
		[this]() { return UIRibbonContext{getDocument()}; },
		m_commandDispatcher.get());
	m_ribbonManager->install();
	// createQuickAccessBar 早于扩展注册，安装完成后统一刷新一次以同步初始启用态与勾选态。
	m_commandBinder->refreshAll();
	// 扩展与插件命令的别名在上面才注册，补全列表要重建一次。
	m_cmdWin->refreshCompleter();
	PRINT_COST("register ribbon, extensions and plugins");

	// 主窗体最小尺寸
	this->setMinimumSize(900, 700);
	showMaximized();

	//Draw2d 作为缺省激活Tab
	if (SARibbonCategory* categoryDraw2d = m_ribbonManager->category(UIRibbonIds::kCategoryDraw2d))
	{
		ribbonBar()->setCurrentIndex(ribbonBar()->categoryIndex(categoryDraw2d));
	}
}

/// @brief 创建插件运行时并加载插件，把插件的命令与 Ribbon 按钮登记进宿主的注册表。
///
/// 在扩展注册之后、Ribbon 注册表冻结之前调用：插件按钮与内置类目、扩展一起装配，
/// 插件命令进 CommandRegistry（主计划 7.11 节）。此时命令窗口与首个文档已经就绪，
/// 插件初始化期间能用的宿主能力与原先在 Ribbon 装配之后加载时相同。
void ApplicationWindow::loadPlugins()
{
    m_pluginHostContext =
        std::make_unique<ApplicationPluginHostContext>(*this);
    m_pluginRegistry = std::make_unique<PluginRegistry>();
    m_pluginHostApi = std::make_unique<HostApi>(
        *m_pluginHostContext, *m_pluginRegistry, m_eventBus.get());
    if (m_pTabDrawWidget)
    {
        m_pTabDrawWidget->setDocumentCloseGuard(
            [this](const DmDocument* document) {
                return m_pluginHostApi == nullptr ||
                       m_pluginHostApi->checkDocumentCloseAllowed(document) == YICAD_EVENT_SUCCESS;
            });
    }
    m_pluginManager = std::make_unique<PluginManager>(
        *m_pluginHostApi, *m_pluginRegistry);
    m_pluginManager->loadAll();

    m_pluginFormats = std::make_unique<PluginFormatRegistration>(
        *m_pluginRegistry, *m_pluginManager, *m_pluginHostApi);

    m_pluginUiAdapter = std::make_unique<PluginUiAdapter>(*m_pluginRegistry);
    m_pluginUiAdapter->registerAll(*m_ribbonRegistry);
}

/// @brief 注册进程内扩展并调用它们的 OnRegister（阶段4第二阶段，
/// doc/ARCHITECTURE_EVOLUTION_PLAN.md 阶段4 §7.4任务③④）。
///
/// 注册哪些扩展由构造时传入的注册函数决定（可执行文件里的 registerBuiltinExtensions()，
/// 主计划 7.11 节）：扩展是各自独立的库，主窗口不引用任何扩展。注册顺序即启动顺序、关闭的反序。
void ApplicationWindow::registerExtensions()
{
	m_extensionHost = std::make_unique<ApplicationWindowExtensionHost>(
		*m_ribbonRegistry, *this, *m_documentManager, *m_eventBus, *m_commandDispatcher);
	if (m_extensionRegistrar)
	{
		m_extensionRegistrar(ExtensionManager::instance());
	}
	ExtensionManager::instance().BootAll(*m_extensionHost);
}

void ApplicationWindow::onStyleClicked(int id)
{
	ribbonBar()->setRibbonStyle(static_cast<SARibbonBar::RibbonStyle>(id));
}

void ApplicationWindow::onActionCustomizeTriggered(bool b)
{
	Q_UNUSED(b);
	if (nullptr == m_customizeWidget)
	{
		m_customizeWidget = new SARibbonCustomizeWidget(this, this, Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint | Qt::Dialog);
		m_customizeWidget->setWindowModality(Qt::ApplicationModal);  //设置阻塞类型
		m_customizeWidget->setAttribute(Qt::WA_ShowModal, true);     //属性设置 true:模态 false:非模态
		m_customizeWidget->setupActionsManager(m_actMgr);
	}
	m_customizeWidget->show();
	m_customizeWidget->applys();
}

void ApplicationWindow::onActionCustomizeAndSaveTriggered(bool b)
{
	Q_UNUSED(b);
	SARibbonCustomizeDialog dlg(this);
	dlg.setupActionsManager(m_actMgr);
	dlg.fromXml("customize.xml");
	if (SARibbonCustomizeDialog::Accepted == dlg.exec())
	{
		dlg.applys();
		QByteArray str;
		QXmlStreamWriter xml(&str);
		xml.setAutoFormatting(true);
		xml.setAutoFormattingIndent(2);
		xml.writeStartDocument();
		bool isok = dlg.toXml(&xml);
		xml.writeEndDocument();
		if (isok)
		{
			QFile f("customize.xml");
			if (f.open(QIODevice::ReadWrite | QIODevice::Text | QIODevice::Truncate))
			{
				QTextStream s(&f);
				s << str;
				s.flush();
			}
		}
	}
}

void ApplicationWindow::onActionRemoveAppBtnTriggered(bool b)
{
	if (b)
	{
		ribbonBar()->setApplicationButton(nullptr);
	}
	else
	{
		SARibbonApplicationButton* actionRemoveAppBtn = new SARibbonApplicationButton();
		actionRemoveAppBtn->setText(QObject::tr("File"));
		this->ribbonBar()->setApplicationButton(actionRemoveAppBtn);
	}
}

void ApplicationWindow::onActionUseQssTriggered()
{
	QFile f("ribbon.qss");
	if (!f.exists())
	{
		QString fdir = QFileDialog::getOpenFileName(this, QObject::tr("select qss file"));
		if (fdir.isEmpty())
		{
			return;
		}
		f.setFileName(fdir);
	}
	if (!f.open(QIODevice::ReadWrite))
	{
		return;
	}
	QString qss(f.readAll());
	this->ribbonBar()->setStyleSheet(qss);
}

void ApplicationWindow::onActionLoadCustomizeXmlFileTriggered()
{
	//只能调用一次
	static bool has_call = false;
	if (!has_call)
	{
		has_call = sa_apply_customize_from_xml_file("customize.xml", this, m_actMgr);
	}
}

void ApplicationWindow::onActionWindowFlagNormalButtonTriggered(bool b)
{
	if (b)
	{
		//最大最小关闭按钮都有
		Qt::WindowFlags f = windowFlags();
		f |= (Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
		updateWindowFlag(f);
	}
	else
	{
		//由于已经处于frameless状态，这个最大最小设置是无效的
		// setWindowFlags(windowFlags()&~Qt::WindowMaximizeButtonHint&~Qt::WindowMinimizeButtonHint);
		Qt::WindowFlags f = windowFlags();
		f &= ~Qt::WindowMinMaxButtonsHint & ~Qt::WindowCloseButtonHint;
		updateWindowFlag(f);
	}
}

void ApplicationWindow::closeEvent(QCloseEvent* event)
{
	if (m_pluginHostApi != nullptr &&
		(m_pluginHostApi->checkDocumentCloseAllowed() != YICAD_EVENT_SUCCESS ||
		 m_pluginHostApi->checkPluginUnloadAllowed() != YICAD_EVENT_SUCCESS))
	{
		event->ignore();
		return;
	}
	m_pTabDrawWidget->slotFileCloseAll();
	if (m_pTabDrawWidget->getTabDrawList()->size() > 0)
	{
		event->ignore();
		return;
	}
	close();
}

void ApplicationWindow::keyPressEvent(QKeyEvent* e)
{
	MDIWindow* currentMdi = m_pTabDrawWidget ? m_pTabDrawWidget->getCurrentMdiWindow() : m_pCurrentMdiWin;
	GuiDocumentView* activeView = currentMdi ? currentMdi->getDocumentView() : nullptr;
	const bool textInputActive = activeView && activeView->isTextInputActive();
	if (textInputActive && !activeView->hasFocus())
	{
		activeView->processKeyEvent(e);
		if (e->isAccepted())
		{
			return;
		}
	}

	if (e->matches(QKeySequence::Cut))
	{
		m_commandDispatcher->dispatch(QStringLiteral("ext.edit.cut"));
	}
	else if (e->matches(QKeySequence::Copy))
	{
		m_commandDispatcher->dispatch(QStringLiteral("ext.edit.copy"));
	}
	else if (e->matches(QKeySequence::Paste))
	{
		m_commandDispatcher->dispatch(QStringLiteral("ext.edit.paste"));
	}
	else if (e->matches(QKeySequence::SelectAll))
	{
		if (!textInputActive)
		{
			m_commandDispatcher->dispatch(QStringLiteral("ext.edit.select_all"));
		}
		e->accept();
		return;
	}
	else if (e->matches(QKeySequence::New))
	{
		m_commandDispatcher->dispatch(QStringLiteral("ext.file.new"));
	}
	else if (e->matches(QKeySequence::Open))
	{
		m_commandDispatcher->dispatch(QStringLiteral("ext.file.open"));
	}
	else if (e->matches(QKeySequence::Save))
	{
		m_commandDispatcher->dispatch(QStringLiteral("ext.file.save"));
	}
	else if (e->matches(QKeySequence::Undo))
	{
		m_commandDispatcher->dispatch(QStringLiteral("ext.edit.undo"));
	}
	else if (e->matches(QKeySequence::Redo))
	{
		m_commandDispatcher->dispatch(QStringLiteral("ext.edit.redo"));
	}
	else
	{
		switch (e->key())
		{
		case Qt::Key_Escape:    // ESC|空格 取消操作/取消选中
		case Qt::Key_Space:
		{
			// 先交给当前视图的工具栈：有业务 Action 时由它处理，空闲态由选择层处理；
			// 都未接受时结束全部命令并清空选择。
			GuiDocumentView* gv = m_pCurrentMdiWin ? m_pCurrentMdiWin->getDocumentView() : nullptr;
			if (gv)
			{
				if (textInputActive && gv == activeView)
				{
					// 文本输入模式下视图自身已处理或兜底转发已尝试，避免重复分发；保持未接受以进入结束命令分支
					e->ignore();
				}
				else
				{
					gv->processKeyEvent(e);
				}
			}
			if (!e->isAccepted())
			{
				slotKillAllActions();
				//TODO. refactoring below code
				{
					m_editLine->hide();
					m_editLine->lower();
					setFocus();	
					m_cmdWin->getEditline()->setText("");
					m_cmdWin->getEdit()->setPlaceholderText(QObject::tr("command"));
				}
				e->accept();
			}
		}		
			break;

		case Qt::Key_Return:    // 大键盘回车
		case Qt::Key_Enter:     // 数字键回车
			slotEnter();
			e->accept();
			break;

		case Qt::Key_Delete:    // 键盘delete(todo:这里只能Tab+Del生效,QAction里也挂了一次)
		case Qt::Key_Backspace: // 退格(同上)
			slotDelete();
			e->accept();
			break;
		case Qt::Key_A:
		case Qt::Key_B:
		case Qt::Key_C:
		case Qt::Key_D:
		case Qt::Key_E:
		case Qt::Key_F:
		case Qt::Key_G:
		case Qt::Key_H:
		case Qt::Key_I:
		case Qt::Key_J:
		case Qt::Key_K:
		case Qt::Key_L:
		case Qt::Key_M:
		case Qt::Key_N:
		case Qt::Key_O:
		case Qt::Key_P:
		case Qt::Key_Q:
		case Qt::Key_R:
		case Qt::Key_S:
		case Qt::Key_T:
		case Qt::Key_U:
		case Qt::Key_V:
		case Qt::Key_W:
		case Qt::Key_X:
		case Qt::Key_Y:
		case Qt::Key_Z:
		case Qt::Key_0:
		case Qt::Key_1:
		case Qt::Key_2:
		case Qt::Key_3:
		case Qt::Key_4:
		case Qt::Key_5:
		case Qt::Key_6:
		case Qt::Key_7:
		case Qt::Key_8:
		case Qt::Key_9:
		case Qt::Key_Colon:
		case Qt::Key_Semicolon:
		case Qt::Key_Less:
		case Qt::Key_Greater:
		case Qt::Key_Question:
		case Qt::Key_BracketLeft:
		case Qt::Key_Backslash:
		case Qt::Key_BracketRight:
		case Qt::Key_Underscore:
		case Qt::Key_BraceLeft:
		case Qt::Key_BraceRight:
		case Qt::Key_AsciiTilde:
		case Qt::Key_Exclam:	//!
		case Qt::Key_At:		//@
		case Qt::Key_QuoteDbl:
		case Qt::Key_NumberSign:
		case Qt::Key_Dollar:	//$
		case Qt::Key_Percent:	//%
		case Qt::Key_Ampersand:	//&
		case Qt::Key_Apostrophe:
		case Qt::Key_ParenLeft:	//(
		case Qt::Key_ParenRight://)
		case Qt::Key_Asterisk:	//*
		case Qt::Key_Comma:		//,
		case Qt::Key_Period:	//.
		case Qt::Key_Slash:		///
        case Qt::Key_Plus:      // +号
        case Qt::Key_Equal:     // =号
        case Qt::Key_Minus:     // -号
		{
			const bool hasShortcutModifier =
				(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0;
			if (!textInputActive && !hasShortcutModifier && !e->text().isEmpty()
				&& e->text().at(0).isPrint() && pointInPolygon(m_presentPos, m_pointVec))
			{
				m_editLine->raise();
				m_editLine->show();
				m_editLine->move(m_presentPos.x() + 10, m_presentPos.y() + 10);
				m_cmdWin->getEditline()->setFocus();
				m_cmdWin->getEditline()->setText(e->text());
			}
			break;
		}
		default:
			break;
		}

		if (e->isAccepted())
		{
			return;
		}
	}

	QMainWindow::keyPressEvent(e);
}

void ApplicationWindow::slotKillAllActions()
{
	m_pCurrentMdiWin = m_pTabDrawWidget->getCurrentMdiWindow();
	GuiDocumentView* gv = m_pCurrentMdiWin ? m_pCurrentMdiWin->getDocumentView() : nullptr;
	if (gv && m_pCurrentMdiWin && m_pCurrentMdiWin->getDocument())
	{
		// 被命令否决时（迁移计划 5.1 节）命令继续，选择集也不清空
		if (!gv->killAllActions())
		{
			return;
		}

		if (SelectionSet* selection = m_pCurrentMdiWin->getSelection())
		{
			SelectionSet::ScopedSelectionReason reason(selection, SelectionChangeReason::CommandAction);
			selection->clear();
		}

		gv->redraw();
	}
}

void ApplicationWindow::slotEnter()
{
	m_pCurrentMdiWin = m_pTabDrawWidget->getCurrentMdiWindow();
	GuiDocumentView* docView = m_pCurrentMdiWin ? m_pCurrentMdiWin->getDocumentView() : nullptr;
	if (docView)
	{
		docView->enter();
	}
}

void ApplicationWindow::slotDelete()
{
	m_commandDispatcher->dispatch(QStringLiteral("ext.modify.delete_no_select"));
}

void ApplicationWindow::resizeEvent(QResizeEvent* event)
{
	Q_UNUSED(event);
	if (m_pTabDrawWidget == nullptr || m_pTabDrawWidget->getCurrentMdiWindow() == nullptr)
	{
		return;
	}

	const int bottomHeight = (m_pBottomWidget && m_pBottomWidget->getWidget()) ? m_pBottomWidget->getWidget()->height() : 0;
	const int contentTop = m_pRibbon ? m_pRibbon->geometry().bottom() + 1 : m_pDrawingArea->y();
	m_pTabDrawWidget->layoutWidgets(contentTop, this->width(), this->height(), bottomHeight);
	m_pCurrentMdiWin->resize(m_pDrawingArea->size());

	// cmd
	auto m_pCommandWidget = m_cmdWin->getCommandWidget();
	m_pCommandWidget->move((this->width() - m_cmdWin->getCommandWidget()->width()) * 0.5, this->height() - 65);
	m_cmdWin->getInfoWidget()->move((this->width() - m_cmdWin->getCommandWidget()->width()) * 0.5, this->height() - 165);
	m_cmdWin->getTempWidget()->move((this->width() - m_cmdWin->getCommandWidget()->width()) * 0.5, this->height() - 65 - m_cmdWin->getTempWidget()->height());

	// 状态栏
	m_pBottomWidget->getWidget()->setFixedWidth(this->width());
	m_pBottomWidget->getWidget()->move(0, this->height() - m_pBottomWidget->getWidget()->height());
	auto bottomWidget = m_pBottomWidget->getToolWidget();
	bottomWidget->move(this->width() - bottomWidget->width(), this->height() - bottomWidget->height() - m_pBottomWidget->getWidget()->height());
	auto comboBoxWiget = m_pBottomWidget->getComboBoxWidget();
	comboBoxWiget->move(this->width() - comboBoxWiget->width(), this->height() - comboBoxWiget->height() - m_pBottomWidget->getWidget()->height());
	//auto themecomboBoxWiget = m_pBottomWidget->getThemeComBoxWidget();
	//themecomboBoxWiget->move(this->width() - themecomboBoxWiget->width(), this->height() - themecomboBoxWiget->height() - m_pBottomWidget->getWidget()->height());
	auto viewportsWidget = m_pBottomWidget->getViewportsWidget();
	viewportsWidget->move(this->width() - viewportsWidget->width() - 110, this->height() - viewportsWidget->height() - m_pBottomWidget->getWidget()->height());

	m_pointVec.clear();
	QPoint p1 = m_pDrawingArea->pos();
	m_pointVec.emplace_back(p1);
	QPoint p2(p1.x(), p1.y() + m_pDrawingArea->height());
	m_pointVec.emplace_back(p2);
	QPoint p4 = m_pCommandWidget->pos();
	QPoint p3(p4.x(), p4.y() + m_pCommandWidget->height());
	m_pointVec.emplace_back(p3);
	m_pointVec.emplace_back(p4);
	QPoint p5(p4.x() + m_pCommandWidget->width(), p4.y());
	m_pointVec.emplace_back(p5);
	QPoint p6(p5.x(), p3.y());
	m_pointVec.emplace_back(p6);
	QPoint p7(p2.x() + m_pDrawingArea->width(), p2.y());
	m_pointVec.emplace_back(p7);
	QPoint p8(p7.x(), p1.y());
	m_pointVec.emplace_back(p8);

	m_snapWidgetVec.clear();
	p1 = bottomWidget->pos();
	m_snapWidgetVec.emplace_back(p1);
	p2 = {p1.x(), p1.y() + bottomWidget->height()};
	m_snapWidgetVec.emplace_back(p2);
	p3 = { p1.x() + bottomWidget->width(), p2.y() };
	m_snapWidgetVec.emplace_back(p3);
	p4 = { p3.x(),p1.y() };
	m_snapWidgetVec.emplace_back(p4);
}

void ApplicationWindow::updateLayerTable()
{
    if (!m_pLayerTableWidget)
    {
        return;
    }
    // 清空
    m_pLayerTableWidget->clear();
    if (nullptr == m_pCurrentMdiWin)
    {
        return;
    }

	DmDocument* document = m_pCurrentMdiWin->getDocument();
	if (!document)
	{
		return;
	}
	ComboBoxData* curData = nullptr;
	DmLayer* activeLayer = document->getLayerTable()->getActive();
	// 加载当前图纸图层
	auto layerList = document->getLayerTable();
    for (auto it = layerList->begin(); it != layerList->end(); ++it)
    {
        // 创建一个图层
        auto cbxData = newLayer(*it, m_pLayerTableWidget);
        if (*it == activeLayer)
        {
            curData = cbxData;
        }
    }

    //获得选择实体个数
    DmLayer* firstSelectedLayer = nullptr;
    int selectedNumType = 0;    //0表示无选择，1表示1个图层选择，2表示多于1个图层选择
    DmEntity* singleSelectedEnt = nullptr;
    if (SelectionSet* selection = m_pCurrentMdiWin->getSelection())
    {
        for (auto ent : selection->entities())
        {
            DmLayer* layer = ent->getLayer();
            if (firstSelectedLayer == nullptr)
            {
                firstSelectedLayer = layer;
                selectedNumType = 1;
                singleSelectedEnt = ent;
            }
            else if (firstSelectedLayer != layer)
            {
                selectedNumType = 2;
                break;
            }
        }
    }

    // 更新图层UI
    auto layerItems = getLayerComboboxItems();
    if (selectedNumType == 0 || selectedNumType == 1)
    {
        ComboBoxData* toDistplayLayerData = nullptr;
        DmLayer* displayLayer = nullptr;
        if (selectedNumType == 0)
        {
            displayLayer = activeLayer;
        }
        else
        {
            displayLayer = singleSelectedEnt->getLayer();
        }
        std::find_if(layerItems.begin(), layerItems.end(), [&toDistplayLayerData, displayLayer] (CustomComboboxItem* layerItem) {
            if (layerItem->getData()->getLayerName() == displayLayer->getName())
            {
                toDistplayLayerData = layerItem->getData();
                return true;
            }
            return false;
        });
        m_pCurrentLayerItem->show();
        m_pCurrentLayerItem->setByData(toDistplayLayerData);
    }
    else if (selectedNumType == 2)
    {
        m_pCurrentLayerItem->hide();
    }

    // 收起列表
    getLayerCombox()->view()->verticalScrollBar()->setSliderPosition(0);
    getLayerCombox()->hidePopup();
    if (MDIWindow* mdi = getMDIWindow())
    {
        mdi->setFocus();
    }
}

void ApplicationWindow::updateCurrentPenWidget()
{
	if (m_pCurrentMdiWin && m_pTabDrawWidget)
	{
		m_pTabDrawWidget->updateUICurrentActivePen();
	}
}

void ApplicationWindow::updateSelectionCount()
{
    if (!HOSTUISERVICE)
    {
        return;
    }
    MDIWindow* mdi = m_pTabDrawWidget ? m_pTabDrawWidget->getCurrentMdiWindow() : m_pCurrentMdiWin;
    SelectionSet* selection = mdi ? mdi->getSelection() : nullptr;
    HOSTUISERVICE->updateSelectionWidget(selection ? selection->count() : 0);
}

void ApplicationWindow::slotsTabChangeEvent()
{
	if (!m_pTabDrawWidget)
	{
		return;
	}
	//当前没有打开文档，设置UI不可用。有打开文档时，设置UI可用
	MDIWindow* oldMdiWin = m_pCurrentMdiWin;
	m_pCurrentMdiWin = m_pTabDrawWidget->getCurrentMdiWindow();
	if (nullptr == m_pCurrentMdiWin)
	{
		enableButtons(false);
	}
	else if (nullptr == oldMdiWin)
	{
		enableButtons(true);
	}
	if (m_uiRefresh)
	{
		// 切页时同步冲刷全部脏位，避免画面与工具栏短暂闪烁
		m_uiRefresh->markDirty(RefreshSelectionCount | RefreshLayerTable | RefreshCurrentPen |
		                       RefreshUndoRedo | RefreshCommandStates);
		m_uiRefresh->flushNow();
		return;
	}
	if (m_ribbonManager)
	{
		m_ribbonManager->evaluateActivation();
	}
	updateSelectionCount();
	updateLayerTable();
	//updateViewportTable();
    updateCurrentPenWidget();
    updateUndoRedo();
}

QAction* ApplicationWindow::getRedoAction()
{
	return m_pActRedo;
}

QAction* ApplicationWindow::getUndoAction()
{
	return m_pActUndo;
}

void ApplicationWindow::setRedoEnable(bool enable)
{
	if (m_pActRedo)
	{
		m_pActRedo->setEnabled(enable);
	}
}

void ApplicationWindow::setUndoEnable(bool enable)
{
	if (m_pActUndo)
	{
		m_pActUndo->setEnabled(enable);
	}
}

QMdiArea const* ApplicationWindow::getMdiArea() const
{
	return m_pDrawingArea;
}

QMdiArea* ApplicationWindow::getMdiArea()
{
	return m_pDrawingArea;
}

const MDIWindow* ApplicationWindow::getMDIWindow() const
{
	return m_pTabDrawWidget->getCurrentMdiWindow();
}

MDIWindow* ApplicationWindow::getMDIWindow()
{
	return m_pTabDrawWidget->getCurrentMdiWindow();
}

const GuiDocumentView* ApplicationWindow::getDocumentView() const
{
	auto mdiwindow = getMDIWindow();
	if (mdiwindow)
	{
		return mdiwindow->getDocumentView();
	}
	return nullptr;
}

GuiDocumentView* ApplicationWindow::getDocumentView()
{
	auto mdiwindow = getMDIWindow();
	if (mdiwindow)
	{
		return mdiwindow->getDocumentView();
	}
	return nullptr;
}

const DmDocument* ApplicationWindow::getDocument() const
{
	auto mdiwindow = getMDIWindow();
	if (mdiwindow)
	{
		return mdiwindow->getDocument();
	}
	return nullptr;
}

DmDocument* ApplicationWindow::getDocument()
{
	auto mdiwindow = getMDIWindow();
	if (mdiwindow)
	{
		return mdiwindow->getDocument();
	}
	return nullptr;
}

UITabDrawWidget* ApplicationWindow::getTabDrawWidget() const
{
	return m_pTabDrawWidget;
}

std::vector<DmDocument*> ApplicationWindow::getDocuments() const
{
	return m_pTabDrawWidget->getDocuments();
}

UICommandWidget* ApplicationWindow::getCmdWidget() const
{
	return m_cmdWin;
}

void ApplicationWindow::showStatusNotice(const QString& message, int timeoutMs)
{
    if (m_cmdWin != nullptr && getMDIWindow() != nullptr)
    {
        m_cmdWin->appCmdTempText(message);
        return;
    }
    statusBar()->showMessage(message, timeoutMs);
}

UIBottomWindow* ApplicationWindow::getBottomWidget() const
{
	return m_pBottomWidget;
}

MDIWindow* ApplicationWindow::getWindowWithDoc(const DmDocument* doc)
{
	return m_pTabDrawWidget->getCurrentMdiWindow();
}

SARibbonComboBox* ApplicationWindow::getLayerCombox() const
{
	return m_pLayerTable;
}

QListWidget* ApplicationWindow::getLayerTableWidget() const
{
	return m_pLayerTableWidget;
}

ComboBoxData* ApplicationWindow::getCurrentLayerItem() const
{
	return m_pCurrentLayerItem;
}

QAction* ApplicationWindow::getActOnOff() const
{
	return m_pActOnOff;
}

QAction* ApplicationWindow::getActLock() const
{
	return m_pActLock;
}

std::vector<CustomComboboxItem*> ApplicationWindow::getLayerComboboxItems()
{
	std::vector<CustomComboboxItem*> res;
	res.reserve(m_pLayerTableWidget->count());
	for (int i = 0; i < m_pLayerTableWidget->count(); i++)
	{
		QListWidgetItem* item = m_pLayerTableWidget->item(i);
		CustomComboboxItem* customItem = static_cast<CustomComboboxItem*>(m_pLayerTableWidget->itemWidget(item));
		res.emplace_back(customItem);
	}
	return res;
}

ApplicationWindow::~ApplicationWindow()
{
    /// @brief 先关扩展（会触发 AIExtension::OnShutdown() 等），再关插件，
    /// 最后才删其它全局单例——与下面插件关闭的注释是同一个约束的延伸。
    ExtensionManager::instance().Shutdown();
    m_selectionChangedSub.reset();
    m_activeDocumentChangedSub.reset();
    m_documentChangedSub.reset();
    m_documentHistoryChangedSub.reset();
    m_documentClosingSub.reset();
    m_draftingSettingsChangedSub.reset();
    // 须在子控件和 Ribbon 管理器销毁前释放绑定器与刷新调度器，避免析构期间触发刷新。
    m_commandBinder.reset();
    m_uiRefresh.reset();

    /// @brief 必须在任何窗口、文档和全局宿主服务销毁前关闭并卸载插件。
    /// 插件命令先从命令注册表注销：回调只在插件 shutdown 前有效。
    if (m_pTabDrawWidget)
    {
        m_pTabDrawWidget->setDocumentCloseGuard({});
    }
    m_pluginUiAdapter.reset();
    m_pluginFormats.reset();
    if (m_pluginManager)
    {
        m_pluginManager->shutdownAll();
    }
    m_pluginManager.reset();
    m_pluginHostApi.reset();
    m_pluginRegistry.reset();
    m_pluginHostContext.reset();

    // 线型框不再取当前文档；m_documentManager 在析构函数体之后才释放
    UILineTypeBox::setDocumentManager(nullptr);

	COMMANDS->deleteCommands();
	DMSETTINGS->deleteDmStettings();
	delete HostUiService::instance();
	AppRuntimeService::instance().shutdown();
	DMFONTLIST->deleteFontList();
	DEBUG->deleteInstance();
	
	if (m_pBottomWidget)
	{
		delete m_pBottomWidget;
		m_pBottomWidget = nullptr;
	}

	if (m_pTabDrawWidget)
	{
		delete m_pTabDrawWidget;
		m_pTabDrawWidget = nullptr;
	}

	if (m_pHostUiService)
	{
		delete m_pHostUiService;
		m_pHostUiService = nullptr;
	}

	if (m_pDrawingArea)
	{
		delete m_pDrawingArea;
		m_pDrawingArea = nullptr;
	}

	if (m_cmdWin)
	{
		delete m_cmdWin;
		m_cmdWin = nullptr;
	}

	if (m_pCurrentLayerItem)
	{
		delete m_pCurrentLayerItem;
		m_pCurrentLayerItem = nullptr;
	}

	DmTypeRegistry::shutdown();
}

bool ApplicationWindow::pointInPolygon(const QPoint point, const std::vector<QPoint> vec)
{
    int nCross = 0;
    auto nCount = vec.size();
    for (size_t i = 0; i < nCount; i++)
    {
        QPoint p1 = vec[i]; // 当前节点
        QPoint p2 = vec[(i + 1) % nCount]; // 下一个节点

        if (p1.y() == p2.y()) // p1p2 与 y=p0.y平行
        {
            continue;
        }

        if (point.y() < std::min(p1.y(), p2.y())) // 交点在p1p2延长线上
        {
            continue;
        }
        if (point.y() >= std::max(p1.y(), p2.y())) // 交点在p1p2延长线上
        {
            continue;
        }

        double x = static_cast<double>(point.y() - p1.y()) * static_cast<double>(p2.x() - p1.x()) / static_cast<double>(p2.y() - p1.y()) + p1.x();

        if (x > point.x())
        {
            nCross++; // 只统计单边交点
        }
    }

    // 单边交点为偶数，点在多边形之外 ---
    return (nCross % 2 == 1);
}

ApplicationWindow* ApplicationWindow::getAppWindow()
{
	return appWindow;
}

/// @brief 顶部导航条
void ApplicationWindow::createQuickAccessBar(SARibbonQuickAccessBar* quickAccessBar)
{
	auto actNew = createAction(QObject::tr("new"), ":/ribbon/file/new.svg", "new-quickbar");
	m_commandBinder->bindAction(actNew, QStringLiteral("ext.file.new"));
	quickAccessBar->addAction(actNew);																		// 新建

	auto actOpen = createAction(QObject::tr("open"), ":/ribbon/file/open.svg", "open-quickbar");
	m_commandBinder->bindAction(actOpen, QStringLiteral("ext.file.open"));
	quickAccessBar->addAction(actOpen);																		// 打开

	auto actSave = createAction(QObject::tr("save"), ":/ribbon/file/save.svg", "save-quickbar");
	m_commandBinder->bindAction(actSave, QStringLiteral("ext.file.save"));
	quickAccessBar->addAction(actSave);																		// 保存

	auto actSaveas = createAction(QObject::tr("save as"), ":/ribbon/file/save_as.svg", "saveas-quickbar");
	m_commandBinder->bindAction(actSaveas, QStringLiteral("ext.file.save_as"));
	quickAccessBar->addAction(actSaveas);																	// 另存为
	quickAccessBar->addSeparator();																			// 分割条

	// undo/redo
	// 撤销
	m_pActUndo = createAction(QObject::tr("Undo"), ":/ribbon/undo.svg");
	m_commandBinder->bindAction(m_pActUndo, QStringLiteral("ext.edit.undo"));
	quickAccessBar->addAction(m_pActUndo);																	// 回退

	// 重做
	m_pActRedo = createAction(QObject::tr("Redo"), ":/ribbon/redo.svg");
	m_commandBinder->bindAction(m_pActRedo, QStringLiteral("ext.edit.redo"));
	quickAccessBar->addAction(m_pActRedo);																	// 重做
	quickAccessBar->addSeparator();                                                                         // 分割条
	//QMenu* m = new QMenu("Recent Files", this);                                                        // 历史文件 todo: 暂时屏蔽
	//m->setIcon(QIcon(":/ribbon/recent_files.svg"));
	//for (int i = 0; i < 10; ++i)
	//{
	//	m->addAction(createAction(QString("file%1").arg(i + 1), ":/ribbon/presentationFile.svg"));
	//}
	//quickAccessBar->addMenu(m);
}

QAction* ApplicationWindow::createAction(const QString& text, const QString& iconurl, const QString& objName)
{
	QAction* act = new QAction(this);
	act->setText(text);
	act->setIcon(QIcon(iconurl));
	act->setObjectName(objName);
	return act;
}

QAction* ApplicationWindow::createAction(const QString& text, const QString& iconurl)
{
	QAction* act = new QAction(this);
	act->setText(text);
	act->setIcon(QIcon(iconurl));
	act->setObjectName(text);
	return act;
}

QWidget* ApplicationWindow::createLayerTable(QWidget* parent)
{
	SARibbonButtonGroupWidget* allGroup = UIRibbonManager::createButtonGroup(parent, 2);

	// 图层列表
	m_pLayerTable = new SARibbonComboBox(allGroup);
	m_pLayerTable->setMinimumSize(200, 23);
	m_pLayerTable->setEditable(false);	// 禁止输入
	m_pLayerTable->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	
	m_pLayerTableWidget = new QListWidget(m_pLayerTable);
	m_pLayerTable->setModel(m_pLayerTableWidget->model());
	m_pLayerTable->setView(m_pLayerTableWidget);

	// 设置下拉列表当前显示数据
	auto currentLayer = m_pCurrentMdiWin->getDocument()->getLayerTable()->getActive();
	m_pCurrentLayerItem = initLayerComboboxItem(currentLayer, m_pLayerTable, true);

	// 加载当前图纸图层
	auto layerList = m_pCurrentMdiWin->getDocument()->getLayerTable();
    for (auto it = layerList->begin(); it != layerList->end(); ++it)
    {
        // 创建一个图层
        newLayer(*it, m_pLayerTableWidget);
    }
	allGroup->addWidget(m_pLayerTable);

	// 打开所有图层
	m_pActOnOff = createAction(QObject::tr("on all"), ":/ribbon/layer/layer_all_visible.svg");
	m_commandBinder->bindAction(m_pActOnOff, QStringLiteral("ext.layer.defreeze_all"));
	
	// 解锁所有图层
	m_pActLock = createAction(QObject::tr("unlock all"), ":/ribbon/layer/layer_all_unlock.svg");
	m_commandBinder->bindAction(m_pActLock, QStringLiteral("ext.layer.unlock_all"));
	
	// 新增图层
	QAction* actNewLayer = createAction(QObject::tr("new layer"), ":/ribbon/layer/add_layer.svg");
	m_commandBinder->bindAction(actNewLayer, QStringLiteral("ext.layer.add"));

	//复制实体到图层
	QAction* actCopyLayer = createAction(QObject::tr("copy to layer"), ":/ribbon/layer/copy_entity_to_layer.svg");
	m_commandBinder->bindAction(actCopyLayer, QStringLiteral("ext.modify.copy_to_layer"));

	// 修改图层
	QAction* actRenameLayer = createAction(QObject::tr("rename layer"), ":/ribbon/layer/rename_layer.svg");
	m_commandBinder->bindAction(actRenameLayer, QStringLiteral("ext.layer.rename"));

	// 下面这排使用 Ribbon 按钮控件，但用自定义等分布局，确保图标尽量铺满且整行平铺。
	QWidget* layerActionRow = new QWidget(allGroup);
	layerActionRow->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

	auto createLayerRibbonButton = [layerActionRow](QAction* action) {
		auto* button = new SARibbonToolButton(layerActionRow);
		button->setAutoRaise(true);
		button->setFocusPolicy(Qt::NoFocus);
		button->setButtonType(SARibbonToolButton::SmallButton);
		button->setToolButtonStyle(Qt::ToolButtonIconOnly);
		button->setDefaultAction(action);
		return button;
	};

	auto* btnOnOff = createLayerRibbonButton(m_pActOnOff);
	auto* btnLock = createLayerRibbonButton(m_pActLock);
	auto* btnNewLayer = createLayerRibbonButton(actNewLayer);
	auto* btnRenameLayer = createLayerRibbonButton(actRenameLayer);
	auto* btnCopyLayer = createLayerRibbonButton(actCopyLayer);

	auto* layerActionLayout = new QHBoxLayout(layerActionRow);
	layerActionLayout->setContentsMargins(0, 0, 0, 0);
	layerActionLayout->setSpacing(0);
	layerActionLayout->addStretch(1);
	layerActionLayout->addWidget(btnOnOff);
	layerActionLayout->addStretch(1);
	layerActionLayout->addWidget(btnLock);
	layerActionLayout->addStretch(1);
	layerActionLayout->addWidget(btnNewLayer);
	layerActionLayout->addStretch(1);
	layerActionLayout->addWidget(btnRenameLayer);
	layerActionLayout->addStretch(1);
	layerActionLayout->addWidget(btnCopyLayer);
	layerActionLayout->addStretch(1);

	allGroup->addWidget(layerActionRow);
	allGroup->setMinimumWidth(200);
	return allGroup;
}

ComboBoxData* ApplicationWindow::newLayer(DmLayer* layer, QListWidget* plistWidget)
{
	CustomComboboxItem* item = new CustomComboboxItem(plistWidget, layer);
	ComboBoxData* cbxData = initLayerComboboxItem(layer, item, false);
	item->setData(cbxData);
	QListWidgetItem* widgetItem = new QListWidgetItem(plistWidget);
	plistWidget->setItemWidget(widgetItem, item);

	// Reset after selection to avoid a blank area in the layer combo popup.
	connect(m_pLayerTable, QOverload<int>::of(&QComboBox::activated), m_pLayerTable, [this](int) {
		this->m_pLayerTable->view()->verticalScrollBar()->setSliderPosition(0);
	});
	return cbxData;
}

ComboBoxData* ApplicationWindow::initLayerComboboxItem(DmLayer* layer, QWidget* parent, bool isEditBox)
{
	auto docView = m_pCurrentMdiWin->getDocumentView();
	auto document = m_pCurrentMdiWin->getDocument();
	ComboBoxData* data = new ComboBoxData();
	// 显示、隐藏（点击时实时读取 data->getLayerName()，防止图层重命名或 setByData 刷新后参数过期）
	data->btnOn = new QToolButton(parent);
	data->setIsOn(!layer->isFrozen());
	connect(data->btnOn, &QAbstractButton::clicked, this, [this, data]() {
		m_commandDispatcher->dispatch(
			QStringLiteral("ext.layer.freeze"), CommandArgs{{QStringLiteral("layerName"), data->getLayerName()}});
	});

	// 锁定、解锁
	data->btnLock = new QToolButton(parent);		
	data->setIsLock(layer->isLocked());
	connect(data->btnLock, &QAbstractButton::clicked, this, [this, data]() {
		m_commandDispatcher->dispatch(
			QStringLiteral("ext.layer.lock"), CommandArgs{{QStringLiteral("layerName"), data->getLayerName()}});
	});

	// 打印、不打印
	data->btnPrint = new QToolButton(parent);
	data->setIsPrint(layer->isPrint());
	connect(data->btnPrint, &QAbstractButton::clicked, this, [this, data]() {
		m_commandDispatcher->dispatch(
			QStringLiteral("ext.layer.print"), CommandArgs{{QStringLiteral("layerName"), data->getLayerName()}});
	});

	// 颜色
	data->btnColor = new QToolButton(parent);
	DmColor layerColor = layer->getPen().getColor();
	data->setColor(QColor(layerColor.red(), layerColor.green(), layerColor.blue(), layerColor.alpha()));
	connect(data->btnColor, &QAbstractButton::clicked, this, [this, data]() {
		m_commandDispatcher->dispatch(
			QStringLiteral("ext.layer.color"), CommandArgs{{QStringLiteral("layerName"), data->getLayerName()}});
	});

	// 名字
	data->labelName = new QPushButton(parent);
	data->labelName->setProperty("isLayerNameButton", true);
	data->labelName->setFlat(true);
	QString layerName = layer->getName();
	data->setLayerName(layerName);
	if (isEditBox)
	{
		QComboBox* cbx = dynamic_cast<QComboBox*>(parent);
		if (cbx)
		{
			connect(data->labelName, &QPushButton::clicked, cbx, [cbx] {
				cbx->showPopup(); // 展开列表
				});
		}
	}
	else
	{
		connect(data->labelName, &QAbstractButton::clicked, this, [this, data]() {
			m_commandDispatcher->dispatch(
				QStringLiteral("ext.layer.activate"), CommandArgs{{QStringLiteral("layerName"), data->getLayerName()}});
		});
	}

	// 删除
	if (!isEditBox)
	{
		data->btnDelete = new QToolButton(parent);
		data->btnDelete->setIcon(QIcon(":/ribbon/layer/delete_layer.svg"));
		connect(data->btnDelete, &QAbstractButton::clicked, this, [this, data]() {
			m_commandDispatcher->dispatch(
				QStringLiteral("ext.layer.delete"), CommandArgs{{QStringLiteral("layerName"), data->getLayerName()}});
		});
	}
	else
	{
		data->btnDelete = nullptr;
	}

	//添加到布局
	auto layout = new  QHBoxLayout(parent);
	layout->addWidget(data->btnOn);
	layout->addWidget(data->btnLock);
	layout->addWidget(data->btnPrint);
	layout->addWidget(data->btnColor);
	layout->addWidget(data->labelName);
	if (isEditBox)
	{
		layout->addStretch();
		layout->setSpacing(0);
		layout->setContentsMargins(2, 1, 20, 0);
	}
	else
	{
		layout->addStretch();
		layout->addWidget(data->btnDelete);
		layout->setSpacing(0);
		layout->setContentsMargins(2, 1, 2, 0);
	}
	parent->setLayout(layout);

	return data;
}

void ApplicationWindow::setDrawingTabName(const QString& fileName)
{
	m_pTabDrawWidget->soltSetDrawingTabName(fileName);
}

int ApplicationWindow::countRow(QPoint p, int row, int height) // 计算鼠标在哪一列和哪一行
{
    if (p.y() < 2)
    {
        return 10 + row;
    }
    else if (p.y() > height - 2)
    {
        return 30 + row;
    }
    else
    {
        return 20 + row;
    }
}

int ApplicationWindow::countLine(QPoint p, int width)
{
    if (p.x() < 2)
    {
        return 1;
    }
    else if (p.x() > width - 2)
    {
        return 3;
    }
    else
    {
        return 2;
    }
}

void ApplicationWindow::enableButtons(const bool enable)
{
	// Ribbon 与快速访问栏按钮的可用状态由 m_ribbonManager / m_commandBinder 按命令元数据重算
	// （见 slotsTabChangeEvent），这里只处理画笔栏、命令框和状态栏。

	//当前画笔
	if (m_pTabDrawWidget && m_pTabDrawWidget->getCurrentActivePen() &&
	    m_pTabDrawWidget->getCurrentActivePen()->parentWidget())
	{
		m_pTabDrawWidget->getCurrentActivePen()->parentWidget()->setEnabled(enable);
	}

	//命令框
	if (nullptr != m_cmdWin)
	{
		m_cmdWin->getCommandWidget()->setEnabled(enable);
		m_cmdWin->getInfoWidget()->setEnabled(enable);
		m_cmdWin->getTempWidget()->setEnabled(enable);
		//m_cmdWin->getTipWidget()->setEnabled(enable);	这个getTipWidget()会创建
	}

	//状态栏
	if (nullptr != m_pBottomWidget)
	{
		m_pBottomWidget->setEnabled(enable);
	}
}

bool ApplicationWindow::eventFilter(QObject* obj, QEvent* e)
{
	// todo 暂时屏蔽
	//m_editLine->hide();

	auto classname = obj->metaObject()->className();
	QString objName = obj->objectName();
	QEvent::Type eventNow = e->type();
	if (QEvent::MouseMove == eventNow)
	{
		QMouseEvent* evev = dynamic_cast<QMouseEvent*>(e);
		if (classname == QStringLiteral("QWidgetWindow") && objName == "ApplicationWindowClassWindow")
		{			
			m_presentPos = evev->pos();
			QPoint movePoint = m_presentPos;
			QPoint maxPoint(m_presentPos.x() + m_editLine->width() + 10, m_presentPos.y() + m_editLine->height() + 10);
			if (!m_editLine->isHidden())
			{
				if (maxPoint.x() > m_pointVec[6].x() && maxPoint.y() < m_pointVec[6].y())
				{
					m_editLine->move(m_lineWidgetPos.x() + 10, movePoint.y() + 10);
					m_lineWidgetPos.setY(m_presentPos.y());
				}
				else if (maxPoint.y() > m_pointVec[6].y() && maxPoint.x() < m_pointVec[6].x())
				{
					m_editLine->move(movePoint.x() + 10, m_lineWidgetPos.y() + 10);
					m_lineWidgetPos.setX(m_presentPos.x());
				}
				else if (maxPoint.x() < m_pointVec[6].x() && maxPoint.y() < m_pointVec[6].y())
				{
					m_editLine->move(movePoint.x() + 10, movePoint.y() + 10);
					m_lineWidgetPos = m_presentPos;
				}
			}

			MDIWindow* currentMdi = m_pTabDrawWidget ? m_pTabDrawWidget->getCurrentMdiWindow() : m_pCurrentMdiWin;
			GuiDocumentView* activeView = currentMdi ? currentMdi->getDocumentView() : nullptr;
			if (!pointInPolygon(m_presentPos, m_pointVec) || (activeView && activeView->isTextInputActive()))
			{
				m_editLine->hide();
			}
			else
			{
				m_editLine->show();
				//m_cmdWin->m_editline->setFocus();
			}
		}	

		if (m_isPressed)
		{			
			m_isMove = true;
		}
	}
	else if (QEvent::MouseButtonPress == eventNow)
	{
		QMouseEvent* evev = dynamic_cast<QMouseEvent*>(e);
		if (obj != m_pBottomWidget->m_pUnitBtn && classname != QStringLiteral("QWidgetWindow"))
		{
			auto pBottomComboBoxWidget = m_pBottomWidget->getComboBoxWidget();
			if (!pBottomComboBoxWidget->isHidden())
			{
				pBottomComboBoxWidget->hide();
				pBottomComboBoxWidget->lower();
			}
		}

		if (obj != m_pBottomWidget->m_pViewBtn && classname != QStringLiteral("QWidgetWindow"))
		{
			auto viewportsWidget = m_pBottomWidget->getViewportsWidget();
			if (!viewportsWidget->isHidden())
			{
				viewportsWidget->hide();
				viewportsWidget->lower();
			}
		}

		//if (obj != m_pBottomWidget->m_pTheme && classname != QStringLiteral("QWidgetWindow"))
		//{
		//	auto pBottomComboBoxWidget = m_pBottomWidget->getThemeComBoxWidget();
		//	if (!pBottomComboBoxWidget->isHidden())
		//	{
		//		pBottomComboBoxWidget->hide();
		//		pBottomComboBoxWidget->lower();
		//	}
		//}

		if (obj != m_pBottomWidget->m_pSnapModeBtn && classname != QStringLiteral("QWidgetWindow"))
		{
			auto pBottomToolWidget = m_pBottomWidget->getToolWidget();
			if (!pBottomToolWidget->isHidden() && !pointInPolygon(m_presentPos, m_snapWidgetVec))
			{
				pBottomToolWidget->hide();
				pBottomToolWidget->lower();
			}
		}

		if (Qt::LeftButton == evev->button())
		{
			m_isPressed = true;
			m_startMovePos = evev->globalPosition().toPoint();
			m_quadrant = countRow(evev->pos(), countLine(evev->pos(), this->width()), this->height());

			//----------------------------------------------------

		}
		else if (Qt::RightButton == evev->button())
		{
			if (m_pCurrentMdiWin)
			{
				GuiDocumentView* gv = m_pCurrentMdiWin->getDocumentView();
				//gv->deleteRelativeZero();
				if (!gv->hasActiveCommand())
				{
					m_editLine->hide();
					m_editLine->lower();
					m_cmdWin->getEditline()->setText("");
				}
			}
		}
	}
	else if (QEvent::MouseButtonRelease == eventNow)
	{
		int ry = mapToGlobal(this->pos()).ry();

		//-------------------------------------------------------拖拉至顶部放大--------------------------------------------------------
		if (ry <= 3 && m_startMovePos.y() <= 55 && !this->isMaximized() && m_isMove == true && m_isDoubleClick == false)
		{
			this->showMaximized();
		}
		m_isMove = false;
		m_isPressed = false;
		m_isDoubleClick = false;
	}
	else if (QEvent::MouseButtonDblClick == eventNow)
	{
		QMouseEvent* evev = dynamic_cast<QMouseEvent*>(e);
		if (Qt::LeftButton == evev->button())
		{
			if (classname == QStringLiteral("SARibbonTabBar"))
			{
				return true;
			}
		}
		m_isDoubleClick = true;
	}

	//QEvent::Type eventNow = e->type();
	// 右键隐藏捕捉圆圈
	if (QEvent::MouseButtonPress == eventNow)
	{
		QMouseEvent* evev = dynamic_cast<QMouseEvent*>(e);
		if (Qt::RightButton == evev->button())
		{
			if (m_pCurrentMdiWin)
			{
				GuiDocumentView* gv = m_pCurrentMdiWin->getDocumentView();
				gv->hideRelativeZero(false);
			}
		}
	}

	return SARibbonMainWindow::eventFilter(obj, e);
}

void ApplicationWindow::applyUndoRedoTexts()
{
    if (nullptr == m_pCurrentMdiWin)
    {
        if (m_pActUndo)
        {
            m_pActUndo->setText(QObject::tr("Undo"));
        }
        if (m_pActRedo)
        {
            m_pActRedo->setText(QObject::tr("Redo"));
        }
        return;
    }

    DmDocument* document = m_pCurrentMdiWin->getDocument();
    if (!document)
    {
        if (m_pActUndo)
        {
            m_pActUndo->setText(QObject::tr("Undo"));
        }
        if (m_pActRedo)
        {
            m_pActRedo->setText(QObject::tr("Redo"));
        }
        return;
    }

    bool hasUndo = false;
    std::string undoName;
    bool hasRedo = false;
    std::string redoName;
    document->getCmdData(hasUndo, undoName, hasRedo, redoName);
    if (m_pActUndo)
    {
        m_pActUndo->setText(hasUndo ? (QObject::tr("Undo") + ": " + QString::fromStdString(undoName)) : QString());
    }
    if (m_pActRedo)
    {
        m_pActRedo->setText(hasRedo ? (QObject::tr("Redo") + ": " + QString::fromStdString(redoName)) : QString());
    }
}

void ApplicationWindow::updateUndoRedo()
{
    applyUndoRedoTexts();
    if (m_commandBinder)
    {
        m_commandBinder->requestRefresh();
    }
}
