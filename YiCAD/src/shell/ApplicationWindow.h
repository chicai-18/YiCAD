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

/// @file ApplicationWindow.h
/// @brief 应用程序主窗口类，管理Ribbon界面、绘图区域和图层面板

#ifndef APPLICATIONWINDOW_H
#define APPLICATIONWINDOW_H

#include "AppEventBus.h"
#include "SARibbonMainWindow.h"
#include <QColorDialog>
#include <QScrollBar>
#include <cstdint>
#include <set>
#include <map>
#include <memory>
#include <functional>

class SARibbonCategory;
class SARibbonContextCategory;
class SARibbonCustomizeWidget;
class SARibbonActionsManager;
class SARibbonQuickAccessBar;
class SARibbonButtonGroupWidget;
class QTextEdit;
class SARibbonPannel;
class SARibbonComboBox;
struct ComboBoxData;
class DmLayer;
class QListWidget;
class CustomComboboxItem;

class DmDocument;
class QMdiArea;
class MDIWindow;
class GuiDocumentView;
class UIHostUiService;

class CommandDispatcher;
class CommandLineController;
class UICommandBinder;
class UIWindowSize;
class UIBottomWindow;
class UITabDrawWidget;
class UICommandWidget;
class ApplicationPluginHostContext;
class ApplicationWindowDocumentManager;
class ApplicationWindowExtensionHost;
class CoreCommandsScope;
class DocumentLifecycleCoordinator;
class DraftingSettings;
class ExtensionManager;
class UIRibbonManager;
class UIRibbonRegistrar;
class UIRibbonRegistry;
class UiRefreshScheduler;
class HostApi;
class PluginManager;
class PluginFormatRegistration;
class PluginRegistry;
class PluginUiAdapter;
struct SingleTabDraw;

/// @brief 应用程序主窗口，继承自SARibbonMainWindow，管理Ribbon菜单、MDI绘图区域和图层面板
class ApplicationWindow : public SARibbonMainWindow
{
    Q_OBJECT
public:
    /// @brief 注册进程内扩展的函数（ExtensionManager::Register），在内置 Ribbon 类目注册之后调用
    using ExtensionRegistrar = std::function<void(ExtensionManager&)>;

    /// @param extensionRegistrar 注册进程内扩展；可执行文件传 registerBuiltinExtensions，
    ///        为空时不注册任何扩展。主窗口不引用任何扩展（扩展是各自独立的库，主计划 7.11 节）
    /// @param par 父窗口
    explicit ApplicationWindow(ExtensionRegistrar extensionRegistrar = {}, QWidget* par = nullptr);
    ~ApplicationWindow();

    /// @brief 判断点是否在多边形内（射线法）
    /// @param [in] point 待检测的点
    /// @param [in] vec 多边形顶点序列
    /// @return true 如果点在多边形内部
    bool pointInPolygon(const QPoint point, const std::vector<QPoint> vec);

    /// @brief 获取应用程序窗口单例
    /// @return 应用程序窗口指针
    static ApplicationWindow* getAppWindow();

    /// @brief 获取重做QAction
    /// @return 重做QAction指针
    QAction* getRedoAction();

    /// @brief 获取撤销QAction
    /// @return 撤销QAction指针
    QAction* getUndoAction();

    /// @brief 设置重做是否可用
    /// @param [in] enable true=可用
    void setRedoEnable(bool enable);

    /// @brief 设置撤销是否可用
    /// @param [in] enable true=可用
    void setUndoEnable(bool enable);

    /// @brief 获取MDI区域（const版本）
    /// @return MDI区域指针
    QMdiArea const* getMdiArea() const;

    /// @brief 获取MDI区域
    /// @return MDI区域指针
    QMdiArea* getMdiArea();

    /// @brief 获取当前MDI窗口（const版本）
    /// @return MDI窗口指针
    const MDIWindow* getMDIWindow() const;

    /// @brief 获取当前MDI窗口
    /// @return MDI窗口指针
    MDIWindow* getMDIWindow();

    /// @brief 获取当前文档视图（const版本）
    /// @return 文档视图指针
    const GuiDocumentView* getDocumentView() const;

    /// @brief 获取当前文档视图
    /// @return 文档视图指针
    GuiDocumentView* getDocumentView();

    /// @brief 获取当前文档（const版本）
    /// @return 文档指针
    const DmDocument* getDocument() const;

