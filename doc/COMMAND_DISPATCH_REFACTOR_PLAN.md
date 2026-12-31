# YiCAD 命令分派与壳层状态重构方案（移除 `UIActionHandler`）

本文档给出一份面向**多 AI 会话分步实现**的完整架构重构方案：将目前混杂在壳层 `UIActionHandler` 中的命令分派、命令行解释、捕捉/约束/网格状态管理与扩展事件桥接，按职责彻底拆入 `application/` 层，使 `shell/` 退化为纯薄 UI 绑定层，最终移除 `UIActionHandler`。

> 本方案基于提交 `60ede66` 实测撰写（文中所引行号与代码现状以此为准；若前置步骤已提交，以后续代码实际位置为准）。
> 关联背景文档：`doc/LAYER_RESTRUCTURE_PLAN.md`、`doc/COMMAND_TOOL_MIGRATION_PLAN.md`、`doc/SELECTION_SET_PLAN.md`、`doc/ARCHITECTURE_EVOLUTION_PLAN.md`。
> 状态：已完成（Step 1 至 Step 6 全部完成，执行记录见第 9 节）。

---

## 0. 给后续 AI 会话的阅读与执行约定

**读完本节再动代码。** 每次启动一个新的 AI 会话来实现本方案中的某一步时，请严格遵守以下约束：

1. **只做当前指定的一步（Step N）**：不要越步实现后续步骤，确保每一步都是独立可编译、可过全量测试、可安装运行的完整提交。
2. **前置检查**：开工前先读第 9 节“执行记录”确认前序步骤是否有偏差或补充，并用 `git status` / `git log -n 5` 核对当前代码基线。
3. **仓库架构与分层红线（`AGENTS.md` + `tools/check_layering.py`）**：
   - 库层级严格单向：`YiCadBase` (`src/base/`) → `YiCadModel` (`src/model/`) → `YiCadRender` (`src/render/`) → `YiCadApplication` (`src/application/`) → `YiCadUi` (`src/ui/`) → `YiCadExt_*` (`src/extensions/<name>/`) → `YiCadShell` (`src/shell/`)。CMake 的 include 路径强制下层不能包含上层，扩展不能包含 `shell/` 或其它扩展。
   - **`tools/check_layering.py` 强制两条 CMake 管不到的规则**：
     1. `YiCAD/src/` 下**禁止任何重名头文件**（include 路径扁平）。
     2. `YiCAD/src/application/` 中 **`application/view/` 以外的文件禁止 `#include "UIView.h"`**（两者同在 `YiCadApplication` 库内，但非 `view/` 代码只能通过 `ICommandHost` / `IDocumentView` / `GuiDocumentView` 访问视图）。
   - **目录即边界**：`YiCAD/CMakeLists.txt` 使用 `yicad_collect_sources(... GLOB CONFIGURE_DEPENDS)`，在已有目录下增删 `.h`/`.cpp` 会自动进入对应库，无需手工登记源码列表；但 `tests/interaction/` 新增 `.cpp` 必须登记到 `tests/interaction/CMakeLists.txt`。
4. **代码风格**：
   - UTF-8 编码，4 空格缩进，命名空间/类/函数大括号独占一行。
   - 新增或修改的注释使用**中文 Doxygen 风格**（如 `/// @brief ...`、`/// @param ...`、`/// @return ...`）。
   - 遵循既有命名规范（`m_` 成员前缀、`I*` 接口、`UI*` 壳层/界面控件、`application/` 核心机制类沿用 DS 无前缀 PascalCase，如 `CommandDispatcher`、`DraftingSettings`、`AppEventBus`）。
5. **每步完成后的必做验证**：
   - 构建：`cmake --build --preset Release`（如环境有 Debug 也一并构建）
   - 分层检查：`python tools/check_layering.py`
   - 单元测试：`ctest --test-dir build/Release -C Release --output-on-failure`
   - 若增改用户可见的 `tr()` / `QCoreApplication::translate()` 字符串：运行 `cmake --build --preset Release --target update_translations` 并补齐 `YiCAD/ts/YiCAD_zh_cn.ts` 或对应扩展的 `ts/*.ts` 译文。
   - Step 6 收尾时额外执行 `cmake --install build/Release --config Release` 并按第 6 节清单核对运行态 `build/Release/bin/YiCAD.exe`（切勿直接运行未 install 的 exe，会缺少 shader 导致画布空白）。
6. **完成后更新第 9 节**：在本文档第 9 节“执行记录”中记录本步实现摘要、与原方案的偏差（如有）和实测验证结果。

---

## 1. 背景与现状诊断（为什么重构）

### 1.1 当前三个核心组件的真实分工（先厘清概念，切勿混淆）

完成业务工具化第四步（`doc/COMMAND_TOOL_MIGRATION_PLAN.md` 9.4 节）后，全部业务命令（绘图、修改、测量、编辑、视图、文件、图层、标注、块、文字、填充、选项、AI 等）都已拆入扩展并注册到 `CommandRegistry`。但系统里仍存在三个容易被误解的组件：

- **`CommandRegistry`**（`src/application/CommandRegistry.h`）：进程级单例，**纯静态命令字典/工厂**。只保存 `commandId → 交互命令工厂 / 即时命令函数`、别名、选项条工厂、`InstantInterrupt` 策略、双击/属性编辑器映射；不知道打开了哪些图纸，也不知道当前激活的是哪个视图。
- **`ExclusiveCommandBus`**（`src/application/ExclusiveCommandBus.h`）：**单视图级（每个 `UIView` 一个）的互斥交互命令生命周期管理器**。只管**单个画布内**已构造好的 `IExclusiveCommand` 与块编辑模式 `IEditMode` 的激活、互斥替换、否决（`onEndRequested`）、延迟销毁（`DispatchScope`）、选项条显隐和空闲工具（`SelectTool`/`EditTool`）让位。它**不**接收 `commandId`、**不**管理即时命令（`CommandKind::Instant`）、**不**知道多标签页里谁是当前活动视图、也**不**解析命令行。
- **`UIActionHandler`**（`src/shell/UIActionHandler.h/.cpp`）：主窗口唯一的壳层对象。它虽然已从早期 150+ case switch 瘦身，但目前仍是**实际承担全局命令路由、命令行解析、捕捉/网格开关和扩展事件桥接的核心胶水类**。

### 1.2 现状的 6 个结构性问题

| 编号 | 问题 | 代码位置（`60ede66`） | 后果 |
|---|---|---|---|
| **P1** | **五类正交职责混杂且错放壳层**：命令分派、命令行解释、捕捉/正交/网格状态、选区/历史事件桥接、活动上下文镜像全揉在 `shell/UIActionHandler` | `src/shell/UIActionHandler.h/.cpp` | `application/` 与 `shell/` 边界不清；`tests/interaction` 为测命令分派不得不链接 `YiCadShell`（`tests/interaction/CMakeLists.txt:49`） |
| **P2** | **状态归属倒置（UI 成唯一真值） + 上下文镜像漂移**：`UISnapWidget` 持有 `SnapMode` 真值，`UIActionHandler::getSnaps()` 反向读控件；`UITabDrawWidget` 切页时反复把 `view`/`doc`/`selection` 推给 `UIActionHandler` | `UIActionHandler.cpp:172-180, 444-461`、`UISnapWidget.cpp:324-452`、`UITabDrawWidget.cpp:408, 554-556, 620, 654, 869, 1130-1144` | 与 `IDocumentManager` 重复维护活动状态；`set_document()` 每次切页都 `connect(cmdChanged)` 却未 `disconnect` 旧文档，存在重复触发隐患；`slotViewGrid()` 改文档 `$GRIDMODE` 后手工遍历 `QMdiArea` 刷屏 |
| **P3** | **壳层反向硬编码扩展 ID（用伪命令代替事件总线）**：选择变化和撤销/重做变化由 `UIActionHandler` 硬编码字符串 ID 调扩展即时命令 | `UIActionHandler.cpp:413`（`"ext.text.selection_changed"`）、`:434`（`"ext.block.reenter_edit"`）；`TextExtension.cpp:185`、`BlockExtension.cpp:201` | 违反开闭原则；命令注册表被非用户命令污染；块编辑同步逻辑被割裂在 `UIActionHandler`（退出）和 `BlockExtension`（重入）两处；`TextExtension`/`BlockExtension` 均直接 `#include "UIView.h"` |
| **P4** | **内置命令与扩展命令割裂**：`edit.kill_all`、`snap.*`、`restrict.*` 写死在 `runBuiltinCommand()` 静态表，`view.grid` 写死在 `slotViewGrid()` | `UIActionHandler.cpp:77-115, 483-498`、`UIBottomWidget.cpp:184-211` | 不在 `CommandRegistry` 中，无法统一查询可用性/勾选态；`snap.free` 存在命令行失效而 `keycode` 生效的历史缺陷（`:106-111`） |
| **P5** | **缺少结构化命令参数与声明式命令状态（Enabled / Checked）**：图层行按钮把 `QAbstractButton*` 经 `CommandContext::sender` 透传进 `LayerExtension`；按钮启用/勾选态散落各处 | `ApplicationWindow.cpp:1273, 1294, 1441-1485`、`LayerExtension.cpp:326`、`CustomComboboxItem.cpp:315`、`UIActionHandler.cpp:282-292` | 图层命令耦合 Qt 按钮属性，命令行/脚本/AI/单测无法直接传参调用；`slotEditUndo()` 仅为判空保留一层多余槽；`actOpen` 绕过 `ext.file.open` 漏了 `EndAll` 打断 |
| **P6** | **命令行解释未独立且残留死代码**：`command()` 缺少透明命令与重复上条命令架构扩展点；存在无生产调用方的历史遗留成员 | `UIActionHandler.cpp:50, 191, 359, 393, 398, 468`（`killAllActions`、`keycode`、`disableSnaps`、`getSnapRestriction`、`disableRestrictions`、`m_pMdiWin`/`setMDIWindow`） | 入口碎片化，维护成本高 |

---

## 2. 目标架构与分层设计

### 2.1 三轴切分总览

彻底消除 `UIActionHandler`，将职责按**静态定义层**、**应用级调度与状态层**、**单视图交互运行时**三个正交轴全部落在 `YiCadApplication`（`src/application/`），让 `YiCadShell`（`src/shell/`）只做 **UI 渲染与绑定**：

```text
┌────────────────────────────────────────────────────────────────────────────┐
│ Shell 层（src/shell/：纯 UI 渲染与命令绑定）                                 │
│  ApplicationWindow / UIRibbonManager / UICommandBinder / UICommandWidget / │
│  UIBottomWidget / UISnapWidget / UITabDrawWidget                           │
│   - 只做两件事：1) 用户操作 → CommandDispatcher::dispatch /                 │
│                               CommandLineController::submit                 │
│                2) 监听 CommandDispatcher / DraftingSettings / AppEventBus  │
│                   刷新按钮 Enabled / Checked 与界面显示                      │
└───────────────────────────────┬──────────────────────────┬─────────────────┘
                                │                          │
                                ▼                          ▼
┌────────────────────────────────────────────────────────────────────────────┐
│ Application 层（src/application/ & framework/：零 QWidget / 零 UIView.h）   │
│                                                                            │
│  [静态定义层]                                                               │
│  1. CommandRegistry + CommandArgs + CommandInfo 元数据                      │
│     统一容纳全部命令（CoreCommands + 全部扩展 + 插件）：                      │
│     Scope(App/Doc/View) | ExclusiveInterrupt | InstantInterrupt |          │
│     canExecute(qctx) | isChecked(qctx) | recordInHistory | OptionsFactory  │
│                                                                            │
│  [应用级调度与状态层]                                                       │
│  2. CommandDispatcher（全局命令路由器）                                      │
│     从 IDocumentManager 取当前上下文 → 校验 Scope & canExecute →             │
│     路由 Exclusive（经 ICommandHost::startCommand）或                        │
│     Instant（经 ICommandHost::prepareInstantCommand + runInstant）          │
│     维护 lastCommandId，发布 commandDispatched / commandStatesChanged       │
│                                                                            │
│  3. CommandLineController（命令行输入解释器）                                │
│     流水线：空输入策略 → escape → 透明命令前缀(') → 当前活动命令消费 →       │
│            keyconfig.xml 别名 → CommandRegistry 别名 → 认领未注册 / 未知     │
│                                                                            │
│  4. DraftingSettings（捕捉与正交/约束的单一真值）                             │
│     持有 SnapMode，负责 /Snap/* 持久化，发 snapModeChanged 信号              │
│                                                                            │
│  5. CoreCommands（宿主内置命令的规范注册器）                                  │
│     将 edit.kill_all、snap.*、restrict.*、view.grid 全部注册进 CommandRegistry│
│                                                                            │
│  6. AppEventBus + IDocumentManager 扩展（事件驱动 & 扩展控制反转）            │
│     经 IExtensionContext 暴露事件订阅（扩展 Shutdown 自动退订）：             │
│     ActiveDocumentChanged / SelectionChanged / DocumentHistoryChanged /    │
│     DocumentClosing                                                        │
└───────────────────────────────┬────────────────────────────────────────────┘
                                │ 仅经抽象接口 ICommandHost / IDocumentView
                                ▼
┌────────────────────────────────────────────────────────────────────────────┐
│ Application/View 层（src/application/view/：每张图纸一个交互视图）           │
│  UIView（实现 ICommandHost）+ ExclusiveCommandBus + ViewToolControl         │
│   - 保持当前已经清晰的设计：专职单视图内交互命令互斥、否决、延迟销毁、        │
│     选项条显隐、编辑模式挂起/恢复与 SelectTool/EditTool 协作                 │
└────────────────────────────────────────────────────────────────────────────┘
```

