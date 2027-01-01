# YiCAD 多行文字主画布就地编辑架构重构方案

本文档给出将多行文字就地编辑器从独立子 GPU 控件（`MTextEditWidget`，继承自 `GuiPreviewWidget`）重构为**直接在主画布 `GuiDocumentView` 上就地编辑（AutoCAD 路线）**的完整架构设计、已定稿决策、易踩坑清单与分阶段 AI 实施计划。

> - **创建日期**：2027-01-01
> - **基准提交**：`68b5c1d`（干净基线，可直接按阶段 1–5 实施）
> - **状态**：已验收完成（2027-01-01，阶段 1–5 全部实施，第 7.1 节自动化全量验证与第 7.2 节 OpenGL/Vulkan 双后端安装版实机人工走查全部通过；设计决策 D1–D10 均已落地）

### 给后续 AI 会话的阅读指引

每次新 AI 会话都没有历史记忆。接手本方案任一阶段前，请先完整阅读：

1. 本文件 **第 2 节（现状与根因诊断）**；
2. **第 3 节（已定稿设计决策 D1–D10）**——均已由项目维护者确认，直接执行，**切勿推翻或反复反问**；
3. **第 4 节（目标架构详细设计）** 与 **第 5 节（易踩坑清单）**；
4. **第 6 节** 中当前要执行的对应阶段；
5. 仓库根目录 `AGENTS.md`（编码风格：4 空格缩进、独立行花括号、中文 Doxygen 注释 `/// @brief`、子系统前缀命名；分层护栏 `python tools/check_layering.py`；构建、测试与安装流程）。

**进度维护约定**：每完成并验收一个阶段，必须同步更新本文档顶部的“状态”以及第 6 节对应阶段的勾选框 `[x]` 与简短完成记录。

---

## 1. 背景、目标与架构动机

### 1.1 问题起因

渲染层重构阶段 4（`c889dba`）将 `GuiPreviewWidget` 迁至图形系统 `GsView` 后，场景通道（`GsPipelineVariant::Scene`）未开启 alpha 混合且开启深度测试与写入（`depthTestEnabled = true`、`depthWriteEnabled = true`）。而 `MTextEditWidget::drawSelectCoverImmediately()` 将 `DmMText::getSelectedCover()` 生成的 `DmSolid` 容器 `m_pSelectCover`（`DmColor(121, 144, 169, 100)`）直接塞进预览容器 `container`：

- `m_pSelectCover` 后加入容器、绘图次序靠前（深度值更小），且 `GsClass::Fill` 在 `GsClass::Segment` / `GsClass::Arc` 之前绘制；
- 结果导致遮罩以不透明纯色 `rgb(121, 144, 169)` 覆盖 TrueType 字形（`Fill`），并写入深度值使 SHX 笔画与下划线/删除线/上划线（`Segment`）在深度测试中被直接剔除；
- 同时拖动选区退回零宽时提前返回，未触发重绘清除旧遮罩。

### 1.2 为什么必须解除 `MTextEditWidget : GuiPreviewWidget` 继承

核查全仓后，`GuiPreviewWidget` 其余 8 处使用方全部是**只读静态预览控件**：

- 块预览：`UIBlockDelete.ui`、`UIBlockSaveAs.ui`、`UINestedBlockSelectDialog`、`UIBlockListWidget`（调用静态离屏接口）；
- 样式与填充预览：`UIDlgDimensionStyle.ui`、`UIDlgDimensionStyleMgr.ui`、`UIDlgHatch.ui`、`UIDlgTextStyle.ui`。

`MTextEditWidget` 是 `GuiPreviewWidget` 的**唯一业务子类**。让强交互编辑器继承静态预览控件违背 IS-A 语义，并迫使多行文字编辑在主画布上叠加第二个独立 GPU 表面/交换链（GL `QOpenGLWidget` 或 Vulkan 原生子 `QWindow`），带来一连串结构性问题：

- 编辑器底板 `DmColor(100, 100, 100, 100)` 在独立交换链上无法真正半透明透出底下图纸；
- 闪烁光标每 500ms 往 `container` 增删 `DmLine` 并调用 `specifyModified()` 整棵重建 `GsModel`；
- 需要额外维护 `slotViewChanged` 同步子控件几何、`wheelEvent` 透传、重复的 `toGui`/`toGraph` 坐标换算；
- Vulkan 下嵌套原生子 `HWND` 存在裁剪与层级风险；
- 为了满足唯一子类的绘制需求，不得不持续污染 `GuiPreviewWidget` 的公开接口。

### 1.3 目标架构（AutoCAD 路线）

- **取消独立子 GPU 控件**：彻底删除 `MTextEditWidget`，不再在主画布上创建第二个 `GuiCanvasSurface`；
- **主画布就地渲染**：原文字继续通过 `HiddenSet` 临时隐藏，正在编辑的 `DmMText` 放入主画布的非持有临时预览槽位；
- **真正的半透明叠层**：编辑框半透明底板、细边框、半透明选区遮罩、500ms 闪烁光标全部走主画布 `GsView` 的 `Underlay` / `Overlay` 混合通道（GL 与 Vulkan 共用 `GsProgram::Overlay` + `GsPipelineVariant::Blend`，零新着色器）；
- **通用输入基础设施**：在 `render/view/`、`application/`、`shell/` 中补充与业务无关的通用叠层图元协议、非持有临时预览槽位以及“文本输入 / IME 捕获模式”，未来单行文字就地编辑、标注文字就地编辑、表格编辑均可直接复用；
- **净化预览控件**：`GuiPreviewWidget` 彻底恢复为纯粹的只读静态预览控件。

---

## 2. 现状与根因诊断（基于 `68b5c1d` 实测）

### 2.1 渲染与预览层

| 模块 / 位置 | 现状 |
|---|---|
| `YiCAD/src/extensions/text/editor/MTextEditWidget.{h,cpp}` | ~2006 行，继承 `GuiPreviewWidget`，直接操作父类 `protected` 成员 `container` 与 `background = DmColor(100, 100, 100, 100)`（`MTextEditWidget.cpp:98`）。 |
| `MTextEditWidget::slotTimerTrigger()` | 每 500ms 增删 `DmEntityContainer` / `DmLine` 光标并调用 `specifyModified()` 触发 `GsModel` 整棵重建。 |
| `MTextEditWidget::drawSelectCoverImmediately()`（`MTextEditWidget.cpp:799`） | 原先将 `m_pSelectCover` 加入 `container` 走场景通道，被不透明绘制且写深度；零宽选区提前返回漏重绘。 |
| `YiCAD/src/render/gs/GsView.{h,cpp}` | 叠加通道当前顺序固定为：`Blit 场景底图 → 高亮 → m_transient（临时模型）→ m_overlay（夹点 + 画布叠层）`，缺少位于 `m_transient` 之下的 `underlay` 批次。 |
| `YiCAD/src/render/view/GuiDocumentView.cpp:92` | `m_pPreviewEntityContainer` 默认 `owner = true`（`m_bAutoDelete = true`）；`DmEntityContainer::removeEntity()`（`DmEntityContainer.cpp:286-298`）与 `clear()` 都会直接 `delete` 子实体，且 `BasePlaceTool::leaveEvent()` 会调 `m_preview->clear()`，不能把命令持有的 `m_pEditingText` 塞进它。 |

