# YiCAD 拆解并删除 Modification 方案

本文档给出把 `YiCAD/src/model/edit/Modification.{h,cpp}` 彻底拆解并删除 `YiCAD/src/model/edit/` 目录的分步执行方案。它承接分层重组方案（`LAYER_RESTRUCTURE_PLAN.md`）、选择集方案（`SELECTION_SET_PLAN.md`，已把 `Selection` 移出 `model/edit/` 并去掉 `Modification` 对选中状态的读写）与高亮集方案（`HIGHLIGHT_SET_PLAN.md`），消除 Model 层最后一份遗留的“编辑大杂烩”。

> 本方案于 2026-12-31 提出，文中的行号与现状统计基于提交 `1db5714` 实测。
> 状态：全部 6 步已完成（2026-12-31），方案收尾。
>
> **给后续执行会话的约定**：每个执行会话看不到前序对话记录，**本文件是唯一权威上下文**。每次会话默认只实施用户指定的阶段（未指定时取第 8 节中下一个未完成阶段），严格遵守第 3 节接口契约与第 6 节已定决策（D1–D8），不得擅自把纯几何原语挪进扩展、不得跳过测试或跳过验证。每步完成后独立提交，并回填第 8 节对应小节（完成日期、基线与提交号、执行时定下的细节、改动清单、测试与验证结果），供下一个会话接力。

---

## 1. 目标与分层原则

中文语境里都叫“编辑 / 修改”的代码，在 CAD 架构里分属**三个截然不同的层次**，绝不能混在一起：

1. **Model 层（`YiCAD/src/model/`）——实体几何原语与无状态纯算法**
   - 负责回答“实体**怎么算、怎么变形、怎么打断**”以及“剪贴板文档**怎么存**”。
   - 包括 `DmEntity` 上的多态几何方法（已有的 `move` / `rotate` / `scale` / `mirror` / `moveRef` / `offset`，以及本方案新增的 `canSplit` / `canSplitAtPoint` / `splitAt` / `splitBetween` / `copyGeometryFrom`）、`model/algorithm/` 中无状态的求交与纯裁剪求解（本方案新增 `CurveTrim`），以及 `model/document/DmClipboard` 的纯数据复制。
   - **硬约束**：Model 层绝不开用户级 `Transaction`，不设 UI 预览颜色，不含命令级撤销译文，也不依赖任何扩展或视图。
2. **Application 层（`YiCAD/src/application/`）——画布通用交互底座**
   - 负责空闲态画布基础直接操纵三件套：`PanZoomTool`（导航）+ `SelectTool`（选择）+ `EditTool`（夹点编辑），以及 `SelectionSet`、`HighlightSet`、`HiddenSet`、`ProxyPermissions`、`ViewToolControl`、`ExclusiveCommandBus`。
   - `EditTool` 不是某个可插拔命令，它没有 Ribbon 入口与命令别名，随命令启停自动移出与放回业务栈；因此留在 `application/`，直接向下调用 `Transaction` + `ProxyPermissions` + `DmEntity::moveRef()`。
   - 远期若某些实体需要专属夹点菜单/动作，在 `application/` 定义抽象扩展接口（如 `IGripEditHandler` / `IEditBehavior`）由各扩展注册实现，经依赖反转接入，而不是把 `EditTool` 迁出 `application/`。
3. **Extensions 层（`YiCAD/src/extensions/`）——业务修改命令工作流**
   - `extensions/modify/`、`extensions/edit/` 等是具体的命令包：负责 Ribbon 入口、命令别名、选项条、交互状态机、高亮/临时隐藏与预览着色、代理权限提示、命令级翻译与 `Transaction` 事务边界，向下组合调用 Model 层的几何原语与纯算法。

与主流 CAD 架构的三层对照：

| 层次 | AutoCAD (ObjectARX) | FreeCAD | DS-master | YiCAD（本方案目标） |
|------|---------------------|---------|-----------|---------------------|
| 几何原语 / 纯算法 | `AcDbEntity::transformBy` / `moveGripPointsAt` / `AcDbCurve::getSplitCurves` | `Part` / `App` 几何内核 | `Model` / 几何层 | `YiCAD/src/model/`（`DmEntity` 虚方法 + `CurveTrim` + `DmClipboard`） |
| 空闲态直接操纵 | `AcEd` Grip 引擎 | `Gui` 交互框架 | `Application/Edit/EditTool` | `YiCAD/src/application/EditTool` |
| 显式修改命令 | `TRIM` / `BREAK` / `MOVE` 等命令 | 各 Workbench 命令 | `Extensions/*Command` | `YiCAD/src/extensions/modify/`、`extensions/edit/` |

为什么 `DmEntity::moveRef` 必须留在 `model/`、`EditTool` 必须留在 `application/`：
- `moveRef` 是与 `move` / `rotate` / `scale` / `mirror` 同级的多态原语（每个实体子类各自实现端点/圆心/控制点/标注界线拖动，`DmPluginEntity` 还要经 C ABI 回调插件），不能拿到扩展里用 `switch (entityType)` 写，且同时被 `application/Preview`、`application/EditTool` 以及未来插件/命令复用。
- `EditTool` 负责画布基础交互，在 `UIView.cpp:92-100` 中与 `SelectTool`、`PanZoomTool` 一起装配，不依赖任何业务扩展，只向下依赖 `model/` 与 `ProxyPermissions`。

完成后达到的目标状态：
- `YiCAD/src/model/edit/Modification.{h,cpp}` 与空目录 `YiCAD/src/model/edit/` 彻底删除。
- Model 层不再出现按 `DM::EntityType` 硬编码的打断/数据替换 `switch`，不再有硬编码预览灰 `REMOVED_ENTITY_COLOR`，不再有命令级 `QObject::tr(...)` 撤销文案，也不再自开用户级 `Transaction` 做编辑命令封装。
- `EditTool`、`EditCopyCommand` 与 `extensions/modify/` 下全部命令统一遵循同一模式：调用方过滤代理权限 → 调用 Model 几何原语/无状态算法 → 自行着色预览 → 自行开启并提交 `Transaction`。
- `test_geometry`（只链接 `YiCadModel`）可以直接无头测试 6 种曲线的打断、修剪求解与剪贴板文档转移。

---

## 2. 现状与问题盘点（基于 `1db5714`）

### 2.1 `Modification` 成员与调用方全表

| 分类 | 成员 / 位置 | 现有调用方 | 本方案去向 |
|------|-------------|------------|------------|
| 历史死代码 | `CopyData`、`RotateData`、`ScaleData`、`MirrorData`、`BevelData`、`RoundData`、`PasteData`（`Modification.h:42-116`） | 无 | 删除 |
| 历史死代码 | `paste`、`pasteLayers`（已注释，`Modification.cpp:151-281`）；`pasteContainer`（方法体已注释，恒返 `false`，`Modification.cpp:283-368`）；`pasteEntity`（私有，`Modification.cpp:371-395`） | 无 | 删除 |
| 死 include | `YiCAD/src/extensions/modify/commands/ModifyRotateCommand.cpp:40` | 未引用 `Modification` | 删除 `#include` |
| 死方法 | `Information::isTrimmable` 两个重载（`YiCAD/src/model/algorithm/Information.h:52-58`、`Information.cpp:93-171`） | 无 | 删除 |
| 事务薄封装 | `remove`（`Modification.cpp:72`） | `extensions/modify/commands/ModifyDeleteCommand.cpp:48` | 内联进 `ModifyDeleteCommand::deleteSelection` |
| 事务薄封装 | `move`（`Modification.cpp:397`） | `extensions/modify/commands/ModifyMoveCommand.cpp:186`；`tests/interaction/test_selection_set.cpp:172` | 内联进 `ModifyMoveCommand::commitMove` |
| 事务薄封装 | `moveRef` + `MoveRefData`（`Modification.h:92`、`Modification.cpp:1235`） | `application/EditTool.cpp:262-266`（非扩展） | 内联进 `EditTool::commit`（补代理过滤） |
| 事务薄封装 | `copy` / `copyEntity`（`Modification.cpp:93-145`） | `extensions/edit/commands/EditCopyCommand.cpp:118`；`tests/geometry/test_geometry_document_transfer.cpp:60`；`tests/interaction/test_document_listener.cpp:161` | 复制下沉为 `DmClipboard::copyFrom`；剪切事务归 `EditCopyCommand::commitCopy` |
| 修剪/打断 | `trim` / `tryTrim`（`Modification.cpp:415-661`） | `extensions/modify/commands/ModifyTrimCommand.cpp:132,200` | 纯求解迁入 `model/algorithm/CurveTrim::trim`；事务与预览着色归 `ModifyTrimCommand` |
| 修剪/打断 | `cut` / `tryCut2P` / `cut2P`（`Modification.cpp:663-782`） | `extensions/modify/commands/ModifyCutCommands.cpp:114,178,327` | 两点纯求解迁入 `CurveTrim::breakBetween`；单点打断调 `DmEntity::splitAt`；事务与预览着色归 `ModifyCutCommands` |
| 类型判断 | `isCutableEntity`（`Modification.cpp:784-802`） | `ModifyCutCommands.cpp:360`；`ModifyBevelCommand.cpp:376,440,453`；`ModifyRoundCommand.cpp:357,420,433`；内部 `cutEntity1P` / `cutEntity2P` | 几何能力下沉为 `DmEntity::canSplit()` / `canSplitAtPoint()`；编辑态判断归 `ModifySplitHelpers.h` |
| 核心切割 | `cutEntity1P` / `cutEntity2P` / `cutForPolyline`（`Modification.cpp:804-1172`） | 仅内部 `tryTrim` / `cut` / `cut2P` | 拆为 `DmEntity::splitAt` / `splitBetween` 与 6 个实体子类覆写 |
| 求交辅助 | `getIntersectionOfContainer`（`Modification.cpp:1223-1233`） | 仅内部 `tryTrim` | 迁入 `CurveTrim.cpp` 匿名命名空间 |
| 数据替换 | `updateEntityData`（`Modification.cpp:1174-1221`） | `ModifyExtendCommand.cpp:203`；内部 `trim` / `cut` / `cut2P` | 拆为 `DmEntity::copyGeometryFrom` 多态虚方法 |

> 注：`git grep -n "Modification"` 命中的 `BlockEditTool::hasModifications`、`QFileDevice::FileModificationTime`、`ai/support/13-ai-assistant.md` 的文档描述、`LICENSE` 与历史计划文档均与 `Modification` 类无关。

