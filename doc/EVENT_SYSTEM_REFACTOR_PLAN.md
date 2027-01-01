# YiCAD 事件系统分阶段架构重构方案

本文档给出一份面向**多 AI 会话分步实现**的完整架构重构方案：将 YiCAD 当前分散在 Model、Render、Application 和 Shell 各层的事件/通知机制（`DmDocumentListener`/`DmChangeSet`、历史遗留 `DmObserver`/`DmBlockTableListener`、`GuiDocumentView::selectedChanged`、`AppEventBus`/`SelectionSet`/`ExclusiveCommandBus`/`CommandDispatcher`/`DraftingSettings`，以及 `UITabDrawWidget`/`TabDocumentHistoryBridge`/`ApplicationWindow` 单例反调）收拢为一套对齐工业级 CAD（AutoCAD ObjectARX、ODA、Rhino）的多域分层事件架构——实现单一真源、RAII 订阅安全、完整文档/命令生命周期与帧末 UI 合并刷新，同时严守分层边界与 `GsModel` 增量渲染性能。

> - **创建日期**：2027-01-01
> - **基准提交**：`3595553`（干净工作区基线，可直接按 Step 1 起顺序实施）
> - **关联背景文档**：`doc/LAYER_RESTRUCTURE_PLAN.md`、`doc/SELECTION_SET_PLAN.md`、`doc/COMMAND_DISPATCH_REFACTOR_PLAN.md`、`doc/RENDER_PLAN.md`、`doc/UNDO_REFACTOR_PLAN.md`
> - **状态**：已完成 Step 1–7（核心重构与外部 C ABI 插件事件投影全部完成）

---

## 0. 给后续 AI 会话的阅读与执行约定

**读完本节再动代码。** 每次启动一个新的 AI 会话来执行本方案中的某一步时，该会话**没有任何历史对话记忆**。开工前请完整阅读本文档：

- **第 1 节**：现状全景盘点与 6 个根因问题（P1–P6）；
- **第 2 节**：已定稿架构决策（D1–D10）——均已确认，直接执行，**切勿推翻或反问**；
- **第 3 节**：目标架构图、完整事件目录与核心接口蓝图；
- **第 4 节**：易踩坑清单；
- **第 5 节**：当前要执行的对应步骤（Step N）；
- **第 7 节**：前序步骤的执行记录（核对偏差与实际代码位置）；
- 仓库根目录 `AGENTS.md`（构建、测试、安装、编码规范与分层护栏）。

**严格执行规则：**

1. **只做当前指定的一步（Step N）**：不要越步实现后续步骤，确保每一步都是独立可编译、可过全量测试、可回退的完整提交。
2. **开工前核对基线**：先读第 7 节“执行记录”，并用 `git status` / `git log -n 5` 确认当前代码状态。若前序步骤已改动部分行号，以实际源码为准。
3. **仓库架构与分层红线（`AGENTS.md` + `tools/check_layering.py`）**：
   - 库层级严格单向：`YiCadBase`（`src/base/`）→ `YiCadModel`（`src/model/`）→ `YiCadRender`（`src/render/`）→ `YiCadApplication`（`src/application/`）→ `YiCadUi`（`src/ui/`）→ `YiCadExt_*`（`src/extensions/<name>/`）→ `YiCadShell`（`src/shell/`）。CMake include 路径强制下层不能包含上层，扩展不能包含 `shell/` 或其它扩展。
   - **`python tools/check_layering.py` 强制两条 CMake 管不到的规则**：
     1. `YiCAD/src/` 下**禁止任何重名头文件**（include 路径扁平）；
     2. `YiCAD/src/application/` 中 **`application/view/` 以外的文件禁止 `#include "UIView.h"`**（两者同在 `YiCadApplication` 库内，非 `view/` 代码只能通过 `ICommandHost` / `IDocumentView` / `GuiDocumentView` 访问视图）。
   - **目录即边界**：`YiCAD/CMakeLists.txt` 使用 `yicad_collect_sources(... GLOB CONFIGURE_DEPENDS)`，在既有目录下增删 `.h`/`.cpp` 会自动进入对应库，无需手工登记源码列表；但 `tests/interaction/` 新增 `.cpp` **必须**在 `tests/interaction/CMakeLists.txt` 显式登记。
4. **代码风格**：
   - UTF-8 编码（MSVC 开启 `/utf-8`），4 空格缩进，命名空间/类/函数大括号独占一行。
   - 新增或修改的注释使用**中文 Doxygen 风格**（如 `/// @brief ...`、`/// @param ...`、`/// @return ...`）。
   - 遵循既有命名规范：`m_` 成员前缀、`Dm*` / `Gs*` / `UI*` / `I*` 等子系统前缀；`application/` 机制类沿用 DS 无前缀 PascalCase（如 `AppEventBus`、`SelectionSet`、`CommandDispatcher`、`DocumentLifecycleCoordinator`、`UiRefreshScheduler`）。
5. **每步完成后的必做验证**：
   - 构建：`cmake --build --preset Release`（如环境存在 Debug 预设且已配置，可一并验证）
   - 分层检查：`python tools/check_layering.py`
   - 单元测试：`ctest --test-dir build/Release -C Release --output-on-failure`
   - 若增改用户可见的 `tr()` / `QCoreApplication::translate()` 字符串：运行 `cmake --build --preset Release --target update_translations` 并补齐 `YiCAD/ts/YiCAD_zh_cn.ts` 或对应扩展 `ts/*.ts` 译文。
   - 最终收尾或需实机走查时运行 `cmake --install build/Release --config Release`；**切勿直接运行未 install 的 `build/Release/bin/YiCAD.exe`**（缺少 shader 会导致画布空白）。
6. **进度维护**：每完成并验证一步，必须同步更新本文档顶部“状态”、第 5 节对应步骤的勾选框 `[x]` 及第 7 节“执行记录”表格。

---

## 1. 背景、现状全景与根因诊断（基于 `3595553` 实测）

### 1.1 现状全景盘点

YiCAD 的事件/通知机制目前分散在四层中，处于“从早期 Qt 信号 + 全局主窗口硬调，向现代 CAD 分层事件架构重构了一半”的过渡态：

| 层 | 组件 / 文件 | 现状职责与实现 | 主要消费方 |
| :--- | :--- | :--- | :--- |
| **Model** | `DmDocumentListener`（`YiCAD/src/model/document/DmDocumentListener.h`） | 5 个纯 C++ 回调：`documentModified()`、`entitiesChanged(const DmChangeSet&)`、`redrawRequested()`、`historyChanged()`、`activeSpaceChanged(DmBlock*)`；经 `DmDocument::addListener/removeListener` 注册 | `GsModel`、`GuiDocumentView`、`SelectionSet`、`UITabDrawWidget.cpp` 内 `TabDocumentHistoryBridge` |
| **Model** | `DmChangeSet` & `DmChangeTracker`（`YiCAD/src/model/document/DmChangeSet.h/.cpp`） | 事务提交/撤销/重做/回滚/读盘结束后打包变更；仅含 `entities`（不区分 Added/Modified/Erased/UnErased）、`destroyedEntities`、`blocks`、`destroyedBlocks`、4 张符号表布尔脏位、`variablesChanged`、`activePenChanged`、`fullRebuild` | `GsModel::entitiesChanged()`、`TabDocumentHistoryBridge::entitiesChanged()` |
| **Model** | `DmDependencyPropagator`（`YiCAD/src/model/document/DmDependencyPropagator.h`） | 事务内传播 `TextStyle` / `DimStyle` / `Block` 拓扑依赖 | `DmUndoManager` 回调 |
| **Model（僵尸）** | `DmObserver.h`、`DmBlockTableListener.h`、`DM::ObserverType`（`Datamodel.h:447-451`） | 无实际订阅者或派发入口；`DmEntity`（`DmEntity.h:35,276-280,324`，`DmEntity.cpp:815-850`）保留 `m_observerList`/`setObserver`/`getObserver`/`clearObserver`/`notify`；`DmBlockReference.cpp:221-235,296,362` 保留无效 observer 搬运代码 | 无（全仓零外部订阅） |
| **Render** | `IDocumentView::emitSelectedChanged()`（`IDocumentView.h:149`）、`GuiDocumentView::emitSelectedChanged()` / `selectedChanged()`（`GuiDocumentView.h:133,419`，`GuiDocumentView.cpp:254-256`） | 手动触发的画布选区变更信号；`GuiDocumentView` 另有 `relative_zero_changed`、`xbutton1_released`、`viewChanged` | `UITabDrawWidget.cpp:663-666` 转发至 `AppEventBus` 并直连 `ApplicationWindow::updateLayerTable()` |
| **Application** | `AppEventBus`（`YiCAD/src/application/framework/AppEventBus.h/.cpp`） | 同步强类型总线（UI 主线程），手写 4 个 `std::vector`：`ActiveDocumentChangedEvent`、`SelectionChangedEvent`、`DocumentHistoryChangedEvent`、`DocumentClosingEvent`；返回裸 `EventSubscriptionId`（`uint64_t`） | `IExtensionContext` / `ExtensionManager`、`ApplicationWindow`、`UICommandBinder`、`TextExtension` |
| **Application** | `IExtensionContext`（`IExtensionContext.h:131-150`）& `ExtensionManager`（`ExtensionManager.cpp:120-157`） | 包装上述 4 类订阅，并在 `Shutdown()` 后按 `m_subscriptions` 自动退订 | `TextExtension`（目前唯一使用事件总线的扩展） |
| **Application** | `SelectionSet`（`SelectionSet.h/.cpp`） | 继承 `DmDocumentListener`，按 `DmId` 保存选区，发出 Qt 信号 `changed()`（**无原因参数、不判内容是否真变**） | 仅 `UIView.cpp:124-129` 连接它用于 `specifySelectChanged()` + `redraw()` |
| **Application** | `HighlightSet` / `HiddenSet`（`HighlightSet.h`、`HiddenSet.h`） | 视图级临时高亮/隐藏集，发出 `changed()` | `UIView` |
| **Application** | `ExclusiveCommandBus`（`ExclusiveCommandBus.h/.cpp`） | 局部 Qt 信号 `commandStarting()`、`commandFinished()`（无命令 ID、无结束原因/结果） | `UIView`（让位/恢复空闲工具） |
| **Application** | `CommandDispatcher`（`CommandDispatcher.h/.cpp`） | 全局命令路由器，发出 `commandDispatched(commandId, status)`、`commandStatesChanged()` | `UICommandBinder` |
| **Application** | `DraftingSettings`（`DraftingSettings.h`） | 捕捉/正交/方向约束真值，发出 `snapModeChanged(mode)` | `ApplicationWindow`、`UICommandBinder` |
| **Application** | `IDocumentManager`（`IDocumentManager.h`） | 打开图纸的只读查询与用户级文件操作接口；由 `shell/ApplicationWindow.cpp:173` 的 `ApplicationWindowDocumentManager` 委托给 `UITabDrawWidget` 实现，自身无事件职责 | 扩展、命令分发器、`UILineTypeBox`、`DocumentFileService` |
| **Shell** | `UITabDrawWidget`（`UITabDrawWidget.h/.cpp`） | 既是标签页控件，又是全部 4 类 `AppEventBus` 事件的唯一发布者；内置 `TabDocumentHistoryBridge`（`:75-161`）；仍保留旧信号 `tabChangeSignals()`（`UITabDrawWidget.h:122`）和 `documentAboutToClose(DmDocument*)`（`:124`） | `ApplicationWindow`、`HostApi::rollbackImportsForDocument`（`ApplicationWindow.cpp:552-559`） |
| **Shell** | `ApplicationWindow`（`ApplicationWindow.h/.cpp`） | 手动维护 `m_selectionChangedSub`、`m_activeDocumentChangedSub`；暴露 `updateUndoRedo()` / `updateLayerTable()` / `updateCurrentPenWidget()` 供 `TabDocumentHistoryBridge` 经全局单例反调 | 壳层自身 |
| **Shell** | `UICommandBinder`（`UICommandBinder.h/.cpp`） | 手动维护 `m_activeDocumentChangedSub`、`m_historyChangedSub`，在析构函数中手工 `unsubscribe` | Ribbon / 工具栏按钮与 `QAction` |
| **Plugin ABI** | `YiCadPluginAbi.h` | 仅涵盖命令、文件导入/导出与自定义实体回调，尚未向外部动态库插件暴露事件订阅 | 外部 C ABI 插件 |

### 1.2 对比常规工业级 CAD 的 6 个结构性问题（P1–P6）