### 2.2 输入路由层

| 模块 / 位置 | 现状 |
|---|---|
| `GuiDocumentView` | 默认无强焦点策略，未开启 `Qt::WA_InputMethodEnabled`，未重写 `focusNextPrevChild()`。 |
| `YiCAD/src/application/view/UIView.cpp:611-621` | `UIView::keyPressEvent()` 在 `pDocument != nullptr` 时直接 `return`，依赖主窗口转发。 |
| `YiCAD/src/shell/ApplicationWindow.cpp:708-868` | `keyPressEvent()` 在转发给视图之前就拦截了 `Ctrl+X/C/V/N/O/S/Z/Y`、`Return`/`Enter`（`slotEnter`）、`Delete`/`Backspace`（`slotDelete`），以及全部字母/数字/符号键（弹出浮动命令行 `m_editLine` 并把焦点抢给 `m_cmdWin->getEditline()`）。 |
| `ApplicationWindow::eventFilter()`（`ApplicationWindow.cpp:1714-1723`） | 鼠标在画布内移动时会调 `m_editLine->show()`。 |
| `IViewTool` / `ViewToolControl` / `BasePlaceTool` | 尚未声明和分发 `inputMethodEvent(QInputMethodEvent*)` 与 `inputMethodQuery(Qt::InputMethodQuery)`。 |
| `YiCAD/src/render/view/GuiCanvasSurface.cpp:113-200` | `GuiVulkanCanvasWindow` 已设置 `Qt::WindowTransparentForInput \| Qt::WindowDoesNotAcceptFocus`，并经 `eventFilter` 监听 `m_host` 的 `QEvent::CursorChange` 同步光标；GL 表面 `GuiGLCanvas` 同样设置 `WA_TransparentForMouseEvents` 与 `Qt::NoFocus`。因此事件与焦点自然落在宿主 `UIView` 上，**无需改动 `GuiCanvasSurface`**。 |

### 2.3 文字扩展与分层边界

- `DrawMTextCommand::initDisplayDialogs()` 强依赖 `dynamic_cast<GuiDocumentView*>(view())` 创建 `MTextEditWidget`，导致假视图单测（`tests/interaction/test_text_extension.cpp`）进入编辑时直接结束；
- `UIMTextOptions.cpp` 仅调用 `command->focusEditWidget()`、`command->getContext()`、`command->getDocument()`；
- `MTextEditCmd.{h,cpp}` 中仅有 4 个子类依赖 `MTextEditWidget*`：
  1. `MTextEdit_SetSelectBeginEndToNull_Cmd`（读写 4 个选区端点指针）；
  2. `MTextEdit_InsertLineFeedCmd`（调用 `createChar()`）；
  3. `MTextEdit_ContentPasteCmd`（仅透传指针给 `MTextEdit_InsertLineFeedCmd`）；
  4. `MTextEdit_ResizeCmd`（已注释“不保存 UI 宽高，只保存世界坐标右下角”）。
- 全仓 `src/extensions/` 下除了 `UIDlgOptionsGeneral.cpp` 包含 `GsDevice.h` 外，没有任何扩展直接包含 `GsView.h`、`GsModel.h`、`GuiCanvasSurface.h` 或 `Rhi*.h`。`render/view/` 严格充当渲染内部实现的隔离门面。

---

## 3. 已定稿设计决策（Locked-In Decisions）

以下决策已确认，后续实施会话**直接执行，不得推翻或反问用户**：