### 2.2 现有问题与隐性缺陷

1. **架构割裂**：同类的旋转、缩放、镜像、阵列复制、单偏移、延伸、倒角、倒圆、分解、反转与 `EditPasteCommand` 早已绕开 `Modification`，直接操作 `Transaction` 与 `DmEntity`；只剩删除、移动、复制/剪切、修剪、打断和夹点拖动仍绕一层 `Modification`。
2. **Model 层被 UI 与命令耦合**：
   - `Modification.cpp:56` 硬编码修剪/打断预览色 `REMOVED_ENTITY_COLOR(70, 70, 70)`。
   - `Modification.cpp:95-143` 直接操作全局单例 `DMCLIPBOARD`。
   - 7 条命令级撤销事务文案用 `QObject::tr(...)` 写在 `Modification.cpp`，译文散落在根 `YiCAD/ts/YiCAD_zh_cn.ts`（`:499-528`、`:655`），而非所属类/扩展的 `.ts`。
3. **集中式 `switch (getEntityType())` 与三份重复判断**：
   - `isCutableEntity` / `cutEntity1P` / `cutEntity2P` / `updateEntityData` 全部在外部按类型枚举 `switch`，而样条打断 `DmSpline::cutForSpline` / `cutForSpline2P_Closed`（`DmSpline.cpp:1007-1170`）又已经写在实体类上，风格割裂且不利于扩展新曲线。
   - “是否可裁剪/打断”存在三份不一致实现：`Modification::isCutableEntity`（含圆、锁定/可见）、`ModifyCutTool::entityTrimmable`（不含圆、不查锁定/可见、未排除闭合椭圆/样条）和已无调用者的 `Information::isTrimmable`。
4. **潜藏 Bug 1（两点打断圆静默失效并泄漏内存）**：`Modification::cut2P`（`Modification.cpp:768-770`）对 `DmCircle` 调用 `updateEntityData(circle, arc)`，但 `updateEntityData` 的 `switch` 不含 `DM::EntityCircle`，导致圆本身未改、产出的弧未加入文档且 `remainEnt1` 未释放。
5. **潜藏 Bug 2（修剪丢失 `ByLayer`）**：`Modification::tryTrim`（`Modification.cpp:494-495`）调用 `cutEntity->getPen()`（默认 `resolve = true`），会把 `ByLayer` / `ByBlock` 展开成具体颜色线宽写死到保留段；而 `cutEntity1P` / `cutEntity2P` 使用 `getPen(false)` / `getLayer(false)`。
6. **一致性缺口（`EditTool` 未过滤代理权限）**：`EditTool::commit()`（`EditTool.cpp:261`）直接把 `m_selection->entities()` 交给 `moveRef`，未经过 `allowedForProxies(..., DmProxyFlags::Transform)`，对仅含不可变换代理的选择集会提交空事务。

---

## 3. 目标结构与精确接口契约

### 3.1 Model 实体层（`YiCAD/src/model/entity/`）

在 `DmEntity.h` 补充 `#include <memory>`、`#include <vector>`，新增以下 5 个虚方法（放在 `moveRef` 附近）：

```cpp
/// @brief 几何上是否支持打断/修剪（仅表达几何能力，不含锁定、可见等编辑态判断）
/// @return 支持打断或修剪返回 true；默认返回 false
virtual bool canSplit() const;

/// @brief 几何上是否支持单点打断（闭合曲线不支持单点打断）
/// @return 支持单点打断返回 true；默认返回 canSplit()
virtual bool canSplitAtPoint() const;

/// @brief 单点打断：在 cutCoord 处把实体切分为多段（通常为 2 段）
/// @param cutCoord 打断点坐标（须有效、不在起终点处且位于实体上）
/// @param outSegments 输出切分后的子实体列表；进入函数先清空，失败时保持为空
/// @return 成功返回 true
virtual bool splitAt(const DmVector& cutCoord,
                     std::vector<std::unique_ptr<DmEntity>>& outSegments) const;

/// @brief 两点打断：在 firstCoord 与 secondCoord 处切分实体
/// @param firstCoord 第一打断点
/// @param secondCoord 第二打断点
/// @param outSegments 输出切分后的子实体列表；进入函数先清空，失败时保持为空
/// @return 成功返回 true
virtual bool splitBetween(const DmVector& firstCoord,
                          const DmVector& secondCoord,
                          std::vector<std::unique_ptr<DmEntity>>& outSegments) const;

/// @brief 从同类实体拷贝几何数据并更新包围盒/缓存（用于就地替换并保留实体 ID）
/// @param other 数据来源实体
/// @return 类型匹配且更新成功返回 true；默认返回 false
virtual bool copyGeometryFrom(const DmEntity& other);
```

**必须严格遵守的 6 条契约**：

1. **默认值**：`DmEntity::canSplit()` 返回 `false`；`canSplitAtPoint()` 返回 `canSplit()`；`splitAt()` 先 `outSegments.clear()` 再返回 `false`；`copyGeometryFrom()` 返回 `false`。
2. **属性继承与所有权**：所有 `splitAt` / `splitBetween` 产出的子实体 `parent` 均传 `nullptr`，均复制 `setPen(getPen(false))` 与 `setLayer(getLayer(false))`（保留 `ByLayer` / `ByBlock`），并保证已调用 `update()`。每次调用前先 `outSegments.clear()`；中途失败时 `outSegments` 必须保持为空且不能泄漏任何临时实体。
3. **单点打断公共守卫**（可在 `DmEntity.cpp` 匿名辅助或受保护静态函数统一校验）：
   - `cutCoord.valid`
   - `canSplitAtPoint()`
   - `cutCoord.distanceTo(getStartpoint()) >= DM_TOLERANCE && cutCoord.distanceTo(getEndpoint()) >= DM_TOLERANCE`
   - `isPointOnEntity(cutCoord)`
4. **`DmEntity::splitBetween` 默认实现的回退语义（极易踩坑！）**：
   - 先 `outSegments.clear()`。
   - 校验：`firstCoord.valid && secondCoord.valid`、`firstCoord.distanceTo(secondCoord) >= DM_TOLERANCE`、`canSplit()`、`isPointOnEntity(firstCoord) && isPointOnEntity(secondCoord)`。
   - 尝试 `splitAt(firstCoord, firstPass)`：
     - **若成功**（通常得 2 段 `firstPass[0]`、`firstPass[1]`）：尝试在 `firstPass[0]` 上 `splitAt(secondCoord, secondPass)`；若失败再尝试在 `firstPass[1]` 上 `splitAt(secondCoord, secondPass)`。
       - 若二次打断成功：输出未再切的那 1 段 + `secondPass` 的全部段（共 3 段）。
       - 若二次打断都失败（例如 `secondCoord` 恰好在原曲线端点上）：直接输出 `firstPass`（2 段）。
     - **若 `splitAt(firstCoord, ...)` 失败**（例如 `firstCoord` 恰好在开曲线端点上，这在**单交点修剪**的二次打断里必然出现！）：必须**回退**调用 `splitAt(secondCoord, outSegments)` 并返回其结果。
   - **禁止**因为其中一个点落在端点就直接返回 `false`；同时注意顺序应保持原 `Modification::cutEntity2P` 下半段（`Modification.cpp:985-1015`）等价的分割语义。
5. **闭合曲线 `splitBetween` 输出顺序约定**：
   - `DmCircle`、闭合 `DmEllipse`、闭合 `DmSpline` 覆写 `splitBetween` 时固定输出 2 段：`outSegments[0]` 为原 `cut1`（`firstCoord → secondCoord`，`CurveTrim::breakBetween` 将其作为待删段），`outSegments[1]` 为原 `cut2`（补弧/保留段）。
   - `CurveTrim::trim` 不依赖上述顺序，统一通过 `isPointOnEntity(mouseOnEnt)` 定位鼠标所在段。
6. **6 个曲线实体覆写明细**：

| 实体类 | `canSplit()` | `canSplitAtPoint()` | `splitAt` | `splitBetween` | `copyGeometryFrom` |
|--------|--------------|---------------------|-----------|----------------|--------------------|
| `DmLine` | `true` | 继承 (`true`) | 拆成 `[start, cutCoord]`、`[cutCoord, end]` 两条 `DmLine` | 继承基类 | 同类型时 `setData(static_cast<const DmLine&>(other).getData()); update();` |
| `DmArc` | `true` | 继承 (`true`) | 用 `getStartAngleNormal()`、`getEndAngleNormal()`、`getCenter().angleTo(cutCoord)` 拆成两段 `DmArc`；若 `isClockwise()` 两段都调 `setClockwise(true)` | 继承基类 | 同类型时 `setData(...); update();` |
| `DmCircle` | `true` | `false` | 继承 (`false`) | `a1 = center.angleTo(firstCoord)`、`a2 = center.angleTo(secondCoord)`，拆成两段 `DmArc`（`out[0]` 为 `a1→a2`，`out[1]` 为 `a2→a1`） | **注意：`DmCircle` 当前没有 `setData`**，直接 `data = static_cast<const DmCircle&>(other).data; update();`（或顺手加 `setData(const CircleData&)`） |
| `DmEllipse` | `true` | `!isClosed()` | 仅非闭合时用 `a = getParam(getCenter().angleTo(cutCoord))` 拆成两段非闭合 `DmEllipse`（保持 `getNormal()`、`getRatio()`） | 闭合时拆为 `param1→param2`（`out[0]`）和 `param2→param1`（`out[1]`）两段非闭合 `DmEllipse`；非闭合时调用 `DmEntity::splitBetween` | 同类型时 `setData(...); update();` |
| `DmPolyline` | `true` | 继承 (`true`) | 迁入原 `Modification::cutForPolyline`（`Modification.cpp:1017-1172`）：顶点 `DM_TOLERANCE2` 分支（闭合多段线 `vertices2` 补回 `vertices.front()`）、非顶点按直线/圆弧段凸度与线宽插值拆分，两段均 `closed = false` 并 `update()` | 继承基类 | 同类型时 `setData(...); update();` |
| `DmSpline` | `true` | `!isClosed()` | 调用 `DmSpline::cutForSpline`（**须先将其第二参由 `DmSpline*` 改为 `const DmSpline*`**，内部本来就立刻 `clone()`，不修改原样条） | 闭合时调用 `DmSpline::cutForSpline2P_Closed`（`out[0] = cut1`、`out[1] = cut2`）；非闭合时调用 `DmEntity::splitBetween` | 同类型时 `setData(...); update();` |