### 2.2 核心类型与接口设计规范

#### (1) `ICommandHost` 扩展（`src/application/ICommandHost.h`）

`application/` 中 `application/view/` 以外的代码不得包含 `UIView.h`（`tools/check_layering.py`）。`UIView` 已经实现了 `ICommandHost`，在 `ICommandHost` 上补齐视图级命令执行入口，即可让 `CommandDispatcher`、`CommandLineController`、`CoreCommands`、`TextExtension`、`BlockExtension` 全程面向抽象接口工作：

```cpp
class GuiCommandEvent;
enum class InstantInterrupt; // 在 CommandRegistry.h 定义或前向声明

class ICommandHost
{
public:
    // ... 既有接口：document(), selection(), highlight(), hidden(), view(),
    //              viewToolControl(), commandBus(), beginSelectionPhase(), endSelectionPhase()

    /// @brief 在本视图命令总线上启动交互命令（先请当前命令让位，被否决时返回 false）
    virtual bool startCommand(std::unique_ptr<IExclusiveCommand> command) = 0;

    /// @brief 即时命令执行前按打断策略处理本视图活动命令与编辑模式
    virtual bool prepareInstantCommand(InstantInterrupt interrupt) = 0;

    /// @brief 将命令行输入投递给当前活动命令或编辑模式
    virtual void commandEvent(GuiCommandEvent* e) = 0;

    /// @brief 相当于右键/回退，交给活动命令或编辑模式
    virtual void back() = 0;

    /// @brief 结束本视图全部活动命令与编辑模式并复位空闲工具；被否决时返回 false
    virtual bool killAllActions() = 0;
};
```

> 说明：`UIView` 已经完整实现了上述 5 个方法（其中后 3 个重写自 `GuiDocumentView`），只需将方法签名对齐并保持 `override`，无需改动 `UIView` 的交互语义。

#### (2) `IDocumentManager` 扩展（`src/application/framework/IDocumentManager.h`）

新增按当前/指定视图获取交互宿主的能力，消除镜像缓存与 `qobject_cast<UIView*>`：

```cpp
class ICommandHost;

class IDocumentManager
{
public:
    // ... 既有接口不变

    /// @brief 当前活动视图的命令宿主；无打开文档或视图不支持交互时为 nullptr
    virtual ICommandHost* currentCommandHost() const { return nullptr; }

    /// @brief 指定视图对应的命令宿主；为空或不支持交互时返回 nullptr
    virtual ICommandHost* commandHost(const GuiDocumentView* view) const { return nullptr; }

    /// @brief 当前活动文档的选择集（便捷查询）
    SelectionSet* currentSelection() const { return selection(currentDocument()); }
};
```

> 注：提供默认返回 `nullptr` 的虚函数体，避免破坏既有单测里自定义的轻量 `IDocumentManager` mock 类；`ApplicationWindowDocumentManager` 中重写两者（内部用 `qobject_cast<UIView*>` 转成 `ICommandHost*`，因为 `ApplicationWindow.cpp` 位于 `shell/`，合法可见 `UIView.h`）。

#### (3) `CommandArgs` 与 `CommandRegistry` 升级（`src/application/CommandArgs.h`、`CommandRegistry.h/.cpp`）

- **`CommandArgs`**（新建 `src/application/CommandArgs.h`）：
  - 内部存储 `std::map<QString, QVariant> m_values;`（仅依赖 Qt Core，零 Widget 依赖）。
  - 提供：`set(key, value)`、`contains(key)`、`isEmpty()`、`value(key, defaultValue)`、`string(key, defaultValue)`、`boolean(key, defaultValue)`、`integer(key, defaultValue)`、`number(key, defaultValue)`，以及初始化列表构造 `CommandArgs{{"layerName", name}}`。
- **`CommandScope` 与 `ExclusiveInterrupt`**（在 `CommandRegistry.h`）：
  ```cpp
  enum class CommandScope
  {
      Application, ///< 无需打开文档即可执行（如新建、打开、捕捉/约束开关、系统设置）
      Document,    ///< 需要当前有活动文档（如保存、撤销/重做、图层操作、网格开关）
      View         ///< 需要当前有活动交互视图（如全部交互命令、edit.kill_all、缩放）
  };

  enum class ExclusiveInterrupt
  {
      ReplaceActive, ///< 默认：由 ExclusiveCommandBus::start 仅替换当前活动命令，不影响编辑模式
      EndAll         ///< 启动前先经 prepareInstantCommand(EndAll) 结束活动命令与编辑模式（如 ext.block.insert）
  };

  struct CommandQueryContext
  {
      DmDocument* document = nullptr;
      IDocumentView* view = nullptr;
      SelectionSet* selection = nullptr;
      ICommandHost* host = nullptr;
  };
  ```
- **`CommandContext` 演进**：
  - Step 1 新增 `CommandArgs args;` 和 `ICommandHost* host = nullptr;`；
  - Step 1–4 暂保留 `QObject* sender = nullptr;` 以保持平滑过渡；
  - Step 5 将 `LayerExtension` 切到 `ctx.args.string("layerName")` 后**彻底删除 `CommandContext::sender`**。
- **`CommandInfo` 新增字段（全部有向后兼容默认值）**：
  ```cpp
  std::optional<CommandScope> scope;                 ///< 未指定时：Exclusive 默认 View，Instant 默认 Application
  ExclusiveInterrupt exclusiveInterrupt = ExclusiveInterrupt::ReplaceActive;
  std::function<bool(const CommandQueryContext&)> canExecute; ///< 为空时仅按 scope 判定
  std::function<std::optional<bool>(const CommandQueryContext&)> isChecked; ///< 非空表示切换型命令
  bool recordInHistory = true;                       ///< 是否记入 lastCommandId（供重复执行）
  ```
  > **为什么 `Instant` 未显式指定 `scope` 时默认 `Application`？** 避免在 Step 1 就迫使全部已有扩展（含插件 `PluginUiAdapter` 与单测里的无文档即时命令）立即补写 `scope`，确保零回归；再在 Step 3/4/5 为需要文档/视图约束的命令（如 `ext.edit.undo/redo`、`ext.file.save/save_as`、`ext.layer.*`、`view.grid`、`edit.kill_all`）精确声明 `scope` 与 `canExecute`。
- **`CommandRegistry` 新增只读查询**：
  - `CommandScope scope(const QString& id) const;`
  - `ExclusiveInterrupt exclusiveInterrupt(const QString& id) const;`
  - `bool canExecute(const QString& id, const CommandQueryContext& qctx) const;`（内置规则：先校验 `scope`：`Document` 需 `qctx.document != nullptr`，`View` 需 `qctx.document != nullptr && qctx.host != nullptr`；通过后再调用自定义 `canExecute` 若存在）
  - `std::optional<bool> isChecked(const QString& id, const CommandQueryContext& qctx) const;`
  - `bool recordInHistory(const QString& id) const;`
  - `QStringList allCommandIds() const;`

#### (4) `AppEventBus`（`src/application/framework/AppEventBus.h/.cpp`）

强类型同步事件总线，位于扩展框架层，不依赖 Qt 控件：

```cpp
using EventSubscriptionId = std::uint64_t;

struct ActiveDocumentChangedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    SelectionSet* selection = nullptr;
    ICommandHost* host = nullptr;
};

struct SelectionChangedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    SelectionSet* selection = nullptr;
    ICommandHost* host = nullptr;
};

struct DocumentHistoryChangedEvent
{
    DmDocument* document = nullptr;
    IDocumentView* view = nullptr;
    SelectionSet* selection = nullptr;
    ICommandHost* host = nullptr;
};

struct DocumentClosingEvent
{
    DmDocument* document = nullptr;
};
```

- `AppEventBus` 提供各事件的 `subscribeXxx(std::function<void(const Event&)>) -> EventSubscriptionId`、`unsubscribe(EventSubscriptionId)` 和 `publish(const Event&)`。
- **发布安全性**：`publish()` 内部先拷贝一份当前订阅者回调列表再遍历调用，保证在回调中新增订阅或退订不会引发迭代器失效或崩溃。
- **扩展自动退订**：`IExtensionHost` 提供 `AppEventBus* eventBus()`（单测未配置时可为空）；`IExtensionContext` 提供 `onActiveDocumentChanged` / `onSelectionChanged` / `onDocumentHistoryChanged` / `onDocumentClosing`，`ExtensionScopedContext` 记录每个扩展登记的 `EventSubscriptionId`，在 `ExtensionManager::Shutdown()` 调用完 `OnShutdown()` 后统一 `releaseSubscriptions()`。

#### (5) `DraftingSettings`（`src/application/DraftingSettings.h/.cpp`）

- 继承 `QObject`，作为**全局捕捉模式与正交/方向约束的单一事实来源**。
- 构造时从 `DMSETTINGS`（组 `"/Snap"`：`/SnapGrid`、`/SnapEnd`、`/SnapOnEntity`、`/SnapCenter`、`/SnapMiddle`、`/SnapIntersection`）加载初始状态；注意 **`snapFree` 保持默认 `true`**（与原 `SnapMode` 构造及 `UISnapWidget.cpp` 注释一致）。
- 提供：`snapMode()`、`restriction()`、`setSnapMode(mode)`（变化时持久化 `/Snap/*` 并 emit `snapModeChanged(m_snapMode)`）、`toggleSnapFree()` / `toggleSnapGrid()` / `toggleSnapEndpoint()` / `toggleSnapOnEntity()` / `toggleSnapCenter()` / `toggleSnapMiddle()` / `toggleSnapIntersection()`、`setRestriction(...)`、`toggleOrthogonal()`。
- 通过构造参数 `bool persistToSettings = true` 允许单元测试传 `false`，避免污染本机配置。

#### (6) `CoreCommands`（`src/application/CoreCommands.h/.cpp`）

提供 RAII 守卫 `CoreCommandsScope`（构造时向 `CommandRegistry` 注册全部宿主内置命令，析构时精确注销，便于单测隔离）：