| 编号 | 决策主题 | 已确认方案 | 关键理由与落地约束 |
|---|---|---|---|
| **D1** | 编辑器承载方式 | **取消独立子 GPU 控件，直接在主画布就地编辑（AutoCAD 路线）** | 删除 `MTextEditWidget`；`GuiPreviewWidget` 彻底恢复为纯粹的只读静态预览控件。 |
| **D2** | 分层与依赖边界 | **严守 `render/view/` 隔离门面，业务命名零下沉** | `extensions/text/` 绝不包含 `GsView.h`、`GsModel.h`、`GuiCanvasSurface.h`、`Rhi*.h` 或 `UIView.h`；扩展只经 `IDocumentView`（及通用值类型）与工具框架交互；`render/gs/`、`render/view/`、`application/`、`shell/` 中不得出现任何 `MText` 专属命名。 |
| **D3** | 主画布四层叠色顺序 | **`GsView` 增加 `m_underlay`，零新着色器** | 叠加通道绘制顺序固定为：`Blit 场景底图 → 高亮 → m_underlay（Blend）→ m_transient（临时预览/编辑中文字）→ m_overlay（夹点 + 画布与工具叠层，Blend）`。GL 与 Vulkan 共用 `GsProgram::Overlay` + `GsPipelineVariant::Blend`。 |
| **D4** | 编辑框视觉样式（用户明确确认） | **半透明底板 + 细边框** | `Underlay` 层：半透明灰色底板 `QColor(100, 100, 100, 80)`（在文字下方透出底下图纸）；`Overlay` 层：1px 细边框 `QColor(210, 210, 210, 200)`、半透明选区遮罩 `QColor(121, 144, 169, 100)`（盖在文字上方半透明混合）、1px 白色闪烁光标 `QColor(255, 255, 255, 255)`。 |
| **D5** | 编辑文字所有权 | **非持有临时预览槽位（Borrowed Preview）** | `GuiDocumentView` 以非持有根容器 `m_pTransientRoot(nullptr, false)` 驱动 `m_gsPreview`，下挂原 `m_pPreviewEntityContainer(nullptr, true)` 与新增 `m_pBorrowedPreviewContainer(nullptr, false)`。`IDocumentView` 提供 `setBorrowedPreviewEntity(DmEntity*)` / `clearBorrowedPreview()`。`Preview::clear()` 永不触碰借用容器，命令全权持有 `m_pEditingText`。 |
| **D6** | 键盘与 IME 路由 | **主画布通用“文本输入模式”** | `IDocumentView` 增加 `setTextInputActive(bool)`、`isTextInputActive() const`、`focusView()`；`IViewTool` / `ViewToolControl` / `BasePlaceTool` 增加 `inputMethodEvent` 与 `inputMethodQuery`。开启时 `UIView` 直接消费按键、文本快捷键（含 `ShortcutOverride`）与 IME，禁 Tab 切焦点，并返回 `Qt::ImCursorRectangle` 供中文候选框跟随光标；`ApplicationWindow` 仅做兜底转发并抑制 `m_editLine`；`UIView::onCommandFinished()` 统一兜底复位会话态。 |
| **D7** | 刷新频率分离 | **光标与选区走叠层，零 `GsModel` 重建** | 500ms 光标闪烁与鼠标拖选**只更新 `setToolOverlays()` 并触发 `redraw()`**，绝不调用 `specifyPreviewModified()`；仅在文字内容/格式/排版/宽度变化时调用 `specifyPreviewModified()`。 |
| **D8** | 编辑器核心解耦 | **抽离无控件 `MTextEditor` + 阶段过渡接口 `IMTextEditHost`** | 在 `extensions/text/editor/` 新建继承 `QObject` 的 `MTextEditor`，仅依赖 `IDocumentView*`；阶段 3 用内部薄接口 `IMTextEditHost` 解耦 `MTextEditCmd` 的 4 个子类，保证与旧 `MTextEditWidget` 共存且独立可编译测试；阶段 5 删除 `MTextEditWidget` 与 `IMTextEditHost`，直接改用 `MTextEditor*`。 |
| **D9** | 旋转文字与交互语义 | **保持现有语义，原生接入主画布导航** | 旋转多行文字继续沿用“编辑前 `-angle` 放正、提交时 `+angle` 转回”策略；编辑态滚轮缩放与中键平移直接交给主画布 `UIView` + `PanZoomTool` 原生处理；左键点框外提交并结束，框内定位光标/拖选，右/底/右下边缘 10px 容差内拖拽缩放；`DrawMTextTool` 在 `Editing` 状态覆写 `leaveEvent()` / `enterEvent()`，避免鼠标移向顶部选项条时清空编辑态。 |
| **D10** | 平滑迁移策略 | **5 阶段渐进交付，每阶段独立可编译可测** | 阶段 1–3 不破坏现有 `MTextEditWidget`；阶段 4 一次性切换 `DrawMTextCommand` / `DrawMTextTool`；阶段 5 删除 `MTextEditWidget` 与 `IMTextEditHost`，并清理 `GuiPreviewWidget` 注释中“以及多行文字编辑器的基类”等历史遗留。 |

---

## 4. 目标架构详细设计

### 4.1 总体架构与渲染层次

```mermaid
flowchart TB
    subgraph Ext["extensions/text/ (仅依赖 IDocumentView 与工具框架)"]
        Cmd["DrawMTextCommand"]
        Tool["DrawMTextTool (Editing)"]
        Editor["MTextEditor (QObject, 无控件)"]
        Opts["UIMTextOptions (顶部选项条)"]
        Cmd --> Editor
        Cmd --> Opts
        Tool --> Editor
    end

    subgraph App["application/"]
        VTC["ViewToolControl (含 IME 分发)"]
        UI["UIView (文本输入模式 / ShortcutOverride / 兜底清理)"]
        Hidden["HiddenSet (隐藏原文字)"]
        UI --> VTC
        VTC --> Tool
    end

    subgraph Render["render/view/ & render/gs/"]
        IDoc["IDocumentView + GuiOverlayItem"]
        GV["GuiDocumentView (m_pTransientRoot -> 拥有预览 + 借用预览)"]
        GsV["GsView"]
        L1["1. Blit 场景底图 (原文字已隐藏)"]
        L2["2. Highlight 高亮"]
        L3["3. m_underlay (Blend: 编辑框半透明底板)"]
        L4["4. m_transient (编辑中 DmMText)"]
        L5["5. m_overlay (Blend: 夹点 + 边框/选区遮罩/光标)"]
        IDoc -.实现.-> GV
        GV --> GsV
        GsV --> L1 --> L2 --> L3 --> L4 --> L5
    end

    Editor --> IDoc
    Cmd --> Hidden
    Opts -.focusView.-> IDoc
```

### 4.2 关键接口与数据结构设计

#### （1）`render/gs/GsView.{h,cpp}`
- 新增成员与访问器：
  - `GsOverlay& underlay() { return m_underlay; }`
  - `GsOverlay m_underlay;`
  - `RhiBufferPtr m_underlayVertices;`
- 在 `GsView::renderFrame()` 叠加通道中：
  - 像 `m_overlay` 一样将 `m_underlay.vertices()` 乘 `dpr` 并上传到 `m_underlayVertices`；
  - 严格按 `Blit → Highlight → m_underlay（Blend）→ m_transient → 夹点 + m_overlay（Blend）` 顺序录制绘制命令。
- 复用现有 `GsProgram::Overlay` 与 `GsPipelineVariant::Blend`，**不新增着色器、不修改 `shaders.json`**。

#### （2）`render/view/GuiOverlayPrimitive.h`（新建，确保与全仓头文件不重名）
定义与业务无关的世界坐标叠层图元值类型：

```cpp
/// @brief 工具叠层绘制层次
enum class GuiOverlayLayer : std::uint8_t
{
    Underlay,  ///< 位于临时预览实体之下、场景底图之上（如编辑框半透明底板）
    Overlay    ///< 位于临时预览实体之上（如选区遮罩、边框、光标）
};

/// @brief 工具叠层图元类型
enum class GuiOverlayKind : std::uint8_t
{
    FillRect,  ///< 世界坐标实心矩形（支持 alpha 混合）
    Line       ///< 世界坐标线段（像素线宽，支持虚线与 alpha 混合）
};

/// @brief 工具向视图提交的通用世界坐标叠层图元
struct GuiOverlayItem
{
    GuiOverlayLayer layer = GuiOverlayLayer::Overlay;
    GuiOverlayKind kind = GuiOverlayKind::FillRect;
    DmVector p0;          ///< FillRect 为左下角（或对角点 1），Line 为起点（世界坐标）
    DmVector p1;          ///< FillRect 为右上角（或对角点 2），Line 为终点（世界坐标）
    QColor color;         ///< 颜色（支持 alpha 混合）
    double widthPx = 1.0; ///< Line 的逻辑像素线宽
    bool dashed = false;  ///< Line 是否为虚线
};
```