### 3.2 Model 算法与文档层（`YiCAD/src/model/algorithm/` 与 `document/`）

#### 新增 `YiCAD/src/model/algorithm/CurveTrim.{h,cpp}`

风格对齐 `YiCAD/src/model/algorithm/HatchPatternClipper.h`：

```cpp
/// @brief 曲线裁剪或两点打断的纯几何计算结果（不含预览颜色与文档状态）
struct CurveTrimResult
{
    std::vector<std::unique_ptr<DmEntity>> remaining; ///< 保留段
    std::unique_ptr<DmEntity> removed;                ///< 待删段（保留原实体画笔与图层，未上预览色）
};

/// @brief 曲线裁剪与两点打断的无状态纯几何算法
class CurveTrim
{
public:
    /// @brief 按边界实体集与拾取点计算修剪结果
    static bool trim(std::span<DmEntity* const> boundaries,
                     const DmEntity* target,
                     const DmVector& pickPoint,
                     CurveTrimResult& out);

    /// @brief 按两点计算打断并移除中间段的结果
    static bool breakBetween(const DmEntity* target,
                             const DmVector& firstCoord,
                             const DmVector& secondCoord,
                             CurveTrimResult& out);
};
```

关键细节：
- `CurveTrim::trim`：
  - 先清空 `out.remaining.clear(); out.removed.reset();`。
  - 入口检查 `target && !target->isLocked() && target->isVisible() && target->canSplit()`。
  - 遍历 `boundaries` 时自动跳过 `ent == nullptr || ent == target`（调用方不必再复制一份边界列表并手动 `erase` 目标实体）。
  - 支持 `ent->isContainer()` 与 `target->isContainer()`（原 `Modification::getIntersectionOfContainer` 迁入 `CurveTrim.cpp` 匿名命名空间）；`sol.distinct()` 去重，无交点返回 `false`。
  - 计算投影点 `mouseOnEnt = target->getNearestPointOnEntity(pickPoint, true, &maxDist, nullptr)`。
  - 对交点切分找待删段：交点数 `>= 2` 时先调 `target->splitBetween(intersectPts[0], intersectPts[1], splitEntities)`，再用后续交点逐个找能 `splitAt` 的子段继续细切；仅 1 个交点时调 `target->splitAt(intersectPts[0], splitEntities)`。
  - 在 `splitEntities` 中找包含 `mouseOnEnt` 的子段，取其 `delBegin = getStartpoint()`、`delEnd = getEndpoint()`，随后丢弃 `splitEntities` 并对原 `target` 再调一次 `target->splitBetween(delBegin, delEnd, finalPieces)`（避免非删除侧被其他交点切碎）。
  - 从 `finalPieces` 中把首个满足 `seg->isPointOnEntity(mouseOnEnt)` 的段移入 `out.removed`，其余移入 `out.remaining`。若 `out.removed == nullptr` 返回 `false` 并清空 `out`。
  - **绝不设置 `REMOVED_ENTITY_COLOR`**；子段已由 `splitAt` / `splitBetween` 继承 `getPen(false)` 与 `getLayer(false)`，不再用 `getPen(true)` 展开 `ByLayer`。
- `CurveTrim::breakBetween`：
  - 先清空 `out.remaining.clear(); out.removed.reset();`。
  - 入口检查 `target && !target->isLocked() && target->isVisible() && target->canSplit()`、`firstCoord.valid && secondCoord.valid`、`firstCoord.distanceTo(secondCoord) >= DM_TOLERANCE`。
  - 调用 `target->splitBetween(firstCoord, secondCoord, pieces)`，失败返回 `false`。
  - 若 `!target->canSplitAtPoint()`（闭合曲线：圆、闭合椭圆、闭合样条）：按 3.1 节第 5 条，`pieces.size() >= 2` 时 `pieces[0]` 移入 `out.removed`，其余移入 `out.remaining`。
  - 若为非闭合曲线：满足 `seg->isPointOnEntity(firstCoord) && seg->isPointOnEntity(secondCoord)` 的段移入 `out.removed`（若出现多段匹配，取首个），其余移入 `out.remaining`。若 `out.remaining.empty()`（没有留下任何实体）按需返回 `true`（与原 `tryCut2P` 一致；调用方 `commitSplitReplacement` 对空 `remaining` 会执行 `remove(target)`），若 `pieces` 为空返回 `false`。
- 删除 `Information.h:52-58` 与 `Information.cpp:93-171` 中无调用者的两个 `Information::isTrimmable` 重载。

#### 扩展 `YiCAD/src/model/document/DmClipboard.{h,cpp}`

新增方法（保留原有 `clear` / `addEntity` / `count` / `getDocument`）：

```cpp
/// @brief 清空剪贴板，同步来源文档单位，并将指定实体按 -ref 平移克隆后放入剪贴板
/// @param source 来源文档；为空时剪贴板单位设为 DM::None
/// @param ents 待复制的实体列表（忽略空指针元素）
/// @param ref 参考点，每个副本平移 -ref
/// @details 纯数据操作：不涉及事务，也不修改或删除来源文档中的实体
void copyFrom(const DmDocument* source,
              const std::vector<DmEntity*>& ents,
              const DmVector& ref);
```

实现等价于原 `Modification::copy`（不含剪切分支）与 `Modification::copyEntity`：
- `clear();`
- `m_pDocument->setUnit(source ? source->getUnit() : DM::None);`
- 对每个非空 `e`：`DmEntity* c = e->clone(); c->move(-ref); addEntity(c);`

### 3.3 Application 层（`YiCAD/src/application/EditTool.{h,cpp}`）

- `EditTool.h`：补充 `#include <QCoreApplication>`，在类定义内加入 `Q_DECLARE_TR_FUNCTIONS(EditTool)`（使 `lupdate` 能识别 `EditTool` 的 `tr()` 上下文）。
- `EditTool.cpp`：删除 `#include "Modification.h"`，补充 `#include "EntityTable.h"`、`#include "ProxyPermissions.h"`、`#include "Transaction.h"`。
- `EditTool::commit(QMouseEvent* e)`：

```cpp
const std::vector<DmEntity*> ents =
    allowedForProxies(m_selection->entities(), DmProxyFlags::Transform);
if (!ents.empty() && m_pDocument)
{
    Transaction t(tr("move ref").toStdString(), m_pDocument);
    t.start();
    auto* entTable = m_pDocument->getEntityTable();
    for (DmEntity* ent : ents)
    {
        entTable->startModify(ent);
        ent->moveRef(m_base, target - m_base);
    }
    t.commit();
}
```

- 夹点编辑落位后仍保持选择集选中状态，与改前一致。

### 3.4 Extensions 层（`extensions/edit/` 与 `extensions/modify/`）

1. **`YiCAD/src/extensions/edit/commands/EditCopyCommand.cpp`**：
   - 删除 `#include "Modification.h"`，补充 `#include "DmClipboard.h"`、`#include "Transaction.h"`。
   - `commitCopy()`：先调用 `DMCLIPBOARD->copyFrom(document(), ents, referencePoint);`。
   - 当 `!m_copy`（剪切）且 `document() && !ents.empty()` 时，开启 `Transaction t(tr("Cut").toStdString(), document());`，`t.start();`，遍历 `entTable->remove(e->getId());`，`t.commit();`（`EditCopyCommand` 已有 `Q_DECLARE_TR_FUNCTIONS(EditCopyCommand)`）。
   - 保持复制/剪切后 `selection()->clear()`、通知选择计数并 `finish()`，与同目录 `EditPasteCommand.cpp` 完全对称。

2. **`YiCAD/src/extensions/modify/commands/ModifyDeleteCommand.{h,cpp}`**：
   - 头文件补充 `#include <QCoreApplication>` 与 `Q_DECLARE_TR_FUNCTIONS(ModifyDeleteCommand)`。
   - `deleteSelection()` 删除 `#include "Modification.h"`，补充 `#include "Transaction.h"`，在 `ents` 非空时开启 `Transaction(tr("Delete Entities").toStdString(), doc)` 遍历 `table->remove(e->getId())` 提交。

3. **`YiCAD/src/extensions/modify/commands/ModifyMoveCommand.cpp`**：
   - 删除 `#include "Modification.h"`，补充 `#include "Transaction.h"`。
   - `commitMove()`（`ModifyMoveCommand` 已有 `Q_DECLARE_TR_FUNCTIONS(ModifyMoveCommand)`）内联 `Transaction(tr("Move").toStdString(), document())`，遍历 `entTable->startModify(e); e->move(target - reference);` 提交。

4. **`YiCAD/src/extensions/modify/commands/ModifyRotateCommand.cpp`**：
   - 删除第 40 行未使用的 `#include "Modification.h"`。

5. **`YiCAD/src/extensions/modify/commands/ModifyExtendCommand.cpp`**：
   - 删除 `#include "Modification.h"`；第 203 行 `Modification::updateEntityData(m_entToTrim, extendEnt)` 改为 `m_entToTrim->copyGeometryFrom(*extendEnt)`。

6. **新增 `YiCAD/src/extensions/modify/commands/ModifySplitHelpers.h`**（仅 `extensions/modify/` 内部使用的头文件，按目录自动进入 `YiCadExt_modify`，不暴露给其他扩展或核心层）：
   - `inline const DmColor kRemovedPreviewColor(70, 70, 70);`（把预览灰色归还到命令层）。
   - `inline bool isEditableSplitEntity(const DmEntity* e)`：`return e && !e->isLocked() && e->isVisible() && e->canSplit();`
   - `inline bool isEditableSplitAtPointEntity(const DmEntity* e)`：`return e && !e->isLocked() && e->isVisible() && e->canSplitAtPoint();`
   - `inline void applyRemovedPreviewPen(DmEntity& removed, const DmEntity& source)`：
     ```cpp
     const DmPen srcPen = source.getPen(false);
     removed.setPen(DmPen(kRemovedPreviewColor, srcPen.getWidth(), srcPen.getLineType()));
     removed.setLayer(source.getLayer(false));
     ```
   - `inline void commitSplitReplacement(DmDocument* doc, const std::string& txName, DmEntity* target, std::vector<std::unique_ptr<DmEntity>>& remaining)`：
     > **关键坑点（撤销快照时序！）**：必须**先检查类型匹配并调用 `table->startModify(target)`，然后才能调用 `target->copyGeometryFrom(*remaining.front())`**！如果先调 `copyGeometryFrom` 再调 `startModify`，撤销命令会拍下已经修改过的新几何，导致 Undo 彻底失效。

     ```cpp
     if (!doc || !target)
     {
         return;
     }
     Transaction t(txName, doc);
     t.start();
     EntityTable* table = doc->getEntityTable();
     if (!remaining.empty() && target->getEntityType() == remaining.front()->getEntityType())
     {
         table->startModify(target);
         (void)target->copyGeometryFrom(*remaining.front());
         for (std::size_t i = 1; i < remaining.size(); ++i)
         {
             if (remaining[i])
             {
                 table->add(remaining[i].release());
             }
         }
         remaining.clear();
     }
     else
     {
         // 例如 DmCircle 拆成 DmArc（类型不同），或整条实体被完全删去（remaining 为空）
         table->remove(target);
         for (auto& seg : remaining)
         {
             if (seg)
             {
                 table->add(seg.release());
             }
         }
         remaining.clear();
     }
     t.commit();
     ```