| 命令 ID | 类型 | Scope | Interrupt | `recordInHistory` | `isChecked` | 行为 |
|---|---|---|---|---|---|---|
| `edit.kill_all` | Instant | `View` | `KeepAll` | `false` | 无 | 调 `ctx.host->killAllActions()`；若未被否决则 `ctx.selection->clear()` 并刷新状态栏选中数 |
| `snap.free` | Instant | `Application` | `KeepAll` | `false` | `settings.snapMode().snapFree` | `settings.toggleSnapFree()` |
| `snap.grid` | Instant | `Application` | `KeepAll` | `false` | `settings.snapMode().snapGrid` | `settings.toggleSnapGrid()` |
| `snap.endpoint` | Instant | `Application` | `KeepAll` | `false` | `settings.snapMode().snapEndpoint` | `settings.toggleSnapEndpoint()` |
| `snap.on_entity` | Instant | `Application` | `KeepAll` | `false` | `settings.snapMode().snapOnEntity` | `settings.toggleSnapOnEntity()` |
| `snap.center` | Instant | `Application` | `KeepAll` | `false` | `settings.snapMode().snapCenter` | `settings.toggleSnapCenter()` |
| `snap.middle` | Instant | `Application` | `KeepAll` | `false` | `settings.snapMode().snapMiddle` | `settings.toggleSnapMiddle()` |
| `snap.intersection` | Instant | `Application` | `KeepAll` | `false` | `settings.snapMode().snapIntersection` | `settings.toggleSnapIntersection()` |
| `restrict.nothing` | Instant | `Application` | `KeepAll` | `false` | `restriction == RestrictNothing` | `settings.setRestriction(RestrictNothing)` |
| `restrict.orthogonal` | Instant | `Application` | `KeepAll` | `false` | `restriction == RestrictOrthogonal` | `settings.setRestriction(RestrictOrthogonal)` |
| `restrict.horizontal` | Instant | `Application` | `KeepAll` | `false` | `restriction == RestrictHorizontal` | `settings.setRestriction(RestrictHorizontal)` |
| `restrict.vertical` | Instant | `Application` | `KeepAll` | `false` | `restriction == RestrictVertical` | `settings.setRestriction(RestrictVertical)` |
| `restrict.toggle_orthogonal` | Instant | `Application` | `KeepAll` | `false` | `restriction == RestrictOrthogonal` | `settings.toggleOrthogonal()`（并经 `HOSTUISERVICE->commandMessage(...)` 输出开/关提示） |
| `view.grid` | Instant | `Document` | `KeepAll` | `false` | `q.document->isGridOn()` | 切换 `ctx.document->setGridOn(!on)`，并遍历 `IDocumentManager::documentViews()` 仅重绘属于 `ctx.document` 的视图 |

> **关键设计决定**：保留 `edit.kill_all`、`snap.*`、`restrict.*` 这些既有字符串 ID，不强行重命名为 `core.*`。原因是 `Commands::legacyCommandId()`（`Commands.cpp:120, 200-211`）、用户目录已迁移的 `keyconfig.xml` 和 `test_keyconfig.cpp` 已依赖这些稳定 ID；直接把它们纳入 `CommandRegistry` 可实现 100% 配置兼容。

#### (7) `CommandDispatcher`（`src/application/CommandDispatcher.h/.cpp`）

继承 `QObject`，构造参数 `(IDocumentManager* documents = nullptr, CommandRegistry& registry = CommandRegistry::instance(), QObject* parent = nullptr)`：

```cpp
enum class DispatchStatus
{
    Executed,          ///< 即时命令已执行
    Started,           ///< 交互命令已在目标视图命令总线启动
    NotFound,          ///< 命令 ID 未注册
    Disabled,          ///< 不满足 Scope 或 canExecute
    NoTargetView,      ///< 交互命令没有可用的目标 ICommandHost
    BlockedByInterrupt,///< 被前序打断检查否决（EndAll / EndUninterruptible）
    RejectedByFactory  ///< 交互命令工厂返回空指针
};

struct CommandRequest
{
    QString commandId;
    CommandArgs args;
    ICommandHost* targetHost = nullptr; ///< 为空时使用 IDocumentManager 当前活动上下文
};
```

- **执行流程**：
  1. 查 `m_registry.kind(request.commandId)`，若为 `None` 返回 `NotFound`。
  2. 组装 `CommandQueryContext qctx` 与 `CommandContext ctx`：
     - 若 `request.targetHost` 非空，从 `targetHost` 取 `document()`、`view()`、`selection()`、`host`；
     - 否则若 `m_documents` 非空，取 `currentDocument()`、`currentDocumentView()`、`currentSelection()`、`currentCommandHost()`；
     - 两者皆空时指针为 `nullptr`（允许 `Application` 作用域的即时命令在无文档/无宿主测试中正常执行）。
     - 填入 `ctx.args = request.args`。
  3. 校验 `m_registry.canExecute(request.commandId, qctx)`：不通过返回 `Disabled`。
  4. 分支：
     - **`CommandKind::Exclusive`**：
       - 无 `ctx.host` 返回 `NoTargetView`。
       - 若 `m_registry.exclusiveInterrupt(id) == ExclusiveInterrupt::EndAll`，先调 `ctx.host->prepareInstantCommand(InstantInterrupt::EndAll)`，返回 `false` 时返回 `BlockedByInterrupt`。
       - 调 `m_registry.createCommand(id, ctx)`，为空返回 `RejectedByFactory`。
       - 调 `ctx.host->startCommand(std::move(cmd))`；失败（被当前命令否决或激活失败）返回 `BlockedByInterrupt`；成功则按 `recordInHistory` 更新 `m_lastCommandId`，发出 `commandDispatched` 与 `commandStatesChanged`，返回 `Started`。
     - **`CommandKind::Instant`**：
       - 若 `ctx.host` 非空，先调 `ctx.host->prepareInstantCommand(m_registry.instantInterrupt(id))`，返回 `false` 时返回 `BlockedByInterrupt`。
       - 调 `m_registry.runInstant(id, ctx)`；按 `recordInHistory` 更新 `m_lastCommandId`，发出 `commandDispatched` 与 `commandStatesChanged`，返回 `Executed`。
- **状态查询**：`canExecute(commandId)`、`isChecked(commandId)`、`lastCommandId()`、`notifyStatesChanged()`（供外部事件触发全量 UI 绑定刷新）。

#### (8) `CommandLineController`（`src/application/CommandLineController.h/.cpp`）

继承 `QObject`（为了 `Q_OBJECT` / `tr()` 上下文支持 `"escape"` 翻译），依赖 `CommandDispatcher&`、`IDocumentManager*`、`Commands&`：

```cpp
enum class CommandLineOutcome
{
    HandledByActiveCommand, ///< 被当前活动命令或编辑模式消费（含 escape 回退与坐标错误提示）
    Dispatched,             ///< 已解析为命令并派发（含透明命令与重复上条命令）
    ClaimedUnregistered,    ///< keyconfig.xml 认领了该别名但对应命令未注册（扩展未加载），保持静默
    EmptyHandled,           ///< 空输入已处理（切换自由捕捉或重复上条命令）
    Unknown                 ///< 未识别（由命令行控件决定是否提示 "Unknown command"）
};
```

- **`submit(const QString& rawInput)` 解析顺序**：
  1. 若 `rawInput.isEmpty()`：
     - 查 `DMSETTINGS->readNumEntry("/Keyboard/ToggleFreeSnapOnSpace", true)`：为真时派发 `"snap.free"` 并返回 `EmptyHandled`；
     - 为假且当前有活动视图但无活动命令且 `!m_dispatcher.lastCommandId().isEmpty()` 时，派发 `m_dispatcher.lastCommandId()` 并返回 `Dispatched`；
     - 否则返回 `EmptyHandled`。
  2. 取当前 `ICommandHost* host = m_documents ? m_documents->currentCommandHost() : nullptr`。
  3. 识别 `escape`（`rawInput.toLower() == tr("escape", "escape, go back from action steps")`）：若 `host` 非空调 `host->back()`，返回 `HandledByActiveCommand`。
  4. **透明命令前缀**：若 `rawInput.startsWith(QLatin1Char('\''))` 且长度 > 1：
     - 去掉前导 `'` 后按“先 `Commands::cmdToCommand`、后 `CommandRegistry::commandForAlias`”解析出 `commandId`；
     - 仅当目标命令已注册为 `CommandKind::Instant` 且 `instantInterrupt == InstantInterrupt::KeepAll` 时，跳过活动命令消费直接调用 `m_dispatcher.dispatch(commandId)` 并返回 `Dispatched`（不打断正在运行的画线等交互命令）。
  5. **交给当前活动命令**：若 `host` 非空，构造 `GuiCommandEvent e(rawInput)`，调 `host->commandEvent(&e)`；若 `e.isAccepted()` 返回 `HandledByActiveCommand`。
  6. **按新命令解析**：
     - 查 `const QString configured = m_commands.cmdToCommand(rawInput)`；
     - 若 `!configured.isEmpty()`：
       - 若 `CommandRegistry::instance().hasCommand(configured)`：`m_dispatcher.dispatch(configured)`，返回 `Dispatched`；
       - 否则返回 `ClaimedUnregistered`（与原 `UIActionHandler::command()` 一致）。
     - 查 `const QString aliasId = CommandRegistry::instance().commandForAlias(rawInput)`；
     - 若 `!aliasId.isEmpty()`：`m_dispatcher.dispatch(aliasId)`，返回 `Dispatched`。
  7. 返回 `Unknown`。
- **关于原 `UIActionHandler::keycode()`**：业务代码零调用方，不再保留；命令行与别名解析统一走 `CommandLineController::submit()`，彻底修复原 `snap.free` 在命令行失效的历史缺陷。

#### (9) Shell 层薄绑定：`UICommandBinder` 与 `UIRibbonManager` 增强（`src/shell/`）

- **`UICommandBinder`**（新建 `src/shell/UICommandBinder.h/.cpp`）：
  - 接收 `CommandDispatcher&`，提供：
    - `bindAction(QAction* action, QString commandId, std::function<CommandArgs()> argsProvider = {})`
    - `bindButton(QAbstractButton* button, QString commandId, std::function<CommandArgs()> argsProvider = {})`
    - `refreshAll()`（使用 `QPointer` 自动跳过已销毁控件，用 `QSignalBlocker` 安全同步 `setEnabled(dispatcher.canExecute(id))` 与 `setChecked(*checked)`，绝不触发反馈循环）。
  - 连接 `CommandDispatcher::commandStatesChanged`、`DraftingSettings::snapModeChanged` 与 `AppEventBus` 的 `ActiveDocumentChangedEvent` / `DocumentHistoryChangedEvent` 到 `refreshAll()`。
- **`UIRibbonManager`**（`src/shell/UIRibbonManager.h/.cpp`）：
  - `CommandActivator` 简化为 `std::function<void(const QString& commandId)>`（移除 `QObject* source`），或直接接收 `CommandDispatcher&`。
  - `evaluateActivation()` 对带 `commandId` 的按钮，同时考虑 `def.enableFn` 与 `dispatcher.canExecute(commandId)`，并在 `dispatcher.isChecked(commandId)` 返回值时同步勾选状态。

---

## 3. 分步实施计划（6 个独立可提交步骤）

每一步都设计为**自包含的增量重构**：完成后必须编译通过、全量 `ctest` 通过、`check_layering.py` 通过。

---

### Step 1：补齐应用层基础设施契约（`ICommandHost`、`IDocumentManager`、`CommandArgs`、`CommandInfo` 元数据）

**目标**：在不改变任何运行时行为、保留 `UIActionHandler` 正常工作的前提下，把后续步骤依赖的应用层接口和元数据补全并测通。

**具体改动**：
1. `YiCAD/src/application/ICommandHost.h`：
   - 新增纯虚方法：`startCommand(std::unique_ptr<IExclusiveCommand>)`、`prepareInstantCommand(InstantInterrupt)`、`commandEvent(GuiCommandEvent*)`、`back()`、`killAllActions()`。
   - 检查前向声明（禁止在 `ICommandHost.h` 引入 `UIView.h` 或渲染实现头；`CommandRegistry.h` 已在 `application/`，引入 `InstantInterrupt` 合法）。
2. `YiCAD/src/application/view/UIView.h`：
   - 将上述 5 个方法标为 `override`（确认签名与 `GuiDocumentView` / `ICommandHost` 完全一致，无重载遮蔽）。
3. `YiCAD/src/application/framework/IDocumentManager.h` 与 `YiCAD/src/shell/ApplicationWindow.cpp`：
   - `IDocumentManager` 新增 `currentCommandHost()`、`commandHost(const GuiDocumentView*)`（默认返回 `nullptr`）和 `currentSelection()`。
   - `ApplicationWindowDocumentManager` 实现 `currentCommandHost()` 与 `commandHost(...)`（使用 `qobject_cast<UIView*>` 转 `ICommandHost*`）。
4. 新建 `YiCAD/src/application/CommandArgs.h`（纯头文件或配 `.cpp`）：
   - 实现键值参数包 `CommandArgs`，支持常用类型读写与 `QVariant` 底层存储。