#### （3）`render/view/IDocumentView.h` 与 `GuiDocumentView` / `FakeDocumentView`
在 `IDocumentView` 新增以下纯虚方法（全为通用视图能力，零业务命名）：

```cpp
/// @brief 设置工具叠层图元列表（按 Underlay / Overlay 分层绘制）并请求重绘
virtual void setToolOverlays(std::vector<GuiOverlayItem> items) = 0;
/// @brief 清空工具叠层图元（非空时请求重绘）
virtual void clearToolOverlays() = 0;

/// @brief 设置非持有临时预览实体（不转移所有权，Preview::clear() 不会删除它）
virtual void setBorrowedPreviewEntity(DmEntity* entity) = 0;
/// @brief 清空非持有临时预览槽位（不 delete 实体，仅解除模型引用并标脏预览模型）
virtual void clearBorrowedPreview() = 0;

/// @brief 开启或关闭视图的文本输入与 IME 捕获模式
virtual void setTextInputActive(bool active) = 0;
/// @brief 当前是否处于文本输入与 IME 捕获模式
virtual bool isTextInputActive() const = 0;
/// @brief 将键盘焦点交还画布
virtual void focusView() = 0;
```

**`GuiDocumentView` 非持有预览容器结构**：
- `m_pTransientRoot`（`new DmEntityContainer(nullptr, false)`）作为 `m_gsPreview` 的唯一根容器；
- `m_pPreviewEntityContainer`（`owner = true`，既有成员，保持所有旧命令行为 100% 不变）作为 `m_pTransientRoot` 子节点；
- `m_pBorrowedPreviewContainer`（`owner = false`，新增成员）作为 `m_pTransientRoot` 子节点；
- 析构顺序：`m_gsView->setTransient(nullptr)` → `m_gsView->release()` → `m_gsPreview.reset()` → 清空并释放 `m_pTransientRoot`（先解除子容器引用，再删除 `m_pBorrowedPreviewContainer` 与 `m_pPreviewEntityContainer`），保证不双重释放也不悬空。

**高 DPI 投影对齐**：
`GuiDocumentView::prepareFrame(std::uint32_t pixelWidth, std::uint32_t pixelHeight, double dpr)` 中，将 `GuiOverlayItem` 从世界坐标投影到逻辑像素坐标时统一使用：

```cpp
const double effectiveDpr = dpr > 0.0 ? dpr : 1.0;
const double logicalW = static_cast<double>(std::max(pixelWidth, 1u)) / effectiveDpr;
const double logicalH = static_cast<double>(std::max(pixelHeight, 1u)) / effectiveDpr;
const auto toLogicalPx = [&](const DmVector& p) -> QPointF
{
    return QPointF((p.x - m_viewCenter.x) / m_unitsPerPixel + logicalW * 0.5,
                   logicalH * 0.5 - (p.y - m_viewCenter.y) / m_unitsPerPixel);
};
```

确保在 100%、125%、150%、200% 等任意缩放比下，底板、边框、选区遮罩、光标与 `GsView` 场景和夹点亚像素精确对齐。

#### （4）`application/` 工具栈 IME 扩展
- `IViewTool` 新增（均提供默认空/未处理实现，不破坏任何既有工具）：
  - `virtual ViewToolResult inputMethodEvent(QInputMethodEvent*) { return ViewToolResult::NotHandled; }`
  - `virtual QVariant inputMethodQuery(Qt::InputMethodQuery) const { return QVariant(); }`
- `ViewToolControl` 新增对应分发方法：沿业务工具栈（后进先出）分发 `inputMethodEvent` 与 `inputMethodQuery`（取首个 `isValid()` 的结果）；
- `BasePlaceTool` 转发至 `protected` 虚钩子 `onInputMethodEvent(QInputMethodEvent*)` 与 `onInputMethodQuery(Qt::InputMethodQuery) const`。

#### （5）`UIView` 文本输入模式行为矩阵

| 事件 / 状态 | `isTextInputActive() == false`（默认） | `isTextInputActive() == true` |
|---|---|---|
| `focusPolicy` / `WA_InputMethodEnabled` | 保持原状 | `Qt::StrongFocus` + `WA_InputMethodEnabled = true`（关闭时恢复原状） |
| `focusNextPrevChild(bool)` | 默认实现 | 返回 `false`（让 `Tab` 键留在编辑器） |
| `QEvent::ShortcutOverride` | 默认 | 对编辑按键/快捷键（`Ctrl+Z/Y/C/X/V`、`Return`/`Enter`、`Delete`/`Backspace`、`Escape`、方向键、可打印键、`Tab`）`accept()`，保证按键直达 `UIView::keyPressEvent()` |
| `keyPressEvent` / `keyReleaseEvent` | `pDocument != nullptr` 时忽略（由主窗口转交） | 直接包在 `DispatchScope` 里交给 `m_pViewToolControl` 分发 |
| `inputMethodEvent` / `inputMethodQuery` | 默认 | 经 `m_pViewToolControl` 分发给活动业务工具（返回 `Qt::ImCursorRectangle` 等） |
| `onCommandFinished()` | — | 统一兜底调用：`setTextInputActive(false)`、`clearToolOverlays()`、`clearBorrowedPreview()`（与 `HighlightSet`/`HiddenSet` 清理对称） |

#### （6）`MTextEditor` 与 `DrawMTextCommand` / `DrawMTextTool` 协作边界
- **`MTextEditor`**（`YiCAD/src/extensions/text/editor/MTextEditor.{h,cpp}`，继承 `QObject`，无 `QWidget` 依赖）：
  - 持有：编辑框世界坐标角点 `m_leftTop` / `m_rightBottom`、编辑状态 `Normal`/`Resizing`/`Selecting`、光标位置 `m_currentCursorPos` 与字符缝隙指针 `m_cursorPreChar`/`m_cursorPostChar`、选区 4 个字符缝隙指针、500ms 闪烁 `QTimer` 与 `m_cursorVisible`、格式刷上下文 `m_matchContext`、内部撤销管理器 `MTextEditCmdManager m_cmdManager`、选区矩形缓存 `m_selectRects`（`std::vector<std::pair<DmVector, DmVector>>`）；
  - 通过 `IDocumentView*` 与 `MTextEditContext*` 工作，**不强转 `GuiDocumentView*`**；
  - `rebuildOverlays()` 一次性组装 `Underlay`（底板）+ `Overlay`（边框 + 选区矩形 + 若 `m_cursorVisible && !hasSelectedChar()` 则画光标竖线）并调用 `m_view->setToolOverlays(std::move(items))`；
  - `notifyTextModified()` 调用 `m_view->specifyPreviewModified()` 与 `m_view->redraw()`（仅在文字内容/格式/排版/宽度真实变化时调用）；
  - 对 `DrawMTextTool` 暴露：边缘命中检测（`hitTestPosition(const DmVector& worldPos)`，按 10 逻辑像素换算）、`handleMousePress/Move/Release`、`handleKeyPress`、`handleInputMethodEvent`、`handleInputMethodQuery`、`refreshViewOverlays()`（视图缩放/平移后重算像素无关？不，边框/手柄仍按世界坐标，仅需要时刷新光标矩形与边线命中容差）、`detach()`。