| 编号 | 问题 | 实测代码证据（`3595553`） | 架构后果 |
| :--- | :--- | :--- | :--- |
| **P1** | **选区事件真源分裂与语义倒置**：渲染走 `SelectionSet::changed()`，业务与 UI 却靠手调画布 `GuiDocumentView::emitSelectedChanged()` 经 `UITabDrawWidget` 转发总线，并夹杂大量直接调 `HOSTUISERVICE->updateSelectionWidget(...)` | `emitSelectedChanged()` 全仓 4 处调用：`SelectTool.cpp:197`、`ModifyEntityCommand.cpp:112`、`ModifyMTextCommand.cpp:128`、`ApplicationWindow.cpp:904`。业务/工具/命令/槽函数直调 `HOSTUISERVICE->updateSelectionWidget(...)` 共 19 处：`CoreCommands.cpp:67`、`EditTool.cpp:285`、`SelectTool.cpp:179,193`、`EditCopyCommand.cpp:139`、`EditPasteCommand.cpp:122`、`ModifyBevelCommand.cpp:301`、`ModifyCopyCommand.cpp:277`、`ModifyCutCommands.cpp:196`、`ModifyDeleteCommand.cpp:63`、`ModifyMirrorCommand.cpp:271`、`ModifyMoveCommand.cpp:205`、`ModifyRotateCommand.cpp:206`、`ModifyRoundCommand.cpp:284`、`ModifyScaleCommand.cpp:223`、`ModifySingleOffsetCommand.cpp:80`、`PolylineEditCommands.cpp:253,671`、`ApplicationWindow.cpp:905`（另 2 处为 `ApplicationWindow.cpp:441,449` 的总线订阅回调） | ① 语义倒置（Application 状态挂在 Render 画布上）；② 静默漏发：`selectAll()`、`clear()`、删除实体、Undo/Redo、退出块编辑触发 `SelectionSet` 自动清理时，`AppEventBus::SelectionChangedEvent` **完全不会触发**；③ 命令与工具层处处硬编码状态栏刷新 |
| **P2** | **文档生命周期由壳层 UI 反向发布且事件残缺**：`UITabDrawWidget` 既管 UI 又发领域事件；有 `DocumentClosing`，缺 `Created`/`Opened`/`Saving`/`Saved`/`Closed`；`slotFileOpen(fileName)` 先建窗口并触发切页，读盘失败再 `closeTab` 回滚 | `UITabDrawWidget.cpp:663-674, 990-1017, 1231-1274`、`UITabDrawWidget.h:122-124` | 无头/单测路径无法复用生命周期事件；打开损坏文件容易产生“先创建/切换再关闭”的虚假事件抖动；缺乏保存前可拦截（vetoable）钩子 |
| **P3** | **新旧机制混写，破坏单向数据流**：`TabDocumentHistoryBridge` 同一回调内一半走 `AppEventBus`，一半取全局单例 `ApplicationWindow::getAppWindow()` 直调主窗口刷新槽；`UITabDrawWidget` 同时保留 `tabChangeSignals`、`documentAboutToClose` 和 `AppEventBus` | `UITabDrawWidget.cpp:115-154, 608, 666, 1426`、`ApplicationWindow.cpp:497, 552-559` | 壳层与事件总线双轨并行，谁驱动 UI 刷新没有统一规则，无法在测试中隔离 |
| **P4** | **核心域事件未进入扩展总线**：跨文档实体/符号表变更、命令生命周期（含结束结果）、草图环境设置变更均未进入 `AppEventBus` | `ExclusiveCommandBus.h:141-147`、`CommandDispatcher.h:106-112`、`DraftingSettings.h:80-83`、`IExtensionContext.h:131-150` | 扩展若想监听实体/图层变化必须自己跟踪文档切换与关闭并手动挂/摘 `DmDocumentListener`，极易遗漏注销导致悬空指针 |
| **P5** | **Model 层残留僵尸接口 + `DmChangeSet` 语义不足 + 通知重入风险**：`DmObserver` / `DmBlockTableListener` 仍在仓库干扰认知；`DmChangeSet` 不区分增/删/改/恢复；`DmDocument` 三个通知函数未拷贝监听者快照 | `DmObserver.h`、`DmBlockTableListener.h`、`Datamodel.h:447-451`、`DmEntity.cpp:815-850`、`DmBlockReference.cpp:221-235,296,362`、`DmDocument.cpp:328-361`（对比 `:363-379` 已拷贝快照） | 新贡献者/AI 易误用废弃接口；监听者无法直接判断实体是新增还是修改；回调内注销自身可能引发迭代器失效（UB） |
| **P6** | **缺乏 RAII 订阅句柄、载荷绑定单视图、无 UI 合并刷新**：各订阅方手动保存/释放 `EventSubscriptionId`；文档级事件强塞 `{document, view, selection, host}`；复杂操作会反复同步重建图层下拉框、画笔栏与 Ribbon 状态 | `AppEventBus.h:40-64`、`ApplicationWindow.h:372-373`、`UICommandBinder.cpp:50-72`、`ApplicationWindow.cpp:986-1096` | 易漏退订或反向析构悬空；妨碍多视口演进；高频批量改动引发重复 UI 重绘 |

---

## 2. 已定稿架构决策（Locked-In Decisions）

以下决策已确定，后续执行会话**直接按此落地，不得推翻或反复反问用户**：

| 编号 | 决策主题 | 已定稿方案 | 关键理由与落地约束 |
| :--- | :--- | :--- | :--- |
| **D1** | 整体拓扑 | **保持三域分层，不强行揉成单一大总线** | 对齐工业级 CAD（ObjectARX `AcDb` / `AcApDocManager` / `AcEd`）：① Model 域（单文档、纯 C++、批量 `DmChangeSet`）；② Application / DocumentLifecycle 域（文档生命周期 + 跨文档变更聚合）；③ Editor / Session 域（选区、命令、草图环境）。 |
| **D2** | 单一真源铁律 | **每类事件只允许有一个权威发布源** | 文档数据/历史/编辑空间 → `DmDocument`；选区 → `SelectionSet`；文档生命周期与跨文档聚合 → `DocumentLifecycleCoordinator`；命令启停 → `CommandDispatcher` + `ExclusiveCommandBus`；草图设置 → `DraftingSettings`。禁止 UI 壳层充当领域事件源。 |
| **D3** | Model 层增强与净化 | **保留批量 `DmChangeSet`，补充 `DmEntityChangeFlags`，修复快照安全，删除僵尸接口** | 实体变更增加 `Added / Modified / Erased / UnErased` 位掩码（仍保留 `destroyedEntities` 仅作地址键），完全兼容 `GsModel` 增量渲染；`DmDocument` 全部通知循环统一先拷贝快照；彻底删除 `DmObserver`、`DmBlockTableListener`、`DM::ObserverType`、`DmEntity::m_observerList`/`notify()` 及 `DmBlockReference` 中的无效 observer 搬运代码。 |
| **D4** | `AppEventBus` 基础设施 | **泛型订阅表 + 存活令牌保护的 RAII `ScopedEventSubscription` + 可否决派发** | `AppEventBus` 内部持有 `std::shared_ptr<bool> m_alive`；`ScopedEventSubscription` 持有 `std::weak_ptr<bool>` 与退订回调，移动语义支持、析构自动退订，免疫任何对象析构顺序反转导致的悬空写；新增 `publishVetoable<Event>()` 供保存前等前置钩子使用；保留快照派发与活表校验以保证回调重入安全。 |
| **D5** | 选区事件单一真源 | **完全收拢到 `SelectionSet` + `SelectionChangeReason`，移除 `emitSelectedChanged()`** | 删除 `IDocumentView::emitSelectedChanged()`、`GuiDocumentView::emitSelectedChanged()`、`GuiDocumentView::selectedChanged()`；`SelectionSet` 仅在 `m_ids` 集合真正变化时发 `changed(SelectionChangeReason)`，并提供 `BatchGuard` 合并批量操作；`TextExtension` 仅在 `reason == UserIdle && !bus->hasActiveCommand()` 时弹出多行文字面板；删除全仓业务/工具/命令/槽函数内散落的 19 处 `HOSTUISERVICE->updateSelectionWidget(...)`，统一由 `ApplicationWindow` 订阅 `SelectionChangedEvent` 与 `ActiveDocumentChangedEvent` 驱动。 |
| **D6** | 对称文档生命周期 | **补齐 Created / Opened / ActiveDocumentChanged / Saving(vetoable) / Saved / Closing / Closed** | 新建发 `DocumentCreatedEvent`；打开仅在 `fileService().open()` 成功后发 `DocumentOpenedEvent`（**失败时静默回收，零虚假事件**）；保存前发可否决 `DocumentSavingEvent`（携带 `isAutoSave`），成功后发 `DocumentSavedEvent`；销毁前发 `DocumentClosingEvent`（此时文档仍有效，供 `HostApi::rollbackImportsForDocument` 等清理非拥有句柄）；销毁后发 `DocumentClosedEvent`（携带地址键，严禁解引用）。 |
| **D7** | 跨文档变更聚合 | **新增 `DocumentLifecycleCoordinator` 统一桥接所有打开文档** | 置于 `YiCAD/src/application/framework/`（零 `QWidget`、零 `UIView.h`）。每份 `AppDocument` 注册时由协调器挂载唯一内部 `DmDocumentListener` 与 `SelectionSet` 监听，自动转发 `DocumentChangedEvent`、`DocumentHistoryChangedEvent`、`ActiveSpaceChangedEvent`、`SelectionChangedEvent` 至 `AppEventBus`，注销/关闭时自动摘除。彻底移除 `TabDocumentHistoryBridge`、`UITabDrawWidget::tabChangeSignals`、`UITabDrawWidget::documentAboutToClose` 及 `ApplicationWindow::getAppWindow()` 反向硬调。 |
| **D8** | 同步 vs 合并派发分级 | **数据/渲染/交互走同步，高频 UI 刷新走 `UiRefreshScheduler` 帧末合并** | 新增 `YiCAD/src/application/framework/UiRefreshScheduler.h/.cpp`（仅依赖 `QtCore` 的 `QTimer::singleShot(0)`、脏位掩码、`flushNow()` 供单测确定性校验）。`ApplicationWindow`（图层表、画笔栏、Undo/Redo、选区计数）和 `UICommandBinder::refreshAll()` 均通过调度器合并，避免单条复杂命令/事务内重复重建 UI。 |
| **D9** | 多视口载荷解耦 | **文档级事件与视图/交互级事件严格分离** | 文档级事件（`DocumentCreated` / `Opened` / `Saving` / `Saved` / `Closing` / `Closed` / `Changed` / `HistoryChanged` / `ActiveSpaceChanged`）**只带 `DmDocument*`**（及相关数据），不再强绑单一 `view`/`host`。`SelectionChangedEvent` 带 `{document, selection, reason, sourceView, sourceHost}`（`sourceView`/`sourceHost` 可空）。`ActiveDocumentChangedEvent` 带 `{previousDocument, document, activeView, activeHost, selection}`。 |
| **D10** | 外部 C ABI 插件边界 | **可选 Step 7 独立推进，不阻塞核心重构** | 进程内核心模块与 `src/extensions/` 完成 Step 1–6 后，如需向动态库插件开放事件，在 Step 7 按 ABI v5 投影设计，严禁直接把 C++ 内部结构体暴露给 C ABI。 |

---

## 3. 目标架构与核心接口设计规范

### 3.1 目标分层架构图