5. `YiCAD/src/application/CommandRegistry.h/.cpp`：
   - 新增 `CommandScope`、`ExclusiveInterrupt`、`CommandQueryContext`。
   - `CommandContext` 增加 `CommandArgs args;`、`ICommandHost* host = nullptr;`（保留 `QObject* sender = nullptr;`）。
   - `CommandInfo` 增加 `std::optional<CommandScope> scope`、`ExclusiveInterrupt exclusiveInterrupt`、`canExecute`、`isChecked`、`recordInHistory`。
   - `CommandRegistry` 新增 `scope()`、`exclusiveInterrupt()`、`canExecute()`、`isChecked()`、`recordInHistory()`、`allCommandIds()`。
6. 单测：`tests/interaction/test_command_registry.cpp` 补充测试：
   - `CommandArgs` 读写与默认值；
   - `Exclusive` 默认 `Scope::View`、`Instant` 默认 `Scope::Application`；
   - 显式 `Scope::Document` / `Scope::View` + 自定义 `canExecute` + `isChecked` 判定。

**验收标准**：Debug/Release 构建通过；`python tools/check_layering.py` 通过；`ctest` 全量通过。

---

### Step 2：引入领域事件总线 `AppEventBus`，反转扩展对宿主的依赖

**目标**：建立 `AppEventBus` 并接入 `IExtensionContext`（扩展关闭自动退订）；彻底消灭 `UIActionHandler` 对 `"ext.text.selection_changed"` 和 `"ext.block.reenter_edit"` 的硬编码调用，同时修复切页重复 `connect(cmdChanged)` 缺陷，并解除 `TextExtension`/`BlockExtension` 对 `UIView.h` 的直接依赖。

**具体改动**：
1. 新建 `YiCAD/src/application/framework/AppEventBus.h` 与 `AppEventBus.cpp`：
   - 实现 2.2(4) 节定义的 4 种领域事件与 `AppEventBus`（含发布时快照防重入/迭代失效）。
2. `YiCAD/src/application/framework/IExtensionHost.h`、`IExtensionContext.h`、`ExtensionManager.cpp`：
   - `IExtensionHost` 新增 `virtual AppEventBus* eventBus() { return nullptr; }`。
   - `IExtensionContext` 新增 `onActiveDocumentChanged`、`onSelectionChanged`、`onDocumentHistoryChanged`、`onDocumentClosing`。
   - `ExtensionScopedContext` 记录所有返回的 `EventSubscriptionId`，在 `ExtensionManager::Shutdown()` 中 `OnShutdown()` 之后调用 `releaseSubscriptions()` 自动退订。
3. `YiCAD/src/shell/ApplicationWindow.h/.cpp` 与 `YiCAD/src/shell/UITabDrawWidget.h/.cpp`：
   - `ApplicationWindow` 持有 `std::unique_ptr<AppEventBus> m_eventBus;`（先于 `m_pTabDrawWidget` 与扩展初始化，**晚于 `ExtensionManager::Shutdown()` 销毁**）；`ApplicationWindowExtensionHost::eventBus()` 返回它。
   - `UITabDrawWidget` 接收 `AppEventBus&`：
     - 在 `createMdiWindow()`（每份图纸仅连一次）连接 `view->selectedChanged` → `eventBus.publish(SelectionChangedEvent{...})`；连接 `document->getCmdManager()->cmdChanged` → `eventBus.publish(DocumentHistoryChangedEvent{...})`；
     - 在 `setChangeTabDrawArea()` / `tabClearEvent()` 发布 `ActiveDocumentChangedEvent`；
     - 在 `doClose()` 发布 `DocumentClosingEvent`。
   - 状态栏选中实体数更新（原在 `UIActionHandler::slotSecectedChanged()` 中）改为在 `ApplicationWindow` 订阅 `SelectionChangedEvent` 和 `ActiveDocumentChangedEvent` 更新 `HOSTUISERVICE->updateSelectionWidget(...)`。
4. 改造 `YiCAD/src/extensions/text/TextExtension.cpp`（及 `.h` 注释）：
   - 删除 `"ext.text.selection_changed"` 伪命令注册；
   - 在 `OnRegister` 中改为 `ctx.onSelectionChanged(...)`，通过 `event.host->commandBus()` 判断无活动命令后启动 `ModifyMTextCommand`；
   - 删除 `#include "UIView.h"`。
5. 改造 `YiCAD/src/extensions/block/BlockExtension.cpp`（及 `.h`、`BlockEditTool.h` 注释）：
   - 删除 `"ext.block.reenter_edit"` 伪命令注册；
   - 在 `OnRegister` 中改为 `ctx.onDocumentHistoryChanged(...)`，**一并处理重入与退出两条分支**：
     - `editingBlock && !bus->editMode()` → `std::make_unique<BlockEditTool>(*event.host)` + `bus->enterEditMode(...)` + `reenter(editingBlock)`；
     - `!editingBlock && bus->editMode()` → `bus->exitEditMode()`。
   - `ext.block.insert` 的工厂中把 `qobject_cast<UIView*>` 改为使用 `c.host->prepareInstantCommand(InstantInterrupt::EndAll)`（同步让 `UIActionHandler::activateCommand` 在构造 `CommandContext` 时填好 `ctx.host = qobject_cast<UIView*>(m_pView)`）；Step 4 再迁到声明式 `ExclusiveInterrupt::EndAll`。
   - 删除 `#include "UIView.h"`。
6. 清理 `YiCAD/src/shell/UIActionHandler.h/.cpp`：
   - 删除 `slotSecectedChanged()`、`slotCmdStateChanged()`，删除 `set_document()` 中的 `connect(cmdChanged)`，删除 `UITabDrawWidget.cpp:552` 的 `connect(view, selectedChanged, m_pActionHandler, ...)`。
7. 单测：新增 `tests/interaction/test_app_event_bus.cpp`（登记到 `tests/interaction/CMakeLists.txt`）：
   - 订阅与发布、回调中安全退订、扩展 `Shutdown` 自动退订；
   - 核实 `CommandRegistry` 不再包含 `"ext.text.selection_changed"` 与 `"ext.block.reenter_edit"`；
   - 验证 `TextExtension` 选区事件和 `BlockExtension` 历史事件行为（重入/退出块编辑）。
   - 检查既有测试若有引用旧钩子命令 ID 的一并更新。

**验收标准**：全仓库 `git grep` 不再出现 `ext.text.selection_changed` 与 `ext.block.reenter_edit`；`TextExtension.cpp` 和 `BlockExtension.cpp` 不再包含 `UIView.h`；编译、`check_layering.py`、全量 `ctest` 通过。

---

### Step 3：引入 `DraftingSettings` 与 `CoreCommands`，反转捕捉/约束/网格状态归属

**目标**：让 `DraftingSettings` 成为捕捉与约束的单一真值，把 `edit.kill_all`、`snap.*`、`restrict.*`、`view.grid` 全部正规注册进 `CommandRegistry`，让 `UISnapWidget` 和 `UIBottomWidget` 变成纯视图。

**具体改动**：
1. 新建 `YiCAD/src/application/DraftingSettings.h` 与 `DraftingSettings.cpp`：
   - 实现 2.2(5) 节规格（构造可选 `persistToSettings`，加载 `/Snap/*`，保持 `snapFree = true` 默认值，修改时持久化并发 `snapModeChanged`）。
2. 新建 `YiCAD/src/application/CoreCommands.h` 与 `CoreCommands.cpp`：
   - 实现 RAII 类 `CoreCommandsScope`（注册与析构注销 2.2(6) 节全部 14 条命令）。
   - `edit.kill_all`：调 `ctx.host->killAllActions()`，若返回 `true` 则清空 `ctx.selection` 并调用 `HOSTUISERVICE->updateSelectionWidget(0)`（若 `ctx.selection` 非空）。
   - `view.grid`：切换 `ctx.document->setGridOn(!on)`，遍历 `IDocumentManager::documentViews()` 仅对 `v->getDocument() == ctx.document` 的视图调 `v->redraw()`。
3. 接入 `ApplicationWindow`、`UITabDrawWidget`、`UISnapWidget`、`UIBottomWidget`：
   - `ApplicationWindow` 持有 `DraftingSettings` 与 `CoreCommandsScope`（析构顺序：`CoreCommandsScope` 早于 `DraftingSettings` 销毁）。
   - `ApplicationWindow` 连接 `DraftingSettings::snapModeChanged`：遍历 `IDocumentManager::documentViews()` 对每个视图调用 `setDefaultSnapMode(mode)`。
   - `UITabDrawWidget` 接收 `DraftingSettings&`：在 `createMdiWindow()` 初始化视图时调用 `view->setDefaultSnapMode(m_draftingSettings.snapMode())`；**删除 `UITabDrawWidget.cpp` 里 4 处从底部捕捉栏倒读的 `m_pActionHandler->slotSetSnaps(...)`（`:408, :620, :654, :869`）**。
   - `UISnapWidget` 改为接收 `DraftingSettings&` 和命令激活回调（`std::function<void(const QString&)>`，Step 4 改为 `CommandDispatcher&`）：
     - 删除 `m_pActionHandler`、`DMSETTINGS` 读写、`getSnaps()` 状态真值角色；
     - 每个捕捉按钮的 `clicked` 触发对应 `snap.*` 命令（`snap.grid`、`snap.endpoint`、`snap.on_entity`、`snap.center`、`snap.middle`、`snap.intersection`）；
     - 监听 `DraftingSettings::snapModeChanged` 统一刷新按钮 `setChecked`（带 `QSignalBlocker`）与打勾图标，并在构造末尾按 `m_draftingSettings.snapMode()` 初始化一次 UI。
   - `UIBottomWidget`：
     - 正交按钮改为点击触发 `"restrict.toggle_orthogonal"`，监听 `DraftingSettings::snapModeChanged` 刷新 `m_pOrthogonalBtn->setChecked(...)`（带 `QSignalBlocker`）；
     - 网格按钮改为点击触发 `"view.grid"`，监听 `AppEventBus` 的 `ActiveDocumentChangedEvent` 及 `view.grid` 执行结果刷新 `m_pGridBtn->setChecked(doc ? doc->isGridOn() : false)`（带 `QSignalBlocker`）。
4. 瘦身 `UIActionHandler`：
   - 删除 `runBuiltinCommand()`、`slotEditKillAllActions()`、`slotSnap*()`、`slotRestrict*()`、`slotSetSnaps()`、`getSnaps()`、`getSnapRestriction()`、`disableSnaps()`、`disableRestrictions()`、`slotViewGrid()`、`redrawAll()`、`updateGrids()`、`setSnapToolBar()`、`setMdiArea()`、`m_pSnapToolbar`、`m_pDrawingArea`。
   - `runKeyconfigCommand()` 简化为直接查 `CommandRegistry::instance().hasCommand(commandId)` 再 `activateCommand(commandId)`。
   - `command()` 中空字符串切自由捕捉改调 `activateCommand(QStringLiteral("snap.free"))`。
5. 单测：
   - 新增 `tests/interaction/test_drafting_settings_and_core_commands.cpp`（登记到 `tests/interaction/CMakeLists.txt`）：验证 `DraftingSettings` 状态变更与信号、`CoreCommandsScope` 注册/注销、全部 14 条命令的 `Scope`/`isChecked`/执行效果（零 `QWidget` 依赖）。
   - 更新 `tests/interaction/test_command_dispatch.cpp` 中“结束全部命令是宿主处理的内置命令”用例（开启 `CoreCommandsScope`，断言 `"edit.kill_all"` 现已正式注册在 `CommandRegistry` 中）。

**验收标准**：编译、`check_layering.py`、全量 `ctest` 通过；`UISnapWidget` 不再包含 `UIActionHandler.h` 且不再直接读写 `DmSettings`。

---

### Step 4：引入 `CommandDispatcher` 与 `CommandLineController`（纯 `application/` 层）

**目标**：建立无 UI 依赖的全局命令路由器与命令行解释器，将全部命令触发入口和命令行从 `UIActionHandler` 迁移过来。

**具体改动**：
1. 新建 `YiCAD/src/application/CommandDispatcher.h` 与 `CommandDispatcher.cpp`：
   - 完整实现 2.2(7) 节规格（仅包含 `application/`、`render/view/`、`model/` 与 Qt Core 头文件，**严禁包含 `UIView.h` 或任何 `ui/`/`shell/` 头文件**）。
