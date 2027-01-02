# YiCAD Model 层（`Dm*`）架构重构与 AI 分步实施计划

本文档给出 YiCAD `YiCAD/src/base/` 与 `YiCAD/src/model/` 层对象模型、几何内核、符号表、多布局地基与序列化协议的完整架构重构方案，并拆分为 **14 个相互独立、可自包含交接的 AI 会话实施步骤（S0–S12B）**。

> 本方案于 2027-01-01 经架构评审定稿，文中行号、文件清单与影响面实测数据基于提交 **`787655d`**。
> **状态**：已验收完成（2027-01-02，S0–S12B 全部 14 个会话实施完成，第 7.1 节自动化测试与第 7.2 节安装版人工终局走查全部通过；走查发现的线性标注预览与射线/构造线可见性问题已随 `39c3e55`、`4c113ff` 修复并回归通过）。

---

### 给后续 AI 会话的阅读指引

**注意：每个新 AI 会话都不会拥有前序讨论的上下文。** 如果你是在一个全新会话中接手本方案的某一个步骤（例如 `S3`），请在动手修改任何代码之前，**严格按以下顺序完成自检与阅读**：

1. **必读章节**：完整阅读本文档的：
   - **第 2 节**（现状与根因诊断，含真实 Bug 与影响面实测数据）
   - **第 3 节**（已定稿设计决策 **D1–D12，切勿推翻、折中或向用户反问**）
   - **第 4 节**（目标架构与精确 C++23 接口契约）
   - **第 5 节**（易踩坑清单与核心不变量）
   - **第 8 节**（前置会话的实施记录、提交哈希、实际偏差与新增符号名）
   - **第 6 节**中你要执行的**目标步骤条目**（核对前置依赖是否已在进度总览中打勾）
2. **必读仓库规范**：遵守仓库根目录 `AGENTS.md` 中的所有工程规范：
   - 4 空格缩进、独立行花括号、UTF-8 编码、新增/修改注释使用**中文 Doxygen 风格**（`/// @brief ...`）。
   - 严格遵循命名约定：`Dm*`、`Ge*`、`IGi*`/`Gi*`、`Gs*`、`Rhi*`、`UI*`。
   - **禁止全仓头文件重名**；每次收尾必须跑 `python tools/check_layering.py`。
   - `YiCAD.exe` 依赖 `cmake --install` 拷贝的 shaders、`keyconfig.xml`、翻译 `.qm` 与 DLL；**构建后必须 install 再运行**。
   - 翻译字符串若有新增/变更，须在收尾或按提示刷新 `.ts`。
3. **严格遵守步骤边界**：每个会话只完成当前指定步骤（如 `S1`），严禁违反该步骤的**「本会话禁区」**顺手跨步骤重构。若实施中遇到超出本步骤设计范围的新发现或前置偏差，先在当前步骤内做最小安全修复并在第 8 节详细记录。
4. **交接义务**：步骤验收通过并提交后，必须在本文档 **第 6 节进度总览** 将对应项标记 `[x]`，并在 **第 8 节实施记录表** 追加一行（写明日期、提交、完成情况、**实际偏离方案处与新引入/重命名的关键文件名或符号**、完整验证结果），以便下一个零上下文的 AI 会话无缝接棒。

#### 新 AI 会话启动提示词模板（可直接复制使用）

```text
请严格按照 doc/MODEL_ARCHITECTURE_REFACTOR_PLAN.md 执行步骤 <填入编号，如 S0 / S1 / S2>。

开始前请先阅读：
1. 仓库根目录 AGENTS.md
2. doc/MODEL_ARCHITECTURE_REFACTOR_PLAN.md 的第 2、3、4、5、8 节，以及第 6 节的步骤 <编号>

要求：
- 严格遵循第 3 节已定稿决策 D1-D12，不要推翻或重新询问已定稿的兼容策略与架构选型。
- 严格遵守步骤 <编号> 的"本会话禁区"，不要擅自跨步骤扩大修改范围。
- 实施完成后运行第 7.1 节的全部验证命令（分层检查、Release 构建与安装、带 YICAD_GS_VERIFY=1 与 YICAD_UNDO_VERIFY=1 的全量 ctest）。
- 所有验证通过后，勾选 doc/MODEL_ARCHITECTURE_REFACTOR_PLAN.md 第 6 节进度总览对应项，并在第 8 节追加完整的实施记录与实际偏差说明（供下一个全新 AI 会话接手）。
```

---

## 1. 重构目标与主流工业 CAD 架构参考

### 1.1 为什么要重构

