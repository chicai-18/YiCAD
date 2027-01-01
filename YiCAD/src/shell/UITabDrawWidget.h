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

/// @file UITabDrawWidget.h
/// @brief 主窗体绘图选项卡控件

#ifndef UITABDRAWWIDGET_H
#define UITABDRAWWIDGET_H

#include <functional>

#include <QWidget>
#include <QMdiArea>

#include "AppEventBus.h"
#include "Datamodel.h"
#include "SAWindowButtonGroup.h"

class CommandDispatcher;
class DocumentLifecycleCoordinator;
class DraftingSettings;
class QToolButton;
class QPushButton;
class MDIWindow;
class DmDocument;
class GuiDocumentView;
class IDocumentManager;
class UIBottomWindow;
class UICurrentActivePen;

// 单个选项卡信息
struct SingleTabDrawDataRibbon
{
	QString			name;					///< 选项卡名
	QString			fullPath;				///< 文件路径。如果文件存在，是全路径名。如果不存在，是相对路径名。
	int				number = 0;				///< 编号
	bool			isCurrent = false;		///< 是否为当前选中
	QWidget*		tabBack = nullptr;		///< 导航条底板
	QWidget*		theWidget = nullptr;	///< 这个选项卡底板
	QPushButton*	textBtn = nullptr;		///< 图纸名
	QPushButton*	closeDraw = nullptr;	///< 关闭按钮
	MDIWindow*		mdiWindow = nullptr;	///< 绘图画布
};

/// @class UITabDrawWidget
/// @brief 主窗体绘图区域和选项卡
class UITabDrawWidget : public QWidget
{
	Q_OBJECT

public:
	/// @param parent 主窗口，选项卡底板与画笔栏挂在它上面
	/// @param documents 宿主管理的打开图纸，交给图纸窗口与当前画笔栏；必须比本对象活得久
	/// @param documentLifecycle 文档生命周期协调器，用于注册文档与发布生命周期事件；必须比本对象活得久
	/// @param draftingSettings 全局捕捉与约束设置，用于新建视图同步默认捕捉模式；必须比本对象活得久
	UITabDrawWidget(QWidget* parent, const IDocumentManager& documents,
	                DocumentLifecycleCoordinator& documentLifecycle,
	                const DraftingSettings& draftingSettings);
	~UITabDrawWidget();

public:
	/// @brief 创建图纸选项卡
	QWidget* createTabDrawWidget(QMdiArea* drawBackWidget, CommandDispatcher* commandDispatcher, UIBottomWindow* pBottomWidget);

	/// @brief 根据主窗口和Ribbon实际尺寸重排图纸选项卡、当前画笔栏和绘图区域
	void layoutWidgets(int contentTop, int windowWidth, int windowHeight, int bottomHeight);

	/// @brief 获取当前画布
	MDIWindow* getCurrentMdiWindow();

	/// @brief 获取当前选项卡信息
	SingleTabDrawDataRibbon* getCurrentTabDrawData();

	/// @brief 获得指定文档的选项卡信息
	SingleTabDrawDataRibbon* getTabDrawDataOfDocument(const DmDocument* document) const;

	/// @brief 查找指定文档对应的绘图窗口（含正在读盘中的隐藏窗口，供插件导入校验）
	/// @param document 文档指针
	/// @return 对应的 MDIWindow，未找到时返回 nullptr
	MDIWindow* findWindowOfDocument(const DmDocument* document) const;

	/// @brief 获取所有选项卡列表
	std::vector<SingleTabDrawDataRibbon*>* getTabDrawList();

	/// @brief 获得打开的文档
	std::vector<DmDocument*> getDocuments() const;

	/// @brief 获得绘图区域里全部图纸的视图（按子窗口顺序），如改了显示选项后逐个刷新
	std::vector<GuiDocumentView*> getDocumentViews() const;

	/// @brief 新建选项卡和绘图区域
	void newTabDraw(SingleTabDrawDataRibbon* newTab);

	/// @brief 重命名选项卡
	void renameTabDraw(SingleTabDrawDataRibbon* tab, const QString& fileName, const QString& fullFileName);

	/// @brief 新建默认绘图区域MdiWindow
	MDIWindow* createMdiWindow();

	/// @brief 获取选项卡底板
	QWidget* getBackTabDrawWidget();

	/// @brief 文档关闭前守卫：返回 false 时拦截关闭（如插件事件回调重入期）
	using DocumentCloseGuard = std::function<bool(const DmDocument*)>;

	/// @brief 设置文档关闭前守卫；置空表示不拦截
	/// @param guard 守卫回调
	void setDocumentCloseGuard(DocumentCloseGuard guard);

	/// @brief 关闭所有选项卡
	void closeTabAll();

	UICurrentActivePen* getCurrentActivePen();

	/// @brief UICurrentActivePen更新事件
	void updateUICurrentActivePen();

	void swapBtnWidget(int currentIndex, int index);