2. 新建 `YiCAD/src/application/CommandLineController.h` 与 `CommandLineController.cpp`：
   - 完整实现 2.2(8) 节规格（含透明命令前缀 `'`、空输入策略、`escape` 翻译、活动命令消费、`keyconfig.xml` 优先于注册表别名、认领未注册静默处理）。
3. 声明式元数据补齐（消除残留特判）：
   - `YiCAD/src/extensions/edit/EditExtension.cpp`：
     - `ext.edit.undo`：`.scope = CommandScope::Document`, `.recordInHistory = false`, `.canExecute` 检查 `doc->getCmdManager()` 是否有可撤销项（调用 `getCmdData` 或在 `CmdManager` 补只读 `canUndo()`/`canRedo()` 辅助）；
     - `ext.edit.redo`：同上检查重做栈。
   - `YiCAD/src/extensions/block/BlockExtension.cpp`：
     - `ext.block.insert`：改用 `.exclusiveInterrupt = ExclusiveInterrupt::EndAll`，简化工厂函数为 `exclusiveCommandFactory<BlockInsertCommand>()`。
   - `YiCAD/src/extensions/file/FileExtension.cpp`：
     - `ext.file.save` / `ext.file.save_as` 标明 `.scope = CommandScope::Document`；`ext.file.new` / `ext.file.open` / `ext.file.export_image` 标明 `.scope = CommandScope::Application`；`recordInHistory = false`。
4. 切换壳层入口到 `CommandDispatcher` & `CommandLineController`：
   - `ApplicationWindow` 持有 `CommandDispatcher` 与 `CommandLineController`（构造顺序：`IDocumentManager` → `AppEventBus` → `DraftingSettings` → `CoreCommandsScope` → `CommandDispatcher` → `CommandLineController` → `UIRibbonRegistry` → 扩展注册 → `UIRibbonManager`；析构前确保 `ExtensionManager::Shutdown()` 先运行）。
   - `ApplicationWindowExtensionHost::activateCommand()` 改调 `m_dispatcher->dispatch(commandId)`（返回 `status != DispatchStatus::NotFound`）。
   - `UIRibbonManager` 激活回调改为调用 `CommandDispatcher`（Step 4 过渡期暂保留 `source` 透传到 `CommandContext::sender`，Step 5 彻底移除 `sender`）。
   - `ApplicationWindow` 快捷键（Ctrl+X/C/V/N/O/S/Z/Y、Delete）、快速访问栏（**含 `actOpen` 改走 `ext.file.open`，`m_pActUndo` 改走 `ext.edit.undo`**）、`UITabDrawWidget` 新建标签按钮、图层面板工具按钮、底部状态栏与捕捉栏全部改走 `CommandDispatcher`。
   - `UICommandWidget`：`setActionHandler(UIActionHandler*)` 替换为 `setCommandLineController(CommandLineController*)`，回车改为调用 `submit(m_LineText)`，仅在返回 `CommandLineOutcome::Unknown` 且非坐标（不含 `,` 且不以 `@` 开头）时提示 `tr("Unknown command")`。
5. 更新 `tests/interaction/test_command_dispatch.cpp`：
   - 彻底脱离 `UIActionHandler.h`（不再包含任何 `shell/` 头文件！）；
   - 完整测试 `CommandDispatcher`（全部 `DispatchStatus`、`ExclusiveInterrupt::EndAll`、`lastCommandId`）与 `CommandLineController`（活动命令优先、透明命令 `'` 不打断活动命令、`escape`、`keyconfig.xml` 优先于注册表别名、认领未注册、`snap.free` 与 `edit.kill_all` 命令行执行、空输入行为）。

**验收标准**：`UIActionHandler` 在主程序业务路径中已零调用；编译、`check_layering.py`、全量 `ctest` 通过。

---

### Step 5：用结构化 `CommandArgs` 替换 `CommandContext::sender`，并引入统一命令绑定（`UICommandBinder` + `UIRibbonManager` 联动）

**目标**：彻底切断 UI 控件指针向命令层的泄漏，完成 `CommandArgs` 闭环，让 Ribbon、快速访问栏和底部开关的 Enabled/Checked 状态由命令元数据统一驱动。

**具体改动**：
1. 改造图层命令参数传递：
   - `YiCAD/src/extensions/layer/LayerExtension.cpp`：
     - `layerOf(const CommandContext& ctx)` 改为从 `ctx.args.string(QStringLiteral("layerName"))` 查找图层（不再调用 `ComboBoxData::layerNameOf(ctx.sender)`）；
     - 删除 `#include "CustomComboboxItem.h"`（若无其他使用）；
     - 为全部图层命令声明 `.scope = CommandScope::Document`、`.recordInHistory = false`。
   - `YiCAD/src/shell/ApplicationWindow.cpp`（`initLayerComboboxItem`）：
     - `btnOn`/`btnLock`/`btnPrint`/`btnColor`/`labelName`/`btnDelete` 点击时动态取 `data->getLayerName()` 构造 `CommandArgs{{QStringLiteral("layerName"), data->getLayerName()}}` 派发（**切勿按值捕获构造时的 `layerName` 局部变量，防止图层重命名后失效！**）；
     - 删除 `data->tagButtons()` 调用。
   - `YiCAD/src/ui/CustomComboboxItem.h/.cpp`：
     - 删除 `ComboBoxData::tagButtons()` 与 `ComboBoxData::layerNameOf()`（先 `git grep` 确认全仓库无其他引用）。
2. 清理 `CommandContext::sender`：
   - 从 `YiCAD/src/application/CommandRegistry.h` 删除 `CommandContext::sender` 字段；
   - 简化 `UIRibbonManager::CommandActivator` 为 `std::function<void(const QString& commandId)>`（或直接持 `CommandDispatcher*`）；
   - 清理 `CommandDispatcher` 中透传 `sender` 的过渡代码。
3. 引入 `YiCAD/src/shell/UICommandBinder.h/.cpp` 并增强 `UIRibbonManager`：
   - 实现 `UICommandBinder`（见 2.2(9) 节）：绑定 `QAction` / `QAbstractButton` 到 `commandId`，响应 `CommandDispatcher::commandStatesChanged`、`DraftingSettings::snapModeChanged`、`AppEventBus` 的 `ActiveDocumentChangedEvent` & `DocumentHistoryChangedEvent` 统一刷新 `setEnabled` / `setChecked`（使用 `QSignalBlocker`）。
   - 增强 `UIRibbonManager::evaluateActivation()`：对带 `commandId` 的 Ribbon 按钮，若配置了 `CommandDispatcher`，将 `dispatcher->canExecute(commandId)` 与可选 `def.enableFn` 取逻辑与作为最终启用态，并同步 `isChecked`。
   - 将快速访问栏（新建/打开/保存/另存为/撤销/重做）和底部状态栏正交/网格按钮接入 `UICommandBinder`（保留 `ApplicationWindow::updateUndoRedo()` 对撤销/重做按钮文案如 `"Undo: Draw Line"` 的更新，使可用性与文案同步一致）。
4. 单测：
   - 在 `tests/interaction/` 新增/补充用例：直接构造 `CommandArgs{{QStringLiteral("layerName"), ...}}` 驱动 `ext.layer.freeze`/`lock`/`print`/`activate`/`delete`（零 Qt 控件依赖）；测试 `ext.edit.undo`/`redo` 在空栈与非空栈时的 `canExecute`；测试 `UIRibbonManager` 或 `CommandDispatcher` 的 `isChecked` 状态联动。

**验收标准**：全仓库无 `CommandContext::sender`、`ComboBoxData::layerNameOf`、`ComboBoxData::tagButtons`；编译、`check_layering.py`、全量 `ctest` 通过。

---

### Step 6：彻底删除 `UIActionHandler` 与全面收尾验收

**目标**：移除遗留文件、清理全部过期引用/注释/翻译，并完成全量构建、测试与安装态运行验证。

**具体改动**：
1. 全仓库检索确认零代码引用：`git grep -n -E "UIActionHandler|getActionHandler|m_pActionHandler" -- YiCAD/ tests/`。
2. 删除 `YiCAD/src/shell/UIActionHandler.h` 和 `YiCAD/src/shell/UIActionHandler.cpp`。
3. 清理壳层头文件与成员残留：`ApplicationWindow.h/.cpp`、`UIBottomWidget.h/.cpp`、`UISnapWidget.h/.cpp`、`UICommandWidget.h/.cpp`、`UITabDrawWidget.h/.cpp`。
4. 更新过时注释与文档：
   - `YiCAD/CMakeLists.txt`（注释中提及 `UIActionHandler` 之处改为 `CommandDispatcher`/`CommandLineController`/`DraftingSettings`/`AppEventBus`）；
   - `CommandRegistry.h`、`Commands.h`、`UIView.h/.cpp`、`BlockEditTool.h`、`BlocksEditCommand.cpp`、`PluginUiAdapter.cpp`、`tests/interaction/CMakeLists.txt` 中的过时注释；
   - `AGENTS.md`（若提及 `UIActionHandler` 则同步更新）。
5. 刷新翻译：
   - 运行 `cmake --build --preset Release --target update_translations`；
   - 检查 `YiCAD/ts/YiCAD_zh_cn.ts`：确认原 `UIActionHandler` 上下文下的 `"escape"` 词条已迁移至 `CommandLineController` 上下文并填好对应中文翻译，清理已消失上下文。
6. 全量验证：
   - `cmake --build --preset Release`（及 Debug，若已配置）
   - `python tools/check_layering.py`
   - `ctest --test-dir build/Release -C Release --output-on-failure`
   - `cmake --install build/Release --config Release`
   - 按第 6.2 节人工回归清单核对 `build/Release/bin/YiCAD.exe`。

---

## 4. 关键设计决策表（防后续会话反复摇摆）

| 决策点 | 结论 | 理由 |
|---|---|---|
| `ExclusiveCommandBus` 要不要改名或合并进 `CommandDispatcher`？ | **不合并、不改名** | 两者正交：`CommandDispatcher` 是应用级全局路由（含即时/透明命令与作用域鉴权），`ExclusiveCommandBus` 是单视图内互斥交互命令 + 编辑模式生命周期状态机，且沿用 DS 命名与现有文档一致 |
| 宿主内置命令 ID（`edit.kill_all`、`snap.*`、`restrict.*`）要不要改成 `core.*`？ | **保留原 ID** | 已写入 `Commands::legacyCommandId()`、用户目录迁移后的 `keyconfig.xml` 与 `test_keyconfig.cpp`，保留原 ID 即可零配置迁移成本纳入 `CommandRegistry` |
| `UIView` 如何暴露给 `application/` 的 `CommandDispatcher`？ | **扩展 `ICommandHost`** | `tools/check_layering.py` 严禁 `application/` 非 `view/` 文件包含 `UIView.h`；`UIView` 已实现 `ICommandHost`，扩展该接口最干净且顺手解耦 `TextExtension` 和 `BlockExtension` |
| `UIActionHandler::keycode()` 要不要保留？ | **删除** | 业务代码已零调用方；别名统一由 `CommandLineController::submit()` 解析，`test_command_dispatch.cpp` 同步迁至测试 `submit()` 与 `dispatch()` |
| 原先 `snap.free` 命令行失效的“既有缺陷”要不要保留？ | **修复（行为统一）** | 该缺陷源自旧 `commandLineActions()` 漏项；现在 `snap.free` 正规进入 `CommandRegistry`，命令行与按钮/快捷键行为自然一致 |
| `CommandInfo::scope` 未显式填写时的默认值？ | `Exclusive → View`，`Instant → Application` | 100% 兼容现有所有扩展、插件命令及无文档单测，只需给需要文档/视图的即时命令按需声明 `Document`/`View` |
| 透明命令如何进入？ | 命令行前导 `'` + 仅允许 `Instant` 且 `InstantInterrupt::KeepAll` | 既支持 AutoCAD 风格的画线中途 `'zoom`/`'snap` 不打断当前命令，又不会把复杂的可重入交互工具栈过早引入 `ExclusiveCommandBus` |

---

## 5. 必须规避的陷阱与不变量（Pitfalls）