YiCAD 在此前的架构演进中，**外围基础设施已经对齐现代 AutoCAD / ODA 工业范式**：
- 渲染层完成了 GI（`IGiDrawable::worldDraw()`）→ GS（`GsModel`/`GsView`）→ RHI（OpenGL 4.3 / Vulkan 1.3）管线重构；
- 历史层完成了纯 C++ `DmUndoManager` + `IDmMemento` + `IDmObjectTable` + 作用域式块编辑重构（见 [UNDO_REFACTOR_PLAN.md](file:///e:/dev/YiCAD-github/YiCAD/doc/UNDO_REFACTOR_PLAN.md)）；
- 扩展层完成了 `IExtensionContext` + `DmCustomEntity` + `DmProxyEntity` + `DmProxyFlags` 体系。

但核心数据层 `YiCAD/src/base/` 与 `YiCAD/src/model/` 仍混杂着三套不同时代、不同范式的设计残留：
1. **LibreCAD / QCAD 的 `RS_*` 遗产**：`DmFlags` 万类基类、`DmAtomicEntity`、`DmEntityContainer : DmEntity`、`isContainer()`、`DmEntity::parent`、`DmVector::valid`。
2. **FreeCAD 的 `Base::Persistence` 遗产**：`MetaType -> Persistence -> DmFlags` 强制根继承、`saveXML`/`restoreXML`/`getMemSize`/`bool isBase64`、以及 28 个私有继承 `Persistence` 的 `Meta*Container`。
3. **近期对齐 AutoCAD / ODA 的新机制**：`DmObject`、`IDmObjectTable`、`DmLineTypeTable` 保留记录、`IGiDrawable`、`DmCustomEntity`。

同时，YiCAD 未来明确有 **3D 建模** 与 **多布局图纸空间（Paper Space / Layouts / Viewports）** 规划，且开发期**无需兼容历史 `.ycd` 文件与旧插件 C ABI v4**。本次重构以**架构合理性为第一优先，不为复杂度妥协**，一次性将 `base/` + `model/` 重塑为纯粹、正交、可直通 3D 与多布局的工业级 CAD 内核。

### 1.2 主流 CAD 架构横向对比

| 体系 | 核心继承链 | 几何与序列化分离 | 对 YiCAD 的结论 |
|---|---|---|---|
| **AutoCAD ObjectARX（`AcRx`/`AcDb`/`AcGe`）与 ODA（`OdRx`/`OdDb`/`OdGe`）** | `RxObject -> DbObject -> (SymbolTable \| SymbolTableRecord \| Dictionary \| Entity -> Curve)` | **彻底分离**：`AcGe*` 纯 3D 数学库无虚表；`AcCmColor` 纯值类型；`AcDbHandle`（64 位持久句柄）+ `AcDbObjectId`（8B 运行时 Stub 句柄）；`AcDbDwgFiler` 外部注入序列化流；`*Model_Space`/`*Paper_Space` 同为 `BlockTableRecord`，布局挂在 NOD（命名字典）下 | **唯一目标蓝本**，与 YiCAD 现有 GI/GS/Table/CustomEntity/Undo 高度同源 |
| **FreeCAD** | `BaseClass -> Persistence -> PropertyContainer -> DocumentObject -> Feature` | 面向参数化特征建模，数据由反射 `Property*` 驱动 | YiCAD 仅搬了 `Persistence` 壳子却没有 `PropertyContainer`，导致 `saveXML`/`isBase64` 沦为死负担，**应移除** |
| **LibreCAD / QCAD** | `RS_Flags -> RS_Undoable -> RS_Entity -> (RS_AtomicEntity \| RS_EntityContainer)` | 面向早期轻量 2D 绘图，靠容器嵌套替代块/表结构，用 `RS_Vector::valid` 传递空值 | 已完成历史使命，所有复合实体已脱离容器，**应彻底拆除** |

---

## 2. 现状与根因诊断（基于提交 `787655d` 实测）

### 2.1 全仓影响面实测

扫描目录：`YiCAD/src/`、`plugins/`、`tests/` 下全部 `.h`/`.cpp`：

| 关键字 / 符号 | 命中文件数 | 说明 |
|---|---:|---|
| `DmFlags` | 12 | 继承源头少但牵连 `DmDocument`/`Preview`/`DmColor`/`DmPen`/`DmObject` |
| `DmAtomicEntity` | 30 | 仅 6 个业务/算法文件真正依赖其专属接口 |
| `DmEntityContainer` | 105 | 无任何业务子类，广泛用作临时容器与预览容器 |
| `Persistence` | 53 | 含 28 个 `Meta*Container` 私有继承与 `Writer`/`Reader` |
| `DmId` | 74 | 当前为 36B 堆分配 UUID 字符串 |
| `DmVector` | 384 | 带 `bool valid` 隐患的 2D/3D 混合向量，留到 S12A/S12B 收口 |
| `DmColor` | 89 | 当前多态化，含 vptr + `isBase64` + `flags` |
| `DmPen` | 78 | 当前继承 `DmFlags` 又内嵌 `DmColor`（双 vptr） |
| `EntityData` | 59 | 带虚析构与独立 `EEntityType` 的旧 DTO 基类 |
| `DmEntityHelper` | 6 | 手写字符串到 `new Dm*()` 工厂 |
| `DmSystem` | 38 | 混杂 `QTranslator`、DirectWrite 字体扫描与路径服务的宿主单例 |
| `getSubEntities` | 72 | 裸指针链表，与 `worldDraw()`/`DmGiExplode` 重叠 |
| `getParent` / `setParent` | 20 / 30 | 历史父指针，被 `MTextEditCmd` 强转依赖 |
| `isContainer` | 41 | 除 `DmEntityContainer` 外全返回 `false` |
| `DM::EntityType` | 114 | 39 项闭合枚举，混杂内部辅助与覆盖图元 |
| `EEntityType` | 30 | 与 `DM::EntityType` 平行的另一套 39 项枚举 |
| `DmLineTypeTable::Continuous` | 29 | 游离于文档之外的全局静态裸指针 |

- 插件目录（2 个）：`plugins/demo_plugin`、`plugins/dxf_plugin`。
- 内置扩展目录（13 个）：`ai`、`block`、`dim`、`draw`、`edit`、`file`、`hatch`、`layer`、`measure`、`modify`、`options`、`text`、`view`。

### 2.2 八大结构缺陷与已发现的真实 Bug

1. **`DmFlags` 将位标志工具误作万类基类**
   - [Datamodel.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/base/core/Datamodel.h#L51-L65) 定义的 11 个标志位中，`FlagUndone`、`FlagFrozen`、`FlagDefFrozen`、`FlagLocked`、`FlagClosed` 共 **5 位全库 0 引用**。
   - 剩余 6 位按类完全正交，无任何跨类共享需求：`FlagByLayer`（24 处）/`FlagByBlock`（35 处）**仅 `DmColor` 使用**；`FlagInvalid`（25 处）**仅 `DmPen` 使用**；`FlagVisible`（6 处）/`FlagProcessed`（3 处）/`FlagTemp`（仅 [DmHatch.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/entity/DmHatch.cpp#L297) 写 1 处 + [DmEntityContainer.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/entity/DmEntityContainer.cpp#L100) 读 1 处）**仅 `DmEntity` 使用**。
   - [DmDocument.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/document/DmDocument.h#L73) 与 [Preview.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/application/Preview.h#L33) 均继承 `DmFlags`，全文件 0 处使用任何标志位或 `Persistence` 接口。
   - `DmLayer`/`DmLineType`/`DmTextStyle`/`DmDimensionStyle`/`DmBlock` 均不依赖 `DmFlags`（仅 [DmBlock.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/entity/DmBlock.cpp#L122) 机械复制了未使用的 `flags`）。
   - [DmColor.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/property/DmColor.h#L33) 为值类型却继承 `DmFlags -> Persistence -> MetaType`（约 32–40B，本应 8B），且 [DmColor.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/property/DmColor.h#L224) 的 `static const DmColor indexColors[256]` 导致每个包含该头文件的编译单元在进程启动时静态构造 256 个多态对象。
   - [DmPen.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/property/DmPen.h#L36) 既继承 `DmFlags` 又内嵌 `DmColor`，**单个 `DmPen` 含双 vptr、双 `isBase64`、双 `flags`**；且 [DmPen::operator==](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/property/DmPen.h#L99-L102) 漏比 `FlagInvalid`，迫使 [DmChar.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/entity/text/DmChar.cpp#L857) 手动补丁比较。
   - [GsModel.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/render/gs/GsModel.cpp#L1193) 直接读写 `!e->getFlag(DM::FlagVisible)`；[UIColorBox.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/ui/UIColorBox.cpp#L192-L205) 调用 `resetFlags()`。

2. **`DmAtomicEntity` 历史前提消失 + 2 个真实代码缺陷**
   - 复合实体（`DmPolyline`/`DmSpline`/`DmHatch`/`DmBlockReference`/`DmDimension`/`DmLeader`/`DmText`/`DmMText`）早已脱离 `DmEntityContainer` 直接继承 `DmEntity` 且 `isContainer() == false`。
   - [DmAtomicEntity.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/entity/DmAtomicEntity.h#L32-L69) 将曲线与非曲线（`DmPoint`/`DmSolid`/`DmImage`）混在一起，却把 `DmPolyline`/`DmSpline` 排除在外；仅多出 6 个虚函数，仅 6 个文件使用（`DrawArcTangentialCommand`、`DrawCircleTan2Command`、`DrawCircleTan3Command`、`ModifyBevelCommand`、`ModifyRoundCommand`、`Quadratic`）。
   - **真实 UB**：[DrawArcTangentialCommand.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/extensions/draw/commands/DrawArcTangentialCommand.cpp#L120-L125) 允许选中 `DmPolyline`，以 `!entity->isContainer()` 为守卫直接执行 `static_cast<DmAtomicEntity*>(entity)`（跨分支非法向下转型）。
   - **真实序列化隐患**：[DmAtomicEntity.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/entity/DmAtomicEntity.cpp#L112-L125) 的双参 `restoreStream(reader, revs)` 在 `revId <= fileRev` 的 `else` 分支完全为空，未调 `restoreStream(reader)`。

3. **`Persistence` 继承错位 + 真实 `TYPESYSTEM` 错配 Bug + 存盘双轨分裂**
   - [Persistence.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/base/core/Persistence.h#L36-L91) 的 `getMemSize()`/`saveXML()`/`restoreXML()` 在全部 `Dm*` 类从未重写（基类 `assert(0)`）；`bool isBase64 = true` 污染每个实体/颜色/画笔实例。
   - `model/io/meta/` 下 28 个 `Meta*Container` 全部**私有继承** `: Persistence`，仅为了把 `this` 传给 [Writer::addFile](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/base/core/Writer.h#L69) / [XMLReader::addFile](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/base/core/Reader.h#L139) 并复用 `encode`/`decode`。
   - `DmLayer`/`DmLineType`/`DmColor` 的 `saveStream` 从未被 `.ycd` 读写路径调用。
   - **真实 `TYPESYSTEM` Bug**：
     - `DmDimLinear`（[DmDimLinear.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/entity/dimension/DmDimLinear.cpp#L40)）、`DmDimAligned`、`DmDimAngular`、`DmDimRadial`、`DmDimDiametric` 在 C++ 中继承自 `DmDimension`，却全部注册为 `TYPESYSTEM_SOURCE(..., DmEntity, 0)`。
     - `DmAttribute`（[DmAttribute.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/entity/text/DmAttribute.cpp#L30)）、`DmAttributeDefinition` 继承自 `DmText`，却全部注册为 `TYPESYSTEM_SOURCE(..., DmEntity, 0)`。
     - 导致 `isDerivedFrom(DmDimension::getClassTypeId())` / `DmText` 返回 `false`，且 `getRevId()` 漏掉中间基类版本号。
   - [FilterOcdIO.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/io/FilterOcdIO.h#L112-L143) 与 [FilterOcdIO.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/io/FilterOcdIO.cpp#L728) 存在模型空间 24 个 `.bin` vs 块内单流双轨分裂、把 C++ 类继承链名暴露进 XML `<level>`，且强依赖读写顺序一致。

4. **4 套并行 RTTI / 类型系统**：`MetaType`、`DM::EntityType`（39 项）、`EEntityType`（39 项）、`DmEntityHelper` 手写映射工厂。
5. **堆分配 UUID 字符串 `DmId` 与裸指针跨表引用**：[DmId.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/document/DmId.h#L56) 用 `std::string` 存 UUID（[DmObject.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/document/DmObject.h#L59) 已记录全选几十万实体复制 ID 耗时上百毫秒）；跨表引用用裸指针，导致 [DmMemento.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/history/DmMemento.h#L57-L69) 不得不发明 `DmObjectRef<T>`；且 [DmLineTypeTable.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/table/DmLineTypeTable.h#L123) 残留游离静态全局 `Continuous`/`DashLine`。
6. **`DmEntityContainer`、`parent`、`getSubEntities()` 与伪实体**：`DmEntityContainer` 无业务子类仍继承 `DmEntity`；[DmEntity.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/model/entity/DmEntity.h) 留有 `parent`、`class GuiDocumentView;`（行 47）、`updateEnabled`（行 311）、遮蔽基类的 `getId()`（行 97）与 `m_varList`（行 315）；`DmChar`/`DmCharTemplate`/`DmMTextLine`/`DmMTextParagraph` 强转依赖 `getParent()->getParent()`（[MTextEditCmd.cpp](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/extensions/text/editor/MTextEditCmd.cpp#L153) 与行 585）；`DmOverlay*`、`DmConstructionLine`、`DmLineStrip`、`DmTriangle` 混入实体体系。
7. **符号表重复与空间分裂**：5 张符号表重复实现 `map`/`vector`/增删改查/激活项逻辑；`DmDocument::m_entityTable` 独立于 `DmBlockTable`，缺乏 `*Model_Space`/`*Paper_Space` 统一建模与 `DmDictionary`/`DmLayout`。
8. **几何与数据库耦合、宿主服务错位**：`DmVector` 带 `bool valid` 语义污染；`EntityData` 与 `Dm*Data` 分裂；`DmEntity` 4 个变换纯虚函数迫使 `DmCustomEntity::transformBy` 做 SVD 矩阵拆解；`DmSystem`（`QTranslator`/DirectWrite/路径扫描）错放于 `model/document/`。

---

## 3. 已定稿设计决策（D1–D12，Locked-In Decisions）

以下 12 项决策均已与项目维护者明确确认。**后续所有 AI 会话必须严格执行，不得推翻、折中或向用户重复确认。**

| 编号 | 决策主题 | 已定稿方案 | 约束与影响 |
|---|---|---|---|
| **D1** | 旧版 `.ycd` 兼容性 | **不需要兼容** | 直接设计全新的 `OcdBinaryFiler` 自描述封包格式，不保留旧 `DmFlags` 占位字节或旧 XML `<level>` 兼容逻辑。 |
| **D2** | 插件 C ABI 兼容性 | **不需要兼容** | 允许将插件 C ABI 从 v4 演进为 **v5**，同步升级 `shell/plugin_runtime/`、`plugins/dxf_plugin/`、`plugins/demo_plugin/`。 |
| **D3** | `DmFlags` 与值类型 | **彻底删除 `DmFlags`** | `DmColor`（8B `constexpr`）、`DmPen`（含 `m_valid`）改为无虚表纯值类型；`DmDocument`、`Preview` 零基类；`DmEntity` 改用显式 `bool m_visible`、`bool m_processed`。 |
| **D4** | `DmAtomicEntity` 去向 | **方案 B：删除并引入 `DmCurve`** | 对齐 AutoCAD `AcDbCurve`，建立参数化 3D 曲线基类 `DmCurve : public DmEntity`；`DmLine`/`DmArc`/`DmCircle`/`DmEllipse`/`DmRay`/`DmXline`/`DmPolyline`/`DmSpline` 归位 `DmCurve`；`DmPoint`/`DmSolid`/`DmImage` 等直接继承 `DmEntity`。 |
| **D5** | 对象标识与跨表引用 | **方案 C：AutoCAD 双层 ID** | 8B 持久 `DmHandle`（`uint64_t`，文档内单调递增，`0` 为空）+ 文档稳定池 `DmHandleTable`（`std::deque<DmObjectStub>`）+ 8B 运行时 `DmObjectId`（`DmObjectStub*`）+ 编译期强类型 `DmTypedId<T>`；跨表引用全面切至 `DmTypedId<T>`，消灭静态全局 `DmLineTypeTable::Continuous`/`DashLine`。 |
| **D6** | `Persistence` 治理深度 | **深度 B：彻底引入 `IDmFiler`** | 彻底删除 `Persistence`、28 个 `Meta*Container` 与 `DmEntityHelper`；抽象 `IDmFiler`（含 4 种对象引用 ID 语义），全部 `DmObject` 统一实现 `filerOut(IDmFiler&) const` / `filerIn(IDmFiler&)`；配套 `OcdBinaryFiler` 与 `DmReferenceFiler`。 |
| **D7** | 3D 几何内核与变换模型 | **建立 3D `Ge*` 纯数学库 + 统一 `transformBy`** | `GePoint3d`/`GeVector3d`/`GeMatrix3d`/`GeBox3d`/`GePlane` 与纯数学曲线（无虚表、告别 `DmVector::valid`）；平面实体内置 OCS `normal`（默认 `+Z`）；`DmEntity` 唯一核心变换虚函数为 `virtual bool transformBy(const GeMatrix3d&) = 0`。 |
| **D8** | 符号表与多布局图纸空间 | **泛型表 + 统一空间块 + NOD/Layout** | 引入 `DmSymbolTableRecord : public DmObject` 与 `DmSymbolTable<TRecord>`；`*Model_Space` 与 `*Paper_Space` 统一建模为 `DmBlockTable` 内置保留 `DmBlock`；引入 `DmDictionary : public DmObject`（文档根字典 NOD，含 `"ACAD_LAYOUT"` 子字典）与 `DmLayout : public DmObject`，为未来 `DmViewport` 预留完整结构。 |
| **D9** | XData（扩展属性）归属 | **上移至 `DmObject`** | 图层、线型、样式、块定义、字典、布局与实体均支持统一 XData 存取与 Filer 读写。 |
| **D10** | 容器与子实体机制 | **拆分 `DmEntityContainer` + `explode()`** | `DmEntityContainer` 脱离 `DmEntity` 改为独立组合容器 `DmEntityGroup`（仅实现 `IGiDrawable`）；删除 `DmEntity::parent`、`isContainer()`、`updateEnabled`；用 `explode(std::vector<std::unique_ptr<DmEntity>>&)` 取代 `getSubEntities()` 裸指针链表。 |
| **D11** | 伪实体清理 | **全面降格或删除** | `DmChar`/`DmCharTemplate`/`DmMTextLine`/`DmMTextParagraph` 改为纯布局数据结构；删除 `DmOverlay*`（统一走 `GuiOverlayPrimitive.h`）；合并 `DmConstructionLine` 至 `DmXline`；`DmLineStrip`/`DmTriangle` 降格为内部几何辅助。 |
| **D12** | 类型系统与分层边界净化 | **单一 `MetaType` + 剥离 `DmSystem`** | `MetaType` 作为唯一权威 RTTI（O(1) DFS 区间判定）与工厂；退役 `EEntityType`/`EntityData`/`DM::EntityType`；`DmSystem` 的翻译/路径/字体扫描服务迁出 `model/`，`model/` 仅留纯 C++ 类型初始化。 |

---

## 4. 目标架构详细设计与核心接口契约

### 4.1 总体目标继承图

```mermaid
classDiagram
    class MetaType["MetaType (唯一权威RTTI + O(1)判定 + 反射工厂)"]
    class DmObject["DmObject (DmObjectId / ownerTable / isErased / revision / XData / Memento / Filer)"]
    class DmDictionary["DmDictionary (NOD与子字典: QString -> DmObjectId)"]
    class DmLayout["DmLayout (关联空间块 + 打印/排序元数据)"]
    class DmSymbolTableRecord["DmSymbolTableRecord (统一 name / isReserved)"]
    class SymRecords["DmLayer / DmLineType / DmTextStyle / DmDimensionStyle"]
    class DmBlock["DmBlock (+IGiDrawable, Normal / ModelSpace / PaperSpace)"]
    class DmEntity["DmEntity (+IGiDrawable, 属性 / GeBox3d / transformBy / explode)"]
    class DmCurve["DmCurve (3D参数曲线抽象)"]
    class CurveSubs["DmLine / DmArc / DmCircle / DmEllipse / DmRay / DmXline / DmPolyline / DmSpline"]
    class NonCurveSubs["DmPoint / DmSolid / DmImage / DmHatch / DmBlockReference / DmText / DmMText / DmDimension / DmLeader / DmRegion / DmCustomEntity"]

    class ValueTypes["纯值类型 (零虚表 / 零Persistence)"] {
        +DmHandle : uint64_t (8B)
        +DmObjectId : DmObjectStub* (8B)
        +DmColor : DmColorMethod + uint8 rgba (8B constexpr)
        +DmPen : DmColor + LineWidth + DmTypedId + bool valid
        +GePoint3d / GeVector3d / GeMatrix3d / GeBox3d / GePlane
    }
    class Infra["独立聚合 / 容器 / 协议 (不继承DmObject)"] {
        +DmDocument : 数据库聚合根
        +DmHandleTable : 稳定Stub池
        +DmSymbolTable~T~ : 泛型符号表
        +EntityTable : 实体表 + R树空间索引
        +DmEntityGroup : 临时组合容器 (+IGiDrawable)
        +IDmFiler : OcdBinaryFiler / DmReferenceFiler
    }

    MetaType <|-- DmObject
    DmObject <|-- DmDictionary
    DmObject <|-- DmLayout
    DmObject <|-- DmSymbolTableRecord
    DmSymbolTableRecord <|-- SymRecords
    DmSymbolTableRecord <|-- DmBlock
    DmObject <|-- DmEntity
    DmEntity <|-- DmCurve
    DmCurve <|-- CurveSubs
    DmEntity <|-- NonCurveSubs
```

### 4.2 唯一权威 RTTI：`MetaType` 契约（S0 修复父类 + S12B 优化）

- 所有 `DmObject` 派生类必须用 `TYPESYSTEM_HEADER()` 与 `TYPESYSTEM_SOURCE` / `TYPESYSTEM_SOURCE_NAMED` / `TYPESYSTEM_SOURCE_ABSTRACT` 正确登记**直接 C++ 父类**。
- S12B 阶段为 `Type` 增加 DFS 区间 `[dfsIn, dfsOut]`（初始化结束后一次性计算或随动态扩展注册重建）：
  - `isDerivedFrom(base)` 由沿父链向上循环升级为 O(1) 整数区间比较：`dfsIn >= base.dfsIn && dfsOut <= base.dfsOut`。
- `Type::createInstanceByName(name)` 成为内置对象与扩展自定义对象的**唯一实例工厂**（取代 `DmEntityHelper`）。

### 4.3 AutoCAD 双层 ID 体系完整契约（S2 核心）

```cpp
// YiCAD/src/model/document/DmHandle.h
#pragma once
#include <compare>
#include <cstdint>
#include <functional>

/// @brief 文档内单调递增的持久句柄（对齐 AutoCAD AcDbHandle，0 表示空句柄）
struct DmHandle
{
    std::uint64_t value = 0;

    constexpr bool isNull() const noexcept { return value == 0; }
    constexpr auto operator<=>(const DmHandle&) const noexcept = default;
    constexpr bool operator==(const DmHandle&) const noexcept = default;
};

namespace std
{
template <>
struct hash<DmHandle>
{
    std::size_t operator()(DmHandle h) const noexcept
    {
        return std::hash<std::uint64_t>{}(h.value);
    }
};
} // namespace std
```

```cpp
// YiCAD/src/model/document/DmObjectId.h
#pragma once
#include <cstddef>
#include <functional>
#include <type_traits>
#include "DmHandle.h"

class DmDocument;
class DmObject;

/// @brief 文档句柄池中的稳定桩节点；Undo GC 销毁对象时仅将 object 置空，Stub 本身随文档释放
struct DmObjectStub
{
    DmDocument* document = nullptr;
    DmHandle    handle{};
    DmObject*   object = nullptr;
};

/// @brief 8 字节运行时对象标识（对齐 AutoCAD AcDbObjectId，O(1) 无锁只读解引用）
class DmObjectId
{
public:
    constexpr DmObjectId() noexcept = default;
    constexpr explicit DmObjectId(DmObjectStub* stub) noexcept : m_stub(stub) {}

    bool isNull() const noexcept { return m_stub == nullptr; }
    bool isValid() const noexcept { return m_stub != nullptr && m_stub->object != nullptr; }
    bool isErased() const noexcept; ///< 实现在 .cpp：!isValid() || m_stub->object->isErased()

    DmHandle    handle()   const noexcept { return m_stub ? m_stub->handle : DmHandle{}; }
    DmDocument* document() const noexcept { return m_stub ? m_stub->document : nullptr; }

    /// @brief 解析未删除的活对象；严格纯只读，可被 GsModel 工作线程并发安全调用
    template <typename T = DmObject>
    T* resolve() const;

    /// @brief 解析对象（包含已逻辑删除但尚未物理 GC 的对象，供 Undo/审计路径使用）
    template <typename T = DmObject>
    T* resolveIncludingErased() const;

    constexpr bool operator==(const DmObjectId&) const noexcept = default;
    constexpr auto operator<=>(const DmObjectId&) const noexcept = default;

    std::size_t hash() const noexcept
    {
        return std::hash<const DmObjectStub*>{}(m_stub);
    }

private:
    DmObjectStub* m_stub = nullptr;
};

/// @brief 编译期强类型对象 ID（防止把 DmBlock 的 ID 误传给图层引用）
template <typename T>
class DmTypedId
{
public:
    constexpr DmTypedId() noexcept = default;
    constexpr explicit DmTypedId(DmObjectId id) noexcept : m_id(id) {}

    constexpr DmObjectId untyped() const noexcept { return m_id; }
    bool isNull() const noexcept { return m_id.isNull(); }
    bool isValid() const noexcept { return m_id.isValid(); }
    DmHandle handle() const noexcept { return m_id.handle(); }

    T* get() const { return m_id.resolve<T>(); }
    T* getIncludingErased() const { return m_id.resolveIncludingErased<T>(); }

    constexpr bool operator==(const DmTypedId&) const noexcept = default;
    constexpr auto operator<=>(const DmTypedId&) const noexcept = default;

private:
    DmObjectId m_id;
};
```

`DmHandleTable`（取代 `DmIdManager`）核心接口：
- `std::deque<DmObjectStub> m_pool;` — 扩容绝不使已有 `DmObjectStub*` 地址失效。
- `std::unordered_map<std::uint64_t, DmObjectStub*> m_byHandle;`
- `std::uint64_t m_nextHandle = 1;`
- `DmObjectId bindNew(DmDocument* doc, DmObject* obj)` — 分配新句柄并绑定 `obj->setObjectId(id)`。
- `DmObjectId getOrCreateStub(DmDocument* doc, DmHandle handle)` — **Filer 读盘前向引用核心**：目标对象尚未加载时先建空 Stub 返回稳定 `DmObjectId`；目标加载调 `bindHandle()` 后全图引用自动生效，无需二次修复遍历。
- `DmObjectId bindHandle(DmDocument* doc, DmHandle handle, DmObject* obj)` — 绑定已有句柄并推进 `m_nextHandle = std::max(m_nextHandle, handle.value + 1)`。
- `void detachDestroyed(DmObjectId id)` — Undo GC 物理 `delete` 对象前清零 `stub->object = nullptr`。

### 4.4 纯值类型契约：`DmColor` 与 `DmPen`（S1 + S3）

```cpp
enum class DmColorMethod : std::uint8_t
{
    Rgb = 0,
    ByLayer = 1,
    ByBlock = 2,
};

/// @brief 8 字节纯值颜色类型：无基类、无虚表、trivial copyable、constexpr
class DmColor
{
public:
    constexpr DmColor() noexcept = default;
    constexpr DmColor(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) noexcept
        : m_r(r), m_g(g), m_b(b), m_a(a), m_method(DmColorMethod::Rgb) {}

    static constexpr DmColor byLayer() noexcept { return DmColor(DmColorMethod::ByLayer); }
    static constexpr DmColor byBlock() noexcept { return DmColor(DmColorMethod::ByBlock); }
    static constexpr DmColor fromRgb(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) noexcept
    {
        return DmColor(r, g, b, a);
    }

    constexpr DmColorMethod method() const noexcept { return m_method; }
    constexpr bool isByLayer() const noexcept { return m_method == DmColorMethod::ByLayer; }
    constexpr bool isByBlock() const noexcept { return m_method == DmColorMethod::ByBlock; }
    constexpr bool isRgb() const noexcept { return m_method == DmColorMethod::Rgb; }
    constexpr std::uint8_t red() const noexcept { return m_r; }
    constexpr std::uint8_t green() const noexcept { return m_g; }
    constexpr std::uint8_t blue() const noexcept { return m_b; }
    constexpr std::uint8_t alpha() const noexcept { return m_a; }
    constexpr bool operator==(const DmColor&) const noexcept = default;

private:
    constexpr explicit DmColor(DmColorMethod m) noexcept : m_method(m) {}
    std::uint8_t  m_r = 0;
    std::uint8_t  m_g = 0;
    std::uint8_t  m_b = 0;
    std::uint8_t  m_a = 255;
    DmColorMethod m_method = DmColorMethod::Rgb;
};

static_assert(!std::is_polymorphic_v<DmColor>);
static_assert(sizeof(DmColor) <= 8);
```

- `DM::indexColors[256]` 改为 `inline constexpr DmColor indexColors[256]`。
- `DmPen`（S1 阶段保留 `DmLineType* lineType`，S3 阶段切换为 `DmTypedId<DmLineType> lineTypeId`）：
  - 无基类、无虚析构，显式成员 `bool m_valid = true;`。
  - 静态工厂 `static DmPen invalid()`，`bool isValid() const noexcept { return m_valid; }`。
  - `operator==` **必须**比较 `m_valid`、`width`、`color`、`lineType`/`lineTypeId`。

### 4.5 3D 纯数学几何内核 `Ge*` 与 OCS 约定（S4 + S5）

目录：`YiCAD/src/base/geometry/ge/`（仍属 `YiCadBase` 目标库，`yicad_collect_sources` 须检查是否递归收集，必要时在 `YiCAD/CMakeLists.txt` 显式加入 `src/base/geometry/ge`）。

- **基础代数类型**（全部无虚表、trivial copyable、零 `bool valid`）：
  - `GePoint3d`（`x, y, z = 0.0`）、`GeVector3d`（`x, y, z = 0.0`，区分点与向量运算：`Point - Point = Vector`、`Point + Vector = Point`）
  - `GeMatrix3d`（4×4 行主序仿射/投影矩阵，提供 `translation`、`rotation(angle, axis, origin)`、`rotationZ`、`scaling`、`mirroring(plane/line)`、`worldToPlane(normal)`/`planeToWorld(normal)`）
  - `GeBox3d`（显式 `bool m_empty = true` 表达空包围盒，提供 `addPoint`、`merge`、`intersects`、`contains`、`transformBy`）
  - `GePlane`（`origin` + 单位 `normal`）
  - `GeTol`（统一几何容差：`equalPoint`、`equalVector`、`equalAngle`）
- **纯数学曲线值类型**：
  - `GeLineSeg3d`、`GeRay3d`、`GeLine3d`、`GeCircArc3d`、`GeCircle3d`、`GeEllipse3d`、`GePolyline2d`（含凸度与 OCS `normal`/`elevation`）、`GeNurbsCurve3d`、`GeTriangle3d`。
  - 所有几何算法（求交、距离、投影、切线、切圆、偏移、裁剪、面积）逐步以 `Ge*` 为输入输出，可选返回值用 `std::optional<GePoint3d>`。
- **实体 WCS vs OCS 归类表（对齐 AutoCAD DXF 组码 `210`）**：
  - **纯 3D WCS 实体**：`DmPoint`、`DmLine`、`DmRay`、`DmXline`、`DmSpline`。
  - **平面 OCS 实体（几何数据携带 `GeVector3d normal = GeVector3d::kZAxis` 与 `double elevation = 0.0`）**：`DmArc`、`DmCircle`、`DmEllipse`、`DmPolyline`、`DmHatch`、`DmText`、`DmMText`、`DmDimension`（及其全部子类）、`DmSolid`、`DmBlockReference`、`DmRegion`、`DmImage`。2D 阶段默认 `normal = (0, 0, 1)`、`elevation = 0.0`。

### 4.6 数据库对象、符号表与多布局体系（S3 + S7）

- **`DmObject : public MetaType`**
  - 核心成员：`DmObjectId m_objectId;`、`DmDocument* m_pDocument = nullptr;`、`IDmObjectTable* m_ownerTable = nullptr;`、`bool m_isErased = false;`、`std::uint64_t m_revision = 0;`、`std::map<QString, QString> m_xdata;`（D9 从 `DmEntity` 上移）。
  - 核心虚接口：`clone()`、`update()`、`captureMemento()`、`swapMemento(IDmMemento&)`、`filerOut(IDmFiler&) const`、`filerIn(IDmFiler&)`（S10 引入）。
- **`DmSymbolTableRecord : public DmObject`**
  - 统一 `QString name() const`、`void setName(const QString&)`、`bool isReserved() const`、`virtual bool setNameValidated(...)`。
  - 子类：`DmLayer`、`DmLineType`、`DmTextStyle`、`DmDimensionStyle`、`DmBlock`（同时实现 `IGiDrawable`）。
- **`DmSymbolTable<TRecord> : public IDmObjectTable`**
  - 统一实现 `m_byId`、`m_byName`（大小写不敏感键或按约定）、`m_records`、`m_activeId`、`add`/`remove`/`find`/`add_direct`/`remove_direct`/`clear_direct`/`startModify`/`setObjectErased`/`onObjectModified`/`destroyObject`/`activate`。
  - 具体表（`DmLayerTable`、`DmLineTypeTable`、`DmTextStyleTable`、`DmDimensionStyleTable`、`DmBlockTable`）仅薄派生补充保留记录初始化与专属查询（如 `DmLineTypeTable::byLayerId()`/`byBlockId()`/`continuousId()`）。
- **统一空间块与多布局地基**：
  - `enum class DmBlockKind : std::uint8_t { Normal = 0, ModelSpace = 1, PaperSpace = 2 };`
  - `DmBlock` 持有 `DmBlockKind m_kind` 与 `DmTypedId<DmLayout> m_layoutId`。
  - `DmBlockTable` 创建时内置保留块 `*Model_Space` 与 `*Paper_Space`；`DmDocument` 移除独立 `EntityTable* m_entityTable`，`modelSpace()` 返回 `*Model_Space` 的 `EntityTable*`，`activeSpace()` 返回块编辑栈顶块的实体表或当前激活布局关联块的实体表。
  - **`DmDictionary : public DmObject`**：键值对 `std::map<QString, DmObjectId>`，支持 `getAt`/`setAt`/`remove`/`entries` 与统一 Undo/Filer。`DmDocument` 持有根字典 `m_namedObjectsDictId`（NOD），内置 `"ACAD_LAYOUT"` 子字典。
  - **`DmLayout : public DmObject`**：字段含 `QString m_name`、`DmTypedId<DmBlock> m_blockId`、`int m_tabOrder`、`bool m_isModelLayout` 与基础图纸/打印区尺寸预留，为后续引入 `DmViewport : public DmEntity` 做好准备。

### 4.7 瘦身后的 `DmEntity` 与参数化 `DmCurve` 契约（S5 + S6 + S8）

- **`DmEntity : public DmObject, public IGiDrawable`**
  - 显式属性成员：`DmTypedId<DmLayer> m_layerId;`、`DmPen m_pen;`、`double m_lineTypeScale = 1.0;`、`bool m_visible = true;`、`bool m_processed = false;`、`GeBox3d m_bounds;`。
  - 已移除历史包袱：`parent`、`isContainer()`、`updateEnabled`、遮蔽 `getId()`、曲线专属虚函数、4 个独立变换纯虚函数、`getSubEntities()`、`m_varList`（已上移 `DmObject`）、`class GuiDocumentView;`。
  - 核心几何与交互接口：
    - `virtual bool transformBy(const GeMatrix3d& xform) = 0;`（唯一变换虚函数；圆/弧遇非均匀缩放可返回 `false`；`move`/`rotate`/`scale`/`mirror` 提供非虚便捷包装）
    - `virtual void calculateBorders() = 0;`、`const GeBox3d& boundingBox() const`
    - `virtual void explode(std::vector<std::unique_ptr<DmEntity>>& out) const`（默认返回 `false`/空，所有权明确归调用方）
    - `virtual GeVectorSolutions getRefPoints() const` / `moveRef(...)`（夹点）
    - 距离与捕捉查询接口（`getDistanceToPoint`、`getNearestEndpoint`、`getNearestPointOnEntity` 等）。
- **`DmCurve : public DmEntity`**（`TYPESYSTEM_SOURCE_ABSTRACT(DmCurve, DmEntity, 0)`）
  - 拓扑与参数域：`virtual bool isClosed() const = 0;`、`virtual bool isPeriodic() const`、`virtual bool hasStartPoint() const`、`virtual bool hasEndPoint() const`、`virtual double startParam() const = 0;`、`virtual double endParam() const = 0;`
  - 微分几何求值：`virtual GePoint3d pointAtParam(double t) const = 0;`、`virtual std::optional<double> paramAtPoint(const GePoint3d& pt, double tol = ...) const = 0;`、`virtual GeVector3d firstDeriv(double t) const = 0;`、`virtual double length() const = 0;`、`virtual std::optional<GePoint3d> startPoint() const`、`virtual std::optional<GePoint3d> endPoint() const`
  - 平面判定：`virtual bool isPlanar(GePlane& outPlane) const`
  - 曲线编辑原语：`offset(double dist)`、`canSplit()`、`canSplitAtPoint()`、`splitAt(const GePoint3d&, std::vector<std::unique_ptr<DmEntity>>&)`、`splitBetween(...)`、`extendTo(...)`/`trimEnd(...)`、`moveStartpoint`/`moveEndpoint`（有限曲线）。

### 4.8 `IDmFiler` 序列化体系（S10）

```cpp
// YiCAD/src/model/io/IDmFiler.h
class IDmFiler
{
public:
    enum class Mode { Read, Write, ReferenceCollect };
    virtual ~IDmFiler() = default;

    virtual Mode mode() const noexcept = 0;
    virtual bool isReading() const noexcept { return mode() == Mode::Read; }
    virtual bool isWriting() const noexcept { return mode() == Mode::Write; }

    // 标量与基础值
    virtual void writeBool(bool v) = 0;
    virtual void writeInt32(std::int32_t v) = 0;
    virtual void writeUInt32(std::uint32_t v) = 0;
    virtual void writeUInt64(std::uint64_t v) = 0;
    virtual void writeDouble(double v) = 0;
    virtual void writeString(const std::string& utf8) = 0;
    virtual void writeBytes(std::span<const std::byte> bytes) = 0;
    virtual void writePoint3d(const GePoint3d& p) = 0;
    virtual void writeVector3d(const GeVector3d& v) = 0;
    virtual void writeColor(const DmColor& c) = 0;

    virtual bool readBool() = 0;
    virtual std::int32_t readInt32() = 0;
    virtual std::uint32_t readUInt32() = 0;
    virtual std::uint64_t readUInt64() = 0;
    virtual double readDouble() = 0;
    virtual std::string readString() = 0;
    virtual std::vector<std::byte> readBytes() = 0;
    virtual GePoint3d readPoint3d() = 0;
    virtual GeVector3d readVector3d() = 0;
    virtual DmColor readColor() = 0;

    // 强语义对象引用（对齐 AutoCAD AcDbDwgFiler）
    virtual void writeHardPointerId(DmObjectId id) = 0;
    virtual void writeSoftPointerId(DmObjectId id) = 0;
    virtual void writeHardOwnershipId(DmObjectId id) = 0;
    virtual void writeSoftOwnershipId(DmObjectId id) = 0;

    virtual DmObjectId readHardPointerId() = 0;
    virtual DmObjectId readSoftPointerId() = 0;
    virtual DmObjectId readHardOwnershipId() = 0;
    virtual DmObjectId readSoftOwnershipId() = 0;
};
```

- **`.ycd` 全新统一二进制封包格式（`OcdBinaryFiler`）**：
  - `[Magic "YCD2"][FormatVersion u32][HeaderVariables][RootHandles: 各符号表与 NOD 句柄][ObjectCount u64][ObjectRecords...]`
  - 每条 `ObjectRecord` 自描述且带长度前缀（**内置对象与自定义对象完全同构**）：
    `[TypeName string][ClassVersion u32][DmHandle u64][PayloadByteLen u64][PayloadBytes...]`
    - 若为 `DmCustomEntity`：Payload 内部按 `[BaseDmEntity][ProxyFlags u32][CustomDataBytes][ProxyGraphicsBytes]` 组织；读盘遇未知类名或版本返回 `false` 时，直接按 `ProxyFlags` + `CustomDataBytes` + `ProxyGraphicsBytes` 构造 `DmProxyEntity`，**永不流错位**。
  - 若为未知普通类型：直接按 `PayloadByteLen` 跳过并记录警告。
- **`DmReferenceFiler`**：实现 `Mode::ReferenceCollect`，只收集 4 类 `*Id`，自动为 `DmDocumentTransfer`、块删除检查、`PURGE` 与依赖图提供零硬编码引用提取。

### 4.9 临时容器 `DmEntityGroup` 与文字排版结构（S8 + S9）

- **`DmEntityGroup : public IGiDrawable`**（替代 `DmEntityContainer`）：
  - 纯组合容器，不继承 `DmEntity`/`DmObject`，无 `DmObjectId`、`DmPen`、`DmLayer`、`XData`、`MetaType`。
  - 持有 `std::vector<DmEntity*> m_entities` + `bool m_owner`（或提供 `addOwned(std::unique_ptr<DmEntity>)` 与非拥有视图 `DmEntityViewList`）。
  - 提供 `worldDraw`、`boundingBox`、`clear`、`size`、`begin`/`end`。
- **文字排版内部布局结构**（替代 `DmChar`/`DmCharTemplate`/`DmMTextLine`/`DmMTextParagraph` 继承 `DmEntity`）：
  - `DmGlyphTemplate`（原 `DmCharTemplate`）：只含字形轮廓曲线（`Ge*` 或轻量绘制指令）与度量参数。
  - `DmGlyphInstance`（原 `DmChar`）：值/轻节点结构，含 `ownerLine()` 强类型指针、变换 `GeMatrix3d`、字符码与样式快照。
  - `DmMTextLineLayout` / `DmMTextParagraphLayout`：强类型树结构（`ownerParagraph()`/`ownerMText()`），供 `DmMText` 与 `MTextEditCmd`/`MTextEditWidget` 直接操作，完全脱离数据库实体与 `DmEntity::parent`。

---

## 5. 容易踩的坑与必须守住的核心不变量

1. **并发渲染线程安全**：`GsModel` 在工作线程并发调用 `const` 的 `setAttributes()` 与 `worldDraw()`。`DmObjectId::resolve()`、`DmTypedId<T>::get()` 必须**严格纯只读无写操作**，绝不允许在 `const` 方法内维护 `mutable` 指针缓存。
2. **`GsModel` 指针地址键与销毁时序**：`GsModel` 仍以 `const DmEntity*` / `const DmBlock*` 作节点与共享几何键。`IDmObjectTable::destroyObject()` 必须严格按以下顺序执行：
   `changeTracker().destroyEntity/Block(ptr) -> 从表容器与映射移出 -> handleTable.detachDestroyed(id) -> delete obj`。
3. **`DmDocument::~DmDocument()` 严格析构顺序**：
   - 第 1 个析构：`m_undoManager`（释放全部 `IDmMemento`，不调 `destroyObject`）；
   - 按依赖逆序析构：`m_namedObjectsDict` / `m_layoutDict` → `m_blockTable`（其内含 `*Model_Space`、`*Paper_Space` 与所有普通块）→ `m_dimStyleTable` → `m_textStyleTable` → `m_layerTable` → `m_lineTypeTable`；
   - **最后析构**：`m_handleTable`（保证任意对象析构期间其 `DmObjectStub*` 仍有效可读）。
4. **`DmObjectId` 生命期与跨文档隔离**：`DmObjectId` 不可活过其所属 `DmDocument`。剪贴板/跨文档粘贴必须经 `DmDocumentTransfer` 映射到目标文档的 `DmObjectId`。
5. **未入库/临时实体的属性解析**：预览实体 `ownerTable() == nullptr`，但只要 `m_layerId`/`m_pen.lineTypeId` 指向目标文档的 Stub 即可 O(1) 解析。无文档的内部图元/字形直接用空线型 ID（GI 视作 `ByBlock` 或实线默认），不再依赖全局静态 `DmLineTypeTable::Continuous`。
6. **`ByLayer`/`ByBlock` 保留记录判定**：迁移到 `DmTypedId<DmLineType>` 后，判定方法为比较 ID 是否等于所属文档线型表的 `byLayerId()`/`byBlockId()`（对齐 ODA `getLinetypeByLayerId()`），绝不按名字字符串比较（导入解析除外）。
7. **写屏障与修订号不变量**：`YICAD_UNDO_VERIFY=1` 与 `YICAD_GS_VERIFY=1` 须在所有阶段保持全绿零误报。新增的 `DmDictionary`/`DmLayout` 修改必须走事务与 `bumpRevision()`；`DmEntity::update()` 开头必须调用 `bumpRevision()`。
8. **`MTextEditCmd` / `MTextEditWidget` 强类型导航**：`MTextEditCmd.cpp:153,585` 等处依赖 `firstChar->getParent()->getParent()` 做强转。S9 剥离排版节点时必须同步改为强类型 `ownerLine()`/`ownerParagraph()`。
9. **`DmVector` 渐进迁移纪律**：`DmVector` 命中 384 个文件。**S4–S11 期间严禁顺手全仓替换 `DmVector`**，只允许通过显式转换函数 `toGePoint3d`/`toDmVector` 在新旧接口边界桥接，直到 S12A/S12B 集中退役。
10. **CMake `GLOB CONFIGURE_DEPENDS` 与头文件不重名**：全仓禁止任何同名头文件；若在 `src/base/` 或 `src/model/` 下新增子目录，必须检查 `YiCAD/CMakeLists.txt` 中 `yicad_collect_sources()` 是否覆盖该目录（`yicad_collect_sources` 默认非递归）。`application/view/` 以外禁止包含 `application/view/`。
11. **插件联动与测试依赖**：`test_render` 依赖 `plugins/dxf_plugin` 读参考图纸，`test_interaction` 与 `test_render` 加载 `plugins/demo_plugin`。涉及 `HostApi`/`PluginAbi` 变更时必须在同一会话同步修通两个插件。
12. **安装后再运行 `YiCAD.exe`**：Plain build 不拷贝 shaders、`keyconfig.xml`、翻译与 DLL，验证桌面程序前必须执行 `cmake --install build/Release --config Release`。
13. **PowerShell 5.1 语法**：仓库开发机 shell 为 Windows PowerShell 5.1，禁止使用 `&&` 或 `||`，用 `;` 配合 `$LASTEXITCODE`。

---

## 6. 分会话 AI 实施计划（S0–S12B，共 14 个独立会话）

### 总体进度总览

- [x] **S0**：前置止血与基线加固（修 7 处 `TYPESYSTEM` 错父类 + 修 UB + 修流空分支 + 清 `DmEntity` 死声明）
- [x] **S1**：彻底消除 `DmFlags` 与值类型纯值化（`DmColor` 8B `constexpr` / `DmPen` / `DmDocument` / `Preview`）
- [x] **S2**：AutoCAD 双层 ID 引擎（`DmHandle` + `DmObjectStub` + `DmObjectId` + `DmTypedId<T>` + `DmHandleTable`）
- [x] **S3**：跨表引用全面 `DmTypedId<T>` 化 + 消灭静态全局线型 + XData 上移 `DmObject`
- [x] **S4**：建立 3D 纯数学几何内核 `Ge*`（含转换桥接，不动全仓 `DmVector`）
- [x] **S5**：统一 `transformBy(const GeMatrix3d&)` + 实体内部数据 `Ge*`/OCS 化 + 删 `EntityData`/`EEntityType`
- [x] **S6**：拆除 `DmAtomicEntity` → 引入参数化 3D `DmCurve` + 合并 `DmConstructionLine`
- [x] **S7**：`DmSymbolTableRecord` + 泛型 `DmSymbolTable<T>` + `*Model_Space`/`*Paper_Space` + `DmDictionary`/`DmLayout`
- [x] **S8**：`DmEntityContainer` 脱离 `DmEntity`（`DmEntityGroup`）+ 去 `isContainer`/`parent` + `explode()` + 清 `DmOverlay*`/`DmLineStrip`/`DmTriangle`
- [x] **S9**：文字排版内部对象（`DmChar`/`DmCharTemplate`/`DmMTextLine`/`DmMTextParagraph`）脱离 `DmEntity`
- [x] **S10**：引入 `IDmFiler` + `OcdBinaryFiler` + `DmReferenceFiler`，删除 `Persistence` / 28 个 `Meta*Container` / `DmEntityHelper`
- [x] **S11**：插件 C ABI v5 重构与 `dxf_plugin` / `demo_plugin` 同步升级
- [x] **S12A**：全仓 `DmVector`/`DmRect` 退役（上半场：`base/` + `model/` + `render/`）
- [x] **S12B**：全仓收尾净化（下半场：`application/` + `ui/` + `extensions/` + `shell/` + `tests/` + `MetaType` O(1) + 退役 `DM::EntityType` + `DmSystem` 迁出 `model/`）

### 步骤依赖关系

```mermaid
flowchart TD
    S0["S0: 止血与真实Bug修复"] --> S1["S1: 消除DmFlags + 值类型纯值化"]
    S1 --> S2["S2: 双层ID (DmHandle + DmObjectId)"]
    S2 --> S3["S3: 跨表引用DmTypedId化 + XData上移"]
    S0 --> S4["S4: 3D纯数学几何内核 Ge*"]
    S3 --> S5["S5: transformBy + Ge*/OCS + 删EntityData"]
    S4 --> S5
    S5 --> S6["S6: 拆DmAtomicEntity -> DmCurve"]
    S3 --> S7["S7: 泛型符号表 + 统一空间块 + NOD/Layout"]
    S6 --> S8["S8: DmEntityGroup + explode + 清伪实体"]
    S7 --> S8
    S8 --> S9["S9: 文字排版节点脱离DmEntity"]
    S7 --> S10["S10: IDmFiler + 删Persistence与Meta*"]
    S9 --> S10
    S10 --> S11["S11: 插件C ABI v5 + dxf/demo插件"]
    S11 --> S12A["S12A: DmVector退役 (base/model/render)"]
    S12A --> S12B["S12B: 全仓收尾 + MetaType O(1) + 迁出DmSystem"]
```

---

### S0：前置止血与基线加固

- **前置依赖**：无（从 `787655d` 直接开始）。
- **本会话唯一目标**：零架构风险地修复审计发现的 3 个真实 Bug 并清理 `DmEntity` 上的明显死声明，确保后续重构起点干净。
- **详细改造清单**：
  - **`[MODIFY]`** `DmDimLinear.cpp`、`DmDimAligned.cpp`、`DmDimAngular.cpp`、`DmDimRadial.cpp`、`DmDimDiametric.cpp`：将 `TYPESYSTEM_SOURCE(..., DmEntity, 0)` 修正为 `TYPESYSTEM_SOURCE(..., DmDimension, 0)`。
  - **`[MODIFY]`** `DmAttribute.cpp`、`DmAttributeDefinition.cpp`：将 `TYPESYSTEM_SOURCE(..., DmEntity, 0)` 修正为 `TYPESYSTEM_SOURCE(..., DmText, 0)`。核查 `DmSystem::entityInitialize()` 确保父类 `DmDimension`/`DmText` 先于子类初始化。
  - **`[MODIFY]`** `YiCAD/src/extensions/draw/commands/DrawArcTangentialCommand.cpp`（第 120–125 行）：修复对 `DmPolyline` 执行非法 `static_cast<DmAtomicEntity*>` 的 UB（先收窄为 `DmLine`/`DmArc` 或安全用 `dynamic_cast<DmAtomicEntity*>` 拒绝非原子实体，并提示命令行消息）。
  - **`[MODIFY]`** `YiCAD/src/model/entity/DmAtomicEntity.cpp`（第 112–125 行）：补全 `restoreStream(reader, revs)` 遗漏的 `else { restoreStream(reader); }` 分支。
  - **`[MODIFY]`** `YiCAD/src/model/entity/DmEntity.h` / `.cpp`：删除死前向声明 `class GuiDocumentView;`、死成员 `updateEnabled` 与 `setUpdateEnabled()`（先全仓 grep 确认无实质依赖，如有则只清死实现）、以及遮蔽基类 `DmObject::getId()` 的重复声明 `DmEntity::getId()`。
- **本会话禁区**：不动 `DmFlags`、`DmAtomicEntity` 继承关系、`Persistence`、`DmId`、`DmVector` 或 `.ycd` 格式。
- **新增/更新测试**：在 `tests/persistence/` 或 `tests/graphics/` 新增 `TYPESYSTEM` 继承测试（断言 5 个 `DmDim*` 派生自 `DmDimension`、2 个 `DmAttribute*` 派生自 `DmText`）；在 `tests/interaction/` 新增切弧命令选中 `DmPolyline` 不触发非法强转/崩溃的用例。
- **验收与完成标志**：第 7.1 节命令全绿（8/8 通过）；更新第 6 节进度与第 8 节记录表。

---

### S1：彻底消除 `DmFlags` 与值类型纯值化

- **前置依赖**：S0 完成。
- **本会话唯一目标**：彻底删除 `DmFlags` 基类与 `DM::Flags` 枚举，将 `DmColor`、`DmPen` 重构为无虚表纯值类型，`DmDocument` 与 `Preview` 零基类。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/base/core/HashCombine.h`：从 `DmFlags.h` 迁出 `hash_combine` 与 `MAKE_HASHABLE`。
  - **`[MODIFY]`** `YiCAD/src/model/document/DmDocument.h` & `YiCAD/src/application/Preview.h`：移除 `: public DmFlags`（`Preview::~Preview()` 去掉 `override`）。
  - **`[MODIFY]`** `YiCAD/src/model/property/DmColor.h` / `.cpp`：按第 4.4 节重构为 8B `constexpr` 纯值类型（`DmColorMethod`：`Rgb`/`ByLayer`/`ByBlock`）；移除 `TYPESYSTEM` 与死 `saveStream`/`restoreStream*`；`DM::indexColors[256]` 改为 `inline constexpr`；全仓替换 `DmColor(DM::FlagByLayer)`/`FlagByBlock` 与 `UIColorBox.cpp:192-205` 的 `resetFlags()`。
  - **`[MODIFY]`** `YiCAD/src/model/property/DmPen.h` / `.cpp`：移除 `: public DmFlags` 与虚析构；新增 `bool m_valid = true` 与 `static DmPen invalid()`；`isValid()` 改为 `const`；修复 `operator==` 比较 `m_valid` 并移除 `DmChar.cpp:857` 补丁；全仓替换 25 处 `DM::FlagInvalid`（含 `DmMemento.h`、`DmEntity.cpp`、`PluginGi.cpp`、测试）。
  - **`[MODIFY]`** `YiCAD/src/model/document/DmObject.h` / `.cpp`：改为 `class DmObject : public Persistence`；移除 `DmObjectBaseState::flags`；移除 `DmBlock.cpp:122` 无用的 `setFlags(getFlags())`；`saveStream`/`restoreStream` 同步删除旧 `flags` 字节（遵守 D1：不保旧 `.ycd`）。
  - **`[MODIFY]`** `YiCAD/src/model/entity/DmEntity.h` / `.cpp`、`GsModel.cpp:1193`、`DmHatch.cpp:297`、`DmEntityContainer.cpp:100`：用显式 `bool m_visible = true;`、`bool m_processed = false;`（同步更新 `DmEntityBaseState`）与 `isVisibleSelf()` 取代位标志；清理 `FlagTemp`（`DmHatch` 内部填充图元直接用显式逻辑跳过计入长度）。
  - **`[MODIFY]`** `YiCAD/src/model/document/DmSystem.cpp`、`YiCAD/src/base/core/Datamodel.h`：移除 `DmFlags::initialize()` 与 `DM::Flags` 枚举。
  - **`[DELETE]`** `YiCAD/src/model/document/DmFlags.h` / `.cpp`。
- **本会话禁区**：不动 `DmId`、跨表指针、`DmAtomicEntity`、`Persistence` 本身（仅移除 `DmFlags` 这一层）、`DmVector`。
- **新增/更新测试**：补充 `static_assert(!std::is_polymorphic_v<DmColor>)`、`sizeof(DmColor) <= 8`、`!std::is_polymorphic_v<DmPen>`；补充 `DmPen::operator==` 区分 `invalid()` 与有效画笔用例；更新 `test_persistence_roundtrip.cpp`、`test_memento.cpp`、`test_persistence_document.cpp`。
- **验收与完成标志**：`git grep DmFlags` 与 `DM::Flag` 零残留；第 7.1 节验证命令全绿；更新进度与记录表。

---

### S2：AutoCAD 双层 ID 引擎（`DmHandle` + `DmObjectId` + `DmTypedId<T>`）

- **前置依赖**：S1 完成。
- **本会话唯一目标**：按第 4.3 节用 8B 持久 `DmHandle` + 稳定 Stub 池 `DmHandleTable` + 8B 运行时 `DmObjectId`/`DmTypedId<T>` 彻底替换 36B UUID 字符串 `DmId` 与 `DmIdManager`。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/model/document/DmHandle.h`、`DmObjectId.h` / `.cpp`、`DmHandleTable.h` / `.cpp`（并含 `std::hash` 特化）。
  - **`[MODIFY]`** `YiCAD/src/model/document/DmDocument.h` / `.cpp`：以 `DmHandleTable m_handleTable` 取代 `DmIdManager m_idManager`；**严格保证 `m_handleTable` 为最后析构成员**（见第 5 节第 3 条）。
  - **`[MODIFY]`** `YiCAD/src/model/document/DmObject.h` / `.cpp`：`m_ulID` 替换为 `DmObjectId m_objectId`；`getId()` 返回 `DmObjectId`；`getIdRef()` 可保留为薄别名或直接按值返回 8B `DmObjectId`；`saveStream`/`restoreStream` 改为写出/读入 `uint64_t handle` 并经 `getOrCreateStub` + `bindHandle` 绑定。
  - **`[MODIFY]`** 6 张表（`TableBase.h`、`EntityTable`、`DmLayerTable`、`DmLineTypeTable`、`DmTextStyleTable`、`DmDimensionStyleTable`、`DmBlockTable`）：内部 `m_*Map` 键改为 `DmObjectId`（或 `DmHandle`），`destroyObject()` 严格按第 5 节第 2 条调用 `detachDestroyed(id)`。
  - **`[MODIFY]`** 全仓消费者（74 个涉及 `DmId` 的文件）：`SelectionSet`、`DmMemento`、`DmUndoManager`、`FilterOcdIO`/`MetaLayers`/`MetaTextStyles`/`MetaDimensionStyles`/`MetaBlockTableRecords`、`HostApi`/`PluginAbi`（暂做薄转换以保持本会话最小爆炸面）及测试。
  - **`[DELETE]`** 旧 `DmId.h` / `.cpp`、`DmIdManager.h` / `.cpp`（或保留过渡 `using DmId = DmObjectId;` 仅在本会话收尾前清除）。
- **本会话禁区**：本会话只替换 ID 标识机制本身，**不要**把实体里的 `DmLayer*`/`DmLineType*`/`DmTextStyle*`/`DmDimensionStyle*`/`DmBlock*` 裸指针成员全改成 `DmTypedId<T>`（那是 S3 的任务）；不改 `DmAtomicEntity`、`Persistence`、`DmVector`。
- **新增/更新测试**：新建 `tests/persistence/test_object_id.cpp`（测试单调分配、前向 Stub 预建后绑定、`detachDestroyed` 后 `isValid() == false` 且 `resolve() == nullptr` 但 `handle()` 仍安全可读、`SelectionSet` 8B ID 增删与撤销、`std::deque` 扩容万级 Stub 地址稳定）。
- **验收与完成标志**：第 7.1 节验证命令全绿（含 `test_render` 与 `test_render_vulkan`）；更新进度与记录表。

---

### S3：跨表引用全面 `DmTypedId<T>` 化 + 消灭静态全局线型 + XData 上移 `DmObject`

- **前置依赖**：S2 完成。
- **本会话唯一目标**：把所有跨表裸指针引用统一为强类型 `DmTypedId<T>`，消灭游离全局静态对象 `DmLineTypeTable::Continuous`/`DashLine`，并将 XData（`m_varList`）从 `DmEntity` 上移到 `DmObject`。
- **详细改造清单**：
  - **`[MODIFY]`** `DmObject.h` / `.cpp` & `DmEntity.h` / `.cpp`：将 `m_varList` 及 `getUserDefVar`/`setUserDefVar`/`delUserDefVar`/`getAllKeys` 上移至 `DmObject`（同步调整 `DmObjectBaseState` 与 `DmEntityBaseState`）。
  - **`[MODIFY]`** `DmPen.h` / `.cpp`：将 `DmLineType* lineType` 改为 `DmTypedId<DmLineType> lineTypeId`。
  - **`[MODIFY]`** `DmEntity`、`DmLayer`、`DmDimensionStyle`、`DmDimension`、`DmLeader`、`DmText`、`DmMText`、`DmAttribute`、`DmAttributeDefinition`、`DmBlockReference`：所有跨表引用成员（图层、线型、文字样式、标注样式、块定义）统一改为 `DmTypedId<T>`，对外提供 `layerId()`/`setLayerId()` 及便捷只读 `layer()`（内部 `m_layerId.get()`）。
  - **`[MODIFY]`** `DmMemento.h` 及各实体 `captureMemento`/`swapMemento`：**删除 `DmObjectRef<T>` 过渡结构**，Memento 直接保存 8B `DmTypedId<T>`。
  - **`[MODIFY]`** `DmLineTypeTable.h` / `.cpp` 及 29 处引用 `DmLineTypeTable::Continuous`/`DashLine` 的调用方：删除游离静态 `Continuous`/`DashLine`；文档内实体改取文档线型表的 `continuousId()`/`byLayerId()`/`byBlockId()`，无文档的纯内部字形/图元用空 `DmTypedId<DmLineType>()`（GI 按 `ByBlock`/实线默认绘制）。同步更新 `IGiSubEntityTraits` 与 `GsCompiler`/`GsModel`（保持 `DmLineTypeTable::isByLayer(id)`/`isByBlock(id)` 判定契约）。
  - **`[MODIFY]`** `DmDocumentTransfer.h` / `.cpp`：按 `DmTypedId<T>` 完成跨文档映射。
- **本会话禁区**：不动 `DmVector`、`EntityData`、`DmAtomicEntity`、`Persistence`、伪实体、`DmEntityContainer`。
- **新增/更新测试**：验证重命名/Undo GC/多线程 `GsModel` 编译下 `DmTypedId<T>::get()` 无悬空、无竞态；验证符号表记录（`DmLayer`/`DmBlock`）可读写 XData；确认 `git grep "DmLineTypeTable::Continuous"` 为 0。
- **验收与完成标志**：第 7.1 节验证命令全绿；更新进度与记录表。

---

### S4：建立 3D 纯数学几何内核 `Ge*`

- **前置依赖**：S0 完成（可在 S1–S3 之后顺序执行）。
- **本会话唯一目标**：在 `YiCAD/src/base/geometry/ge/` 建立完整、无虚表、零 `bool valid` 的 3D 纯数学几何值类型内核 `Ge*` 及其单元测试，并提供与 `DmVector` 的显式桥接函数。
- **详细改造清单**：
  - **`[MODIFY]`** `YiCAD/CMakeLists.txt`：确认 `yicad_collect_sources` 将 `src/base/geometry/ge` 纳入 `YiCadBase`。
  - **`[NEW]`** `YiCAD/src/base/geometry/ge/`：
    - `GeTol.h`、`GePoint3d.h/.cpp`、`GeVector3d.h/.cpp`、`GeMatrix3d.h/.cpp`（4×4 仿射、含 `worldToPlane`/`planeToWorld`、行列式、逆矩阵、相似变换判定与分解）、`GeBox3d.h/.cpp`（显式 `m_empty`）、`GePlane.h/.cpp`。
    - `GeCurve3d.h`（或纯值曲线组）：`GeLineSeg3d`、`GeRay3d`、`GeLine3d`、`GeCircArc3d`、`GeCircle3d`、`GeEllipse3d`、`GePolyline2d`（含 OCS `normal`/`elevation` 与凸度）、`GeNurbsCurve3d`、`GeTriangle3d`。
    - `GeInterop.h`：提供临时桥接 `toGePoint3d(const DmVector&)`、`toGeVector3d(const DmVector&)`、`toDmVector(const GePoint3d&)`、`toDmVector(const GeVector3d&)`（标注供 S12A/S12B 清理）。
    - `GeIntersect.h/.cpp`、`GeOffset.h/.cpp`（覆盖基础 2D/共面 3D 线/弧/圆/椭圆/多段线求交、最近点、距离、包围盒、偏移）。
- **本会话禁区**：**严禁**修改全仓 384 处 `DmVector` 调用点，**严禁**修改任何 `Dm*` 实体类、渲染层或交互层代码（本会话纯新增 + 单测，风险接近零）。
- **新增/更新测试**：新建 `tests/geometry/test_ge_kernel.cpp`（登记到 `tests/geometry/CMakeLists.txt`），覆盖 `GePoint3d`/`GeVector3d` 代数律、`GeMatrix3d` 3D 旋转/镜像/非均匀缩放/OCS↔WCS 往返、`GeBox3d` 空盒与变换、`GeLineSeg3d`/`GeCircArc3d`/`GeCircle3d`/`GeEllipse3d`/`GePolyline2d` 求交/最近点/参数求值/弧长/偏移，以及 `static_assert` 非多态检查。
- **验收与完成标志**：第 7.1 节验证命令全绿；更新进度与记录表。

---

### S5：统一变换模型 `transformBy(const GeMatrix3d&)` + 实体内部数据 `Ge*`/OCS 化 + 删除 `EntityData`/`EEntityType`

- **前置依赖**：S3 与 S4 完成。
- **本会话唯一目标**：让所有实体统一到 `transformBy(const GeMatrix3d&)` 与 `GeBox3d boundingBox()`，内部数据直接组合 `Ge*`（平面实体预留 OCS `normal` + `elevation`），彻底清除冗余的 `EntityData` 虚基类与 `EEntityType` 枚举。
- **详细改造清单**：
  - **`[MODIFY]`** `DmEntity.h` / `.cpp`：
    - 用 `GeBox3d m_bounds;` 与 `const GeBox3d& boundingBox() const` 替换散落的 `minV`/`maxV`（暂保留薄只读 `getMin()`/`getMax()` 兼容外部调用到 S12）；
    - 新增唯一核心变换虚函数 `virtual bool transformBy(const GeMatrix3d& xform) = 0;`；将 `move`/`rotate`/`scale`/`mirror` 改为调用 `transformBy` 的非虚便捷包装。
  - **`[MODIFY]`** `DmCustomEntity.h` / `.cpp`、`DmPluginEntity`、`DmProxyEntity`：对接 `transformBy(const GeMatrix3d&)`，移除 `DmCustomEntity::transformBy(GiTransform)` 内部手写的 5 步 SVD 矩阵拆解。
  - **`[MODIFY]`** 全部实体内部数据（`LineData`、`ArcData`、`CircleData`、`EllipseData`、`PointData`、`RayData`、`XLineData`、`SolidData`、`PolylineData`、`SplineData`、`HatchData`、`RegionData`、`ImageData`、`BlockReferenceData`、`TextData`、`MTextData`、`AttributeData`、`AttributeDefinitionData`、`DimensionData`、`LeaderData`、`TriangleData`）：
    - 移除 `: public EntityData` 与 `m_eType`；
    - 几何字段切至 `GePoint3d`/`GeVector3d`/`Ge*` 值对象；
    - 按第 4.5 节为所有 OCS 平面实体添加 `GeVector3d normal = GeVector3d::kZAxis` 与 `double elevation = 0.0`（2D 默认 `+Z`/`0.0`），并在 `transformBy` 与 Memento 中正确维护 `normal`/`elevation`。
  - **`[DELETE]`** `YiCAD/src/model/entity_data/EntityData.h` / `.cpp`、`EntityDataDef.h`（若 `ETextHorzMode`/`EHatchLoopType` 等非 `EEntityType` 枚举仍被使用，先移至独立纯枚举头 `DmEntityEnums.h` 再删 `EntityDataDef.h` 中的 `EEntityType`）。
  - **`[MODIFY]`** `SpacialSearchTree.h` / `.cpp`：内部包围盒统一使用 `GeBox3d`（仍保留 2D `DmVector` 重载至 S12A）。
- **本会话禁区**：不动 `DmAtomicEntity`、`DmSymbolTable`、`DmEntityContainer`、`Persistence`、以及全仓 `DmVector` 外部调用点。
- **新增/更新测试**：验证全部实体 `transformBy(GeMatrix3d)`（含平移/旋转/等比缩放/镜像/非均匀缩放拒绝或椭圆退化语义）与 OCS `normal` 保持与变换；验证 `test_memento`、`test_geometry`、`test_render`、`test_render_vulkan` 全绿。
- **验收与完成标志**：`git grep EEntityType` 与 `class.*: public EntityData` 零残留；第 7.1 节验证命令全绿；更新进度与记录表。

---

### S6：拆除 `DmAtomicEntity` → 引入参数化 3D `DmCurve`

- **前置依赖**：S5 完成。
- **本会话唯一目标**：按 D4/D11 删除 `DmAtomicEntity` 与重复的 `DmConstructionLine`，引入对齐 AutoCAD `AcDbCurve` 的参数化 3D 曲线基类 `DmCurve : public DmEntity`。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/model/entity/DmCurve.h` / `.cpp`：按第 4.7 节声明并实现默认契约（`TYPESYSTEM_SOURCE_ABSTRACT(DmCurve, DmEntity, 0)`）。
  - **`[MODIFY]`** 8 个曲线实体改为 `: public DmCurve` 并实现参数化接口：`DmLine`、`DmArc`、`DmCircle`、`DmEllipse`、`DmRay`、`DmXline`、`DmPolyline`、`DmSpline`。
  - **`[MODIFY]`** 非曲线实体改为直接 `: public DmEntity`：`DmPoint`、`DmSolid`、`DmImage`。
  - **`[MODIFY]`** `DmEntity.h` / `.cpp`：将原属于曲线的接口（`getStartpoint`/`getEndpoint`/`getDirection1/2`/`getLength`/`getTangentPoint`/`getTangentDirection`/`getQuadratic`/`offset`/`offsetTwoSides`/`canSplit`/`canSplitAtPoint`/`splitAt`/`splitBetween`）迁入 `DmCurve`（核查 `DmEntity` 通用调用方，必要时先 `yicad_dynamic_cast<DmCurve>`）。
  - **`[MODIFY]`** 迁移 6 个依赖 `DmAtomicEntity` 的调用方：
    - `DrawArcTangentialCommand.cpp` → 改为 `DmCurve*`（`DmPolyline` 现已合法继承 `DmCurve`）；
    - `DrawCircleTan2Command.cpp`、`DrawCircleTan3Command.cpp`、`DmCircle.h` → `std::vector<DmEntity*>`（兼容点/线/圆/弧）或 `Ge*`；
    - `ModifyBevelCommand.cpp`、`ModifyRoundCommand.cpp` → `yicad_dynamic_cast<DmCurve*>`（取代 `dynamic_cast<DmAtomicEntity*>` + `!isContainer()`）；
    - `Quadratic.h` / `.cpp` → 改为接收 `const DmEntity*` 或直接接收 `GeCircle3d`/`GeLineSeg3d`。
  - **`[MODIFY]`** 合并 `DmConstructionLine` 至 `DmXline`（审计 `DmDimLinear`/`DmDimAligned`/`DmDimension`/`FindClosedRegion`/`EntityTable` 全部引用后替换为 `DmXline` 或 `GeLine3d`）。
  - **`[MODIFY]`** `DmSystem.cpp`：以 `DmCurve::initialize()` 替换 `DmAtomicEntity::initialize()`。
  - **`[DELETE]`** `DmAtomicEntity.h` / `.cpp`、`DmConstructionLine.h` / `.cpp`。
- **本会话禁区**：不动 `DmEntityContainer`、`DmSymbolTable`、`Persistence`、`DmVector`。
- **新增/更新测试**：新建 `tests/geometry/test_curve_interface.cpp` 验证全部 8 个曲线实体均 `isDerivedFrom(DmCurve::getClassTypeId())`、`DmPoint`/`DmSolid`/`DmImage` 均不派生自 `DmCurve`、参数域/求值/切向/弧长/闭合性/平面性/打断/偏移一致；验证切弧/切圆/倒角/圆角交互测试全绿。
- **验收与完成标志**：`git grep DmAtomicEntity` 与 `DmConstructionLine` 零残留；第 7.1 节验证命令全绿；更新进度与记录表。

---

### S7：`DmSymbolTableRecord` + 泛型 `DmSymbolTable<T>` + 统一空间块与多布局地基

- **前置依赖**：S3 完成（建议在 S6 后执行）。
- **本会话唯一目标**：消除 5 张符号表重复代码，将 `*Model_Space` 与 `*Paper_Space` 统一建模为 `DmBlockTable` 内置保留块，并引入 `DmDictionary`（NOD）与 `DmLayout`，完整接入 Undo/ChangeSet/依赖传播。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/model/table/DmSymbolTableRecord.h` / `.cpp`、`DmSymbolTable.h`（泛型模板 `DmSymbolTable<TRecord> : public IDmObjectTable`）。
  - **`[NEW]`** `YiCAD/src/model/document/DmDictionary.h` / `.cpp`、`DmLayout.h` / `.cpp`（均派生自 `DmObject`，含 `captureMemento`/`swapMemento` 与 `TYPESYSTEM_SOURCE`）。
  - **`[MODIFY]`** `DmLayer`、`DmLineType`、`DmTextStyle`、`DmDimensionStyle`、`DmBlock`：改为 `: public DmSymbolTableRecord`；`DmBlock` 新增 `DmBlockKind`（`Normal`/`ModelSpace`/`PaperSpace`）与 `DmTypedId<DmLayout>`，删除残留的 `DmBlock::getEntityType()`。
  - **`[MODIFY]`** 5 张符号表（`DmLayerTable`、`DmLineTypeTable`、`DmTextStyleTable`、`DmDimensionStyleTable`、`DmBlockTable`）：薄继承 `DmSymbolTable<TRecord>`，仅保留各自保留记录（`"0"`、`ByLayer`/`ByBlock`/`Continuous`、`"Standard"`、`"ISO-25"`、`*Model_Space`/`*Paper_Space`）与专属查询。
  - **`[MODIFY]`** `DmDocument.h` / `.cpp`、`DmUndoManager`、`DmChangeSet`、`DmDependencyPropagator`、`TableBase.h`：
    - 移除独立 `EntityTable* m_entityTable` 成员；`modelSpace()` 返回 `*Model_Space` 的实体表，`activeSpace()` 按“块编辑栈顶块 → 当前激活布局空间块”返回；
    - 持有根字典 `DmTypedId<DmDictionary> m_namedObjectsDictId` 及 `"ACAD_LAYOUT"` 子字典、`m_activeLayoutId`；
    - `DmTableKind` 新增 `Dictionary` / `Layout`（或字典/布局经统一 `DmObject` 表与 Undo 原语管理）；确保 `FilterOcdIO` 只遍历模型空间与块表，保留 `*Model_Space`/`*Paper_Space` 不重复创建。
  - **`[MODIFY]`** `DmBlockListWidget` / 块删除引用检查 / `DmDocument::forEachEntityTable()`：默认过滤掉 `*Model_Space`/`*Paper_Space` 不在用户“块列表”中显示（与 AutoCAD 一致），但 `forEachEntityTable()` 正确遍历全部空间。
- **本会话禁区**：暂不改 `DmEntityContainer`、`DmChar*`、`Persistence`/`Meta*Container`、插件 ABI 或 `DmVector`。
- **新增/更新测试**：验证 `*Model_Space` 与 `*Paper_Space` 均在 `DmBlockTable` 内且不可删除；验证新建/切换/重命名/撤销 `DmLayout` 与 `DmDictionary` 键值增删改 Undo/Redo；验证 `BlockList` 不展示保留空间块；验证 `test_block_edit_undo`、`test_undo_manager`、`test_render` 全绿。
- **验收与完成标志**：第 7.1 节验证命令全绿；更新进度与记录表。

---

### S8：`DmEntityContainer` 脱离 `DmEntity` + `explode()` + 清理 `DmOverlay*`/`DmLineStrip`/`DmTriangle`

- **前置依赖**：S6 与 S7 完成。
- **本会话唯一目标**：彻底拆除 `DmEntityContainer : DmEntity`，删除 `isContainer()`、`DmEntity::parent` 与 `getSubEntities()` 裸指针链表，并清理非数据库的辅助/覆盖实体。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/model/entity/DmEntityGroup.h` / `.cpp`：按第 4.9 节实现纯组合容器（实现 `IGiDrawable`，不继承 `DmEntity`/`DmObject`）。
  - **`[MODIFY]`** 全仓 105 个涉及 `DmEntityContainer` 的文件：`Preview`、`GuiPreviewWidget`、`IDocumentView`、`FakeDocumentView`、`Snapper`、`UIDlgHatch`、`UIDlgDimensionStyle*`、`DmHatch` 边界、`CurveTrim`、`ModifyExplodeCommand` 等全部切至 `DmEntityGroup`（或直接 `std::vector<DmEntity*>` / `std::vector<std::unique_ptr<DmEntity>>`）。
  - **`[MODIFY]`** `DmEntity` 及其全部派生类：
    - 删除 `isContainer()`、`parent`、`getParent()`、`setParent()`（注：**`MTextEditCmd.cpp` 中的 `DmChar`/`DmMTextLine`/`DmMTextParagraph` 强转在此会话暂用局部 `m_ownerLine`/`m_ownerPara` 指针过渡，S9 彻底脱离 `DmEntity`**）；
    - 用 `virtual void explode(std::vector<std::unique_ptr<DmEntity>>& out) const` 替代 `getSubEntities()`；迁移 17 个外部调用方（`EntityTable`、`BlockFileCommands`、`ModifyExplodeCommand`、`DmBlockReference`、`DmDimension`、`DmLeader` 等）改用 `explode()` 或 `DmGiExplode`。
  - **`[DELETE]`** `DmEntityContainer.h` / `.cpp`、`DmOverlayEntity.h` / `.cpp`（调用方统一改用 [GuiOverlayPrimitive.h](file:///e:/dev/YiCAD-github/YiCAD/YiCAD/src/render/view/GuiOverlayPrimitive.h)）。
  - **`[MODIFY]`** `DmLineStrip`（合并/降格为 `DmPolyline` 或内部 `GePolyline2d` 辅助）与 `DmTriangle`（降格为内部 `GeTriangle3d` 网格数据结构，仅供 `DmHatch`/`DmRegion` 使用）。
- **本会话禁区**：暂不把 `DmChar`/`DmCharTemplate`/`DmMTextLine`/`DmMTextParagraph` 脱离 `DmEntity`（S9 专场）；不改 `Persistence`/`Meta*Container`、插件 ABI 或 `DmVector`。
- **新增/更新测试**：验证 `explode()` 返回值所有权清晰无泄漏（`ModifyExplodeCommand` 与块炸开测试）；验证预览容器 `DmEntityGroup` 在 `GuiPreviewWidget` 和 `test_render_incremental` 正常渲染且零 `DmEntity` 开销；确认 `git grep isContainer`、`DmEntityContainer`、`DmOverlayLine`、`getSubEntities` 为 0。
- **验收与完成标志**：第 7.1 节验证命令全绿；更新进度与记录表。

---

### S9：文字排版内部对象脱离 `DmEntity`

- **前置依赖**：S8 完成。
- **本会话唯一目标**：让 `DmChar`、`DmCharTemplate`、`DmMTextLine`、`DmMTextParagraph` 彻底脱离 `DmEntity`/`DmObject`，重构为轻量纯排版布局树，并保持在位多行文字编辑（含 Undo/Redo）行为零回归。
- **详细改造清单**：
  - **`[MODIFY]`** `DmCharTemplate.h/.cpp`、`DmChar.h/.cpp`、`DmMTextLine.h/.cpp`、`DmMTextParagraph.h/.cpp`（可按语义重命名或原位重构，但避免头文件重名）：
    - 移除 `: public DmEntity` 与全部 `DmObject`/`DmPen`/`DmLayer`/`XData`/`MetaType` 依赖；
    - 建立强类型父子引用（`ownerLine()`、`ownerParagraph()`、`ownerMText()`）与明确 `std::unique_ptr` 所有权；
    - 字符/段落的局部样式覆盖用轻量 `DmColor`/`DmLineTypeId`/`double widthFactor` 值结构体表达；
    - 直接通过 `DmText::worldDraw()` 与 `DmMText::worldDraw()` 发射 GI 图元（保持与 `test_render` 基线逐像素一致）。
  - **`[MODIFY]`** `YiCAD/src/extensions/text/editor/`（`MTextEditCmd.cpp`、`MTextEditWidget.cpp`、`MTextEditContext.cpp`、`MTextEditUndoBase.h`）：迁至强类型排版节点指针与 `ownerLine()`/`ownerParagraph()`，移除所有对 `DmEntity::getParent()` 的遗留强转。
  - **`[MODIFY]`** `DmText.h/.cpp`、`DmMText.h/.cpp`、`DmAttribute`、`DmAttributeDefinition`、`DmFont`、`DmDimensionStyle`、`ModifyExplodeCommand`：同步适配新排版结构与 `explode()`。
- **本会话禁区**：不动 `Persistence`/`Meta*Container`、插件 ABI 或全仓 `DmVector`。
- **新增/更新测试**：全量运行 `test_text_extension`、`test_block_edit_undo`（含 MText D4 在位编辑）、`test_graphics_entities`、`test_render` 与 `test_render_vulkan`（像素基线必须一致）。
- **验收与完成标志**：确认 `DmChar`/`DmCharTemplate`/`DmMTextLine`/`DmMTextParagraph` 均不再继承 `DmEntity`；第 7.1 节验证命令全绿；更新进度与记录表。

---

### S10：引入 `IDmFiler` + 删除 `Persistence`、28 个 `Meta*Container` 与 `DmEntityHelper`

- **前置依赖**：S7 与 S9 完成。
- **本会话唯一目标**：按第 4.8 节彻底完成 D6——引入 `IDmFiler`、`OcdBinaryFiler` 与 `DmReferenceFiler`，删除 `Persistence`、28 个 `Meta*Container` 与 `DmEntityHelper`，用统一自描述封包重写 `.ycd` 读写。
- **详细改造清单**：
  - **`[NEW]`** `YiCAD/src/model/io/IDmFiler.h`、`OcdBinaryFiler.h/.cpp`、`DmReferenceFiler.h/.cpp`、`XmlUtil.h/.cpp`（收编无状态 `xmlEncodeAttribute` 与 `PersistentTools::base64_*` 自由函数）。
  - **`[MODIFY]`** `DmObject`、`DmDictionary`、`DmLayout`、`DmSymbolTableRecord`、全部符号表记录（`DmLayer`/`DmLineType`/`DmTextStyle`/`DmDimensionStyle`/`DmBlock`）、`DmEntity`、`DmCurve` 与全部内置/自定义实体（`DmCustomEntity`/`DmProxyEntity`/`DmPluginEntity`）：
    - `DmObject` 移除 `: public Persistence`，改为直接继承 `MetaType`；
    - 全面实现 `filerOut(IDmFiler&) const` 与 `filerIn(IDmFiler&)`（所有跨表引用走 `writeHardPointerId`/`readHardPointerId` 等 4 种引用语义）；
    - 删除所有旧 `saveStream`/`restoreStream`/`restoreStreamWithRev` 方法。
  - **`[MODIFY]`** `FilterOcdIO.h/.cpp`：彻底重写为基于 `OcdBinaryFiler` 的统一封包读写（`[Magic "YCD2"][Version][Variables][RootHandles][ObjectCount][Records...]`）；写盘遍历全部表/字典/布局/块内实体统一调 `filerOut`，读盘统一按 `TypeName` 走 `MetaType::createInstanceByName()` + `getOrCreateStub` 前向绑定；不再需要 24 个 `.bin` 分表、不再需要 `<level>`、不再依赖加载顺序！
  - **`[MODIFY]`** `DmSystem.cpp`：移除 `Persistence::initialize()`。
  - **`[MODIFY]`** `Writer.h/.cpp` 与 `Reader.h/.cpp`：确认无残留 `Persistence*` 依赖（若 `.ycd` 已纯走 `OcdBinaryFiler` 写进 zip 单个 `document.bin` + 元数据，可进一步精简 `Writer`/`Reader` 的 `FileList` 回调机制）。
  - **`[MODIFY]`** `DmDocumentTransfer` 与 `UIBlockDelete` / `LayerExtension::canRemove()` 等引用检查：按需接入 `DmReferenceFiler` 替代手写类型分支。
  - **`[DELETE]`** `YiCAD/src/base/core/Persistence.h/.cpp`、`YiCAD/src/model/entity/DmEntityHelper.h/.cpp`、`YiCAD/src/model/io/meta/` 下全部 28 个 `Meta*.h/.cpp`（共 56 个文件）。
- **本会话禁区**：不动插件 C ABI v4（留给 S11，本会话仅在 `shell/plugin_runtime/` 做最小编译适配）；不动全仓 `DmVector`。
- **新增/更新测试**：重写 `tests/persistence/test_persistence_roundtrip.cpp` 基于 `IDmFiler` 验证全部实体/符号表/字典/布局/XData/OCS `normal`/前向乱序读盘/未知类名安全跳过/自定义实体降级 `DmProxyEntity` 零流错位；补充 `DmReferenceFiler` 自动提取全部引用句柄用例。
- **验收与完成标志**：`git grep Persistence`、`Meta.*Container`、`DmEntityHelper` 零残留；第 7.1 节验证命令全绿；更新进度与记录表。

---

### S11：插件 C ABI v5 重构与 `dxf_plugin` / `demo_plugin` 同步升级

- **前置依赖**：S10 完成。
- **本会话唯一目标**：按 D2 将插件 C ABI 从 v4 直接升级到 v5（原生适配 `DmHandle`/`DmObjectId` 64 位整数、`GePoint3d`/`GeVector3d`/`GeMatrix3d`、8B `DmColor`、OCS `normal`、多布局 `*Model_Space`/`*Paper_Space` 与自定义实体字节流），同步升级 `dxf_plugin` 与 `demo_plugin`。
- **详细改造清单**：
  - **`[MODIFY]`** `YiCAD/src/shell/plugin_runtime/YiCadPluginAbi.h`、`YiCadPluginSdk.h`、`HostApi.h/.cpp`、`PluginAbiConvert.h`、`PluginEntityClass.*`、`PluginGi.cpp`：升级至 ABI v5，删除所有 UUID 字符串转换、旧 `DmFlags` 映射与冗余兼容胶水。
  - **`[MODIFY]`** `plugins/demo_plugin/`（`DemoPipe.h/.cpp`、`DemoPlugin.cpp`）：迁移到 v5 SDK 与 3D `Ge*`/`transformBy`。
  - **`[MODIFY]`** `plugins/dxf_plugin/`（`DxfImporter`、`DxfExporter`、`DxfMapping`、`DxfCustomEntity`、`DxfProxyGraphics`、`DxfPlugin`）：迁移到 v5 SDK；完整透传 3D 坐标与 OCS `normal`（DXF 组码 210）及布局空间映射。
  - **`[MODIFY]`** 相关文档引用注释（如 `doc/PLUGIN_ABI_V4_REFERENCE.md` 可新增 v5 说明或标注归档）。
- **本会话禁区**：不动 `application/`、`ui/`、`extensions/` 的业务 `DmVector` 迁移（S12A/S12B）。
- **新增/更新测试**：验证 `test_interaction`（含 `demo_plugin` 自定义实体）、`test_persistence_custom`、`test_render` 与 `test_render_vulkan`（含 `dxf_plugin` 读写参考图纸）全部通过且像素基线一致。
- **验收与完成标志**：第 7.1 节验证命令全绿；更新进度与记录表。

---

### S12A：全仓 `DmVector` / `DmRect` 退役（上半场：`base/` + `model/` + `render/`）

- **前置依赖**：S11 完成。
- **本会话唯一目标**：完成 `base/`、`model/`、`render/`（含 GI/GS/RHI 接口：`IGiGeometry`、`IGiSubEntityTraits`、`GiTransform`、`GsCompiler`、`GsModel`、`GuiOverlayPrimitive`、`IDocumentView`、`ISnapService`）从 `DmVector`/`Area` 到 `GePoint3d`/`GeVector3d`/`GeMatrix3d`/`GeBox3d` 的全面切换。
- **详细改造清单**：
  - 将 `GiTransform` 内部替换为 `GeMatrix3d`（或提供 3D 变换语义，2D 渲染阶段取 2×3 投影子矩阵上传 GPU）。
  - 迁完 `base/geometry/` 中旧算法（`Math2d`、`GeometryMethods`、`ConvexHull`、`KDTree`、`RTree`）及 `model/algorithm/`（`CurveTrim`、`FindClosedRegion`、`Information`、`InfoArea`、`Quadratic`、`HatchPatternClipper`、`GeUtility`）到 `Ge*`。
  - 在 `GeInterop.h` 中暂时保留极薄的转换函数供未迁完的 `application/`、`ui/`、`extensions/`、`shell/` 编译通过。
- **本会话禁区**：不删 `DmVector.h/.cpp` 与 `DmRect.h/.cpp`（留给 S12B）；不动 `MetaType` DFS 与 `DmSystem`。
- **新增/更新测试**：`test_math`、`test_geometry`、`test_graphics`、`test_render`、`test_render_vulkan` 全绿（像素基线一致）。
- **验收与完成标志**：`base/`、`model/`、`render/` 内除 `GeInterop.h` 外零 `DmVector` 引用；第 7.1 节验证命令全绿；更新进度与记录表。

---

### S12B：全仓收尾净化（下半场 + `MetaType` O(1) + 退役 `DM::EntityType` + `DmSystem` 迁出 `model/`）

- **前置依赖**：S12A 完成。
- **本会话唯一目标**：彻底删除 `DmVector`/`DmRect`/`GeInterop`，优化 `MetaType` 为 O(1) DFS 区间判定并退役 `DM::EntityType`，将 `DmSystem` 宿主服务迁出 `model/`，净化 `DmDocument`，完成整个重构计划的终局收口。
- **详细改造清单**：
  - **`[MODIFY]`** `application/`、`ui/`、`extensions/`（全部 13 个扩展）、`shell/`、`tests/`：全面迁至 `GePoint3d`/`GeVector3d`/`GeMatrix3d`/`GeBox3d`；删除 `DmVector.h/.cpp`、`DmRect.h/.cpp`、`GeInterop.h`。
  - **`[MODIFY]`** `Type.h/.cpp` & `MetaType.h/.cpp`：实现 DFS `[dfsIn, dfsOut]` O(1) `isDerivedFrom`；全仓将剩余 `DM::EntityType` 判断替换为 `MetaType`（`isDerivedFrom`/`getTypeId() == T::getClassTypeId()`）或局部虚能力方法，删除 `DM::EntityType` 与 `DmEntity::getEntityType()`。
  - **`[MODIFY]`** `DmSystem.h/.cpp`：拆分为：
    - `model/document/DmTypeRegistry.h/.cpp`（纯 C++ 类型初始化，零 Qt GUI / DirectWrite 依赖）；
    - `application/`（或 `shell/`）的 `AppRuntimeService` / `FontLocator`（承载 `QTranslator`、路径扫描、DirectWrite 系统字体扫描、格式注册）。
  - **`[MODIFY]`** `DmDocument.h/.cpp`：剥离非数据库属性（`m_filename`/`m_formatType`/`DOCDEFAULTFORMAT` 归 `DocumentFileService`，`isGridOn`/`setGridOn` 归视图/草图设置），让 `DmDocument` 成为纯粹的 CAD 数据库聚合根。
- **本会话禁区**：不引入与本重构无关的新功能特性（如 3D 交互建模命令或图纸空间视口 UI——那些作为后续独立业务项目推进）。
- **新增/更新测试**：补充 `MetaType` O(1) `isDerivedFrom` 单元测试与 `DmTypeRegistry` 纯无 GUI 初始化测试；运行全量自动化测试与第 7.2 节人工走查。
- **验收与完成标志**：`git grep` 确认 `DmVector`、`DM::EntityType`、`DmFlags`、`DmAtomicEntity`、`DmEntityContainer`、`Persistence`、`Meta.*Container`、`DmEntityHelper`、`EntityData`、`EEntityType`、`DmLineTypeTable::Continuous` 全部为零；第 7.1 节命令全绿 + 第 7.2 节人工走查通过；更新进度表与第 8 节终局记录。

---

## 7. 全链路验证规范与终局人工验收清单

### 7.1 每个会话收尾必跑的自动化验证命令（Windows PowerShell 5.1）

```powershell
python tools/check_layering.py
cmake --build --preset Release
cmake --install build/Release --config Release
$env:YICAD_GS_VERIFY="1"; $env:YICAD_UNDO_VERIFY="1"; $env:QT_FORCE_STDERR_LOGGING="1"
ctest --test-dir build/Release -C Release --output-on-failure
```

全部 8 个 CTest 目标（`test_math`、`test_geometry`、`test_graphics`、`test_persistence`、`test_interaction`、`test_render`、`test_render_vulkan`、`shader_toolchain`）必须全绿，且除蓄意负向测试外零写屏障漏登与零 GS 修订号校验告警。

> **注意**：`test_render` 与 `test_render_vulkan` 使用 Mesa 软件光栅化进行逐像素基线对比。本次重构是**纯架构重构，不改变任何渲染语义**，如出现像素差异必须查明根因，**严禁随意使用 `YICAD_RENDER_UPDATE_BASELINE=1` 覆盖基线**。

### 7.2 终局安装版人工走查清单（`build/Release/bin/YiCAD.exe`）

> **验收结果**：以下 5 项均已于 2027-01-02 在安装版 `build/Release/bin/YiCAD.exe` 人工走查通过。

1. 启动安装版程序，新建图纸并绘制直线、圆、圆弧、椭圆、射线、构造线、多段线、样条、点、填充、单行文字、多行文字、各类型标注与引线。
2. 测试切弧（选中直线与多段线）、两切圆/三切圆、倒角、圆角、修剪、延伸、打断、偏移、炸开。
3. 验证图层/线型/颜色（`ByLayer`、`ByBlock`、真彩色）、块创建/嵌套块/阵列块参照/块编辑器（进入、保存、放弃、撤销/重做）与多行文字在位编辑。
4. 保存为全新 `.ycd` 格式 → 关闭重开 → 验证全部实体、颜色、线型比例、文字样式、标注样式、块与 XData 完整无损；测试 DXF 导出与重新导入。
5. 加载 `demo_plugin`，放置、修改、保存、重开自定义实体（含插件缺失场景下的 `DmProxyEntity` 代理显示与允许的变换）。

---

## 8. 分会话实施记录表（交接日志）

> 每次会话完成并通过第 7.1 节验证后，**必须在此追加一行**。请务必写清楚**实际偏差与新增/重命名的关键文件路径与符号名**，下一个零上下文 AI 会话依赖此表继续推进。

| 会话 | 日期 | 提交 | 完成情况与实际偏差（供下一会话接手参考） | 验证结果 |
|---|---|---|---|---|
| 基线 | 2027-01-01 | `787655d` | 方案定稿，尚未开始实施 S0 | — |
| S1 | 2027-01-01 | `95dc8a6` | 1. 新增 `YiCAD/src/base/core/HashCombine.h` 迁出 `hash_combine` 与 `MAKE_HASHABLE`；2. `DmColor` 重构为 8B `constexpr` 非多态可平凡拷贝纯值类型（新增 `DmColorMethod`：`Rgb`/`ByLayer`/`ByBlock`，`byLayer()`/`byBlock()`/`fromRgb()`，`DM::indexColors[256]` 改为 `inline constexpr`，移除 `TYPESYSTEM`、`DmColor(unsigned int)`、死 `saveStream`/`restoreStream*` 与自定义拷贝/赋值），`std::hash<DmColor>` 纳入 `alpha` 与 `method`；3. `DmPen` 移除 `: public DmFlags`、`DmPen(unsigned int)` 与虚析构，改为非多态可平凡拷贝纯值类型，新增 `m_valid`、`isValid() const noexcept`、`setValid(bool)` 与静态工厂 `DmPen::invalid()`，修复 `operator==` 与 `std::hash<DmPen>` 区分 `m_valid`，移除 `DmChar.cpp:857` 补丁；4. `DmDocument` 与 `Preview` 移除 `: public DmFlags` 实现零基类；`DmObject` 改为直接继承 `Persistence`（移除 `DmObjectBaseState::flags`、拷贝/赋值与流中的旧 `flags` 字节），删除 `DmBlock.cpp` 无用 `setFlags(getFlags())`、`DmSystem.cpp` 中 `DmFlags::initialize()`、`Datamodel.h` 中 `DM::Flags`、`DmTextStyle.h` 无用 `#include "DmFlags.h"` 并删除 `DmFlags.h/.cpp`（`YiCAD/CMakeLists.txt` 注释同步清理）；5. `DmEntity` 用显式 `m_visible`、`m_processed` 与 `isVisibleSelf()` 取代位标志（同步更新 `DmEntityBaseState`），`GsModel.cpp:1193` 切至 `!e->isVisibleSelf()`，`DmBlockReference.cpp:296` 切至 `isVisibleSelf()`，`DmHatch.cpp` 与 `DmEntityContainer.cpp` 移除无实际触发的 `FlagTemp`；6. 全仓替换 `DM::FlagByLayer`/`FlagByBlock`/`FlagInvalid` 与 `UIColorBox.cpp` 的 `resetFlags()`；7. 新增/更新测试：`tests/persistence/test_persistence_roundtrip.cpp` 新增 `ValueTypes.颜色与画笔为非多态可平凡拷贝值类型`、`ValueTypes.画笔相等与哈希区分有效性`、`TypeSystemHierarchy.对象基类直接继承Persistence`、`PersistenceRoundTrip.隐藏实体往返保持自身可见性`；`tests/persistence/test_memento.cpp` 补充 `isVisibleSelf()`/`isProcessed()` 备忘录往返断言；`tests/persistence/test_persistence_document.cpp` 新增 `OcdDocumentRoundTrip.隐藏实体导出再导入保持自身可见性`。**偏差说明**：(a) `DmColor` 构造函数与 setter 保留 `int` 参数并经 `clampChannel` 夹紧到 `[0, 255]`，避免全仓 `QColor::red()` 等调用点窄化告警，且所有 RGB setter 自动将 `m_method` 置为 `Rgb`；(b) `GiStream::kVersion` 升至 `3`（`GiStream.h/.cpp` 颜色改按 `DmColorMethod` + 4 个 `uint8_t` 写出/读回）；`DmLayer::saveStream/restoreStream` 改为直接序列化 `DmColor` 字段；`DmEntity::saveStream/restoreStream` 在 `m_lineTypeScale` 后显式写出/读回 `m_visible`；(c) `DmPen::invalid()` 内部仍保留 `lineType = DmLineTypeTable::Continuous`，以兼容 S10 前未判空的旧流序列化路径；(d) `UIColorBox::slotColorChanged` 移除前置 `resetFlags()`，顺带修复打开自定义色对话框后取消会丢失随层/随块状态的问题；(e) `DmColor.h` 与测试注释中一并清除 `DmFlags` 字样，确保 `git grep DmFlags` / `DM::Flag` 在 `YiCAD/`、`plugins/`、`tests/` 下均为零匹配（exit 1）。 | `git grep DmFlags` 与 `git grep DM::Flag`（`YiCAD/`、`plugins/`、`tests/`）均零残留（exit 1）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 均零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**，零写屏障/修订号校验告警（`test_math` 0.50s、`test_geometry` 0.91s、`test_graphics` 0.87s、`test_persistence` 1.47s、`test_interaction` 2.90s、`test_render` 108.31s、`test_render_vulkan` 86.78s、`shader_toolchain` 2.31s；总耗时 204.07s）。 |
| S2 | 2027-01-01 | `b1a0c89` | 1. 新增 `YiCAD/src/model/document/DmHandle.h`（8B 聚合体、大写十六进制 `toHexString()` / 严格 `fromHexString()`、`std::hash<DmHandle>`）、`DmObjectId.h/.cpp`（`DmObjectStub`、8B 非多态可平凡拷贝 `DmObjectId`、纯只读 `resolve<T>()`/`resolveIncludingErased<T>()`、`isNull()`/`isValid()`/`isErased()`/`handle()`/`document()`、`DmTypedId<T>` 及 `std::hash` 特化）与 `DmHandleTable.h/.cpp`（`std::deque<DmObjectStub>` 稳定桩池、`bindNew`/`getOrCreateStub`/`bindHandle`/`findByHandle`/`detachDestroyed`/`unbindObject`）；2. `DmObject` 以 `m_objectId` 替换 `m_ulID`，提供 `getId()`/`objectId()`/`handle()`/`resetId()`，移除 `getIdRef()`，`saveStream`/`restoreStream` 改写/读 `uint64_t` 持久句柄并经 `bindHandle` 绑定；友元改为 `DmHandleTable` 与 `DmChangeTracker`；3. `DmDocument` 将 `DmHandleTable m_handleTable` 置于**第一个私有成员**确保最后析构，提供 `handleTable()` 与两个 `const` 重载 `findObject(DmObjectId)` / `findObject(DmHandle)`（拦截跨文档 ID 并使用 `resolveIncludingErased()` 供 Undo/审计路径）；4. 重构 6 张表（`EntityTable`、`DmLayerTable`、`DmLineTypeTable`、`DmTextStyleTable`、`DmDimensionStyleTable`、`DmBlockTable`）及 `TableBase.h`/`SpacialSearchTree.h`：映射键与 `find`/`remove` 切至 `DmObjectId`，`add`/`add_direct` 统一经 `bindNew` 绑定（`DmDimensionStyleTable::addArrowBlock` 与 `DmDocumentTransfer::block` 移除冗余前置分配），`remove_direct`/`destroyObject`/`clear_direct` 严格在 `m_searchTree.remove(obj)` 之后调用 `detachDestroyed(id)` 再 `delete obj`；5. 全仓迁移消费者：`21` 处 `m_ulID = DmId()` 改为 `resetId()`；`DmMemento.h` 与 `DmUndoManager.h/.cpp` 切至 `DmObjectId`（日志输出十六进制句柄）；**7 处 Memento 还原点**（`DmEntity.cpp`、`DmLayer.cpp`、`DmDimension.cpp`、`DmDimensionStyle.cpp`、`DmLeader.cpp`、`DmText.cpp`、`DmMText.cpp`）将 `id.isValid() && doc` 改为 `!id.isNull() && doc`，防止已 GC 销毁对象的 Stub 被误回退为悬空 `fallback` 指针；`MetaLayers.cpp` 改用十六进制句柄读写与 `bindHandle`（先 `setDocument`）；`DmCustomEntity::readRecord` 在恢复失败 `delete entity` 前调 `unbindObject` 以便代理复用同一 Stub；`FindClosedRegion.h`、`SelectionSet`、`HiddenSet`、`HighlightSet`、`ContextResolver`、`DirectEntityExecutor`、`AIPipeline`、`InfoSelectedCommand`、`HostApi.cpp` 全面迁至 `DmObjectId`；删除 `DmId.h/.cpp` 与 `DmIdManager.h/.cpp`；6. 新增 `tests/persistence/test_object_id.cpp`（登记至 `tests/persistence/CMakeLists.txt`），覆盖静态契约、十六进制往返、单调跨表分配、前向 Stub 预建后绑定、逻辑删除与物理销毁及防 ABA 复活、冲突保护、跨文档隔离、强类型解析、二进制句柄往返与 20,000 个 Stub `std::deque` 扩容地址稳定；更新 `test_selection_set.cpp`（新增 8B ID 增删撤销与 GC 剔除用例）、`test_block_edit_undo.cpp`、`test_memento.cpp`、`test_persistence_custom.cpp`、`test_persistence_document.cpp`、`test_undo_manager.cpp`、`test_modify_commands.cpp`、`test_geometry_curve_split.cpp` 与 `OcdSampleDocument.h`。**偏差说明**：(a) `DmHandleTable::detachDestroyed()` 同时从 `m_byHandle` 抹除键并置 `stub->object = nullptr`（保留 Stub），确保同号句柄再绑定时创建新 Stub，旧 `DmObjectId` 永不发生 ABA 复活；(b) `DmHandleTable::bindHandle()` 增加活跃句柄冲突保护（记录警告并改配新句柄），防止二次导入时未清空的自定义线型被覆写；(c) 新增 `DmHandleTable::unbindObject()` 供 `DmCustomEntity::readRecord` 失败降级为代理时无缝复用前向 Stub；(d) `DmObject::getId()`/`DmHandle` 严格按值 8B 返回，删除已无必要的大对象引用接口 `getIdRef()`；(e) 跨文档存盘重读测试（`test_block_edit_undo.cpp`、`test_memento.cpp`、`test_persistence_custom.cpp`、`test_persistence_document.cpp`）按双层 ID 语义改比持久 `DmHandle` 并用 `findObject(DmHandle)` 查找；(f) 严守 S2 禁区，未改动实体内跨表裸指针成员（留给 S3）、`DmAtomicEntity`、`Persistence` 与 `DmVector`。 | `git grep` 检查 `DmId`/`DmIdManager`/`m_idManager`/`m_ulID`/`getIdManager`/`assignID`/`removeID`/`isExistGUID`/`ENTITIESIDMAP` 零残留（exit 1）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 均零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**，零写屏障/修订号校验告警（`test_math` 0.42s、`test_geometry` 1.00s、`test_graphics` 0.96s、`test_persistence` 1.59s、`test_interaction` 3.07s、`test_render` 110.13s、`test_render_vulkan` 87.79s、`shader_toolchain` 2.33s；总耗时 207.32s）。 |
| S3 | 2027-01-01 | `4f250c6` | 1. **XData 上移 `DmObject` & 清理 `DmMemento.h`**：将 `m_varList` 与 `getUserDefVar`/`getAllKeys`/`setUserDefVar`（`insert_or_assign`）/`delUserDefVar` 从 `DmEntity` 上移至 `DmObject`（同步更新 `DmObjectBaseState`/`DmEntityBaseState` 及 `DmBlock`/`DmLineType`/`DmTextStyle`/`DmDimensionStyle` 拷贝保留 XData）；彻底删除 `DmObjectRef<T>`、`makeDmObjectRef<T>()` 与 `DmDimStyleRefs`；2. **消灭静态全局线型 & `DmPen` 强类型化**：删除 `DmLineTypeTable::Continuous`/`DashLine`/`deleteStaticLineTypes()`（含 `ApplicationWindow.cpp` 析构调用）；`DmLineTypeTable` 缓存 `m_byLayerId`/`m_byBlockId`/`m_continuousId`，新增 `byLayerId()`/`byBlockId()`/`continuousId()` 及纯只读 O(1) 静态方法 `isByLayer(DmTypedId<DmLineType>)`/`isByBlock(DmTypedId<DmLineType>)`；`DmPen` 将 `DmLineType* lineType` 替换为 `DmTypedId<DmLineType> m_lineTypeId`（保留 `static_assert(!is_polymorphic_v)` 与 `is_trivially_copyable_v`，新增 `lineTypeId()`/`setLineTypeId()` 并将 `getLineType()` 改为只读解引用）；3. **全仓跨表引用 `DmTypedId<T>` 化**：4 张符号表（`DmLayerTable`/`DmTextStyleTable`/`DmDimensionStyleTable`/`DmBlockTable`）的 `add_direct` 确保 `e->setDocument(m_pDoc)`；`DmLayer`（`lineTypeId()`/`setLineTypeId()`/`setDocument` 自动填 `continuousId()`）、`DmEntity`（`m_layerId`、`layerId()`/`virtual setLayerId()`/`layer()`，`DmPolyline` 覆写 `setLayerId` 传播子实体）、`DimVars.h`（`dimLineTypeId`/`boundLineTypeId`/`textStyleId` 及 `fillUnsetLineTypes` ID 重载）、`DmDimensionStyle`、`DmDimension`（`dimStyleId`）、`DmLeader`（`dimStyleId`）、`TextData`/`MTextData`（`m_textStyleId`）、`DmText`/`DmAttribute`/`DmAttributeDefinition`/`DmMText`、`DmBlockReference`（将 `mutable DmBlock* block` 改为 `DmTypedId<DmBlock> m_blockId`，彻底消除 `getBlockForInsert() const` 并发写竞态，`getName()` 优先取活块名）、`DmDependencyPropagator`、`HostApi.cpp:1935`、`BlockFileCommands.cpp`、`UIDimStyleListBox.cpp`、`DirectEntityExecutor.cpp`、`MetaLayers.cpp` 及各流 `saveStream`/`restoreStream` 判空保护均完成迁移；4. **`DmDocumentTransfer` 与 GI/GS/插件运行时联动**：`DmDocumentTransfer` 新增 `layerId`/`lineTypeId`/`textStyleId`/`dimStyleId`/`blockId`；`IGiSubEntityTraits`、`GiByBlockTraits::lineTypeId`、`GiStream`（`Reference` 改为 public 并含 `DmObjectId objectId`，`remapReferences` 新增可选 `mapObjectId` 回调）、`DmGiReferenceCodec`、`DmCustomEntity::NullReferenceCodec`、`DmProxyEntity`、`DmGiExplode`、`GsCompiler`、`GsModel`（`readLayers`/`readLineTypes` 转为 O(1) ID 解析）与 `PluginGi` 同步迁移；5. **测试适配与新增 S3 专项测试**：适配 `OcdSampleDocument.h`、`test_geometry_curve_split.cpp`、`test_geometry_document_transfer.cpp`、`GiTextDump.cpp`、`test_graphics_text.cpp`、`test_graphics_stream.cpp`（`GiStreamFixture` 改由 `DmDocument` 持有并注册图层/线型）、`test_graphics_custom.cpp`、`test_graphics_entities.cpp`、`test_plugin_entity.cpp`、`test_command_dispatch.cpp`、`test_document_lifecycle_events.cpp`、`test_ui_refresh_scheduler.cpp`、`test_modify_commands.cpp`、`test_memento.cpp`、`test_persistence_document.cpp`、`test_render_linetype.cpp`；在 `tests/persistence/test_object_id.cpp` 新增 `跨表引用在重命名与撤销及彻底销毁下零悬空`、`符号表记录支持XData读写与克隆和撤销重做`、`多线程并发只读解析DmTypedId无竞态`；在 `tests/render/test_render_incremental.cpp` 新增 `多线程GsModel编译与跨表引用增量变更零偏差`（320 实体跨网格并发录制/编译 + 图层/线型/块重命名及修改/删除 + Undo/Redo 零像素偏差）。**偏差说明**：(a) 新增 `DmText::updateWithStyle(DmTextStyle*)` 以支持 `DmTextStyle::getPreview` 使用未入库临时样式对象；(b) `DmText`/`DmMText`/`DmDimensionStyle`/`DmChar`/`DmMTextLine`/`DmMTextParagraph` 沿实体父链取所属文档的 `continuousId()`，无文档内部字形/图元用空 `DmTypedId<DmLineType>{}`；(c) `DmDocument::m_activePen` 在建文档时以 `m_LineTypeTable->byLayerId()` 初始化；(d) `GiStream::Reference` 移至 `public` 以免将 `GiStream.cpp` 匿名命名空间中的 `StreamWriter` 声明为友元；(e) `DmChar.cpp`/`DmMTextLine.cpp`/`DmMTextParagraph.cpp`/`UIDlgEditAttributes.cpp` 补齐 `#include "DmDocument.h"`（及 `DmLineTypeTable.h`）；(f) 严守 S3 禁区，未改 `DmVector`、`EntityData`、`EEntityType`、`DmAtomicEntity`、`Persistence`、伪实体、`DmEntityContainer` 与插件 C ABI v4 签名；未改动任何渲染基线图像。 | 5 项零残留 grep（`DmLineTypeTable::Continuous`/`DmLineTypeTable::DashLine`/`deleteStaticLineTypes`/`DmObjectRef`/`DmDimStyleRefs`）均 0 匹配（exit 1）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**，零写屏障/修订号校验告警（`test_math` 0.48s、`test_geometry` 0.88s、`test_graphics` 0.84s、`test_persistence` 1.40s、`test_interaction` 2.98s、`test_render` 112.18s、`test_render_vulkan` 88.19s、`shader_toolchain` 2.26s；总耗时 209.23s）。 |
| S4 | 2027-01-02 | `6305244` | 1. 更新 `YiCAD/CMakeLists.txt`：将 `src/base/geometry/ge` 加入 `yicad_collect_sources(BASE ...)` 与 `target_include_directories(YiCadBase PUBLIC ...)`；2. 在 `YiCAD/src/base/geometry/ge/` 新增完整 3D 纯数学值类型几何内核（全局命名空间、零虚表、零 `bool valid`、`static_assert` 校验非多态/平凡可拷贝/字节大小）：`GeTol.h`（`kGePi`/`kGeTwoPi`/`kGeHalfPi`、`GeTol`、`geNormalizeAngle`/`geNormalizeAngleSigned`/`geIsAngleInRange`）、`GeVector3d.h/.cpp`（含 `arbitraryAxisBasis` AutoCAD 任意轴算法，阈值 `1/64`，及 Rodrigues `rotateBy`）、`GePoint3d.h/.cpp`（严格区分点与向量，不提供 `Point + Point`）、`GePlane.h/.cpp`（`kXYPlane`/`kYZPlane`/`kZXPlane`、投影/镜像/共面/平行/正交）、`GeMatrix3d.h/.cpp`（4×4 行主序、列向量语义、OCS↔WCS `planeToWorld`/`worldToPlane`、伴随转置 `transformNormal`、列主元高斯-若尔当 `tryInverse`、`isSimilarity`/`isPlanarSimilarity` 与 QR/Gram-Schmidt `decomposeAffine` / `GeAffineDecomp`）、`GeBox3d.h/.cpp`（显式 `m_empty`）、`GeLinear3d.h/.cpp`（`GeLine3d`/`GeRay3d`/`GeLineSeg3d`）、`GeCircArc3d.h/.cpp`（`GeCircle3d`/`GeCircArc3d`，精确 3D 闭式包围盒、负凸度自动翻法向、`transformBy` 镜像保持起终点及参数映射）、`GeEllipse3d.h/.cpp`（16 点复合 Gauss-Legendre 积分弧长、多初值阻尼 Newton 最近点、支持非等比缩放/错切/镜像的共轭半轴正交化 `transformBy`）、`GePolyline2d.h/.cpp`（`GePolylineVertex` + OCS `normal`/`elevation` + 凸度 + 含弓形有向面积 + 镜像按法向手性翻转凸度）、`GeNurbsCurve3d.h/.cpp`（Piegl & Tiller 算法 A2.1/A2.2/A2.3/A4.2、有理 NURBS 与自适应 3D 弦高细分）、`GeTriangle3d.h/.cpp`（重心坐标与 Voronoi 区域精确最近点）、`GeCurve3d.h`（汇总头）、`GeInterop.h`（与 `DmVector`/`DmRect`/`DmVectorSolutions` 的临时桥接，供 S12A/S12B 清理）、`GeIntersect.h/.cpp`（`GeIntersectPoint`/`GeIntersectResult` 及线/射线/线段/平面/圆/圆弧/椭圆/多段线两两求交，含精确相切 `isTangent`、重合 `isOverlap` 与非共面 3D 求交）、`GeOffset.h/.cpp`（统一约定沿 `T × planeNormal` 偏移为正，含 `offset`、`offsetParallelPoints` 与 `offsetToward`）；3. 新增 `tests/geometry/test_ge_kernel.cpp`（登记至 `tests/geometry/CMakeLists.txt`），共 15 个 `GeKernel.*` 用例，覆盖静态契约、代数律、任意轴边界、矩阵/OCS/仿射分解/法向变换、空盒与旋转、曲线求值/导数/弧长/最近点/包围盒/变换、精确相切/重合/非共面求交、曲线偏移符号与椭圆平行曲线、以及 `GeInterop` 往返。**偏差说明**：(a) `GeIntersect::intersectCoplanarEllipses` 内部采用第一椭圆单位圆空间中的隐式二次型三角扫描（720 采样 + 变号二分 + 极值重根二分捕捉精确相切），未直接调用旧 `QuarticEquation`；首轮测试发现重合判定误将 `q.F` 与 `0.0` 比较（应为 `q.F + 1.0`，因单位圆方程为 `x^2 + y^2 - 1 = 0`），已修复；(b) `GeKernel.椭圆积分弧长渐屈线最近点与任意仿射变换` 首轮估算距离 `2.912` 与精确解 `2.8835257250072766` 有偏差，已改为同时验证一阶正交条件 `(cp - inside)·firstDeriv == 0` 与 3,600 点密集采样全局最优性；(c) `GeOffset::offset(GePolyline2d, ...)` 遇负凸度圆弧子段时自动取反弧段偏移距离，确保全局统一沿 `T × poly.normal()` 偏移；(d) `GeIntersect::intersect(const GePolyline2d&, const GeCircle3d&, ...)` 内部改调 `swapParams(intersect(circle, *arc, tol))` 复用已有重载；(e) 严守 S4 禁区，未修改 `src/base/` 中任何既有文件及 `model/`、`render/`、`application/`、`ui/`、`extensions/`、`shell/`、`plugins/` 或任何渲染基线（新 `Ge*` 文件零编译告警）。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误（新文件零告警）；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**，零写屏障/修订号校验告警（`test_math` 0.41s、`test_geometry` 1.07s、`test_graphics` 1.01s、`test_persistence` 1.55s、`test_interaction` 3.24s、`test_render` 109.53s、`test_render_vulkan` 87.01s、`shader_toolchain` 2.20s；总耗时 206.04s）。 |
| S5 | 2027-01-02 | `a7dfdc6` | 1. **提取纯枚举头并清理死数据类**：新增 `YiCAD/src/model/entity_data/DmEntityEnums.h`（收编 13 个非 `EEntityType` 枚举，更新 `MTextEditCmd.h` 与 `UIMTextOptions.h`），删除 `EntityData.h/.cpp`、`EntityDataDef.h`、`BlockReferenceData.h/.cpp` 以及零调用死目录 `YiCAD/src/model/entity_data/dimension/`（共 16 个文件）并同步清理 `YiCAD/CMakeLists.txt`；2. **19 个在用 `*Data` 非多态 `Ge*`/OCS 化**：WCS 数据类（`LineData`/`PointData`/`RayData`/`XLineData`/`SplineData`/`LineStripData`/`TriangleData`）与 OCS 平面数据类（`CircleData`/`ArcData`/`EllipseData`/`PolylineData`/`SolidData`/`ImageData`/`HatchData`/`RegionData`/`TextData`/`MTextData`/`AttributeData`/`AttributeDefinitionData`）全部移除 `: public EntityData` 与 `m_eType`，几何字段切至 `GePoint3d`/`GeVector3d`/`GeTriangle3d`，OCS 类统一增加 `m_normal = GeVector3d::kZAxis` 与 `m_elevation = 0.0`；内嵌结构体 `DmBlockReferenceData`、`DmDimensionData`、`DmLeaderData` 同步增加 `normal`/`elevation` 并在 `DmBlockReference`/`DmDimension`/`DmLeader` 提供访问器；3. **`GiTransform` 与 `DmEntity` 统一变换接口与包围盒**：`GiTransform` 新增 `toGeMatrix3d()`/`fromGeMatrix3d()`；`DmEntity` 移除 `class EntityData;` 前向声明，以 `GeBox3d m_bounds` 与 `const GeBox3d& boundingBox() const` 替换 `minV`/`maxV`（暂保留薄包装 `getMin()`/`getMax()`/`getWidthHeight()`/`isInWindow()` 兼容外部调用至 S12），新增 `virtual bool transformBy(const GeMatrix3d& xform) = 0;`、`isValidTransform()`、`transformOcsPlane()`，将 `move`/`rotate`/`rotateAngle`/`scale`/`mirror` 转为调用 `transformBy` 的非虚便捷包装；4. **全部 31 个 `DmEntity` 子类与自定义/代理/插件实体适配**：完成 `DmLine`/`DmPoint`/`DmRay`/`DmXline`/`DmConstructionLine`/`DmCircle`/`DmArc`/`DmEllipse`/`DmSolid`/`DmImage`/`DmPolyline`/`DmSpline`/`DmHatch`/`DmRegion`/`DmLineStrip`/`DmTriangle`/`DmEntityContainer`/`DmBlockReference`/`DmDimension`/`DmDimLinear`/`DmDimAligned`/`DmDimAngular`/`DmDimRadial`/`DmDimDiametric`/`DmLeader`/`DmText`/`DmMText`/`DmChar`/`DmCharTemplate`/`DmMTextLine`/`DmMTextParagraph`/`DmCustomEntity`/`DmProxyEntity`/`DmPluginEntity` 及测试实体 `SamplePipeEntity`/`UnexpandedPolyline`（`test_draw_curve_commands.cpp`）的 `transformBy(const GeMatrix3d&)` 与 `m_bounds` 迁移；移除 `DmCustomEntity::transformBy(const GiTransform&)` 中的 5 步 Blinn SVD 分解与 `isZeroAngle`，改为直接转发 `xform.toGeMatrix3d()`；5. **`SpacialSearchTree` 切换 `GeBox3d`**：移除 `SearchTreeBoundingBox`，改从 `entity->boundingBox()` 读取并存储 `GeBox3d`，新增 `search(const GeBox3d&, ...)`、`nearest(const GePoint3d&, ...)`、`std::optional<GeBox3d> bounds() const` 并保留 2D `DmVector` 重载至 S12A；6. **新增测试**：新建 `tests/geometry/test_entity_transform.cpp`（10 个 `EntityTransform.*` 用例，登记至 `tests/geometry/CMakeLists.txt`），并在 `tests/persistence/test_memento.cpp` 新增 `MementoTest.OCS法向与高程经备忘录与UndoRedo往返无损`。**偏差说明**：(a) 全仓审计确认 `BlockReferenceData` 与 `entity_data/dimension/` 整个目录（共 9 个类）零调用后直接删除而非迁移死代码；(b) `DmEntity::scale(center, factor)` 对 2D 调用传入 `factor.z == 0` 做保护（`sz = (|factor.z| > 0) ? factor.z : 1.0`），确保 3D 缩放矩阵非奇异；(c) `DmPolyline::transformBy` 区分纯直线多段线（允许任意非奇异仿射变换）与含弧/凸度多段线（要求平面相似变换）；(d) `DmBlockReference::update()` 修复仅判 `sx > sy` 的不对称问题（改为 `std::fabs(std::fabs(sx) - std::fabs(sy))`），并在非均匀缩放圆弧转椭圆时改用 `getStartAngleNormal()`/`getEndAngleNormal()`；(e) `DmDimension`/`DmLeader` 的 `transformBy` 增加 `if (getDocument()) update(); else calculateBorders();` 保护，使未入库实体也可安全变换；(f) `SamplePipeEntity.h` 显式补充 `using DmCustomEntity::transformBy;`，避免覆盖 `GeMatrix3d` 版本后隐藏 `DmCustomEntity::transformBy(const GiTransform&)`；(g) 顺带修复迁移中暴露的 6 个既有缺陷：`DmRay::move` 未平移基点、`EllipseData` 构造函数忽略 `normal`、`ImageData` 成员（`m_length`/`m_pFirst`/`m_iHandle`/`m_iBrightness`/`m_iContrast`/`m_iFade`）未初始化与 5 个死 `setDraw*` 声明、`DmDimLinear::rotate` 对 `data.angle` 双重累加、`DmMText::rotate`/`scale` 误用角度与按 `factor.x` 缩放角度；(h) 严守 S5 禁区，未修改 `DmAtomicEntity`、`DmSymbolTable`、`DmEntityContainer` 继承关系、`Persistence`/`Meta*Container`、插件 C ABI v4、外部 `DmVector` 调用点或任何渲染基线图像。 | `git grep -n -E 'EEntityType|public EntityData|EntityDataDef|EntityData\.h' -- YiCAD/ plugins/ tests/` 零匹配（exit 1）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**，零写屏障/修订号校验告警（`test_math` 0.47s、`test_geometry` 1.03s、`test_graphics` 0.99s、`test_persistence` 1.56s、`test_interaction` 3.06s、`test_render` 108.71s、`test_render_vulkan` 86.99s、`shader_toolchain` 2.22s；总耗时 205.05s）。 |
| S6 | 2027-01-02 | `6771b24` | 1. **新增 `Ge*` 转换辅助与参数化 3D `DmCurve` 基类**：`PolylineData` 新增 `toGePolyline2d()`、`SplineData` 新增 `toGeNurbsCurve3d()`；新建 `YiCAD/src/model/entity/DmCurve.h/.cpp`（`TYPESYSTEM_SOURCE_ABSTRACT(DmCurve, DmEntity, 0)`，含 `isClosed`/`isPeriodic`/`hasStartPoint`/`hasEndPoint`/`startParam`/`endParam`/`pointAtParam`/`paramAtPoint`/`firstDeriv`/`length`/`startPoint`/`endPoint`/`isPlanar`，并从 `DmEntity`/`DmAtomicEntity` 迁入 `getLength`/`getStartpoint`/`getEndpoint`/`getDirection1`/`getDirection2`/`getTangentPoint`/`getTangentDirection`/`getQuadratic`/`isTangent`/`offset`/`offsetTwoSides`/`moveStartpoint`/`moveEndpoint`/`trimStartpoint`/`trimEndpoint`/`getTrimPoint`/`canSplit`/`canSplitAtPoint`/`splitAt`/`splitBetween` 与 `validateSplit*`/`applySplitSegmentAttributes`/`planeForLinear`）；精简 `DmEntity.h/.cpp`（移除上述曲线虚函数、`class Quadratic;` 及 `Quadratic.h`，`getNearestEndpoint` 默认返回无效点与 `DM_MAXDOUBLE`）；2. **8 个曲线实体归位 `DmCurve`、3 个非曲线实体归位 `DmEntity`**：`DmLine`/`DmArc`/`DmCircle`/`DmEllipse`/`DmRay`/`DmXline`/`DmPolyline`/`DmSpline` 改为 `: public DmCurve`（`TYPESYSTEM_SOURCE(..., DmCurve, 0)`）并完整实现参数化 3D 曲线接口（含 `DmSpline::paramAtPoint` 与 3D 共面判定 `isPlanar`）；`DmPoint`/`DmSolid`/`DmImage` 改为直接 `: public DmEntity`（`DmImage` 补全 `TYPESYSTEM_HEADER`/`TYPESYSTEM_SOURCE(DmImage, DmEntity, 0)`、默认构造与 `DmSystem::entityInitialize()` 中的 `DmImage::initialize()`）；`DmLineStrip` 暂移除 `getStartpoint`/`getEndpoint` 的 `override`；`DmEntityContainer::getLength()` 移除 `override` 并按 `yicad_dynamic_cast<const DmCurve>` 分派；`DmSystem.cpp` 替换为 `DmCurve::initialize()`；3. **迁移全部调用方与算法**：`Quadratic` 参数改为 `const DmEntity*`；`CurveTrim`、`Information`、`FindClosedRegion`、`DrawArcTangentialCommand`、`DrawCircleTan2Command`、`DrawCircleTan3Command`、`DrawLineOrthTanCommand`、`DrawLineTangent1Command`、`ModifyBevelCommand`、`ModifyRoundCommand`、`ModifySplitHelpers.h`、`ModifyCutCommands`、`ModifySingleOffsetCommand`、`InfoTotalLengthCommand` 全部切至 `DmCurve` / `yicad_dynamic_cast<DmCurve>`（`DmCircle::createTan2/createTan3/testTan3` 参数改为 `const std::vector<DmEntity*>&`）；4. **合并 `DmConstructionLine` 并删除 4 个旧文件**：`DimAlignedTool`/`DimLinearTool`/`DmDimAligned`/`DmDimLinear`/`DmDimension` 改为直接使用 `GeLine3d` 投影/距离；`EntityTable` 改用 `DmXline(nullptr, XLineData(coord, direction))`；`DmHatch` 移除无用 `#include`；`ContextResolver` 将 `"construction_line"` 映射至 `DM::EntityXline` / `"DmXline"`；清理 `DmEntityHelper.cpp`/`FilterOcdIO.cpp`/`Datamodel.h` 中 `DM::EntityConstructionLine`；删除 `DmAtomicEntity.h/.cpp` 与 `DmConstructionLine.h/.cpp`；5. **测试更新与新增 `test_curve_interface.cpp`**：新建 `tests/geometry/test_curve_interface.cpp`（登记至 `tests/geometry/CMakeLists.txt`），覆盖 8 曲线/非曲线继承层次、参数域/求值/数值导数/切向/弧长/平面性（含 CW `-Z` 圆弧/椭圆弧、跨 0° 圆弧多段线、非共面 3D 样条、无限构造线偏移与多态打断）；更新 `test_entity_transform.cpp`、`test_geometry_spatial_query.cpp`、`test_graphics_entities.cpp`、`test_graphics_custom.cpp`、`test_memento.cpp`、`test_persistence_roundtrip.cpp`、`test_geometry_curve_split.cpp`、`test_modify_commands.cpp` 与 `test_draw_curve_commands.cpp`。**偏差说明**：(a) `DmPolyline::getLength()` 与 `DmEllipse::getLength()` 改为直接委派 `length()`，顺带修复 2 个既有计算缺陷：`DmPolyline::getLength()` 跨 0° 圆弧角度差错误、`DmEllipse::getEllipseLength()` 向 `boost::math::ellint_2` 误传 `k = 1 - ratio^2`（应为离心率 `e = sqrt(1 - ratio^2)`，偏差约 9%）；(b) `DmXline` 新增 `offset()` 与 `getTangentDirection()` 并保护零长方向；合并为 `DmXline` 后修复原无限构造线仅以两个定义点建包围盒的缺陷，因此 `SpatialQueryTest.圆心在包围盒外的圆弧不再凭圆心成为最近实体` 中全量扫描参考值由 `(0, 0)` 更新为真实交点 `(0, 100)`，而 `table->getNearestVirtualIntersection` 仍返回 `(0, 20)`；(c) `DmPoint` 保留非虚 `isTangent(const CircleData&)` 供 `DrawCircleTan3Command` 调用并移除冗余的 `getStartpoint`/`getEndpoint`/`moveStartpoint`；(d) `DrawArcTangentialCommand` 放宽为接受任意有限开放 `DmCurve`（`DmPolyline` 现已合法继承 `DmCurve`，非曲线 `DmPoint` 与闭合曲线 `DmCircle` 安全拒绝）；`ModifyRoundCommand::computeFillet` 校验 `offset()` 返回值，避免对不支持偏移的 `DmCurve`（如 `DmSpline`）产生零偏移圆角；(e) `DmCurve::splitBetween` 与 `CurveTrim` 在多态段上使用 `yicad_dynamic_cast<DmCurve>` 后再调用 `splitAt`；(f) 严守 S6 禁区，未改动 `DmEntityContainer` 继承关系、`DmSymbolTable`、`Persistence`/`Meta*Container`、插件 C ABI v4、外部 `DmVector` 调用点或任何渲染基线图像。 | `git grep -n -E 'DmAtomicEntity|DmConstructionLine|EntityConstructionLine' -- YiCAD/ plugins/ tests/` 零匹配（exit 1）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**，零写屏障/修订号校验告警（`test_math` 0.48s、`test_geometry` 0.88s、`test_graphics` 0.85s、`test_persistence` 1.40s、`test_interaction` 2.92s、`test_render` 109.37s、`test_render_vulkan` 87.61s、`shader_toolchain` 2.22s；总耗时 205.75s）。 |
| S7 | 2027-01-02 | `2d11b03` | 1. **新增符号表基类与泛型模板**：在 `YiCAD/src/model/table/` 新建 `DmSymbolTableRecord.h/.cpp`（`TYPESYSTEM_SOURCE_ABSTRACT(DmSymbolTableRecord, DmObject, 0)`，统一 `name()`/`setName()`/`getName()`/`isReserved()`/`setReserved()`/`setNameValidated()`，拷贝构造重置 `m_reserved = false`）与 `DmSymbolTable.h/.cpp`（非模板桥接基类 `DmSymbolTableBase` 隔离 `DmDocument.h` 循环依赖，泛型 `DmSymbolTable<TRecord>` 统一保序 `m_records`、ID/名称 O(1) 索引 `m_byId`/`m_byName`、`m_activeId`、`m_liveCount`、保留保护与严格 GC 销毁序 `onBeforeDestroyRecord -> 移容器/索引 -> detachDestroyed -> delete`）；`TableBase.h` 的 `DmTableKind` 新增 `Dictionary`/`Layout`；`DmChangeSet.h/.cpp` 的 `DmChangeSet` 新增 `dictionariesChanged`/`layoutsChanged`，`DmSymbolTableKind` 新增 `Dictionary`/`Layout`，`touchEntity()`/`destroyEntity()` 过滤 `!ownerBlock->isSpaceBlock()` 避免空间块实体变动污染共享块列表；2. **5 个记录类与 5 张符号表薄重构**：`DmLayer`/`DmLineType`/`DmTextStyle`/`DmDimensionStyle`/`DmBlock` 改为 `: public DmSymbolTableRecord`（修改名称后调用 `notifyOwnerNameChanged()`）；`DmBlock` 新增 `DmBlockKind`（`Normal`/`ModelSpace`/`PaperSpace`）与 `DmTypedId<DmLayout> layoutId`，删除残留的 `DmBlock::getEntityType()`；`DmTextStyle.h` 移除无用 `DmBlockTable.h` 包含；`DmLayerTable`/`DmLineTypeTable`/`DmTextStyleTable`/`DmDimensionStyleTable`/`DmBlockTable` 薄派生自 `DmSymbolTable<TRecord>`，保留记录均标记 `setReserved(true)`；`DmBlockTable` 新增 `kModelSpaceName`/`kPaperSpaceName`、`ensureSpaceBlocks()`、`clearForImport_direct()`、`modelSpaceBlock()`/`paperSpaceBlock()`/`modelSpaceId()`/`paperSpaceId()`、`newPaperSpaceName()`，析构体显式调 `clear_direct()` 确保虚分发有效，且 `activate()` 保持非事务直写避免 UI 选块触发写屏障；3. **新增 NOD 字典与多布局体系**：新建 `YiCAD/src/model/document/DmDictionary.h/.cpp`（`DmDictionary` 含 `kAcadLayoutKey = "ACAD_LAYOUT"` 与 `DmDictionaryTable`）及 `DmLayout.h/.cpp`（`DmLayoutData`/`DmLayout` 含 `kModelLayoutName = "Model"`、`kDefaultPaperLayoutName = "Layout1"` 与基础图纸/打印区元数据预留，以及 `DmLayoutTable` 事务可撤销激活切换）；`DmSystem.cpp` 按父先子后顺序注册 `DmSymbolTableRecord`、5 个记录类、`DmDictionary`、`DmLayout`；4. **重构 `DmDocument`、`DmUndoManager`、`DmDependencyPropagator` 与 `FilterOcdIO`**：`DmDocument` 移除独立 `EntityTable* m_entityTable`，构造期依次创建线型表、块表（`*Model_Space`/`*Paper_Space`）、字典表与布局表（NOD/`ACAD_LAYOUT`/`Model`/`Layout1`）、层表、文字样式表、标注样式表，析构严格按 `m_undoManager -> m_editBlocks -> m_layoutTable -> m_dictTable -> m_blockTable -> m_dimStyleTable -> m_textStyleTable -> m_layerTable -> m_LineTypeTable -> m_handleTable` 逆序执行；`modelSpace()`/`paperSpace()` 指向对应空间块实体表，`activeSpace()` 按“块编辑栈顶块 -> 当前激活布局空间块 -> modelSpace()”路由，`forEachEntityTable()` 仅遍历 `*m_blockTable` 不重不漏，`beginBlockEdit()` 拒绝空间块；新增 `createLayout()`/`renameLayout()`/`removeLayout()`/`setActiveLayout()`/`layouts()`/`resetLayoutsAndDictionariesForImport()`；`DmUndoManager::collectDirtyFromOps()` 与 `DmDependencyPropagator` 过滤空间块并在更新完普通块后统一刷新全部空间块（含图纸空间）内的块参照；`FilterOcdIO::clearForImport()` 调用 `resetLayoutsAndDictionariesForImport()` 与 `DmBlockTable::clearForImport_direct()`，`saveBlockTableRecords()` 跳过空间块；5. **扩展适配与测试**：`UIBlockListWidget`/`UIBlockSaveAs`/`UIBlockDelete` 过滤 `isSpaceBlock() || isReserved()`，`UIBlockDelete::hasReferences()` 与 `LayerExtension::canRemove()` 切换至 `forEachEntityTable()`，`BlockFileCommands::importBlocks()` 跳过空间块；新增 `tests/persistence/test_symbol_table_and_layout.cpp`（登记至 `tests/persistence/CMakeLists.txt`），更新 `test_persistence_document.cpp`（`kSpaceBlocks = 2`）、`test_change_set.cpp`、`test_persistence_roundtrip.cpp`、`test_block_extension.cpp`。**偏差说明**：(a) 为兼顾外部 `DmBlockTable::remove()/remove_direct()` 一律拒绝任意空间块与导入前彻底清除用户布局 `*Paper_SpaceN`（避免孤儿块与句柄冲突）两条需求，在 `DmBlockTable` 新增 `clearForImport_direct()` 仅保留 `isReserved()` 的内置 `*Model_Space`/`*Paper_Space`，`DmDocument::removeLayout()` 对非保留用户空间块通过 `m_undoManager->recordRemove(m_blockTable, spaceBlock)` 走 Undo 软删；(b) `DmDocument::createLayout/renameLayout/removeLayout/setActiveLayout` 在无活动事务时自动开启/提交或回滚局部事务，在已有外层事务时无缝嵌套合并；(c) `DmLayout` 仅禁止重命名 `"Model"`，允许重命名用户布局与 `"Layout1"`（同步更新 `"ACAD_LAYOUT"` 键名）；(d) 标注箭头块未标记 `isReserved()`，保留既有测试删除 `_Dot` 验证自动补齐的行为；(e) `DmBlockTable::activate()` 维持非事务直写，兼容无事务的 UI 选块与既有测试；(f) 首轮 `ctest` 中新增用例检出 `clearNonReserved_direct()` 未清理 `*Paper_Space0` 导致 `paperSpaceCount == 2` 与 `handle=53` 冲突，切换为 `clearForImport_direct()` 后彻底消除；(g) 严守 S7 禁区，未改动 `DmEntityContainer`、`DmChar*`、`Persistence`/`Meta*Container`、插件 C ABI v4、外部 `DmVector` 调用点或任何渲染基线图像。 | `git grep -n -E 'DmBlock::getEntityType\|EntityTable\*\s*m_entityTable' -- YiCAD/ tests/ plugins/` 零匹配（exit 1）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**，零写屏障/修订号校验告警（`test_math` 0.49s、`test_geometry` 2.52s、`test_graphics` 0.77s、`test_persistence` 1.34s、`test_interaction` 3.01s、`test_render` 109.77s、`test_render_vulkan` 86.85s、`shader_toolchain` 2.31s；总耗时 207.12s）；单独复核 `test_persistence.exe --gtest_filter=SymbolTableAndLayout.*` 6/6 通过且零告警。 |
| S8 | 2027-01-02 | `2aac532` | 1. **新增独立实体组 `DmEntityGroup`**：在 `YiCAD/src/model/entity/` 新建 `DmEntityGroup.h/.cpp`（仅继承 `IGiDrawable`，`static_assert` 锁定不继承 `DmEntity`/`DmObject`，支持拥有/非拥有模式 `m_owner`/`setOwner()`、`clone()`、`addOwned()`/`addEntity()`/`removeEntity()`/`clear()`/`addRectangle()`、包围盒计算与归一化、`transformBy()`/`moveRef()`、`transferTo()`、几何拾取与 `worldDraw()`）；2. **精简 `DmEntity` 与全部子实体**：移除 `DmEntityContainer` 类、`parent`/`getParent()`/`setParent()`、`isContainer()`、`updateEnabled`/`setUpdateEnabled()` 与 `getSubEntities()`，新增 `virtual void explode(std::vector<std::unique_ptr<DmEntity>>& out) const;`（空默认）；`DmCurve` 与 9 个叶实体（`DmArc`/`DmCircle`/`DmEllipse`/`DmImage`/`DmLine`/`DmPoint`/`DmRay`/`DmSolid`/`DmXline`）移除对应重写；`DmAttribute` 新增 `ownerInsert()`/`setOwnerInsert()`；`DmBlockReference::update()` 先解析 `ByBlock` 画笔与空图层再用单次仿射矩阵 `placeXf * cellXf * scaleXf * baseXf` 变换子实体（非均匀缩放合成的 `DmEllipse` 同步补绑所属文档），并实现 `explode(out)`；`DmPolyline` 新增只读 `segments()` 与 `explode(out)`；`DmCustomEntity::queryEntities()` 改为 `public`，与 `DmPluginEntity` 同步迁至 `explode(out)`（保留插件 C ABI v4 裸指针内部桥接）；`DmDimension`、`DmDimensionStyle`、5 个 `DmDim*`、`DmLeader`、`DmTextStyle` 全面切至 `DmEntityGroup` 成员/参数并补全深拷贝语义与 `explode(out)`；3. **文字排版过渡与伪实体清理**：`DmText`/`DmChar`/`DmCharTemplate`/`DmMText`/`DmMTextLine`/`DmMTextParagraph`/`DmMTextContentCmd`/`MTextEditCmd`/`MTextEditor` 移除 `isContainer()`/`getSubEntities()` 与 `getParent()`/`setParent()`，改用强类型过渡父指针（`ownerText()`/`ownerLine()`/`ownerParagraph()`/`ownerMText()`/`ownerDocument()`），`DmMText::getSelectedCover()` 改为返回 `std::unique_ptr<DmEntityGroup>`，`DmCharTemplate` 以 `std::vector<GeTriangle3d>` 存储并在 `worldDraw()` 中合并为单次 `wd.geometry().triangles()`，`DmChar::ensureGlyphStrokes()` 物化 3 顶点 `DmSolid`s，`DmFont.cpp` 改调 `ConstrainedDelaunayTriangulation::triangulate()`，删除零调用的 5 个 `DmCharTemplate::getShearedEntityFor*`；`DmSpline` 移除 `pLineStrip`/`getLineStrip()` 改用 `m_sampledPoints` 并在 `calculateBorders()` 合并（修正为 `GeBox3d::addPoint`）；`ConstrainedDelaunayTriangulation.h`、`FindClosedRegion.h/.cpp`、`RegionData.h/.cpp`、`DmRegion.h/.cpp` 与 `DmHatch.h/.cpp`（新增 `std::vector<GeTriangle3d> m_solidTriangles` 与 `explode(out)`）全面脱离 `DmTriangle`/`DmEntityContainer`；4. **删除 14 个废弃文件并净化元数据/算法/渲染/应用/扩展**：`git rm -f` 删除 `DmEntityContainer.*`、`DmOverlayEntity.*`、`DmLineStrip.*`、`LineStripData.*`、`DmTriangle.*`、`TriangleData.*`、`MetaTriangles.*`；清理 `Datamodel.h`（删 7 个枚举）、`DmEntityHelper.cpp`、`FilterOcdIO.h/.cpp`（移除 `MetaTrianglesContainer`，保留 XML `"EntityContainer"` 字面量供 S10）及 7 个 `Meta*.cpp` 无用包含；重构 `CurveTrim.cpp`、`Information.h/.cpp`、`DmGiExplode.cpp`、`EntityTable.cpp`（只读非拥有 `collectSearchEntitiesRecursive`、移除 `hasParent` 循环、重写 `crossesWindow` 含 `triangleIntersectsRect` 并显式分派 `DmSolid`/`DmHatch`/`DmBlockReference`/`DmDimension`/`DmLeader`/`DmPolyline`/`DmCustomEntity`/`DmText`/`DmMText`）、`GsModel.h/.cpp`（改为 `std::vector<const DmEntityGroup*> m_groups` 支持多组）、`IDocumentView.h`、`GuiDocumentView.h/.cpp`（移除嵌套 `m_pTransientRoot`）、`GuiPreviewWidget.h/.cpp`、`Preview.h/.cpp`、`Snapper.h/.cpp`（`ec` 改用 range-for）、`HostApi.cpp` 及全部受影响扩展（`ModifyExplodeCommand` 统一调用 `explode(parts)`、`BlockFileCommands`、`LayerExtension`、`UIBlockDelete`、`UIDlgHatch`、`UIDlgDimensionStyle*`、`UIDlgTextStyle` 及各 draw/dim/edit/hatch/modify/text 命令）；5. **测试迁移与新增 S8 专项测试**：更新全部受影响测试（`tests/support/`、`geometry/`、`graphics/`、`interaction/`、`persistence/`、`render/`），移除 `Triangles.bin`/`"Triangles"` 计数断言（归档文件数 `28 -> 27`）与 `test_persistence_custom.cpp` 中已删 `DmTriangle` 用例，`test_undo_manager.cpp` 嵌套块断言改为递归访问 `getEntityList()`；新增 4 项 S8 测试：`SpatialQueryTest.交叉框选正确命中实心填充图案填充块参照与文字`、`GiEntityTest.复合实体explode输出独占所有权且无文档ID`（及 `实体组独立于DmEntity且逐个嵌套绘制` 静态断言）、`ModifyFixture.ExplodeCommand分解块参照与含弧多段线并支持UndoRedo`、`RenderIncrementalTest.实体组直接作为GsModel根渲染非背景像素`。**偏差说明**：(a) 严守 S8 禁区，`DmChar`/`DmCharTemplate`/`DmMTextLine`/`DmMTextParagraph` 暂仍继承 `DmEntity`，通过强类型 `owner*()` 指针过渡至 S9 彻底脱离；(b) 保留 `FilterOcdIO.cpp`、`test_math_xml_reader.cpp`、`test_persistence_document.cpp` 中的 XML 根标签字面量 `"EntityContainer"` 供 S10 退役；(c) 保留 `Preview::getEntityContainer()` 方法名（返回类型已改为 `DmEntityGroup*`）以控制本步骤改动面；(d) 修正 `Information.cpp` 4 处构造临时直线/椭圆传入 `getParent()` 为 `nullptr`；(e) `DmMTextLine`/`DmMTextParagraph`/`DmMText` 克隆与增删行/段时显式回绑强类型 `owner*` 指针，`DmHatch::fillSolid()` 与 `update()` 同步维护 `m_solidTriangles` 与 `m_filledEntities`；(f) 顺带修复 `GuiPreviewWidget.cpp` 与 `EditPasteCommand.cpp` 缺失 `#include "DmEntity.h"` 及 `test_render_canvas.cpp` 缺失 `#include "DmEntityGroup.h"`；(g) 首轮新加 `SpatialQueryTest.交叉框选正确命中实心填充图案填充块参照与文字` 中以整串包围盒正中 `tMid ± 1` 恰好落在 `"AB"`/`"XY"` 字间距空白处，改为跨越左半笔画的窄交叉窗后通过；(h) 未改动插件 C ABI v4、全仓 `DmVector` 或任何 `tests/render/baseline/` 基准图像。 | 零残留 `git grep`（仅允许 XML `"EntityContainer"` 字面量、`Preview::getEntityContainer()` 方法名与 `Type::getParent()`/`getTypeId().getParent()`）核验通过；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后全量 **8/8 CTest 全部通过**，渲染基线零差异、零写屏障/修订号校验告警（首轮：`test_math` 0.48s、`test_graphics` 0.75s、`test_render` 109.93s、`test_render_vulkan` 87.45s、`shader_toolchain` 2.19s；更新 6 处测试断言后复跑：`test_geometry` 1.08s、`test_persistence` 1.73s、`test_interaction` 3.19s）。 |
| S9 | 2027-01-02 | `b0b28e3` | 1. **新增排版树辅助头**：在 `YiCAD/src/model/entity/text/` 新建 `DmTextLayoutIter.h`，提供针对 `std::vector<std::unique_ptr<T>>` 的非拥有指针视图随机访问迭代器 `DmUniquePtrIter<T>`/`DmUniquePtrConstIter<T>`，以及 `isValidTextLayoutTransform()` 与 `makeTextLayoutScaleMatrix()`（对 2D `factor.z == 0` 做非奇异保护）；2. **重构 `DmCharTemplate` 与 `DmCharTemplateList`**：`DmCharTemplate` 改为仅继承 `IGiDrawable`（脱离 `DmEntity`/`DmObject`/`MetaType`），构造移除自注册以修复 `DmFont.cpp` 重复 `add` 隐患，覆写 `setAttributes()` 显式设置 `ByBlock`/`Width00`/空线型/空图层以保证与改造前逐像素一致；笔画改用 `std::vector<std::unique_ptr<DmEntity>> m_strokes` 与 `addStroke()`，`generateChar()` 返回 `std::unique_ptr<DmChar>`；`DmCharTemplateList` 以 `std::unique_ptr<DmCharTemplate>` 独占管理模板，`add()` 返回观测指针；3. **重构 `DmChar` 与 `DmCharStyle`**：`DmChar` 改为零基类、零虚表的纯排版节点，在 `DmChar.h` 新增轻量值结构体 `DmCharStyle`（`color`/`lineWeight`/`lineTypeId`/`widthFactor`/`slashAngle`/`nominalHeight`/`isBold`/`isItalic` 与 `hasSameRenderTraits()`），彻底剥离 `DmPen`/`DmLayer`/`XData`/`MetaType`；装饰线与惰性笔画缓存均切至 `std::unique_ptr` 且父参传 `nullptr`；`ownerDocument()` 仅沿 `ownerText()` -> `ownerLine()` 解析；提供非虚 `calculateBorders()`/`getDistanceToPoint(coord)`/`transformBy()`/`move`/`rotate`/`scale`/`mirror`/`explode()`/`applyAttributes()` 及 `drawChars(wd, std::span<const DmChar* const>)`；4. **重构 `DmMTextLine` 与 `DmMTextParagraph`**：均改为零基类、零虚表纯排版节点，子容器切至 `std::vector<std::unique_ptr<...>>`，移除死 `DmPen`/`setLayer`/`clearWithoutDelChars`/`worldDraw`/`getNearest*`/`setVisible`；全面切至 `addChar`/`insertChar(s)`/`removeChar`/`takeChar`/`removeChars`/`takeAllChars`/`appendLineFeed`/`takeLineFeed`/`addLine`/`removeLine` 独占所有权转移语义，补全 `DmMTextParagraph::getStartPosition()` 末尾返回并清除冗余 `static_cast`；5. **适配上游与扩展**：`DmFont.h/.cpp`（`ShxCmdManager::generateShxFont` 返回 `std::unique_ptr<DmCharTemplate>`，统一经 `m_letterList.add(ch, std::move(letter))` 单次移交）、`DmTextStyle.h/.cpp`（`findOrCreateLetter` 返回 `std::unique_ptr<DmChar>`）、`DmText.h/.cpp`（`m_chars` 切至 `unique_ptr`，`DmText()` 移至 `.cpp` 避免头文件处实例化不完整 `DmChar` 析构）、`DmMText.h/.cpp`（`m_paragraphs` 切至 `unique_ptr` 并显式定义拷贝构造，移除空白桩 `insertChars(int,...)`/`removeChars(int,...)` 与 `clearWithoutDelChars`/`setVisible`，新增 `takePara`/`takeParas`/`takeAllChars`）、`DmMTextContentCmd.h/.cpp`（补齐 `<QString>`/`<QStringList>` 显式包含）、`Datamodel.h`（删除 `EntityCharTemplate`/`EntityChar`）、`DmEntityHelper.cpp`（删除 `case DM::EntityCharTemplate`）；`MTextEditCmd.h/.cpp`（补齐 `DmColor.h`，所有撤销命令与 `m_cmds` 全部切至 `std::unique_ptr` 单所有权，`MTextEdit_ChangeStyleCmd` 改为单向量 `m_stashedParas` 对称交换）、`MTextEditor.h/.cpp` 与 `ModifyExplodeCommand.cpp` 同步迁至强类型所有权与 `color()`/`lineWeight()`/`lineTypeId()`；6. **测试更新与新增 S9 专项测试**：更新 `tests/graphics/test_graphics_text.cpp` 与 `tests/interaction/test_text_extension.cpp`，并在 `test_graphics_text.cpp` 新增 `GiTextTest.文字排版内部对象脱离DmEntity与DmObject且所有权清晰`（以 `static_assert` 锁定继承与非多态契约，并验证 `DmCharStyle`、强类型 `owner*()`/`ownerDocument()` 链及段落/单行文字克隆隔离）。**偏差说明**：(a) 保留原类名与文件名（`DmCharTemplate`/`DmChar`/`DmMTextLine`/`DmMTextParagraph`）避免头文件重名并最小化外部包含面；(b) `DmText` 的默认构造函数 `DmText()` 移至 `DmText.cpp` 定义，防止其他翻译单元因 `std::vector<std::unique_ptr<DmChar>>` 析构实例化触发不完整类型错误；(c) `DmMTextContentCmd.h` 与 `MTextEditCmd.h` 显式补齐此前靠 `DmEntity.h` 传递包含的 `<QString>`/`<QStringList>` 与 `DmColor.h`；(d) `DmChar::mirror` 调用 `GeMatrix3d::mirroring(p1, p2)`（与 `DmEntity::mirror` 一致）；(e) 严守 S9 禁区，未改动 `Persistence`/`Meta*Container`、插件 C ABI v4、全仓 `DmVector` 或任何 `tests/render/baseline/` 基准图像。 | 零残留 `git grep`（`EntityChar`/`EntityCharTemplate`/`public DmEntity` 与 `clearWithoutDelChars`）均 0 匹配（exit 1）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后全量 **8/8 CTest 全部通过**，渲染基线零差异、零写屏障/修订号校验告警（`test_math` 0.48s、`test_geometry` 0.97s、`test_graphics` 0.94s、`test_persistence` 1.51s、`test_interaction` 3.05s、`test_render` 110.63s、`test_render_vulkan` 87.92s、`shader_toolchain` 2.24s；总耗时 207.76s）。定向复核 `GiTextTest.*` 6/6 与 `TextFixture.*:*MText*` 24/24 全部通过。 |
| S10 | 2027-01-02 | `6591e3d` | 1. **新增统一归档与引用收集体系**：在 `YiCAD/src/model/io/` 新建 `IDmFiler.h`（`Mode::Read \| Write \| ReferenceCollect`、标量/点/向量/颜色/字节块与 4 类强语义 `*Id` 引用读写接口、非虚 `writeQString`/`readQString`/`DmTypedId<T>`/`writePen`/`readPen` 包装、`deferPostLoad()` 延迟后处理标志）、`XmlUtil.h/.cpp`（无状态 `xmlEncodeAttribute`/`base64Encode`/`base64Decode`）、`DmReferenceFiler.h/.cpp`（零硬编码收集四类引用，`collect`/`references`/`isReferencedInDocument`）、`OcdBinaryFiler.h/.cpp`（固定小端二进制 `IDmFiler` 与 `YCD2` 格式 v2 自描述整文档封包读写器，含 `OcdRecordKind`/`OcdObjectRecord`/`makeObjectRecord`/`writeObjectRecord`/`writeRawObjectRecord`/`readRawObjectRecord`/`writeDocument`/`readDocument` 与顺序无关三阶段加载、`BulkGuard`、`OwnedObjectPool`）；2. **删除遗留序列化层**：`git rm -f` 删除 `YiCAD/src/base/core/Persistence.h/.cpp`、`YiCAD/src/model/entity/DmEntityHelper.h/.cpp` 与 `YiCAD/src/model/io/meta/` 下全部 27 对（54 个）`Meta*.h/.cpp`；精简 `Writer.h/.cpp` 与 `Reader.h/.cpp`（剥离 `Persistence`/`FileEntry`/`FileList`/`readFiles`/`writeFiles`，保留 XML 读写语义供 `test_math_xml_reader`）；更新 `YiCAD/CMakeLists.txt`（移除 `src/model/io/meta`）与 `DmSystem.cpp`（移除 `Persistence::initialize()` 并补齐缺失的 `DmRegion::initialize()`）；3. **全量迁移 `DmObject` 体系至 `filerOut`/`filerIn`/`postLoadFinalize`**：`DmObject` 直接继承 `MetaType` 并序列化 XData `m_varList`；完成全部非实体记录（`DmSymbolTableRecord`/`DmDictionary`/`DmLayout`/`DmLineType`/`DmLayer`/`DmTextStyle`/`DmDimensionStyle` 新增静态 `filerOutDimVars`/`filerInDimVars`/`DmBlock` 新增 `takePendingEntityIds()`）及全部实体（`DmEntity`/`DmCurve`/全部几何曲线与图元/`DmHatch`/`DmRegion`/`DmBlockReference`/`DmText`/`DmAttribute`/`DmAttributeDefinition`/`DmMText`/`DmDimension`/5 个 `DmDim*`/`DmLeader`/`DmCustomEntity`/`DmProxyEntity`/`DmPluginEntity`/`SamplePipeEntity`）；`DmLineTypeTable` 新增 `~DmLineTypeTable()`/`ensureReservedRecords()`/`bindReservedRecords()`，`DmBlockTable` 新增 `bindSpaceBlocks()`，`DmDocument` 新增 `clearForImport()`/`addMissingDefaults()`/`restoreRootDictionaryAndLayoutIds()`；4. **重写 `FilterOcdIO` 与业务引用检查**：`FilterOcdIO.h/.cpp` 去除 30 个 `Meta*Container`、`saveXML`/`restoreXML`/`initPersist` 与 `MigratorBase`，改为 ZIP 内单条目 `document.bin` 读写 `YCD2` 封包；`InfoSelectedCommand.cpp` 改用 `DmCustomEntity::className()` 与 `e->getTypeId().getName()`；`DmDocumentTransfer` 新增 `preRegisterDependencies(const DmObject&)`；`UIBlockDelete::hasReferences`、`LayerExtension::canRemove`、`UIDimStyleListBox::canRemoveDimStyle`、`UITextStyleListBox::canRemoveTextStyle` 全面切至 `DmReferenceFiler::references`；5. **测试重写与补充**：重写 `tests/persistence/test_persistence_roundtrip.cpp`（全实体/3D/OCS/可见性/线型比例/XData/极端浮点/幂等性/符号表与字典布局/未知类型跳过/代理降级/乱序对象记录前向引用三阶段加载/`DmReferenceFiler` 与 `preRegisterDependencies`），更新 `test_object_id.cpp`、`test_persistence_document.cpp`（单条目 `document.bin` + `YCD2` v2 + 确定性写出 + 多布局/NOD/图纸空间/XData 往返）、`test_persistence_primitives.cpp`（新增 `XmlUtilTest`）、`test_document_file_service.cpp`，并清理 `test_math_xml_reader.cpp`/`yicad_test_main.cpp`/`DmObject.h`/`DmMemento.h` 过时注释。**偏差说明**：(a) `MetaTriangles.*` 已在 S8 删除，故本步实际删除 `meta/` 下其余 27 对共 54 个文件；(b) 补齐 `DmSystem.cpp` 此前遗漏的 `DmRegion::initialize()`，并在 `DmBase` 的 `KDTree.h` 补齐缺失的 `#include <iostream>`；(c) `DmBlockReference` 内嵌属性改为直接委派 `att->filerOut/In`，顺带修复旧 `saveStream` 角度误转度数但读回未转弧度的 bug；(d) `DmHatch` 改为 UTF-8 `writeQString`/`readQString` 序列化图案名（修复中文名丢失）并增加 `hasBoundary` 空边界保护；`DmRegion`/`DmHatch`/`DmBlockReference`/`DmText`/`DmMText`/`DmDimension`/`DmLeader` 均保留 OCS `normal`/`elevation`；(e) `DmText::filerIn` 与 `DmDimension::filerIn` 仅在 `getTypeId() == <Class>::getClassTypeId()` 时立即执行 `postLoadFinalize()`，避免子类单对象往返时提前 `update()`；(f) `DmDocument::clearForImport()` 额外调用 `m_undoManager->resetWithoutDestroy()` 并清空全部 7 张表（含线型表），`test_persistence_document.cpp` 中 `读进已有内容的文档时以文件为准` 同步断言自定义线型已被清空且线型表剩余 3 条保留记录；(g) `OcdBinaryFiler` Phase 3 将普通块内非参照实体拆分为 `normalPlainEnts` 与 `normalDimsAndLeaders` 依次挂载，确保标注更新前箭头块已就绪；(h) `DmCustomEntity::dataBytes()`/`restoreDataBytes()` 与 `DmProxyEntity`/`DmPluginEntity` 维持独立字节语义，代理图形解码在 `deferPostLoad()==true` 时延迟至 `postLoadFinalize()`；(i) `DmLayout` 实际直接继承 `DmObject` 而非 `DmSymbolTableRecord`，`test_persistence_roundtrip.cpp` 中类型契约断言已按实际继承关系更新；(j) 严守 S10 禁区，未改动 `plugins/`、插件 C ABI v4、全仓 `DmVector` 或任何 `tests/render/baseline/` 图像。 | 4 项零残留 `git grep`（`Meta[A-Za-z0-9_]*Container`、`DmEntityHelper`、`saveStream\|restoreStream`、`\bPersistence\b`）均 0 匹配（exit 1）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后全量 **8/8 CTest 全部通过**，渲染基线零差异、零写屏障/修订号校验告警（`test_math` 0.39s、`test_geometry` 0.84s、`test_graphics` 0.80s、`test_persistence` 1.09s、`test_interaction` 2.93s、`test_render` 109.89s、`test_render_vulkan` 88.12s、`shader_toolchain` 2.23s；总耗时 206.29s）。 |
| S11 | 2027-01-02 | `37faaf4` | 1. **纯 ABI v5 与宿主运行时重构**：`YiCadPluginAbi.h`、`YiCadPluginSdk.h`、`HostApi.h/.cpp`、`PluginAbiConvert.h`、`PluginEntityClass.h/.cpp`、`PluginGi.h/.cpp`、`PluginManager.cpp` 与 `DmPluginEntity.h/.cpp` 整体切至不向后兼容的纯 ABI v5（`MIN == MAX == VERSION == YICAD_PLUGIN_ABI_V5`，`Win64 YICAD_HOST_API_V5_SIZE == 144`、`Win32 == 76`）；引入 64 位 `YiCadHandle`（`uint64_t`、`YICAD_NULL_HANDLE = 0`）、8 字节 1 字节对齐 `YiCadColorData`（`red, green, blue, alpha, method, aci, reserved[2]`，提供 `makeColorRgb`/`ByLayer`/`ByBlock`/`Aci` 工厂）、三维几何/4×4 行主序 `YiCadMatrix3d`/`YiCadExtents3d`/`YiCadVertex3d`、OCS `normal`/`elevation`、`YiCadBlockKind` 与 `YiCadLayoutData`、多布局 `ImportApi`（`getPaperSpace`/`getOrCreateLayoutSpace`）与 `ReadApi`（`layoutCount`/`layoutAt`/`layoutData`/`activeLayout`/`entities(doc, spaceOrBlock)`）；2. **`demo_plugin` 升级**：`DemoPipe.h/.cpp`、`DemoPlugin.cpp`、`README.md` 升级为 ABI v5 三维折点编码、`makeColorRgb`、4×4 `YiCadMatrix3d` 变换与三维包围框；3. **`dxf_plugin` 与 `libdxfrw` 升级**：`DxfPlugin.cpp`、`DxfMapping.h/.cpp`、`DxfImporter.h/.cpp`、`DxfExporter.h/.cpp`、`DxfCustomEntity.h/.cpp`、`DxfProxyGraphics.h/.cpp`、`README.md` 迁至 ABI v5，接入精确 Arbitrary Axis OCS↔WCS 与多布局（`*Model_Space`/`*Paper_Space`/`*Paper_SpaceN`）往返；`libdxfrw.cpp` 新增 `writeExtrusionIfNonDefault()`（同步登记 `UPSTREAM.md`）；4. **测试与文档/安装**：更新 `tests/persistence/test_memento.cpp`、`tests/interaction/test_plugin_events.cpp`（纯 v5 布局断言与拒绝模拟 v4 宿主表）与 `tests/interaction/test_plugin_entity.cpp`（新增 64 位句柄与非法句柄拒绝、8 字节颜色/Alpha/非零 `reserved` 拒绝、`DemoPipe` 三维变换与包围框、DXF 三维与 OCS 法向往返、多布局往返 5 项测试）；新增 `doc/PLUGIN_ABI_V5_REFERENCE.md`、归档标注 `doc/PLUGIN_ABI_V4_REFERENCE.md`、更新 `CMakeLists.txt` 安装规则与 `doc/PLUGIN_SDK.md`。**偏差说明**：(a) `YiCadEvent*V5` 保留 `V5` 后缀，其余几何/实体/GI/实体类/读写/导入结构均去除 `V3`/`V4` 后缀并移除 v2 遗留实体迭代函数（`entityIteratorNext`/`GetLine`/`GetCircle`）；`YICAD_PLUGIN_ABI_V4` 宏仅保留用于显式拒绝校验；(b) `DmDocument::findObject(DmHandle)` 内部调 `resolveIncludingErased()`，故 `HostApi` 新增 `resolveLiveObject<T>` 检查 `!object->isErased()`；所有 `ReadApi` 资源/块/布局查询显式以 `YiCadDocumentHandle` 为首参；(c) `YiCadColorData` 默认 `alpha = 255`，非零 `reserved[0..1]` 由宿主拒绝；(d) `HatchData` 轮廓环保持二维 OCS（`YiCadPoint2d`/`YiCadVertex2d`），法向与标高通过 `EntityAttributes` 传递；`DmMText` 方向经 OCS 任意轴基向量投影；(e) `HostApi::getOrCreateLayoutSpace` 在 `bulkFileImport` 模式下避免调 `DmDocument::createLayout`（防止嵌套 Undo 事务），改为直接镜像创建并记录逆序 `bulkRollbacks`，且 `rollbackImportSession` 同步回滚写入 `*Paper_Space` 与复用布局空间的实体；(f) `DxfImporter` 从 `file.read(this, true)` 切换为 `file.read(this, false)` 并在 `DxfMapping.cpp` 实现精确 Arbitrary Axis `ocsToWcsPoint`/`wcsToOcsPoint`（避免 `(0,0,-1)` 圆弧双重翻转并保留 `LWPOLYLINE` Z/标高）；`libdxfrw.cpp` 的 `writeExtrusionIfNonDefault()` 仅在 R13+ 且法向偏离默认 `+Z` 时写出 `210`/`220`/`230`，确保既有二维 DXF 导出字节不变；(g) `DemoPipe::transform` 以 `sqrt(|cross(T*ex, T*ey)|)` 缩放管径，保证三维纯旋转不改变管径；(h) 因既有 `build/Release` 缓存由 CLion 的 CMake 4.1 生成，构建/安装/测试显式调用 `D:\Program Files\JetBrains\CLion 2025.3.1\bin\cmake\win\x64\bin\cmake.exe`（及配套 `ctest.exe`）；(i) 严守 S11 禁区，未改动 `application/`、`ui/`、`extensions/`、`render/` 或任何 `tests/render/baseline/*.png`。 | 禁用符号 `git grep`（`YiCadMatrix2d\|YiCadExtents2d\|YiCadGiApiV4\|YiCadEntityClassV4\|YiCadEntityApiV4\|YiCadCustomEntityDataV4\|V3_MIN_SIZE\|EntityHandleRecord\|documentCreateEntityIterator`）0 匹配（exit 1）；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后全量 **8/8 CTest 全部通过**，渲染基线零差异、`LastTest.log` 零写屏障/修订号校验告警（`test_math` 0.47s、`test_geometry` 0.82s、`test_graphics` 0.78s、`test_persistence` 1.09s、`test_interaction` 2.97s、`test_render` 109.22s、`test_render_vulkan` 87.03s、`shader_toolchain` 2.29s；总耗时 204.69s）。 |
| S12A | 2027-01-02 | `100a3d4` | 1. **`base/` + `model/` + `render/` 全面迁移至 `Ge*` 内核**：`YiCAD/src/base/`（`ConvexHull`、`GeometryMethods`、`KDTree`、`Math2d`）、`YiCAD/src/model/`（全部实体、曲线、标注、文字排版、`EntityTable`、`SpacialSearchTree`、`DmDocument`、`DmClipboard`、`CurveTrim`、`Information`、`GI` 接口与流）与 `YiCAD/src/render/`（`GsModel`、`GsView`、`GuiDocumentView`、`GuiCoordinateInput`、`IDocumentView`、`ISnapService`、`GuiOverlayPrimitive`）全面切至 `GePoint3d`/`GeVector3d`/`GeMatrix3d`/`GeBox3d`/`GeVectorSolutions` 与 `std::optional<GePoint3d\|GeVector3d>`；清除三层内除 5 个过渡文件（`DmVector.h/.cpp`、`DmRect.h/.cpp`、`GeInterop.h`）外的所有 `DmVector`/`DmRect`/`geo::Area`/`GeInterop` 引用；2. **新增 `GeVectorSolutions` 与删除死类 `DmBoundingBox`**：新建 `YiCAD/src/base/geometry/ge/GeVectorSolutions.h/.cpp`；删除已由 `GeBox3d` 取代的死文件 `YiCAD/src/model/entity/DmBoundingBox.h/.cpp`；3. **上层边界与全量测试适配**：完成 `application/`、`ui/`、`shell/`（含 `PluginAbiConvert.h`）、`extensions/`（`ai`/`block`/`dim`/`draw`/`edit`/`hatch`/`layer`/`measure`/`modify`/`text`/`view`）与全部测试目录（`tests/support/`、`math/`、`geometry/`、`graphics/`、`persistence/`、`interaction/`、`render/`）的接口边界与调用适配（注：`application/` 内部尚留的 `ViewToolControl`/`Snapper` 局部接口与 `SelectionSet::selectWindow`/`MTextEditor` 等业务 `DmVector` 留给 S12B 统一收尾）。**偏差说明**：(a) 新增 `YiCAD/src/base/geometry/ge/GeVectorSolutions.h/.cpp` 与对称 `Ge*` 辅助函数（`GeVector3d::dot2d()`、`GePoint3d::distance2dSqTo()`、`GeBox3d::contains2d(const GeBox3d&, double)`、`GeVectorSolutions::rotate(center, angle)`）；(b) `GiStream::kVersion` 从 `3` 升至 `4` 以完整序列化三维点/向量/变换；(c) `GuiDocumentView` 新增 `bool m_relativeZeroVisible = false`，避免依赖 `GePoint3d` 的 `.valid` 语义实现 `hideRelativeZero(false)`；(d) `YiCAD/src/shell/plugin_runtime/PluginAbiConvert.h` 新增 `readPoint2d(const GePoint3d&)` 与 `readPoint2d(const GeVector3d&)` 重载；(e) `DimAlignedTool`/`DimLinearTool` 新增 `m_hasExt1`/`m_hasExt2`、`DimAngularTool` 新增 `m_hasLine1`/`m_hasLine2` 显式拾取状态标志，替代对 `GePoint3d` / 默认 `DmLine` 的 `.valid` 判断；(f) 全仓零引用的死文件 `YiCAD/src/model/entity/DmBoundingBox.h/.cpp` 直接删除；(g) 修复 `tests/render/RenderHarness.cpp:266` 与 `tests/graphics/test_graphics_text.cpp:334` 误用 `GeBox3d(e->getMin(), e->getMax())` 导致空盒哨兵 `DM_MAXDOUBLE`/`DM_MINDOUBLE` 被排序撑成无穷大包围盒（从而使 `entities` 基准图缩放塌缩至原点），改为直接合并 `e->boundingBox()`；(h) `tests/geometry/test_ge_kernel.cpp` 中 `KDTree` 用例改按实际公开接口（`getPointsWithinCube`/`findMin`/`insertPoint`）显式实例化 `KDTree<GePoint3d>` 测试；(i) 严守 S12A 禁区：保留 `DmVector.h/.cpp`、`DmRect.h/.cpp`、`GeInterop.h` 供 S12B 清理，未改动 `MetaType` DFS、`DM::EntityType`、`DmSystem` 拆分、插件 C ABI v5 及任何 `tests/render/baseline/*.png`。 | `git grep -n DmBoundingBox -- YiCAD/ tests/ plugins/` 零匹配；`git grep -l -E 'DmVector\|DmRect\|geo::Area\|GeInterop\|DmBoundingBox' -- YiCAD/src/base/ YiCAD/src/model/ YiCAD/src/render/` 仅剩 5 个预留过渡文件（`DmRect.cpp/.h`、`DmVector.cpp/.h`、`GeInterop.h`）；`git diff --stat -- tests/render/baseline/` 为空；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后全量 **8/8 CTest 全部通过**，渲染基线零差异、`LastTest.log` 零非预期写屏障/修订号校验告警（`test_math` 0.41s、`test_geometry` 1.04s、`test_graphics` 1.01s、`test_persistence` 1.32s、`test_interaction` 3.05s、`test_render` 109.79s、`test_render_vulkan` 87.23s、`shader_toolchain` 2.20s；总耗时 206.08s）。 |
| S12B | 2027-01-02 | `fa4d73d` | 1. **`MetaType` O(1) DFS 区间判定**：`YiCAD/src/base/core/Type.h/.cpp` 改为非虚析构 `~Type()` 与 4B `constexpr` 平凡可拷贝值类型（`static_assert` 锁定布局），新增 `DfsInterval { in, out }`、`s_dfsIntervals` 与 `createType()` 即时重建 `rebuildDfsIntervals()`，`isDerivedFrom()` 改为严格只读并发安全 O(1) 闭区间判定（保留 `badType()` 边界语义），补齐 `dfsIn()`/`dfsOut()` 与 `createInstance()` 越界/空保护；2. **拆分 `DmSystem` 并迁出 `model/`**：新建 `YiCAD/src/model/document/DmTypeRegistry.h/.cpp`（纯类型初始化）、`DmResourceLocator.h/.cpp`（模型层资源定位接口）、`YiCAD/src/application/FontLocator.h/.cpp` 与 `AppRuntimeService.h/.cpp`（承载翻译、路径扫描、DirectWrite 系统字体扫描、格式注册）；`FilterOcdIO` 新增 `kImportFilter`/`kExportFormat`；`Dwrite.lib` 从 `YiCadModel` 迁至 `YiCadApplication`；删除 `YiCAD/src/model/document/DmSystem.h/.cpp`；3. **`DmDocument` 净化**：将 `DOCDEFAULTFORMAT`/`m_filename`/`m_formatType` 迁至 `DocumentFileService`（`kDefaultFormat`、`filename`/`setFilename`、`formatType`/`setFormatType`），将 `isGridOn`/`setGridOn` 迁至 `IDocumentView`/`GuiDocumentView`（默认 `true`，setter 不强制立即重绘）/`FakeDocumentView`/`CoreCommands`（`view.grid`）；4. **退役 `DM::EntityType` 与 `DmEntity::getEntityType()`**：从 `Datamodel.h` 删除 `enum EntityType`，移除全部实体/`Pattern`/`Preview` 的 `getEntityType()` 覆写，捕捉/命令/选择/标注样式/上下文解析接口全面切至 `Type`；5. **全仓彻底退役 `DmVector`/`DmRect`/`GeInterop`/`geo::Area`**：完成 `application/`、`ui/`、全部 13 个 `extensions/`、`shell/`（`HostApi.cpp` 与 `PluginAbiConvert.h` 移除 `DmVector` 重载）、`tests/support/` 与全部测试目录迁移；`git rm -f` 删除 `DmVector.h/.cpp`、`DmRect.h/.cpp`、`GeInterop.h`、`tests/math/test_math_vector.cpp`；补齐删除 `DmSystem.h` 传递包含后暴露的显式头文件（`model/` 12 个、`Commands.cpp`、`ContextResolver.h`、`UITabDrawWidget.cpp`、`RenderHarness.h`），并修复 `PanZoomTool.cpp`（`lengthSq()`）、`DimLeaderTool.cpp`、`DrawLineBisectorCommand.cpp`、`InfoSelectedCommand.cpp`、`ModifyExtendCommand.cpp`（`merge()` 与 `derivative()` 可空处理）、`DrawMTextCommand.h/.cpp`（构造 `clickPt` 改为 `const std::optional<GePoint3d>&` 匹配 `CommandContext::point`）；6. **新增与修复测试**：新增 `tests/math/test_meta_type.cpp`（覆盖静态布局、`badType()` 边界、全树 DFS 区间嵌套与兄弟互斥、`getAllDerivedFrom`、动态 `createType()` 重建、`DmTypeRegistry` 幂等/抽象返空、`DmResourceLocator` 空提供者安全性）；更新 `tests/math/CMakeLists.txt`；修复 `OcdSampleDocument.h` 静态初始化顺序缺陷（`kModelSpaceCounts` 改为延迟函数 `modelSpaceCounts()`）、`test_custom_entity.cpp`（查询具体类型 `SamplePipeEntity`/`DmProxyEntity`）、`test_geometry_spatial_query.cpp`（`std::vector<Type>`）、`SamplePipeEntity.cpp`（手动中点）、`test_text_extension.cpp`、`test_persistence_custom.cpp` 与 `test_memento.cpp`（去重重载）、`test_graphics_entities.cpp`/`test_dim_extension.cpp`/`test_modify_commands.cpp`（`<< type.getName()`）。**偏差说明**：(a) 因 `DmFontList`/`DmPatternList` 位于 `model/` 且需回调宿主路径，引入轻量抽象接口 `DmResourceLocator` 并由 `AppRuntimeService`/`FontLocator` 实现注入；(b) `tests/persistence/` 中仅保留历史注释 `YiCadPersistence` 与 GTest 套件/夹具名（如 `PersistenceRoundTrip`、`CustomEntityPersistence`），无实际 `Persistence` 代码引用；(c) `OcdSampleDocument.h` 中 `kModelSpaceCounts` 改为 `modelSpaceCounts()`，避免在 `DmTypeRegistry::initialize()` 之前静态初始化导致所有 `Type` 键塌缩为 `badType()`；(d) `DrawMTextCommand` 构造函数参数改为 `const std::optional<GePoint3d>&`，保持空点击点语义；(e) 严守 S12B 禁区，未改动插件 C ABI v5 签名或结构体定义，未引入无关新功能，未改动任何 `tests/render/baseline/*.png`。 | 零残留 `git grep`（`DmVector\|DmRect\|GeInterop\|geo::Area\|DM::EntityType\|getEntityType\|DmFlags\|DmAtomicEntity\|DmEntityContainer\|Persistence\|Meta[A-Za-z0-9_]*Container\|DmEntityHelper\|public EntityData\|EEntityType\|DmLineTypeTable::Continuous\|DmSystem\|DMSYSTEM\|DOCDEFAULTFORMAT`）：`plugins/` 0 匹配（exit 1），`YiCAD/` 与 `tests/` 零实质代码残留（仅历史注释 `YiCadPersistence` 与 GTest 套件/夹具名）；`git diff --stat -- tests/render/baseline/` 为空；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 零错误；设 `YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 后全量 **8/8 CTest 全部通过**，渲染基线零差异、`LastTest.log` 零非预期写屏障/修订号校验告警（`test_math` 0.41s、`test_geometry` 16.70s、`test_graphics` 16.62s、`test_persistence` 16.88s、`test_interaction` 3.15s、`test_render` 110.76s、`test_render_vulkan` 87.55s、`shader_toolchain` 2.28s；总耗时 254.38s）。 |
| 人工验收 | 2027-01-02 | 本提交 | 完成第 7.2 节安装版 `build/Release/bin/YiCAD.exe` 全部 5 项人工终局走查并验收通过；走查期间已修复 2 个实际缺陷并补齐回归测试（`39c3e55` 修复线性标注预览未绑定文档导致的崩溃、`4c113ff` 修复射线与构造线无预览及创建后不可见）；第 5 项 `demo_plugin` 与 `DmProxyEntity` 代理验证（原生自定义管道放置/修改/保存/重开、禁用插件后的代理显示/权限拦截与无夹点、恢复插件后无损回归）全部通过；同步校正 `AGENTS.md` 中过时的 `Ge*`、`DmPen::invalid()`、`DmTypeRegistry`/`AppRuntimeService`、`IDmFiler`/`OcdBinaryFiler` 与插件 C ABI v5 说明。 | 安装版 `build/Release/bin/YiCAD.exe` 第 7.2 节 1–5 项人工终局走查全部通过；`test_interaction.exe --gtest_filter="PluginEntityTest.*"` 20/20 通过；`python tools/check_layering.py` 通过（本提交仅更新文档）。 |