    /// @brief 获取当前文档
    /// @return 文档指针
    DmDocument* getDocument();

    /// @brief 获取绘图选项卡控件
    /// @return 选项卡控件指针
    UITabDrawWidget* getTabDrawWidget() const;

    /// @brief 获取所有文档列表
    /// @return 文档指针向量
    std::vector<DmDocument*> getDocuments() const;

    /// @brief 获取命令窗口
    /// @return 命令窗口指针
    UICommandWidget* getCmdWidget() const;

    /// @brief 在状态栏给用户一条说明：有打开的图纸时进命令行的提示区，否则进主窗口的状态栏
    /// @param [in] message 说明
    /// @param [in] timeoutMs 状态栏里显示多久（毫秒）；0 为一直显示到下一条
    void showStatusNotice(const QString& message, int timeoutMs = 5000);

    /// @brief 获取底部状态栏窗口
    /// @return 底部窗口指针
    UIBottomWindow* getBottomWidget() const;

    /// @brief 根据文档获取对应的MDI窗口
    /// @param [in] doc 文档指针
    /// @return MDI窗口指针
    MDIWindow* getWindowWithDoc(const DmDocument* doc);

    /// @brief 获得图层下拉列表框
    /// @return 图层下拉框指针
    SARibbonComboBox* getLayerCombox() const;

    /// @brief 获得图层下拉列表框绑定的列表
    /// @return 图层列表控件指针
    QListWidget* getLayerTableWidget() const;

    /// @brief 获取当前选中的图层项数据
    /// @return 图层下拉项数据指针
    ComboBoxData* getCurrentLayerItem() const;

    /// @brief 获取"显示所有图层"QAction
    /// @return QAction指针
    QAction* getActOnOff() const;

    /// @brief 获取"解锁所有图层"QAction
    /// @return QAction指针
    QAction* getActLock() const;

    /// @brief 获取图层下拉框所有项
    /// @return 图层下拉项指针向量
    std::vector< CustomComboboxItem*> getLayerComboboxItems();

    /// @brief 创建单个图层下拉项
    /// @param [in] itemData 图层数据
    /// @param [in] plistWidget 列表控件
    /// @return 图层下拉项数据
    ComboBoxData* newLayer(DmLayer* itemData, QListWidget* plistWidget);

    /// @brief 创建图层下拉列表的一项，或用于创建图层下拉列表的当前项
    /// @param [in] layer 图层对象
    /// @param [in] parent 父控件
    /// @param [in] isEditBox 是否为编辑框模式
    /// @return 图层下拉项数据
    ComboBoxData* initLayerComboboxItem(DmLayer* layer, QWidget* parent, bool isEditBox);

    /// @brief 设置当前图纸选项卡名称和toolTip
    /// @param [in] fileName 文件名
    void setDrawingTabName(const QString& fileName);

private:
    /// @brief 帧末 UI 合并刷新脏位定义
    enum UiRefreshBit : std::uint32_t
    {
        RefreshLayerTable     = 1u << 0,  ///< 图层下拉框
        RefreshCurrentPen     = 1u << 1,  ///< 当前画笔栏
        RefreshUndoRedo       = 1u << 2,  ///< Undo/Redo 按钮文案
        RefreshSelectionCount = 1u << 3,  ///< 状态栏选中实体数
        RefreshCommandStates  = 1u << 4,  ///< 命令绑定器与 Ribbon 可用/勾选态
    };

    /// @brief 按当前活动窗口同步状态栏选中实体数
    void updateSelectionCount();

    /// @brief 仅同步 Undo/Redo 按钮文案（可用态由 RefreshCommandStates 统一刷新）
    void applyUndoRedoTexts();

    /// @brief 注册进程内扩展并调用它们的 OnRegister（阶段4第二阶段）。
    void registerExtensions();

    /// @brief 创建插件运行时、加载插件，并把插件命令与 Ribbon 按钮登记进宿主的注册表。
    void loadPlugins();

    /// @brief 注册内置 Ribbon 类目（文件、绘图、设置）。
    /// 以下四个方法实现在 ApplicationWindowRibbon.cpp。
    void registerBuiltinRibbon(UIRibbonRegistrar& r);
    void registerRibbonFile(UIRibbonRegistrar& r);
    void registerRibbonDraw2d(UIRibbonRegistrar& r);
    void registerRibbonOptions(UIRibbonRegistrar& r);