1. **`check_layering.py` 红线**：`src/application/` 中除 `src/application/view/` 以外的任何 `.h`/`.cpp` 绝对不能 `#include "UIView.h"`；全 `YiCAD/src/` 不能有重名头文件。
2. **析构顺序铁律**：`ApplicationWindow` 析构时必须先 `ExtensionManager::Shutdown()`，再销毁 `CommandLineController`、`CommandDispatcher`、`CoreCommandsScope`、`DraftingSettings`、`AppEventBus`、`IDocumentManager`（因为扩展 `OnShutdown()` 期间可能还会触发命令或退订事件）。
3. **事件发布防迭代器失效**：`AppEventBus::publish()` 必须在遍历前拷贝订阅列表快照，防止回调内部触发退订、关闭文档或卸载扩展导致崩溃。
4. **图层重命名后 `CommandArgs` 过期坑**：`ApplicationWindow::initLayerComboboxItem()` 的按钮点击 lambda 必须**实时读取 `data->getLayerName()`**，绝不能按值捕获构造时的 `QString layerName`，否则用户重命名图层后再点该行冻结/锁定/颜色/删除按钮会找不到图层。
5. **按钮状态同步死循环**：`UISnapWidget`、`UIBottomWidget`、`UICommandBinder` 在响应状态变化调用 `setChecked()` 时必须使用 `QSignalBlocker`（且按钮只连接 `clicked` 而非 `toggled`），避免 UI 刷新反过来再次 `dispatch`。
6. **`DraftingSettings` 污染本机配置**：`DraftingSettings` 默认读取/写入 `DMSETTINGS` 的 `/Snap/*`，但构造函数必须提供 `persistToSettings = false` 选项给单元测试使用；同时加载 `/Snap/*` 时保持 `snapFree = true` 不被覆盖。
7. **`CommandRegistry` 单例跨用例污染**：`CoreCommandsScope` 必须是 RAII，在测试结束后自动注销这 14 条命令，避免影响 `test_interaction` 同进程内其他测试用例（特别是断言初始未注册状态的用例）。
8. **无文档（关闭全部标签页）边界**：所有图纸关闭后，`IDocumentManager::currentDocument()` / `currentDocumentView()` / `currentCommandHost()` 均为 `nullptr`。`CommandDispatcher`、`CommandLineController`、`UICommandBinder`、`UIBottomWidget`、`UICommandWidget` 在此状态下被输入或点击都必须空指针安全。
9. **翻译上下文迁移**：`"escape"` 从 `UIActionHandler` 搬到 `CommandLineController` 后，必须更新 `YiCAD/ts/YiCAD_zh_cn.ts`，否则中文界面下命令行输入翻译后的 escape 词会失效。
10. **Qt MOC 与静态库**：新增带 `Q_OBJECT` 的类在 `src/application/` 中，CMake `AUTOMOC` 会自动处理（该库已被 `YiCadShell` 与测试直接链接），但不要在头文件中放未实现的信号/槽或忘写 `Q_OBJECT`。
11. **运行态必须先安装**：按 `AGENTS.md`，验证 `YiCAD.exe` 前必须执行 `cmake --install build/<config> --config <config>`，否则缺少编译后的 shader 导致画布空白。

---

## 6. 全量测试与回归核对清单

### 6.1 每步必跑的自动化检查

```powershell
cmake --build --preset Release
python tools/check_layering.py
ctest --test-dir build/Release -C Release --output-on-failure
```

### 6.2 Step 6 完成后的安装态手工交互核对

先运行 `cmake --install build/Release --config Release`，再启动 `build/Release/bin/YiCAD.exe` 逐项确认：

- [x] 启动后默认图纸正常显示，Ribbon 各类目按钮点击可启动对应绘图/修改/标注/块/文字/填充/选项命令。
- [x] 关闭所有图纸标签页后：新建、打开仍可用；保存、另存为、撤销、重做及绘图类按钮自动灰置；在命令行输入文字或空格不崩溃。
- [x] 快速访问栏：新建、打开（在块编辑中点打开会先提示保存且取消时能中止打开）、保存、另存为、撤销、重做均正常，撤销/重做文案与灰置状态随操作实时更新。
- [ ] 命令行：输入别名（如 `l`、`c`）、输入坐标绘制直线、按 `escape` 回退、按 `Esc` 清空选择并结束命令；画线中途输入透明命令（如 `'snap` 或点击正交/捕捉开关）不打断当前画线。（核心已过；默认配置缺少 `'snap` 等别名，详见第 9 节）
- [ ] 捕捉栏与底部状态栏：点击捕捉项、正交、网格按钮均生效，通过命令行切换捕捉/正交时界面勾选态同步更新；新建/切换标签页后，新画布继承当前捕捉设置，网格按钮随当前文档的 `$GRIDMODE` 刷新。（按钮与多标签页已过；默认配置缺少 `snap.*`/`restrict.*` 命令行别名，详见第 9 节）
- [x] 图层下拉框：切换冻结、锁定、打印、改色、设为当前、删除图层正常；**重命名某图层后**再点击该行冻结/改色/删除仍作用于正确图层。
- [ ] 选区与文字扩展：选中单个多行文字时弹出多行文字属性面板，取消选择或多选不同图层实体时收起，底部选中数量实时更新。（单选/取消/空闲跨层多选已过；面板已打开后再追加异图层实体未自动收起，详见第 9 节）
- [x] 块编辑与撤销/重做：进入块编辑 → 编辑内容 → 保存退出 → 撤销回到块编辑（块编辑模式与选项条自动恢复）→ 重做离开块编辑（编辑模式自动收起）。
- [ ] 插件命令（若加载示例插件）：Ribbon 按钮与命令行 `pluginId/commandId` 均可正常触发。（本机 `demo.xml` 指向 DXF 插件，未加载示例插件，详见第 9 节）

---

## 7. 给新 AI 会话的启动提示词模板

每次开启新的 AI 会话实现下一步时，可直接发送：

> 请先阅读 `AGENTS.md` 与 `doc/COMMAND_DISPATCH_REFACTOR_PLAN.md`（特别注意第 0 节约定、第 5 节陷阱和第 9 节已有执行记录），然后**仅实现其中的 Step X**。完成后跑完本步要求的构建、`python tools/check_layering.py` 与 `ctest`，并更新 `doc/COMMAND_DISPATCH_REFACTOR_PLAN.md` 第 9 节的执行记录。

---

## 8. 预期涉及文件清单总览

- **新增（`src/application/` 与 `src/application/framework/`）**：
  - `YiCAD/src/application/CommandArgs.h`
  - `YiCAD/src/application/DraftingSettings.h` / `.cpp`
  - `YiCAD/src/application/CoreCommands.h` / `.cpp`
  - `YiCAD/src/application/CommandDispatcher.h` / `.cpp`
  - `YiCAD/src/application/CommandLineController.h` / `.cpp`
  - `YiCAD/src/application/framework/AppEventBus.h` / `.cpp`
- **新增（`src/shell/`）**：
  - `YiCAD/src/shell/UICommandBinder.h` / `.cpp`
- **新增测试（`tests/interaction/`）**：
  - `tests/interaction/test_app_event_bus.cpp`
  - `tests/interaction/test_drafting_settings_and_core_commands.cpp`
- **删除**：
  - `YiCAD/src/shell/UIActionHandler.h`
  - `YiCAD/src/shell/UIActionHandler.cpp`
- **主要修改**：
  - `application/`：`ICommandHost.h`、`CommandRegistry.h/.cpp`、`view/UIView.h`、`framework/IDocumentManager.h`、`framework/IExtensionHost.h`、`framework/IExtensionContext.h`、`framework/ExtensionManager.cpp`
  - `model/`：`history/CmdManager.h`（若补 `canUndo`/`canRedo` 只读查询）
  - `ui/`：`CustomComboboxItem.h/.cpp`
  - `extensions/`：`text/TextExtension.cpp`、`block/BlockExtension.cpp`、`layer/LayerExtension.cpp`、`edit/EditExtension.cpp`、`file/FileExtension.cpp`
  - `shell/`：`ApplicationWindow.h/.cpp`、`UITabDrawWidget.h/.cpp`、`UIBottomWidget.h/.cpp`、`UISnapWidget.h/.cpp`、`UICommandWidget.h/.cpp`、`UIRibbonManager.h/.cpp`
  - 构建/翻译/测试：`YiCAD/CMakeLists.txt`、`YiCAD/ts/YiCAD_zh_cn.ts`、`tests/interaction/CMakeLists.txt`、`tests/interaction/test_command_registry.cpp`、`tests/interaction/test_command_dispatch.cpp`

---

## 9. 执行记录

> 每完成一步后，在此追加：日期、对应提交摘要、与原方案的偏差/补充、验证命令及结果。

- **Step 1**：已完成（2026-12-31）
  - **实现摘要**：
    - `YiCAD/src/application/ICommandHost.h`：新增 `startCommand`、`prepareInstantCommand`、`commandEvent`、`back`、`killAllActions` 5 个纯虚方法（仅前向声明 `GuiCommandEvent`、`IExclusiveCommand`、`enum class InstantInterrupt`）；`YiCAD/src/application/view/UIView.h` 将 `startCommand` 与 `prepareInstantCommand` 标为 `override`（保留后者默认参数）。
    - `YiCAD/src/application/framework/IDocumentManager.h`：新增带默认实现的 `currentCommandHost()`、`commandHost(const GuiDocumentView*)` 及便捷方法 `currentSelection()`；`YiCAD/src/shell/ApplicationWindow.cpp` 在 `ApplicationWindowDocumentManager` 中实现两个宿主查询。
    - 新建 `YiCAD/src/application/CommandArgs.h`：纯 Qt Core 键值参数包，支持 `string`/`boolean`/`integer`/`number` 及显式空串与无效 `QVariant` 区分。
    - `YiCAD/src/application/CommandRegistry.h/.cpp`：新增 `CommandScope`、`ExclusiveInterrupt`、`CommandQueryContext`；在 `CommandContext` 末尾追加 `args`、`host`（保留 `sender`），在 `CommandInfo` 末尾追加 `scope`、`exclusiveInterrupt`、`canExecute`、`isChecked`、`recordInHistory`（保持现有位置聚合初始化兼容）；新增 `scope()`、`exclusiveInterrupt()`、`canExecute()`、`isChecked()`、`recordInHistory()`、`allCommandIds()`。
    - `tests/interaction/test_command_registry.cpp`：新增 5 组单元测试（`CommandArgs` 读写/默认值/空串区分、默认作用域与元信息及 `allCommandIds()`、作用域与自定义 `canExecute`/`isChecked`、`CommandContext` 透传 `args`/`host`、`IDocumentManager` 宿主查询默认实现与替身）。
  - **偏差与补充**：同步在 `tests/support/TestCommandHost.h` 实现新增的 5 个 `ICommandHost` 纯虚方法（与 `UIView.cpp` 一致），并在 `tests/support/FakeDocumentManager.h` 补充 `currentHost`/`hosts` 字段与两个宿主查询重写。
  - **验证结果**：`python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过（零错误）；`ctest --test-dir build/Release -C Release --output-on-failure` 8/8 全部通过（194.28s，`test_interaction` 410 个用例含新增 5 个 `CommandRegistryTest` 用例全通过）。`Debug` 预设因本机 `build/conan-debug` 缺 `VulkanHeaders`（且 `build/Debug` 为 CMake 4.1 缓存，与 PATH 中的 CMake 3.26 不一致）未构建，已跳过（未改动 `build/Debug` 与 `build/conan-debug`）。
- **Step 2**：已完成（2026-12-31）
  - **实现摘要**：
    - 新建 `YiCAD/src/application/framework/AppEventBus.h` 与 `AppEventBus.cpp`：实现 4 种强类型领域事件（`ActiveDocumentChangedEvent`、`SelectionChangedEvent`、`DocumentHistoryChangedEvent`、`DocumentClosingEvent`）及同步发布/订阅总线；`publish()` 采用快照遍历并校验订阅仍有效，防回调内增删订阅导致迭代器失效或误触发已退订回调。
    - `YiCAD/src/application/framework/IExtensionHost.h`、`IExtensionContext.h`、`ExtensionManager.cpp`：`IExtensionHost` 新增默认返回 `nullptr` 的 `eventBus()`；`IExtensionContext` 新增 `onActiveDocumentChanged`、`onSelectionChanged`、`onDocumentHistoryChanged`、`onDocumentClosing`；`ExtensionScopedContext` 记录订阅句柄并在 `ExtensionManager::Shutdown()` 中 `OnShutdown()` 后统一 `releaseSubscriptions()` 自动退订。
    - `YiCAD/src/shell/ApplicationWindow.h/.cpp` 与 `UITabDrawWidget.h/.cpp`：主窗口持有 `AppEventBus`（先于选项卡与扩展宿主创建，晚于 `ExtensionManager::Shutdown()` 销毁）并订阅状态栏选中数量更新；`UITabDrawWidget::createMdiWindow()` 每份图纸只连接一次 `selectedChanged` 与 `cmdChanged` 发布到事件总线，修复原 `set_document()` 切页重复连接缺陷；`doClose()` 发布 `DocumentClosingEvent`；`tabChangeEvent()` / `tabClearEvent()` 去重后发布 `ActiveDocumentChangedEvent`。
    - `YiCAD/src/extensions/text/TextExtension.h/.cpp`：删除 `"ext.text.selection_changed"` 伪命令注册，改为订阅 `ctx.onSelectionChanged` 并通过 `event.host` 启动 `ext.text.modify_mtext`，移除 `#include "UIView.h"`。
    - `YiCAD/src/extensions/block/BlockExtension.h/.cpp` 与 `commands/BlockEditTool.h`：删除 `"ext.block.reenter_edit"` 伪命令注册，改为订阅 `ctx.onDocumentHistoryChanged` 统一处理块编辑重入与退出；`ext.block.insert` 改经 `c.host->prepareInstantCommand(InstantInterrupt::EndAll)`；移除 `#include "UIView.h"`。
    - `YiCAD/src/shell/UIActionHandler.h/.cpp`：删除 `slotSecectedChanged()`、`slotCmdStateChanged()`、`set_document()` 中重复的 `connect(cmdChanged)` 及未使用的 `ExclusiveCommandBus.h` 引用；`activateCommand()` 构造 `CommandContext` 时同步填充 `ctx.host`。
    - 更新 `tests/support/FakeExtensionHost.h`、`tests/support/CommandTestFixture.h`、`tests/interaction/test_text_extension.cpp`、`tests/interaction/test_block_extension.cpp`，并新增 `tests/interaction/test_app_event_bus.cpp`（登记到 `tests/interaction/CMakeLists.txt`），覆盖 4 种事件订阅/发布/退订、回调重入安全、扩展关闭自动退订、无总线宿主降级、`TextExtension`/`BlockExtension` 事件联动以及 `ext.block.insert` 经 `host` 触发 `EndAll` 否决检查。
  - **偏差与补充**：无架构偏差；`UITabDrawWidget` 增加 `m_lastActiveMdiWindow` 对 `ActiveDocumentChangedEvent` 做同窗口去重，避免 `closeTab` / `slotFileOpen` / `closeTabAll` 重复或无变化误发。`Debug` 预设沿用 Step 1 说明跳过（未改动 `build/Debug` 与 `build/conan-debug`）。
  - **验证结果**：`python tools/check_layering.py` 通过；`git grep` 确认 `YiCAD/src/extensions/` 下无 `UIView.h` 引用，且业务代码无 `ext.text.selection_changed` / `ext.block.reenter_edit` / `slotSecectedChanged` / `slotCmdStateChanged` 引用（仅 `ApplicationWindow.cpp` 注释提及原槽名）；`cmake --build --preset Release` 通过（零错误）；`ctest --test-dir build/Release -C Release --output-on-failure` 8/8 全部通过（195.66s，`test_interaction` 2.10s 全通过，含新增 7 个 `AppEventBusTest` / `AppEventExtensionFixture` 用例）。