7. **`ModifyBevelCommand.cpp` 与 `ModifyRoundCommand.cpp`**：
   - 将 `Modification::isCutableEntity(...)` 替换为 `isEditableSplitEntity(...)`，将 `#include "Modification.h"` 替换为 `#include "ModifySplitHelpers.h"`。

8. **`ModifyTrimCommand.cpp`**：
   - 将 `#include "Modification.h"` 替换为 `#include "CurveTrim.h"` 与 `#include "ModifySplitHelpers.h"`。
   - 预览：直接调用 `CurveTrim::trim(m_seleltedEnts, m_entUnderCursor, pointOnEnt, result)`（不再手动拷贝 `selectedEntsCopy` 并 `erase`）；若成功，对 `result.removed` 调 `applyRemovedPreviewPen(*result.removed, *m_entUnderCursor)` 后 `.release()` 交给预览容器，其余 `result.remaining` `.release()` 交给预览容器。
   - 提交：调用 `CurveTrim::trim(m_seleltedEnts, m_entToTrim, m_trimPt, result)`；若成功，调用 `commitSplitReplacement(document(), ModifyTrimCommand::tr("Trim").toStdString(), m_entToTrim, result.remaining)`，并把 `m_entToTrim` 从 `m_seleltedEnts` 移除，然后 `highlightLimitingEntities()`。

9. **`ModifyCutCommands.cpp`**：
   - 将 `#include "Modification.h"` 替换为 `#include "CurveTrim.h"` 与 `#include "ModifySplitHelpers.h"`。
   - `ModifyCutTool`：删除手写的 `entityTrimmable`，第一步选实体改用 `isEditableSplitAtPointEntity(cutEntity)`（提示语可按现有文案保持不变）；提交调用 `cutEntity->splitAt(cutCoord, segs)` 与 `commitSplitReplacement(document(), ModifyCutCommand::tr("cut entity").toStdString(), cutEntity, segs)`。
   - `ModifyCut2PTool`：第一步选实体改用 `isEditableSplitEntity(cutEntity)`；预览调用 `CurveTrim::breakBetween(cutEntity, firstCoord, secondCoord, result)`，用 `applyRemovedPreviewPen` 着色 `result.removed` 后把全部段放入预览容器；提交调用 `CurveTrim::breakBetween(...)` 与 `commitSplitReplacement(document(), ModifyCut2PCommand::tr("cut entity 2P").toStdString(), cutEntity, result.remaining)`。

---

## 4. 实施步骤（6 个可分会话独立执行的阶段）

每一步必须单独提交；每一步完成时必须通过 `python tools/check_layering.py`、构建和 `ctest`，并回填第 8 节。

| 步 | 内容 | 行为变化 | 前置依赖 |
|----|------|----------|----------|
| 0 | 设计定案并编写本文档 | 无 | — |
| 1 | Model 实体多态原语：`DmEntity` 5 个虚方法 + 6 个曲线子类覆写 + `test_geometry_curve_split.cpp` | 无（旧 `Modification` 暂保留） | 第 0 步 |
| 2 | Model 算法与剪贴板：`CurveTrim.{h,cpp}` + `DmClipboard::copyFrom` + 删 `Information::isTrimmable` + 迁移 `test_geometry_document_transfer.cpp` | 无（旧 `Modification` 暂保留） | 第 1 步 |
| 3 | 迁移 `application/EditTool` 与 `extensions/edit/EditCopyCommand` | 见第 5 节第 3 项 | 第 2 步 |
| 4 | 迁移 `extensions/modify/` 全部 8 个命令文件 + 新增 `ModifySplitHelpers.h` | 见第 5 节第 1、2、4 项 | 第 2 步（建议第 3 步之后） |
| 5 | 迁移剩余测试、删除 `Modification.{h,cpp}` 与 `src/model/edit/`、更新 CMake 与文档 | 无 | 第 3、4 步 |
| 6 | 刷新并迁移 7 条翻译文案、全链路构建/测试/安装/界面走查并收尾 | 中文撤销译文迁至新上下文，文案不变 | 第 5 步 |

### 各阶段执行清单

#### 第 1 步：Model 实体多态原语
- **做什么**：
  1. 在 `DmEntity.{h,cpp}` 增加 3.1 节的 5 个虚方法，实现公共守卫与带端点回退的 `DmEntity::splitBetween`。
  2. 在 `DmLine`、`DmArc`、`DmCircle`、`DmEllipse`、`DmPolyline`、`DmSpline` 覆写对应方法；`DmSpline::cutForSpline(const DmVector&, DmSpline*, ...)` 第二参改为 `const DmSpline*`（同步更新 `DmSpline.h`、`DmSpline.cpp`）。
  3. 在 `tests/geometry/` 新增 `test_geometry_curve_split.cpp` 并在 `tests/geometry/CMakeLists.txt` 登记，覆盖：
     - 非曲线实体（如 `DmPoint`、`DmText`）`canSplit() == false`；
     - 6 种曲线 `canSplit()` / `canSplitAtPoint()`；
     - `DmLine`、`DmArc`、开 `DmEllipse`、`DmPolyline`（顶点打断、闭合多段线拆成开多段线、直线段/圆弧段凸度与线宽插值）、开 `DmSpline` 的 `splitAt` 与 `splitBetween`；
     - **关键回归**：开曲线 `splitBetween` 其中一点恰在端点上时的回退（产出 2 段而非失败）；
     - `DmCircle`、闭合 `DmEllipse`、闭合 `DmSpline` 的 `splitAt` 返回 `false`、`splitBetween` 产出 2 段且顺序符合约定；
     - 子段保留 `getPen(false)`（含 `ByLayer`）与 `getLayer(false)`；
     - 失败用例（无效点、两点重合、点不在实体上）返回 `false` 且 `outSegments` 为空；
     - 6 种曲线的 `copyGeometryFrom` 同类成功且更新包围盒，异类（如 `DmCircle ← DmArc`）返回 `false`。
- **不做什么**：不动 `Modification.{h,cpp}`、不动 `extensions/`、不动 `EditTool`。
- **验证**：`python tools/check_layering.py`、`cmake --build --preset Release`、`ctest --test-dir build/Release -C Release --output-on-failure`（重点确认 `test_geometry` 全绿）。

#### 第 2 步：Model 纯裁剪算法与剪贴板接口
- **做什么**：
  1. 新增 `YiCAD/src/model/algorithm/CurveTrim.h`、`CurveTrim.cpp`（按 3.2 节契约，不含 `REMOVED_ENTITY_COLOR`、不含事务）。
  2. 在 `DmClipboard.{h,cpp}` 新增 `copyFrom(const DmDocument*, const std::vector<DmEntity*>&, const DmVector&)`。
  3. 删除 `Information.h:52-58` 与 `Information.cpp:93-171` 的两个 `isTrimmable` 重载。
  4. 在 `test_geometry_curve_split.cpp` 补充 `CurveTrim::trim`（单交点、多交点保留未删侧完整、容器边界、目标自身在边界列表内、`ByLayer` 画笔保留、锁定/隐藏返回 `false`、返回值无预览灰）与 `CurveTrim::breakBetween`（开曲线 3 段/2 段、闭合圆/椭圆/样条 2 段、`out.removed` 顺序与画笔未被改色）用例。
  5. 修改 `tests/geometry/test_geometry_document_transfer.cpp:60` 改用 `DMCLIPBOARD->copyFrom(&source, all, DmVector(0.0, 0.0))` 并移除 `#include "Modification.h"`。
- **不做什么**：不动 `Modification.{h,cpp}`、不动 `extensions/`、不动 `EditTool`。
- **验证**：同第 1 步。

#### 第 3 步：迁移 `EditTool` 与 `EditCopyCommand`
- **做什么**：
  1. 按 3.3 节改写 `YiCAD/src/application/EditTool.{h,cpp}`（加 `Q_DECLARE_TR_FUNCTIONS(EditTool)`、内联事务、补 `allowedForProxies(..., DmProxyFlags::Transform)`）。
  2. 按 3.4 节第 1 项改写 `YiCAD/src/extensions/edit/commands/EditCopyCommand.cpp`。
  3. 更新 `tests/interaction/test_edit_tool.cpp` 文件头注释，并新增一条用例：选择集仅含不允许 `Transform` 的代理实体时，夹点拖动落位不提交空事务（`undo` 栈不增长）。
- **不做什么**：不动 `extensions/modify/`、不删 `Modification.{h,cpp}`。
- **验证**：`python tools/check_layering.py`、`cmake --build --preset Release`、`ctest --test-dir build/Release -C Release --output-on-failure`（重点确认 `test_edit_tool` 与 `test_modify_commands` 中复制/剪切用例全绿）。

#### 第 4 步：迁移 `extensions/modify/` 全部调用方
- **做什么**：
  1. 新增 `YiCAD/src/extensions/modify/commands/ModifySplitHelpers.h`（严格守住 `startModify` 在 `copyGeometryFrom` 之前的顺序）。
  2. 按 3.4 节第 2–9 项依次修改：`ModifyDeleteCommand.{h,cpp}`、`ModifyMoveCommand.cpp`、`ModifyRotateCommand.cpp`、`ModifyExtendCommand.cpp`、`ModifyBevelCommand.cpp`、`ModifyRoundCommand.cpp`、`ModifyTrimCommand.cpp`、`ModifyCutCommands.cpp`。
  3. 检查整个 `YiCAD/src/extensions/modify/` 中已无任何 `#include "Modification.h"` 或 `Modification` 符号。