    void createQuickAccessBar(SARibbonQuickAccessBar* quickAccessBar);
    QAction* createAction(const QString& text, const QString& iconurl, const QString& objName);
    QAction* createAction(const QString& text, const QString& iconurl);

    /// @brief 创建图层面板里的图层下拉框与图层操作按钮
    /// @param [in] parent 图层面板
    /// @return 放进面板的控件
    QWidget* createLayerTable(QWidget* parent);

    /// @brief 计算鼠标所在行区域
    /// @param [in] p 鼠标位置
    /// @param [in] row 基准行号
    /// @param [in] height 区域高度
    /// @return 编码后的区域值
    int countRow(QPoint p, int row, int height);

    /// @brief 计算鼠标所在列区域
    /// @param [in] p 鼠标位置
    /// @param [in] width 区域宽度
    /// @return 编码后的区域值
    int countLine(QPoint p, int width);

    /// @brief 设置 Ribbon 之外的控件是否可用（快速访问栏、画笔、命令框、
    /// 状态栏）；Ribbon 按钮的可用状态由 UIRibbonManager 按注册的可用条件重算。
    /// @param [in] enable true=启用
    void enableButtons(const bool enable);

    /// @brief 鼠标跟随框事件过滤器
    bool eventFilter(QObject* obj, QEvent* e);

private slots:
    void onStyleClicked(int id);
    void onActionCustomizeTriggered(bool b);
    void onActionCustomizeAndSaveTriggered(bool b);
    void onActionRemoveAppBtnTriggered(bool b);
    void onActionUseQssTriggered();
    void onActionLoadCustomizeXmlFileTriggered();
    void onActionWindowFlagNormalButtonTriggered(bool b);


    /// @brief 窗体关闭事件
    /// @param [in] event 关闭事件
    void closeEvent(QCloseEvent* event);

    /// @brief 设置快捷键
    /// @param [in] e 键盘事件
    virtual void keyPressEvent(QKeyEvent* e) override;

    /// @brief 键盘回车事件
    void slotEnter();

    /// @brief 键盘删除事件
    void slotDelete();

    /// @brief 主窗体放缩事件
    /// @param [in] event 放缩事件
    void resizeEvent(QResizeEvent* event);

public slots:
    /// @brief 键盘ESC事件，取消所有操作
    void slotKillAllActions();

    /// @brief 更新图层列表
    void updateLayerTable();

    /// @brief 更新当前画笔控件
    void updateCurrentPenWidget();

    /// @brief 更新undo/redo按钮
    void updateUndoRedo();

    /// @brief 选项卡切换事件
    void slotsTabChangeEvent();

private:
    SARibbonBar*                    m_pRibbon = nullptr;                ///< Ribbon菜单条基类
    SARibbonCustomizeWidget*        m_customizeWidget = nullptr;        ///< 自定义控件
    SARibbonActionsManager*         m_actMgr = nullptr;                 ///< 动作管理器

    UICommandWidget*                m_cmdWin = nullptr;                 ///< 命令输入框
    MDIWindow*                      m_pCurrentMdiWin = nullptr;         ///< 当前绘图区域
    QMdiArea*                       m_pDrawingArea = nullptr;           ///< 绘图区域底板
    UITabDrawWidget*                m_pTabDrawWidget = nullptr;         ///< 图纸选项卡对象
    UIBottomWindow*                 m_pBottomWidget = nullptr;          ///< 底部状态栏对象

    UIHostUiService*                m_pHostUiService = nullptr;         ///< 宿主界面服务实现（提示、选项条、状态栏与命令行反馈）

    QPoint                          m_presentPos;                       ///< 鼠标当前位置
    QPoint                          m_lineWidgetPos;                    ///< 命令行控件位置
    QWidget*                        m_editLine = nullptr;               ///< 命令行临时编辑控件
    std::vector<QPoint>             m_pointVec;                         ///< 鼠标安全区域多边形顶点
    std::vector<QPoint>             m_snapWidgetVec;                    ///< 捕捉控件区域多边形顶点

    QAction*                        m_pActUndo = nullptr;               ///< 撤销
    QAction*                        m_pActRedo = nullptr;               ///< 重做

    bool                            m_isPressed = false;                ///< 鼠标是否按下
    bool                            m_isMove = false;                   ///< 鼠标是否移动
    bool                            m_isDoubleClick = false;            ///< 是否双击
    QPoint                          m_startMovePos;                     ///< 鼠标按下起始位置
    int                             m_quadrant = 0;                     ///< 窗口象限区域