- **`DrawMTextTool`**（位于 `DrawMTextCommand.cpp`）：
  - 在 `Editing` 状态将框内鼠标、边框拖拽、键盘、IME 委托给 `MTextEditor`；
  - 左键按下落在编辑框外（且非边框 10px 容差）时调用 `m_command.commitAndFinish()`；
  - 中键按下/移动/释放与滚轮仍返回 `NotHandled` 让给 `PanZoomTool` / `UIView` 原生缩放平移；
  - 在 `Editing` 状态覆写 `leaveEvent()` / `enterEvent()`，不清空预览与叠层；
  - 通过 `getCursor()` 返回 `nullopt` 保持 `MTextEditor` 按边缘/格式刷直接设置的 Qt 光标（`IBeamCursor` / `SizeHorCursor` / `SizeVerCursor` / `SizeFDiagCursor` / 格式刷 SVG 光标）。

---

## 5. 易踩坑清单（Pitfalls & Invariants）

1. **`m_pPreviewEntityContainer` 默认 `owner = true`**：`DmEntityContainer::removeEntity()` 与 `clear()` 会直接 `delete` 子实体。绝不可把命令持有的 `m_pEditingText` 放进它，必须走非持有槽位 `m_pBorrowedPreviewContainer(nullptr, false)`；并且 `DrawMTextCommand` 在调用 `m_pEditingText->update()` 或 `delete m_pEditingText` 之前，**必须先调 `view()->clearBorrowedPreview()`**，防止 `GsModel` 持悬空指针。
2. **`BasePlaceTool::leaveEvent()` 会清预览**：鼠标从画布移向顶部 `UIMTextOptions` 时触发 `leaveEvent()`，`DrawMTextTool` 在 `Editing` 状态必须覆写 `leaveEvent()` / `enterEvent()` 跳过默认清预览行为。
3. **`UIView::keyPressEvent()` 在有文档时直接 `return`**：必须按 `isTextInputActive()` 放行，否则画布即使获得焦点也收不到按键。
4. **`ApplicationWindow::keyPressEvent()` 与 `eventFilter()` 抢键与弹浮动命令行**：在 `isTextInputActive()` 为真时，主窗口 `keyPressEvent()` 应优先转发给 `gv->processKeyEvent(e)`（若事件被接受则直接返回，不再走 `slotEnter` / `slotDelete` / `m_editLine` 弹出）；`eventFilter()` 中同步跳过 `m_editLine->show()`。
5. **`ShortcutOverride` 不可遗漏**：若主窗口或子控件挂有编辑快捷键，`UIView::event()` 须在文本输入模式下拦截 `QEvent::ShortcutOverride` 并 `accept()`，防止快捷键被全局吞掉。
6. **`Vulkan` 表面已天然兼容，无需修改 `GuiCanvasSurface`**：`GuiVulkanCanvasWindow`（`GuiCanvasSurface.cpp:113-200`）已设置 `WindowTransparentForInput | WindowDoesNotAcceptFocus` 并镜像 `m_host` 光标变化；切忌在渲染表面层打补丁。
7. **禁止在光标闪烁/拖选中调用 `specifyPreviewModified()`**：只有文字内容、字体、颜色、字高、对齐、格式刷、改宽等真实改变 `DmMText` 几何时才调 `specifyPreviewModified()`；光标闪烁与选区遮罩变化只调 `setToolOverlays()`。
8. **去掉历史遗留的 `QCoreApplication::processEvents()`**：原 `MTextEditWidget::keyPressEvent_Undo`/`Redo` 调用 `processEvents()` 是为了绕开子控件 `resize()` 与重绘合并的 Bug；无控件 `MTextEditor` 同步更新世界坐标边界与叠层，**不应保留 `processEvents()`**，以免 Undo/Redo 重入事件循环。
9. **假视图单测语义变更**：原 `tests/interaction/test_text_extension.cpp` 中 `多行文字拉编辑框` 用例断言“假视图没有画布，进入编辑时直接结束”。阶段 4 切换后 `DrawMTextCommand` 仅依赖 `IDocumentView`，假视图下也能进入编辑态（仅无 `QWidget` 顶层窗口时不构造 `UIMTextOptions`，做法与 `ModifyMTextCommand::onStarted()` 一致），须同步更新该用例。
10. **测试链接边界**：`test_render` 只链接 `YiCadShell`（不链接 `YiCadExt_*`），因此 `GsView` 四层叠色与 `GuiDocumentView` 非持有预览/叠层像素测试（GL + Vulkan）必须写在 `tests/render/test_render_canvas.cpp`；`MTextEditor` 与 `DrawMTextCommand` 交互测试写在 `tests/interaction/test_text_extension.cpp`。
11. **分层检查与头文件唯一性**：新建 `GuiOverlayPrimitive.h` 等头文件前确认 `YiCAD/src/` 下无同名文件；`application/view/` 以外不得包含 `UIView.h`；每阶段结束前必须运行 `python tools/check_layering.py`。

---

## 6. 分步实施计划（阶段 1 – 阶段 5）

### [x] 阶段 1：主画布渲染基础设施（`render/gs/` + `render/view/`）

- **完成记录**：已完成 `GsView` 底层混合层 `m_underlay`、通用世界坐标叠层图元头文件 `GuiOverlayPrimitive.h`、`IDocumentView`/`GuiDocumentView` 的叠层图元与非持有借用预览槽位（`m_pTransientRoot` 下挂拥有型与非持有容器）、`FakeDocumentView` 补齐以及 OpenGL/Vulkan 双后端四层叠色像素测试 `RenderCanvasTest.主画布四层叠色与非持有借用预览`；分层检查、Release 构建、全部 8 项 CTest（含 `test_render` 与 `test_render_vulkan`）及安装均通过。

