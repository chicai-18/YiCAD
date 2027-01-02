# YiCAD 文字实体、字体子系统与 Slug GPU 曲线渲染架构重构与 AI 分步实施计划

本文档给出 YiCAD **字体子系统**、**单行/多行文字实体与编辑器解耦** 以及 **TrueType/OpenType Slug GPU 解析曲线渲染** 的完整架构设计、全链路数学规范、精确 C++23 / GLSL 450 接口契约、易踩坑清单与 **6 个相互独立、可自包含交接的 AI 会话实施步骤（S1–S6）**。

> - **创建日期**：2027-01-02
> - **基准提交**：`264fa7e`（干净基线，可直接按 S1–S6 实施）
> - **状态**：S1–S6 全部实施完成并通过第 7.1 节全量自动化验收（待完成第 7.2 节实机人工走查）

---

### 给后续 AI 会话的阅读指引

**注意：每个新 AI 会话都不会拥有本次对话或前序会话的任何上下文。** 如果你是在一个全新会话中接手本方案的某一个阶段（例如 `S1`、`S2`），请在动手修改任何代码之前，**严格按以下顺序完成自检与阅读**：

1. **必读章节**：完整阅读本文档的：
   - **第 2 节**（现状与根因诊断，含基于 `264fa7e` 实测的文件规模、外部引用清单与真实 Bug 精确行号）；
   - **第 3 节**（已定稿设计决策 **D1–D14，切勿推翻、折中或向用户反问**）；
   - **第 4 节**（目标架构、宽度因子/倾斜角全链路数学规范、精确 C++23 接口契约与 Slug GLSL 450 着色器设计）；
   - **第 5 节**（15 条易踩坑清单与必须守住的核心不变量）；
   - **第 8 节**（前置会话的实施记录、提交哈希、实际偏差与新增/重命名关键符号）；
   - **第 6 节** 中你要执行的**目标步骤条目**（先核对前置依赖已在进度总览勾选 `[x]`）。
2. **必读仓库规范**：遵守仓库根目录 `AGENTS.md` 中的所有工程规范：
   - 4 空格缩进、独立行花括号、UTF-8 编码（MSVC `/utf-8`）、新增/修改注释使用**中文 Doxygen 风格**（`/// @brief ...`）；
   - 严格遵循子系统前缀命名约定：`Dm*`、`Ge*`、`IGi*`/`Gi*`、`Gs*`、`Rhi*`、`GLRhi*`、`VulkanRhi*`、`UI*`；
   - **禁止全仓头文件重名**；每次收尾必须跑 `python tools/check_layering.py`；
   - 开发机 shell 为 Windows PowerShell 5.1，**禁止使用 `&&` 或 `||`**，改用 `;` 并检查 `$LASTEXITCODE`；
   - Plain build 不拷贝 shaders、`keyconfig.xml`、翻译 `.qm` 与 DLL；**构建后必须 `cmake --install build/Release --config Release` 再运行 `YiCAD.exe`**；
   - 若新增/变更用户可见文案，需运行 `update_translations` 并补齐 `.ts` 中文译文。
3. **严格遵守步骤边界**：每个会话只完成当前指定步骤（如 `S1`），严禁违反该步骤的**「本会话禁区」**顺手跨步骤重构。若实施中遇到超出本步骤范围的新发现或 Re-plan 触发条件，停止并说明发现，不要擅自妥协。
4. **交接义务**：步骤验收通过后，必须同步更新本文档顶部“状态”、**第 6 节进度总览**勾选对应项 `[x]`，并在 **第 8 节实施记录表**追加一行（写明日期、提交、完成情况、**实际偏离方案处与新增/重命名的关键文件名或符号名**、完整验证结果），供下一个零上下文 AI 会话无缝接棒。

#### 新 AI 会话启动提示词模板（可直接复制使用）

```text
请严格按照 doc/TEXT_FONT_SLUG_REFACTOR_PLAN.md 执行步骤 <填入编号，如 S1 / S2 / S3 / S4 / S5 / S6>。

开始前请先阅读：
1. 仓库根目录 AGENTS.md
2. doc/TEXT_FONT_SLUG_REFACTOR_PLAN.md 的第 2、3、4、5、8 节，以及第 6 节的步骤 <编号>

要求：
- 严格遵循第 3 节已定稿决策 D1–D14，不要推翻或重新询问已定稿的架构选型与兼容策略。
- 严格遵守步骤 <编号> 的“本会话禁区”，不要擅自跨步骤扩大修改范围。
- 实施完成后运行第 7.1 节的全部自动化验证命令（分层检查、Release 构建与安装、带 YICAD_GS_VERIFY=1 与 YICAD_UNDO_VERIFY=1 的全量 8 项 CTest）。
- 所有验证通过后，勾选 doc/TEXT_FONT_SLUG_REFACTOR_PLAN.md 第 6 节进度总览对应项，更新顶部状态，并在第 8 节追加完整的实施记录与实际偏差说明（供下一个全新 AI 会话接手）。
```

---

## 1. 重构目标、背景与工业 CAD 文字渲染技术选型

### 1.1 重构背景与总体原则

YiCAD 在此前的几轮重构中，外围架构已全面对齐现代工业 CAD 范式：