- **Step 3**：已完成（2026-12-31）
  - **实现摘要**：
    - 新建 `YiCAD/src/application/DraftingSettings.h` 与 `DraftingSettings.cpp`：作为全局捕捉模式与正交/方向约束的单一真值；支持构造参数 `persistToSettings`（单测传 `false` 不污染本机配置），加载 `/Snap/*` 时保持 `snapFree = true` 默认值且只读不写，变更时写回并发送 `snapModeChanged`（同值静默），析构不访问 `DMSETTINGS`。
    - 新建 `YiCAD/src/application/CoreCommands.h` 与 `CoreCommands.cpp`：实现 RAII 守卫 `CoreCommandsScope`，注册并析构注销全部 14 条宿主内置命令（`edit.kill_all`、`snap.free`/`grid`/`endpoint`/`on_entity`/`center`/`middle`/`intersection`、`restrict.nothing`/`orthogonal`/`horizontal`/`vertical`/`toggle_orthogonal`、`view.grid`），统一配置 `InstantInterrupt::KeepAll`、`recordInHistory = false` 及对应作用域与 `isChecked` 查询；`edit.kill_all` 被否决时不清空选择集；`view.grid` 经 `IDocumentManager::documentViews()` 仅重绘所属文档视图（无视图管理器时回退重绘 `ctx.view`）。
    - 改造 `YiCAD/src/shell/UISnapWidget.h/.cpp` 与 `UIBottomWidget.h/.cpp`：彻底移除 `UISnapWidget` 对 `UIActionHandler` 与 `DmSettings` 的依赖，6 个捕捉按钮仅触发 `snap.*` 并监听 `DraftingSettings::snapModeChanged` 用 `QSignalBlocker` 同步勾选态与打勾图标；`UIBottomWidget` 正交按钮触发 `restrict.toggle_orthogonal` 并监听 `snapModeChanged`，网格按钮触发 `view.grid` 并订阅 `ActiveDocumentChangedEvent` 与 `syncGridButton` 同步勾选态。
    - 改造 `YiCAD/src/shell/UITabDrawWidget.h/.cpp`：构造函数接收 `const DraftingSettings&`，`createMdiWindow()` 初始化视图时同步 `setDefaultSnapMode(m_draftingSettings.snapMode())`，删除 4 处从捕捉栏倒读的 `slotSetSnaps(m_pBottomWidget->getSnapToolBar()->getSnaps())`。
    - 改造 `YiCAD/src/shell/ApplicationWindow.h/.cpp`：按析构安全顺序持有 `DraftingSettings` 与 `CoreCommandsScope`（先于扩展宿主析构、晚于 `m_documentManager`）；监听 `snapModeChanged` 同步全部已打开视图，并经 `UIActionHandler::commandActivated` 过渡刷新 `view.grid` 按钮勾选态。
    - 瘦身 `YiCAD/src/shell/UIActionHandler.h/.cpp`：删除 `runBuiltinCommand()`、`slotEditKillAllActions()`、`slotSnap*()`、`slotRestrict*()`、`slotSetSnaps()`、`getSnaps()`、`getSnapRestriction()`、`disableSnaps()`、`disableRestrictions()`、`slotViewGrid()`、`redrawAll()`、`updateGrids()`、`setSnapToolBar()`、`setMdiArea()`、`m_pSnapToolbar`、`m_pDrawingArea`；`runKeyconfigCommand()` 简化为仅查 `CommandRegistry::hasCommand` 后 `activateCommand`；空命令分支改调 `activateCommand("snap.free")`；新增 `commandActivated` 信号。
    - 刷新翻译 `YiCAD/ts/YiCAD_zh_cn.ts`：`"orthogonal: open"` / `"orthogonal: close"` 迁移至 `CoreCommands` 上下文并完成中文翻译（清理 `UIBottomWindow` 下 vanished 条目），还原 `update_translations` 顺带改动的无关扩展 `.ts`。
    - 新增 `tests/interaction/test_drafting_settings_and_core_commands.cpp`（登记到 `tests/interaction/CMakeLists.txt`），更新 `tests/interaction/test_command_dispatch.cpp`，覆盖 `DraftingSettings` 状态变更与信号、`CoreCommandsScope` RAII 与全部 14 条命令元信息/作用域/勾选态/执行行为（含 `edit.kill_all` 否决保护与 `view.grid` 仅重绘所属文档多视图）。
  - **偏差与补充**：`UITabDrawWidget.cpp` 补显式 `#include "ApplicationWindow.h"`（此前经 `UIBottomWidget.h` 间接引入）；`test_command_dispatch.cpp` 中“自由捕捉开关经keycode和命令行均可切换”因无视图时 `command()` 直接返回 `false`，命令行路径完整验证留待 Step 4 `CommandLineController`。`Debug` 预设沿用 Step 1/2 说明跳过（未改动 `build/Debug` 与 `build/conan-debug`）。
  - **验证结果**：`python tools/check_layering.py` 通过；`git grep` 确认 `UISnapWidget` 无 `UIActionHandler`/`DmSettings`、`UIActionHandler` 无已移除内置槽/成员、`UITabDrawWidget` 无 `slotSetSnaps`/`getSnapToolBar`；`cmake --build --preset Release` 通过（零错误，`YiCAD_zh_cn.qm` 309 finished / 0 unfinished）；`ctest --test-dir build/Release -C Release --output-on-failure` 8/8 全部通过（195.66s，`test_interaction` 2.31s 全通过）。
- **Step 4**：已完成（2026-12-31）
  - **实现摘要**：
    - 新建 `YiCAD/src/application/CommandDispatcher.h` 与 `CommandDispatcher.cpp`：实现纯应用层全局命令路由器（零 `QWidget` / 零 `UIView.h` 依赖），支持 7 种 `DispatchStatus`、结构化 `CommandArgs`、`targetHost` 与 `IDocumentManager` 回退上下文（`host` 非空时补齐缺失的 `document`/`view`/`selection`）、`canExecute`/`isChecked` 查询、`lastCommandId` 记录（按 `recordInHistory` 控制）、`commandDispatched`/`commandStatesChanged` 信号及过渡期 `sender` 透传（Step 5 移除）。
    - 新建 `YiCAD/src/application/CommandLineController.h` 与 `CommandLineController.cpp`：实现纯应用层命令行输入解释器，完整流水线涵盖空输入策略（`ToggleFreeSnapOnSpace` 覆盖点、自由捕捉与重复上条命令）、`escape` 回退（带 `Q_OBJECT`/`tr()` 上下文）、透明命令前缀 `'`（仅放行 `Instant + KeepAll` 且跳过活动命令消费）、活动命令优先消费、`keyconfig.xml` 优先于注册表别名及认领未注册静默返回。
    - 声明式元数据补齐：`YiCAD/src/model/history/CmdManager.h` 新增只读 `canUndo()` / `canRedo()`；`YiCAD/src/extensions/edit/EditExtension.cpp` 为 `ext.edit.undo` / `ext.edit.redo` 声明 `CommandScope::Document`、`canExecute` 与 `recordInHistory = false`；`YiCAD/src/extensions/block/BlockExtension.cpp` 将 `ext.block.insert` 迁为 `exclusiveCommandFactory<BlockInsertCommand>()` 与 `.exclusiveInterrupt = ExclusiveInterrupt::EndAll`；`YiCAD/src/extensions/file/FileExtension.cpp` 为 `ext.file.*` 声明 `Document`/`Application` 作用域与 `recordInHistory = false`。
    - 迁出全部壳层命令与命令行入口：`UICommandWidget` 改持 `CommandLineController*` 并补齐无打开文档时的空指针保护；`UITabDrawWidget` 改持 `CommandDispatcher*` 并移除对 `UIActionHandler` 的状态镜像推送；`ApplicationWindow` 按析构安全顺序持有 `CommandDispatcher` 与 `CommandLineController`，全部快捷栏（含 `actOpen` 改走 `ext.file.open`、`m_pActUndo` 改走 `ext.edit.undo`）、快捷键、底部状态栏/捕捉栏、图层面板按钮、Ribbon 与扩展宿主 `activateCommand` 全部切至 `CommandDispatcher`，同时保留 `UIActionHandler.h/.cpp` 待 Step 6 移除。
    - 刷新翻译 `YiCAD/ts/YiCAD_zh_cn.ts`：补齐 `CommandLineController` 上下文下的 `escape` 译文（`取消`），还原 `update_translations` 顺带改动的无关扩展 `.ts`。
    - 更新测试：移除 `tests/interaction/test_command_registry.cpp` 中未使用的 `UIActionHandler.h`；更新 `tests/interaction/test_app_event_bus.cpp` 用 `CommandDispatcher` 验证 `ext.block.insert` 声明式 `EndAll` 否决；重写 `tests/interaction/test_command_dispatch.cpp`（零 `shell/` 依赖），完整覆盖 `CommandDispatcher` 7 种状态与元数据以及 `CommandLineController` 全流水线（含 `snap.free` 与 `edit.kill_all` 命令行执行、透明命令与空输入策略）。
  - **偏差与补充**：无架构偏差；`test_command_dispatch.cpp` 里的 `AcceptingTextCommand` 按 `BaseExclusiveCommand` + 内部 `IViewTool` 子类装配以符合现有命令/工具分层。`Debug` 预设沿用 Step 1–3 说明跳过（未改动 `build/Debug` 与 `build/conan-debug`）。
  - **验证结果**：`python tools/check_layering.py` 通过；`git grep` 确认 `YiCAD/src/shell/` 除 `UIActionHandler.h/.cpp` 自身与 3 处注释外已无 `UIActionHandler`/`getActionHandler`/`m_pActionHandler`/`setActionHandler`/`slotEditUndo` 代码引用，`test_command_dispatch.cpp` 与 `test_command_registry.cpp` 零引用；`cmake --build --preset Release` 通过（零错误，`YiCAD_zh_cn.qm` 310 finished / 0 unfinished）；`ctest --test-dir build/Release -C Release --output-on-failure` 8/8 全部通过（196.91s，`test_interaction` 2.23s 全通过）。