- **不做什么**：暂不删 `Modification.{h,cpp}`（留给第 5 步连同测试与 CMake 一起收尾）。
- **验证**：`python tools/check_layering.py`、`cmake --build --preset Release`、`ctest --test-dir build/Release -C Release --output-on-failure`。

#### 第 5 步：清理测试、删除 `Modification` 与 `src/model/edit/`
- **做什么**：
  1. 更新 `tests/interaction/test_selection_set.cpp:172-173`：改为直接 `Transaction` + `startModify` + `move`，移除 `#include "Modification.h"`。
  2. 更新 `tests/interaction/test_document_listener.cpp:153-170`：将 `Modification复制不改选中状态也不通知` 改为测试 `DMCLIPBOARD->copyFrom(...)` 不改选择集也不通知文档监听者，移除 `#include "Modification.h"`。
  3. 在 `tests/interaction/test_modify_commands.cpp` 更新提及 `Modification` 的旧注释，并补充端到端交互测试：
     - `ext.modify.cut` 完整单点打断直线并验证撤销/重做（保留原实体 ID、新增第二段）；
     - `ext.modify.cut_2p` 对 `DmCircle` 两点打断并验证撤销/重做（原圆删除、新增圆弧、不泄漏、Undo 恢复原圆）；
     - `ext.modify.trim` 修剪 `ByLayer` 实体后保留段仍为 `ByLayer`。
  4. 删除 `YiCAD/src/model/edit/Modification.h`、`YiCAD/src/model/edit/Modification.cpp` 及空目录 `YiCAD/src/model/edit/`。
  5. 修改 `YiCAD/CMakeLists.txt`（`:85` 注释、`:109` `yicad_collect_sources`、`:458` `target_include_directories`）：移除 `src/model/edit`。
  6. 更新 `YiCAD/src/render/view/IDocumentView.h:31` 历史说明、`doc/LAYER_RESTRUCTURE_PLAN.md` 2.2 节目录说明及 `AGENTS.md`（若提及 `model/edit/`）。
- **验证**：执行第 7 节的全部构建、测试与 `git grep` 静态检查。

#### 第 6 步：翻译迁移与全链路验收
- **做什么**：
  1. 运行 `cmake --build --preset Release --target update_translations` 刷新 `.ts` 文件（注意不要改动 `YiCAD/ts/qtbase_zh_CN.ts`）。
  2. 按下表将原 `YiCAD/ts/YiCAD_zh_cn.ts` 的 7 条 `QObject` 撤销名称译文迁入对应新上下文，清理已标记为 vanished 的旧条目：

| 原 `QObject` 源文案 | 原中文译文 | 新 `.ts` 文件 | 新上下文 |
|---------------------|------------|---------------|----------|
| `"move ref"` | 移动引用点 | `YiCAD/ts/YiCAD_zh_cn.ts` | `EditTool` |
| `"Cut"` | 剪切 | `YiCAD/src/extensions/edit/ts/edit_zh_cn.ts` | `EditCopyCommand` |
| `"Delete Entities"` | 删除实体 | `YiCAD/src/extensions/modify/ts/modify_zh_cn.ts` | `ModifyDeleteCommand` |
| `"Move"` | 移动 | `YiCAD/src/extensions/modify/ts/modify_zh_cn.ts` | `ModifyMoveCommand` |
| `"Trim"` | 修剪 | `YiCAD/src/extensions/modify/ts/modify_zh_cn.ts` | `ModifyTrimCommand` |
| `"cut entity"` | 单点打断 | `YiCAD/src/extensions/modify/ts/modify_zh_cn.ts` | `ModifyCutCommand` |
| `"cut entity 2P"` | 2点打断 | `YiCAD/src/extensions/modify/ts/modify_zh_cn.ts` | `ModifyCut2PCommand` |

  3. 执行第 7 节完整构建、`ctest`、`cmake --install` 与 `YiCAD.exe` 界面走查（若执行环境无 GUI 操作能力，如实标注待人工走查项）。
  4. 回填第 8.6 节与文首状态，提交收尾。

---

## 5. 行为差异（与 `1db5714` 对照）

| 场景 | 改前（`1db5714`） | 改后 | 引入步骤 |
|------|--------------------|------|----------|
| `ext.modify.cut_2p` 作用于 `DmCircle` | `updateEntityData` 不含 `EntityCircle`，静默失效且泄漏 `remainEnt1` | 自动走“删圆 + 加圆弧”，支持撤销重做 | 第 4 步 |
| `ext.modify.trim` 修剪 `ByLayer` / `ByBlock` 实体 | `getPen()`（`resolve = true`）把画笔展开写死到保留段 | `getPen(false)` / `getLayer(false)` 保持随层/随块 | 第 4 步 |
| `EditTool` 夹点拖动仅含不允许 `Transform` 的代理 | 直接调 `moveRef` 并提交一条空事务 | 经 `allowedForProxies` 过滤并跳过空事务、命令行提示 | 第 3 步 |
| `ext.modify.cut` 选实体点选闭合椭圆、闭合样条或锁定/隐藏实体 | 允许进入第二步再静默失败 | 第一步即由 `isEditableSplitAtPointEntity` 拦截 | 第 4 步 |
| 删除、移动、复制、剪切、修剪、非圆打断、延伸、倒角、圆角、夹点拖动、撤销文案 | 现有行为与中文文案 | 行为与中文文案保持一致（译文归入新上下文） | 第 3–6 步 |

---

## 6. 已定决策（D1–D8）

| 编号 | 决策 | 结论与理由 | 状态 |
|------|------|------------|------|
| D1 | `DmEntity::moveRef` 与曲线打断/几何数据替换归属 | 留在 `YiCAD/src/model/entity/` 作为多态虚方法；不迁到 `extensions/modify/`，消灭外部 `switch (entityType)`，与 `move`/`rotate`/`scale`/`mirror`/`DmSpline::cutForSpline` 同层 | 已定（2026-12-31） |
| D2 | `EditTool` 归属 | 留在 `YiCAD/src/application/` 作为空闲态画布基础直接操纵工具；事务与代理权限过滤内联在 `EditTool::commit()` | 已定（2026-12-31） |
| D3 | 无状态裁剪 / 两点打断算法归属 | 留在 `YiCAD/src/model/algorithm/CurveTrim.{h,cpp}`：无事务、无 UI 预览灰、返回 `std::unique_ptr`，可被 `test_geometry` 与其他模块直接复用 | 已定（2026-12-31） |
| D4 | 剪贴板复制接口归属 | 在 `YiCAD/src/model/document/DmClipboard` 增加 `copyFrom(...)`；剪切时的删除事务归 `EditCopyCommand`（与 `EditPasteCommand` 对称） | 已定（2026-12-31） |
| D5 | 预览灰 `REMOVED_ENTITY_COLOR`、编辑态校验与替换提交 | 归 `YiCAD/src/extensions/modify/commands/ModifySplitHelpers.h`（仅 `modify` 扩展内部使用），`startModify` 必须在 `copyGeometryFrom` 之前 | 已定（2026-12-31） |
| D6 | 老 Bug 与权限缺口处理 | 本次顺带修复 `DmCircle` 两点打断、`tryTrim` 保留 `ByLayer` 并补齐 `EditTool` 的 `ProxyPermissions` 过滤 | 已定（2026-12-31） |
| D7 | 废弃代码清理 | 删除 `YiCAD/src/model/edit/Modification.{h,cpp}`、空目录 `src/model/edit/`、7 个死 `*Data` 类、注释掉的 `paste*` 函数及无调用者的 `Information::isTrimmable` | 已定（2026-12-31） |
| D8 | 范围边界 | `ModifyExtendCommand` / `ModifyBevelCommand` / `ModifyRoundCommand` 内部的纯几何求解下沉至 `model/algorithm/`，以及 `EditTool` 的 `IGripEditHandler` / `IEditBehavior` 扩展点，**均不纳入本方案**，后续按需另立方案 | 已定（2026-12-31） |

---

## 7. 验证与编译期保证

每步必跑（Debug 配置将 `Release` 替换为 `Debug`）：

```powershell
python tools/check_layering.py
cmake --build --preset Release
ctest --test-dir build/Release -C Release --output-on-failure
```

第 5 步起必过的静态检查：

- `git grep -n "Modification" YiCAD/src/ tests/` 不再命中 `Modification` 类（只允许 `BlockEditTool::hasModifications`、`FileModificationTime` 等无关标识符）。
- `git grep -n "REMOVED_ENTITY_COLOR" YiCAD/src/model/` 返回空。
- `git grep -n "isTrimmable" YiCAD/ tests/` 返回空。
- 目录 `YiCAD/src/model/edit/` 不存在，`YiCAD/CMakeLists.txt` 中不含 `src/model/edit`。

第 6 步必跑的安装与界面走查：

```powershell
cmake --install build/Release --config Release
```

启动 `build/Release/bin/YiCAD.exe`，逐项走查：
- 夹点拖动（直线端点/圆心等）及撤销（撤销名显示“移动引用点”）；
- 删除（撤销名“删除实体”）、移动（撤销名“移动”）、复制/剪切（撤销名“剪切”）/粘贴；
- 修剪（`ByLayer` 线修剪后仍随层、预览灰色、撤销名“修剪”、修剪掉边界后取消高亮）；
- 单点打断（直线、圆弧、多段线、样条；闭合椭圆/样条与圆被拒绝；撤销名“单点打断”）；
- 两点打断（直线、圆：圆变为圆弧且可撤销恢复；预览灰色；撤销名“2点打断”）；
- 延伸、倒角、圆角（含预览与提交）。

---

## 8. 执行记录（分会话接力）

每完成一步，执行会话必须把对应小节替换为真实记录（保留以下字段：完成日期、基线与提交号、方案未写/执行时定的细节、改动文件表、测试情况、验证结果）。

### 8.1 第 1 步：Model 实体多态原语