    // 图层列表UI组件
    SARibbonComboBox*               m_pLayerTable = nullptr;            ///< 图层下拉框
    QListWidget*                    m_pLayerTableWidget = nullptr;      ///< 图层下拉列表
    ComboBoxData*                   m_pCurrentLayerItem = nullptr;      ///< 当前选中项
    QAction*                        m_pActOnOff = nullptr;              ///< 显示所有图层
    QAction*                        m_pActLock = nullptr;               ///< 解锁所有图层

    static ApplicationWindow*       appWindow;                          ///< 应用程序窗口单例

    QWidget*                        m_pLibraryList = nullptr;           ///< 库列表控件

    // 视图列表UI组件
    SARibbonComboBox*               m_pViewportTable = nullptr;         ///< 视图下拉框
    QListWidget*                    m_pViewportWidget = nullptr;        ///< 视图下拉列表

    // 注册进程内扩展的函数，构造时传入，由 registerExtensions() 调用。
    ExtensionRegistrar                              m_extensionRegistrar;

    // 打开的图纸（IDocumentManager 的实现，委托给 m_pTabDrawWidget），构造函数最先创建：
    // 第一张图纸的文档文件服务与画笔栏在创建选项卡时就要用它。扩展宿主引用它，声明在其前。
    std::unique_ptr<ApplicationWindowDocumentManager> m_documentManager;

    // 应用级领域事件总线与文档生命周期协调器：
    // 总线先于协调器、刷新调度器、选项卡与扩展宿主创建，晚于 ExtensionManager::Shutdown() 销毁。
    std::unique_ptr<AppEventBus>                      m_eventBus;
    std::unique_ptr<DocumentLifecycleCoordinator>     m_documentLifecycle;

    // 帧末 UI 合并刷新调度器：声明于 m_commandBinder 与订阅句柄之前，析构时在订阅退订后显式释放。
    std::unique_ptr<UiRefreshScheduler>               m_uiRefresh;

    // 捕捉与正交/方向约束的单一真值，及 14 条宿主内置命令的 RAII 注册守卫：
    // CoreCommandsScope 引用 m_draftingSettings 与 m_documentManager，必须先于它们析构。
    std::unique_ptr<DraftingSettings>                 m_draftingSettings;
    std::unique_ptr<CoreCommandsScope>                m_coreCommands;

    // 全局命令路由器与命令行解释器：引用 m_documentManager，须晚于 ExtensionManager::Shutdown() 析构。
    std::unique_ptr<CommandDispatcher>                m_commandDispatcher;
    std::unique_ptr<CommandLineController>            m_commandLineController;

    // 壳层命令绑定器：引用 m_commandDispatcher、m_draftingSettings 与 m_eventBus，声明在其后以先于它们析构。
    std::unique_ptr<UICommandBinder>                  m_commandBinder;

    // Ribbon 注册表、扩展宿主与装配器：引用 m_commandDispatcher 与 m_eventBus，声明在其后以先于它们析构。
    std::unique_ptr<UIRibbonRegistry>                 m_ribbonRegistry;
    std::unique_ptr<ApplicationWindowExtensionHost>   m_extensionHost;
    std::unique_ptr<UIRibbonManager>                  m_ribbonManager;

    ScopedEventSubscription                         m_selectionChangedSub;
    ScopedEventSubscription                         m_activeDocumentChangedSub;
    ScopedEventSubscription                         m_documentChangedSub;
    ScopedEventSubscription                         m_documentHistoryChangedSub;
    ScopedEventSubscription                         m_documentClosingSub;
    ScopedEventSubscription                         m_draftingSettingsChangedSub;

    /// @brief 新插件运行时；声明顺序保证插件格式与命令最先注销、Manager 随后析构，宿主上下文
    /// 最后析构（析构函数里另按同样的顺序显式释放）。
    std::unique_ptr<ApplicationPluginHostContext> m_pluginHostContext;
    std::unique_ptr<PluginRegistry>                m_pluginRegistry;
    std::unique_ptr<HostApi>                       m_pluginHostApi;
    std::unique_ptr<PluginManager>                 m_pluginManager;
    std::unique_ptr<PluginUiAdapter>               m_pluginUiAdapter;
    std::unique_ptr<PluginFormatRegistration>      m_pluginFormats;  ///< 插件格式在格式注册表里的登记
};

#endif  // APPLICATIONWINDOW_H