- **目标**：为 `GsView` 增加 `underlay` 混合层，为 `IDocumentView` / `GuiDocumentView` 增加通用叠层图元协议与非持有临时预览槽位；完全与业务解耦，不触碰 `MTextEditWidget` 与 `DrawMTextCommand`。
- **涉及文件**：
  - `YiCAD/src/render/gs/GsView.{h,cpp}`：新增 `m_underlay`、`underlay()`、`m_underlayVertices`；在 `renderFrame()` 叠加通道按 `Blit → Highlight → m_underlay → m_transient → 夹点 + m_overlay` 顺序录制绘制。
  - 新建 `YiCAD/src/render/view/GuiOverlayPrimitive.h`：定义 `GuiOverlayLayer`、`GuiOverlayKind`、`GuiOverlayItem`。
  - `YiCAD/src/render/view/IDocumentView.h`：新增 `setToolOverlays`、`clearToolOverlays`、`setBorrowedPreviewEntity`、`clearBorrowedPreview`。
  - `YiCAD/src/render/view/GuiDocumentView.{h,cpp}`：
    - 将 `m_gsPreview` 改为挂接非持有根容器 `m_pTransientRoot(nullptr, false)`，子容器为原 `m_pPreviewEntityContainer(nullptr, true)` 与新增 `m_pBorrowedPreviewContainer(nullptr, false)`；
    - 实现 `setBorrowedPreviewEntity` / `clearBorrowedPreview`（更新后调 `specifyPreviewModified()` 与 `redraw()`）；
    - 实现 `setToolOverlays` / `clearToolOverlays`；在 `prepareFrame(pixelW, pixelH, dpr)` 中将世界坐标图元按逻辑像素分别填入 `m_gsView->underlay()` 与 `m_gsView->overlay()`。
  - `tests/support/FakeDocumentView.h`（及任何其他测试替身，如 `test_document_listener.cpp` / `test_drafting_settings_and_core_commands.cpp` 若受影响）：补齐新纯虚方法最小实现。
  - `tests/render/test_render_canvas.cpp`：新增 `GuiDocumentView` 主画布四层叠色像素测试（场景实体 → `Underlay` 半透明底板 → 借用预览 `DmMText` + `DmLine` → `Overlay` 半透明选区遮罩 + 光标线段；验证 `clearBorrowedPreview()` 不 `delete` 实体，验证 GL 与 Vulkan 混合色均准确）。
- **验收标准**：
  - `python tools/check_layering.py` 通过；
  - `cmake --build --preset Release` 通过；
  - `ctest --test-dir build/Release -C Release --output-on-failure`（含 `test_render`、`test_render_vulkan`、`test_interaction`）全部通过。

### [x] 阶段 2：交互层与壳层的文本输入 / IME 捕获（`application/` + `shell/`）

- **完成记录**：已完成 `IDocumentView`/`GuiDocumentView`/`FakeDocumentView` 的文本输入模式与焦点接口（`setTextInputActive`、`isTextInputActive`、`focusView` 与 `focusNextPrevChild`）、`IViewTool`/`ViewToolControl`/`BasePlaceTool` 的 IME 事件与查询业务栈分发、`UIView` 文本输入模式路由与 `ShortcutOverride` 拦截及 `onCommandFinished()` 兜底复位、`ApplicationWindow` 兜底转发与浮动命令行抑制，并补齐 `test_view_tool_control.cpp` 与 `test_view_text_input.cpp` 单元测试。

- **目标**：在不改变任何非文本编辑命令行为的前提下，为工具框架与主画布补齐通用文本输入模式、快捷键拦截与 IME 分发。
- **涉及文件**：
  - `YiCAD/src/render/view/IDocumentView.h`、`GuiDocumentView.{h,cpp}`、`tests/support/FakeDocumentView.h`：新增 `setTextInputActive(bool)`、`isTextInputActive() const`、`focusView()`（`GuiDocumentView` 负责切换 `focusPolicy`、`WA_InputMethodEnabled`、`focusNextPrevChild()` 返回 `false` 以及 `setFocus()`）。
  - `YiCAD/src/application/IViewTool.h`、`ViewToolControl.{h,cpp}`、`BasePlaceTool.{h,cpp}`：新增 `inputMethodEvent` 与 `inputMethodQuery` 声明、业务工具栈分发及 `protected` 虚钩子。
  - `YiCAD/src/application/view/UIView.{h,cpp}`：
    - `isTextInputActive()` 为真时，直接接收并分发 `keyPressEvent`、`keyReleaseEvent`、`inputMethodEvent`、`inputMethodQuery`；
    - 重写 `event(QEvent*)` 在文本输入模式下接受编辑按键的 `QEvent::ShortcutOverride`；
    - 在 `onCommandFinished()` 中统一兜底调用 `setTextInputActive(false)`、`clearToolOverlays()`、`clearBorrowedPreview()`。
  - `YiCAD/src/shell/ApplicationWindow.cpp`：
    - `keyPressEvent()` 在 `gv->isTextInputActive()` 为真时先转交 `gv->processKeyEvent(e)`，被接受则立即返回；
    - `eventFilter()` 在 `gv->isTextInputActive()` 为真时抑制 `m_editLine->show()`。
  - `tests/interaction/test_view_tool_control.cpp`（或新增专用测试用例）：验证 `inputMethodEvent`/`inputMethodQuery` 按业务栈优先分发、`isTextInputActive()` 开启/关闭时按键路由与 `ShortcutOverride` 行为、`onCommandFinished()` 兜底复位三项会话态。
- **验收标准**：
  - `python tools/check_layering.py`、`cmake --build --preset Release`、`ctest --test-dir build/Release -C Release --output-on-failure` 全部通过；
  - 现有命令的快捷键（`Ctrl+Z/C/X/V/S/O/N`）、回车确认、Delete 删除、字母弹命令行行为零回退。

### [x] 阶段 3：剥离无控件编辑器核心 `MTextEditor`（`extensions/text/editor/`）

- **完成记录**：已新建过渡薄接口 `IMTextEditHost.h`，将 `MTextEditCmd` 的 4 个宿主依赖子类改接 `IMTextEditHost*`（`MTextEdit_ResizeCmd` 改为纯世界坐标构造）并由旧 `MTextEditWidget` 实现兼容；已新建脱离 `QWidget` 的 `MTextEditor.{h,cpp}`（叠层底板/边框/选区遮罩/光标全部走 `IDocumentView::setToolOverlays()`，零 `processEvents()`，光标闪烁与拖选零 `specifyPreviewModified()`，复用 `DrawMTextCommand` 已有保存提示文案，支持 10px 边缘容差命中/拖拽缩放 Undo/Redo 及 IME `commitString`/`ImCursorRectangle`）；已在 `FakeDocumentView` 补齐光标与缩放系数观测并在 `tests/interaction/test_text_extension.cpp` 新增 3 组无控件 `MTextEditor` 单测；分层检查、Release 构建、全部 8 项 CTest 与安装均通过。