```mermaid
flowchart TB
    subgraph Model["Model 层 (纯 C++ / 单文档 / 零 Qt UI)"]
        DmDoc["DmDocument"]
        ChangeTracker["DmChangeTracker / DmChangeSet<br/>(Added | Modified | Erased | UnErased)"]
        DepProp["DmDependencyPropagator<br/>(事务内关联求解)"]
        DocListener["DmDocumentListener<br/>(快照安全派发)"]
        DmDoc --> ChangeTracker
        DmDoc --> DepProp
        ChangeTracker --> DocListener
    end

    subgraph Render["Render 层 (图形与画布 / 无选区业务事件源)"]
        GsModel["GsModel<br/>(增量渲染缓存)"]
        DocView["GuiDocumentView<br/>(无 emitSelectedChanged)"]
    end

    subgraph App["Application 层 (单一真源与域协调 / 零 QWidget)"]
        SelSet["SelectionSet<br/>(changed(reason) + BatchGuard)"]
        Coord["DocumentLifecycleCoordinator<br/>(生命周期与跨文档聚合)"]
        CmdDisp["CommandDispatcher<br/>(Instant 配对 + 状态变化)"]
        CmdBus["ExclusiveCommandBus<br/>(CommandFinishOutcome)"]
        Draft["DraftingSettings<br/>(草图/捕捉环境)"]
        Bus["AppEventBus<br/>(泛型 + ScopedEventSubscription + Vetoable)"]
        Sched["UiRefreshScheduler<br/>(脏位掩码 + 帧末合并)"]
        SelSet --> Coord
        Coord --> Bus
        CmdDisp --> Bus
        CmdBus --> Bus
        Draft --> Bus
        Bus --> Sched
    end

    subgraph Consumers["Extensions 与 Shell 层 (纯订阅方 / 单向数据流)"]
        Ext["IExtensionContext / 业务扩展<br/>(如 TextExtension)"]
        Win["ApplicationWindow<br/>(图层/画笔/UndoRedo/选区栏)"]
        Binder["UICommandBinder<br/>(Ribbon 与动作启用/勾选)"]
        Tabs["UITabDrawWidget<br/>(纯标签页与 MDI UI)"]
        Plugin["HostApi<br/>(订阅 DocumentClosing 回滚导入)"]
    end

    DocListener --> GsModel
    DocListener --> SelSet
    DocListener --> Coord
    SelSet -. "ISelectionSource + 直接重绘" .-> DocView
    Bus --> Ext
    Bus --> Plugin
    Sched --> Win
    Sched --> Binder
    Tabs -- "调用生命周期动作" --> Coord
    Bus --> Tabs
```

### 3.2 完整领域事件目录（14 种事件）

所有领域事件结构体定义在 `YiCAD/src/application/framework/AppEventBus.h`（或其拆分头文件 `AppEvents.h`，若拆分则保持 `AppEventBus.h` 显式 `#include "AppEvents.h"` 以维持兼容性，且注意**禁止重名头文件**）：

| # | 事件结构体 | 所属域 | 唯一发布源 | 核心字段 | 可否决 | 典型订阅方 |
| :-: | :--- | :--- | :--- | :--- | :-: | :--- |
| 1 | `DocumentCreatedEvent` | 文档生命周期 | `DocumentLifecycleCoordinator` | `DmDocument* document;` | 否 | 扩展、统计/面板 |
| 2 | `DocumentOpenedEvent` | 文档生命周期 | `DocumentLifecycleCoordinator` | `DmDocument* document; QString filePath;` | 否 | 扩展、最近文件、日志 |
| 3 | `ActiveDocumentChangedEvent` | 文档生命周期 | `DocumentLifecycleCoordinator` | `DmDocument* previousDocument; DmDocument* document; IDocumentView* activeView; ICommandHost* activeHost; SelectionSet* selection;` | 否 | `ApplicationWindow`、`UICommandBinder`、扩展 |
| 4 | `DocumentSavingEvent` | 文档生命周期 | `DocumentLifecycleCoordinator` | `DmDocument* document; QString targetPath; bool isAutoSave; bool cancelled;` | **是** | 校验/清理扩展、自动保存守护 |
| 5 | `DocumentSavedEvent` | 文档生命周期 | `DocumentLifecycleCoordinator` | `DmDocument* document; QString filePath; bool isAutoSave;` | 否 | `UITabDrawWidget`（更新标题）、扩展 |
| 6 | `DocumentClosingEvent` | 文档生命周期 | `DocumentLifecycleCoordinator` | `DmDocument* document;`（此时文档仍有效） | 否 | `HostApi`（回滚导入）、扩展清理缓存 |
| 7 | `DocumentClosedEvent` | 文档生命周期 | `DocumentLifecycleCoordinator` | `const void* documentKey;`（已销毁，严禁解引用） | 否 | 扩展回收文档键映射、日志 |
| 8 | `DocumentChangedEvent` | 文档变更聚合 | `DocumentLifecycleCoordinator` | `DmDocument* document; const DmChangeSet* changes;`（仅同步回调期间有效） | 否 | `ApplicationWindow`（图层/画笔/变量）、属性面板、扩展 |
| 9 | `DocumentHistoryChangedEvent` | 文档变更聚合 | `DocumentLifecycleCoordinator` | `DmDocument* document;` | 否 | `ApplicationWindow`（Undo/Redo）、`UICommandBinder` |
| 10 | `ActiveSpaceChangedEvent` | 文档变更聚合 | `DocumentLifecycleCoordinator` | `DmDocument* document; DmBlock* editingBlock;`（`nullptr` = 模型空间） | 否 | 块编辑 UI、扩展、属性面板 |
| 11 | `SelectionChangedEvent` | Editor / 交互 | `DocumentLifecycleCoordinator`（桥接 `SelectionSet`） | `DmDocument* document; SelectionSet* selection; SelectionChangeReason reason; IDocumentView* sourceView; ICommandHost* sourceHost;` | 否 | `ApplicationWindow`（计数/图层联动）、`TextExtension`、属性面板 |
| 12 | `CommandStartingEvent` | Editor / 命令 | `ExclusiveCommandBus` / `CommandDispatcher` | `DmDocument* document; IDocumentView* view; QString commandId; CommandKind kind;` | 否 | 动态输入、命令行、状态监控扩展 |
| 13 | `CommandEndedEvent` | Editor / 命令 | `ExclusiveCommandBus` / `CommandDispatcher` | `DmDocument* document; IDocumentView* view; QString commandId; CommandKind kind; CommandFinishOutcome outcome;` | 否 | `UICommandBinder`、命令行、宏录制/统计 |
| 14 | `DraftingSettingsChangedEvent` | Editor / 环境 | `DraftingSettings` | `SnapMode snapMode;` | 否 | `ApplicationWindow`（同步各视图默认捕捉）、`UICommandBinder` |

> **说明**：`DocumentClosingEvent` 保持不可否决（用户点击关闭时的未保存保存/取消弹窗由壳层或上游保存流程先完成，保证 `Closing → 销毁 → Closed` 严格成对发生，避免 `HostApi` 等清理方误回滚活动导入）。若未来需要“阻止关闭”，应单独引入 `DocumentCloseRequestedEvent`（vetoable），与已确认进入销毁流程的 `DocumentClosingEvent` 区分开。

### 3.3 核心接口蓝图

#### (1) `DmChangeSet.h`（Step 1）

```cpp
/// @brief 实体在本次变更集内经历的操作位掩码（允许同批次叠加，如 Added | Modified）
enum class DmEntityChangeFlag : std::uint8_t
{
    None     = 0,
    Added    = 1 << 0,  ///< 新加入实体表（含 add_direct 与 add）
    Modified = 1 << 1,  ///< 属性或几何发生修改
    Erased   = 1 << 2,  ///< 被标记为已删除（软删）
    UnErased = 1 << 3,  ///< 经撤销从已删除恢复为可见
};

inline DmEntityChangeFlag operator|(DmEntityChangeFlag a, DmEntityChangeFlag b) noexcept
{
    return static_cast<DmEntityChangeFlag>(static_cast<std::uint8_t>(a) | static_cast<std::uint8_t>(b));
}
inline DmEntityChangeFlag operator&(DmEntityChangeFlag a, DmEntityChangeFlag b) noexcept
{
    return static_cast<DmEntityChangeFlag>(static_cast<std::uint8_t>(a) & static_cast<std::uint8_t>(b));
}
inline bool hasFlag(DmEntityChangeFlag flags, DmEntityChangeFlag bit) noexcept
{
    return (flags & bit) != DmEntityChangeFlag::None;
}

/// @brief 改动过的实体与它所在的实体表
struct DmEntityChange
{
    DmEntity* entity = nullptr;
    const DmBlock* ownerBlock = nullptr;
    DmEntityChangeFlag flags = DmEntityChangeFlag::Modified;
};
```

> `DmChangeTracker::touchEntity(DmEntity* entity, const DmBlock* ownerBlock, DmEntityChangeFlag flags = DmEntityChangeFlag::Modified)` 增加带默认值的参数，已有调用点零破坏，并在 `EntityTable::add_direct` 传 `Added`、`EntityTable::setObjectErased` 传 `Erased` / `UnErased`、`startModify`/`onObjectModified`/`notifyEntityModified` 传 `Modified`。合并同一实体多次登记时按位或 `flags |= newFlags`。

#### (2) `ScopedEventSubscription` 与泛型 `AppEventBus`（Step 2）

```cpp
/// @brief RAII 事件订阅句柄；移动唯一所有权，析构或 reset() 时自动退订
/// @details 持有事件总线的 weak_ptr 存活令牌：即使总线先于订阅方销毁，
///          句柄析构也不会发生悬空指针写入。
class ScopedEventSubscription
{
public:
    ScopedEventSubscription() = default;
    ~ScopedEventSubscription() { reset(); }

    ScopedEventSubscription(const ScopedEventSubscription&) = delete;
    ScopedEventSubscription& operator=(const ScopedEventSubscription&) = delete;

    ScopedEventSubscription(ScopedEventSubscription&& other) noexcept;
    ScopedEventSubscription& operator=(ScopedEventSubscription&& other) noexcept;

    explicit operator bool() const noexcept { return isActive(); }
    bool isActive() const noexcept;
    void reset() noexcept;

private:
    friend class AppEventBus;
    std::weak_ptr<bool> m_busAlive;
    EventSubscriptionId m_id = kInvalidEventSubscriptionId;
    std::function<void(EventSubscriptionId)> m_unsubscribe;
};
```

`AppEventBus` 关键泛型接口：

```cpp
class AppEventBus
{
public:
    AppEventBus();
    ~AppEventBus();

    /// @brief 订阅任意领域事件，返回 RAII 句柄（推荐使用）
    template <typename Event>
    [[nodiscard]] ScopedEventSubscription subscribe(std::function<void(const Event&)> handler);

    /// @brief 订阅可否决事件；回调返回 false 即否决本次操作
    template <typename Event>
    [[nodiscard]] ScopedEventSubscription subscribeVetoable(std::function<bool(Event&)> handler);

    /// @brief 同步快照发布普通事件
    template <typename Event>
    void publish(const Event& event);

    /// @brief 同步快照发布可否决事件；任一回调返回 false 即中止后续派发并返回 false
    template <typename Event>
    bool publishVetoable(Event& event);

    // 保留旧 EventSubscriptionId 接口作为兼容薄包装（或待全部调用方迁移完毕后于 Step 6 清理）
};
```

#### (3) `SelectionChangeReason` 与 `SelectionSet` 批量守卫（Step 3）

```cpp
/// @brief 选区发生变化的原因，供业务订阅方区分语义
enum class SelectionChangeReason : std::uint8_t
{
    UserIdle,        ///< 空闲态点选/框选/双击等用户主动选择（允许触发多行文字属性面板等空闲态联动）
    SelectionPhase,  ///< 先选后做命令的选择阶段（严禁触发空闲态属性面板联动）
    CommandAction,   ///< 命令内部主动加选/减选/清空（如 ModifyEntity、ModifyMText、edit.kill_all）
    Programmatic,    ///< 代码批量操作或默认原因（selectAll、selectLayer、clear 等）
    DocumentSync,    ///< 文档删除/撤销清理已失效实体
    SpaceChanged,    ///< 进入或退出块编辑导致的自动清空
};
```

`SelectionSet` 新增机制：
- 内部维护 `SelectionChangeReason m_currentReason = SelectionChangeReason::Programmatic;` 与 `int m_batchDepth = 0; bool m_batchDirty = false;`。
- 每次增删改记录集合是否**实际变化**（如 `m_ids.insert(id).second`、`m_ids.erase(id) > 0`、`!m_ids.empty()`），仅在实际变化时发射 `changed(SelectionChangeReason)`。
- 提供 `ScopedSelectionReason`（RAII 暂存/恢复 `m_currentReason`）与 `BatchGuard`（RAII 合并多次调用，最外层结束且 `m_batchDirty` 时发一次 `changed(reason)`）。

#### (4) `DocumentLifecycleCoordinator`（Step 4）

放置路径：`YiCAD/src/application/framework/DocumentLifecycleCoordinator.h/.cpp`（零 `QWidget`、零 `UIView.h`）。