- **Step 5**：已完成（2026-12-31）
  - **实现摘要**：
    - `YiCAD/src/extensions/layer/LayerExtension.h/.cpp`：移除 `CustomComboboxItem.h` 引用，`layerOf()` 改为从 `ctx.args.string(QStringLiteral("layerName"))` 查找目标图层；在 `activate()`、`lock()`、`lockAll()` 中增加 `ctx.selection` 空指针保护；全部 12 条 `ext.layer.*` 命令统一声明 `CommandScope::Document` 与 `recordInHistory = false`。
    - `YiCAD/src/ui/CustomComboboxItem.h/.cpp`：删除 `ComboBoxData::tagButtons()`、`ComboBoxData::layerNameOf()` 及 `kLayerNameProperty`，不再向按钮写入图层名动态属性。
    - `YiCAD/src/application/CommandRegistry.h` 与 `CommandDispatcher.h/.cpp`：删除 `CommandContext::sender`（含不再使用的 `class QObject;` 前向声明）与 `CommandRequest::sender`，便捷重载 `CommandDispatcher::dispatch(id, args)` 去掉 `sender` 参数；同步修正全库 11 处 `CommandContext{...}` 位置聚合初始化（`SelectTool.cpp`、`UIView.cpp`、`ModifyEntityCommand.cpp`、`TextExtension.cpp`、`UIActionHandler.h/.cpp`、`test_block_extension.cpp`、`test_text_extension.cpp`）及 `UITabDrawWidget.cpp`。
    - 新建 `YiCAD/src/shell/UICommandBinder.h` 与 `UICommandBinder.cpp`：统一绑定 `QAction` / `QAbstractButton` 到 `CommandDispatcher`，监听 `commandStatesChanged`、`DraftingSettings::snapModeChanged` 与 `AppEventBus`（`ActiveDocumentChangedEvent`、`DocumentHistoryChangedEvent`），使用 `QSignalBlocker` 同步启用态与勾选态（按钮仅连 `clicked`，命令未执行时兜底回弹视觉勾选态），并支持动态 `ArgsProvider`、`QPointer` 自动清理与 `refreshed()` 信号。
    - 增强 `YiCAD/src/shell/UIRibbonManager.h/.cpp`：`CommandActivator` 简化为 `std::function<void(const QString&)>`，构造增加可选 `CommandDispatcher*`（`QPointer` 持有，空 activator 时回退直接派发）；`evaluateActivation()` 将 `def.enableFn` 与 `dispatcher->canExecute(commandId)` 取逻辑与，并使用 `QSignalBlocker` 同步 `isChecked`。
    - 接入 `YiCAD/src/shell/UIBottomWidget.h/.cpp` 与 `ApplicationWindow.h/.cpp`：`UIBottomWindow` 改经 `UICommandBinder` 绑定正交与网格按钮（移除 `m_eventBus`、`syncOrthogonalButton`/`syncGridButton`）；`ApplicationWindow` 按析构安全顺序持有 `m_commandBinder`（析构时先于子控件和 Ribbon 管理器释放），快速访问栏 6 个动作与图层工具栏 5 个动作接入绑定器，图层行 6 个按钮在点击时实时读取 `data->getLayerName()` 构造 `CommandArgs`；`m_ribbonManager->install()` 后补一次 `m_commandBinder->refreshAll()`；`enableButtons()` 不再手工控制快速访问栏按钮，`updateUndoRedo()` 仅维护文案并触发 `refreshAll()`。
    - 测试更新与补充：更新 `tests/interaction/test_command_dispatch.cpp`、`test_plugin_ui_adapter.cpp`、`test_ribbon_registry.cpp`（新增 `联动CommandDispatcher的可用性与勾选态`）与 `test_host_extensions.cpp`（新增 `图层命令经CommandArgs直接驱动且声明Document作用域`、将 `LayerComboboxTest` 改为验证动态 `getLayerName()`）；新增 `tests/interaction/test_command_binder.cpp`（登记到 `tests/interaction/CMakeLists.txt`）。
  - **偏差与补充**：无架构偏差；`UIActionHandler::activateCommand` 暂保留原有签名（函数体内忽略 `source`）留待 Step 6 随类删除；`Debug` 预设沿用 Step 1–4 说明跳过（未改动 `build/Debug` 与 `build/conan-debug`）。
  - **验证结果**：`git grep` 确认 `YiCAD/` 与 `tests/` 中零 `CommandContext::sender`、`ComboBoxData::layerNameOf`、`ComboBoxData::tagButtons` 和 `.sender` 残留；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过（零错误）；`ctest --test-dir build/Release -C Release --output-on-failure` 中 7/8 首轮通过（`test_math` 0.43s、`test_geometry` 0.96s、`test_graphics` 0.99s、`test_persistence` 1.51s、`test_render` 103.97s、`test_render_vulkan` 82.42s、`shader_toolchain` 2.25s），修正 2 个新增测试断言（`test_host_extensions.cpp` 锁定测试后先解锁再选中验证 `activate`、`test_ribbon_registry.cpp` 改为验证 `evaluateActivation()` 刷新期间不触发额外 `toggled`）后增量重建并复跑 `test_interaction` 通过（2.12s，426 passed / 2 skipped / 0 failed）。
- **Step 6**：已完成（2026-12-31）
  - **实现摘要**：
    - 删除 `YiCAD/src/shell/UIActionHandler.h` 与 `YiCAD/src/shell/UIActionHandler.cpp`（壳层 5 个控件头文件与成员已在 Step 3–5 清理完毕）；全库检索 `UIActionHandler` / `getActionHandler` / `m_pActionHandler` / `setActionHandler` / `slotEditUndo` / `slotSecectedChanged` / `slotCmdStateChanged` 在 `YiCAD/` 与 `tests/` 下零匹配。
    - 更新过时注释与现行文档：`YiCAD/CMakeLists.txt`（补齐 `APPLICATION` 与 `SHELL` 分区说明）、`CommandRegistry.h`、`Commands.h`、`UIView.h/.cpp`、`BlocksEditCommand.cpp`、`DrawExtension.cpp`、`ModifyExtension.cpp`、`ApplicationWindow.cpp`、`ApplicationWindowRibbon.cpp`、`PluginUiAdapter.cpp`、`tests/interaction/CMakeLists.txt`、`AGENTS.md` 以及 `doc/PLUGIN_SYSTEM_ARCHITECTURE.md`。
    - 运行 `cmake --build --preset Release --target update_translations` 刷新主程序翻译，保留 `CommandLineController` 上下文下的 `escape`（`取消`），删除 `YiCAD/ts/YiCAD_zh_cn.ts` 中标为 `vanished` 的 `UIActionHandler` 上下文块，并还原无关扩展 `.ts` 文件。
  - **偏差与补充**：`Debug` 预设沿用 Step 1–5 说明跳过（未改动 `build/Debug` 与 `build/conan-debug`）。第 6.2 节未手工操作物理鼠标点选画布与 Win32 原生文件对话框，改以真实 `ApplicationWindow` 独立 E2E 程序完成验证；顺带记录两处既有 UI/流程问题（留待后续跟进，不属 Step 6 范围）：① `UITabDrawWidget::slotFileSave`（`UITabDrawWidget.cpp:1066-1072`）保存失败时无条件递归重弹另存为对话框；② 块编辑选项条（`UIBlockEditOptions`）在主窗口截图中底部文字与按钮存在轻微裁切。
  - **验证结果**：
    - 静态与构建测试：`python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过（零错误，`YiCAD_zh_cn.qm` 309 finished / 0 unfinished）；`ctest --test-dir build/Release -C Release --output-on-failure` 8/8 全部通过（总耗时 194.13s：`test_math` 0.60s、`test_geometry` 0.84s、`test_graphics` 0.81s、`test_persistence` 1.36s、`test_interaction` 2.05s、`test_render` 103.15s、`test_render_vulkan` 83.07s、`shader_toolchain` 2.24s）；`cmake --install build/Release --config Release` 成功（关键产物 `YiCAD.exe`、`resources/shaders`、`resources/qm/YiCAD_zh_cn.qm`、`SARibbonBar.dll` 均已就位）；`build/Release/bin/YiCAD.exe` 启动冒烟存活 3 秒后经 `CloseMainWindow()` 正常退出（exit 0）。
    - 独立 Qt GUI E2E 回归（针对第 6.2 节 9 项，独立进程启动真实 `ApplicationWindow(&registerBuiltinExtensions)`，加载 `build/Release/bin` 着色器/`keyconfig.xml`/`zh_CN` 翻译/全部内置扩展，隔离设置名 `YiAppTestE2E`，经 `UIDialogRunner` 与 Qt 非原生模态框驱动并辅以 `grabFrame()` / `w.grab()` 截图核对；验证完成后已清理临时构建目标）：汇总 **`101 PASS / 2 FAIL / 4 NOTE`**。
      - **全通过（第 1、2、3、6、8 项）**：启动创建默认图纸并正常渲染 `2560x1153` 画布、Ribbon 7 类目按钮（绘图/修改/标注/块/文字/填充/选项）均正常启动；关闭全部标签页后新建/打开保持可用、保存/另存为/撤销/重做/绘图灰置且输入与空格/`Esc` 安全、新建后恢复启用；快速访问栏新建/块编辑中点打开弹保存提示且取消中止打开/画线后撤销重做文案（`撤销: 直线`/`重做: 直线`）与回滚恢复/`.ycd` 保存（9442 字节）与打开均正常；图层创建/冻结/锁定/打印/改色 `rgb(12,34,56)`/激活/重命名（`E2ELayerA`→`E2ELayerRenamed`）及重命名后顶部复用当前项按钮 `btnOn` 与列表行 `btnOn`/`btnColor`/`btnDelete` 均作用于新图层；块编辑进入与选项条显示、块内画线并两次 `escape` 退出画线恢复选项条、点完成选 Yes 保存退出、撤销自动重入并恢复选项条、重做自动退出并隐藏选项条均通过。
      - **核心通过与实测缺口/边界（第 4、5、7、9 项）**：第 4、5 项中 `l`/`c`/坐标画线、两步 `escape` 与中文 `取消`、`Esc` 清空选择并结束命令、画线中途点正交/端点捕捉不打断画线、捕捉/正交/网格按钮联动与多标签页继承及切换刷新 `$GRIDMODE` 均通过，**缺口**：`CoreCommands` 与默认 `keyconfig.xml` 未配置 `snap.*`/`restrict.*` 命令行别名，输入 `'snap` 或 `snap.endpoint` 无响应/报 `未知命令`；第 7 项中单选多行文字弹出 `mTextModifyOptionBackWidget`、取消选中收起、空闲态直接跨图层多选不弹面板及底部选中数（`0`/`1`/`2`）均通过，**边界观察**：面板已打开时再追加异图层实体，面板仍保持打开（未自动收起）；第 9 项因本机 `C:\ProgramData\YiCAD\plugins\demo.xml` 实际指向 `YiCadDxfPlugin.dll`，未加载 `YiCadDemoPlugin.dll`，暂未实测示例插件命令。