- 完成日期：2026-12-31
- 基线与提交号：基线 `8348baa`，本提交
- 方案未写、执行时定下的细节：
  1. 在 `DmEntity` 的 `protected:` 区段提取 3 个公共辅助函数（`validateSplitAtPoint`、`validateSplitBetweenPoints`、`applySplitSegmentAttributes`），统一 6 个曲线子类的前置守卫与未解析属性继承（`getPen(false)`、`getLayer(false)` 与 `update()`）。
  2. `DmArc`、`DmCircle`、`DmEllipse` 未覆写 `update()`（基类 `DmEntity::update()` 仅递增修订号，不重算包围盒），因此在它们的 `copyGeometryFrom()` 及新建子段时显式调用了 `calculateBorders()`，保证包围盒同步更新。
  3. 为 `DmCircle` 补充 `setData(const CircleData& d)`，与其他 5 个曲线实体接口保持一致。
  4. `DmPolyline::splitAt()` 直接从 `weights` 读取目标段线宽，规避 `DmPolyline::getSegmentInfoAt()` 在闭合末段提前返回漏写 `startWeight`/`endWeight` 的既有问题，并补上 `weights` 长度不足补零与弧长/线长除零保护。
  5. `DmSpline::cutForSpline()` 第二参数改为 `const DmSpline*` 并补空指针防护；`splitAt()` / `splitBetween()` 立即以 `std::unique_ptr<DmEntity>` 接管返回值，防止中途失败泄漏。
  6. 单元测试意外发现既有缺陷：`DmPolyline::getLength()` 在圆弧段跨越 0°（如 `3π/2 → 0`）时误用 `fabs(endAngle - startAngle)`，将 1/4 圆弧长计算为 3/4 圆弧长；本步未超范围修改 `getLength()`，测试中改用精确凸度（`±tan(π/8)`）与基于子段 `DmArc::getLength()` 的真实弧长校验。
- 改动文件表：

| 位置 | 改法 |
|------|------|
| `YiCAD/src/model/entity/DmEntity.{h,cpp}` | 补充 `<memory>`/`<vector>`；新增 5 个虚方法（`canSplit`、`canSplitAtPoint`、`splitAt`、`splitBetween`、`copyGeometryFrom`）与 3 个受保护辅助函数；实现带端点回退的 `DmEntity::splitBetween` |
| `YiCAD/src/model/entity/DmLine.{h,cpp}` | 覆写 `canSplit`、`splitAt`、`copyGeometryFrom` |
| `YiCAD/src/model/entity/DmArc.{h,cpp}` | 覆写 `canSplit`、`splitAt`（保留顺时针属性并重算包围盒）、`copyGeometryFrom`（显式 `calculateBorders()`） |
| `YiCAD/src/model/entity/DmCircle.{h,cpp}` | 新增 `setData`；覆写 `canSplit`、`canSplitAtPoint`（`false`）、`splitBetween`（输出两段 `DmArc`，顺序为 `a1→a2`、`a2→a1`）、`copyGeometryFrom`（显式 `calculateBorders()`） |
| `YiCAD/src/model/entity/DmEllipse.{h,cpp}` | 覆写 `canSplit`、`canSplitAtPoint`（`!isClosed()`）、`splitAt`、`splitBetween`（闭合直接拆两段，开曲线委派基类）、`copyGeometryFrom`（显式 `calculateBorders()`） |
| `YiCAD/src/model/entity/DmPolyline.{h,cpp}` | 覆写 `canSplit`、`splitAt`（迁入 `cutForPolyline` 逻辑，加固闭合末段线宽读取与除零/越界保护）、`copyGeometryFrom` |
| `YiCAD/src/model/entity/DmSpline.{h,cpp}` | `cutForSpline` 第二参数改为 `const DmSpline*` 并判空；覆写 `canSplit`、`canSplitAtPoint`（`!isClosed()`）、`splitAt`、`splitBetween`（闭合调用 `cutForSpline2P_Closed`，开曲线委派基类）、`copyGeometryFrom` |
| `tests/geometry/test_geometry_curve_split.cpp` | 新增 10 个用例，覆盖能力查询、6 种曲线单点/两点打断、端点回退、顺/逆时针圆弧、多段线顶点/直线/圆弧/闭合末段与线宽插值、闭合曲线输出顺序、`ByLayer` 继承与空父指针、失败清空输出列表及 `copyGeometryFrom` |
| `tests/geometry/CMakeLists.txt` | 登记 `test_geometry_curve_split.cpp` |

- 测试情况：`test_geometry` 共 60 例全部通过（含新增 `CurveSplitTest` 10 例，另有 1 个原有 `DISABLED_` 用例）。
- 验证结果：
  - `python tools/check_layering.py`：通过（头文件无重名；`application/view/` 以外不包含 `application/view/`）。
  - `cmake --build --preset Release`：全量构建通过，无新增警告（本次改动未涉及 `Modification.{h,cpp}`、`extensions/` 或 `EditTool`）。
  - `ctest --test-dir build/Release -C Release --output-on-failure`：其余 7 个测试集（`test_math`、`test_graphics`、`test_persistence`、`test_interaction`、`test_render`、`test_render_vulkan`、`shader_toolchain`）均通过；`test_geometry` 在修正 `DmPolyline::getLength()` 跨 0° 测试断言后重跑通过（60/60）。

### 8.2 第 2 步：Model 纯裁剪算法与剪贴板接口

- 完成日期：2026-12-31
- 基线与提交号：基线 `1366eb5`，本提交
- 方案未写、执行时定下的细节：
  1. `DmDocument::getUnit()` 与 `DmDocument::getVariableInt()` 底层 `DmVariableDict::getInt()` 本身已是 `const`，本次一并补齐 `const` 限定，使 `DmClipboard::copyFrom(const DmDocument*, ...)` 可直接调用 `source->getUnit()`，无需 `const_cast`。
  2. `CurveTrim::trim()` 对 `sol.distinct()` 经 `KDTree` 重排后开曲线两端点可能落在前两位、导致首次 `splitBetween(intersectPts[0], intersectPts[1], ...)` 失败的情况增加回退：向后寻找首个可用内点 `splitAt` 起切，再对其余交点继续细切。
  3. `CurveTrim.h` 直接包含 `"DmEntity.h"` 与 `"DmVector.h"`，确保 `CurveTrimResult` 中的 `std::unique_ptr<DmEntity>` 在所有调用处拥有完整类型定义。
  4. `CurveTrim::trim()` 与 `CurveTrim::breakBetween()` 均未设置 `REMOVED_ENTITY_COLOR`，也未调用 `getPen(true)`；子段画笔与图层由第 1 步各曲线实体 `applySplitSegmentAttributes()` 自动继承 `getPen(false)` / `getLayer(false)`，从根源上保留 `ByLayer` / `ByBlock`。
  5. 编写单元测试时确认 `DmLayer` 锁定/冻结 API 为 `lock(bool)` / `freeze(bool)`，非 `setLocked` / `setFrozen`。
- 改动文件表：

| 位置 | 改法 |
|------|------|
| `YiCAD/src/model/algorithm/CurveTrim.{h,cpp}` | 新增 `CurveTrimResult` 与无状态 `CurveTrim::trim` / `CurveTrim::breakBetween`（含匿名命名空间 `getIntersectionOfContainer`、端点回退、容器边界与未删侧完整保留、无预览灰、无事务） |
| `YiCAD/src/model/document/DmDocument.{h,cpp}` | 为 `getUnit()` 与 `getVariableInt()` 补齐 `const` 限定 |
| `YiCAD/src/model/document/DmClipboard.{h,cpp}` | 新增 `copyFrom(const DmDocument*, const std::vector<DmEntity*>&, const DmVector&)`（清空剪贴板、同步单位、忽略空指针、按 `-ref` 平移克隆放入剪贴板，不改动来源文档） |
| `YiCAD/src/model/algorithm/Information.{h,cpp}` | 删除无调用者的两个 `isTrimmable` 重载，并同步清理过时注释描述 |
| `tests/geometry/test_geometry_curve_split.cpp` | 新增 `CurveTrimTest` 5 个用例，覆盖单/多交点修剪、未删侧完整保留、端点回退、容器边界与目标自身/空指针忽略、`ByLayer` 保留与显式颜色不上预览灰、锁定/冻结/隐藏/无效输入拒绝并清空输出、开曲线及闭合圆/椭圆/样条两点打断 |
| `tests/geometry/test_geometry_document_transfer.cpp` | 移除 `#include "Modification.h"`，改用 `DMCLIPBOARD->copyFrom(...)`，新增 `DmClipboardCopyFrom同步单位并按参考点平移且不修改来源` 用例 |

- 测试情况：`test_geometry` 共 66 例全部通过（8 个测试套，较第 1 步新增 6 例，另有 1 个原有 `DISABLED_` 用例）。
- 验证结果：
  - `python tools/check_layering.py`：通过（头文件无重名；`application/view/` 以外不包含 `application/view/`）。
  - `git grep -n "isTrimmable" YiCAD/ tests/`：无匹配。
  - `git grep -n "REMOVED_ENTITY_COLOR" YiCAD/src/model/algorithm/`：无匹配。
  - `cmake --build --preset Release`：全量构建通过（`CONFIGURE_DEPENDS` 自动收集 `CurveTrim.{h,cpp}`，未修改 `Modification.{h,cpp}`、`extensions/`、`EditTool`、`YiCAD/CMakeLists.txt` 或 `.ts`）。
  - `ctest --test-dir build/Release -C Release --output-on-failure`：8/8 全部通过（`test_math`、`test_geometry`、`test_graphics`、`test_persistence`、`test_interaction`、`test_render`、`test_render_vulkan`、`shader_toolchain`）。

### 8.3 第 3 步：迁移 `EditTool` 与 `EditCopyCommand`

- 完成日期：2026-12-31
- 基线与提交号：基线 `a276dc6`，本提交
- 方案未写、执行时定下的细节：
  1. `GuiDocumentView::specifyPreviewModified()` 仅使预览失效而不主动触发重绘；以前 `EditTool::commit()` 总会经事务提交触发重绘，补齐 `allowedForProxies()` 过滤后，当 `ents.empty()` 跳过事务时补调 `m_docView->redraw()`，避免清空后的预览残影留在画布上。
  2. `EditTool.h` 补充 `#include <QCoreApplication>` 与 `Q_DECLARE_TR_FUNCTIONS(EditTool)`，供第 6 步 `lupdate` 识别 `"move ref"` 的新上下文；`EditCopyCommand` 已有 `Q_DECLARE_TR_FUNCTIONS(EditCopyCommand)`，`"Cut"` 译文上下文随之落位。
  3. `EditCopyCommand::commitCopy()` 先执行 `DMCLIPBOARD->copyFrom(...)`（不修改来源文档），仅在剪切（`!m_copy`）且 `document() && !ents.empty()` 时开启并提交 `"Cut"` 事务，避免全是不允许剪切的代理时提交空事务。
  4. 由于 `DmProxyEntity` 自身没有夹点（`getRefPoints()` 为空），`test_edit_tool.cpp` 通过先选中直线与不可变换代理、借直线夹点激活并生成预览后再 `selection.remove(line)` 构造落位时仅剩不可变换代理的场景；并额外覆盖混选不可变换代理以及 `EditCopyCommand` 剪切撤销/重做与不可剪切代理跳过不提交空事务。