- **目标**：抽离脱离 `QWidget` 的核心编辑器 `MTextEditor`，并通过过渡薄接口 `IMTextEditHost` 解耦 `MTextEditCmd` 的 4 个子类，保证旧 `MTextEditWidget` 在本阶段仍完整可编译可运行。
- **涉及文件**：
  - 新建 `YiCAD/src/extensions/text/editor/IMTextEditHost.h`：仅声明 4 个 `MTextEditCmd` 子类所需的最小能力（读写 4 个选区字符指针、`createChar(QString&, const DmChar*, const DmChar*)`、读写世界坐标右下角与通知边界更新）。
  - 修改 `YiCAD/src/extensions/text/editor/MTextEditCmd.{h,cpp}`：将 4 个关联子类的 `MTextEditWidget*` 改为 `IMTextEditHost*`（`MTextEdit_ResizeCmd` 直接基于世界坐标操作，不依赖 `GuiDocumentView`）；让旧 `MTextEditWidget` 实现 `IMTextEditHost` 以维持兼容。
  - 新建 `YiCAD/src/extensions/text/editor/MTextEditor.{h,cpp}`（继承 `QObject`，实现 `IMTextEditHost`）：
    - 迁移原 `MTextEditWidget` 的全部编辑业务逻辑、格式刷、剪贴板、Undo/Redo（`MTextEditCmdManager`）、选区矩形提取、光标 500ms 定时器、边框 10px 容差命中测试；
    - 渲染全部走 `IDocumentView::setToolOverlays()`：
      - `Underlay`：半透明底板 `QColor(100, 100, 100, 80)`；
      - `Overlay`：1px 细边框 `QColor(210, 210, 210, 200)` + 选区遮罩 `QColor(121, 144, 169, 100)` + 闪烁光标 `QColor(255, 255, 255, 255)`；
    - 仅文字数据/排版/格式/宽度改变时调用 `specifyPreviewModified()`，光标闪烁与拖选**零 `specifyPreviewModified()`**；
    - 提供 `inputMethodEvent` 与 `inputMethodQuery`（`Qt::ImCursorRectangle` 按 `m_view->toGui()` 返回光标矩形）；
    - 去掉历史遗留的 `QCoreApplication::processEvents()`。
  - `tests/interaction/test_text_extension.cpp`：新增脱离 `QWidget` 的 `MTextEditor` 单元测试（在 `FakeDocumentView` 上验证插入、删除、换行、跨段选区、缩放、格式修改、`specifyPreviewModified` 调用计数、光标闪烁不重建预览、Undo/Redo、IME `commitString` 与 `ImCursorRectangle`）。
- **验收标准**：
  - `python tools/check_layering.py`、`cmake --build --preset Release`、`ctest --test-dir build/Release -C Release --output-on-failure` 全部通过；
  - `MTextEditWidget` 仍可正常工作，无死循环或回归。

### [x] 阶段 4：`DrawMTextCommand` / `DrawMTextTool` 切换至主画布就地编辑（`extensions/text/`）

- **完成记录**：已将 `DrawMTextCommand` / `DrawMTextTool` 彻底切换至主画布无控件编辑器 `MTextEditor` 与非持有借用预览/叠层/文本输入模式（移除 `MTextEditWidget` 与 `GuiDocumentView` 强转，旋转文字构造同步旋转 `m_clickPt`，严格按 `setEditing()`→`setIsDrawCursor(false)`→`setCursor(ArrowCursor)`→`setTextInputActive(true)`→`focusView()` 切换，`freeUI()` 先 `detach()` 再 `deleteLater()` 并对称复位会话态，`commit()` 前先调 `freeUI()`，`onEndRequested()` 改用 `UIDialogRunner`，`DrawMTextTool` 覆写 `enterEvent()`/`leaveEvent()` 并委托鼠标/键盘/IME、框外左键提交、右键不误结束、中键放行平移）；已同步补齐 `TestCommandHost::onCommandFinished()` 三项兜底清理；已将 `test_block_edit_undo.cpp` 与 `test_text_extension.cpp` 既有 `MTextEditWidget` 用例迁移到主画布 `MTextEditor` 路径（假视图同样支持进入编辑态）并新增 4 组阶段 4 专项集成测试。分层检查、Release 构建、全部 8 项 CTest（含 `test_interaction` 461/461、`test_render`、`test_render_vulkan`、`shader_toolchain`）及 `cmake --install` 均通过，安装版 `build/Release/bin/YiCAD.exe` 已更新，待人工按第 7.2 节完成 OpenGL/Vulkan 双后端实机走查。

- **目标**：正式切换多行文字新建与双击就地编辑命令到主画布 `MTextEditor`，彻底停止构造 `MTextEditWidget`。
- **涉及文件**：
  - `YiCAD/src/extensions/text/commands/DrawMTextCommand.{h,cpp}`：
    - 移除 `MTextEditWidget` 依赖及 `dynamic_cast<GuiDocumentView*>(view())` 强转；
    - `initDisplayDialogs()`：启用 `HiddenSet` 隐藏原文字、`view()->setBorrowedPreviewEntity(m_pEditingText)`、构造并绑定 `MTextEditor`、启用 `view()->setTextInputActive(true)` 并 `view()->focusView()`；有顶层 `QWidget` 窗口时挂接 `UIMTextOptions`（与 `ModifyMTextCommand::onStarted()` 一致，假视图无窗口时不创建 UI 控件）；
    - `focusEditWidget()` 改为调用 `view()->focusView()`（保持 `UIMTextOptions.cpp` 改动最小）；
    - `freeUI()` / `commit()` / `cancel()` 严格保证先 `m_editor->detach()` → `view()->clearBorrowedPreview()` → `view()->clearToolOverlays()` → `view()->setTextInputActive(false)`，再 `m_pEditingText->update()` 或 `delete`；
    - `DrawMTextTool` 在 `Editing` 状态委托鼠标/键盘/IME 给 `MTextEditor`，框外左键提交，覆写 `leaveEvent()` / `enterEvent()` 防止移到选项条清预览，中键平移与滚轮放行。
  - `tests/interaction/test_text_extension.cpp`：
    - 将全部既有 `MTextEditWidget` 用例（单击定位删换行后 Undo、Delete 可撤销、跨段选区、格式刷、选区遮罩叠层、零宽选区清空等）迁移到主画布 `MTextEditor` 路径；
    - 更新 `多行文字拉编辑框` 用例（假视图现可正常进入编辑态，Esc/提交后正常结束并清空借用预览与文本输入模式）；
    - 增加“编辑中滚轮缩放/中键平移后叠层与点击命中仍准确”“框外单击提交”“鼠标移向选项条不清空编辑态”等验证。