职责：
- 持有 `AppEventBus&` 引用；
- `registerDocument(AppDocument& appDoc, IDocumentView* view = nullptr, ICommandHost* host = nullptr)`：为该文档创建内部 `DocumentBridge`（监听 `DmDocumentListener` 的 `entitiesChanged`/`historyChanged`/`activeSpaceChanged`，以及连接 `SelectionSet::changed`），将其转为 `AppEventBus` 事件转发；
- `unregisterDocument(DmDocument* doc)`：安全摘除内部桥接并清理映射；
- 提供规范生命周期发布入口：
  - `notifyDocumentCreated(DmDocument& doc)`
  - `notifyDocumentOpened(DmDocument& doc, const QString& filePath)`
  - `notifyActiveDocumentChanged(DmDocument* doc, IDocumentView* activeView, ICommandHost* activeHost, SelectionSet* selection)`（内部记录 `m_activeDocument`，仅在发生变化时发布并携带 `previousDocument`）
  - `requestDocumentSaving(DmDocument& doc, const QString& targetPath, bool isAutoSave)` → 调 `m_eventBus.publishVetoable(DocumentSavingEvent{...})`
  - `notifyDocumentSaved(DmDocument& doc, const QString& filePath, bool isAutoSave)`
  - `notifyDocumentClosing(DmDocument& doc)`（此时文档仍有效；随后摘除该文档的内部桥接，防止析构期再产生虚假事件）
  - `notifyDocumentClosed(const void* documentKey)`（文档已释放后调用）

#### (5) `CommandFinishOutcome` 与命令生命周期（Step 5）

```cpp
/// @brief 交互命令或即时命令的结束结果
enum class CommandFinishOutcome : std::uint8_t
{
    Completed,  ///< 正常完成（提交、主动 finish、即时命令执行完成）
    Cancelled,  ///< 用户取消（Esc / edit.kill_all / CommandEndReason::Cancelled）
    Replaced,   ///< 被新命令替换
    ViewClosed, ///< 视图或文档关闭
    Failed,     ///< activate() 返回 false 或工厂失败
};
```

- `ExclusiveCommandBus`：新增 `setEventBus(AppEventBus*)`（或可选构造参数，默认 `nullptr` 不破坏单测）；在 `start()` 确定激活前发 `CommandStartingEvent`，在 `finishActive()` 停用后发 `CommandEndedEvent`（根据退出路径记录精确 `m_pendingOutcome`）。
- `CommandDispatcher`：新增可选 `AppEventBus*`；对 `CommandKind::Instant` 在 `runInstant` 前后配对发布 `CommandStartingEvent` / `CommandEndedEvent`；对 `CommandKind::Exclusive` 由 `ExclusiveCommandBus` 权威发布（避免重复发布两条）。

#### (6) `UiRefreshScheduler`（Step 6）

放置路径：`YiCAD/src/application/framework/UiRefreshScheduler.h/.cpp`（仅依赖 `<QObject>` / `<QTimer>` / `<functional>`，零 `QWidget` 依赖）。

```cpp
/// @brief 帧末 UI 合并刷新调度器：同一事件循环迭代内对同一脏位只回调一次
class UiRefreshScheduler : public QObject
{
    Q_OBJECT
public:
    explicit UiRefreshScheduler(QObject* parent = nullptr);

    /// @brief 注册某一刷新槽（以整型/枚举位掩码标识）
    /// @param bit 单个刷新位（如 1u << 0）
    /// @param callback 实际执行 UI 刷新的回调
    void registerTarget(std::uint32_t bit, std::function<void()> callback);

    /// @brief 标记一个或多个脏位，并在尚未排期时安排 QTimer::singleShot(0)
    void markDirty(std::uint32_t bits);

    /// @brief 立即同步冲刷所有脏位（切页完成、单测确定性断言用）
    void flushNow();

    /// @brief 当前是否有待冲刷的脏位
    bool hasPending() const noexcept { return m_dirtyBits != 0; }

private:
    std::uint32_t m_dirtyBits = 0;
    bool m_scheduled = false;
    std::vector<std::pair<std::uint32_t, std::function<void()>>> m_targets;
};
```

---

## 4. 易踩坑清单（Pitfalls）

接手任一步骤前请务必逐条核对以下已实测风险点：

1. **`GsModel` 增量渲染兼容性**：`GsModel::entitiesChanged()`（`YiCAD/src/render/gs/GsModel.cpp:844-910`）强依赖 `destroyedEntities` **先于** `entities` 处理，且存在同一内存地址释放后复用的边界条件。Step 1 增强 `DmEntityChangeFlags` 时，**严禁改变 `destroyedEntities` 语义、`takeChanges()` 过滤顺序或 `fullRebuild` 短路逻辑**；改完必须确认 `test_render` 和 `test_render_vulkan` 全绿。
2. **既有单测锁定了选区旧路径**：以下测试直接断言了 `view.selectedChangedCount` 或 `ui.selectionUpdates`，Step 3 必须同步升级断言（改为验证 `SelectionSet::changed(reason)` 与 `AppEventBus::SelectionChangedEvent`），切勿为了保旧断言保留死代码：
   - `tests/interaction/test_select_first_commands.cpp:266-267, 681`
   - `tests/interaction/test_drafting_settings_and_core_commands.cpp:308, 316`
   - `tests/interaction/test_selection_set.cpp`（断言 `changed` 次数的地方）
   - `tests/interaction/test_document_listener.cpp:113-155`
   - `tests/support/FakeDocumentView.h:34, 156`
3. **`ModifyMTextCommand::deselectAndFinish()` 重入风险**：`ModifyMTextCommand.cpp:120-129` 在调用 `finish()` 之后依赖“命令尚未从总线卸载，不会立刻再次启动属性面板”来消除选区变化重入。Step 3 移除 `emitSelectedChanged()` 后，要确保 `deselectAndFinish()` 使用 `SelectionChangeReason::CommandAction`（而 `TextExtension::onSelectionChanged` 只响应 `SelectionChangeReason::UserIdle`），从而从根源上消除自触发重入。
4. **`slotFileOpen(fileName)` 读盘失败零虚假事件**：现状 `UITabDrawWidget.cpp:990-1017` 先创建 `MDIWindow` 并调 `newTabDraw()`，再调 `w->slotFileOpen(fileName)`，失败后再调 `closeTab()`。Step 4 必须将 `DocumentLifecycleCoordinator::registerDocument()` / `notifyDocumentOpened()` 严格放在**读盘成功之后**；失败回收路径既不得发 `Opened`/`Created`/`ActiveDocumentChanged`，也不得发 `Closing`/`Closed`。
5. **析构顺序与反向引用悬空**：
   - `MDIWindow::~MDIWindow()`（`MDIWindow.cpp:54-60`）先 `delete docView` 再 `appDocument.reset()`；
   - `ApplicationWindow`（`ApplicationWindow.h:349-384`）成员按逆序析构，且 `ExtensionManager::Shutdown()` 必须在 `m_eventBus` 销毁之前完成；
   - `DocumentLifecycleCoordinator::notifyDocumentClosing()` **必须**在 `delete newTab->mdiWindow` 之前调用并立刻摘除该文档的监听桥；
   - `ScopedEventSubscription` 的 `weak_ptr<bool>` 令牌可兜底免疫析构顺序反转。
6. **`ExclusiveCommandBus::DispatchScope` 延迟结束与否决语义**：
   - `ExclusiveCommandBus::finishActive()` 可能被 `DispatchScope` 延迟到分发返回后执行，也可能在 `onEndRequested()` 中被否决。
   - **否决时绝不得发 `CommandEndedEvent`**；`CommandStartingEvent` 与 `CommandEndedEvent` 必须严格 1:1 配对（含 `activate()` 返回 `false` 的失败路径）。
7. **`DocumentChangedEvent::changes` 指针生命周期**：`DmChangeSet` 在 `DmDocument::flushChanges()` 的栈上构造（`DmDocument.cpp:343`），`DocumentChangedEvent` 携带的 `const DmChangeSet*` **仅在当次同步派发回调期间有效**。任何走 `UiRefreshScheduler` 延迟处理的订阅方必须在同步回调里把所需脏位（如 `layersChanged`、`activePenChanged`、`lineTypesChanged`）提取出来，禁止缓存 `changes` 指针。
8. **`tools/check_layering.py` 护栏**：
   - `YiCAD/src/` 下任意两个目录禁止出现同名头文件（例如若新建 `AppEvents.h`，先确认全仓无重名）；
   - `src/application/framework/` 下的 `DocumentLifecycleCoordinator` 与 `UiRefreshScheduler` **严禁 `#include "UIView.h"`** 或任何 `QWidget` 头文件。
9. **自动保存与手动保存区分**：`DocumentFileService::save(true)` 是后台自动保存，`isAutoSave = true`；`DocumentSavedEvent` 订阅方（如 `UITabDrawWidget` 更新标签页标题和去 `[*]` 标记）必须检查 `!event.isAutoSave`，避免自动保存误改用户标题状态或触发多余刷新。

---

## 5. 分阶段 AI 实施计划

```mermaid
flowchart LR
    S1["Step 1<br/>Model 层净化<br/>与 ChangeSet 语义"]
    S2["Step 2<br/>AppEventBus 泛型化<br/>与完整事件目录"]
    S3["Step 3<br/>选区事件单一真源化<br/>(消除 emitSelectedChanged)"]
    S4["Step 4<br/>文档生命周期收口<br/>与跨文档变更聚合"]
    S5["Step 5<br/>命令生命周期与<br/>草图环境事件收口"]
    S6["Step 6<br/>UiRefreshScheduler<br/>合并刷新与载荷净化"]
    S7["Step 7 (可选)<br/>外部 C ABI 插件<br/>事件投影"]

    S1 --> S2 --> S3 --> S4 --> S5 --> S6
    S6 -.-> S7
```

| 步骤 | 标题 | 核心收益 | 前置依赖 |
| :--- | :--- | :--- | :--- |
| **Step 1** | Model 层事件净化与 `DmChangeSet` 语义增强 | 删僵尸接口、修快照安全、补齐增/删/改/恢复脏位 | 无 |
| **Step 2** | `AppEventBus` 基础设施升级与完整事件目录 | 泛型总线、防悬空 RAII 句柄、可否决派发、14 种事件定型 | Step 1 |
| **Step 3** | 选区事件单一真源化 | 彻底消灭双真源与静默漏发、删 19 处散落状态栏刷新 | Step 2 |
| **Step 4** | 文档生命周期真源收口与跨文档变更聚合 | 移除 `TabDocumentHistoryBridge` 与旧信号、消除单例反调 | Step 3 |
| **Step 5** | Editor 域命令生命周期与草图环境事件收口 | 命令起止/结果与草图设置全面入总线 | Step 4 |
| **Step 6** | `UiRefreshScheduler` 合并刷新与载荷多视口净化 | 帧末合并高频 UI 刷新、去掉文档级冗余 `view`/`host`、更新文档 | Step 5 |
| **Step 7** | （可选）外部 C ABI 插件事件投影 | 在 ABI v5 中向动态库插件安全暴露只读事件 | Step 6 |

---

### Step 1：Model 层事件净化与 `DmChangeSet` 语义增强 `[x]`

- **目标**：清理 Model 层历史僵尸观察者接口，修复 `DmDocument` 通知派发重入安全，为 `DmChangeSet` 增加 `DmEntityChangeFlag`（增/删/改/恢复）语义，零行为回退。
- **前置依赖**：无。
- **文件改动清单**：
  - **删除**：
    - `YiCAD/src/model/document/DmObserver.h`
    - `YiCAD/src/model/table/DmBlockTableListener.h`
  - **修改**：
    - `YiCAD/src/base/core/Datamodel.h`：移除 `DM::ObserverType` 枚举（`:447-451`）。
    - `YiCAD/src/model/entity/DmEntity.h`（`:35, 276-280, 324`）& `DmEntity.cpp`（`:815-850`）：移除 `DmObserver.h` 包含、`m_observerList` 及 `setObserver` / `getObserver` / `clearObserver` / `notify`。
    - `YiCAD/src/model/entity/DmBlockReference.cpp`（`:221-235, 296, 362`）：删除搬运/清空 `DmObserver*` 的无效代码。
    - `YiCAD/src/model/document/DmChangeSet.h/.cpp`：新增 `DmEntityChangeFlag` 枚举及位运算辅助函数；`DmEntityChange` 增加 `flags` 字段；`DmChangeTracker::touchEntity()` 增加带默认值参数 `flags = DmEntityChangeFlag::Modified`，并在同一实体重复登记时执行按位或合并。
    - `YiCAD/src/model/table/EntityTable.cpp`：`add_direct()`（`:170`）传 `Added`；`setObjectErased()`（`:399`）按 `erased` 传 `Erased` / `UnErased`；`onObjectModified()` / `startModify()` / `notifyEntityModified()` 保持 `Modified`。
    - `YiCAD/src/model/document/DmDocument.cpp`（`:328-361`）：将 `notifyDocumentModified()`、`flushChanges()`、`requestRedraw()` 的遍历改为先拷贝 `const auto listeners = m_listeners;`（与 `notifyHistoryChanged()` / `notifyActiveSpaceChanged()` 一致）。
    - `tests/interaction/test_change_set.cpp`：补齐 `Added` / `Modified` / `Erased` / `UnErased` 位掩码及同批叠加合并断言。
    - `tests/interaction/test_document_listener.cpp`：补齐通知回调内注销监听者不崩溃断言。