	/// @brief 选项卡切换刷新菜单和左右栏ui
	void tabChangeEvent();

public:
	/// @brief 新建指定名字的图纸，名字为空则自动指定
	void slotFileNew(const QString& fileName);

	/// @brief 设置当前选项卡名字和提示
	void soltSetDrawingTabName(const QString& fileName);

	/// @brief 选择并打开图纸
	void slotFileOpen();

	/// @brief 打开指定路径的图纸（读盘失败时不创建标签页、不发任何生命周期事件）
	/// @param fileName 目标文件路径
	void slotFileOpen(const QString& fileName);

	/// @brief 导出图片
	void slotFileExportImage();

	/// @brief 保存当前图纸
	void slotFileSave();

	/// @brief 图纸另存为
	void slotFileSaveAs();

	/// @brief 保存所有图纸
	void slotFileSaveAll();

	/// @brief 关闭所有图纸
	void slotFileCloseAll();

	/// @brief 显示关闭对话框
	int showCloseDialog(MDIWindow* w, bool showSaveAll = false);

	/// @brief 关闭选项卡
	void closeTab(SingleTabDrawDataRibbon* childTab);

private:
	/// @brief 导出图纸
	bool slotFileExport(const QString& name, const QString& format, QSize size, QSize borders, bool black, bool bw = true);

	/// @brief 保存图纸
	bool slotFileSave(MDIWindow* w, bool forceSaveAs = false);

	/// @brief 关闭图纸
	bool slotFileClosing(MDIWindow* pMdiWin);

	bool doSave(MDIWindow* w, bool forceSaveAs = false);
	void doClose(MDIWindow* w, bool activateNext = true);

	/// @brief 设置切换绘图区域
	void setChangeTabDrawArea();

	/// @brief 选项卡清空事件
	void tabClearEvent();

	/// @brief 将窗口持有的图纸注册到生命周期协调器
	/// @param w 目标图纸窗口
	void registerMdiDocument(MDIWindow* w);

	/// @brief 响应文档保存成功事件，更新对应标签页名与窗口标题（忽略自动保存）
	/// @param event 保存成功事件
	void onDocumentSaved(const DocumentSavedEvent& event);

	/// @brief 响应文档历史变更事件，同步对应标签页的未保存 * 标记与窗口修改状态
	/// @param event 文档历史变更事件
	void onDocumentHistoryChanged(const DocumentHistoryChangedEvent& event);

	/// @brief 按按钮实际内容区域宽度与文档修改状态刷新标签页显示文本（保留尾部 * 不被省略）
	/// @param tabData 目标标签页数据
	void updateTabTitle(SingleTabDrawDataRibbon* tabData);

	/// @brief 当前活动窗口发生变化时经协调器发布 ActiveDocumentChangedEvent
	void publishActiveDocumentChanged();

	/// @brief 根据当前选项卡栏宽度重排所有图纸选项卡
	void layoutTabButtons();

	/// @brief 更新指定标签页的样式表
	void updateTabStyleSheet(SingleTabDrawDataRibbon* tab);
private:
	// 鼠标跟随框
	virtual bool eventFilter(QObject* obj, QEvent* e);

public:
	int                                         m_btnIndex = 0;
	QWidget*                                    m_currentBtnWidget = nullptr;

private:
	QWidget*									m_pWidget = nullptr;
	const IDocumentManager&						m_documents;						///< 宿主管理的打开图纸
	DocumentLifecycleCoordinator&				m_documentLifecycle;				///< 文档生命周期协调器
	ScopedEventSubscription						m_documentSavedSub;					///< 保存成功事件订阅句柄
	ScopedEventSubscription						m_documentHistoryChangedSub;		///< 文档历史变更事件订阅句柄（同步未保存 * 标记）
	const DraftingSettings&						m_draftingSettings;					///< 全局捕捉与约束设置
	MDIWindow*									m_currentMdiWindow = nullptr;		///< 当前绘图画布
	MDIWindow*									m_openingMdiWindow = nullptr;		///< 正在读盘的隐藏绘图画布（读盘期间对插件导入可见）
	DocumentCloseGuard							m_documentCloseGuard;				///< 文档关闭前守卫（回调重入期拦截关图）
	std::vector<SingleTabDrawDataRibbon*>*		m_pTabDrawList = nullptr;			///< 选项卡和绘图区域集合
	QWidget*									m_pBackTabDrawWidget = nullptr;		///< 选项卡底板
	QWidget*									m_pPenWidget = nullptr;				///< 当前画笔栏底板

	QMdiArea*									m_pDrawBackWidget = nullptr;		///< 绘图选项卡背板
	CommandDispatcher*							m_commandDispatcher = nullptr;		///< 全局命令路由器
	UIBottomWindow*								m_pBottomWidget = nullptr;			///< 底部状态栏

	UICurrentActivePen*							m_pCurrentActivePen = nullptr;		///< 当前文档激活的画笔
	bool                                        m_isPress = false;
	QPoint                                      m_startPos;
	QPoint                                      m_currentPos;
	QPoint                                      m_tmpPos;
};

#endif // UITABDRAWWIDGET_H