- 改动文件表：

| 位置 | 改法 |
|------|------|
| `YiCAD/src/application/EditTool.{h,cpp}` | 新增 `Q_DECLARE_TR_FUNCTIONS(EditTool)`；移除 `#include "Modification.h"`；`commit()` 经 `allowedForProxies(..., DmProxyFlags::Transform)` 过滤后直接开 `"move ref"` 事务调用 `startModify` + `moveRef`，跳过事务时补调 `m_docView->redraw()` 清残影 |
| `YiCAD/src/extensions/edit/commands/EditCopyCommand.cpp` | 移除 `#include "Modification.h"`；`commitCopy()` 先调 `DMCLIPBOARD->copyFrom(...)`，剪切且 `ents` 非空时直接开 `"Cut"` 事务调用 `entTable->remove(e->getId())` 提交 |
| `tests/interaction/test_edit_tool.cpp` | 更新文件头注释；补充 `move ref` 撤销名断言；新增 `仅含不可变换代理时落位不提交空事务` 与 `混选不可变换代理时落位仅修改普通实体并提示跳过` 两个用例 |
| `tests/interaction/test_modify_commands.cpp` | 新增 `剪切支持撤销重做且仅含不可剪切代理时不提交空事务` 用例（未改动提及 `Modification` 的旧注释） |
| `doc/MODIFICATION_REMOVAL_PLAN.md` | 更新文首状态并回填本小节 |

- 测试情况：`test_interaction` 共 400 例（45 个测试套），398 例通过，2 例因未设置 `YICAD_BENCHMARK_DIR` 跳过；其中 `EditToolFixture` 21/21 通过（较改前新增 2 例），`ModifyFixture` 32/32 通过（含复制/剪切既有与新增用例）。
- 验证结果：
  - `python tools/check_layering.py`：通过（头文件无重名；`application/view/` 以外不包含 `application/view/`）。
  - `git grep -n "Modification" YiCAD/src/application/ YiCAD/src/extensions/edit/`：无匹配。
  - `cmake --build --preset Release`：全量构建通过（无新增警告；未改动 `extensions/modify/`、`Modification.{h,cpp}`、`YiCAD/CMakeLists.txt` 或 `.ts`）。
  - `ctest --test-dir build/Release -C Release --output-on-failure`：8/8 全部通过（`test_math`、`test_geometry`、`test_graphics`、`test_persistence`、`test_interaction`、`test_render`、`test_render_vulkan`、`shader_toolchain`）。

### 8.4 第 4 步：迁移 `extensions/modify/` 全部调用方

- 完成日期：2026-12-31
- 基线与提交号：基线 `c92d50a`，本提交
- 方案未写、执行时定下的细节：
  1. 在 `ModifySplitHelpers.h` 中统一放置 `kRemovedPreviewColor(70, 70, 70)`、`isEditableSplitEntity`、`isEditableSplitAtPointEntity`、`applyRemovedPreviewPen` 与 `commitSplitReplacement`；`commitSplitReplacement` 严格保证先判断类型匹配并调用 `table->startModify(target)`，再调用 `target->copyGeometryFrom(*remaining.front())`，确保 Undo 拍下修改前几何快照。
  2. `ModifyDeleteCommand` 头文件补充 `#include <QCoreApplication>` 与 `Q_DECLARE_TR_FUNCTIONS(ModifyDeleteCommand)`；`ModifyDeleteCommand::deleteSelection()` 与 `ModifyMoveCommand::commitMove()` 在 `allowedForProxies()` 过滤结果为空时跳过事务，避免提交空事务。
  3. `ModifyTrimTool` 与 `ModifyCut2PTool` 预览均通过 `m_command.preview().entities().addEntity(...)` 添加（同步触发 `specifyPreviewModified()`），并在提交成功后分别调用 `commitSplitReplacement` 与 `std::erase(m_seleltedEnts, m_entToTrim)`；`ModifyTrimCommand.cpp` 原先引用 `Modification::trim` 的注释已同步改写，顺手移除了不再使用的 `#include "DmEntityContainer.h"`。
  4. `ModifyCutTool::trigger()` 与 `onMouseRelease()` 均统一经 `isEditableSplitAtPointEntity()` 校验编辑态与几何能力，第二步直接调用 `cutEntity->splitAt()`；`ModifyCut2PTool` 预览与提交统一调用 `CurveTrim::breakBetween()`；`ModifyBevelCommand` 与 `ModifyRoundCommand` 的 6 处 `Modification::isCutableEntity()` 替换为 `isEditableSplitEntity()`；`ModifyExtendCommand` 改用 `copyGeometryFrom()` 并移除未再使用的 `Modification.h`；`ModifyRotateCommand` 删去未使用的 `#include "Modification.h"`。
  5. 编写单测时遇到并记录既有问题：`DmEllipse::getNearestPointOnEntity()` 在椭圆长轴点（`y0 == 0`）上构造的四次方程首项 `a_ = -C = b * y0 = 0`，`QuarticEquation::Ferrari()` 除以首项产生 `NaN` 导致无法拾取；本步未超范围修改 `model/` 或 `base/`，测试改为拾取 `(50, 5)` 覆盖闭合椭圆被第一步拒绝的逻辑。另在 `修剪与两点打断预览以灰色标出待删段且保留段维持原属性` 中为两点打断单独放置不与边界重合的 `ByLayer` 直线，避免 `Snapper::catchEntity()` 的 `<=` 比较优先命中边界线。
  6. 严格遵守第 4 步边界：未删除/修改 `Modification.{h,cpp}`、`YiCAD/src/model/edit/`、`YiCAD/CMakeLists.txt`、`.ts` 文件、`test_selection_set.cpp`、`test_document_listener.cpp` 及 `test_modify_commands.cpp` 中原有的 `Modification` 旧注释。
- 改动文件表：

| 位置 | 改法 |
|------|------|
| `YiCAD/src/extensions/modify/commands/ModifySplitHelpers.h` | 新增 `modify` 扩展内部辅助头文件：预览灰 `kRemovedPreviewColor`、编辑态校验（`isEditableSplitEntity` / `isEditableSplitAtPointEntity`）、`applyRemovedPreviewPen`、`commitSplitReplacement`（`startModify` 在 `copyGeometryFrom` 之前） |
| `YiCAD/src/extensions/modify/commands/ModifyDeleteCommand.{h,cpp}` | 新增 `Q_DECLARE_TR_FUNCTIONS(ModifyDeleteCommand)`；移除 `Modification.h`，过滤结果非空时开 `"Delete Entities"` 事务移除实体 |
| `YiCAD/src/extensions/modify/commands/ModifyMoveCommand.cpp` | 移除 `Modification.h`，过滤结果非空时开 `"Move"` 事务执行 `startModify` + `move` |
| `YiCAD/src/extensions/modify/commands/ModifyRotateCommand.cpp` | 删除未使用的 `#include "Modification.h"` |
| `YiCAD/src/extensions/modify/commands/ModifyExtendCommand.cpp` | 移除 `Modification.h`，将 `Modification::updateEntityData` 替换为 `copyGeometryFrom` |
| `YiCAD/src/extensions/modify/commands/ModifyBevelCommand.cpp` | 移除 `Modification.h`，改用 `ModifySplitHelpers.h` 的 `isEditableSplitEntity`（3 处） |
| `YiCAD/src/extensions/modify/commands/ModifyRoundCommand.cpp` | 移除 `Modification.h`，改用 `ModifySplitHelpers.h` 的 `isEditableSplitEntity`（3 处） |
| `YiCAD/src/extensions/modify/commands/ModifyTrimCommand.cpp` | 移除 `Modification.h` 与无用的 `DmEntityContainer.h`，改用 `CurveTrim::trim`、`applyRemovedPreviewPen`、`commitSplitReplacement`（事务名 `"Trim"`）与 `std::erase` |
| `YiCAD/src/extensions/modify/commands/ModifyCutCommands.cpp` | 移除 `Modification.h` 与无用的 `DmEntityContainer.h`，删除 `ModifyCutTool::entityTrimmable`；单点打断改用 `isEditableSplitAtPointEntity` + `splitAt`（事务名 `"cut entity"`），两点打断改用 `isEditableSplitEntity` + `CurveTrim::breakBetween` + `applyRemovedPreviewPen`（事务名 `"cut entity 2P"`） |
| `tests/interaction/test_modify_commands.cpp` | 新增 4 个用例：删除与移动撤销名称及受限代理跳过空事务、单点打断第一步拒绝圆/闭合椭圆/锁定实体、修剪与两点打断预览灰标待删段且保留 `ByLayer`、延伸就地更新几何并支持撤销重做（未改动旧注释） |
| `doc/MODIFICATION_REMOVAL_PLAN.md` | 更新文首状态并回填本小节 |

- 测试情况：`test_interaction` 共 404 例（45 个测试套），402 例通过，2 例因未设置 `YICAD_BENCHMARK_DIR` 跳过；其中 `ModifyFixture` 36/36 通过（较第 3 步新增 4 例）。
- 验证结果：
  - `git grep -n "Modification" YiCAD/src/extensions/modify/`：无匹配。
  - `python tools/check_layering.py`：通过（头文件无重名；`application/view/` 以外不包含 `application/view/`）。
  - `cmake --build --preset Release`：全量构建通过，无新增编译警告（`YiCAD.exe` 与各插件/测试二进制均编译链接成功；修正新测试中 `DmEntityContainer::size()` 及拾取坐标后重编 `test_interaction` 通过）。
  - `ctest --test-dir build/Release -C Release --output-on-failure`：首次全量跑中 7/8 通过（`test_math`、`test_geometry`、`test_graphics`、`test_persistence`、`test_render`、`test_render_vulkan`、`shader_toolchain`），仅 2 条新测试断言失败；修正测试坐标后重跑 `ctest -R test_interaction -V --output-on-failure` 通过（402/402 执行项通过，2 项基准跳过）。