- **验收标准**：
  - `python tools/check_layering.py`、`cmake --build --preset Release`、`ctest --test-dir build/Release -C Release --output-on-failure`、`cmake --install build/Release --config Release` 全部通过；
  - 按第 7.2 节在安装版 `YiCAD.exe` 完成 OpenGL + Vulkan 双后端核心交互走查。

### [x] 阶段 5：清理历史遗留与全量验收

- **完成记录**：已删除旧控件 `MTextEditWidget.{h,cpp}` 与过渡接口 `IMTextEditHost.h`，将 `MTextEditCmd.{h,cpp}` 的 4 个宿主依赖子类直接改接 `MTextEditor*` 并移除 `MTextEditor` 的 `IMTextEditHost` 继承；已将 `GuiPreviewWidget.{h,cpp}` 净化为纯粹的只读小画布（移除 `setCamera()` 与多余 `m_fit`，`container`/`background` 改为私有成员 `m_container`/`m_background`）；已清理 `TextExtension.h`、`MTextEditUndoBase.h`、`DmMTextContentCmd.cpp` 中的过时注释及 `text_zh_cn.ts` 中已废弃的 `MTextEditWidget` 翻译上下文（`text_zh_cn.qm` 编译生成 119/119 已完成译文）。全仓 `doc/` 外零 `MTextEditWidget`/`IMTextEditHost` 引用（区分大小写不敏感）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过；`ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**（`test_math` 0.40s、`test_geometry` 0.80s、`test_graphics` 0.78s、`test_persistence` 1.34s、`test_interaction` 2.73s、`test_render` 107.94s、`test_render_vulkan` 85.63s、`shader_toolchain` 2.24s，总计 201.86s）；`cmake --install build/Release --config Release` 成功更新 `build/Release/bin/YiCAD.exe`；第 7.2 节 OpenGL/Vulkan 双后端实机人工走查已全部通过并完成最终验收。

- **目标**：移除已无引用者的旧控件与过渡接口，让代码库保持最干净状态。
- **涉及文件**：
  - 删除 `YiCAD/src/extensions/text/editor/MTextEditWidget.h`、`YiCAD/src/extensions/text/editor/MTextEditWidget.cpp`；
  - 移除过渡接口 `YiCAD/src/extensions/text/editor/IMTextEditHost.h`，将 `MTextEditCmd.{h,cpp}` 的 4 个子类直接改接 `MTextEditor*`；
  - 更新 `YiCAD/src/render/view/GuiPreviewWidget.h` 文件头注释，移除“以及多行文字编辑器的基类”等历史遗留表述；
  - 若有新增/变更用户可见文案，检查翻译文件（本重构预期不新增文案）。
- **验收标准**：
  - 全仓搜索确认不再存在 `MTextEditWidget`、`IMTextEditHost` 引用；
  - 执行第 7.1 节全部自动化命令全部通过；
  - 执行第 7.2 节完整实机人工走查通过。

---

## 7. 全量验收清单

### 7.1 自动化验证命令

```powershell
python tools/check_layering.py
cmake --build --preset Release
ctest --test-dir build/Release -C Release --output-on-failure
cmake --install build/Release --config Release
```

要求：分层检查退出码 0；Release 全目标编译零新增错误；CTest 全部通过（含 `test_math`、`test_geometry`、`test_graphics`、`test_persistence`、`test_interaction`、`test_render`、`test_render_vulkan`、`shader_toolchain`）；安装成功更新 `build/Release/bin/YiCAD.exe`。

### 7.2 安装版实机人工走查清单（OpenGL 与 Vulkan 各一遍）

- [x] 新建多行文字：拉框预览、进入编辑、输入英文与中文；
- [x] 双击已有普通多行文字与旋转多行文字进行编辑、保存与放弃；
- [x] **半透明视觉**：编辑框底板 `rgba(100,100,100,80)` 透出底下图纸，1px 细边框清晰；
- [x] **选区遮罩**：单行与跨行框选时遮罩半透明叠在文字上方，TrueType 字形与 SHX/下划线/删除线均清晰可读；拖回零宽时遮罩立即消失；
- [x] **闪烁光标**：500ms 正常闪烁、方向键移动流畅，不引起图纸或编辑框闪烁；
- [x] **原生导航**：编辑过程中滚轮缩放、中键平移画布时，编辑框底板、边框、文字、选区遮罩与光标始终精确重合；
- [x] **缩放编辑框**：右边缘、底边缘、右下角拖拽缩放与 Undo/Redo 正常；
- [x] **中文输入法（IME）**：候选框位置精确跟随画布上的编辑光标，上屏文字准确插入光标处；
- [x] **快捷键**：`Ctrl+Z/Y`、`Ctrl+C/X/V`、`Delete`、`Backspace`、`Enter`、`Tab`、`Esc`（弹出保存/放弃/取消提示）全部落在编辑器内，不误触发主窗口浮动命令行或文档级撤销；
- [x] **选项栏联动**：鼠标移到顶部 `UIMTextOptions` 时编辑框不消失；改字体/字高/颜色/粗体/斜体/下划线/对齐/格式刷后文字立即刷新且焦点自动回到画布；
- [x] **提交与外部中断**：框外左键单击立即提交；编辑中切换命令/关闭图纸时弹出保存提示且无崩溃、无残留遮罩或隐藏实体。

### 7.3 最终验收记录（2027-01-01）

- **提交链**：方案定稿 `165662e` → 阶段 1 `fd9abaf` → 阶段 2 `1188029` → 阶段 3 `ffffe90` → 阶段 4 `de4d68a` → 阶段 5 `f478e47`。
- **架构与静态核查**：D1–D10 全部落地；`python tools/check_layering.py` 通过；全仓 `doc/` 外零 `MTextEditWidget`/`IMTextEditHost` 引用；`render/`、`application/`、`shell/` 本次改动零 `MText` 业务命名下沉；`extensions/text/` 零禁止内部头文件包含且零 `processEvents()` 残留；`GuiPreviewWidget` 已净化为纯只读预览控件。
- **自动化验收**：基于 `f478e47` 的 Release 构建与安装（`build/Release/bin/YiCAD.exe`）完成，CTest 8/8 全量通过（含 `test_render` OpenGL 与 `test_render_vulkan` Vulkan 双后端四层叠色测试，以及新增的 15 个渲染/输入/交互回归用例）。
- **人工实机走查**：OpenGL 与 Vulkan 双后端已按第 7.2 节全部 11 项走查通过，本重构方案正式验收闭环。