- **验收标准**：
  - 全仓搜索 `DmObserver`、`DmBlockTableListener`、`ObserverType`、`m_observerList` 零残留。
  - `cmake --build --preset Release`、`python tools/check_layering.py`、`ctest --test-dir build/Release -C Release --output-on-failure`（特别关注 `test_render`、`test_render_vulkan`、`test_interaction`）全绿。

---

### Step 2：`AppEventBus` 基础设施升级与完整事件目录 `[x]`

- **目标**：在不改变既有业务发布路径的前提下，把 `AppEventBus` 升级为带存活令牌保护 RAII 句柄的泛型总线，支持 `publishVetoable`，并定型第 3.2 节全部 14 种领域事件结构体；平滑升级 `IExtensionContext` / `ExtensionManager` 保留向后兼容。
- **前置依赖**：Step 1。
- **文件改动清单**：
  - **修改**：
    - `YiCAD/src/application/framework/AppEventBus.h/.cpp`：
      - 新增 `ScopedEventSubscription`（`weak_ptr<bool>` 存活令牌 + 移动语义 + 自动退订）；
      - 将 4 个手写 `std::vector` 重构为基于 `std::type_index` 的类型擦除频道表（保持快照拷贝 + 活表存在校验语义，保证重入新增/退订安全）；
      - 提供泛型 `subscribe<Event>()`、`subscribeVetoable<Event>()`、`publish<Event>()`、`publishVetoable<Event>()`；
      - 补齐第 3.2 节全部 14 种事件结构体（`SelectionChangeReason`、`CommandFinishOutcome` 可先定义或前置包含，确保 `YiCadApplication` 层编译自洽；**过渡期保留 `ActiveDocumentChangedEvent`、`SelectionChangedEvent`、`DocumentHistoryChangedEvent` 的旧字段或提供默认兼容构造，待 Step 3–6 逐一清理**）；
      - 保留原有 4 个 `subscribeXxx()` 函数作为过渡期薄包装（内部转发至泛型表），确保 Step 2 范围可控。
    - `YiCAD/src/application/framework/IExtensionContext.h` & `ExtensionManager.cpp`：
      - 将内部自动退订表改为存储 `std::vector<ScopedEventSubscription>`；
      - 新增扩展侧便捷订阅入口：`onDocumentCreated`、`onDocumentOpened`、`onDocumentSaved`、`onDocumentClosed`、`onDocumentChanged`、`onActiveSpaceChanged`、`onCommandStarting`、`onCommandEnded`（全部在扩展 `Shutdown()` 时自动退订）；
      - 保留原有 `onActiveDocumentChanged`、`onSelectionChanged`、`onDocumentHistoryChanged`、`onDocumentClosing`。
    - `tests/interaction/test_app_event_bus.cpp`：补充泛型事件、RAII `ScopedEventSubscription` 移动/析构/总线先销毁安全、`publishVetoable` 短路否决语义、新增扩展订阅自动退订用例。
- **验收标准**：
  - 若总线先于 `ScopedEventSubscription` 销毁，句柄析构无崩溃、无 ASAN/堆破坏；
  - `publishVetoable` 在任一订阅者返回 `false` 时立即停止后续派发并返回 `false`；
  - `cmake --build --preset Release`、`python tools/check_layering.py`、`ctest --test-dir build/Release -C Release --output-on-failure` 全绿。

---

### Step 3：选区事件单一真源化（消除 `emitSelectedChanged`） `[x]`

- **目标**：彻底终结选区事件双真源与静默漏发问题。所有选区变更统一由 `SelectionSet::changed(SelectionChangeReason)` 驱动，移除 Render 层的 `emitSelectedChanged()` / `selectedChanged()` 以及全仓散落的 19 处 `HOSTUISERVICE->updateSelectionWidget(...)` 直调。
- **前置依赖**：Step 2。
- **文件改动清单**：
  - **修改**：
    - `YiCAD/src/application/SelectionSet.h/.cpp`：
      - 新增 `SelectionChangeReason` 枚举、`BatchGuard`、`ScopedSelectionReason`；
      - 信号签名升级为 `void changed(SelectionChangeReason reason);`（**精确去噪**：`add`/`remove`/`toggle`/`clear`/`selectWindow`/`selectLayer`/`selectAll` 仅在 `m_ids` 内容真正发生改变时才发射）；
      - `documentModified()` 清理失效实体时使用 `SelectionChangeReason::DocumentSync`；
      - `activeSpaceChanged()` 清空时使用 `SelectionChangeReason::SpaceChanged`（仅原非空时发射）。
    - `YiCAD/src/application/SelectTool.h/.cpp`：
      - 删除 `m_docView->emitSelectedChanged()`（`:197`）与 `HOSTUISERVICE->updateSelectionWidget(...)`（`:179, 193`）；
      - 在用户点选/框选处使用 `ScopedSelectionReason`：空闲态标为 `UserIdle`，选择阶段标为 `SelectionPhase`。
    - `YiCAD/src/application/EditTool.cpp`：删除 `:285` 处 `updateSelectionWidget`。
    - `YiCAD/src/application/CoreCommands.cpp`：`:67` 处 `edit.kill_all` 中用 `CommandAction` 调 `ctx.selection->clear()`，删除 `updateSelectionWidget`。
    - `YiCAD/src/application/view/UIView.cpp`（`:124-129`）：适配 `SelectionSet::changed(SelectionChangeReason)` 签名（仍只触发 `specifySelectChanged()` + `redraw()`）。
    - `YiCAD/src/render/view/IDocumentView.h`（`:149`）& `GuiDocumentView.h/.cpp`（`:133, 419` / `:254-256`）：删除 `emitSelectedChanged()` 与 `selectedChanged()`。
    - `YiCAD/src/shell/UITabDrawWidget.cpp`（`:663-666`）：过渡期暂将 `SelectionSet::changed`（取代 `GuiDocumentView::selectedChanged`）桥接到 `AppEventBus::SelectionChangedEvent` 与 `ApplicationWindow::updateLayerTable()`（Step 4 再移入 `DocumentLifecycleCoordinator`）。
    - `YiCAD/src/shell/ApplicationWindow.cpp`：
      - `:904-905` `slotKillAllActions()` 删除 `emitSelectedChanged()` 与 `updateSelectionWidget()`，改为 `ScopedSelectionReason(CommandAction)` 调 `clear()`；
      - 在 `m_selectionChangedSub` 回调中同时更新状态栏选区计数与图层下拉框（配合 `event.document == getDocument()` 判断）。
    - `YiCAD/src/extensions/text/TextExtension.cpp`（`:62-99`）：`onSelectionChanged` 增加守卫 `if (event.reason != SelectionChangeReason::UserIdle) return;`。
    - `YiCAD/src/extensions/text/commands/ModifyMTextCommand.cpp`（`:120-129`）：使用 `ScopedSelectionReason(CommandAction)` 移除文字，删除 `view()->emitSelectedChanged()`。
    - `YiCAD/src/extensions/modify/commands/ModifyEntityCommand.cpp`（`:112`）：使用 `ScopedSelectionReason(CommandAction)` 选中实体，删除 `view()->emitSelectedChanged()`。
    - **清理剩余散落 `HOSTUISERVICE->updateSelectionWidget(...)` 直调**（共 14 处扩展文件位置）：
      - `YiCAD/src/extensions/edit/commands/EditCopyCommand.cpp:139`
      - `YiCAD/src/extensions/edit/commands/EditPasteCommand.cpp:122`
      - `YiCAD/src/extensions/modify/commands/ModifyBevelCommand.cpp:301`
      - `YiCAD/src/extensions/modify/commands/ModifyCopyCommand.cpp:277`
      - `YiCAD/src/extensions/modify/commands/ModifyCutCommands.cpp:196`
      - `YiCAD/src/extensions/modify/commands/ModifyDeleteCommand.cpp:63`
      - `YiCAD/src/extensions/modify/commands/ModifyMirrorCommand.cpp:271`
      - `YiCAD/src/extensions/modify/commands/ModifyMoveCommand.cpp:205`
      - `YiCAD/src/extensions/modify/commands/ModifyRotateCommand.cpp:206`
      - `YiCAD/src/extensions/modify/commands/ModifyRoundCommand.cpp:284`
      - `YiCAD/src/extensions/modify/commands/ModifyScaleCommand.cpp:223`
      - `YiCAD/src/extensions/modify/commands/ModifySingleOffsetCommand.cpp:80`
      - `YiCAD/src/extensions/modify/commands/PolylineEditCommands.cpp:253, 671`
    - **测试更新**：
      - `tests/support/FakeDocumentView.h`：删除 `selectedChangedCount` 与 `emitSelectedChanged()`。
      - `tests/interaction/test_selection_set.cpp`：验证各操作发射正确 `SelectionChangeReason`、无实质变化时不重复发射、`BatchGuard` 合并为一次。
      - `tests/interaction/test_document_listener.cpp`：适配新信号签名。
      - `tests/interaction/test_select_first_commands.cpp`（`:266-267, 681`）：改为验证 `SelectionPhase` 理由及无 `UserIdle` 误触发。
      - `tests/interaction/test_drafting_settings_and_core_commands.cpp`（`:308, 316`）：改为验证 `SelectionSet::changed(CommandAction)` 触发次数。
      - `tests/interaction/test_app_event_bus.cpp`：验证 `TextExtension::onSelectionChanged` 仅响应 `SelectionChangeReason::UserIdle`（忽略 `SelectionPhase` / `CommandAction` / `DocumentSync`）。
- **验收标准**：
  - 全仓搜索 `emitSelectedChanged` 和 `selectedChanged(` 零残留；
  - `HOSTUISERVICE->updateSelectionWidget` 仅在 `ApplicationWindow` 事件总线订阅回调中出现（以及 `IHostUiService`/`HostUiServiceAdapter`/`UIHostUiService` 接口定义与测试记录器内）；
  - 构建、`check_layering.py`、`ctest` 全绿。

---

### Step 4：文档生命周期真源收口与跨文档变更聚合 `[x]`

- **目标**：引入 `DocumentLifecycleCoordinator`，接管全部打开文档的生命周期事件与跨文档变更聚合；剥离 `UITabDrawWidget` 的领域事件发布职责与 `TabDocumentHistoryBridge`；彻底移除 `UITabDrawWidget::tabChangeSignals`、`documentAboutToClose` 和 `ApplicationWindow::getAppWindow()` 反向硬调。
- **前置依赖**：Step 3。
- **文件改动清单**：
  - **新增**：
    - `YiCAD/src/application/framework/DocumentLifecycleCoordinator.h/.cpp`
    - `tests/interaction/test_document_lifecycle_events.cpp`（**必须在 `tests/interaction/CMakeLists.txt` 中登记**）
  - **修改**：
    - `YiCAD/src/application/AppDocument.h/.cpp` / `YiCAD/src/application/DocumentFileService.h/.cpp`：
      - `DocumentFileService::save()` / `saveAs()` 接入可选保存前/保存后回调（或通过 `DocumentLifecycleCoordinator` 协调）：手动/自动保存前触发可否决 `DocumentSavingEvent`，成功后触发 `DocumentSavedEvent`（准确传递 `isAutoSave`）。
    - `YiCAD/src/shell/ApplicationWindow.h/.cpp`：
      - 创建 `std::unique_ptr<DocumentLifecycleCoordinator> m_documentLifecycle;`（声明顺序晚于 `m_eventBus`、早于选项卡与扩展宿主）；
      - 将所有 `m_selectionChangedSub`、`m_activeDocumentChangedSub` 升级为 `ScopedEventSubscription`；
      - 订阅 `DocumentChangedEvent`（刷新图层表/画笔栏）、`DocumentHistoryChangedEvent`（刷新 Undo/Redo）、`DocumentClosingEvent`（替代原 `documentAboutToClose` 调用 `m_pluginHostApi->rollbackImportsForDocument(event.document)`）、`ActiveDocumentChangedEvent`（替代原 `tabChangeSignals` 驱动 `slotsTabChangeEvent()`）；
      - 删除 `connect(m_pTabDrawWidget, SIGNAL(tabChangeSignals()), ...)`（`:497`）与 `connect(m_pTabDrawWidget, &UITabDrawWidget::documentAboutToClose, ...)`（`:552`）。
    - `YiCAD/src/shell/UITabDrawWidget.h/.cpp`：
      - **删除** `TabDocumentHistoryBridge` 类（`:75-161`）、`tabChangeSignals()`（`:122`）、`documentAboutToClose`（`:124`）及 `m_eventBus` 直引用；改为注入 `DocumentLifecycleCoordinator&`；
      - `slotFileNew()`：创建完 `MDIWindow` 后调 `registerDocument()` → `notifyDocumentCreated()` → `notifyActiveDocumentChanged()`；
      - `slotFileOpen(fileName)`：**先执行读盘**，读盘成功后再调 `registerDocument()` → `notifyDocumentOpened()` → `notifyActiveDocumentChanged()`；**读盘失败直接静默销毁窗口，零虚假事件**；
      - `slotFileSave()` / `doSave()`：保存前经 `requestDocumentSaving()` 支持否决，成功后 `notifyDocumentSaved()`；
      - `closeTab()`：销毁 `MDIWindow` 前调 `notifyDocumentClosing()`（同时摘除桥接），`delete newTab->mdiWindow` 后调 `notifyDocumentClosed(docPtr)`；
      - `UITabDrawWidget` 订阅 `DocumentSavedEvent`（仅当 `!event.isAutoSave`）刷新选项卡标题与窗口标题。
    - `tests/interaction/CMakeLists.txt`：登记 `test_document_lifecycle_events.cpp`。