- **渲染层**（[RENDER_PLAN.md](file:///e:/dev/YiCAD-github/YiCAD/doc/RENDER_PLAN.md)）：已建立 `Model -> GI -> GS -> RHI (OpenGL 4.3 core / Vulkan 1.3)` 管线与双后端一致的着色器工具链（GLSL 450 → SPIR-V + GLSL 430）；
- **数据模型层**（[MODEL_ARCHITECTURE_REFACTOR_PLAN.md](file:///e:/dev/YiCAD-github/YiCAD/doc/MODEL_ARCHITECTURE_REFACTOR_PLAN.md)）：已完成 `DmObject`/`DmTypedId<T>`、`Ge*` 3D 纯数学内核、OCS `normal`/`elevation`、`IDmFiler`/`OcdBinaryFiler`、插件 C ABI v5 与 `DmChar`/`DmCharTemplate`/`DmMTextLine`/`DmMTextParagraph` 脱离 `DmEntity`；
- **多行文字就地编辑**（[MTEXT_INPLACE_EDIT_PLAN.md](file:///e:/dev/YiCAD-github/YiCAD/doc/MTEXT_INPLACE_EDIT_PLAN.md)）：已取消独立子 GPU 控件 `MTextEditWidget`，迁移为主画布四层半透明叠色 + 非持有借用预览 + 无控件 `MTextEditor`。

在此基础上，**文字实体、字体子系统与 TrueType 三角化渲染路径**已成为全仓最突出的结构短板。本次重构原则：**不考虑实现复杂度，以架构合理性为第一优先**，一次性将其重塑为纯净、正交、高性能、支持任意仿射变形（含 `widthFactor` 与 `slashAngle`）的工业级 CAD 文字内核。

### 1.2 工业 CAD 文字渲染技术对比与选型结论

工业 CAD 必须同时支持 **SHX 笔画字体** 与 **TrueType/OpenType 轮廓字体**，并满足 $10^{-3}$～$10^{6}$ 倍超大动态缩放、任意旋转/镜像/宽度因子/倾斜角/非等比块参照，以及屏幕与打印/导出的严格一致。

| 技术路线 | 原理简述 | 典型代表 | 优点 | 缺点 / 对 YiCAD 的结论 |
|---|---|---|---|---|
| **SHX 矢量笔画实例化** | 保留折线与圆弧，走常规 `Segment`/`Arc` 管线 | AutoCAD、ODA、BricsCAD、中望、浩辰 | 天然兼容 CAD 线宽/选择/精确缩放 | **采用**：仅剥离 `DmEntity` 封装并补全完整 SHX 字节码 VM |
| **TTF 静态三角化 + 实例化（现状）** | 轮廓固定离散 → CPU CDT 三角剖分 → 共享网格实例化 | ODA 默认路径、部分 GL CAD | 管线极简、复用 `Fill` | **淘汰**：中文 2000+ 不同汉字产生数万条极小间接命令；中字号亚像素微三角过绘与断笔；CDT 偶奇规则造成自交笔画白洞；放大有折线；首次加载 CDT 阻塞；拾取/炸开易产生海量碎 `DmSolid` |
| **混合位图 Atlas + 大字切矢量** | 轴对齐中小字光栅化进纹理 Atlas，大字/旋转切矢量 | AutoCAD 经典方案、中望、浩辰 | 8–18 px 小字带 Hinting 极清晰 | 需维护双渲染路径与图集淘汰；旋转/倾斜/非等比文字仍需回退矢量，架构复杂度分散 |
| **MSDF / MTSDF 距离场图集** | 多通道有向距离场，`median(r,g,b)` 还原锐角 | 游戏 UI、轻量化 WebGL 看图 | 1 Quad/字、旋转缩放简单 | **淘汰**：复杂汉字在 32×32/48×48 下易通道粘连出伪影；提高分辨率导致显存与实时生成耗时暴涨 |
| **Stencil-then-Cover** | Triangle Fan 写模板算绕数再 Cover 填色 | Skia、NV_path_rendering | 0 三角剖分、天然 Non-Zero | **淘汰**：强依赖 Stencil、双 Pass 破坏绘图次序交错、高 Overdraw |
| **Slug GPU 解析曲线渲染（3A）** | 不三角化！只存二次贝塞尔控制点 + 水平/垂直 Band 索引；每字固定画 1 个动态外扩 Quad，片元着色器解析求交算 Non-Zero 绕数与精确面积覆盖率 | Eric Lengyel 公有领域算法、现代 GPU 矢量引擎 | **0 CPU 三角剖分**；**一套管线统一所有缩放与任意仿射变形**；数学级光滑无限放大；天然 Non-Zero 绕数（无白洞）；**同分块所有不同汉字合批 1 条间接命令** | **选定（D2）**：GL 4.3 / Vulkan 1.3 原生支持所需 TBO + 片元 SSBO，零新 RHI 接口 |

---

## 2. 现状与根因诊断（基于提交 `264fa7e` 实测）

### 2.1 文件规模与影响面实测

`YiCAD/src/model/entity/text/` 共 **28 个文件、超 11,000 行代码**。主要重文件规模如下：

| 文件 | 行数 | 字节数 | 主要职责现状 |
|---|---:|---:|---|
| `DmMText.cpp` | 2,433 | 69,502 | 持久化实体 + 50+ 富文本编辑器光标/选区/按键操作 |
| `DmFont.cpp` | 1,739 | 51,129 | ShxASCII/Unifont/BigFont + FreeType + 回调 + CDT + 缓存 + 回退 |
| `DmMTextContentCmd.cpp` | 1,617 | 58,065 | MText 格式化串解析与生成（大量裸 `new`） |
| `DmText.cpp` | 1,287 | 39,282 | 单行文字实体 + 多遍字符变换排版 |
| `DmMTextParagraph.cpp` | 1,013 | 26,335 | 段落树节点 |
| `DmChar.cpp` | 728 | 20,441 | 单个字符重节点（含 3 个 `unique_ptr<DmLine>` 与惰性 `DmSolid` 缓存） |
| `DmFontList.cpp` | 510 | 13,922 | 全局单例字体列表（全量预加载与裸指针管理） |
| `DmMTextLine.cpp` | 493 | 12,816 | 行树节点 |
| `DmCharTemplate.cpp` | 434 | 13,028 | 字形模板（持 `DmEntity` 笔画与非索引三角形） |
| `DmTextStyle.cpp` | 420 | 12,318 | 文字样式表记录 |

**外部直接引用点（全仓实测）**：

- `YiCAD/src/extensions/text/`：`editor/`（`MTextEditor`、`MTextEditCmd`、`MTextEditContext`）、`commands/`（`DrawMTextCommand`、`DrawTextCommand`、`ModifyMTextCommand`）、`ui/`（`UIDlgTextStyle`、`UIFontBox`、`UIMTextOptions`、`UIDlgText`）；
- `YiCAD/src/extensions/modify/commands/ModifyExplodeCommand.cpp`（分解 `DmMText` 为 `DmText`）；
- `YiCAD/src/model/entity/DmGiExplode.cpp`（`glyphRun()` 炸开 TTF 为碎 `DmSolid`）；
- `YiCAD/src/model/io/DmGiReferenceCodec.cpp`（GI 流字体名编解码）；
- `YiCAD/src/model/entity/dimension/DmDimension*.cpp`（标注生成文字与测量宽/高）；
- `YiCAD/src/shell/plugin_runtime/HostApi.cpp`、`PluginGi.cpp`（导入文字样式与插件文字绘制）；
- `YiCAD/src/shell/ApplicationWindow.cpp`（第 1398 行 `DMFONTLIST->deleteFontList()`）、`Main.cpp`；
- `YiCAD/src/render/gs/GsCompiler.cpp`、`GsModel.cpp`（`glyphRun()` 与字形共享实例化）；
- `YiCAD/src/application/FontLocator.{h,cpp}`、`AppRuntimeService.{h,cpp}`（DirectWrite 仅收集路径）；
- `tests/`：`tests/graphics/test_graphics_text.cpp`、`test_graphics_stream.cpp`、`GiTextDump.{h,cpp}`；`tests/interaction/test_text_extension.cpp`、`test_modify_commands.cpp`、`test_block_edit_undo.cpp`、`test_dxf_encoding.cpp`、`test_plugin_entity.cpp`；`tests/geometry/test_entity_transform.cpp`、`test_geometry_spatial_query.cpp`、`test_geometry_document_transfer.cpp`；`tests/persistence/test_memento.cpp`、`test_persistence_roundtrip.cpp`、`test_persistence_document.cpp`、`test_object_id.cpp`；`tests/render/RenderHarness.cpp`、`test_render_lod.cpp`、`test_render_canvas.cpp`、`test_render_linetype.cpp`。

### 2.2 十项已实测确认的结构缺陷与真实 Bug

| 编号 | 缺陷类别 | 精确代码位置（`264fa7e`） | 根因与实际影响 |
|---|---|---|---|
| **B1** | `DmFont` 上帝类与状态污染 | `DmFont.h:269-270`、`DmFont.cpp` 全文（1739 行） | 四类字体逻辑、文件 I/O、SHX VM、FreeType 回调、CDT 剖分、字形缓存、回退表全揉在一类；临时解析缓冲 `m_sysFontPts`/`m_moveToIdx` 直接挂为成员变量，不可重入。 |
| **B2** | 启动全量预加载 + 内存泄漏 | `DmFontList.cpp:112-246`、`234`、`450-454` | 首次调用 `requestSysFont()` 即打开系统全部 200～500 个 TTF/TTC，逐一执行 `FT_New_Face` + `FT_Set_Pixel_Sizes(10000)` + `'A'` 轮廓分解并永久驻留；第 234 行擦除无效字体与 `clearFonts()`（第 450–454 行）均未 `delete` 裸指针。 |
| **B3** | `.ttc` 多子族丢失与 SHX 逐字节读盘 | `DmFont.cpp:634`、`364-368`、`394-398`、`426-430` | `FT_New_Face(..., 0, ...)` 硬编码索引 0，`simsun.ttc` 中的 `NSimSun` 等次级 face 无法加载；`readShx()` 双层循环逐字节 `seekg + read(1)`，读 `gbcbig.shx` 触发数十万次流定位。 |
| **B4** | 度量、绕数、采样、编码与 SHX 指令缺陷 | `DmFont.cpp:104-106`、`572-580`、`604`、`931`、`995`、`1070`、`1553-1565`、`1663`；`ConstrainedDelaunayTriangulation.cpp:133` | ① 用轮廓 `maxX` 替代真实 `advanceWidth`（`horiAdvance` / SHX 末笔位置），迫使排版硬凑 `CHARGAPFACTOR = 0.05` / `HORIZONTALLETTERSPACEFACTOR = 0.1`；② `CDT::eraseOuterTrianglesAndHoles()` 为偶奇规则（Even-Odd），而 TTF 为非零绕数规则（Non-Zero），自交笔画交叉处出现白洞；③ 二阶贝塞尔硬编码非对称采样 `{0.2, 0.5, 0.7}` 固定 4 段、三阶固定 8 段；④ `ShxUnifont` 对 `>=256` 误走 `toLocal8Bit()` 而非 Unicode 码点，TTF 截断为 `unsigned short` 不支持非 BMP；⑤ SHX 忽略 `_5PushPosition`、`_6PopPosition`、`_7InsertSubShape`、`_11ArcComplex` 与 `_14OnlyForVertical`。 |
| **B5** | `DmCharTemplate` 重型存储 | `DmCharTemplate.h:169-170` | SHX 笔画存成完整 `DmPolyline`/`DmCircle`（`std::vector<std::unique_ptr<DmEntity>>`）；TTF 存成非索引 `std::vector<GeTriangle3d>`（72B/三角形，顶点重复 3～6 倍）且丢失原始曲线轮廓。 |
| **B6** | 默认兜底样式空指针 Bug 与拼写错误 | `DmTextStyleTable.cpp:72-98`（尤其 84、90 行）；`DmTextStyle.h:59`；`DmTextStyle.cpp:365-370` | `initDefaultStyle()` 查完 `pSysFont` 后立刻置 `isSystemFont = false`、`pSysFont = nullptr`（且未设 `pAsciiFont`），未知字符 `"?"` 回退样式无字体可用；`widhFactor` 拼写错误；`filerIn()` 硬编码 `simsun -> 宋体`。 |
| **B7** | 拾取与炸开引发 `DmSolid` 对象爆炸 | `DmChar.cpp:166-178`；`DmGiExplode.cpp:477-492` | 鼠标点选 TrueType 文字触发 `ensureGlyphStrokes()`，将每个三角形 `new` 成独立 `DmSolid` 并常驻缓存（20 个汉字瞬间堆分配 4,000～6,000 个 `DmSolid`）；`DmGiExplode::triangles()` 同样炸出海量碎 `DmSolid`。 |
| **B8** | `DmMText` 实体与编辑器 DOM 强耦合 | `DmMText.{h,cpp}`（2,433 行）；`DmMTextContentCmd.cpp`；`MTextEditor.{h,cpp}`；`MTextEditCmd.{h,cpp}` | `DmMText` 承担 50+ 光标/选区/按键操作；图纸 99.99% 只读文字常驻 `Paragraph -> Line -> DmChar` 三层堆树（每字符约 250～300+ 字节，40 万字符占 120+ MB）；`DmMTextContentCmd.cpp` 满是裸 `new MTextContentCmd*` 且不支持嵌套 `{...}` 作用域；`MTextEditor`/`MTextEditCmd` 持 6 个易悬空裸 `DmChar*`；`DmText`/`DmMText` 的 `m_data` 无意义使用 `std::shared_ptr`。 |
| **B9** | `DmText`/`DmMText` 排版割裂与冗余遍历 | `DmText.cpp:915-1060`；`DmMText.cpp` | 两者各自维护不一致的空格/字距魔数（`0.8/0.1` vs `0.2/0.05`）；`DmText` 未实现 `%%u`/`%%o` 下/上划线；布局时连续 4～6 遍遍历字符逐遍重算包围盒；`DmMText::getNearestEndpoint()` 永远返回 `std::nullopt`。 |
| **B10** | 中文大段图纸 Indirect Draw 碎片化 | `GsModel.cpp:1985-2000`、`2168-2191`；`doc/RENDER_PLAN.md:1190` | 按 `(分块 Cell, 共享字形 Shared)` 发 `RhiDrawIndirectArgs`。建筑总说明/材料表常有 2,000+ 不同汉字，单分块每字仅出现 1～3 次，导致每帧产生数万条极小间接命令。 |

---

## 3. 已定稿设计决策（D1–D14，Locked-In Decisions）

以下 14 项决策已与项目维护者明确确认。**后续所有 AI 会话必须严格执行，不得推翻、折中或向用户重复确认。**

| 编号 | 决策主题 | 已定稿方案 | 约束与影响 |
|---|---|---|---|
| **D1** | 重构范围 | **全量落地（S1–S6：字体子系统 + Slug 3A 渲染 + 统一布局 + 实体/编辑器解耦 + 清理遗留）** | 不保留长期半成品兼容层，一次对齐工业 CAD 范式。 |
| **D2** | TTF 渲染路线 | **3A：Slug GPU 二次贝塞尔解析曲线渲染** | 彻底取消 TrueType 的 CPU CDT 三角剖分；GL 4.3 与 Vulkan 1.3 共用一套 GLSL 450 源码；契合 `RENDER_PLAN.md` D12 全矢量精确原则。 |
| **D3** | SHX 渲染路线 | **保留矢量笔画 + `GsClass::Segment`/`Arc` 共享几何实例化与 `< 2px` 细条 LOD** | 剥离 `DmEntity` 笔画包装，修复 SHX VM（位置栈/子形/复杂弧/Unifont/BigFont）。 |
| **D4** | 排版度量与基线刷新 | **采用真实 `advanceWidth` + `capHeight = 1.0` 归一化；允许更新文字渲染基线** | S1–S3 期间禁止改任何既有基线；S4/S6 切换后经人工审查差异图再用 `YICAD_RENDER_UPDATE_BASELINE=1` 刷新。 |
| **D5** | 宽度因子与倾斜角顺序 | **先横向缩放 `widthFactor`，再水平切变 `slashAngle`** | 对齐 AutoCAD `AcDbText`/DXF 规范：竖直笔画倾角恒等于 `slashAngle`（不受 `widthFactor` 扭曲）；`advance` 仅乘 `widthFactor`；装饰线端点随 $+y_d \tan\theta$ 偏移。 |
| **D6** | 合成粗体与斜体 | **缺子族 TTF/TTC 支持真实矢量合成粗体与斜体** | 粗体在 FreeType 提取轮廓前调用 `FT_Outline_Embolden` 并独立缓存；缺斜体文件时在布局矩阵累加 $+12^\circ$（$\tan 12^\circ \approx 0.21255656$）倾斜角。 |
| **D7** | 场景通道深度与混合策略 | **新增 `GsPipelineVariant::SceneBlend`，`GsClass::Glyph` 排在不透明图元之后** | `SceneBlend`：`depthTestEnabled = true`、`depthWriteEnabled = false`、`depthCompare = LessOrEqual`、`blendEnabled = true (SrcAlpha, OneMinusSrcAlpha)`；同分块内字形按顶层 `node->order` 升序排列；叠加/高亮/预览通道用 `GsPipelineVariant::Blend`。 |
| **D8** | 渐进绘制次序 | **渐进分块中，所有不透明图元分块先绘制完毕，`Glyph` 分块排在尾部** | 确保多帧渐进绘制时全部不透明深度已完整写入，后帧底图线段绝不误盖前帧已绘制文字。 |
| **D9** | Slug GPU 缓冲与 RHI 布局 | **新增 `GsLayout::GlyphCache`（set 3）：顶点 1 `TexelBuffer` + 片段 2 `StorageBuffer`** | 100% 满足 `tools/compile_shaders.py` 与 GL 4.3 / Vulkan 1.3 约束（顶点不用 SSBO、片段 SSBO 最小规范 ≥128 MB）；复用 `GsArena` 自动扩容，零 RHI 新接口。 |
| **D10** | `GsGlyphCache` 归属与防 ABA 键 | **归 `GsDevice` 进程共享；键为 `(uint64_t fontCacheId, char32_t code)`** | 防止字体重载后的裸指针地址 ABA 冲突；并发编译用 `std::shared_mutex`，仅在渲染线程 `GsView::renderFrame()` 前调 `sync()` 上传与重建绑定组。 |
| **D11** | 零 FreeType 启动枚举与显式生命周期 | **扩展 `IDmResourceLocator::enumerateFonts()`；Windows DirectWrite 零 `FT_New_Face`；`DmFontManager` 以 `unique_ptr<IDmFont>` 持有** | 启动扫描仅采集族名、本地化名、粗斜体、`.ttc` `faceIndex` 与文件路径；首次用字时惰性打开；支持 `FONTALT` 与分级回退；消灭裸指针泄漏。 |
| **D12** | 扁平只读 `DmTextLayout` + 编辑器 DOM 下沉 | **`DmText`/`DmMText` 仅持值成员 `TextData`/`MTextData` 与扁平 `DmTextLayout`；编辑 DOM 下沉至 `extensions/text/editor/MTextEditDocument`** | 消除 `shared_ptr<TextData>`/`shared_ptr<MTextData>` 与常驻三层指针树；编辑器光标/选区改用安全值坐标 `MTextPos{para, offset}`，消灭全部裸 `DmChar*`。 |
| **D13** | 拾取零分配 & 炸开无碎三角形 | **点选走 `T_glyph.inverse()` 局部精确求距（0 堆分配）；炸开 TTF 输出闭合轮廓 `DmPolyline`** | 彻底移除 `ensureGlyphStrokes()` 生成数千 `DmSolid` 的行为；`ModifyExplodeCommand` 分解 `DmMText` 按连续样式行/段产出 `DmText`（保留 `widthFactor`/`slashAngle`/`height`/`angle`）。 |
| **D14** | 序列化 / C ABI v5 兼容 & 镜像可读性 | **保持 `.ycd` `filerOut`/`filerIn` 字段序列与插件 C ABI v5 布局不变；`DmText::transformBy` 镜像保持可读性** | 仅在 `HostApi.cpp`/`PluginGi.cpp` 内部适配新字体 API；非镜像非等比缩放/切变通过 2×2 QR 分解精确保持 `height`/`widthFactor`/`slashAngle`；镜像路径严格保持 `Math2d::isAngleReadable(text.getAngle())`（匹配 `tests/geometry/test_entity_transform.cpp:410-411`）。 |

---

## 4. 目标架构详细设计与精确接口/着色器契约

### 4.1 总体架构图

```mermaid
flowchart TB
    subgraph App["application/ & shell/"]
        FL["FontLocator (DirectWrite 零 FT 枚举 + .ttc faceIndex + 本地化名)"]
        ARS["AppRuntimeService (实现 IDmResourceLocator::enumerateFonts)"]
        FL --> ARS
    end

    subgraph ModelFont["model/font/ (新增目录，归属 YiCadModel)"]
        FM["DmFontManager (unique_ptr 生命周期 + FONTALT + 分级回退)"]
        IF["IDmFont : IGiFont (fontCacheId / fontKind / glyph / glyphOutline / glyphExtent)"]
        SHX["DmShxFont (整块读盘 + 完整 SHX VM + 位置栈/子形 + 真实 advance)"]
        TTF["DmTrueTypeFont (惰性 FT_Face + FT_LOAD_NO_SCALE + 二次贝塞尔 + 合成粗体)"]
        GL["DmGlyph (纯值 POD: Metrics + StrokePath / QuadContours + ConvexHull)"]
        FM --> IF
        IF <|-- SHX
        IF <|-- TTF
        SHX --> GL
        TTF --> GL
    end

    subgraph ModelText["model/entity/text/"]
        TS["DmTextStyle (描述符值字段 + 惰性 IDmFont* 解析)"]
        PARSER["DmMTextParser / DmMTextSerializer (栈式嵌套 {} AST，零裸 new)"]
        ENGINE["DmTextLayoutEngine (统一单行/多行排版，严格处理 widthFactor & slashAngle)"]
        LAYOUT["DmTextLayout (扁平连续 DmLayoutGlyph + 合并装饰线 + 零分配精确拾取)"]
        TXT["DmText / DmAttribute / DmAttributeDefinition"]
        MTXT["DmMText (纯数据库实体，约 450 行，无编辑 DOM)"]
        TXT --> LAYOUT
        MTXT --> LAYOUT
        ENGINE --> LAYOUT
        PARSER --> ENGINE
        TS --> ENGINE
    end

    subgraph ExtText["extensions/text/editor/"]
        EDOM["MTextEditDocument (仅编辑期构建，MTextPos 安全索引)"]
        ED["MTextEditor + MTextEditCmd"]
        ED --> EDOM
        EDOM -. "实时生成预览布局" .-> MTXT
    end

    subgraph RenderGS["render/gs/ & res/shaders/"]
        GC["GsGlyphCache (GsDevice 共享: GlyphTable TBO + Curves/Bands SSBO)"]
        COMP["GsCompiler::glyphRun()"]
        GM["GsModel (SHX 走 Shared Segment/Arc; TTF 走 GsClass::Glyph 合批)"]
        GV["GsView (Opaque -> GsClass::Glyph SceneBlend / Blend)"]
        SH["gs_glyph.vert / gs_glyph.frag (各向异性外扩 + Slug 双向 Band 解析)"]
        COMP --> GM
        GM --> GC
        GM --> GV
        GV --> SH
        GC --> SH
    end

    ARS --> FM
    IF --> COMP
    LAYOUT -- "GiGlyphRun + 合并装饰线" --> COMP
```

---

### 4.2 宽度因子（`widthFactor`）与倾斜角（`slashAngle`）全链路数学规范

此数学契约贯穿 **排版、包围盒、装饰线、实体变换、点选拾取、Slug 顶点外扩、Slug 片元抗锯齿** 全部 7 个环节，必须严格统一：

#### （1）规范化 Em 坐标系（Normalized Em Space）
- **基线**：$y = 0$；
- **大写字母高度（capHeight）归一化为 $1.0$**：
  - **TTF/OTF**：以 `FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP` 在字体原始设计单位下提取；归一化基准 $U_{\text{cap}}$ 优先取 OS/2 表 `sCapHeight`（$> 0$），否则取字形 `'H'` 或 `'A'` 的轮廓高 `yMax - yMin`（$> 0$），最后回退 `face->ascender`；
  - **SHX**：归一化基准优先取 `m_shxAbove`（$> 0$），否则取 `m_shxHeight`（对齐 AutoCAD 规范）。
- **真实前进宽**：`advanceX = horiAdvance / U_cap`（TTF）或笔画执行完毕后当前笔位置 `curPt.x / U_cap`（SHX，若 `curPt.x <= 0` 则回退 `maxX`）。

#### （2）单字符仿射变换与一次性文字合成矩阵
设字高 $H > 0$，宽度因子 $w_f > 10^{-4}$，总倾斜角 $\theta = \operatorname{clamp}(\theta_{\text{oblique}} + \theta_{\text{synthItalic}},\; -85^\circ,\; +85^\circ)$（其中 $\theta_{\text{synthItalic}} = 12^\circ$ 仅在需要斜体且字体族无真斜体文件时叠加），基线游标 $(x_0, y_0)$：

$$
M_{\text{char}} =
\begin{pmatrix}
H \cdot w_f & H \cdot \tan\theta & x_0 \\
0 & H & y_0 \\
0 & 0 & 1
\end{pmatrix}
$$

- **先横向缩放 $w_f$、再水平切变 $\theta$**：$x' = (H \cdot w_f) x + (H \cdot \tan\theta) y + x_0$，$y' = H y + y_0$；竖直笔画倾斜角始终严格等于 $\theta$，不受 $w_f$ 扭曲；
- **字符前进宽**：$\Delta x = \text{advanceX} \cdot H \cdot w_f$（不含 $\tan\theta$，倾斜不改变步进）；
- **单行文字 Fit / Aligned**：
  - `kTextFit`：固定 $H$，按两点距离 $L$ 求 $w_{f,\text{eff}} = w_f \cdot (L / W_{\text{raw}})$；
  - `kTextAligned`：固定 $w_f$，求 $H_{\text{eff}} = L / W_{\text{raw}}$；
- **文字级一次性合成**：将对齐平移、颠倒（`upsideDown`：$S(1, -1)$）、反向（`reverseDirection`：$S(-1, 1)$）、旋转 $R(\alpha)$、插入点平移合并为单个矩阵 $M_{\text{text}}$，单遍乘出每个字形的最终变换：

  $$
  T_{\text{glyph}} = M_{\text{text}} \cdot M_{\text{char}}
  $$
- **倾斜装饰线**：相邻同样式/同修饰开关的字符合并为 1 条 `DmLayoutDecoration` 线段；相对基线高度为 $y_d$（上划线 $+1.15 H$、删除线 $+0.40 H$、下划线 $-0.25 H$）且倾斜角为 $\theta$ 时，局部端点 X 坐标同步施加 $+y_d \cdot \tan\theta$ 偏移，再经 $M_{\text{text}}$ 变换到世界坐标。

#### （3）`DmText::transformBy(const GeMatrix3d& xform)` 的 2×2 QR 分解
设原文字 OCS 基 $(e_x, e_y, n)$、原旋转角 $\alpha$、基线单位向量 $d_0 = (\cos\alpha, \sin\alpha)$、法向垂直向量 $p_0 = (-\sin\alpha, \cos\alpha)$，经变换矩阵 `xform` 的线性部分作用得 $u = A d_0$、$v = A p_0$：
1. 若 $\det(u, v) < 0$（含镜像）：沿用既有 `MIRRTEXT = 0` 可读性规则调整 `angle`、`alignment`、`horzMode`、`position`（确保 `Math2d::isAngleReadable(text.getAngle())` 成立）；
2. 计算新旋转角 $\alpha' = \operatorname{atan2}(u \cdot e'_y,\; u \cdot e'_x)$，构造新基线单位向量 $\hat{u} = u / \|u\|$ 与逆时针正交单位向量 $\hat{u}_\perp = (-\hat{u}_y, \hat{u}_x)$，在局部轴下得上三角矩阵：
   $$
   r_{00} = \|u\|, \qquad r_{01} = v \cdot \hat{u}, \qquad r_{11} = v \cdot \hat{u}_\perp
   $$
   结合原 $(H, w_f, \theta)$ 组成的原局部线性阵 $L_0 = \begin{pmatrix} H w_f & H \tan\theta \\ 0 & H \end{pmatrix}$ 与 $R_{\text{new}} = \begin{pmatrix} r_{00} & r_{01} \\ 0 & r_{11} \end{pmatrix}$，计算合成上三角阵 $L_1 = R_{\text{new}} \cdot L_0 = \begin{pmatrix} l_{00} & l_{01} \\ 0 & l_{11} \end{pmatrix}$：
   $$
   H' = |l_{11}|, \qquad w'_f = \frac{l_{00}}{l_{11}}, \qquad \theta' = \operatorname{atan}\!\left(\frac{l_{01}}{l_{11}}\right)
   $$
   当 $|\theta'| \le 85^\circ$ 且 $w'_f > 10^{-4}$ 时完整写回 `TextData` 并调用 `update()`，非等比缩放与切变无损保真！

#### （4）紧致包围盒与零分配精确拾取
- **包围盒**：`DmGlyph` 缓存 em 空间 2D 凸包 `m_convexHull`（以及 SHX 圆/圆弧缓存）；`expandTransformedBounds(T_glyph, ioBounds)` 在轴对齐时走 O(1) 角点快路径，旋转/切变时变换凸包顶点与圆/圆弧仿射像椭圆极值，得到紧致 AABB。
- **零分配拾取**：`distanceToPoint(worldPt)` 先按实体包围盒 → 行包围盒 → 字符粗包围盒剪枝，命中后求 $p_{\text{em}} = T_{\text{glyph}}^{-1}(p_{\text{world}})$：
  - **TTF**：对 `GiGlyphOutline` 的每条二次贝塞尔段做精确 CPU Non-Zero 绕数判定（严格与 Slug `calcRootCode` 相同逻辑）；绕数 $\neq 0$ 返回 `0.0`，否则求到各段控制折线/采样点的最近点 $q_{\text{em}}$ 并返回 $\|T_{\text{glyph}}(q_{\text{em}}) - p_{\text{world}}\|$；
  - **SHX**：对纯数学折线/圆/圆弧求最近点 $q_{\text{em}}$ 并映回世界距离。**全程零 `new`、零临时 `DmSolid`**。

---

### 4.3 新字体子系统精确 C++23 接口契约

#### （1）`YiCAD/src/model/graphics/GiGlyphOutline.h` `[NEW]`
```cpp
#ifndef GIGLYPHOUTLINE_H
#define GIGLYPHOUTLINE_H

#include <cstdint>
#include <vector>

#include "GePoint3d.h"

/// @brief 字体几何表达类型（决定 GS 编译分流）
enum class GiFontKind : std::uint8_t
{
    Stroke,   ///< 矢量笔画字体（SHX），走 GsClass::Segment/Arc 共享几何实例化
    Outline   ///< 闭合轮廓字体（TTF/OTF），走 Slug GPU 曲线渲染（GsClass::Glyph）
};

/// @brief 单段二次贝塞尔曲线（字形规范化 em 空间）
struct GiQuadBezier
{
    GePoint3d p0;
    GePoint3d p1;
    GePoint3d p2;
};

/// @brief 一条闭合二次贝塞尔轮廓环（相邻段首尾相连，末段 p2 回到首段 p0）
struct GiQuadContour
{
    std::vector<GiQuadBezier> curves;
};

/// @brief 单个字形的规范化二次贝塞尔轮廓集（Non-Zero Winding 语义）
struct GiGlyphOutline
{
    std::vector<GiQuadContour> contours;
    double minX = 0.0;
    double minY = 0.0;
    double maxX = 0.0;
    double maxY = 0.0;

    bool empty() const noexcept { return contours.empty(); }
};

#endif // GIGLYPHOUTLINE_H
```

#### （2）`YiCAD/src/model/graphics/IGiFont.h` `[MODIFY]`
为支持 S1–S5 过渡期旧 `DmFont` 零破坏编译，新增方法提供安全默认实现（S6 全部迁移完成后可收紧为纯虚）：
```cpp
class IGiFont
{
public:
    virtual ~IGiFont() = default;

    /// @brief 进程内唯一单调递增的字体缓存 ID（防字体重载裸指针地址 ABA 冲突）
    virtual std::uint64_t fontCacheId() const noexcept { return reinterpret_cast<std::uintptr_t>(this); }

    /// @brief 字体几何表达类型（旧 DmFont 默认返回 Stroke，新 DmTrueTypeFont 返回 Outline）
    virtual GiFontKind fontKind() const noexcept { return GiFontKind::Stroke; }

    /// @brief 字符码对应的矢量字形（Stroke 字体使用；Outline 字体可返回 nullptr）
    virtual const IGiDrawable* glyph(char32_t code) const = 0;

    /// @brief 字符码对应的二次贝塞尔轮廓（Outline 字体使用；Stroke 字体返回 nullptr）
    virtual const GiGlyphOutline* glyphOutline(char32_t code) const { Q_UNUSED(code); return nullptr; }

    /// @brief 字形在 em 空间的横向范围（小字细条 LOD 与宽度估算用）
    virtual bool glyphExtent(char32_t code, double& minX, double& maxX) const
    {
        Q_UNUSED(code); Q_UNUSED(minX); Q_UNUSED(maxX);
        return false;
    }
};
```
> 注：为保持 `IGiFont.h` 不引入 Qt 头文件，实际代码用 `(void)code;` 替代 `Q_UNUSED`。

#### （3）`YiCAD/src/model/font/DmFontTypes.h` `[NEW]`
```cpp
enum class DmFontKind : std::uint8_t
{
    ShxAscii,
    ShxUnifont,
    ShxBigFont,
    TrueType,
    Invalid
};

/// @brief 轻量字体描述符（启动枚举阶段零 FT_New_Face 产出）
struct DmFontDescriptor
{
    QString filePath;             ///< 绝对文件路径
    QString fileName;             ///< 仅文件名（含后缀）
    QString familyName;           ///< 英文族名（如 "SimSun"、"Arial"）
    QString localizedFamilyName;  ///< 本地化族名（如 "宋体"；无则同 familyName）
    QString styleName;            ///< 样式名（如 "Regular"、"Bold"）
    int faceIndex = 0;            ///< TTC 子字体索引（TTF/SHX 为 0）
    DmFontKind kind = DmFontKind::Invalid;
    bool bold = false;
    bool italic = false;
    bool syntheticBold = false;
    bool syntheticItalic = false;
    bool valid = false;
};

/// @brief 字体全局归一化度量（capHeight = 1.0）
struct DmFontMetrics
{
    double capHeight = 1.0;          ///< 归一化基准高度（固定为 1.0）
    double ascender = 1.0;           ///< 基线以上高度（相对 capHeight）
    double descender = 0.25;         ///< 基线以下正值高度（相对 capHeight）
    double lineHeight = 1.6666667;   ///< 默认行高（5/3）
    double defaultSpaceWidth = 0.35; ///< 缺失空格字形时的回退宽度
    bool verticalSupported = false;  ///< 是否支持竖排度量
};
```

#### （4）`YiCAD/src/model/font/DmGlyph.h` `[NEW]`
- 纯值 POD 数据（零 `DmEntity`/`DmObject` 依赖）：
  - `DmGlyphMetrics`：`advanceX`、`bearingX`、`bearingY`、`width`、`height`、`minX`、`minY`、`maxX`、`maxY`、`isWhitespace`；
  - SHX 笔画存储：`std::vector<DmGlyphPolyline>`（点数组）、`std::vector<DmGlyphArc>`（`center, radius, startAngle, sweepAngle`）、`std::vector<DmGlyphCircle>`（`center, radius`）；
  - TTF 轮廓存储：`GiGlyphOutline outline;`；
  - 加速结构：`std::vector<GePoint3d> convexHull;`（em 空间 2D 单调链凸包）；
  - 关键方法：
    - `void expandTransformedBounds(const GiTransform& xf, GeBox3d& ioBounds) const;`
    - `double distanceToPointEm(const GePoint3d& emPt) const;`（零堆分配）
    - `void explodeToEntities(const GiTransform& xf, std::vector<std::unique_ptr<DmEntity>>& out) const;`（SHX 输出 `DmPolyline`/`DmCircle`/`DmArc`；TTF 输出采样后的闭合轮廓 `DmPolyline`，零碎 `DmSolid`！）
    - `const IGiDrawable* asDrawable() const noexcept;`（SHX 轻量内部 `IGiDrawable` 适配器，供 `IGiFont::glyph()` 零分配返回）。

#### （5）`YiCAD/src/model/font/IDmFont.h` & `DmFontManager.h` `[NEW]`
- `IDmFont : public IGiFont`：提供 `descriptor()`、`metrics()`、`kind()`、`isLoaded()`、`ensureLoaded()`、`findGlyph(char32_t code)`、`hasGlyph(char32_t code)`、`isShx()`、`isSystemFont()`。
- `DmFontManager`（显式 `shutdown()` 在 `AppRuntimeService::shutdown()` 中调用，内部用 `std::vector<std::unique_ptr<IDmFont>>` 独占持有，零裸指针泄漏）：
  - `void initialize();` / `void shutdown();` / `void invalidateCache();`
  - `const std::vector<DmFontDescriptor>& availableFonts() const;`
  - `IDmFont* requestFontByFile(const QString& fileName, int faceIndex = 0, bool allowFallback = false);`
  - `IDmFont* requestSystemFont(const QString& family, bool bold, bool italic, bool allowSynthetic = true);`
  - `IDmFont* requestFontClosest(const QString& nameOrFamily, bool& ioBold, bool& ioItalic);`
  - `void setAltFontFile(const QString& fileName);`（`FONTALT` 支持）
  - `struct ResolvedGlyph { const IDmFont* font = nullptr; const DmGlyph* glyph = nullptr; bool syntheticItalic = false; };`
  - `ResolvedGlyph resolveGlyph(char32_t code, IDmFont* primaryFont, IDmFont* bigFont = nullptr) const;`
    - 严格按分级回退链：**主字体 → 大字体（SHX）→ `FONTALT` → 语种默认字体（CJK `simsun.ttc` / ASCII `arial.ttf` / 符号 `isocpeur.ttf`）→ 保证有效的 `"?"` 字形**。
  - 同时建立英文族名（如 `SimSun`、`NSimSun`、`SimHei`、`Microsoft YaHei`）与本地化族名（如 `宋体`、`新宋体`、`黑体`、`微软雅黑`）的小写双键 O(1) 哈希索引，彻底消除 `DmTextStyle::filerIn()` 的硬编码映射。

#### （6）`IDmResourceLocator::enumerateFonts()` 与 `FontLocator`
- `DmResourceLocator.h/.cpp` 新增虚方法（提供默认实现，从 `fontFiles()` 构造基础 `DmFontDescriptor`，保证无 DirectWrite 的 `ModelTestResourceLocator` 零破坏）：
  `virtual std::vector<DmFontDescriptor> enumerateFonts();`
- `application/FontLocator.cpp` Windows DirectWrite 实现（零 `FT_New_Face`）：
  - 对 `IDWriteFontFamily` 调 `GetFamilyNames()` 读取 `en-us` 作为 `familyName`，读取当前系统 Locale 名作为 `localizedFamilyName`；
  - 对每个 `IDWriteFont` 取 `GetWeight() >= DWRITE_FONT_WEIGHT_SEMI_BOLD` 判 `bold`，`GetStyle() != DWRITE_FONT_STYLE_NORMAL` 判 `italic`，`IDWriteFontFace::GetIndex()` 取真实 `.ttc` `faceIndex`；
  - **严格释放全部 COM 接口**；合并 SHX 搜索目录下的 `.shx` 描述符（仅读文件头 ≤ 64 字节判断 `ShxAscii`/`ShxUnifont`/`ShxBigFont`）。

#### （7）SHX 解析器与 FreeType 提取关键细节
- **`DmShxParser` / `DmShxFont`**：
  - 使用 `QFile::readAll()` 一次性整块读盘；
  - 编码修正：`ShxAscii` 与 `ShxUnifont` 直接使用 Unicode 码点；`ShxBigFont` 读取 SHX 头区间表并按代码页（简体 936/GB18030、日文 932、繁体 950）显式转换（复用 Windows `MultiByteToWideChar`）；
  - 完整字节码 VM：64 层位置栈（`_5PushPosition` / `_6PopPosition`）、递归深度上限 16 的子形调用（`_7InsertSubShape`）、复杂圆弧（`_11ArcComplex`）、垂直模式（`_14OnlyForVertical`）、向量倍率（`_3`/`_4`）、连续位移（`_8`/`_9`）、圆弧/凸度（`_10`/`_12`/`_13`）。
- **`DmTrueTypeFont`**：
  - 全局单一 `FT_Library` 由 `DmFontManager` 创建与释放；每个 `DmTrueTypeFont` 持独立 `FT_Face`（首次 `findGlyph()` 时惰性 `FT_New_Face(lib, utf8Path, faceIndex, &m_face)`）与自身 `std::shared_mutex`（缓存命中只加共享锁）；
  - 轮廓分解使用栈局部 `OutlineBuilder` 结构体作为 `user` 指针，绝不往成员变量存临时顶点；
  - 使用 `FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP`；合成粗体在 `FT_Outline_Decompose` 前执行 `FT_Outline_Embolden(&outline, strength)`（`strength` 取 `units_per_EM / 48` 左右）；
  - **三次转二次贝塞尔（OpenType CFF）**：递归 De Casteljau 中点细分，直到三次曲线与其单段二次近似控制点偏差满足：

    $$
    \frac{\|P_0 - 3P_1 + 3P_2 - P_3\|}{18\sqrt{3}} \le 5 \times 10^{-4} \cdot U_{\text{cap}}
    $$

    （递归深度上限 6）；所有 `lineTo` 转为中点控制点 $p_1 = (p_0 + p_2)/2$ 的退化二次贝塞尔，保证 Slug 片元着色器统一处理。

---

### 4.4 Slug GPU 曲线渲染精确设计与 GLSL 450 代码参考

#### （1）`shaders.json` 增量配置（`YiCAD/res/shaders/shaders.json`）
**零修改 `tools/compile_shaders.py` 与 RHI 接口**：
```json
"GlyphCache": [
  { "binding": 0, "type": "texelBuffer", "stages": ["vertex"] },
  { "binding": 1, "type": "storageBuffer", "stages": ["fragment"] },
  { "binding": 2, "type": "storageBuffer", "stages": ["fragment"] }
]
```
```json
"gs_glyph": {
  "vertex": "gs_glyph.vert",
  "fragment": "gs_glyph.frag",
  "bindGroups": ["Frame", "Model", "Geometry", "GlyphCache"]
}
```
> 注意：`GlyphCache` 占用 set 3，与 `Image` 互斥，两者的绘制命令各自切换绑定组即可。

#### （2）RHI / GS 类型与枚举增量
- `GsTypes.h`：
  - `GsClass::Glyph`（`gsVerticesPerRecord = 6`、`gsTexelsPerRecord = 2`）；
  - 2 纹素几何记录（32B）：
    - `texel 0`：`(ga, gb, gc, gd)`（字形 em 空间到本单元的 2×2 线性矩阵，列向量 $u=(g_a,g_b), v=(g_c,g_d)$）；
    - `texel 1`：`(gtx, gty, bits(glyphId), bits(primIndex))`。
- `GsDevice.h`：
  - `GsProgram::Glyph`；
  - `GsLayout::GlyphCache`；
  - `GsPipelineVariant::SceneBlend`（`depthTestEnabled = true`、`depthWriteEnabled = false`、`depthCompare = RhiCompareOp::LessOrEqual`、`blendEnabled = true`、`color = {SrcAlpha, OneMinusSrcAlpha, Add}`、`alpha = {One, OneMinusSrcAlpha, Add}`）；
  - `GsGlyphCache& glyphCache();`（析构时在 `m_rhi->waitIdle()` **之前**释放绑定组与 Arena）。

#### （3）`GsGlyphCache` 内存布局（3 个 `GsArena`，进程级共享）
1. **`m_glyphTableArena`**（`RhiBufferUsage::Texel`, `RhiFormat::RGBA32Float`, 每字形 2 纹素 = 32B）：
   - `t0`：`(minX, minY, maxX, maxY)`（紧致 em 包围盒）；
   - `t1`：`(uintBitsToFloat(bandHeaderOffset), uintBitsToFloat(bandCountX | (bandCountY << 16)), 0.0f, 0.0f)`。
2. **`m_curveArena`**（`RhiBufferUsage::Storage`, `std430 readonly vec4[]`, 16B/元素）：
   - 每条含 $m$ 段曲线的闭合轮廓写入 $m + 1$ 个 `vec4`（共享端点，压缩近 50%）；
   - 前 $m$ 个元素存 `(p0.x, p0.y, p1.x, p1.y)`，末尾 1 个收尾元素存 `(p2_{m-1}.x, p2_{m-1}.y, 0.0f, 0.0f)`；
   - 片元着色器对曲线下标 `idx` 只需 2 次读：`vec4 c0 = curves[idx]; vec2 p3 = curves[idx + 1].xy;`。
3. **`m_bandArena`**（`RhiBufferUsage::Storage`, `std430 readonly uint[]`, 4B/元素）：
   - 自适应 Band 数：$B_x = B_y = \operatorname{clamp}(\lfloor\sqrt{N}\rfloor, 1, 16)$（$N$ 为曲线总段数）；
   - 先放 $B_y$ 个水平 Band 头，再放 $B_x$ 个垂直 Band 头；每头 2 个 `uint32_t { listOffset, curveCount }`；
   - **水平 Band**（沿 Y 均分）：曲线包围盒外扩 `1e-5` em；跳过纯水平退化曲线（$|y_0-y_1|<10^{-7}$ 且 $|y_1-y_2|<10^{-7}$）；列表按 **$\max(x_0, x_1, x_2)$ 降序**排列，供 $+x$ 射线早停 `break`；
   - **垂直 Band**（沿 X 均分）：曲线包围盒外扩 `1e-5` em；跳过纯垂直退化曲线（$|x_0-x_1|<10^{-7}$ 且 $|x_1-x_2|<10^{-7}$）；列表按 **$\max(y_0, y_1, y_2)$ 降序**排列，供 $+y$ 射线早停 `break`。
- **并发与同步**：`acquire(const IGiFont&, char32_t)` 内部使用 `std::shared_mutex`（命中只读共享锁，未命中写锁构建并加入待上传队列）；`sync(RhiDevice&)` 仅在 UI 渲染线程的 `GsView::renderFrame()` 录制前调用，完成 Arena 扩容复制、数据上传，并在任一 Arena `generation()` 变化时重建 `m_bindGroup`。
- **估算**：3,000 个复杂汉字总曲线 + Band 缓冲约 **~7 MB VRAM**，远低于 GL 4.3 / Vulkan 1.3 片段 SSBO 最小上限（128 MB）。

#### （4）`YiCAD/res/shaders/gs_glyph.vert` 核心 GLSL 450 契约
```glsl
#version 450
#extension GL_GOOGLE_include_directive : require

#include "gs_frame.glsl"
#include "gs_vertex.glsl"

// 第 2 组：每个字形 2 个 RGBA32F 纹素，绘制 6 个顶点（1 Quad）
layout(set = 2, binding = 0) uniform samplerBuffer glyphs;
// 第 3 组：进程共享字形表，每个唯一字形 2 个 RGBA32F 纹素
layout(set = 3, binding = 0) uniform samplerBuffer glyphTable;

layout(location = 0) out vec2 vEmPos;
layout(location = 1) flat out vec4 vColor;
layout(location = 2) flat out vec2 vPixelsPerEm;
layout(location = 3) flat out uvec2 vBandInfo;     // x: headerOffset, y: bandCountX | (bandCountY << 16)
layout(location = 4) flat out vec4 vBandTransform;  // xy: scale, zw: bias (em -> [0, bandCount))

void main()
{
    uint glyphIdx = uint(gl_VertexIndex) / 6u;
    uint cornerIdx = uint(gl_VertexIndex) % 6u;
    const uint kCorner[6] = uint[](0u, 1u, 2u, 0u, 2u, 3u);
    uint corner = kCorner[cornerIdx];

    vec4 t0 = texelFetch(glyphs, int(glyphIdx * 2u));
    vec4 t1 = texelFetch(glyphs, int(glyphIdx * 2u + 1u));
    uint glyphId = floatBitsToUint(t1.z);
    Prim prim = loadPrim(floatBitsToUint(t1.w));
    Style style = resolveStyle(prim);
    if (!style.visible)
    {
        gl_Position = collapsed();
        return;
    }

    // 列主序与 gs_vertex.glsl::toEye() 严格一致：x' = a*x + c*y, y' = b*x + d*y
    mat2 instMat = mat2(iLinear.xy, iLinear.zw);
    mat2 glyphMat = mat2(t0.xy, t0.zw);
    mat2 M = instMat * glyphMat;
    vec2 u = M[0];
    vec2 v = M[1];
    float det = u.x * v.y - u.y * v.x;
    float lenU = length(u);
    float lenV = length(v);
    if (abs(det) < 1.0e-20 || lenU < 1.0e-20 || lenV < 1.0e-20)
    {
        gl_Position = collapsed();
        return;
    }

    float wpp = frame.viewport.z;
    // 垂直于基线的真实视在字高（不受 widthFactor 与 slashAngle 扭曲）
    float visualHeight = abs(det) / lenU;
    if (frame.lod.x > 0.0 && visualHeight < frame.lod.x * wpp)
    {
        gl_Position = collapsed();
        return;
    }

    vec4 bbox = texelFetch(glyphTable, int(glyphId * 2u));
    vec4 meta = texelFetch(glyphTable, int(glyphId * 2u + 1u));
    uint bandHeaderOffset = floatBitsToUint(meta.x);
    uint bandPacked = floatBitsToUint(meta.y);
    uint bx = max(bandPacked & 0xFFFFu, 1u);
    uint by = max(bandPacked >> 16u, 1u);

    // 各向异性精确半像素外扩（r = 0.75 设备像素），任意 widthFactor / slashAngle / 镜像均精确
    const float kDilatePx = 0.75;
    vec2 dilateEm = (kDilatePx * wpp / abs(det)) * vec2(lenV, lenU);
    vec2 lo = bbox.xy - dilateEm;
    vec2 hi = bbox.zw + dilateEm;

    vec2 emPos = vec2((corner == 1u || corner == 2u) ? hi.x : lo.x,
                      (corner == 2u || corner == 3u) ? hi.y : lo.y);
    vec2 localPos = glyphMat * emPos + t1.xy;
    vec2 eye = toEye(localPos);

    if (style.tiny)
    {
        eye += (emPos - 0.5 * (bbox.xy + bbox.zw)) * 0.0; // 亚像素对象兜底可扩展
    }

    vEmPos = emPos;
    vColor = style.color;
    vPixelsPerEm = (abs(det) / wpp) * vec2(1.0 / lenV, 1.0 / lenU);
    vBandInfo = uvec2(bandHeaderOffset, bandPacked);
    vec2 span = max(bbox.zw - bbox.xy, vec2(1.0e-6));
    vec2 bScale = vec2(float(bx), float(by)) / span;
    vBandTransform = vec4(bScale, -bbox.xy * bScale);

    gl_Position = eyeToClip(eye, style.depth);
}
```
> 实际实施时：在 `style.tiny` 分支与 `GsModel` 常量/LOD 协同核对，确保亚像素对象不会被提前 `collapsed()` 误丢；若 `vBandTransform` 因 `bx`/`by` 与 bbox 对齐需防整数越界，片段中执行 `clamp(..., 0, bx - 1)`。

#### （5）`YiCAD/res/shaders/gs_glyph.frag` 核心 GLSL 450 契约
```glsl
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_terminate_invocation : require

#include "gs_frame.glsl"

layout(set = 3, binding = 1, std430) readonly buffer CurveBuffer
{
    vec4 curves[];
};
layout(set = 3, binding = 2, std430) readonly buffer BandBuffer
{
    uint bands[];
};

layout(location = 0) in vec2 vEmPos;
layout(location = 1) flat in vec4 vColor;
layout(location = 2) flat in vec2 vPixelsPerEm;
layout(location = 3) flat in uvec2 vBandInfo;
layout(location = 4) flat in vec4 vBandTransform;
layout(location = 0) out vec4 outColor;

uint calcRootCode(float y1, float y2, float y3)
{
    // 使用 uint(y < 0.0) 规避 IEEE -0.0 符号位歧义
    uint shift = (uint(y3 < 0.0) << 2u) | (uint(y2 < 0.0) << 1u) | uint(y1 < 0.0);
    return (0x2E74u >> shift) & 0x0101u;
}

vec2 solveHorizPoly(vec4 p12, vec2 p3)
{
    vec2 a = p12.xy - p12.zw * 2.0 + p3;
    vec2 b = p12.xy - p12.zw;
    float ra = 1.0 / a.y;
    float rb = 0.5 / b.y;
    float d = sqrt(max(b.y * b.y - a.y * p12.y, 0.0));
    float t1 = (b.y - d) * ra;
    float t2 = (b.y + d) * ra;
    if (abs(a.y) < (1.0 / 65536.0))
    {
        t1 = t2 = p12.y * rb;
    }
    return vec2((a.x * t1 - b.x * 2.0) * t1 + p12.x,
                (a.x * t2 - b.x * 2.0) * t2 + p12.x);
}

vec2 solveVertPoly(vec4 p12, vec2 p3)
{
    vec2 a = p12.xy - p12.zw * 2.0 + p3;
    vec2 b = p12.xy - p12.zw;
    float ra = 1.0 / a.x;
    float rb = 0.5 / b.x;
    float d = sqrt(max(b.x * b.x - a.x * p12.x, 0.0));
    float t1 = (b.x - d) * ra;
    float t2 = (b.x + d) * ra;
    if (abs(a.x) < (1.0 / 65536.0))
    {
        t1 = t2 = p12.x * rb;
    }
    return vec2((a.y * t1 - b.y * 2.0) * t1 + p12.y,
                (a.y * t2 - b.y * 2.0) * t2 + p12.y);
}

void main()
{
    uint hdr = vBandInfo.x;
    uint bx = max(vBandInfo.y & 0xFFFFu, 1u);
    uint by = max(vBandInfo.y >> 16u, 1u);

    vec2 bandF = vEmPos * vBandTransform.xy + vBandTransform.zw;
    uint hIdx = uint(clamp(int(floor(bandF.y)), 0, int(by) - 1));
    uint vIdx = uint(clamp(int(floor(bandF.x)), 0, int(bx) - 1));

    // 水平 +x 射线（t2 加、t1 减）
    float xCov = 0.0;
    float xWgt = 0.0;
    uint hOff = bands[hdr + hIdx * 2u];
    uint hCnt = bands[hdr + hIdx * 2u + 1u];
    for (uint i = 0u; i < hCnt; ++i)
    {
        uint ci = bands[hOff + i];
        vec4 p12 = curves[ci] - vec4(vEmPos, vEmPos);
        vec2 p3 = curves[ci + 1u].xy - vEmPos;
        if (max(max(p12.x, p12.z), p3.x) * vPixelsPerEm.x < -0.5)
        {
            break; // 列表已按 maxX 降序排列，早停
        }
        uint code = calcRootCode(p12.y, p12.w, p3.y);
        if (code != 0u)
        {
            vec2 r = solveHorizPoly(p12, p3) * vPixelsPerEm.x;
            if ((code & 1u) != 0u)
            {
                xCov += clamp(r.x + 0.5, 0.0, 1.0);
                xWgt = max(xWgt, clamp(1.0 - abs(r.x) * 2.0, 0.0, 1.0));
            }
            if (code > 1u)
            {
                xCov -= clamp(r.y + 0.5, 0.0, 1.0);
                xWgt = max(xWgt, clamp(1.0 - abs(r.y) * 2.0, 0.0, 1.0));
            }
        }
    }

    // 垂直 +y 射线（交换坐标属反射变换，符号相反：t1 减/t2 加 -> 保证与 xCov 同号强化）
    // 注意：实际实施时用单测对 CCW 与 CW 闭合矩形、环形孔洞与自交十字逐像素验证 xCov 与 yCov 同号！
    float yCov = 0.0;
    float yWgt = 0.0;
    uint vHdr = hdr + by * 2u;
    uint vOff = bands[vHdr + vIdx * 2u];
    uint vCnt = bands[vHdr + vIdx * 2u + 1u];
    for (uint i = 0u; i < vCnt; ++i)
    {
        uint ci = bands[vOff + i];
        vec4 p12 = curves[ci] - vec4(vEmPos, vEmPos);
        vec2 p3 = curves[ci + 1u].xy - vEmPos;
        if (max(max(p12.y, p12.w), p3.y) * vPixelsPerEm.y < -0.5)
        {
            break; // 列表已按 maxY 降序排列，早停
        }
        uint code = calcRootCode(p12.x, p12.z, p3.x);
        if (code != 0u)
        {
            vec2 r = solveVertPoly(p12, p3) * vPixelsPerEm.y;
            if ((code & 1u) != 0u)
            {
                yCov -= clamp(r.x + 0.5, 0.0, 1.0);
                yWgt = max(yWgt, clamp(1.0 - abs(r.x) * 2.0, 0.0, 1.0));
            }
            if (code > 1u)
            {
                yCov += clamp(r.y + 0.5, 0.0, 1.0);
                yWgt = max(yWgt, clamp(1.0 - abs(r.y) * 2.0, 0.0, 1.0));
            }
        }
    }

    float num = abs(xCov * xWgt + yCov * yWgt);
    float den = xWgt + yWgt;
    float cov = den > (1.0 / 65536.0)
        ? clamp(max(num / den, min(abs(xCov), abs(yCov))), 0.0, 1.0)
        : clamp(min(abs(xCov), abs(yCov)), 0.0, 1.0);
    if (cov <= (1.0 / 255.0))
    {
        terminateInvocation;
    }
    outColor = vec4(vColor.rgb, vColor.a * cov);
}
```
> **实施复核提示**：S2 编写 `test_render_slug.cpp` 时必须核对 CCW/CW 闭合方框与带孔 `'O'`/`'B'` 及自交十字的 `xCov` 与 `yCov` 符号（确认在边缘处 `abs(xCov * xWgt + yCov * yWgt)` 强化而非抵消）。

#### （6）`GsCompiler` / `GsModel` / `GsView` 集成要点
- **`GsCompiler::glyphRun()`**：按 `run.font->fontKind()` 分流：
  - `GiFontKind::Stroke`：走既有 `Shared`（`Segment`/`Arc`）实例化路径；
  - `GiFontKind::Outline`：调 `m_context.slugGlyphId(*run.font, g.code)` 获取 `(glyphId, ok)`，直接往 `m_out->records[GsClass::Glyph]` 写入 2 个纹素（同时记录 `glyphHeight` 供整组 LOD 跳过），并照常调用 `addTextBar(run, ...)`；
- **`GsModel::buildCell()`**：对分块内的 `GsClass::Glyph` 记录按所属 `node->order` 升序排列后连续写入，**整个分块内所有不同汉字合并为 1 条 `RhiDrawIndirectArgs`**；块定义内的 TTF 文字存入 `Shared::ranges[GsClass::Glyph]`，天然支持嵌套块与非等比插入硬件实例化；`collectEntities()`（高亮）与 `collectBlock()`（块缩略图）同样收集 `GsClass::Glyph`；
- **`GsView::renderFrame()`**：
  - 在录制命令前调用 `m_device->glyphCache().sync(m_device->rhi())`；
  - `kDrawOrder` 尾部按 `GsPipelineVariant::SceneBlend`（场景）或 `GsPipelineVariant::Blend`（高亮/临时预览/编辑中文字）绑定 set 3 `GlyphCache` 绘制 `GsClass::Glyph`；
  - 渐进绘制多帧场景预算模式下：先画完所有分块的不透明图元，再将各分块的 `GsClass::Glyph` 排在尾部绘制（决策 D8）。

---

### 4.5 统一文字排版缓存与 MText 栈式解析器契约

#### （1）`YiCAD/src/model/entity/text/DmTextLayout.h` `[NEW]`
```cpp
/// @brief 一段连续共享样式的字符属性（仅按样式切换点新增，通常每实体仅 1~数条）
struct DmTextStyleRun
{
    const IDmFont* font = nullptr;
    DmColor color = DmColor::byBlock();
    DM::LineWidth lineWeight = DM::Width00;
    DmTypedId<DmLineType> lineTypeId;
    double nominalHeight = 2.5;
    double widthFactor = 1.0;
    double slashAngle = 0.0;        ///< 含合成斜体角度后的总倾斜角（弧度）
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;
    bool overline = false;
};

/// @brief 扁平字形实例（连续数组存储，无虚表、无堆指针、无 DmLine）
struct DmLayoutGlyph
{
    const IDmFont* font = nullptr;
    char32_t code = 0;
    std::uint32_t styleRunIndex = 0;
    std::uint32_t sourceOffset = 0; ///< 对应源文本或编辑文档内的逻辑位置
    GePoint3d baselinePos;          ///< 局部基线起点
    double advance = 0.0;           ///< 局部前进宽（已乘 H * widthFactor）
    GiTransform transform;          ///< 最终 em 空间 -> 实体坐标系 2×3 仿射变换
};

/// @brief 合并后的装饰线（整段同样式下/上/删除线仅 1 条线段，已施加倾斜角偏移）
struct DmLayoutDecoration
{
    GePoint3d p0;
    GePoint3d p1;
    std::uint32_t styleRunIndex = 0;
};

/// @brief 行度量（用于 O(log N) 行粗筛拾取与编辑光标导航）
struct DmLayoutLine
{
    std::uint32_t firstGlyph = 0;
    std::uint32_t glyphCount = 0;
    double baselineY = 0.0;
    double topY = 0.0;
    double bottomY = 0.0;
    double width = 0.0;
    GeBox3d bounds;
};
```
**内存对比估算（40 万字符图纸）**：
- 重构前：40 万 × ~300B（`DmChar` + 堆头 + `QString` + 3 个 `unique_ptr<DmLine>` + 段落/行容器）≈ **120～150+ MB** 且几十万次小块分配；
- 重构后：40 万 × ~80–110B（单块连续 `std::vector<DmLayoutGlyph>`）≈ **32～44 MB**，零逐字符 `new`/`delete`。

#### （2）`YiCAD/src/model/entity/text/DmMTextParser.h` `[NEW]`
- 使用纯值 AST：`DmMTextSpan`、`DmMTextParagraphAst`、`DmMTextAst`，**零裸 `new`、支持任意深度嵌套 `{...}` 作用域**；
- 完整支持控制码：`\f` / `\F`（字体+粗斜体+代码页）、`\C`（ACI 颜色索引）、`\c`（RGB 颜色）、`\H` / `\Hx`（绝对/相对字高）、`\W`（宽度因子）、`\Q`（倾斜角）、`\O`/`\o`（上划线）、`\L`/`\l`（下划线）、`\K`/`\k`（删除线）、`\P`（换段）、`\~`（不间断空格）、`\T`（字距因子）、`\A`（垂直对齐）、`\pxq*`/`\pq*`（段落对齐）、`\\`/`\{`/`\}`（转义）、`%%c/p/d/u/o`（特殊符号与下/上划线），并结构化解析 `\S...^...;` / `\S...#...;` 堆叠节点供后续扩展；
- `DmMTextSerializer`：按最小差异规则将 AST 或编辑文档序列化回紧凑 MText 控制串（最小化输出 `\f`/`\C`/`\H`）。

#### （3）`YiCAD/src/model/entity/text/DmTextLayoutEngine.h` `[NEW]`
- 统一单行与多行排版入口，共用一套度量、特殊符号与倾斜装饰线算法：
  - `DmTextLayout layoutSingleLine(const TextData& data, const DmTextStyle* style, DmTypedId<DmLineType> continuousLineTypeId);`
  - `DmTextLayout layoutMultiLine(const MTextData& data, const DmMTextAst& ast, const DmTextStyle* style, DmTypedId<DmLineType> continuousLineTypeId);`
  - `DmTextLayout layoutMultiLineString(const MTextData& data, const DmTextStyle* style, DmTypedId<DmLineType> continuousLineTypeId);`

---

### 4.6 实体瘦身与扩展层编辑器 DOM 解耦契约

- **`DmText`（及 `DmAttribute` / `DmAttributeDefinition`）**：
  - 成员：`TextData m_data;`（值成员，移除 `std::shared_ptr`）+ `DmTextLayout m_layout;`；
  - `worldDraw()` → `m_layout.draw(wd)`；`calculateBorders()` → 复用 `m_layout.bounds()`；`getDistanceToPoint()` → `m_layout.distanceToPoint()`；`explode()` → `m_layout.explodeStrokes()`；
  - `transformBy()` 实现第 4.2（3）节 QR 分解 + 镜像可读性。
- **`DmMText`（从 2,433 行瘦身至约 450 行纯数据库实体）**：
  - 成员：`MTextData m_data;`（值成员）+ `DmTextLayout m_layout;`；
  - 移除全部 50+ 编辑器操作（`backspace`、`del`、`getUpChar`、`getDownChar`、`getSelectedCover`、`insertChars`、`locateChar`、`newParagraph` 等）及 `m_paragraphs`；
  - 提供 `const DmTextLayout& layout() const noexcept;`、`void applyPreviewLayout(DmTextLayout layout);`（供就地编辑实时刷新预览，避免每次按键重复序列化/解析）以及 `getNearestEndpoint()` 返回插入点 `m_data.position()`。
- **`YiCAD/src/extensions/text/editor/MTextEditDocument.h` `[NEW]`**：
  - 仅在 `DrawMTextCommand` 进入编辑态时按需构造；
  - 安全值坐标 `struct MTextPos { int para = 0; int offset = 0; auto operator<=>(const MTextPos&) const = default; };` 彻底替代原 6 个易悬空裸 `DmChar*`；
  - 段落存储 `std::vector<MTextEditParagraph>`，字符为轻量值 `struct MTextStyledChar { char32_t code = 0; MTextCharFormat format; };`；
  - 承载全部编辑动作（插入、退格、删除、换行、选区排序/删除/遮罩矩形计算、上下左右光标导航、格式刷、Undo/Redo 原子命令）。

---

## 5. 易踩坑清单与必须守住的核心不变量（15 条）

1. **Vulkan 1.3 `discard` 陷阱**：`gs_glyph.frag` 必须声明 `#extension GL_EXT_terminate_invocation : require` 并使用 `terminateInvocation;`（禁止普通 `discard`），否则 `spirv-cross` 无法转回 GLSL 430。
2. **顶点阶段禁 SSBO 与内建实例序号**：`tools/compile_shaders.py` 会在构建期硬拒绝顶点阶段的 `storageBuffer` 以及 `gl_InstanceIndex`/`gl_BaseVertex`/`gl_BaseInstance`/`gl_DrawID`。`gs_glyph.vert` 只读 `TexelBuffer`（`glyphTable`、`glyphs`）与步进为 1 的实例属性；`curves`、`bands` SSBO 仅声明在 `"stages": ["fragment"]`。
3. **极端 `widthFactor` / `slashAngle` 防奇异与列主序一致性**：`slashAngle` 必须夹紧至 `(-85°, +85°)`、`widthFactor >= 1e-4`；`gs_glyph.vert` 必须检测 `abs(det) < 1e-20 || lenU < 1e-20 || lenV < 1e-20` 直接 `collapsed()`；`mat2` 构造必须按列主序 `mat2(iLinear.xy, iLinear.zw) * mat2(t0.xy, t0.zw)`，与 `gs_vertex.glsl:408` 严格一致。
4. **Slug 横纵射线符号相反 & IEEE `-0.0` 规避**：水平 $+x$ 射线按 `t2` 加、`t1` 减；垂直 $+y$ 射线交换坐标属反射变换，符号必须相反（`t1` 减、`t2` 加），否则边缘处 `xCov` 与 `yCov` 会互相抵消。`calcRootCode` 必须用 `uint(y < 0.0)` 而非直接读符号位。
5. **Band 构建边界容差**：水平/垂直 Band 划分必须将曲线包围盒向外扩 `1e-5` em，避免正好落在 Band 分界线上的曲线因浮点舍入被遗漏而造成 1 像素水平/垂直裂缝。
6. **`GsGlyphCache` 并发与销毁时序**：`GsModel::compileDirtyCells()` 会从多线程并发调用 `acquire()`，必须使用 `std::shared_mutex` 保护；GPU 上传与绑定组重建只能在 UI 渲染线程 `GsView::renderFrame()` 录制前调 `sync()` 完成；`GsDevice::~GsDevice()` 必须在 `m_rhi->waitIdle()` 之前清空 `GsGlyphCache`。
7. **防指针 ABA 冲突**：`GsGlyphCache` 键必须为 `(uint64_t fontCacheId, char32_t code)`，绝不使用 `const IGiFont*` 裸指针地址。
8. **`SceneBlend` 与渐进分块尾绘顺序**：场景通道中 `GsClass::Glyph` 必须开启 `depthTestEnabled = true`、`depthWriteEnabled = false`、`blendEnabled = true`，且同分块内按 `node->order` 升序排列；渐进多帧绘制必须把全部 `Glyph` 分块排在不透明分块之后。
9. **镜像文字可读性不变量**：`DmText::transformBy(GeMatrix3d)` 在镜像分支（`det < 0`）须继续满足 `Math2d::isAngleReadable(text.getAngle())`（参见 `tests/geometry/test_entity_transform.cpp:410-411`）；非镜像非等比缩放/切变走 QR 分解保持 `height`/`widthFactor`/`slashAngle`。
10. **CI 缺失商业 SHX 字体**：既有 `text_shx` 等参考图在缺少 `txt.shx` 时继续走 `GTEST_SKIP()`；新增 SHX 单元测试须自构最小内存 SHX 字节流覆盖 `_5/_6/_7/_10/_11/_12/_13/_14` 全指令，不依赖磁盘商业字体。
11. **原生 `.ycd` 与 C ABI v5 兼容**：保持 `DmTextStyle`/`DmText`/`DmMText` 的 `filerOut`/`filerIn` 字段顺序与类型兼容；`HostApi.cpp`/`PluginGi.cpp` 仅改内部调用，不得破坏 C ABI v5 结构体二进制布局。
12. **分层与 DirectWrite 隔离**：`model/` 绝不包含 `dwrite.h` 或 `render/` 头文件；DirectWrite 仅允许出现在 `application/FontLocator.cpp`；`tests/support/yicad_test_main.cpp` 的 `ModelTestResourceLocator` 保持零 DirectWrite/GUI 依赖。
13. **CMake 非递归收集与头文件唯一性**：`yicad_collect_sources()` 默认非递归，S1 必须在 `YiCAD/CMakeLists.txt` 的 `MODEL` 分区添加 `src/model/font`；每次新建头文件前确认全仓无重名，并运行 `python tools/check_layering.py`。
14. **渲染基线刷新纪律**：S1、S2、S3 期间**严禁改动任何既有 `tests/render/baseline/*.png`**；仅在 S4/S6 切换真实 `advanceWidth` + Slug 后人工检查差异图再用 `YICAD_RENDER_UPDATE_BASELINE=1` 刷新，并确保 GL（llvmpipe）与 Vulkan（lavapipe）共享同一批基线全过。
15. **PowerShell 5.1 与安装规则**：开发机命令行用 `;` 不用 `&&`；新增的 `gs_glyph.{vert,frag}.{spv,glsl}` 必须经 `cmake --install build/Release --config Release` 拷贝至 `build/Release/bin/resources/shaders/` 后再启动 `YiCAD.exe`。

---

## 6. 分会话 AI 实施计划（S1–S6，共 6 个独立会话）

### 总体进度总览

- [x] **S1**：新字体子系统核心（`src/model/font/`）+ DirectWrite 零 FreeType 惰性枚举
- [x] **S2**：Slug GPU 二次贝塞尔曲线渲染管线（`render/gs/` + `res/shaders/`）
- [x] **S3**：统一文字排版缓存与栈式嵌套 MText 解析器（`src/model/entity/text/`）
- [x] **S4**：迁移 `DmTextStyle`、`DmText`（及块属性）、标注、插件与样式对话框（全线单行文字启用 Slug）
- [x] **S5**：瘦身 `DmMText` + 抽离 `MTextEditDocument` 到扩展层（全线多行文字启用 Slug）
- [x] **S6**：清理全部遗留文字/字体类、刷新渲染基线与全量验收

### 步骤依赖关系

```mermaid
flowchart TD
    S1["S1: 新字体子系统 + DirectWrite 枚举"] --> S2["S2: Slug GPU 曲线渲染管线"]
    S1 --> S3["S3: 统一排版引擎 + 栈式 MText 解析"]
    S2 --> S4["S4: 迁移 TextStyle / Text / 标注 / 插件"]
    S3 --> S4
    S4 --> S5["S5: 瘦身 DmMText + 抽离 MTextEditDocument"]
    S5 --> S6["S6: 删除遗留类 + 刷新基线 + 全量验收"]
```

---

### S1：新字体子系统核心（`src/model/font/`）+ DirectWrite 零 FreeType 惰性枚举

- **前置依赖**：无（从提交 `264fa7e` 直接开始）。
- **本会话唯一目标**：建立独立、纯净、惰性加载的新字体体系与升级版 `IGiFont`，不破坏任何现有文字实体与渲染基线。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/model/graphics/GiGlyphOutline.h`（第 4.3（1）节）。
  - **`[MODIFY]`** `YiCAD/src/model/graphics/IGiFont.h`（第 4.3（2）节，带默认实现兼容旧 `DmFont`）。
  - **`[NEW]`** `YiCAD/src/model/font/DmFontTypes.h`（第 4.3（3）节）。
  - **`[NEW]`** `YiCAD/src/model/font/DmGlyph.h` / `DmGlyph.cpp`（第 4.3（4）节：POD 笔画/二次贝塞尔轮廓、2D 单调链凸包精确包围盒、零分配 `distanceToPointEm`、`explodeToEntities` 产出轮廓 `DmPolyline`、`IGiDrawable` 轻量适配器）。
  - **`[NEW]`** `YiCAD/src/model/font/IDmFont.h`。
  - **`[NEW]`** `YiCAD/src/model/font/DmShxParser.h` / `DmShxParser.cpp`、`DmShxFont.h` / `DmShxFont.cpp`（整块读盘、Unifont Unicode 码点、BigFont 代码页映射、位置栈 `_5`/`_6`、子形 `_7`、复杂弧 `_11`、垂直 `_14`、真实 `advanceX`、`m_shxAbove` 归一化）。
  - **`[NEW]`** `YiCAD/src/model/font/DmTrueTypeFont.h` / `DmTrueTypeFont.cpp`（惰性 `FT_Face` 支持 `.ttc` `faceIndex`、`FT_LOAD_NO_SCALE` 设计单位提取、`capHeight` 归一化、栈局部轮廓构建器、自适应三次转二次贝塞尔、`FT_Outline_Embolden` 合成粗体、`std::shared_mutex` 并发安全）。
  - **`[NEW]`** `YiCAD/src/model/font/DmFontManager.h` / `DmFontManager.cpp`（`unique_ptr<IDmFont>` 独占持有、`FONTALT`、中英文族名双键索引、分级回退链、全局单一 `FT_Library` 生命周期）。
  - **`[MODIFY]`** `YiCAD/src/model/document/DmResourceLocator.h` / `.cpp`、`YiCAD/src/application/FontLocator.h` / `.cpp`、`YiCAD/src/application/AppRuntimeService.h` / `.cpp`、`tests/support/yicad_test_main.cpp`（新增 `enumerateFonts()`；Windows DirectWrite 零 `FT_New_Face` 提取族名/本地化名/粗斜体/`.ttc` `faceIndex`/路径，严格释放 COM 接口）。
  - **`[MODIFY]`** `YiCAD/CMakeLists.txt`：在 `yicad_collect_sources(MODEL ...)` 中加入 `src/model/font`。
- **本会话禁区**：**严禁**修改或删除旧 `DmFont`/`DmFontList`/`DmText`/`DmMText`/`DmChar*`/`Gs*`/`shaders/*` 或任何渲染基线。
- **新增/更新测试**：
  - **`[NEW]`** `tests/graphics/test_font_subsystem.cpp`（登记进 `tests/graphics/CMakeLists.txt`）：
    - 最小内存 SHX 字节流测全指令（含 `_5/_6/_7/_10/_11/_12/_13/_14`、Unifont、BigFont）；
    - `DmTrueTypeFont` 测 `.ttc` 多子族、`capHeight` 归一化、合成粗体、二次贝塞尔轮廓与 Non-Zero 绕数点内测试；
    - `DmGlyph` 在 `widthFactor = 0.3 / 2.5`、`slashAngle = -60° / +45°` 下的精确包围盒与零分配求距；
    - `DmFontManager` 双键查找、分级回退与多线程并发查找；
    - `FontLocator::enumerateFontDescriptors()` 枚举耗时与字段完整性检查。
- **验收与完成标志**：第 7.1 节命令全绿（8/8 通过，基线零改动）；勾选进度总览并更新第 8 节记录表。

---

### S2：Slug GPU 二次贝塞尔曲线渲染管线（`render/gs/` + `res/shaders/`）

- **前置依赖**：S1 完成。
- **本会话唯一目标**：完整落地 OpenGL 4.3 与 Vulkan 1.3 双后端的 Slug GPU 解析曲线渲染管线并通过严苛像素测试，期间不触动既有渲染基线。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/render/gs/GsGlyphCache.h` / `GsGlyphCache.cpp`（3 个 `GsArena`、共享端点压缩编码、双向 Band 降序索引 + `1e-5` 容差、`std::shared_mutex` 并发 `acquire()`、渲染线程 `sync()`）。
  - **`[MODIFY]`** `YiCAD/res/shaders/shaders.json`（新增 `GlyphCache` 布局与 `gs_glyph` 程序）。
  - **`[NEW]`** `YiCAD/res/shaders/gs_glyph.vert`、`YiCAD/res/shaders/gs_glyph.frag`（第 4.4（4）（5）节）。
  - **`[MODIFY]`** `YiCAD/src/render/gs/GsTypes.h`（新增 `GsClass::Glyph`、`gsVerticesPerRecord = 6`、`gsTexelsPerRecord = 2`）。
  - **`[MODIFY]`** `YiCAD/src/render/gs/GsDevice.h` / `.cpp`（新增 `GsProgram::Glyph`、`GsLayout::GlyphCache`、`GsPipelineVariant::SceneBlend`、持有 `GsGlyphCache`，注意析构先于 `waitIdle()`）。
  - **`[MODIFY]`** `YiCAD/src/render/gs/GsCompiler.h` / `.cpp`（`glyphRun()` 按 `fontKind()` 分流：`Stroke` 走既有 `Shared`，`Outline` 发 `GsClass::Glyph` 记录 + `addTextBar`）。
  - **`[MODIFY]`** `YiCAD/src/render/gs/GsModel.h` / `.cpp`（`GsClass::Glyph` Arena、分块内按 `node->order` 升序写出并合批为 1 条 `RhiDrawIndirectArgs`、`Shared::ranges[GsClass::Glyph]` 块内实例化、`collectEntities` 高亮与 `collectBlock` 块缩略图）。
  - **`[MODIFY]`** `YiCAD/src/render/gs/GsView.h` / `.cpp`（帧前 `glyphCache().sync()`、`kDrawOrder` 尾部按 `SceneBlend`/`Blend` 绘制并绑 set 3 `GlyphCache`、渐进绘制中 `Glyph` 分块排在尾部）。
- **本会话禁区**：**严禁**修改任何 `DmText`/`DmMText`/`DmFont` 逻辑或既有 `tests/render/baseline/*.png`；不得修改 `tools/compile_shaders.py`。
- **新增/更新测试**：
  - **`[NEW]`** `tests/render/test_render_slug.cpp`（登记进 `tests/render/CMakeLists.txt`，同时在 `test_render` GL 与 `test_render_vulkan` Vulkan 上运行）：
    - 构造使用新 `DmTrueTypeFont`（`GiFontKind::Outline`）的最小测试 `IGiDrawable` 验证：
      1. 正常字号与放大 100× 曲线数学级光滑无折线；
      2. CCW/CW 矩形、带孔 `'O'`/`'B'` 与**自交十字**验证 Non-Zero 绕数无白洞、`xCov`/`yCov` 同号强化；
      3. 极端 `widthFactor`（0.3、2.5）× `slashAngle`（-60°、+45°）组合、镜像与旋转；
      4. 与 `DmHatch`/`DmLine` 互相遮挡的深度与绘图次序；
      5. 嵌套非等比块参照内 TTF 文字实例化；
      6. `< 2px` 小字细条 LOD、高亮与 4 层半透明叠色；
      7. 大段多字种中文仅产生 **1 条** `RhiDrawIndirectArgs` / 分块；
      8. 渐进绘制分多帧完成时与单帧结果逐像素一致。
- **验收与完成标志**：第 7.1 节命令全绿（`shader_toolchain`、`test_render`、`test_render_vulkan` 全部 0 警告 0 错误）；勾选进度并更新第 8 节记录表。

---

### S3：统一排版引擎与栈式嵌套 MText 解析器（`src/model/entity/text/`）

- **前置依赖**：S1 完成（可在 S2 之后顺序执行）。
- **本会话唯一目标**：建立不依赖旧 `DmChar`/`DmMTextParagraph` 的统一只读排版缓存 `DmTextLayout`、栈式嵌套 `{...}` 解析器 `DmMTextParser` 与统一排版引擎 `DmTextLayoutEngine`。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/model/entity/text/DmTextLayout.h` / `DmTextLayout.cpp`（第 4.5（1）节）。
  - **`[NEW]`** `YiCAD/src/model/entity/text/DmMTextParser.h` / `DmMTextParser.cpp`（第 4.5（2）节：栈式 `{...}` AST、零裸 `new`、全部控制码与 `\S` 堆叠预留、`DmMTextSerializer` 最小差异序列化）。
  - **`[NEW]`** `YiCAD/src/model/entity/text/DmTextLayoutEngine.h` / `DmTextLayoutEngine.cpp`（第 4.5（3）节：单行 15 种对齐含 Fit/Aligned、垂直文字、`%%c/p/d/u/o`、多行自动换行、9 种对正、6 种段落对齐、倾斜装饰线合并、一次性矩阵合成）。
- **本会话禁区**：**严禁**修改既有 `DmText`/`DmMText`/`DmTextStyle`/`MTextEditor` 或任何渲染基线。
- **新增/更新测试**：
  - **`[NEW]`** `tests/graphics/test_text_layout.cpp`（登记进 `tests/graphics/CMakeLists.txt`）：
    - 单行 15 种对齐（含 `Fit`/`Aligned`）、垂直排版、`upsideDown`/`reverseDirection`、`%%c/p/d/u/o`；
    - 多行自动换行、9 种对正、6 种段落对齐、嵌套 `{...}` 作用域解析与序列化往返；
    - `widthFactor` + `slashAngle` 组合下前进宽不受倾斜影响、装饰线端点精确按 $+y_d \tan\theta$ 倾斜对齐；
    - 零分配 `distanceToPoint` 精度与 `explodeStrokes` 轮廓完整性。
- **验收与完成标志**：第 7.1 节命令全绿（基线零改动）；勾选进度并更新第 8 节记录表。

---

### S4：迁移 `DmTextStyle`、`DmText`（及块属性）、标注、插件与样式对话框

- **前置依赖**：S2 与 S3 完成。
- **本会话唯一目标**：将文字样式、单行文字、块属性、标注、DXF 插件接口和样式对话框全线切至新字体与 `DmTextLayout`，**单行文字与标注正式启用 Slug 渲染**。
- **详细改造清单**：
  - **`[MODIFY]`** `YiCAD/src/model/entity/text/DmTextStyle.h` / `.cpp`、`YiCAD/src/model/table/DmTextStyleTable.h` / `.cpp`：
    - 改用描述符字段存储字体配置 + 惰性解析 `IDmFont*`；修正 `widhFactor` → `widthFactor` 拼写（若外部调用面较大可先留薄 inline 转发，S6 清除）；
    - 修复 `DmTextStyleTable::initDefaultStyle()` 置空字体的真实 Bug（B6）；
    - 移除 `filerIn()` 中硬编码的 `simsun -> 宋体` 映射，改走 `DmFontManager` 双键索引；保持 `.ycd` 字段序列兼容（D14）。
  - **`[MODIFY]`** `YiCAD/src/model/entity/text/DmText.h` / `.cpp`、`DmAttribute.h` / `.cpp`、`DmAttributeDefinition.h` / `.cpp`：
    - 移除 `m_chars`（`std::vector<std::unique_ptr<DmChar>>`）与 `std::shared_ptr<TextData>`，改为值成员 `TextData m_data` + `DmTextLayout m_layout`；
    - `transformBy()` 实现第 4.2（3）节 QR 分解 + 镜像可读性不变量；
    - `worldDraw()` / `calculateBorders()` / `getDistanceToPoint()` / `explode()` 全部委托 `m_layout`。
  - **`[MODIFY]`** `YiCAD/src/model/entity/DmGiExplode.cpp`（`Outline` 字形炸开为采样后的闭合轮廓 `DmPolyline`，不再生成碎 `DmSolid`）、`YiCAD/src/model/io/DmGiReferenceCodec.cpp`（编码 `fileName#faceIndex` 支持 `.ttc`）。
  - **`[MODIFY]`** `YiCAD/src/shell/plugin_runtime/HostApi.cpp`、`PluginGi.cpp`、`YiCAD/src/model/entity/dimension/DmDimension*.cpp`、`YiCAD/src/extensions/text/ui/UIDlgTextStyle.cpp`、`UIFontBox.cpp`、`UIDlgText.cpp`（切至 `DmFontManager` 与新 `DmTextStyle`；保持 C ABI v5 二进制布局不变）。
  - **`[MODIFY]`** 同步更新受单行文字新接口影响的测试：`tests/graphics/test_graphics_text.cpp`、`test_graphics_stream.cpp`、`tests/persistence/test_memento.cpp`、`tests/geometry/test_geometry_spatial_query.cpp`、`test_entity_transform.cpp`（新增非等比缩放/切变 QR 分解断言）。
- **本会话禁区**：**严禁**修改 `DmMText` 编辑逻辑或删除旧 `DmFont`/`DmChar*`/`DmMText*`（留给 S5/S6，因为旧 `DmMText` 在本阶段仍依赖它们）。
- **基线策略**：本阶段单行文字与标注切至 Slug + 真实 `advanceWidth` 后，`text_truetype.png`（及可能含文字的 `entities*.png`）会出现预期像素变化；核查新输出图像无缺陷后，记录差异原因并在 S4 或统一留待 S6 刷新（若为保持本阶段 `ctest` 全绿，核查后仅刷新发生预期文字变化且经确认无回归的基线，并在第 8 节详记）。
- **验收与完成标志**：第 7.1 节命令全绿（OpenGL 与 Vulkan 对同一批基线全过）；勾选进度并更新第 8 节记录表。

---

### S5：瘦身 `DmMText` + 抽离 `MTextEditDocument` 到扩展层

- **前置依赖**：S4 完成。
- **本会话唯一目标**：彻底解除 `DmMText` 与富文本编辑器 DOM 的耦合，将 `DmMText` 瘦身为纯数据库实体（~450 行），**全线多行文字（场景 + 就地编辑预览）正式启用 Slug 渲染**，消灭全部裸 `DmChar*`。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/extensions/text/editor/MTextEditDocument.h` / `MTextEditDocument.cpp`（基于安全值坐标 `MTextPos{para, offset}` 的编辑期富文本模型，支持插入/退格/删除/换行/选区/上下左右导航/格式刷/选区矩形提取、与 `DmMTextParser` / `DmTextLayoutEngine` 直接对接）。
  - **`[MODIFY]`** `YiCAD/src/model/entity/text/DmMText.h` / `.cpp`：
    - 移除全部 50+ 编辑器方法与 `m_paragraphs` 字符树；改用值成员 `MTextData m_data` + `DmTextLayout m_layout`；
    - 新增 `layout()` 只读访问器与 `applyPreviewLayout(DmTextLayout)` 实时预览接口；
    - 补全 `getNearestEndpoint()` 返回插入点 `m_data.position()`；
    - 保持 `.ycd` `filerOut`/`filerIn` 字段序列兼容。
  - **`[MODIFY]`** `YiCAD/src/extensions/text/editor/MTextEditor.h` / `.cpp`、`MTextEditCmd.h` / `.cpp`、`MTextEditContext.h` / `.cpp`、`YiCAD/src/extensions/text/commands/DrawMTextCommand.h` / `.cpp`、`YiCAD/src/extensions/text/ui/UIMTextOptions.h` / `.cpp`（全部迁至 `MTextEditDocument` 与 `MTextPos`，零裸 `DmChar*`）。
  - **`[MODIFY]`** `YiCAD/src/extensions/modify/commands/ModifyExplodeCommand.cpp`（`explodeMTextIntoLetters()` 改为遍历 `DmMText::layout()` 按连续同样式行/段产出 `DmText`，保留每段 `widthFactor`/`slashAngle`/`height`/`angle`）。
  - **`[MODIFY]`** 迁移并扩展 `tests/interaction/test_text_extension.cpp`、`tests/interaction/test_block_edit_undo.cpp`、`tests/interaction/test_modify_commands.cpp`、`tests/graphics/test_graphics_text.cpp`（覆盖嵌套 `{}`、倾斜/宽因子文字就地编辑、Undo/Redo、中文 IME、炸开 `DmMText`）。
- **本会话禁区**：本阶段完成迁移验证，不删除 `src/model/entity/text/` 下的旧文件（留给 S6 统一清场与最终基线刷新）。
- **验收与完成标志**：第 7.1 节命令全绿（OpenGL 与 Vulkan 均通过）；勾选进度并更新第 8 节记录表。

---

### S6：清理全部遗留类、刷新渲染基线与全量验收

- **前置依赖**：S5 完成。
- **本会话唯一目标**：彻底删除所有已无引用者的旧文字/字体文件，清理残余引用，刷新最终渲染基线，补充 `doc/BASELINE.md` 实测数据，完成全量验收闭环。
- **详细改造清单**：
  - **`[DELETE]`** `YiCAD/src/model/entity/text/` 下全部 17 个遗留文件：
    - `DmFont.h` / `DmFont.cpp`、`DmFontList.h` / `DmFontList.cpp`
    - `DmChar.h` / `DmChar.cpp`、`DmCharTemplate.h` / `DmCharTemplate.cpp`、`DmCharTemplateList.h` / `DmCharTemplateList.cpp`
    - `DmMTextLine.h` / `DmMTextLine.cpp`、`DmMTextParagraph.h` / `DmMTextParagraph.cpp`
    - `DmMTextContentCmd.h` / `DmMTextContentCmd.cpp`、`DmTextLayoutIter.h`
  - **`[MODIFY]`** `YiCAD/src/shell/ApplicationWindow.cpp`（移除 `DMFONTLIST->deleteFontList()`）、`Main.cpp`、`tests/render/RenderHarness.cpp`、`YiCAD/src/model/graphics/IGiFont.h`（若已无旧过渡需求可收紧纯虚接口）、`DmTextStyle.h`（清除 `widhFactor` 过渡别名，若有）。
  - **`[MODIFY]`** 如有新增/变更用户可见文案，运行 `cmake --build --preset Release --target update_translations` 刷新 `YiCAD/ts/YiCAD_zh_cn.ts` 与 `YiCAD/src/extensions/text/ts/text_zh_cn.ts` 并补齐译文。
  - **`[MODIFY]`** 人工核查差异图后，刷新发生预期 Slug + 真实 `advanceWidth` 变化的 `tests/render/baseline/*.png`，确认 `test_render`（llvmpipe GL）与 `test_render_vulkan`（lavapipe Vulkan）对同一批基线全部像素通过。
  - **`[MODIFY]`** `doc/BASELINE.md`：按标准基准流程记录 500k 图纸及大段中文图纸的 `document.open`、稳态/平移 GPU 耗时、显存占用与中文 `RhiDrawIndirectArgs` 数量对比。
- **本会话禁区**：不引入与本次重构无关的新业务功能。
- **验收与完成标志**：全仓 `git grep` 确认 `DmFontList`、`DMFONTLIST`、`DmCharTemplate`、`DmMTextContentCmd`、`DmMTextParagraph`、`DmMTextLine` 零残留；第 7.1 节自动化验证全绿；第 7.2 节人工走查通过；更新顶部状态、进度总览与第 8 节终局记录。

---

### Re-plan 触发条件

执行任一阶段期间若遇到以下情况，**立即停止并回退重新规划**，切勿自行妥协：

1. Mesa `lavapipe` 或 `llvmpipe` 在 `gs_glyph.frag` 的 `StorageBuffer` 读取或双向 Band 循环上出现驱动级编译失败、错误像素或异常性能退化（需重新评估改为 `TexelBuffer`）；
2. `DmText::transformBy(GeMatrix3d)` 的 QR 分解与既有 `test_entity_transform` / `test_interaction` 的镜像可读性规则产生语义冲突；
3. `DmTextStyle` / `HostApi` 修改触及插件 C ABI v5 结构体二进制布局变化（需先确认是否升级 ABI 或保持映射层）；
4. 某项既有非文字参考图在 `test_render` / `test_render_vulkan` 中意外出现像素差异。

---

## 7. 全链路自动化验证规范与终局人工验收清单

### 7.1 每阶段收尾必跑的自动化验证命令（Windows PowerShell 5.1）

```powershell
python tools/check_layering.py
cmake --build --preset Release
cmake --install build/Release --config Release
$env:YICAD_GS_VERIFY="1"; $env:YICAD_UNDO_VERIFY="1"; $env:QT_FORCE_STDERR_LOGGING="1"
ctest --test-dir build/Release -C Release --output-on-failure
```

要求：分层检查退出码 0；Release 全目标编译零新增错误；全部 **8 项 CTest**（`test_math`、`test_geometry`、`test_graphics`、`test_persistence`、`test_interaction`、`test_render`、`test_render_vulkan`、`shader_toolchain`）100% 通过，GL debug 与 Vulkan 验证层 0 错误，零写屏障漏登与零 GS 修订号告警。

### 7.2 终局安装版实机人工走查清单（`build/Release/bin/YiCAD.exe`，OpenGL 与 Vulkan 各一遍）

- [ ] **画质与超大缩放**：导入含大段中文（宋体、微软雅黑、黑体）、英文（Arial、Times）及 SHX（`txt.shx`/`gbcbig.shx`）的图纸，从 `< 2px`（细条 LOD）连续滚轮放大到单字满屏（1000+ px），边缘全程光滑无折线、笔画自交处无白洞、细笔画不断裂；
- [ ] **宽度因子与倾斜角**：对单行/多行文字设置 `widthFactor = 0.4 / 2.0`、`slashAngle = -45° / +30° / +60°`、旋转、镜像、非等比缩放与非等比块参照，核对边缘抗锯齿、包围盒夹点、倾斜下/上/删除线对齐与点选命中精度；
- [ ] **多行文字就地编辑**：新建/双击/旋转多行文字、中文 IME 候选框跟随、跨段选区、局部改字体/粗体/斜体/宽因子/倾斜角/颜色、格式刷、Undo/Redo、四层半透明叠色；
- [ ] **炸开与启动/大图性能**：`DmMText` 炸开得到保留完整样式的 `DmText`、TrueType `DmText` 炸开得到平滑闭合轮廓 `DmPolyline` 而非海量碎三角形；打开文字样式对话框无卡顿（启动零全量 `FT_New_Face`）；`.ycd` 与 DXF 保存重开无损。

---

## 8. 分会话实施记录表（交接日志）

> 每次会话完成并通过第 7.1 节验证后，**必须在此追加一行**。请务必写清楚**实际偏差与新增/重命名的关键文件路径与符号名**，下一个零上下文 AI 会话依赖此表继续推进。

| 会话 | 日期 | 提交 | 完成情况与实际偏差（供下一会话接手参考） | 验证结果 |
|---|---|---|---|---|
| 基线 | 2027-01-02 | `264fa7e` | 方案定稿（D1–D14 全部确认），尚未开始实施 S1 | — |
| S1 | 2027-01-02 | 本提交 | 1. 新增 `YiCAD/src/model/graphics/GiGlyphOutline.h`（`GiFontKind`、`GiQuadBezier`、`GiQuadContour`、`GiGlyphOutline`）并扩展 `IGiFont.h`（`fontCacheId()`、`fontKind()`、`glyphOutline()`、`glyphExtent()`，带默认实现兼容旧 `DmFont`，无 Qt 依赖）；2. 新增 `YiCAD/src/model/font/`（同步登记进 `YiCAD/CMakeLists.txt` 的 `MODEL` 收集列表与 `YiCadModel PUBLIC` include 目录）：`DmFontTypes.h`（`DmFontKind`、`DmFontDescriptor`、`DmFontMetrics`、`isShxFontKind`/`isTrueTypeFontKind`）、`IDmFont.h`（线程安全 `nextCacheId()`）、`DmGlyph.{h,cpp}`（纯值 POD 笔画/轮廓、解析二次贝塞尔/圆弧紧致包围盒、2D 单调链凸包、与 Slug `calcRootCode` 一致的零分配 `containsPointEm`、`distanceToPointEm`、`distanceToPoint(xf, worldPt)`、`explodeToEntities` 仅产出 `DmPolyline`/`DmCircle`/`DmArc`/`DmEllipse` 零 `DmSolid`、零堆分配 `StrokeDrawable` 适配器）、`DmShxParser.{h,cpp}`（<=64B 头探测、`QFile::readAll()` 整块读盘、Unifont 直接 Unicode 查表与 2 字节大端副形 `0x07`、BigFont 前导区间与 CP936/932/950 代码页映射、跳过空哈希槽防覆盖 `code 0`、位置栈 `_5`/`_6`（64 层）、子形 `_7`（深度上限 16 及扩展大字体原语）、八分弧 `_10`、复杂分数弧 `_11`、凸度弧 `_12`/`_13`、仅竖排 `_14`、浮点 16 方向普通向量、真实 `advanceX`）、`DmShxFont.{h,cpp}`（惰性加载、`createFromMemory()`、`std::shared_mutex` 并发安全、缺失空格合成）、`DmTrueTypeFont.{h,cpp}`（惰性 `FT_Open_Face` 自定义 `FT_StreamRec` 支持 Windows Unicode 路径与 `.ttc` `faceIndex`、`FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP`、OS/2 `sCapHeight` 优先归一化、栈局部 `OutlineBuilder`、自适应 De Casteljau 三次转二次贝塞尔（容差 `5e-4` em，深度上限 6）、`FT_Outline_Embolden` 合成粗体、`std::shared_mutex` 并发安全）、`DmFontManager.{h,cpp}`（`unique_ptr<IDmFont>` 独占持有、`shutdown()` 先释放字体再 `FT_Done_FreeType`、`FONTALT`、中英文族名双键 O(1) 哈希索引、合成粗斜体独立实例、5 级分级回退链、严格锁序）；3. 扩展 `IDmResourceLocator::enumerateFonts()`（默认实现从 `fontFiles()` 构造并经 `DmShxParser::probeShxFile()` 探测 SHX）与 `DmResourceLocator::enumerateFonts()`，升级 `application/FontLocator.{h,cpp}`（Windows DirectWrite + 文件内 `LocalComPtr` 全量 COM 释放、零 `FT_New_Face`、过滤 `DWRITE_FONT_SIMULATIONS_NONE`、读取 `en-us`/`GetUserDefaultLocaleName` 并兜底 `zh-cn`、提取真实 `.ttc` `faceIndex`、支持 `.ttf/.ttc/.otf`）及 `AppRuntimeService.{h,cpp}`（惰性缓存描述符、`invalidateFontCache()` 同步清理、`shutdown()` 先调 `DmFontManager::instance().shutdown()`）；`tests/support/yicad_test_main.cpp` 在纯 Model 测试退出前调用 `DmFontManager::instance().shutdown()`；4. 新增单元测试：`tests/graphics/test_font_subsystem.cpp`（9/9 通过，覆盖 SHX 全指令/Unifont/BigFont 空槽回归/形文件拒载/TTF 惰性加载/TTC 多子族/合成粗体/Non-Zero 绕数自交十字/极端仿射包围盒求距与炸开/双键回退与 8 线程并发）与 `tests/interaction/test_font_locator.cpp`（1/1 通过，169 ms 完成系统 DirectWrite 全量枚举与校验）。**实际偏差说明**：(a) 因分层限制 `tests/graphics` 仅链接 `YiCadModel` 不能依赖 `application/FontLocator.h`，将 `FontLocator::enumerateFontDescriptors` 枚举测试拆至 `tests/interaction/test_font_locator.cpp`；(b) `DmShxParser` 对实测官方 `gbcbig.shx` 存在的 `above == 0, below == 64` 且内部子形 `0x8e` 缩放到 raw 高度 ~7.5 的特例加入自适应 `U_cap` 回退（`rawMaxY` 在 `[6,9]` 时取 `8.0`），对 BigFont 的 `descender` 仅在 `above > 0 && below < above` 时生效（防 `HZFS.SHX` 的宽度字段 `96` 被误当降部）；(c) `DmTrueTypeFont` 采用 `_wfopen_s` + `FT_Open_Face` 自定义 `FT_StreamRec` 避免 Windows 下中文路径加载失败，并加 `m_ftLibraryMutex` 保护 `FT_Open_Face`/`FT_Done_Face`；(d) `FontLocator.cpp` 过滤 `DWRITE_FONT_SIMULATIONS_NONE` 且在系统 Locale 名空/同英文名时兜底读 `zh-cn`，确保英文 Windows 也能索引中文族名；(e) `DmGlyph` 额外提供 `containsPointEm()` 与世界空间 `distanceToPoint(xf, worldPt)` 供 S3/S4 零分配精确拾取复用；(f) 严守 S1 禁区，未改动旧 `DmFont`/`DmFontList`/`DmText`/`DmMText`/`DmChar*`/`DmTextStyle*`/`Gs*`/`shaders/*` 或任何渲染基线。 | `python tools/check_layering.py` 通过；`git diff --stat -- tests/render/baseline/` 为空；CMake 4.1 `build/Release` 构建与 `cmake --install` 零错误（S1 文件零警告）；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下全量 **8/8 CTest 全部通过**（`test_math` 0.46s、`test_geometry` 16.50s、`test_graphics` 16.57s、`test_persistence` 17.02s、`test_interaction` 3.28s、`test_render` 112.74s、`test_render_vulkan` 90.44s、`shader_toolchain` 2.32s；总耗时 259.35s；`FontSubsystemTest` 9/9 共 8ms，`FontLocatorTest` 1/1 共 169ms）；`LastTest.log` 零非预期 GS/Undo/GL/Vulkan 校验告警。 |
| S2 | 2027-01-02 | 本提交 | 1. 新增 `YiCAD/src/render/gs/GsGlyphCache.{h,cpp}`（`GsGlyphKey`/`GsGlyphKeyHash` 按 `(fontCacheId, code)` 防 ABA；3 个 append-only `GsArena`：`m_glyphTableArena` RGBA32F TBO、`m_curveArena` std430 `vec4[]` 共享端点压缩 SSBO、`m_bandArena` std430 `uint[]` 双向降序 Band 索引 SSBO，容差 `max(1e-5, 1e-4*span)`；`std::shared_mutex` 并发 `acquire()` 且在锁外构建曲线/Band；渲染线程 `sync()` 执行扩容复制、上传与绑定组重建；`release()` 清空全部 GPU 资源）；2. 更新 `YiCAD/res/shaders/shaders.json`（新增 `GlyphCache` set 3 布局与 `gs_glyph` 程序），新增 `YiCAD/res/shaders/gs_glyph.vert` 与 `YiCAD/res/shaders/gs_glyph.frag`（通过 `glslangValidator` + `spirv-cross` + `compile_shaders.py` 检查，零改工具链与 RHI）；3. 扩展 `GsTypes.h`（`GsClass::Glyph`，6 顶点/2 纹素）与 `GsDevice.{h,cpp}`（`GsProgram::Glyph`、`GsLayout::GlyphCache`、`GsPipelineVariant::SceneBlend`（depthTest=true, depthWrite=false, LessOrEqual, SrcAlpha/OneMinusSrcAlpha）、持有 `m_glyphCache` 并在 `~GsDevice()` 最先 `m_glyphCache.reset()` 确保早于 `waitIdle()` 释放资源）；4. 扩展 `GsCompiler.{h,cpp}`（`GsCompiled::maxGlyphHeight`、`GsCompileContext::slugGlyph()`、共用 `addTextBarExtents()`、`glyphRun()` 按 `GiFontKind::Outline` / `Stroke` 分流写入 `GsClass::Glyph` 2 纹素记录与小字细条）；5. 扩展 `GsModel.{h,cpp}`（`CompileContext`/`WorkerContext` 接入 `glyphCache().acquire()` 且工作线程加局部缓存；`buildCell()` 按 `m_states[node->slot].order` 升序排列写出节点并记录 `maxGlyphHeight`；`buildCommands()` 将同分块顶层 `Glyph` 合并为 1 条 `RhiDrawIndirectArgs` 并按最大视在字高参与 LOD；`collectVisible()` 拆成两遍先发不透明分块再发尾部 `Glyph` 分块（D8）；`collectBlock()` 在 `!m_device` 时兜底 `GsDevice::current()`）；6. 扩展 `GsView.{h,cpp}`（`renderFrame()` 在 `beginFrame`/`beginOffscreenFrame` 前调用 `glyphCache().sync()`；新增 `drawGlyphs()` 按 `SceneBlend`/`Blend` 绑 set 3 绘制；`drawList(..., includeGlyphs)` 使场景通道在选中加宽线段写完深度后再绘制 `Glyph`）；7. 新增 `tests/render/test_render_slug.cpp` 并登记进 `tests/render/CMakeLists.txt`（8 项测试在 OpenGL llvmpipe 与 Vulkan lavapipe 双后端运行：100× 放大曲线光滑、CCW/CW 矩形一致/孔洞/自交十字 Non-Zero 无白洞/45° 边 `xCov`/`yCov` 同号强化、极端 `widthFactor`×`slashAngle`×旋转×镜像、与 `DmHatch`/`DmLine` 深度及同分块绘图次序、嵌套非等比块参照实例化、`<2px` 细条 LOD/高亮/四层半透明叠色、220 个不同宋体汉字单分块仅 1 条 `RhiDrawIndirectArgs`、渐进多帧绘制与单帧逐像素一致）。**实际偏差说明**：(a) `gs_glyph.vert` 将包围盒外扩系数由草案 `0.75` 提升为 `kDilatePx = 1.25`，覆盖 0.5 px AA 核与 4× MSAA 最大子采样半径 0.707 px，防止边界子采样被 Quad 裁切；(b) `gs_glyph.frag` 不 `#include "gs_frame.glsl"`，避免未使用的 `Frame` UBO 声明触发管线反射校验报错；(c) `solveHorizPoly`/`solveVertPoly` 在 `abs(a) < 1/65536` 分支补充 `abs(b) > 1e-12` 与线性分母兜底，消除极端退化曲线的 `0 * Inf = NaN` 噪点；(d) `GsCompileContext::slugGlyph()` 提供默认实现 `return false`，保持既有 `test_render_linetype.cpp` 零修改兼容；(e) `GsView` 场景通道调整为先绘不透明图元与选中加宽线、最后调 `drawGlyphs()`，避免选中加宽线误盖选中字形；(f) 严守 S2 禁区，未改动任何 `DmText*`/`DmMText*`/`DmFont*`/`DmChar*`/`DmTextStyle*`、`tools/compile_shaders.py`、RHI 接口/后端或既有 `tests/render/baseline/*.png`；(g) 环境备注：本机 PATH 默认 `cmake` 为 3.26，实际构建/测试使用 CLion 自带 CMake/CTest 4.1。 | `python tools/check_layering.py` 通过；`git diff --stat -- tests/render/baseline/` 为空；CMake 4.1 `build/Release` 构建与 `cmake --install` 零错误；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下全量 **8/8 CTest 100% 通过**（`test_math` 0.42s、`test_geometry` 16.35s、`test_graphics` 16.27s、`test_persistence` 16.59s、`test_interaction` 3.52s、`test_render` 139.90s、`test_render_vulkan` 111.58s、`shader_toolchain` 2.17s；总耗时 306.81s）；全部 14 张既有基线图 GL/Vulkan 双后端通过，`RenderSlugTest` 8/8 双后端通过；`LastTest.log` 零非预期 GS/Undo/GL/Vulkan 校验告警及零资源泄漏。 |
| S3 | 2027-01-02 | 本提交 | 1. 新增 `YiCAD/src/model/entity/text/DmTextLayout.{h,cpp}`（纯值扁平缓存，零 `DmEntity`/`DmChar`/`DmMTextParagraph` 依赖：`DmTextStyleRun` 含 `hasSameRenderTraits()`/`isEquivalentTo()`、`DmLayoutGlyph` 存已解析 `code`/`styleRunIndex`/`sourceOffset`/`paragraphIndex`/`baselinePos`/`advance`/`transform`/`isWhitespace`/`isLineBreak`、`DmLayoutDecoration`、`DmLayoutLine`；`DmTextLayout` 实现 `recomputeBounds()`、按同字体同属性合批输出 `GiGlyphRun` 与合并装饰线的 `draw()`、三级包围盒分支定界剪枝且全程零堆分配的 `distanceToPoint()`、TTF 仅输出闭合轮廓 `DmPolyline` 零 `DmSolid` 的 `explodeStrokes()` 与 `transformBy()`）；2. 新增 `YiCAD/src/model/entity/text/DmMTextParser.{h,cpp}`（纯值 AST `DmMTextAst`/`DmMTextParagraphAst`/`DmMTextSpan`/`DmMTextFormat`/`DmMTextStackData`，零裸 `new`；`DmMTextParser::decodePercentSequence()` 统一单/多行 `%%c`/`%%p`/`%%d`/`%%%`/`%%u`/`%%o`/`%%nnn` 解码；`parse()` 栈式支持任意深度嵌套 `{...}`、`\f`/`\F`/`\C`/`\c`/`\H`/`\Hx`/`\W`/`\Wx`/`\Q`/`\T`/`\A`/`\p*`/`\S^/#/`/`\\`/`\{`/`\}`/`\P`/`\~`/`\L/\l`/`\O/\o`/`\K/\k`、复合 `\px...;`、UTF-16 代理对与畸形输入防越界；`DmMTextSerializer::serialize()` 最小差异无损往返序列化）；3. 新增 `YiCAD/src/model/entity/text/DmTextLayoutEngine.{h,cpp}`（纯值 `DmTextLayoutStyle` 与 `resolveStyle()` 过渡桥接、`layoutSingleLine()`、`layoutMultiLine()`、`layoutMultiLineString()`；严格执行 D5 先 `widthFactor` 后 `slashAngle` 切变矩阵、`advance` 不含 `tan(theta)`、D6 `+12°` 合成斜体累加、单行 15 种对齐含 `Fit`/`Aligned`、竖排文字、`upsideDown`/`reverseDirection`、多行自动换行（英文空格断词、超长词与 CJK 断字、`defineWidth<=0` 禁换行、空段保留）、9 种 `EMTextMode` 对正、6 种段落对齐（`Justify` 末行左对齐 vs `Distribute` 全行拉宽）、`\A0/1/2` 与 `\S` 基础堆叠排布、相邻同样式倾斜装饰线合并偏移 `+y_d * tan(theta)`、第 5 级 `'?'` 回退显式重写 `resolvedCode = U'?'`）；4. 新增 `tests/graphics/test_text_layout.cpp` 并登记进 `tests/graphics/CMakeLists.txt`（8 项测试，内存构造 Unifont SHX 零磁盘依赖 + 系统 Arial TTF，覆盖单行 15 种对齐/竖排/翻转、`%%` 序列与合并装饰线、嵌套 `{...}` 解析与序列化往返、自动换行/9 种对正/6 种段落对齐、`widthFactor`×`slashAngle` 切变与倾斜装饰线、零分配拾取/批处理 `draw()`/`transformBy()`/`explodeStrokes()` 零 `DmSolid`）。**实际偏差说明**：(a) S3 过渡期 `DmTextLayoutEngine.cpp` 匿名命名空间内通过只读 `DmFont::getFileName()` 桥接旧 `DmTextStyleData` 的字体指针并转调 `DmFontManager::requestFontByFile()`，未引入 `DmFontList`/`DMFONTLIST`/`DmChar`/`DmMTextParagraph`/`DmMTextLine`/`DmMTextContentCmd`；(b) `DmMTextFormat` 中 `obliqueDeg` 单位为度（对齐 DXF `\Q` 控制码），`DmTextLayoutStyle::slashAngle` 与 `DmTextStyleRun::slashAngle` 单位为弧度；(c) 严守 S3 禁区，未修改任何既有 `DmText*`/`DmMText*`/`DmFont*`/`DmChar*`/`MTextEditor*`、`YiCAD/CMakeLists.txt` 或任何 `tests/render/baseline/*.png`；(d) 继续沿用 CLion 自带 CMake/CTest 4.1 构建与测试。 | `python tools/check_layering.py` 通过；`git diff --stat -- tests/render/baseline/` 为空；CMake 4.1 `build/Release` 构建与 `cmake --install` 零错误（S3 新增文件零警告）；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下全量 **8/8 CTest 100% 通过**（`test_math` 0.47s、`test_geometry` 16.52s、`test_graphics` 16.39s、`test_persistence` 16.87s、`test_interaction` 3.46s、`test_render` 139.10s、`test_render_vulkan` 111.07s、`shader_toolchain` 2.23s；总耗时 306.13s；`TextLayoutTest` 8/8 共 37ms）；`LastTest.log` 零非预期 GS/Undo/GL/Vulkan 校验告警。 |
| S4 | 2027-01-02 | `b1f2ab2` | 1. 迁移 `DmTextStyle.{h,cpp}`（`DmTextStyleData` 移除裸 `DmFont* pSysFont`/`pAsciiFont`/`pBigFont`，改用纯值描述符 `sysFontFamily`/`sysFontFileName`/`sysFontFaceIndex`/`asciiFontFileName`/`bigFontFileName`，修正 `widhFactor`→`widthFactor`；移除 `findLetterTemplate`/`findOrCreateLetter`；新增惰性解析接口 `resolvePrimaryFont`/`resolveSystemFont`/`resolveAsciiFont`/`resolveBigFont`/`resolvedPrimaryFontFileName`/`resolvedBigFontFileName`；`DmTextStyle(name)` 改走 `DmFontManager` 零 `DMFONTLIST`；`filerOut`/`filerIn` 保持 14 字段 `.ycd` 顺序不变并移除硬编码 `simsun->宋体` 映射，改走 `DmFontManager` 双键索引；`getPreview()` 改用 `QStringLiteral("abc测试")`）；修复 `DmTextStyleTable::initDefaultStyle()` 置空字体的 Bug（B6），未找到任何字体前不固化 `g_defaultStyleInit`；移除 `DmTextLayoutEngine.cpp` 的 `bridgeOldFont()` 过渡桥接并补齐 `<QList>`；2. 迁移 `DmText.{h,cpp}`、`DmAttribute.cpp`、`DmAttributeDefinition.cpp`（移除 `std::shared_ptr<TextData>` 与 `m_chars`，改用值成员 `TextData m_data` + `DmTextLayout m_layout`；删除旧排版函数与 `DmChar`/`DmFont*` 依赖；`worldDraw()`/`calculateBorders()`/`getDistanceToPoint()`/`explode()` 全部委托 `m_layout`，`findContinuousLineTypeId()` 补充回退查样式所属文档以兼容脱离文档的标注文字；`transformBy()` 实现第 4.2（3）节 2×2 QR 分解（保向非等比缩放/切变精确写回 `height`/`widthFactor`/`slashAngle`，含 `flipSign` 处理）并保持镜像分支 `MIRRTEXT=0` 角度可读性）；3. 更新 `DmGiExplode.cpp`（`GiFontKind::Outline` 字形串炸开为平坦度细分后的闭合 `DmPolyline`，零 `DmSolid`）与 `DmGiReferenceCodec.cpp`（支持 `fileName#faceIndex` `.ttc` 编码往返，找不到返回 `nullptr`，并保留 `DmFont` 写出兼容供 S5 前旧 `DmMText` 使用）；4. 更新 `HostApi.cpp`（保持 C ABI v5 结构体布局不变，`YICAD_READ_TEXT_STYLE` 与文字样式导入全线切至 `DmFontManager`）、`PluginGi.cpp`（`text()` 改走 `DmTextLayoutEngine::layoutSingleLine(...).draw()`）、`UIDlgTextStyle.cpp`（改走 `DmFontManager::instance().initialize()` 与 `availableFonts()` 零启动 FreeType 扫描，族名优先展示本地化名且系统族存在时提供完整四项样式以支持 D6 合成粗斜体，修正 `slotCboBigFontChanged` 无效大字体判断反转）、`UIFontBox.cpp`、`UIDlgText.cpp`、`UIDlgDefineAttribute.cpp`；5. 严守 S4 禁区，未改动 `DmMText`/编辑器/炸开逻辑，仅在 `DmTextStyle` 临时提供 3 个 `legacySysFont()`/`legacyAsciiFont()`/`legacyBigFont()` 惰性桥接并在 `DmMText.cpp`、`DmMTextContentCmd.cpp`、`MTextEditContext.cpp`、`UIMTextOptions.cpp`、`ModifyExplodeCommand.cpp` 做最小字段名/方法名编译适配（供 S5/S6 彻底移除）；6. 更新与新增测试：`test_graphics_text.cpp`（校验 `GiFontKind::Outline`、D5 线性矩阵、闭合 `DmPolyline` 零 `DmSolid` 炸开与零分配拾取）、`test_graphics_stream.cpp`（新增 `DmGiReferenceCodecTest` TTC `#faceIndex` 往返与 `DmGiExplodeTextTest` 零 `DmSolid` 炸开）、`test_memento.cpp`（新增 B6 默认样式回归）、`test_geometry_spatial_query.cpp`、`test_entity_transform.cpp`（新增水平/旋转 45° 非等比缩放 QR 分解、纯水平切变、带缩放镜像可读性 4 组断言）、`test_block_edit_undo.cpp`、`test_persistence_document.cpp`、`OcdSampleDocument.h`。**实际偏差与基线说明**：(a) 因 `DmMText` 等尚未迁至 S5，按最小侵入原则保留 3 个 `DmTextStyle::legacy*Font()` 过渡接口（禁止新代码与 `DmText`/`HostApi`/`UIDlgTextStyle` 调用），S6 删除遗留文件时一并清除；(b) `text_truetype.png` 与 `text_shx.png` 因单行文字与标注切至 Slug + 真实 `advanceWidth` 产生预期变化，经人工目视核查（`text_truetype` 曲线平滑无白洞/无裁切、`text_shx` 修复原基线缺失 `"-"` 号且标注文字不再压线/压圆、其余 12 张非文字基线零改动）后仅刷新这两张基线，GL 与 Vulkan 双后端共享同一批基线全部通过；(c) 继续沿用 CLion 自带 CMake/CTest 4.1 构建与测试。 | `python tools/check_layering.py` 通过；`git diff --stat -- tests/render/baseline/` 仅含 `text_shx.png` 与 `text_truetype.png`；CMake 4.1 `build/Release` 构建与 `cmake --install` 零错误；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下全量 **8/8 CTest 100% 通过**（`test_math` 0.40s、`test_geometry` 16.55s、`test_graphics` 16.51s、`test_persistence` 16.98s、`test_interaction` 3.18s、`test_render` 139.62s、`test_render_vulkan` 111.15s、`shader_toolchain` 2.27s；总耗时 306.67s）；`LastTest.log` 零非预期 GS/Undo/GL/Vulkan 校验告警。 |
| S5 | 2027-01-02 | `cf9a9f6` | 1. 微调 `DmTextLayout.h`（`DmLayoutLine` 新增 `startX`）与 `DmTextLayoutEngine.cpp`（空段落分支补齐 `globalSourceOffset` 递增，并写出 `lineMeta.startX`）；2. 瘦身 `DmMText.{h,cpp}`（`332 -> 160` 行 / `2433 -> 592` 行）：移除 `m_paragraphs` 与全部 50+ 富文本编辑方法，改为值成员 `MTextData m_data` + `DmTextLayout m_layout`；新增 `layout()` 与 `applyPreviewLayout(DmTextLayout)`；`update()`/`worldDraw()`/`calculateBorders()`/`getDistanceToPoint()`/`explode()`/`transformBy()` 全部委托 `m_layout`；`isEmptyText()` 改为基于 `DmMTextParser::parse()`；补全 `getNearestEndpoint()` 返回 `m_data.position()`（修复 B9）；`filerOut`/`filerIn` 严格保持既有 15 字段 `.ycd` 顺序不变（D14）；`DmMTextContentCmd.cpp` 暂收窄为 S5 过渡空壳以维持构建（待 S6 统一删除，未删除 `src/model/entity/text/` 任何旧文件）；3. 新增 `YiCAD/src/extensions/text/editor/MTextEditDocument.{h,cpp}`（基于安全值坐标 `MTextPos{para, offset}`、`MTextCharFormat`、`MTextStyledChar`、`MTextEditParagraph`、`MTextDocFragment`、`MTextFormatMask` 与 `charSlots` 避免 Qt `slots` 宏冲突；支持嵌套 `{...}` 无损 AST/控制串往返、严格对合式 `replaceRange()`、`applyFormatRange`/`restoreFormatRange`、`setParagraphAlignments`/`restoreParagraphAlignments`、基于 `DmTextLayoutEngine::layoutMultiLine()` 的实时 `relayout()`、`hitTest()`/`cursorGeometry()`/`moveLeft`/`moveRight`/`moveUp`/`moveDown`/`selectionRects()`）；4. 迁移 `MTextEditContext.{h,cpp}`（移除 `DmFont*` 与 `DMFONTLIST`，段落对齐改用 `DmMTextParagraphAlign`）、`UIMTextOptions.{h,cpp}`（改走 `DmFontManager::availableFonts()`，倾斜角范围扩至 `[-85°, 85°]`，系统字体优先显示本地化族名）、`MTextEditCmd.{h,cpp}`（重写为 6 个零裸指针纯值可逆命令：`MTextEdit_ReplaceRangeCmd`、`MTextEdit_FormatRangeCmd`、`MTextEdit_SetParaAlignCmd`、`MTextEdit_ModifyJustificationCmd`、`MTextEdit_ChangeStyleCmd`、`MTextEdit_ResizeCmd`）、`MTextEditor.{h,cpp}`（彻底消灭全部 6 个裸 `DmChar*`，新增 `document()`/`cursorPos()`/`setCursorAndSelection()`/`plainText()`/`serializedContent()`/`syncContentToMText()`，各格式信号按独立 `MTextFormatMask` 修改不误伤异构选区，光标闪烁/方向键/拖选保持零多余预览重建）、`DrawMTextCommand.{h,cpp}`（移除 `moveEntities`/`rotateEntities`/`updateContent`，改为保存/恢复 `m_savedAngle` 并在 `freeUI()` 前调用 `syncContentToMText()`）、`ModifyMTextCommand.{h,cpp}`（移除 `updateContentIfEmpty()` 改为属性修改后直接 `update()`）；5. 迁移 `ModifyExplodeCommand.cpp`（`explodeMTextIntoLetters()` 改为遍历 `DmMText::layout()` 按连续同 `styleRunIndex`/基线/间距聚合产出 `DmText`，保留 `widthFactor`/`slashAngle`/`height`/`angle`/颜色/修饰，自动匹配或创建 `MTX_<n>` 样式并扣除合成斜体 `12°` 防双倍叠加）；6. 更新与新增测试：`test_graphics_text.cpp`（`DmMText` 校验 `GiFontKind::Outline`、闭合 `DmPolyline` 零 `DmSolid` 炸开、零分配拾取与 `getNearestEndpoint()`）、`test_geometry_spatial_query.cpp`（切至 `DmFontManager`）、`test_text_extension.cpp`（迁至 `MTextEditDocument`/`MTextPos`/`DmMTextParser`，新增 `MTextEditor_嵌套作用域与宽因子负倾斜角及中文IME多段混合编辑`）、`test_modify_commands.cpp`（新增 `ExplodeCommand分解多行文字为保留样式宽因子与倾斜角的单行文字并支持UndoRedo`）。**实际偏差与基线说明**：(a) `MTextEditDocument::VisualLine` 内部成员命名为 `charSlots`（规避 Qt `slots` 宏冲突）；(b) `test_text_extension.cpp` 中 `旋转多行文字就地编辑与外部中断onEndRequested支持Yes和No` 原传绝对坐标 `(1000, -1000)` 经 `-45°` 逆旋转后落在 `x < 0` 行首，改为传入旋转文字坐标系的真实行尾点 `pos + (100, 0).rotateBy(45°)`，同时更严格验证逆旋转点击映射；(c) 因多行文字（`MTEXT`）全线切至 Slug + 真实 `advanceWidth`，`text_truetype.png`（全画面随 MTEXT 紧致包围盒微调自动框选）与 `text_shx.png`（仅 MTEXT 区域变化，`"long enough"` 按真实 `advanceWidth` 正常换行至第 3 行，其余标注/线/圆零像素差异）产生预期变化，经人工目视核查无白洞/裁切/回归且其余 12 张非文字基线 100% 通过后仅刷新这两张基线，GL 与 Vulkan 双后端共享同一批基线全部通过；(d) 严守 S5 禁区，未删除 `YiCAD/src/model/entity/text/` 下任何旧文件（统一留待 S6 清场，同时 S6 需一并清理 `DmTextStyle::legacy*Font()` 与 `DmGiReferenceCodec.cpp` 中的 `DmFont` 兼容分支）；(e) 继续沿用 CLion 自带 CMake/CTest 4.1 构建与测试。 | `python tools/check_layering.py` 通过；`git diff --stat -- tests/render/baseline/` 仅含 `text_shx.png` 与 `text_truetype.png`；CMake 4.1 `build/Release` 构建与 `cmake --install` 零错误；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下全量 **8/8 CTest 100% 通过**（`test_math` 0.47s、`test_geometry` 0.48s、`test_graphics` 0.55s、`test_persistence` 0.76s、`test_interaction` 2.98s、`test_render` 139.46s、`test_render_vulkan` 111.86s、`shader_toolchain` 2.23s；总耗时 258.82s）；`LastTest.log` 零非预期 GS/Undo/GL/Vulkan 校验告警。 |
| S6 | 2027-01-02 | 本提交 | 1. **删除全部 17 个遗留文件**（`YiCAD/src/model/entity/text/`）：`DmFont.{h,cpp}`、`DmFontList.{h,cpp}`、`DmChar.{h,cpp}`、`DmCharTemplate.{h,cpp}`、`DmCharTemplateList.{h,cpp}`、`DmMTextLine.{h,cpp}`、`DmMTextParagraph.{h,cpp}`、`DmMTextContentCmd.{h,cpp}`、`DmTextLayoutIter.h`；2. **清理全部残余引用与收紧接口**：`DmTextLayout.cpp` 移除 `DmTextLayoutIter.h` 并在匿名命名空间内联 `isValidTextLayoutTransform()`（补 `#include "GeMatrix3d.h"`）；`DmTextStyle.{h,cpp}` 移除 `DmFont`/`DmFontList.h` 与 3 个 `legacy*Font()` 过渡桥接；`DmGiReferenceCodec.cpp` 移除 `DmFont.h` 与旧 `DmFont` 写出兼容分支；`IGiFont.h` 将 5 个虚方法全部收紧为纯虚（`= 0`）并更新注释（`test_graphics_stream.cpp` 的 `OneGlyphFont` 补齐 4 个 override）；`ApplicationWindow.cpp` 移除 `DmFontList.h` 与 `DMFONTLIST->deleteFontList()`（`AppRuntimeService::shutdown()` 已统一销毁 `DmFontManager`）；`Main.cpp` 与 `UIDlgOptionsDrawing.cpp` 移除未用头文件；清理 `YiCAD/CMakeLists.txt`、`DmTextLayout.h`、`DmTextLayoutEngine.h`、`UIFontBox.{h,cpp}`（删除注释掉的 `*DMFONTLIST` 旧 `init()`）、`MTextEditCmd.h`、`MTextEditDocument.h` 的陈旧注释；3. **更新测试**：`test_geometry_spatial_query.cpp` 移除未用 `DmFontList.h`；`RenderHarness.cpp` 切至 `DmFontManager::requestFontByFile()` 并在 `SetUp`/`TearDown` 同步失效 `AppRuntimeService`/`DmFontManager` 字体缓存；`test_graphics_text.cpp` 移除旧 `DmChar`/`DmCharTemplate` 2 项遗留测试与旧头文件，保留并升级 4 项 `GiTextTest`（新增 `DmGlyph`/`DmGlyphMetrics`/`GiGlyphOutline`/`DmLayoutDecoration` 非多态值类型静态断言及旋转带下划线单行文字克隆与零 `DmSolid` 炸开断言）；4. **刷新翻译**：运行 `update_translations`（仅保留 `YiCAD/ts/YiCAD_zh_cn.ts` 与 `YiCAD/src/extensions/text/ts/text_zh_cn.ts`，还原其余 11 个无关扩展 `.ts` 变动），删除 `YiCAD_zh_cn.ts` 中已废弃的 13 条 `DmFontList.cpp` 词条，并在 `text_zh_cn.ts` 补齐 `UIDlgTextStyle.cpp` 的 4 条新译文（`Bold Italic`/`Bold`/`Italic`/`Regular`，安装后 `0 unfinished`）；5. **补充 `doc/BASELINE.md` 第 9 节**：在 `test_baseline_runtime.cpp` 新增 `BaselineRuntimeTest.大段中文图纸运行期数据`（仅 `YICAD_BENCHMARK_DIR` 设置时运行，CI 默认跳过），完成 RTX 3070 Ti 双后端实测并写入 500k 基准表与 2,500 不同汉字专项表（500k `document.open` **6,783 / 6,747 ms**、首帧 `render.regen` **1,618 / 1,682 ms**、稳态 GPU **0.08 / 0.13 ms**、平移 GPU **3.32 / 3.15 ms**；2,500 不同汉字首帧 **22.38 / 27.32 ms**、平移 GPU **0.72 / 0.66 ms**、`GsGlyphCache` 2,500 字形、5 空间分块共发出 **5 条** `GsClass::Glyph` `RhiDrawIndirectArgs`，较重构前 2,500+ 降低约 **500×**）。**实际偏差说明**：(a) S4 与 S5 已完成 `text_shx.png`/`text_truetype.png` 预期基线刷新，S6 未改任何像素行为，14 张渲染基线零改动且 GL/Vulkan 双后端全部通过；(b) `BaselineRuntimeTest.大段中文图纸运行期数据` 中 25 个 `DmMText`（共 2,500 汉字）的 GI 流总字节数超过 64 KB `kCellBudget`，四叉树自动拆成 5 个分块（D8 尾绘下 `drawList.chunks.size() == 10`：5 不透明 + 5 `Glyph`），每个含字形分块严格只发 1 条 `GsClass::Glyph` 间接命令（5 条 `Glyph` + 5 条 `Segment` = 10 条），断言相应写为 `EXPECT_LE(glyphCmds.size(), maxExpectedCmds)`；(c) 实机运行 `BaselineRuntimeTest` 复验使用 GL 后端并已通过（`exit=0`）；(d) 第 7.2 节实机 GUI 人工走查项保持 `[ ]` 留待用户人工确认；(e) 继续沿用 CLion 自带 CMake/CTest 4.1 构建与测试。 | `python tools/check_layering.py` 通过；全仓遗留符号 `git grep` **零命中**（exit=1）；`git diff --stat -- tests/render/baseline/` 为空；CMake 4.1 `build/Release` 构建与 `cmake --install` 零错误（`gs_glyph.{vert,frag}.{spv,glsl}`、`YiCAD_zh_cn.qm`、`text_zh_cn.qm` 均已安装且 `0 unfinished`）；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下全量 **8/8 CTest 100% 通过**（`test_math` 0.39s、`test_geometry` 0.48s、`test_graphics` 0.49s、`test_persistence` 0.78s、`test_interaction` 3.25s、`test_render` 139.67s、`test_render_vulkan` 111.59s、`shader_toolchain` 2.25s；总耗时 258.91s）；`LastTest.log` 零非预期 GS/Undo/GL/Vulkan 校验告警或泄漏。 |