### 8.5 第 5 步：清理测试、删除 `Modification` 与 `src/model/edit/`

- 完成日期：2026-12-31
- 基线与提交号：基线 `dccda17`，本提交
- 方案未写、执行时定下的细节：
  1. 新增 `ModifyFixture.修剪提交后随层实体保留段维持ByLayer并支持撤销重做` 首次运行失败：原因是 `ModifyFixture::addLine()` 未设置所属文档，`target->getDocument()` 为空，导致 `EntityTableModifyCmd::undo()/redo()` 调用 `DmEntity::restoreStream()` 时 `if (doc)` 分支跳过查找，把图层与线型置为 `nullptr`。在测试中为 `target` 补调 `target->setDocument(&doc);` 后通过。
  2. `YiCAD/CMakeLists.txt` 中同步移除 `src/model/edit` 注释行、`yicad_collect_sources(MODEL ...)` 与 `target_include_directories(YiCadModel PUBLIC ...)` 两处路径，并在 `src/model/algorithm/` 注释末尾补充“曲线裁剪”。
  3. 未修改任何 `.ts` 翻译文件（7 条撤销译文迁移留待第 6 步）。
- 改动文件表：

| 位置 | 改法 |
|------|------|
| `tests/interaction/test_selection_set.cpp` | 移除 `#include "Modification.h"`；`被撤销修改的实体仍然选中` 改为直接开启 `"Move"` 事务并调用 `startModify` + `line->move(...)` |
| `tests/interaction/test_document_listener.cpp` | 移除 `#include "Modification.h"` 并更新文件头注释；将 `Modification复制不改选中状态也不通知` 改为 `剪贴板复制不改选中状态也不通知`（调用 `DMCLIPBOARD->copyFrom(...)`） |
| `tests/interaction/test_modify_commands.cpp` | 补充 `<cmath>` 与 `DmArc.h`；更新两处提及 `Modification` 的旧注释；新增 3 个端到端交互用例：`单点打断直线保留原实体ID并支持撤销重做`、`两点打断圆替换为圆弧并支持撤销重做`、`修剪提交后随层实体保留段维持ByLayer并支持撤销重做`（补调 `target->setDocument(&doc)`） |
| `YiCAD/src/model/edit/Modification.{h,cpp}` | 删除并移除空目录 `YiCAD/src/model/edit/` |
| `YiCAD/CMakeLists.txt` | 移除 `src/model/edit` 注释、`yicad_collect_sources` 与 `target_include_directories` 条目；`algorithm/` 注释补充“曲线裁剪” |
| `YiCAD/src/render/view/IDocumentView.h` | 更新文件头历史说明，移除 `Modification` 字样 |
| `doc/LAYER_RESTRUCTURE_PLAN.md` | 更新 2.2 节目录树与历史演进说明 |
| `AGENTS.md` | 移除 `model/` 说明中的 `editing,` 与 `` `edit/`, `` |
| `doc/MODIFICATION_REMOVAL_PLAN.md` | 更新文首状态并回填本小节 |

- 测试情况：`test_interaction` 共 407 例（45 个测试套），405 例通过，2 例因未设置 `YICAD_BENCHMARK_DIR` 跳过；其中 `ModifyFixture` 39/39 通过（较第 4 步新增 3 例）。
- 验证结果：
  - `python tools/check_layering.py`：通过（头文件无重名；`application/view/` 以外不包含 `application/view/`）。
  - `git grep -n "Modification" YiCAD/src/ tests/`：仅命中无关项（`BlockEditTool::hasModifications`、`FileModificationTime`、`13-ai-assistant.md` 的 `ModificationExecutor`），无 `Modification` 类/头文件/注释残留。
  - `git grep -n "REMOVED_ENTITY_COLOR" YiCAD/src/model/`：无匹配。
  - `git grep -n "isTrimmable" YiCAD/ tests/`：无匹配。
  - `Test-Path YiCAD/src/model/edit`：`False`。
  - `Select-String -Path YiCAD/CMakeLists.txt -Pattern "src/model/edit"`：无匹配。
  - `cmake --build --preset Release`：全量自动重配置并构建通过（无新增编译错误或警告）。
  - `ctest --test-dir build/Release -C Release --output-on-failure`：首次运行中 7/8 通过（`test_math`、`test_geometry`、`test_graphics`、`test_persistence`、`test_render`、`test_render_vulkan`、`shader_toolchain`），仅新用例因缺少 `target->setDocument(&doc)` 失败；修复后重编 `test_interaction` 并重跑 `ctest -R test_interaction --output-on-failure` 通过（1/1，405/405 执行项通过，2 项基准跳过）。

### 8.6 第 6 步：翻译迁移与全链路验收

- 完成日期：2026-12-31
- 基线与提交号：基线 `dc40a38`，本提交
- 方案未写、执行时定下的细节：
  1. 执行 `cmake --build --preset Release --target update_translations` 后，其余 7 个无关扩展的 `.ts`（`ai`、`block`、`draw`、`file`、`hatch`、`layer`、`measure`）仅被前序无关提交刷新了行号、无新增词条，已通过 `git checkout --` 还原以保持本步提交聚焦；`YiCAD/ts/qtbase_zh_CN.ts` 未被扫描或修改。
  2. 目标 3 份 `.ts` 中新增的 `type="unfinished"` 恰好为方案第 4 节对照表所列 7 条撤销名称（`EditTool/move ref`、`ModifyMoveCommand/Move`、`ModifyTrimCommand/Trim` 已由 `lupdate` 启发式填入译文，其余 4 条补填原译文），全部移除 `type="unfinished"`；`YiCAD/ts/YiCAD_zh_cn.ts` 的 `QObject` 上下文中仅删除原指向 `Modification.cpp` 的 7 条 vanished 旧条目，保留原有 7 条历史 vanished 条目（选择/编辑/视图/信息/约束/捕捉扩展/小部件）。
  3. 使用 `E:\dev\DS\3rd_party\qt6.8.0\msvc2022_64\bin\lconvert.exe -if qm -of ts` 反向核验已安装到 `build/Release/bin/resources/qm/` 下的 `YiCAD_zh_cn.qm`、`edit_zh_cn.qm`、`modify_zh_cn.qm`，确认 7 条 `(context, source) -> 中文译文` 均已正确编入二进制 `.qm`。
  4. 执行 `build/Release/bin/YiCAD.exe` 启动冒烟测试：启动后 4 秒内稳定运行（主窗口标题 `易CAD`，`Responding=True`），调用 `CloseMainWindow()` 优雅退出（`HasExited=True`）。
  5. 第 7 节的 6 项界面走查项（夹点拖动、删除/移动/复制/剪切/粘贴、修剪 `ByLayer` 保持随层/预览灰色/修剪掉边界后取消高亮、单点打断拒绝圆/闭合椭圆/闭合样条、两点打断圆变圆弧且可撤销恢复/预览灰色、延伸/倒角/圆角预览与提交，含对应中文撤销名称）已由人工桌面界面走查全部确认通过。
- 改动文件表：

| 位置 | 改法 |
|------|------|
| `YiCAD/ts/YiCAD_zh_cn.ts` | 由 `lupdate` 刷新行号并收编 `EditTool` / `"move ref"` → `移动引用点`（移除 `type="unfinished"`）；从 `QObject` 删除原 `Modification.cpp` 的 7 条 vanished 旧条目 |
| `YiCAD/src/extensions/edit/ts/edit_zh_cn.ts` | 由 `lupdate` 刷新行号并新增 `EditCopyCommand` / `"Cut"` → `剪切` |
| `YiCAD/src/extensions/modify/ts/modify_zh_cn.ts` | 由 `lupdate` 刷新行号并新增 `ModifyDeleteCommand` / `"Delete Entities"` → `删除实体`、`ModifyMoveCommand` / `"Move"` → `移动`、`ModifyTrimCommand` / `"Trim"` → `修剪`、`ModifyCutCommand` / `"cut entity"` → `单点打断`、`ModifyCut2PCommand` / `"cut entity 2P"` → `2点打断` |
| `doc/MODIFICATION_REMOVAL_PLAN.md` | 更新文首状态并回填本小节 |

- 测试情况：CTest 全量 8/8 通过（总耗时 193.97 sec）：`test_math`（0.40s）、`test_geometry`（1.08s）、`test_graphics`（1.04s）、`test_persistence`（1.64s）、`test_interaction`（2.21s）、`test_render`（103.03s）、`test_render_vulkan`（82.36s）、`shader_toolchain`（2.20s）。
- 验证结果：
  - `.ts` XML 校验：3 份文件合法、无 `type="unfinished"`、无 `Modification.cpp` 残留，7 条新上下文译文与预期完全一致，`YiCAD_zh_cn.ts` 原有 7 条历史 vanished 条目完整保留。
  - `python tools/check_layering.py`：通过（头文件无重名；`application/view/` 以外不包含 `application/view/`）。
  - 静态检查：`git grep -n "Modification" YiCAD/src/ tests/` 仅命中无关项（`BlockEditTool::hasModifications`、`FileModificationTime`、`13-ai-assistant.md` 中的 `ModificationExecutor`）；`git grep -n "Modification" YiCAD/ts/`、`git grep -n "REMOVED_ENTITY_COLOR" YiCAD/src/model/`、`git grep -n "isTrimmable" YiCAD/ tests/`、`Select-String YiCAD/CMakeLists.txt "src/model/edit"` 均无匹配；`Test-Path YiCAD/src/model/edit` 为 `False`。
  - `cmake --build --preset Release`：全量构建通过（13 份 `.qm` 全部 0 unfinished 编译完成；无新增编译警告，仅既有 windeployqt 的 `VCINSTALLDIR is not set` 提示）。
  - `ctest --test-dir build/Release -C Release --output-on-failure`：8/8 通过（100%）。
  - `cmake --install build/Release --config Release`：成功，`YiCAD_zh_cn.qm`、`edit_zh_cn.qm`、`modify_zh_cn.qm` 已安装更新，`qtbase_zh_CN.qm` 保持未改动。
  - `lconvert` 二进制 `.qm` 核验：7/7 全部命中预期 `(context, source) -> 中文译文`。
  - `build/Release/bin/YiCAD.exe` 启动冒烟测试：启动稳定运行（标题 `易CAD`，`Responding=True`）并正常关闭（`HasExited=True`）；第 7 节全部 6 项界面走查已由人工确认通过。