- **验收标准**：
  - 全仓搜索 `TabDocumentHistoryBridge`、`tabChangeSignals`、`documentAboutToClose` 零残留；
  - `UITabDrawWidget.cpp` 中零 `ApplicationWindow::getAppWindow()` 反向调用；
  - 新增 `test_document_lifecycle_events.cpp` 覆盖：新建、打开成功、打开失败零虚假事件、切页（含 `previousDocument`）、保存否决/成功/自动保存、关闭前/关闭后严格成对、多文档下非活动文档变更聚合转发且关闭后无悬空监听；
  - 构建、`check_layering.py`、`ctest` 全绿。

---

### Step 5：Editor 域命令生命周期与草图环境事件收口 `[x]`

- **目标**：让命令起止（含精确 `CommandFinishOutcome`）与草图捕捉设置变化全部汇入 `AppEventBus`，并让 `UICommandBinder` 完全基于 RAII 句柄订阅领域事件。
- **前置依赖**：Step 4。
- **文件改动清单**：
  - **新增**：
    - `tests/interaction/test_command_lifecycle_events.cpp`（登记到 `tests/interaction/CMakeLists.txt`）
  - **修改**：
    - `YiCAD/src/application/ExclusiveCommandBus.h/.cpp`：
      - 支持可选注入 `AppEventBus*`；
      - 跟踪 `m_pendingOutcome`：主动 `requestFinish()` → `Completed`，`endCommand(Cancelled)` → `Cancelled`，`endCommand(Replaced)` → `Replaced`，`endCommand(ViewClosing)` → `ViewClosed`，`activate()` 返回 `false` → `Failed`；
      - 在 `start()` 确定激活前发布 `CommandStartingEvent`，在 `finishActive()` 停用后发布 `CommandEndedEvent`；
      - 被 `onEndRequested()` 否决时绝不发布 `CommandEndedEvent`。
    - `YiCAD/src/application/CommandDispatcher.h/.cpp`：
      - 支持可选注入 `AppEventBus*`；
      - 对 `CommandKind::Instant` 在执行前/后配对发布 `CommandStartingEvent` / `CommandEndedEvent`（`outcome = Completed`）；对 `CommandKind::Exclusive` 仅由 `ExclusiveCommandBus` 发布，避免双发。
    - `YiCAD/src/application/view/UIView.h/.cpp` / `YiCAD/src/shell/MDIWindow.h/.cpp`：将 `AppEventBus*` 透传给 `UIView` 的 `ExclusiveCommandBus`（无总线时安全为 `nullptr`）。
    - `YiCAD/src/application/DraftingSettings.h/.cpp`：支持可选注入 `AppEventBus*`，捕捉模式变化时发布 `DraftingSettingsChangedEvent`。
    - `YiCAD/src/shell/UICommandBinder.h/.cpp`：
      - 将两个裸 `EventSubscriptionId` 改为 `std::vector<ScopedEventSubscription>`；
      - 订阅 `ActiveDocumentChangedEvent`、`DocumentHistoryChangedEvent`、`CommandEndedEvent`、`DraftingSettingsChangedEvent`；
      - 析构函数无需手工退订。
    - `YiCAD/src/shell/ApplicationWindow.cpp`：构造 `m_commandDispatcher` 与 `m_draftingSettings` 时传入 `m_eventBus.get()`。
    - `tests/interaction/CMakeLists.txt`：登记 `test_command_lifecycle_events.cpp`。
- **验收标准**：
  - `test_command_lifecycle_events.cpp` 覆盖：交互命令正常结束 / Esc 取消 / 新命令替换 / 视图关闭 / 激活失败 5 种 `CommandFinishOutcome`、否决不误发 `CommandEndedEvent`、Instant 命令配对起止且不双发、`DraftingSettingsChangedEvent` 同步、`UICommandBinder` 自动退订；
  - 构建、`check_layering.py`、`ctest` 全绿。

---

### Step 6：UI 帧末合并刷新调度器与载荷多视口净化 `[x]`

- **目标**：引入 `UiRefreshScheduler` 合并高频 UI 刷新；清理文档级事件中过渡期残留的冗余 `view`/`host` 字段和 `AppEventBus` 过渡期旧接口；同步更新 `AGENTS.md` 中的事件架构说明。
- **前置依赖**：Step 5。
- **文件改动清单**：
  - **新增**：
    - `YiCAD/src/application/framework/UiRefreshScheduler.h/.cpp`
    - `tests/interaction/test_ui_refresh_scheduler.cpp`（登记到 `tests/interaction/CMakeLists.txt`）
  - **修改**：
    - `YiCAD/src/application/framework/AppEventBus.h/.cpp`：
      - 确认全部调用方已迁至 `ScopedEventSubscription` 后，清理过渡期旧 `subscribeXxx()` 裸句柄包装与 `EventSubscriptionId`（若某外部单测仍使用且需保留，需在执行记录明确说明）；
      - 文档级事件结构体（`DocumentHistoryChangedEvent` 等）确保仅含文档域字段，不绑死单一 `view`/`host`。
    - `YiCAD/src/shell/ApplicationWindow.h/.cpp`：
      - 持有 `std::unique_ptr<UiRefreshScheduler> m_uiRefresh;`；
      - 定义刷新脏位：`LayerTable`、`CurrentPen`、`UndoRedo`、`SelectionCount`、`CommandStates`；
      - 各 `AppEventBus` 回调只 `markDirty(...)`（切页时可 `flushNow()` 避免闪烁）；
      - **注意**：`DocumentChangedEvent` 回调中只读取并提取 `changes->layersChanged` / `activePenChanged` / `lineTypesChanged` 到脏位，**绝不缓存 `changes` 指针**。
    - `YiCAD/src/shell/UICommandBinder.h/.cpp`：支持通过 `UiRefreshScheduler`（可选注入）把连续的 `refreshAll()` 请求合并为单次刷新。
    - `AGENTS.md`：在架构说明段落补充 `DocumentLifecycleCoordinator`、`AppEventBus`、`UiRefreshScheduler` 及选区单一真源的简要说明。
    - `tests/interaction/CMakeLists.txt`：登记 `test_ui_refresh_scheduler.cpp`。
- **验收标准**：
  - `test_ui_refresh_scheduler.cpp` 覆盖：同一轮多次 `markDirty` 仅执行一次回调、不同脏位互不覆盖、`flushNow()` 同步清空且不重复触发；
  - 构建、`check_layering.py`、`ctest` 全绿；
  - 执行 `cmake --install build/Release --config Release` 并按第 6.2 节完成安装版双后端实机走查。

---

### Step 7（可选）：外部 C ABI 插件事件投影 `[x]`

- **目标**：仅在 Core Step 1–6 全部稳定且确有外部动态库插件订阅需求时启动。向外部 C ABI 插件安全暴露只读领域事件。
- **前置依赖**：Step 6。
- **设计约束（不破坏 ABI v4 兼容）**：
  - 以新增版本结构体（ABI v5）或独立扩展表暴露 `subscribeEvents` / `unsubscribeEvents`，不得修改既有 v4 结构体布局；
  - 仅投影稳定的只读事件子集：`DocumentOpened`、`ActiveDocumentChanged`、`DocumentClosing`、`DocumentSaved`、`SelectionChanged`、`CommandEnded`；
  - 文档句柄一律经 `HostApi::documentHandle()` 校验有效性，严禁把 `DmDocument*`、`DmChangeSet*` 或 C++ `std::string`/`QString` 裸对象暴露给插件；
  - 回调中禁止关闭文档或卸载插件（`HostApi` 侧加重入守卫并返回明确错误码）；
  - 插件卸载时 `HostApi` 自动退订该插件全部事件。
- **验收标准**：补充插件事件单测（覆盖订阅、事件到达、句柄校验、重入拦截、卸载自动退订）并全量通过 CTest。

---

## 6. 全量验收清单

### 6.1 自动化验证命令（Windows PowerShell）

```powershell
# 1. 构建 Release
cmake --build --preset Release

# 2. 分层静态护栏检查
python tools/check_layering.py

# 3. 运行全部 CTest 测试（重点核对 test_interaction、test_render、test_render_vulkan、test_geometry、test_persistence）
ctest --test-dir build/Release -C Release --output-on-failure

# 4. 如涉及 tr() / QCoreApplication::translate() 变更，刷新并补齐译文
# cmake --build --preset Release --target update_translations

# 5. 安装到可运行目录（必须 install 后再运行 YiCAD.exe）
cmake --install build/Release --config Release
```

### 6.2 安装版实机人工走查清单（OpenGL 与 Vulkan 双后端）

在 `build/Release/bin/YiCAD.exe`（分别以默认自动/Vulkan 及 `YICAD_GRAPHICS_BACKEND=gl`）逐项核对：

1. **文档生命周期**：新建多张图纸 → 切换标签页 → 打开正常 DXF/YCD → 尝试打开损坏文件（无残留空标签页、无报错崩溃）→ 修改后保存/另存为（标题 `[*]` 与标签页名正确更新）→ 触发自动保存（不改变手动标题状态）→ 关闭单张与全部图纸。
2. **选区单一真源**：
   - 空闲态点选/框选实体，状态栏选区计数与图层下拉框实时准确同步；
   - 单选多行文字正常弹出属性面板；框选进入先选后做（如总长测量）的选集阶段**不**误弹多行文字属性面板；
   - `Ctrl+A` 全选、`Esc` 取消、`Delete` 删除、`Undo` / `Redo` 后状态栏选区计数与画布高亮始终一致；
   - 多行文字属性面板删除/取消选中后不自触发重新打开。
3. **文档与符号表同步**：新增/修改/删除图层、切换当前线型/画笔颜色，图层下拉框与画笔栏正确刷新；单次复杂事务下无明显 UI 卡顿或闪烁。
4. **块编辑与命令否决**：进入块编辑（选区清空）、块内编辑保存/放弃退出、触发 `ext.block.insert` 等 `EndAll` 否决检查（否决后编辑模式继续，Undo/Redo 按钮可用态正确）。
5. **退出稳定性**：在存在打开文档、运行中命令、已加载插件的情况下关闭主窗口，进程干净退出，无析构期崩溃或悬空日志告警。

---

## 7. 执行记录

> 每完成一步，执行该步的 AI 会话必须在此表格追加/更新记录。

| 步骤 | 状态 | 提交哈希 | 实施摘要与偏差 | 验证结果 |
| :--- | :--- | :--- | :--- | :--- |
| Step 1 | 已完成 | 本提交 | 1. 删除 `DmObserver.h`、`DmBlockTableListener.h`、`DM::ObserverType`、`DmEntity` 观察者成员/接口及 `DmBlockReference::update()` 无效搬运代码；2. 为 `DmChangeSet` 新增 `DmEntityChangeFlag`（`Added`/`Modified`/`Erased`/`UnErased`）及位运算与 `hasFlag()`，`DmChangeTracker::touchEntity()` 与 `EntityTable::touch()` 透传并在同批重复登记时按位或合并，`EntityTable::add_direct`/`setObjectErased` 分别传 `Added` 与 `Erased`/`UnErased`；3. `DmDocument` 全部 5 个通知方法改为快照拷贝并校验活表存在，更新 `DmDocumentListener.h` 契约注释；4. `tests/interaction/test_change_set.cpp`、`tests/interaction/test_document_listener.cpp` 补齐标志位、同批合并及回调重入注销用例。**偏差**：移除 `#include "DmObserver.h"` 后在 `DmEntity.h` 补回其间接带入的 `class DmEntity;` 前置声明；`test_document_listener.cpp` 新增辅助类改为仅对目标事件计数（因 `beginBlockEdit()` 先发 `activeSpaceChanged()` 再发 `historyChanged()`）。未修改 `GsModel.cpp`。 | 全仓残留检索零匹配；`cmake --build --preset Release` 通过；`python tools/check_layering.py` 通过；`ctest --test-dir build/Release -C Release --output-on-failure` 通过（`test_math`、`test_geometry`、`test_graphics`、`test_persistence`、`test_render`、`test_render_vulkan`、`shader_toolchain` 全过；修复测试辅助计数后重编重跑 `test_interaction` 466 passed / 2 skipped / 0 failed（`1/1 Test #5: test_interaction ... Passed 2.82 sec`））；`cmake --install build/Release --config Release` 通过。 |
| Step 2 | 已完成 | 本提交 | 1. 升级 `AppEventBus.h/.cpp`：新增 `SelectionChangeReason`、`CommandFinishOutcome` 枚举与第 3.2 节全部 14 种领域事件聚合结构体（`ActiveDocumentChangedEvent`、`DocumentHistoryChangedEvent`、`SelectionChangedEvent` 保留旧字段顺序并追加新字段以兼容既有调用方）；新增受 `weak_ptr<bool>` 存活令牌保护的 RAII 句柄 `ScopedEventSubscription`（不可拷贝、支持 `noexcept` 移动与幂等 `reset()`）；将 4 个手写 `std::vector` 重构为基于 `std::type_index` 的类型擦除普通/可否决双频道表（`erase()` 先移出回调再删槽位防重入析构），提供泛型 `subscribe<Event>()`、`subscribeVetoable<Event>()`、`publish<Event>()`、`publishVetoable<Event>()`（支持 `cancelled` 字段检测/回写与短路否决），保留原有 4 个 `subscribeXxx()` 与 `unsubscribe()` 过渡期兼容薄包装；2. 升级 `IExtensionContext.h` 与 `ExtensionManager.cpp`：内部 `m_subscriptions` 改为 `std::vector<ScopedEventSubscription>`，`subscribeChecked<Event>` 改为泛型实现，`releaseSubscriptions()` 简化为 `m_subscriptions.clear()`；新增 `onDocumentCreated`、`onDocumentOpened`、`onDocumentSaved`、`onDocumentClosed`、`onDocumentChanged`、`onActiveSpaceChanged`、`onCommandStarting`、`onCommandEnded` 8 个订阅入口；3. 扩展 `tests/interaction/test_app_event_bus.cpp`：新增全部 14 种事件与自定义事件字段传递、`ScopedEventSubscription` RAII/移动/自移动语义、总线先销毁及回调重入/销毁总线安全、`publishVetoable` 短路否决与频道隔离、8 个新增扩展订阅入口自动退订及无总线/总线先销毁安全用例。**偏差**：无架构偏差；`test_app_event_bus.cpp` 首次运行因 `v2Flag` 追加在 `v3` 之后导致顺序断言失败，已调整测试顺序以真正覆盖短路后续 `v3` 的场景。未修改 SelectionSet/Render/Shell 既有业务发布路径。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过；全量 `ctest --test-dir build/Release -C Release --output-on-failure` 中 `test_math`（0.39s）、`test_geometry`（0.82s）、`test_graphics`（0.76s）、`test_persistence`（1.34s）、`test_render`（107.37s）、`test_render_vulkan`（86.11s）、`shader_toolchain`（2.26s）全过，修复新用例顺序后重编并重跑 `test_interaction` 通过（`1/1 Test #5: test_interaction ... Passed 2.76 sec`，对应 471 passed / 2 skipped / 0 failed）；`cmake --install build/Release --config Release` 通过。 |
| Step 3 | 已完成 | 本提交 | 1. 升级 `SelectionSet.h/.cpp`：引入 `ScopedSelectionReason` 与 `BatchGuard`（`emit` 前恢复嵌套深度与原因保证槽内重入安全），信号升级为 `changed(SelectionChangeReason)` 并经 `notifyChanged()` 分发；全部主动修改操作改为仅在 `m_ids` 集合真正变化时发信号，`documentModified()` 固定发 `DocumentSync`，`activeSpaceChanged()` 仅在原非空时发 `SpaceChanged`；2. 删除 Render 层 `IDocumentView::emitSelectedChanged()` 与 `GuiDocumentView::emitSelectedChanged()`/`selectedChanged()`；3. 更新 `SelectTool`（移除 `notifySelectionChanged()`、`pickAt` 标为 `CommandAction`、点击/框选/Esc 按是否处于选择阶段标为 `SelectionPhase`/`UserIdle` 并保留 `m_docView->redraw()`）、`EditTool`（删除 `updateSelectionWidget`）、`CoreCommands`（`edit.kill_all` 以 `CommandAction` 清空并删 `updateSelectionWidget`）及 `UIView`（适配新信号签名）；4. `UITabDrawWidget::createMdiWindow()` 改用 `QPointer<GuiDocumentView>` 守卫桥接 `SelectionSet::changed` 到 `AppEventBus::SelectionChangedEvent` 并移除旧 `selectedChanged` 直连；`ApplicationWindow` 在 `m_selectionChangedSub` 中统一驱动状态栏选区计数与 `updateLayerTable()`（补齐空指针守卫），`slotKillAllActions()` 以 `CommandAction` 清空选区；5. `TextExtension::onSelectionChanged` 仅响应 `SelectionChangeReason::UserIdle`；`ModifyMTextCommand::deselectAndFinish()`、`ModifyEntityCommand`、`EditCopyCommand`、`ModifyMoveCommand`、`ModifyMirrorCommand`/`ModifyRotateCommand`（批量 `BatchGuard`）改为 `CommandAction` 并删 `emitSelectedChanged()`；清理全部 14 处扩展散落 `HOSTUISERVICE->updateSelectionWidget(...)`（同时移除 `ModifyDeleteCommand.cpp` 不再使用的 `HostUiService.h` 包含）；6. 更新 `FakeDocumentView.h` 及 `test_selection_set.cpp`、`test_document_listener.cpp`、`test_modify_commands.cpp`、`test_select_first_commands.cpp`、`test_select_tool.cpp`、`test_drafting_settings_and_core_commands.cpp`、`test_text_extension.cpp`、`test_app_event_bus.cpp`，覆盖精确去噪、嵌套/空指针/重入安全、各入口 `SelectionChangeReason` 及 `ModifyMTextCommand::deselectAndFinish()` 防自触发重入。**偏差**：无架构偏差；顺带为 `EditCopyCommand`、`ModifyMoveCommand`、`ModifyMirrorCommand`、`ModifyRotateCommand` 及 `SelectTool::pickAt` 补齐 `CommandAction` 语义（其中 `ModifyMirrorCommand`/`ModifyRotateCommand` 循环移除使用 `BatchGuard` 合并为单次通知）。未触及 Step 4 范围（`TabDocumentHistoryBridge` 与文档生命周期仍待 Step 4 收口）。 | 全仓残留检查通过（源码中 `emitSelectedChanged` / `selectedChanged(` / `GuiDocumentView::selectedChanged` 零匹配；`updateSelectionWidget` 仅存在于 `ApplicationWindow.cpp` 两个总线订阅回调、接口定义/适配器及测试记录器）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过；全量 `ctest --test-dir build/Release -C Release --output-on-failure` 8/8 通过（`test_math` 0.39s、`test_geometry` 1.04s、`test_graphics` 1.01s、`test_persistence` 1.59s、`test_interaction` 2.95s，`test_interaction.exe --gtest_brief=1` 为 475 passed / 2 skipped、`test_render` 107.56s、`test_render_vulkan` 86.53s、`shader_toolchain` 2.22s）；`cmake --install build/Release --config Release` 通过。 |
| Step 4 | 已完成 | 本提交 | 1. 升级 `DocumentFileService.h/.cpp`：新增 `SaveHooks`（`beforeSave` / `afterSave`）、`setSaveHooks()`、`clearSaveHooks()`、`wasLastSaveCancelled()`，`save()` 在写盘前拷贝执行可否决 `beforeSave` 钩子并在 `markSaved()` 之后执行 `afterSave` 钩子，`autoSave()` 仅在 `save(true)` 未被否决/未失败时置位 `m_bHasAutoSaved`；2. 新增 `YiCAD/src/application/framework/DocumentLifecycleCoordinator.h/.cpp`（零 `QWidget`、零 `UIView.h`）：内部 `DocumentBridge` 单例桥接每份文档的 `DmDocumentListener`（`entitiesChanged` / `historyChanged` / `activeSpaceChanged`）、`SelectionSet::changed`（带 `QPointer<QObject>` 视图存活守卫）与 `SaveHooks`，并监听 `SelectionSet::destroyed` 兜底安全摘除；统一发布 `DocumentCreatedEvent`、`DocumentOpenedEvent`、`ActiveDocumentChangedEvent`（含去重与 `previousDocument` 防悬空）、可否决 `DocumentSavingEvent`、`DocumentSavedEvent`、`DocumentClosingEvent`（同步摘除桥接）、`DocumentClosedEvent`（`documentKey` 地址键）；3. 升级 `MDIWindow.h/.cpp`：新增 `getAppDocument()`，在 `slotFileSave()` / `slotFileSaveAs()` 中把 `wasLastSaveCancelled()` 透传为 `cancelled = true, ret = true` 防止回退递归；4. 改造 `UITabDrawWidget.h/.cpp`：彻底删除 `TabDocumentHistoryBridge`、`tabChangeSignals()`、`documentAboutToClose` 及 `ApplicationWindow::getAppWindow()` 反向调用；改为注入 `DocumentLifecycleCoordinator&`，订阅 `DocumentSavedEvent`（仅 `!event.isAutoSave`）刷新对应标签名与窗口标题；`slotFileOpen(fileName)` 移至 `public`，先在隐藏窗口 `m_openingMdiWindow`（经 `findWindowOfDocument()` 对插件导入可见）完成读盘，失败静默销毁实现零虚假事件，成功后依次注册、`notifyDocumentOpened()`、切页；`slotFileNew()` 与 `createTabDrawWidget()` 严格按注册 → `Created` → `ActiveDocumentChanged` 发布；`closeTab()` 严格按 `Closing` → 销毁 → `Closed` → 切页或清空发布；5. 改造 `ApplicationWindow.h/.cpp`：新增 `m_documentLifecycle`（晚于 `m_eventBus` 构造），将订阅全部升级为 `ScopedEventSubscription`（含 `SelectionChangedEvent`、`ActiveDocumentChangedEvent`、`DocumentChangedEvent`、`DocumentHistoryChangedEvent`、`DocumentClosingEvent`），移除 `tabChangeSignals` 与 `documentAboutToClose` 连接，`ApplicationPluginHostContext` 改用 `findWindowOfDocument()`，析构时显式 `reset()` 全部订阅句柄并补齐初始化期空指针守卫；6. 新增并登记 `tests/interaction/test_document_lifecycle_events.cpp`（7 个用例覆盖协调器与 `UITabDrawWidget` 全流程，无 GPU 依赖）。**偏差**：无架构偏差；顺带将 `slotFileSaveAll()` 中原写死的 `auto result = true` 修复为检查 `!slotFileSave(w)`，并将 `onDocumentSaved()` 按文档查找对应标签页（避免多文档保存误改当前标签页名）。未触及 Step 5 范围。 | 全仓残留检查通过（`TabDocumentHistoryBridge`、`tabChangeSignals`、`documentAboutToClose` 及 `UITabDrawWidget.cpp` 中 `getAppWindow` 均零匹配）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过；全量 `ctest --test-dir build/Release -C Release --output-on-failure` 8/8 通过（`test_math` 0.46s、`test_geometry` 0.96s、`test_graphics` 0.90s、`test_persistence` 1.53s、`test_interaction` 2.97s，`test_interaction.exe --gtest_brief=1` 为 482 passed / 2 skipped / 0 failed、`test_render` 107.84s、`test_render_vulkan` 86.96s、`shader_toolchain` 2.27s）；`cmake --install build/Release --config Release` 通过。 |
| Step 5 | 已完成 | 本提交 | 1. 升级 `ExclusiveCommandBus.h/.cpp`：构造新增可选 `AppEventBus*` 与 `setEventBus()`，增加 `m_pendingOutcome` 与 `m_callbackEndReason`；在 `start()` 发出 `commandStarting()` 后发布 `CommandStartingEvent`（含重入代数守卫），在 `finishActive()` 完成停用、`commandFinished()` 与 `resumeMode()` 后发布 `CommandEndedEvent`；精确映射 5 种 `CommandFinishOutcome`（含 `onEndRequested()` 回调内自调 `finish()` 保留外部结束原因、析构残留命令报 `ViewClosed`、`activate()` 返回 `false` 或 `isActive()==false` 报 `Failed`），被命令或编辑模式否决时绝不误发 `CommandEndedEvent`；2. 升级 `CommandDispatcher.h/.cpp`：构造新增可选 `AppEventBus*` 与 `setEventBus()`；仅对 `CommandKind::Instant` 在 `runInstant()` 前后配对发布 `CommandStartingEvent` / `CommandEndedEvent`（`CommandKind::Exclusive` 仅由 `ExclusiveCommandBus` 发布，避免双发）；3. 经 `UIView`、`MDIWindow` 与 `UITabDrawWidget::createMdiWindow()` 透传 `AppEventBus*`（支持 `nullptr`）；4. 升级 `DraftingSettings.h/.cpp`：构造新增可选 `AppEventBus*`、`setEventBus()` 与 `eventBus()`，在 `setSnapMode()` 变化时同步发布 `DraftingSettingsChangedEvent`（保留 `snapModeChanged` 信号供 `UISnapWidget` 等使用）；5. 改造 `UICommandBinder.h/.cpp`：移除裸 `EventSubscriptionId` 与手工退订，改为置于 `m_entries` 之后的 `std::vector<ScopedEventSubscription> m_subscriptions`，订阅 `ActiveDocumentChangedEvent`、`DocumentHistoryChangedEvent`、`CommandEndedEvent`、`DraftingSettingsChangedEvent`（`draftingSettings` 未绑定同一总线时回退直连 `snapModeChanged` 以兼容既有单测且生产不重复刷新）；6. 改造 `ApplicationWindow.h/.cpp`：向 `DraftingSettings` 与 `CommandDispatcher` 传入 `m_eventBus.get()`，以 `ScopedEventSubscription m_draftingSettingsChangedSub` 订阅 `DraftingSettingsChangedEvent` 同步视图默认捕捉并在析构中显式 `reset()`；7. 新增并登记 `tests/interaction/test_command_lifecycle_events.cpp`（6 个用例覆盖 5 种 `CommandFinishOutcome` 与严格配对、否决/回调顺序/重入安全、`CommandDispatcher` 即时命令配对与交互不双发、扩展订阅自动退订、`MDIWindow`/`UITabDrawWidget` 透传与空总线安全、`DraftingSettingsChangedEvent` 有序嵌套、`UICommandBinder` 四类事件无重复刷新与析构安全）。**偏差**：无架构偏差；`test_command_lifecycle_events.cpp` 首次编译修正了 3 处测试替身 API 调用（`IExtension::Id()`、`FakeExtensionHost::eventBusOverride`、`qobject_cast<UIView*>`）。未触及 Step 6 范围。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过；全量 `ctest --test-dir build/Release -C Release --output-on-failure` 8/8 通过（`test_math` 0.46s、`test_geometry` 0.86s、`test_graphics` 0.79s、`test_persistence` 1.37s、`test_interaction` 2.88s，488 passed / 2 skipped / 0 failed、`test_render` 106.73s、`test_render_vulkan` 85.61s、`shader_toolchain` 2.40s，总计 201.13s）；`cmake --install build/Release --config Release` 通过。 |
| Step 6 | 已完成 | 本提交 | 1. 新增 `YiCAD/src/application/framework/UiRefreshScheduler.h/.cpp`（纯 `QtCore` 依赖，零 `QWidget` / `UIView.h`）：支持 `registerTarget()` / `unregisterTarget()` / `markDirty()` / `clearPending()` / `flushNow()`，经 `QTimer::singleShot(0, this, ...)` 在同一事件循环迭代内合并重复脏位，并具备 `QPointer` 销毁守卫、局部回调拷贝及重入标脏延后下一轮冲刷保护；2. 净化 `AppEventBus.h/.cpp` 与事件载荷：移除过渡期旧接口 `subscribeActiveDocumentChanged` / `subscribeSelectionChanged` / `subscribeDocumentHistoryChanged` / `subscribeDocumentClosing`，将 `unsubscribe()` 移入 `private`（仅供 `ScopedEventSubscription` 内部调用）；清理 `ActiveDocumentChangedEvent`、`SelectionChangedEvent` 中的冗余 `view`/`host` 字段以及 `DocumentHistoryChangedEvent` 中的 `view`/`selection`/`host` 字段（最终仅含 `DmDocument*`）；3. 同步更新 `DocumentLifecycleCoordinator.cpp`、`TextExtension.cpp`（改用 `sourceView` / `sourceHost`）；4. 改造 `UICommandBinder.h/.cpp`：新增 `setRefreshScheduler()` 与 `requestRefresh()`，将全部命令状态与事件订阅统一路由至 `requestRefresh()`，`refreshAll()` 同步清除待处理脏位，`~UICommandBinder()` 先清理订阅再注销调度目标；5. 集成 `UiRefreshScheduler` 到 `ApplicationWindow.h/.cpp`：定义 `RefreshLayerTable` / `RefreshCurrentPen` / `RefreshUndoRedo` / `RefreshSelectionCount` / `RefreshCommandStates` 5 个脏位，新增 `updateSelectionCount()` 与 `applyUndoRedoTexts()`（不重复直调 `refreshAll()`），`DocumentChangedEvent` 仅同步提取 `layersChanged` / `activePenChanged` / `lineTypesChanged` 脏位（绝不缓存临时 `DmChangeSet*`），`slotsTabChangeEvent()` 通过 `flushNow()` 同步冲刷防闪烁，`updateLayerTable()` 与 `applyUndoRedoTexts()` 补齐空指针守卫，析构时在 `m_commandBinder.reset()` 后显式 `m_uiRefresh.reset()`；6. 同步更新 `test_app_event_bus.cpp`、`test_block_edit_undo.cpp`、`test_block_extension.cpp`、`test_text_extension.cpp`、`test_document_lifecycle_events.cpp`，新增并登记 `tests/interaction/test_ui_refresh_scheduler.cpp`（5 个用例覆盖脏位合并与顺序、`flushNow()` 去重、重入/注销/销毁安全、`UICommandBinder` 集成、多域事件不缓存 `DmChangeSet*` 及载荷编译期 `static_assert`）；7. 更新 `AGENTS.md` 中的事件架构说明。**说明**：保留 `EventSubscriptionId`、`kInvalidEventSubscriptionId` 与 `ScopedEventSubscription::id()` 作为只读订阅标识（供 `IExtensionContext::onXxx()` 作为不透明状态/ID 返回，内部仍由 `std::vector<ScopedEventSubscription>` 管理自动退订）。安装版 `build/Release/bin/YiCAD.exe` 已就绪，第 6.2 节双后端 GUI 人工走查待用户侧实机确认。 | 全仓残留检查通过（源码与测试中无旧 `subscribeXxx` 及公开 `.unsubscribe(` 调用）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过（零新增警告，`ApplicationWindow.cpp(1090)` 的 C4834 与 `UITabDrawWidget.cpp(720)` 的 C4267 均为既有代码）；全量 `ctest --test-dir build/Release -C Release --output-on-failure` 8/8 通过（`test_math` 0.47s、`test_geometry` 0.81s、`test_graphics` 0.75s、`test_persistence` 1.34s、`test_interaction` 2.88s，`test_interaction.exe --gtest_brief=1` 为 493 passed / 2 skipped / 0 failed、`test_render` 108.57s、`test_render_vulkan` 86.06s、`shader_toolchain` 2.27s，总计 203.17s）；`cmake --install build/Release --config Release` 通过。 |
| Step 7（可选） | 已完成 | 本提交 | 1. 扩展 `YiCadPluginAbi.h` 新增 ABI v5（保持 v1–v4 全部既有布局与插件二进制/源码完全兼容，`YICAD_PLUGIN_ABI_MIN_VERSION = V4`、`MAX_VERSION = VERSION = V5`）：在 `YiCadHostApi` 尾部追加 `const YiCadEventApiV5* eventApi;`，定义 `YiCadEventSubscriptionHandle`、`YiCadEventResult`、`YiCadEventKind`、`YICAD_EVENT_MASK_*`、3 个投影枚举、6 个只读事件载荷（`DocumentOpened` / `ActiveDocumentChanged` / `DocumentClosing` / `DocumentSaved` / `SelectionChanged` / `CommandEnded`）、`YiCadEventDataV5`、`YiCadEventSubscriptionV5`、`YiCadEventApiV5`（`subscribeEvents` / `unsubscribeEvents` / `getLastError`），并同步更新 C++ 与 C11 (`_Generic`) 双分支静态断言及 Win64/Win32 偏移与尺寸快照；2. 升级 `YiCadPluginSdk.h`：增加 `detail::isSupportedHostApi()` 兼容 v4/v5 宿主表，公开 `yicad::plugin::copyString()` 与 RAII `EventSubscription`，在 `Host` 新增 `hasEventApi()`、`subscribeEvents()`、`eventLastError()`；3. 实现 `HostApi` 事件投影与重入防护（`HostApi.h/.cpp`）：构造函数新增可选 `AppEventBus*` 与 `setEventBus()`，订阅 6 类事件并以经 `documentHandle()` 校验的不透明句柄和派发栈局部 `QByteArray` UTF-8 缓冲投递（避免 `readApi` 覆盖 `m_readStringsScratch`）；维护单调递增令牌句柄、`m_eventDispatchDepth`（异常安全 RAII 守卫）与 `m_closingEventDocument`，回调期间拒绝关闭文档/卸载插件/强制退订并在 `DocumentClosing` 期间拒绝针对关闭中文档的写入/事务/导入（仍允许只读查询）；支持 `init()` 暂存/校验/提交/回滚与卸载强制自动退订（`detachPluginEvents()`）；4. 升级 `PluginManager.h/.cpp` 按插件版本协商 v4/v5 宿主视图（既有 `YiCadDxfPlugin` 与 `YiCadDemoPlugin` 保持 v4 不变验证向后兼容），新增 `tryShutdownAll()` 并串联暂存提交/回滚与先于 `detachEntityClasses`/`shutdown` 的强制退订；5. `UITabDrawWidget` 增加 `setDocumentCloseGuard()`，`ApplicationWindow` 接线 `m_eventBus.get()` 与关图/关窗重入守卫并在析构前清理守卫；6. 新增测试专用 ABI v5 插件 DLL（`tests/support/TestEventPlugin.cpp/.def`，输出隔离至 `build/Release/tests/interaction/plugins/` 不进入安装包）与 `tests/interaction/test_plugin_events.cpp`（6 个用例覆盖布局兼容、参数校验与诊断、6 类事件/掩码/非投影隔离、句柄校验与关闭期写保护、回调重入拦截与 `closeTab` 守卫及异常隔离、真实 v4+v5 共存加载与卸载自动退订）；7. 同步更新 `doc/PLUGIN_SDK.md` 与 `doc/PLUGIN_SYSTEM_ARCHITECTURE.md`。**偏差**：无架构偏差；`test_plugin_events.cpp` 首次运行因测试辅助 `EventRecorder::callback` 误标 `noexcept` 导致抛异常测试触发 `std::terminate()`，移除该测试回调的 `noexcept` 后正常验证 `HostApi::dispatchProjectedEvent()` 的异常隔离；多配置 MSVC 下修正 `test_event_plugin` 各配置输出目录属性，确保测试 DLL 不进入 `build/Release/bin`。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过（含 `YiCadDxfPlugin`、`YiCadDemoPlugin`、`test_event_plugin`、`YiCAD`、`test_interaction`、`test_render`）；全量 `ctest --test-dir build/Release -C Release --output-on-failure` 8/8 通过（`test_math` 0.40s、`test_geometry` 0.83s、`test_graphics` 0.79s、`test_persistence` 1.38s、`test_interaction` 2.88s，`test_interaction.exe --gtest_brief=1` 为 499 passed / 2 skipped / 0 failed、`test_render` 107.99s、`test_render_vulkan` 85.72s、`shader_toolchain` 2.26s，总计 202.28s）；`cmake --install build/Release --config Release` 通过，且确认 `build/Release/bin` 与安装目录均无 `YiCadTestEventPlugin` 残留。 |
