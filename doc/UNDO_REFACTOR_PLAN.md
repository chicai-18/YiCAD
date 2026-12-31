# YiCAD Undo/Redo 与块编辑架构重构方案

本文档给出 YiCAD 数据库级 Undo/Redo 引擎与作用域式块编辑会话的完整重构方案，用于彻底替代当前 `YiCAD/src/model/history/` 下的命令类体系（`CmdManager` / `ICmd` / `MacroCmd` / 22 个 `*TableCmd` / `BlockEditCmd` / `Transaction` / `TransactionGroup`）。

> 本方案于 2026-12-31 经架构讨论定稿，文中行号、文件清单与实测结论基于提交 `62ac4a8`。
> **状态**：已验收完成（2027-01-01，阶段 1–6 全部实施，第 7.1/7.2 节自动化测试与第 7.3 节安装版人工走查全部通过；人工走查发现的块参照与多行文字编辑/撤销问题已一并修复并回归验证）。

### 给后续 AI 会话的阅读指引

如果你是在一个全新会话中接手本方案的某一个阶段，请先完整阅读本文件的 **第 2 节（现状与已知缺陷）**、**第 3 节（已定稿设计决策 D1–D8，切勿推翻或反问）**、**第 4 节（目标架构与核心不变量）**、**第 5 节（易踩坑清单）** 以及当前要执行的 **第 6 节对应阶段**，并遵循仓库根目录 `AGENTS.md` 中的分层、编码风格（4 空格缩进、独立行花括号、中文 Doxygen 注释、`Dm*` 命名约定）与测试要求。

---

## 1. 目标与主流 CAD 参考

### 1.1 为什么重写

YiCAD 在此前的分层重组、选择集/高亮移出 Model 以及新图形系统（GI/GS/RHI）演进中，已经建立起清晰、现代的 ODA/AutoCAD 风格底座：`DmDocument` 通过纯 C++ `DmDocumentListener` + `DmChangeSet` 驱动 `GsModel` 增量更新，`AppDocument` 对标 `AcApDocument`，`DmCustomEntity`/`DmProxyFlags` 对标 ODA 代理模型，`DmLineTypeTable` 持有文档级 `ByLayer`/`ByBlock` 保留记录。

然而 `YiCAD/src/model/history/` 仍停留在早期的"按表堆砌命令子类 + 借用磁盘流当快照 + 把块编辑 UI 模式塞进文档 Undo 栈"形态，不仅冗长脆弱，更引入了多处数据损坏风险（事务回滚不还原修改、块编辑放弃修改不生效、块编辑期间存盘覆盖模型空间、脏标记误判丢失保存等）。本次重构**以架构合理性为第一优先，不因实现复杂度妥协**。

### 1.2 主流工业级 CAD 架构参考

| 代表项目 | 核心 Undo 架构 | 对象引用与快照机制 | 块编辑（Block Edit）处理 | 对 YiCAD 的借鉴 |
|---|---|---|---|---|
| **AutoCAD / ObjectARX / ODA** (`AcDbDatabase` / `OdDbUndoController`) | **数据库写屏障 + 对称翻转日志**：平时仅录变更前状态；Undo 回放时自动录成 Redo（**1 倍存储**）；支持任意嵌套事务与 `MARK`/`BACK` 保存点 | 内存专用 `UndoFiler`（与 DWG 文件格式彻底分离）；跨对象引用全用稳定 `ObjectId`；支持整对象快照与大对象局部增量 Undo（Partial Undo） | **`BEDIT` / `REFEDIT` 独立作用域会话**：块内 Undo/Redo 严格限定在会话边界内，不可撤出到模型空间；Discard 彻底回滚且零污染主栈；Save 压缩为**单条原子事务**落入主栈，模型空间 Ctrl+Z 一步撤销整次块编辑（不瞬移 UI） | **工业黄金标准**，与 YiCAD 现有 ODA 风格底座完全同源 |
| **FreeCAD** (`App::Document` / `TransactionObject`) | **属性级 Memento + 事务内去重 + 双向生命周期 GC**（`New`/`Del`/`Chn`/`NewDel`） | 内存值拷贝 `Property::Copy()`，不走 XML 存盘流；清 Redo 回收 `New`，Undo 队头淘汰回收 `Del` | 事务组统一提交/回滚 | **双向生命周期 GC 极其清晰**，根除"限制 Undo 步数会内存泄漏"；同事务 `New+Del` 自动抵消 |
| **QCAD** (`RStorage` / `RTransaction`) | **统一 `RObject` 存储 + 统一 `RTransaction`**，所有实体与符号表走同一套事务机制 | 统一 `RObject::Id`；`REntity` 带 `blockId`（模型空间也是一个 `RBlock`） | 切换 `currentBlockId`（纯视图态），但主空间 Ctrl+Z 可能静默撤掉不可见的块内编辑，缺乏显式 Save/Discard 语义 | **统一对象表抽象**消灭 22 个 `*TableCmd`；块编辑 UX 采纳 AutoCAD 作用域模型而非 QCAD |
| **Rhino** (`CRhinoDoc` / `CRhinoUndoEvent`) | **写时复制（COW）/ 状态对象原位交换** | 几何数据值对象/共享指针封装，零序列化开销 | 独立块编辑会话，保存后单步更新块定义 | **纯内存 Swap 语义**完美契合 YiCAD 每个实体已有独立 `*Data` 结构的现状 |

### 1.3 架构融合总纲

结合 YiCAD 的核心约束——**`GsModel` 以 `const DmEntity*` / `const DmBlock*` 内存地址作节点与共享几何键，`DmIdManager` 以 `DmId -> DmObject*` 映射**——目标架构确定为：

> **ODA 数据库级分层 Undo 与作用域模型 + Rhino/FreeCAD 纯内存 Memento 原位对称交换（保持 `DmObject*` 指针身份稳定） + FreeCAD 双向生命周期 GC + AutoCAD `BEDIT`/`REFEDIT` 作用域式块编辑会话。**

重构完成后达成：
- Model 层历史系统为**纯 C++**（零 `QObject` 信号），零实体类型硬编码，零 `CmdType` 枚举；
- 内存 Undo 快照与磁盘持久化流（`saveStream`/`restoreStream`）**彻底解耦**；
- 1 个 `IDmObjectTable` 接口 + 7 个封闭原子原语（含局部增量 `IDmUndoStep` 扩展口）取代全部 22 个 `*TableCmd`、`BlockEditCmd`、`DocumentCmd`；
- 任意深度嵌套 RAII `DmTransaction` 取代 `Transaction` + `TransactionGroup`；
- 显式区分 `modelSpace()` / `activeSpace()` / `forEachEntityTable()`，块编辑成为栈式一等作用域会话（支持 Discard 精确回滚、Save 压缩成单条原子事务、任意层嵌套块编辑，以及未来原位块编辑 `REFEDIT`）。

---

## 2. 现状与根因诊断（基于 `62ac4a8` 实测）

当前 `YiCAD/src/model/history/` 包含 12 对（24 个）文件：`Cmd`、`CmdManager`、`MacroCmd`、`Transaction`、`EntityTableCmd`、`LayerTableCmd`、`LineTypeTableCmd`、`TextStyleTableCmd`、`DimensionStyleTableCmd`、`BlockTableCmd`、`BlockEditCmd`、`DocumentCmd`。存在 6 大系统性缺陷：

### 2.1 命令类爆炸与上帝类耦合
- 6 张表 × 3~4 种操作 = **22 个高度雷同的 `ICmd` 子类**，复制粘贴已造成实际缺陷：
  - `EntityTableCmd.cpp:25-30`：`EntityTableAddCmd(EntityTable*, DmEntity*)` **未初始化 `m_isOwnByCommand`**（UB）；
  - `LayerTableCmd.cpp:69-77`、`LineTypeTableCmd.cpp:69-77`、`DimensionStyleTableCmd.cpp:69-77`：`redo()` 直接解引用 `e->setErased(false)` 无空检查；
  - `TextStyleTableCmd.cpp:89`：`clear()` 中变量还叫 `layer`。
- `Cmd.h:24-60` 定义了中心 `CmdType` 枚举；`CmdManager.cpp:261-585` 硬编码了 7 遍循环发信号、3 个按 `EntityType` 硬编码分支的样式/块刷新函数和 1 个补登 `DmChangeTracker` 的大 `switch`。新增任何表都要修改 5+ 处。
- `Cmd.h:99-240` 中的 `EntityChangeCmd` / `EntitySetParaCmd` / `EntitySetParaCmd2` 在 Model 层零调用，唯一使用者是 `extensions/text/editor/MTextEditWidget.cpp`，该目录还复制了另一份 `MTextEditCmdManager.h/.cpp`。

### 2.2 脆弱的两阶段 `startModify`/`execute` 协议与致命回滚 Bug
- `startModify(e)` 构造 `*ModifyCmd` 时序列化 `m_originData` 并调用 `addToCurrentCmd(cmd)`（**不执行**，`m_isExecuted == false`）；调用方直接修改内存；`commit()` 调 `execute()` 时再序列化 `m_newData`。
- **高危 Bug（回滚完全不还原修改）**：`MacroCmd.cpp:79-90` 的 `rollback()` 仅对 `(*it)->isExecuted() == true` 的命令调 `undo()`，而所有 `*ModifyCmd` 提交前 `m_isExecuted` 均为 `false`。一旦 `Transaction::rollback()`，**所有已修改实体和表记录均不被还原**！
- **双倍序列化 + 双倍内存 + 无去重**：每次修改永久存两份流字节；同事务对同一实体多次 `startModify` 产生冗余快照且后写覆盖 `m_newData`。
- **非 RAII 且仅 2 层硬编码嵌套**：`Transaction.cpp:58-61` 的 `~Transaction()` 不自动回滚（异常或提前 `return` 会把 `CmdManager::m_currentCmd` 永久卡死）；`Transaction` 嵌套 `Transaction` 时内层 `start()` 被忽略，内层 `commit()` 会错误提前提交外层事务。

### 2.3 磁盘持久化流（`saveStream`/`restoreStream`）被误作内存 Undo 快照
- **按字符串名反查指针**：`DmEntity.cpp:761-881` 按 `layerName`/`lineTypeName` 写出并在 `restoreStream` 中 `table->find(name)`；`DmLayer`、`DmText`、`DmMText`、`DmBlockReference` 同理。只要重命名或同事务改名，Undo/Redo 直接断链变成 `nullptr` 或指错对象。
- **空指针崩溃隐患**：`DmEntity.cpp:781` 与 `DmLayer.cpp:140` 直接解引用 `pen.getLineType()->getLineTypeName()`，空线型直接崩溃。
- **字段丢失**：`DmBlockReference.cpp:830-835` 在 `restoreStream` 中硬编码 `setRows(1); setCols(1);`，撤销阵列块参照直接丢失行列数；`DmBlock.cpp:335-380` 漏写 `frozen`，恢复时永远归零，且 `isSaveEntType()` 丢弃 `DmImage` 和 `DmTriangle`。
- **Use-After-Free 冲突**：`BlockTableCmd.cpp:179-205` 调 `DmBlock::restoreStream()` 会执行 `m_entityTable.clear_direct()` 释放并重建全部块内实体，与块内实体命令、`GsModel` 地址键、`SelectionSet` 根本冲突。
- **性能与 I/O 浪费**：每次微调都构造 `std::ostringstream`、做字符串编码与线性查找；`DmTextStyle` / `DmImage` 反序列化触发字体表查找或图片磁盘重载。

### 2.4 对象生命周期失控、内存泄漏与脏标记 Bug
- `CmdManager.h:34` 注明"不能限制次数否则会内存泄漏"：因 `EntityTableAddCmd::clear()` 无条件 `remove_direct(obj)`，淘汰队头旧 Undo 会误删活实体；同时 `RemoveCmd` 留下的已删墓碑永不释放，持续拖慢 `updateContainer()`、`count()` 与遍历。
- **块表泄漏**：`DmBlockTable.cpp:167-179` 的 `remove_direct()` 不 `delete`、不注销 `DmId`、不调用 `destroyBlock()`；`DmBlockTable.h:53` `~DmBlockTable() = default` 析构时泄漏所有 `DmBlock`。
- **脏标记 Bug**：`DmDocument.cpp:475-478` 用 `m_cmdManager->getUndoCount() != m_savedUndoCount` 判断修改状态。执行 `编辑 A (1) → 保存 (saved=1) → 撤销 (0) → 编辑 B (1)` 后，`isModified()` 错误返回 `false`，关图静默丢数据。

### 2.5 块编辑与 Undo 深度纠缠（最严重的缺陷集群）
- **高危 Bug（放弃修改不生效）**：`BlockEditTool.cpp:166-176` 在用户点"否（放弃）"时仅传 `save = false` 给 `BlockEditExitCmd`，而 `BlockEditCmd.cpp:178-197` 只是跳过 `updateBlockRefs()`，**块内增删改的所有图元永久留在 `DmBlock::m_entityTable` 里**，且因编辑时已 `touchBlock`，`GsModel` 回到模型空间直接渲染出"已放弃"的内容！
- **高危 Bug（块编辑期间存盘 / 自动保存毁掉模型空间）**：`DmDocument.cpp:502-509` 的 `getEntityTable()` 在块编辑期间暗中返回块实体表，而 `FilterOcdIO.cpp:488,577` 与 `Meta*.cpp` 读写调用的正是 `getEntityTable()`！块编辑中按 `Ctrl+S` 或触发自动保存，会把整张图的模型空间覆盖成当前块图元。同一根因也使 `UIBlockDelete.cpp:170-190`（`hasReferences()`）与 `CmdManager::updateWhenTextStyleChanged()` 查错表。
- **UI 会话态污染文档 Undo 栈**：
  - 进出块编辑无改动也压入 `BlockEditEnterCmd` + `BlockEditExitCmd` 两条事务并标脏文档；
  - 块内连按 `Ctrl+Z` 会撤掉 `BlockEditEnterCmd` 直接踢出块编辑并继续撤模型空间；
  - 保存退出后在模型空间按 `Ctrl+Z`，经 `BlockExtension.cpp:51-76` 把用户强行瞬移回块编辑器且需连撤 N 次（且 `BlockEditTool::reenter()` 未恢复 `m_undoCountAtEnter` 导致 `hasModifications()` 错乱）；
  - `m_editingBlock` 仅支持单层，且按 `QString m_blockName` 存块名而非 `DmId`。

### 2.6 Model 层残留 Qt 依赖与三份重复依赖刷新
- `CmdManager` 仍是 `QObject` 并发 8 个 Qt 信号，与纯 C++ `DmDocumentListener` 不一致；
- 样式/块依赖刷新在 `CmdManager.cpp:384-530`、`BlockEditCmd.cpp:33-68`、`HostApi.cpp:2230-2285` 复制了 3 份且逻辑不统一；
- 每次提交/撤销/重做都额外执行 $O(N)$ 的 `DmDocument::regenerate()` → `updateContainer()`。

---

## 3. 已定稿设计决策（Locked-In Decisions）

以下决策均已在前期架构评审中与项目维护者明确确认，**后续实施会话直接执行，不得擅自更改**：

| 编号 | 决策主题 | 已确认方案 | 关键理由与落地约束 |
|---|---|---|---|
| **D1** | 块编辑退出后的 Undo/Redo 语义 | **方案 A（AutoCAD `BEDIT`/`REFEDIT` 作用域会话模型）** | 块内局部 Undo/Redo 严守会话边界，不可撤出到模型空间；**Discard** 逆序回滚并销毁会话内新建对象，主 Undo/Redo 栈零污染；**Save（无净变更）** 零污染主栈；**Save（有净变更）** 经 Compaction & Squash 合并为父作用域的 **1 条原子事务 `"Edit Block: <name>"`**；模型空间按 `Ctrl+Z` 一步原子撤销整次块编辑并传递刷新所有受影响块参照，**停留在模型空间，绝不瞬移回块编辑器**。同步更新 `tests/interaction/test_app_event_bus.cpp` 中检验旧"重入"行为的用例。 |
| **D2** | 块编辑会话期间的手动保存（`Ctrl+S`）与自动保存策略 | **策略 B（允许随时保存）** | 通过彻底拆分 `DmDocument::modelSpace()` 与 `activeSpace()`，`FilterOcdIO` / DXF 插件导出永远读 `modelSpace()` + `getBlockTable()`，根除毁图 Bug；允许块编辑期间直接保存（落盘当前模型空间与包含未提交块编辑的块表）。同时必须遵守 4.4.2 节的 **`StateToken` 跨作用域保存点转移不变量**，保证"块内保存后 Discard 变脏 / 块内保存后无新改直接 Commit 保持干净"100% 精确！ |
| **D3** | Undo 历史上限默认策略 | **默认无限（`maxUndoCount = 0`，`maxMemoryBytes = 0`）** | 默认不限制步数与内存，但内核**必须完整实现双向生命周期 GC 以及可配置的 `setMaxUndoCount()` / `setMaxMemoryBytes()`**，并在单元测试中强制以小上限（如 `maxUndoCount = 5`）压测验证零泄漏、零误删活对象、零悬空指针。 |
| **D4** | `DrawMTextCommand` 长事务改造 | **选项 A（改用 `HiddenSet` + 确认时单条短 `DmTransaction`）** | 消除全仓唯一的长驻未提交事务组：`DrawMTextCommand::initDisplayDialogs()` 改为 `hidden()->add(m_pOriginText)`（遵守 `AGENTS.md` 规定：临时隐藏不得修改实体可见性）；仅在 `commit()` 确认保存时开一条短 `DmTransaction`（"Create MText" / "Modify MText" / "Delete MText"）；`cancel()` 只需移除隐藏并释放临时克隆对象，彻底删除 `m_trans`（`TransactionGroup`）。 |
| **D5** | 内存快照机制 | **纯内存 `IDmMemento` 原位对称交换（与 `saveStream`/`restoreStream` 彻底解耦）** | 跨表引用按 `DmId` 存储；`DmBlock` 的 Memento 仅含 `DmBlockData` 元数据，绝不触碰 `m_entityTable`；`DmBlockReference` 完整保留 `rows`/`cols`/`spacing` 与属性；`DmImage` 像素改为 `std::shared_ptr<const QImage>`；Undo/Redo/Rollback 全部复用 `swapMemento()` 单一对称路径（1 倍内存）。 |
| **D6** | 操作模型与表抽象 | **统一 `IDmObjectTable` + 7 个封闭 `DmUndoOp` 原语（含 `IDmUndoStep` 局部增量扩展口）** | 彻底删除 22 个 `*TableCmd`、`BlockEditCmd`、`DocumentCmd`、`Cmd`、`CmdManager`、`MacroCmd`、`TransactionGroup` 与 `CmdType` 枚举；`DmObject` 持有 `ownerTable()`，支持 `tx.modify(obj)` 无需外部传表指针。 |
| **D7** | 通知与依赖传播架构 | **纯 C++ `DmDocumentListener` + 统一 `DmDependencyPropagator`** | Model 层历史引擎零 `QObject`/Qt 信号；`DmDocumentListener` 扩展 `historyChanged()` 与 `activeSpaceChanged(DmBlock*)`，`DmChangeSet` 新增 `activePenChanged`；收拢 `CmdManager`、`BlockEditCmd`、`HostApi` 三处重复刷新为唯一的 `DmDependencyPropagator`（全空间遍历 + 嵌套块传递闭包）。 |
| **D8** | 指针稳定性与 MText 控件解耦 | **保持 `DmObject*` 内存地址稳定；将 `MTextEditWidget` 私有撤销工具移出 Model** | 保证与 `GsModel` 地址键缓存无缝兼容；把 `Cmd.h` 中仅服务 `MTextEditWidget` 的 `ICmd`/`MacroCmd`/`EntityChangeCmd`/`EntitySetParaCmd2` 迁入 `YiCAD/src/extensions/text/editor/`（设为控件内部私有），彻底净化 `model/history/`。 |

---

## 4. 目标架构详细设计

### 4.1 总体分层与依赖关系

```mermaid
flowchart TB
    subgraph Upper["Shell / Application / Extensions"]
        Cmd["交互命令 / 块编辑 / HostApi 插件导入"]
        Bridge["UITabDrawWidget / AppDocument\n(薄桥接层 -> Ribbon 与 AppEventBus)"]
        Sel["SelectionSet"]
        GS["GsModel (Render)"]
    end

    subgraph Model["Model 层（纯 C++，零 QObject 信号）"]
        Doc["DmDocument\nmodelSpace() / activeSpace() / forEachEntityTable()\nbeginBlockEdit() / commitBlockEdit() / discardBlockEdit()"]
        Undo["DmUndoManager\n- m_scopes (Root + 嵌套块编辑作用域)\n- m_txStack (任意深度嵌套 RAII 事务)\n- StateToken 脏检测\n- 双向生命周期 GC & 保存点"]
        Dep["DmDependencyPropagator\nTextStyle / DimStyle / Block\n全空间 + 嵌套块传递闭包刷新"]
        Tracker["DmChangeTracker -> DmChangeSet"]
        Tables["IDmObjectTable 统一契约\nEntityTable(模型空间 & 各DmBlock) + 5 张符号表"]
        Obj["DmObject + IDmMemento\ncaptureMemento() / swapMemento() / ownerTable()"]
    end

    Cmd -->|"DmTransaction (RAII)\nmodify(obj) / add / remove"| Doc
    Doc --> Undo
    Doc --> Tables
    Tables --> Obj
    Undo -->|"setObjectErased / swapMemento / destroyObject"| Tables
    Undo --> Dep
    Dep --> Tracker
    Tables --> Tracker
    Doc -->|"DmDocumentListener:\nentitiesChanged / historyChanged / activeSpaceChanged"| GS
    Doc -->|"DmDocumentListener"| Sel
    Doc -->|"DmDocumentListener"| Bridge
```

---

### 4.2 模块一：纯内存状态备忘录（`DmMemento.h` 与全类型清单）

#### 4.2.1 核心类型（`YiCAD/src/model/history/DmMemento.h`）

```cpp
#ifndef DMMEMENTO_H
#define DMMEMENTO_H

#include <cstddef>
#include <memory>
#include <utility>

#include "Datamodel.h"
#include "DmColor.h"
#include "DmId.h"

/// @brief 纯内存对象状态备忘录基类（与磁盘持久化流完全解耦）
struct IDmMemento
{
    virtual ~IDmMemento() = default;

    /// @brief 估算当前备忘录占用的堆内存字节数（供按内存上限淘汰历史时统计）
    virtual std::size_t memoryBytes() const { return sizeof(*this); }
};

/// @brief DmObject 基类公共状态快照（仅标志位，不含 ID、文档指针、删除标记与修订号）
struct DmObjectBaseState
{
    unsigned int flags = 0;
};

/// @brief DmEntity 基类公共属性快照（跨表引用统一保存 DmId，重命名与撤销均安全）
struct DmEntityBaseState
{
    unsigned int flags = 0;
    DmId layerId;                                  ///< 图层 ID（空表示无图层）
    DmColor color;                                 ///< 画笔颜色
    DM::LineWidth lineWidth = DM::WidthByLayer;    ///< 画笔线宽
    DmId lineTypeId;                               ///< 线型 ID（空表示随块/无指定）
    bool penInvalid = false;                       ///< 画笔是否带 DM::FlagInvalid
    double lineTypeScale = 1.0;                    ///< 实体线型比例
};

/// @brief 泛型数据备忘录模板：适用于持有单一值语义 Data 结构的实体与表记录
template <typename BaseState, typename DataT>
struct DmDataMemento final : IDmMemento
{
    BaseState base;
    DataT data;

    DmDataMemento(BaseState b, DataT d)
        : base(std::move(b))
        , data(std::move(d))
    {
    }

    std::size_t memoryBytes() const override { return sizeof(*this); }
};

#endif // DMMEMENTO_H
```

#### 4.2.2 `DmObject` 新增接口（`DmObject.h`）

```cpp
class IDmObjectTable;
struct IDmMemento;

class DmObject : public DmFlags
{
public:
    /// @brief 捕获当前对象的内存状态快照（Undo/Redo 专用，不走 saveStream）
    virtual std::unique_ptr<IDmMemento> captureMemento() const;

    /// @brief 与备忘录原位交换对象状态（Undo/Redo/Rollback 统一对称路径）
    /// @note 调用后 *this 持有 memento 原状态，memento 持有 *this 原状态
    virtual void swapMemento(IDmMemento& memento);

    /// @brief 获取对象所属的文档对象表（模型空间、某个 DmBlock 的实体表或符号表）
    IDmObjectTable* ownerTable() const { return m_ownerTable; }
    /// @brief 绑定所属对象表（表在加入对象时调用）
    void setOwnerTable(IDmObjectTable* table) { m_ownerTable = table; }

protected:
    IDmObjectTable* m_ownerTable = nullptr; ///< 所属对象表（不拥有）
};
```

`DmEntity` 提供受保护辅助函数 `captureEntityBase()` / `swapEntityBase(DmEntityBaseState&)`：
- 捕获时读取 `getFlags()`、`layer ? layer->getId() : DmId()`、`pen.getFlag(DM::FlagInvalid)`、`pen.getColor()`、`pen.getWidth()`、`pen.getLineType() ? pen.getLineType()->getId() : DmId()`、`m_lineTypeScale`；
- 交换时：先捕当前 `DmEntityBaseState current = captureEntityBase()`，再将传入 `state` 应用到 `this`（用 `doc->findObject(state.layerId)` / `doc->findObject(state.lineTypeId)` $O(1)$ 还原 `DmLayer*` / `DmLineType*`，当 `state.penInvalid` 为真时还原 `DM::FlagInvalid` 画笔），最后 `state = std::move(current)`。

#### 4.2.3 全量具体类 Memento 实现清单（24 个实体类 + 5 个表记录类）

| 类别 | 具体类与成员名 | Memento 策略与特别注意事项 |
|---|---|---|
| **简单值数据实体（12 个）** | `DmPoint` (`PointData data`), `DmLine` (`LineData data`), `DmCircle` (`CircleData data`), `DmArc` (`ArcData data`), `DmEllipse` (`EllipseData data`), `DmRay` (`RayData data`), `DmXline` (`XLineData data`), `DmConstructionLine` (`DmConstructionLineData data`), `DmSolid` (`SolidData data`), `DmTriangle` (`TriangleData data`), `DmPolyline` (`PolylineData data`), `DmSpline` (`SplineData data`) | 直接用 `DmDataMemento<DmEntityBaseState, XxxData>`，`std::swap(data, m.data)`；`memoryBytes()` 对含 `std::vector` 的 `DmPolyline`/`DmSpline`/`DmSolid` 计入容器容量。`DmPolyline`/`DmSpline` 等由 `onObjectModified` 调 `update()` 重建派生子实体/包围盒。 |
| **图片实体** | `DmImage` (`ImageData data`, `img`) | **改造**：将 `std::unique_ptr<QImage> img` 改为 `std::shared_ptr<const QImage> m_img`；Memento 存 `DmEntityBaseState + ImageData + std::shared_ptr<const QImage>`，撤销移动/缩放/亮度调整 **不重新从磁盘解码图片**，仅在路径变化且图像为空时按需加载。 |
| **填充实体** | `DmHatch` (`HatchData data`) | 专用 `DmHatchMemento`：捕获时深拷贝 `HatchData`（含 `data.getBoundary()->clone()`），swap 时直接交换 `data` 成员（不需再深拷贝），随后 `update()` 重建 `m_filledEntities` / `m_patternRuns` / `m_patternLines`。 |
| **文字与属性定义（4 个）** | `DmText` (`std::shared_ptr<TextData> m_data`), `DmMText` (`std::shared_ptr<MTextData> m_data`), `DmAttribute` (`TextData` + `AttributeData data`), `DmAttributeDefinition` (`TextData` + `AttributeDefinitionData data`) | 拷贝/交换 `*m_data`（以及子类的 `data`），**文字样式引用同步存 `DmId textStyleId`**，swap 时通过 `doc->findObject(id)` 还原 `DmTextStyle*`（避免文字样式改名断链）。`DmMText` swap 后 `update()` 重建段落/行/字符子实体。 |
| **标注与引线（6 个）** | `DmDimension` (`DmDimensionData data`) + `DmDimLinear`/`DmDimAligned`/`DmDimAngular`/`DmDimRadial`/`DmDimDiametric` (`edata`) + `DmLeader` (`DmLeaderData data`) | 存 `DmEntityBaseState + DmDimensionData + edata`（或 `DmLeaderData`），其中 `pDimStyle` / 替代线型 / 替代文字样式均以 **`DmId`** 保存并在 swap 时还原指针；swap 后 `update()` 重建标注图形缓存。 |
| **块参照** | `DmBlockReference` (`DmBlockReferenceData data`, `m_subEntities` 中的 `DmAttribute*`) | 专用 `DmBlockRefMemento`：保存 `DmEntityBaseState` + **完整 `DmBlockReferenceData`**（**含 `rows`/`cols`/`spacing`/`angle`/`scaleFactor`/`insertionPoint`/`name`/`path`**，修复原 `restoreStream` 硬编码 `rows=1, cols=1` 的 Bug）+ 持有的 `DmAttribute` 状态快照列表（保留每个 `DmAttribute` 的 `DmEntityBaseState + TextData + AttributeData`）；swap 后清除旧非属性子实体、还原属性列表并 `update()`。 |
| **自定义 / 插件 / 代理实体** | `DmCustomEntity`、`DmPluginEntity`、`DmProxyEntity` | `DmCustomEntity` 基类提供默认 `DmCustomEntityMemento`（`DmEntityBaseState` + `std::string dataBytes` + `uint32_t version` + `GiTransform storedTransform`），`swapMemento` 交换后调用 `assignDataBytes()`；`DmPluginEntity` 直接交换 `m_data` 并 `update()`（重建 cache 与 GI 流）；`DmProxyEntity` 直接交换 `m_data`/`m_version`/`m_transform` 并 `update()`；C++ 扩展派生类可按需重写 `captureMemento()`/`swapMemento()` 实现零序列化结构交换。 |
| **图层 / 线型 / 样式表记录（4 个）** | `DmLayer` (`std::unique_ptr<DmLayerData> m_data`), `DmLineType` (`DmLineTypeData data`), `DmTextStyle` (`std::unique_ptr<DmTextStyleData> m_data`), `DmDimensionStyle` (`DmDimensionStyleData m_styleData`) | `DmLayer` 中画笔线型存 `DmId lineTypeId`；`DmDimensionStyle` 中文字样式及线型均存 `DmId`；`DmTextStyle` 保留 `DmTextStyleData` 中的字体指针缓存（仅当字体名变化时才重新向 `DMFONTLIST` 请求，避免撤销字高触发字体重载）；`DmLineType` 直接交换 `DmLineTypeData`。 |
| **块定义** | `DmBlock` (`DmBlockData data`) | **关键隔离**：`DmBlock::captureMemento()` / `swapMemento()` **只读写 `DmObjectBaseState` + `DmBlockData`**（名称、基点、冻结标志、路径等元数据），**绝对不碰 `m_entityTable`**！块内实体的增删改由 `m_entityTable` 自身的 per-entity Undo 记录独立管理。 |

---

### 4.3 模块二：统一对象表接口（`IDmObjectTable`）与 7 个原子原语（`DmUndoOp.h`）

#### 4.3.1 `IDmObjectTable`（`YiCAD/src/model/table/TableBase.h`）

取代旧 `ITable`，6 张表（`EntityTable`、`DmLayerTable`、`DmLineTypeTable`、`DmTextStyleTable`、`DmDimensionStyleTable`、`DmBlockTable`）全部实现此接口：

```cpp
class DmDocument;
class DmObject;

enum class DmTableKind : std::uint8_t
{
    Entity,
    Layer,
    LineType,
    TextStyle,
    DimensionStyle,
    Block,
};

/// @brief 纳入统一 Undo/Redo 引擎管理的对象表抽象接口
class IDmObjectTable
{
public:
    virtual ~IDmObjectTable() = default;

    virtual void setDocument(DmDocument* pDoc) { m_pDoc = pDoc; }
    DmDocument* getDocument() const { return m_pDoc; }

    /// @brief 过渡期兼容入口：委托给 DmUndoManager::recordModify(this, obj)
    virtual void startModify(DmObject* obj) = 0;

    // ---- 供 DmUndoManager 底层调用的原子表操作（均不产生新 Undo 记录）----

    /// @brief 切换对象的逻辑删除标记，并同步表索引（如空间搜索树、m_liveCount）与 DmChangeTracker
    virtual void setObjectErased(DmObject* obj, bool erased) = 0;

    /// @brief 对象经事务提交或 swapMemento 变更后调用：执行 update()、同步空间树并登记 DmChangeTracker
    virtual void onObjectModified(DmObject* obj) = 0;

    /// @brief Undo 垃圾回收：永久释放不再被任何历史可达的已删除对象
    /// @details 必须完成：登记 destroyEntity/destroyBlock -> 移出容器与映射 -> 注销 DmId -> delete obj
    virtual void destroyObject(DmObject* obj) = 0;

    /// @brief 获取符号表当前激活项（非符号表返回 nullptr）
    virtual DmObject* getActiveObject() const { return nullptr; }

    /// @brief 底层直接切换符号表当前激活项（不写 Undo 日志，需同步标记变更）
    virtual void setActiveObjectDirect(DmObject* obj) { (void)obj; }

    /// @brief 向 DmDependencyPropagator 汇报本表所属的对象种类，供变更摘要收集
    virtual DmTableKind tableKind() const = 0;

protected:
    DmDocument* m_pDoc = nullptr;
};
```

**各表实现要点**：
- **`EntityTable`**：
  - `add_direct(e)`：分配 `DmId`、设 `e->setOwnerTable(this)`、插 `m_entMap`/`m_ents`/`m_searchTree`、递增 `m_liveCount`（若 `!e->isErased()`）、`touch(e)`。
  - `setObjectErased(obj, erased)`：若 `obj->isErased() == erased` 直接返回；更新 `obj->setErased(erased)`；`erased == true` 时 `m_searchTree.remove(e)` 且 `--m_liveCount`，`erased == false` 时 `m_searchTree.insert(e)` 且 `++m_liveCount`；调 `touch(e)`。
  - `onObjectModified(obj)`：调 `e->update()`、`if (!e->isErased()) m_searchTree.update(e)`、`touch(e)`。
  - `destroyObject(obj)`：调 `remove_direct(static_cast<DmEntity*>(obj))`（若 `obj->isErased()` 已为真则不递减 `m_liveCount`；若 `remove_direct` 删的是活实体则 `--m_liveCount`）。
- **`DmBlockTable`**（同步修复泄漏）：
  - `~DmBlockTable()`：释放仍持有的全部 `DmBlock*`（先 `block->getEntityTable().clear_direct()`，避免内存泄漏；注意与 `~DmDocument()` 顺序协调，见第 5 节）。
  - `remove_direct(block)` / `destroyObject(obj)`：① `block->getEntityTable().clear_direct()`；② `m_pDoc->changeTracker().destroyBlock(block)`；③ 从 `m_blocks`/`m_blockMap` 移除；④ 若 `m_pActiveBlock == block` 置空；⑤ `m_pDoc->getIdManager()->removeID(block->getId())`；⑥ `delete block;`。
  - `setObjectErased(obj, erased)`：改 `obj->setErased(erased)`、若擦除当前激活块则清空 `m_pActiveBlock`、调 `m_pDoc->changeTracker().touchBlock(block)`。
  - `onObjectModified(obj)`：调 `block->update()` 并 `m_pDoc->changeTracker().touchBlock(block)`。
- **4 张样式/图层表（`DmLayerTable`、`DmLineTypeTable`、`DmTextStyleTable`、`DmDimensionStyleTable`）**：
  - 统一实现 `setObjectErased` / `onObjectModified` / `destroyObject` / `getActiveObject` / `setActiveObjectDirect`，并自动调用 `touchTable(DmSymbolTableKind::...)`，不再需要事后补登！

#### 4.3.2 7 个封闭原子原语（`YiCAD/src/model/history/DmUndoOp.h`）

```cpp
/// @brief 可扩展的局部增量逆操作接口（Partial Undo，例如未来大对象局部顶点修改）
struct IDmUndoStep
{
    virtual ~IDmUndoStep() = default;
    virtual void undo() = 0;
    virtual void redo() = 0;
    virtual std::size_t memoryBytes() const { return sizeof(*this); }
};

struct AddObjectOp      { IDmObjectTable* table = nullptr; DmObject* object = nullptr; };
struct RemoveObjectOp   { IDmObjectTable* table = nullptr; DmObject* object = nullptr; };
struct ModifyObjectOp   { IDmObjectTable* table = nullptr; DmObject* object = nullptr; std::unique_ptr<IDmMemento> memento; };
struct ActivateObjectOp { IDmObjectTable* table = nullptr; DmObject* swappedActive = nullptr; };
struct ActivePenOp      { DmPen swappedPen; };
struct VariableSwapEntry{ QString key; std::optional<DmVariable> swappedValue; };
struct DocVariablesOp   { std::vector<VariableSwapEntry> entries; };
struct CustomStepOp     { std::unique_ptr<IDmUndoStep> step; };

using DmUndoOp = std::variant<
    AddObjectOp, RemoveObjectOp, ModifyObjectOp,
    ActivateObjectOp, ActivePenOp, DocVariablesOp, CustomStepOp>;
```

**每条 `DmUndoOp` 的严格对称语义**：
- `AddObjectOp`：执行时对象已 `add_direct` 且 `!isErased()`；Undo → `setObjectErased(obj, true)`；Redo → `setObjectErased(obj, false)`。
- `RemoveObjectOp`：执行时立即 `setObjectErased(obj, true)`；Undo → `setObjectErased(obj, false)`；Redo → `setObjectErased(obj, true)`。
- `ModifyObjectOp`：记录时已 `captureMemento()` 保存 `S0`；提交时调 `table->onObjectModified(obj)`；**Undo / Redo / Rollback 均调 `obj->swapMemento(*memento); table->onObjectModified(obj);`**！
- `ActivateObjectOp` / `ActivePenOp` / `DocVariablesOp`：Undo / Redo / Rollback 均与文档/表当前值原位交换并登记变更。
- `CustomStepOp`：Undo/Rollback 调 `step->undo()`，Redo 调 `step->redo()`。

---

### 4.4 模块三：`DmUndoManager` 核心数据结构与算法不变量

#### 4.4.1 数据结构（`YiCAD/src/model/history/DmUndoManager.h`）

```cpp
struct DmTransactionRecord
{
    std::string name;
    std::vector<DmUndoOp> ops;
    std::uint64_t beforeToken = 0;   ///< 执行前状态令牌
    std::uint64_t afterToken = 0;    ///< 执行后状态令牌
    std::size_t approxBytes = 0;     ///< 估算内存占用
};

struct ActiveTransaction
{
    std::string name;
    std::vector<DmUndoOp> ops;
    std::unordered_set<DmObject*> capturedBefore;                       ///< 已捕获初始态（Add/Modify）对象集，去重用
    std::vector<std::pair<IDmObjectTable*, DmObject*>> modifiedObjects; ///< 提交时统一 onObjectModified 的列表
    std::unordered_set<DmObject*> modifiedSet;
};

struct UndoScope
{
    std::string name;
    DmId targetBlockId;              ///< 根作用域无效；块编辑会话记录目标块 ID
    std::deque<std::unique_ptr<DmTransactionRecord>> undoStack;
    std::deque<std::unique_ptr<DmTransactionRecord>> redoStack;
    std::uint64_t entryToken = 0;    ///< 进入该作用域时的状态令牌
    std::uint64_t currentToken = 0;  ///< 当前状态令牌
    std::size_t totalBytes = 0;      ///< 本作用域所有记录估算内存和
};

struct DmUndoSavepoint
{
    std::size_t scopeDepth = 0;
    std::size_t undoDepth = 0;
    std::uint64_t token = 0;
    bool valid() const { return token != 0; }
};
```

#### 4.4.2 精确脏状态检测与 D2 跨作用域存盘不变量（核心证明）

- 单调递增 64 位版本计数器 `m_nextToken = 1`（`0` 无效）；初始化 Root Scope 时 `entryToken = currentToken = 1`，`m_savedToken = 1`。
- 事务提交：`record->beforeToken = activeScope().currentToken; record->afterToken = m_nextToken++; activeScope().currentToken = record->afterToken;`。
- Undo：`activeScope().currentToken = record->beforeToken`；Redo：`activeScope().currentToken = record->afterToken`。
- 进入块编辑 `beginScope()`：`child.entryToken = child.currentToken = parent.currentToken`。
- `hasActiveScopeChanges()`：`activeScope().currentToken != activeScope().entryToken`（画线又撤回精确返回 `false`）。
- `isModified()`：**`activeScope().currentToken != m_savedToken`**；`markSaved()`：**`m_savedToken = activeScope().currentToken`**。
- **D2 跨作用域保存点转移不变量（允许块编辑期间按 `Ctrl+S`）**：
  1. 模型空间保存（`saved=5`）→ 进块编辑（`entry=cur=5`）→ 改图（`cur=6`）→ Discard 回父栈（`cur=5`）→ `5!=5` 为 `false`（干净）。
  2. 块编辑改 E1（`cur=6`）→ 按 `Ctrl+S`（`saved=6`，含 E1 已落盘）→ 立刻 Discard 回父栈（`cur=5`）→ `5!=6` 为 `true`（脏，因为磁盘有 E1 而内存丢弃了 E1，正确！）。
  3. 块编辑改 E1（`cur=6`）→ 按 `Ctrl+S`（`saved=6`）→ 不再改动直接 Commit 块编辑（压缩事务得 `afterToken=7`）：**检测若 `m_savedToken == child.currentToken`，则将 `m_savedToken = squashed->afterToken`（= 7）** → 回到模型空间 `7!=7` 为 `false`（干净，正确！）。
  4. 块编辑改 E1（`cur=6`）→ 按 `Ctrl+S`（`saved=6`）→ 再改 E2（`cur=7`）→ Commit（`afterToken=8`）：`m_savedToken (6) != 7` 不转移 → `8!=6` 为 `true`（脏，正确！）。

#### 4.4.3 嵌套事务合并与块会话压缩代数（`mergeInto` & `compactAndSquash`）

- **合并规则**：正序扫描内层事务（或块会话全部事务）的每条 `op`：
  - `ModifyObjectOp(obj, M)`：若外层 `capturedBefore` 已含 `obj` → 直接丢弃 `M`（外层已存更早的初始快照或新建了 `obj`）；否则移入并登记 `capturedBefore`；
  - `AddObjectOp(obj)`：移入并登记 `capturedBefore`；
  - `RemoveObjectOp(obj)`：在块编辑 `commitScope()` 压缩时，若 `obj` 在本会话内 `Add` 后又 `Remove` 且最终 `isErased()` 且无其他引用，直接**抵消两条 op 并立即调 `table->destroyObject(obj)` 回收临时对象**；否则移入；
  - `ActivateObjectOp` / `ActivePenOp` / `DocVariablesOp` / `CustomStepOp`：移入（连续同表 Activate 或 ActivePen 亦可保留最原始旧值）。

#### 4.4.4 双向生命周期 GC 规则

```mermaid
flowchart LR
    Live["Live 对象\n(!isErased)"]
    Tomb["Tombstone 墓碑\n(isErased == true)"]
    Freed["永久销毁\ntable->destroyObject(obj)"]

    Live -->|"RemoveOp / Undo(AddOp)"| Tomb
    Tomb -->|"Undo(RemoveOp) / Redo(AddOp)"| Live
    Tomb -->|"规则 A：清 Redo / Rollback / Discard\n逆序扫描 AddObjectOp"| Freed
    Tomb -->|"规则 B：Undo 超限 FIFO 淘汰队头\n正序扫描 RemoveObjectOp"| Freed
```

- **规则 A（清 Redo / 事务 Rollback / 块编辑 Discard）**：按**从最新到最旧、每条记录内从尾到头**的严格逆序扫描 `AddObjectOp`，若 `obj->isErased()` 则调 `table->destroyObject(obj)`（保证实体先于其依赖的图层/样式/块释放）。
- **规则 B（Undo 栈达到步数或内存上限，FIFO 淘汰最旧事务）**：按**正序**扫描被淘汰记录中的 `RemoveObjectOp`，若 `obj->isErased()` 则调 `table->destroyObject(obj)`（引用旧符号表的更早 `ModifyOp` 必然已先淘汰）。
- **文档析构（`~DmUndoManager()`）**：只清栈释放 `IDmMemento`，绝不调 `destroyObject()`，对象交由 `~DmDocument()` 按依赖序释放。

#### 4.4.5 `DmTransaction` 与 `DmWriteGuard`（`YiCAD/src/model/history/DmTransaction.h`）

```cpp
/// @brief RAII 嵌套事务守卫（合并取代旧 Transaction 与 TransactionGroup）
class DmTransaction
{
public:
    DmTransaction(std::string name, DmDocument* doc, bool autoStart = false);
    ~DmTransaction(); ///< 若仍处于 Started 状态，自动调用 rollback()（不抛异常）

    DmTransaction(const DmTransaction&) = delete;
    DmTransaction& operator=(const DmTransaction&) = delete;

    void start();
    void commit();
    void rollback();
    bool isActive() const { return m_state == State::Started; }

    /// @brief 声明即将修改任意文档对象（经 obj->ownerTable() 自动定位表，同事务去重）
    void modify(DmObject* obj);

    /// @brief RAII 写守卫：构造自动 modify(obj)，析构自动 update() 与空间树同步
    template <typename T>
    DmWriteGuard<T> edit(T* obj);

private:
    enum class State { Invalid, Started, Committed, RolledBack };
    std::string m_name;
    DmDocument* m_doc = nullptr;
    State m_state = State::Invalid;
};

using Transaction = DmTransaction;
```

> 通过 `using Transaction = DmTransaction;` 且保留 `(name, doc)` + `start()`/`commit()`/`rollback()` 签名，全仓 **196 处** 既有 `Transaction` 调用零机械改写即可获得 RAII 自动回滚、任意嵌套、空事务过滤与新 Memento 引擎。

---

### 4.5 模块四：作用域式块编辑会话与空间接口拆分

#### 4.5.1 `DmDocument` 空间接口拆分

```cpp
class DmDocument : public DmFlags
{
public:
    /// @brief 始终返回模型空间的实体表（永不随块编辑路由！）
    /// @details 文件读写（FilterOcdIO / DXF）、全局查询、块删除引用检查、插件模型空间导入必须用此接口
    EntityTable* modelSpace() { return m_entityTable; }
    const EntityTable* modelSpace() const { return m_entityTable; }

    /// @brief 返回当前活跃编辑空间的实体表（块编辑时为栈顶块的实体表，否则为 modelSpace()）
    /// @details 交互绘图/修改命令、SelectionSet、Snapper、GsModel 根节点使用此接口
    EntityTable* activeSpace();
    const EntityTable* activeSpace() const;

    /// @brief 遍历文档所有实体表（模型空间 + 块表中所有未删除块定义）
    template <typename Fn>
    void forEachEntityTable(Fn&& fn);

    /// @brief 过渡兼容：转发到 activeSpace()（阶段 5 审计收口完毕后逐步淘汰）
    EntityTable* getEntityTable() { return activeSpace(); }
    EntityTable* getDocumentEntityTable() { return modelSpace(); }

    // ---- 作用域式块编辑会话（支持任意层嵌套与未来 REFEDIT）----

    /// @brief 进入块编辑会话：压入编辑栈与隔离 UndoScope，通知 activeSpaceChanged(block)
    /// @return 若 block 为空、已删除、已在当前编辑栈中（防循环编辑）或存在未提交事务则返回 false
    bool beginBlockEdit(DmBlock* block);

    /// @brief 提交并退出当前块编辑会话（Compaction & Squash 为父作用域的单条原子事务）
    /// @note 若本会话无净变更，仅弹栈，不向父作用域写入记录也不标脏
    bool commitBlockEdit();

    /// @brief 放弃并退出当前块编辑会话（逆序回滚全部局部修改并销毁新建对象，父栈零污染）
    bool discardBlockEdit();

    /// @brief 在保持块编辑会话打开的前提下做一次检查点提交（对应 AutoCAD BSAVE，预留能力）
    bool checkpointBlockEdit();

    /// @brief 当前正在编辑的块（栈顶），不在块编辑中返回 nullptr
    DmBlock* activeEditBlock() const;
    /// @brief 兼容别名
    DmBlock* getEditingBlock() const { return activeEditBlock(); }
    /// @brief 块编辑嵌套深度（0 表示在模型空间）
    std::size_t editSessionDepth() const { return m_editBlocks.size(); }
    /// @brief 当前块编辑会话自进入以来是否有净修改
    bool hasActiveEditSessionChanges() const;
    /// @brief 文档是否已修改（基于 StateToken，遵循 D2 跨作用域保存点转移不变量）
    bool isModified() const;
};
```

#### 4.5.2 块编辑状态流转、嵌套块编辑与未来 `REFEDIT`

```mermaid
stateDiagram-v2
    [*] --> ModelSpace: Scope[0] 主文档 Undo/Redo 栈
    ModelSpace --> BlockEdit: beginBlockEdit(block)\n压入 Scope[1]（不写主栈、不清主 Redo）
    BlockEdit --> BlockEdit: 块内编辑 & 局部 Ctrl+Z/Y\n边界保护：无法撤出到模型空间
    BlockEdit --> NestedBlockEdit: 嵌套块编辑 beginBlockEdit(child)\n压入 Scope[2]
    NestedBlockEdit --> BlockEdit: commit -> 压缩为 Scope[1] 的 1 条原子事务\ndiscard -> 逆序回滚并 GC
    BlockEdit --> ModelSpace: discardBlockEdit()\n逆序回滚 Scope[1] + 销毁临时对象\n主 Undo/Redo 栈与脏状态零污染
    BlockEdit --> ModelSpace: commitBlockEdit() (无净变更)\n清理局部 Redo 并弹栈，主栈零污染
    BlockEdit --> ModelSpace: commitBlockEdit() (有净变更)\nCompaction & Squash 为主栈 1 条原子事务\n"Edit Block: <name>" + 传递更新嵌套块参照
```

- **`m_editBlocks`（`std::vector<DmBlock*>`）** 与 **`DmUndoManager::m_scopes`** 严格一一对应（`m_scopes.size() == m_editBlocks.size() + 1`）。
- 在 `Assembly` 块编辑中（深度 1）对嵌套子块 `Door` 发起 `BlocksEditCommand`：
  - 仅拒绝 `Door` 已在 `m_editBlocks` 栈中（防循环自嵌套）；
  - 压入深度 2，局部 Undo 只影响 `Door`；
  - `Door` 点击 Save → 压缩为 `Assembly` 作用域内的 1 条原子事务 `"Edit Block: Door"`，并立即更新 `Assembly` 内所有指向 `Door` 的 `DmBlockReference`；
  - 若随后 `Assembly` 点击 Discard → 连同刚才提交的 `"Edit Block: Door"` 一并回滚，`Door` 和 `Assembly` 全部干净还原！
- **未来实现 `REFEDIT`（原位块编辑）**：只需视图层增加块参照变换矩阵渲染与非工作集暗化锁定，**直接复用同一套 `beginBlockEdit` / `commitBlockEdit` / `discardBlockEdit`**，Undo 引擎一行无需修改。

---

### 4.6 模块五：统一文档依赖传播器（`DmDependencyPropagator`）

新建 `YiCAD/src/model/document/DmDependencyPropagator.h/.cpp`：

```cpp
/// @brief 一次提交/撤销/重做/回滚/导入后需要向下游传播的根对象集合
struct DmDependencyDirty
{
    std::unordered_set<DmTextStyle*> textStyles;
    std::unordered_set<DmDimensionStyle*> dimStyles;
    std::unordered_set<DmBlock*> blocks;

    bool empty() const { return textStyles.empty() && dimStyles.empty() && blocks.empty(); }
};

class DmDependencyPropagator
{
public:
    /// @brief 按依赖顺序在全空间（模型空间 + 全部未删除块）传播更新：
    ///        TextStyle -> (Text/MText/Dim/Leader) -> 若在块内则并入 dirty.blocks
    ///        DimStyle  -> (Dim/Leader)            -> 若在块内则并入 dirty.blocks
    ///        Block     -> 逆向计算嵌套块传递闭包（环安全）-> 拓扑自底向上更新全空间匹配 BlockReference
    static void propagate(DmDocument& doc, DmDependencyDirty dirty);
};
```

**唯一触发点**：
1. `DmUndoManager` 在 `commitTransaction`、`undo`、`redo`、`rollbackTransaction`、`commitScope`、`discardScope` 收集本批 `ops` 触及的 `TextStyle`/`DimStyle`/`Block`（其中 `EntityTable::ownerBlock() != nullptr` 的块内实体变动自动归入 `dirty.blocks`），统一调用 `DmDependencyPropagator::propagate()`；
2. `HostApi` 批量文件导入结束时直接复用 `DmDependencyPropagator::propagate()`，删除 `HostApi.cpp:2230-2285` 的重复循环。

---

### 4.7 模块六：纯 C++ 通知链路、Shell 桥接与调试写屏障

1. **扩充 `DmChangeSet`（`DmChangeSet.h`）**：新增 `bool activePenChanged = false;` 与 `DmChangeTracker::touchActivePen()`。
2. **扩充 `DmDocumentListener`（`DmDocumentListener.h`）**：
   ```cpp
   /// @brief Undo/Redo 历史栈或当前事务状态变化（替代原 CmdManager::cmdChanged 信号）
   virtual void historyChanged() {}

   /// @brief 活跃编辑空间切换（进入或退出块编辑；nullptr 表示回到模型空间）
   /// @details 取代 paintContainerChanged(DmEntityContainer*)；过渡期可先保留旧回调并在文档中同时通知
   virtual void activeSpaceChanged(DmBlock* editingBlock) { (void)editingBlock; }
   ```
3. **Shell 桥接（`UITabDrawWidget.cpp`）**：
   - 新增私有成员类 `TabDocumentHistoryBridge : public DmDocumentListener`（随 `MDIWindow` 生命周期注册/注销）；
   - `historyChanged()` → 发布 `DocumentHistoryChangedEvent` + 调 `ApplicationWindow::updateUndoRedo()`；
   - `entitiesChanged(changes)` → 若 `changes.layersChanged` 调 `updateLayerTable()`；若 `changes.activePenChanged` 调 `updateCurrentPenWidget()`。
4. **`GsModel` 与 `SelectionSet`**：
   - `GsModel::activeSpaceChanged(DmBlock*)` 设置 `m_fullRebuild = true`（替代 `paintContainerChanged`）；
   - `SelectionSet::activeSpaceChanged(DmBlock*)` 清空选区并发出 `changed()`。
5. **`BlockExtension.cpp` 简化**：
   - 删除 `onDocumentHistoryChanged` 里反向猜测重入/退出块编辑的 Hack（按 D1，Undo/Redo 不再穿越块编辑边界）。
6. **调试期写屏障守卫（`YICAD_UNDO_VERIFY=1`）**：
   - 在 `DmObject::bumpRevision()`（或 `DmUndoManager::verifyObjectRecorded(const DmObject*)`）中，当环境变量 `YICAD_UNDO_VERIFY=1` 开启且 `m_pDocument` 存在活动事务时，检查对象是否已登记到活动事务（或处于 `bulkDepth > 0` 批量导入中）；未登记则经 `YICAD_LOG(yicad::log::model(), Warning)` 输出类名与 ID，配合现有 `YICAD_GS_VERIFY=1` 从源头杜绝漏调 `modify()`。

---

## 5. 容易踩的坑（Pitfalls & Invariants — 后续实施必读）

1. **`DmDocument::~DmDocument()` 的析构顺序**：
   - `m_undoManager` 必须**第一个**析构（在所有表之前），释放全部 `IDmMemento`，且 `~DmUndoManager()` 绝不能调 `destroyObject()`；
   - 表析构顺序必须保持依赖顺序：`m_entityTable` → `m_dimStyleTable` → `m_blockTable` → `m_textStyleTable` → `m_layerTable` → `m_LineTypeTable`（`DmBlock` 析构时会调用 `m_entityTable.clear_direct()` 和 `changeTracker().destroyBlock(this)`，要求 `m_idManager` 和 `m_changeTracker` 仍存活）。
2. **`DmBlock::clone()` 与 `DmBlock::copyInto()`**：
   - 克隆或跨文档复制块时，`ownerTable` 必须重置为 `nullptr`，直到加入目标 `DmBlockTable` 时才由表绑定。
3. **`DmLineTypeTable` 保留记录与无效画笔**：
   - `DmLineTypeTable::isByLayer()` / `isByBlock()` 依赖对象指针等于表内保留记录指针（见 `AGENTS.md`）；Memento 按 `DmId` 还原出来的指针正是该保留记录指针，天然满足该不变量；
   - `DmEntityBaseState` 必须显式区分 `DM::FlagInvalid` 画笔与正常画笔中 `lineType == nullptr`（GI 随块），切勿丢失 `FlagInvalid` 标志位。
4. **遗留测试不开启事务直接调 `table->add()` / `remove()` / `startModify()`**：
   - `tests/interaction/test_modify_commands.cpp:631` 明确记录有测试在没有当前事务时调 `add()`；
   - **防御策略**：在 `DmUndoManager::record*()` 中，如果 `m_txStack.empty()`：处于 `bulkDepth > 0` 直接无撤销执行；否则打一条 `YICAD_LOG(..., Warning)` 并走隐式容错执行（不崩溃），仅当设置 `YICAD_UNDO_STRICT=1` 时触发断言便于排查。
5. **嵌套块依赖传播的拓扑顺序**：
   - 若块 `A` 嵌套了块参照 `B`，编辑 `B` 后刷新时必须**自底向上**先更新 `A` 里的 `DmBlockReference(B)`，再更新模型空间引用 `A` 和 `B` 的 `DmBlockReference`，避免外层块参照克隆到内层旧子实体缓存！
6. **`GsModel` 对 `destroyedEntities` / `destroyedBlocks` 的合并约束**：
   - `GsModel::PendingChanges::merge`（`GsModel.cpp:855`）要求释放对象时**必须在 `delete obj` 之前**调用 `changeTracker().destroyEntity(obj, ownerBlock)` / `destroyBlock(block)`；`IDmObjectTable::destroyObject()` 必须严格遵守此顺序。
7. **`DrawMTextCommand` 切用 `HiddenSet`（D4）**：
   - `DrawMTextCommand` 继承自 `PlaceCommand`，经 `host()->hidden()` 取得当前视图的 `HiddenSet*`（测试假视图可能返回 `nullptr`，必须判空）；
   - `initDisplayDialogs()` 在 `m_isModify` 时调用 `hidden()->add(m_pOriginText)`；在 `commit()`、`cancel()`、`freeUI()` 中对称调用 `hidden()->remove(m_pOriginText)`；不再改动 `m_pOriginText->setVisible(...)`；彻底删除 `m_trans`（`TransactionGroup`）。
8. **`HostApi` 插件导入会话（`HostApi.cpp`）**：
   - `HostApi` 分两条路径：① `bulkFileImport == true`（打开 DXF 文件，不走 Undo，靠 `bulkRollbacks` 清理）；② `bulkFileImport == false`（运行期向已有图纸导入，走单个 `DmTransaction`）。
   - 切到 `DmUndoManager` 后，检查活跃事务改用 `document->undoManager().hasActiveTransaction()`，兜底回滚改用 `document->undoManager().rollbackTo(record->savepoint)`（替代 `rollbackAndRemoveAfter`），批量导入完直接调 `DmDependencyPropagator::propagate()`。
9. **头文件不重名与分层静态检查（`tools/check_layering.py`）**：
   - `YiCAD/CMakeLists.txt` 按目录自动 `GLOB` 收集文件，但**全仓禁止重名头文件**；
   - `MTextEditWidget` 私有撤销类从 `model/history/` 迁出到 `extensions/text/editor/` 时，不可沿用 `Cmd.h`/`MacroCmd.h` 命名，应命名为 `MTextEditUndoBase.h` 或并入 `MTextEditCmd.h`。
10. **消除 `EntityTable::updateContainer()` 前的消费者核查**：
    - 阶段 5 删掉提交/撤销路径里的全表 `updateContainer()` 前，必须全仓 `grep` 所有 `getEntityContainer()` 调用点，确保无活跃路径仍依赖预先填充的 `m_entContainer`。

---

## 6. 分阶段实施路线（供多 AI 会话分步执行）

每个阶段均保持**独立可编译、独立通过全量 CTest、且逻辑自洽**。建议每个新 AI 会话执行 1 个阶段（阶段 1 涉及实体较多，可视需要拆为 1A/1B）。

### 总体进度总览

- [x] **阶段 1**：地基加固 — `IDmMemento`、`IDmObjectTable`、块表内存泄漏修复、空间接口拆分（`modelSpace`/`activeSpace`）
- [x] **阶段 2**：纯 C++ 核心引擎 — `DmUndoOp`、`DmUndoManager`、`DmTransaction`、`DmDependencyPropagator` 及内核单元测试
- [x] **阶段 3**：全面切换 — `DmDocument`、6 张表、Shell 桥接、`HostApi` 切换并移除旧 `CmdManager` 与 22 个 `*TableCmd`
- [x] **阶段 4**：作用域式块编辑会话与 `DrawMTextCommand` 改造（`BlockEditTool` / `BlockExtension` / `GsModel` / `SelectionSet` / `HiddenSet`）
- [x] **阶段 5**：消除多余全量 `regenerate()`、收口残余 `getEntityTable()` 与分层检查
- [x] **阶段 6**：全类型 Memento / GC / 块编辑专项回归测试、全量验收与实机走查

---

### 阶段 1：地基加固（`IDmMemento`、`IDmObjectTable`、块表泄漏修复、空间拆分）

**目标**：在不破坏现有 `CmdManager` 的前提下，把所有对象的内存 Memento、表的统一接口、块表内存泄漏修复、以及 `modelSpace()`/`activeSpace()` 显式拆分先立稳并通过全量测试。

- **`[NEW]`** `YiCAD/src/model/history/DmMemento.h`
  - 定义 `IDmMemento`、`DmObjectBaseState`、`DmEntityBaseState`、`DmDataMemento<BaseState, DataT>`。
- **`[MODIFY]`** `YiCAD/src/model/document/DmObject.h` / `.cpp`
  - 新增 `captureMemento()`、`swapMemento(IDmMemento&)`、`ownerTable()`、`setOwnerTable(IDmObjectTable*)`。
- **`[MODIFY]`** `YiCAD/src/model/entity/DmEntity.h` / `.cpp`
  - 新增受保护辅助 `captureEntityBase()` / `swapEntityBase(DmEntityBaseState&)`（按 `DmId` 存取图层与线型，保留 `DM::FlagInvalid`）。
- **`[MODIFY]`** 全部 24 个具体 `DmEntity` 子类 + 5 个表记录类（清单见 4.2.3 节）
  - 逐一实现 `captureMemento()` / `swapMemento()`；
  - `DmImage` 将 `std::unique_ptr<QImage> img` 改为 `std::shared_ptr<const QImage>`；
  - `DmBlock` 仅捕获/交换 `DmBlockData`；
  - `DmBlockReference` 完整保留 `rows`/`cols`/`spacing` 与属性列表。
- **`[MODIFY]`** `YiCAD/src/model/table/TableBase.h` 及 6 张表（`EntityTable`、`DmLayerTable`、`DmLineTypeTable`、`DmTextStyleTable`、`DmDimensionStyleTable`、`DmBlockTable`）
  - 将 `ITable` 升级为 `IDmObjectTable`（或由 `ITable` 继承/更名）并全部实现 6 个虚方法；
  - 各表 `add_direct` 中设置 `obj->setOwnerTable(this)`；
  - `EntityTable` 维护 `m_liveCount` 实现 $O(1)$ `count()`；
  - 修复 `DmBlockTable::remove_direct()` 与 `~DmBlockTable()` 内存泄漏（见 4.3.1 节与第 5 节第 1 条）。
- **`[MODIFY]`** `YiCAD/src/model/document/DmDocument.h` / `.cpp`、`YiCAD/src/model/io/FilterOcdIO.cpp`、`YiCAD/src/model/io/meta/*.cpp`、`YiCAD/src/extensions/block/ui/UIBlockDelete.cpp`
  - `DmDocument` 新增 `modelSpace()`、`activeSpace()`、`forEachEntityTable()`；
  - 将 `FilterOcdIO.cpp`、所有 `Meta*.cpp`、`UIBlockDelete::hasReferences()` 全部改用 `modelSpace()`（率先彻底修复块编辑存盘毁图 Bug！）。
- **`[NEW]`** `tests/persistence/test_memento.cpp`（并登记到 `tests/persistence/CMakeLists.txt`）
  - 为全部 24 个实体类 + 5 个表记录类 + `DmCustomEntity` 编写 `captureMemento()` → 修改 → `swapMemento()` 还原 → 再 `swapMemento()` 重做的全量往返测试，专项断言：阵列块参照 `rows`/`cols` 不丢失、图层/样式重命名不断链、`DmBlock` 修改元数据不改变块内 `DmEntity*` 地址。
- **阶段 1 验收**：`python tools/check_layering.py` + Release 编译安装 + 全量 `ctest` 全部通过。

---

### 阶段 2：纯 C++ 核心 Undo 引擎与统一依赖传播器

**目标**：独立完成新 Undo 引擎与 `DmDependencyPropagator` 的实现与单元测试（此阶段 `DmDocument` 仍暂接旧 `CmdManager`，保证增量演进风险最低）。

- **`[NEW]`** `YiCAD/src/model/history/DmUndoOp.h`
  - 定义 `IDmUndoStep`、`AddObjectOp`、`RemoveObjectOp`、`ModifyObjectOp`、`ActivateObjectOp`、`ActivePenOp`、`DocVariablesOp`、`CustomStepOp`、`DmUndoOp` 变体。
- **`[NEW]`** `YiCAD/src/model/history/DmUndoManager.h` / `.cpp`
  - 实现纯 C++ `DmUndoManager`：
    - 作用域栈 `beginScope` / `commitScope`（含 `compactAndSquash`）/ `discardScope` / `checkpointScope`；
    - 任意深度嵌套事务 `beginTransaction` / `commitTransaction` / `rollbackTransaction` + 同事务去重 + `mergeInto` + 空事务自动丢弃；
    - 对称 `undo()` / `redo()`、`canUndo()` / `canRedo()`、`undoName()` / `redoName()`、`getCmdData()`；
    - `StateToken` 精确脏检测与 D2 跨作用域保存点转移规则；
    - 双向生命周期 GC（规则 A/B）与 `setMaxUndoCount()` / `setMaxMemoryBytes()`（默认 `0` = 无限，D3）；
    - `DmUndoSavepoint`（`createSavepoint()` / `rollbackTo()`）；
    - 调试写屏障开关 `YICAD_UNDO_VERIFY=1`；
    - 回调/钩子：历史变化与依赖传播触发。
- **`[NEW]`** `YiCAD/src/model/history/DmTransaction.h` / `.cpp`
  - 实现 RAII `DmTransaction`（`~DmTransaction()` 自动回滚、`modify(DmObject*)`、`edit<T>(T*)`）与 `DmWriteGuard<T>`。
- **`[NEW]`** `YiCAD/src/model/document/DmDependencyPropagator.h` / `.cpp`
  - 实现全空间 `TextStyle` / `DimStyle` / `Block`（逆向传递闭包 + 环检测 + 拓扑自底向上更新）传播逻辑。
- **`[NEW]`** `tests/persistence/test_undo_manager.cpp`（登记到 `tests/persistence/CMakeLists.txt`）
  - 使用轻量桩表（Mock `IDmObjectTable`）独立测试：3 层嵌套事务、RAII 异常自动回滚、同事务重复修改去重、空事务过滤、`StateToken` 分支脏标记、D2 跨作用域保存转移（4 个场景全覆盖）、`maxUndoCount = 5` 双向 GC 零泄漏与零误删活对象、作用域嵌套与 Compaction/Squash 抵消 `Add+Remove`。
- **阶段 2 验收**：`python tools/check_layering.py` + Release 编译 + 全量 `ctest` 全部通过。

---

### 阶段 3：全面切换 `DmDocument`、6 张表、Shell 与 `HostApi`，删除旧历史体系

**目标**：把全仓历史系统切到 `DmUndoManager` + `DmTransaction` + 纯 C++ `DmDocumentListener`，彻底移除 `CmdManager` 与 22 个 `*TableCmd`。

- **`[MODIFY]`** `YiCAD/src/model/document/DmChangeSet.h` / `.cpp` & `DmDocumentListener.h`
  - `DmChangeSet` 新增 `bool activePenChanged = false;` 与 `DmChangeTracker::touchActivePen()`；
  - `DmDocumentListener` 新增默认空实现的 `historyChanged()` 与 `activeSpaceChanged(DmBlock*)`。
- **`[MODIFY]`** `YiCAD/src/model/document/DmDocument.h` / `.cpp`
  - 用 `std::unique_ptr<DmUndoManager> m_undoManager` 取代 `CmdManager* m_cmdManager`（析构函数中确保最先释放）；
  - 实现 `undoManager()`、`undo()`、`redo()`、`isModified()`、`markSaved()`、`getCmdData()`、`setActivePenTransactional()`、`modifyVariablesTransactional()`；
  - 实现 `beginBlockEdit()`、`commitBlockEdit()`、`discardBlockEdit()`、`checkpointBlockEdit()`、`activeEditBlock()`、`editSessionDepth()`、`hasActiveEditSessionChanges()`；
  - 每次 `DmUndoManager` 结束事务/撤销/重做/回滚/作用域提交/放弃后，自动执行 `DmDependencyPropagator::propagate()` → `flushChanges()` → 通知 `historyChanged()`。
- **`[MODIFY]`** 6 张表（`EntityTable`、`DmLayerTable`、`DmLineTypeTable`、`DmTextStyleTable`、`DmDimensionStyleTable`、`DmBlockTable`）
  - `add()` / `remove()` / `startModify()` / `activate()` 改调 `m_pDoc->undoManager().recordAdd/Remove/Modify/Activate(...)`。
- **`[MODIFY]`** `YiCAD/src/extensions/text/editor/`（`MTextEditCmd.h/.cpp`、`MTextEditCmdManager.h/.cpp`、`MTextEditWidget.cpp`）
  - 将 `MTextEditWidget` 独占使用的 `ICmd`/`MacroCmd`/`EntityChangeCmd`/`EntitySetParaCmd2` 迁入该目录并重命名头文件（如 `MTextEditUndoBase.h`，避免重名与污染 `model/history/`）。
- **`[MODIFY]`** `YiCAD/src/shell/UITabDrawWidget.cpp`、`UICurrentActivePen.cpp`、`ApplicationWindow.cpp`
  - `UITabDrawWidget` 移除 `connect(document->getCmdManager(), ...)`，改为注册轻量 `DmDocumentListener` 桥接 `historyChanged()` / `entitiesChanged()` 到 `AppEventBus`、`updateUndoRedo()`、`updateLayerTable()`、`updateCurrentPenWidget()`；
  - `UICurrentActivePen.cpp` 将 `TransactionGroup` 改为嵌套 `DmTransaction`，用 `doc->setActivePenTransactional(pen)` 取代 `new ModifyDocPenCmd`。
- **`[MODIFY]`** `YiCAD/src/extensions/edit/EditExtension.cpp`、`YiCAD/src/extensions/text/commands/DrawMTextCommand.cpp`（若在阶段 4 改 `HiddenSet`，本阶段先机械替换为 `DmTransaction`）、以及全仓直接 `#include "CmdManager.h"` / `"DocumentCmd.h"` 的少数调用点（如 `test_render_linetype.cpp`、`test_modify_commands.cpp` 等，改用 `doc.undo()`/`doc.redo()`/`doc.undoManager()`/`doc.modifyVariablesTransactional()`）。
- **`[MODIFY]`** `YiCAD/src/shell/plugin_runtime/HostApi.cpp` / `.h`
  - 替换 `getCurrentCmd()`/`getCurrentGroupCmd()`/`rollbackAndRemoveAfter()` 为 `DmTransaction` + `DmUndoSavepoint`；
  - 批量导入结束后样式刷新直接调用 `DmDependencyPropagator::propagate()`，删除 `HostApi.cpp:2230-2285` 重复代码。
- **`[MODIFY]`** `YiCAD/src/model/history/DmTransaction.h`（提供 `using Transaction = DmTransaction;` 及薄转发头 `Transaction.h` 或同步替换为 `DmTransaction.h`）
  - 推荐：保留一个薄转发头 `Transaction.h`（仅 `#include "DmTransaction.h"`），让 196 处既有调用零痛过渡。
- **`[DELETE]`** 旧文件（共 22 个）：
  - `Cmd.h/.cpp`、`CmdManager.h/.cpp`、`MacroCmd.h/.cpp`、`EntityTableCmd.h/.cpp`、`LayerTableCmd.h/.cpp`、`LineTypeTableCmd.h/.cpp`、`TextStyleTableCmd.h/.cpp`、`DimensionStyleTableCmd.h/.cpp`、`BlockTableCmd.h/.cpp`、`BlockEditCmd.h/.cpp`、`DocumentCmd.h/.cpp`（以及旧 `Transaction.cpp`）。
- **阶段 3 验收**：`python tools/check_layering.py` + Release 编译安装 + 全量 `ctest` 全部通过。

---

### 阶段 4：作用域式块编辑会话与 `DrawMTextCommand` 改造

**目标**：让块编辑全面切到 D1/D2 作用域模型，修复 Discard 失效、开放多层嵌套块编辑，同时落实 D4（`DrawMTextCommand` 改 `HiddenSet`）。

- **`[MODIFY]`** `YiCAD/src/extensions/block/commands/BlockEditTool.h` / `.cpp`
  - `beginEditing()` 改调 `m_document->beginBlockEdit(block)`，删除 `m_undoCountAtEnter`；
  - `hasModifications()` 改调 `m_document->hasActiveEditSessionChanges()`；
  - `onExit()`：`Save` → `m_document->commitBlockEdit()`；`Discard` → `m_document->discardBlockEdit()`；`LeaveAsIs`（视图关闭）→ 若当前块仍在编辑栈则安全 `discardBlockEdit()`；
  - 删除无用的 `reenter(DmBlock*)`（或仅保留 UI 提示刷新）。
- **`[MODIFY]`** `YiCAD/src/extensions/block/commands/BlocksEditCommand.cpp` & `UIBlockEditOptions.cpp`
  - 解除 `BlocksEditCommand::create()` 中禁止嵌套块编辑的限制，改为仅阻止循环编辑已在 `m_editBlocks` 栈中的同名块；
  - 支持在块编辑中再次打开嵌套块编辑（每次进入/退出更新选项条显示的当前块名与嵌套层级提示，如 `"Editing Block: Assembly > Door"`）。
- **`[MODIFY]`** `YiCAD/src/extensions/block/BlockExtension.cpp`
  - 删除 `onDocumentHistoryChanged` 里反向猜测重入/退出块编辑的 Hack。
- **`[MODIFY]`** `YiCAD/src/render/gs/GsModel.h` / `.cpp` & `YiCAD/src/application/SelectionSet.h` / `.cpp`
  - 实现 `activeSpaceChanged(DmBlock*)`（`GsModel` 置 `m_fullRebuild = true`，`SelectionSet` 清空选区并发 `changed()`），逐步淘汰 `paintContainerChanged(DmEntityContainer*)`。
- **`[MODIFY]`** `YiCAD/src/extensions/text/commands/DrawMTextCommand.h` / `.cpp`（D4）
  - 删除 `m_trans`（`TransactionGroup`）成员；
  - 就地编辑期间使用 `hidden()->add(m_pOriginText)` 隐藏原文字，提交/放弃/关闭时 `hidden()->remove(m_pOriginText)`；
  - 仅在 `commit()` 确认保存时开单条短 `DmTransaction` 提交修改或删除；`cancel()` 零文档改动。
- **`[MODIFY]`** 既有交互测试同步更新（按 D1）：
  - `tests/interaction/test_app_event_bus.cpp`：原 `块扩展经事件总线同步块编辑重入与退出` 更新为验证作用域隔离与退出后原子撤销停留在模型空间；
  - `tests/interaction/test_document_listener.cpp` 与 `tests/interaction/test_selection_set.cpp`：把直接构造 `BlockEditEnterCmd`/`BlockEditExitCmd` 替换为 `doc.beginBlockEdit(block)` / `doc.commitBlockEdit()` / `doc.discardBlockEdit()`。
- **阶段 4 验收**：`python tools/check_layering.py` + Release 编译安装 + 全量 `ctest` 全部通过。

---

### 阶段 5：消除多余全量 `regenerate()` 与空间接口收口

**目标**：清理历史遗留的 $O(N)$ `EntityTable::updateContainer()` 浪费，审计全仓 `getEntityTable()` 调用点。

- 审查 `DmDocument::regenerate()` 与 `EntityTable::updateContainer()` 的全部消费者；确认渲染系统仅消费 `EntityTable` 与 `DmChangeSet` 后，在事务提交与 Undo/Redo 路径中去掉无谓的全表 `updateContainer()`（仅走 `DmChangeSet` 增量刷新 + `requestRedraw()`）；
- 审计全仓剩余 `getEntityTable()` 调用点，将所有属于"模型空间专用"的查询/导入导出统一改为 `modelSpace()`，交互编辑统一改为 `activeSpace()`；
- 在 `test_render_incremental.cpp` 中开启 `YICAD_GS_VERIFY=1` 与 `YICAD_UNDO_VERIFY=1` 验证增量更新计数器与修订号完全吻合。
- **阶段 5 验收**：`python tools/check_layering.py` + Release 编译安装 + 全量 `ctest` 全部通过。

---

### 阶段 6：专项回归测试、内存/性能验证与实机走查

**目标**：把所有高危缺陷与边界场景固化为长期自动化防回归测试，并在安装版 `YiCAD.exe` 完成手工验收。

- **`[NEW]`** `tests/interaction/test_block_edit_undo.cpp`（登记到 `tests/interaction/CMakeLists.txt`）
  - 完整覆盖第 7.1 节所列全部块编辑与跨空间依赖场景。
- **`[MODIFY]`** `tests/render/test_render_incremental.cpp`
  - 新增渲染增量用例：进入块编辑 → 增删改实体 → **Discard** → 回到模型空间，校验帧缓冲像素与编辑前 **逐像素一致**；以及 **Save** → 模型空间 `undo()` → 像素还原 → `redo()` → 像素一致。
- 在第 8 节补全实施总结记录。

---

## 7. 验证计划与回归清单

### 7.1 自动化测试必覆盖场景清单

1. **全类型 Memento 往返与对称性**：全部 24 个实体类 + 5 个表记录类 + `DmCustomEntity` + `DmPluginEntity` + `DmProxyEntity` 修改 → Undo → Redo 逐字段校验；
   - 阵列块参照（`rows=3, cols=4, spacing=(10,20)`）Undo/Redo 不丢行列数；
   - 图层/线型/文字样式/标注样式重命名后，Undo/Redo 引用它们的实体指针不断链；
   - `DmBlock` 修改元数据（名称/基点/冻结）Undo/Redo，块内 `DmEntity*` 地址不变且 `DmImage`/`DmTriangle` 不丢失；
   - `DmImage` Undo/Redo 不重读磁盘，保持同一图像缓冲。
2. **嵌套事务、去重、RAII 回滚与精确脏标记**：
   - 3 层嵌套事务（内滚外提、内提外滚、全提）；
   - `startModify` / `tx.modify` 后 `rollback()` 精确恢复原状（验证原致命 Bug 已灭绝）；
   - `DmTransaction` 提前 `return` / 抛异常离开作用域自动回滚，后续事务正常；
   - 同事务重复 `modify(e)` 5 次仅存 1 份 Memento；空事务提交不入栈不清 Redo；
   - `Save → Undo → 新编辑` 分支后 `isModified() == true`；`Undo → Redo` 回到保存点后 `isModified() == false`。
3. **双向生命周期 GC（小上限压测）**：
   - 配置 `maxUndoCount = 5`，跑 100 轮"创建 → 修改 → 删除 + 交替 Undo/新编辑"，验证：活实体零误删、被淘汰的已删实体与被清 Redo 的新建实体 100% 触发 `destroyEntity`/`destroyBlock`、`DmIdManager` 无残余 ID。
4. **块编辑作用域会话全场景（D1 + D2）**：
   - 块内连按 `undo()` 到边界后 `canUndo() == false`，不会踢出块编辑或改动模型空间；
   - **Discard**：块内增删改实体 + 新建图层 → `discardBlockEdit()` → 块与图层完全还原、临时对象全部销毁、主 Undo/Redo 栈及 `isModified()` 零变化；
   - **无修改 Save**：进出块编辑（及画线后撤回再 Save）→ 主 Undo 栈深度不变、`isModified() == false`；
   - **有修改 Save + Compaction**：块内做 10 步增删改（含新建又删除的临时线）→ `commitBlockEdit()` → 主 Undo 栈仅增 **1 条** 事务、临时线已销毁 → 模型空间 `undo()` 一步还原块及嵌套块参照且**停留在模型空间** → `redo()` 一步恢复；
   - **3 层嵌套块编辑**：`Assembly → Door → Handle` 交叉 Save 与 Discard 验证；
   - **D2 块编辑期间存盘安全与 `StateToken` 转移**：块编辑中执行 `FilterOcdIO` 导出，验证导出的模型空间完整无损，并覆盖 4.4.2 节全部 4 种存盘+Discard/Commit 脏标记组合；
   - **跨空间依赖刷新**：改 `DmTextStyle`/`DmDimensionStyle` 后，模型空间与块内文字/标注均同步刷新，Undo/Redo 亦然；
   - **MText 改造（D4）**：就地编辑 MText 期间原文字在 `HiddenSet` 中且 `isVisible() == true`，取消后无残余事务，确认后单步撤销/重做正常。

### 7.2 必跑验证命令

```powershell
python tools/check_layering.py
cmake --build --preset Release
cmake --install build/Release --config Release
$env:YICAD_GS_VERIFY="1"; $env:YICAD_UNDO_VERIFY="1"
ctest --test-dir build/Release -C Release --output-on-failure
```

所有测试套（`test_math`、`test_geometry`、`test_graphics`、`test_persistence`、`test_interaction`、`test_render`、`test_render_vulkan`、`shader_toolchain`）必须全绿且零漏登告警。

### 7.3 安装版人工走查清单（`build/Release/bin/YiCAD.exe`）

1. 模型空间绘若干实体并建块（含嵌套块与阵列块参照），保存图纸；
2. 进入块编辑，增删改图元，连按 `Ctrl+Z` 至撤销按钮置灰（确认停留在块编辑且模型空间未受影响），再 `Ctrl+Y`；
3. 点击完成选 **"否（放弃）"**：确认模型空间块参照未变、Undo 按钮未多出块编辑条目、关闭图纸不弹保存提示；
4. 再次进入块编辑并修改，按一次 `Ctrl+S` 验证模型空间未损毁，继续修改后选 **"是（保存）"**：确认所有块参照（含外层嵌套块）立即更新；在模型空间按一次 `Ctrl+Z` 验证整次块编辑一步撤销且停留在模型空间，再按 `Ctrl+Y` 一步恢复；
5. 双击多行文字进入在位编辑，确认原文字被隐藏、取消后无脏标记、确认后一步可撤销。

---

## 8. 实施记录（供后续会话追加）

| 阶段 | 日期 | 提交 | 完成情况与偏差说明 | 验证结果 |
|---|---|---|---|---|
| 阶段 1 | 2026-12-31 | `22f3175` | 已完成：新建 `DmMemento.h`（`IDmMemento` / `DmObjectBaseState` / `DmEntityBaseState` / `DmObjectRef` / `DmDimStyleRefs` / `DmDataMemento`）；`DmObject` 新增 `captureMemento()` / `swapMemento()` / `ownerTable()` 及重置 `m_ownerTable` 的拷贝构造与赋值；`DmEntity` 新增 `captureEntityBase()` / `swapEntityBase()`（按 `DmId` 还原引用，保留 `DM::FlagInvalid` 与 XData）；完成全部 5 个表记录类（`DmBlock` 严格隔离 `m_entityTable`）、12 个简单实体、13 个复杂实体（`DmImage` 改 `std::shared_ptr<const QImage>` 且撤销不重读磁盘；`DmHatch` 深拷贝边界并在 swap 后刷新 `boundary->calculateBorders()`；`DmBlockReference` 完整保留 `rows`/`cols`/`spacing` 与属性列表；`DmText`/`DmAttribute`/`DmAttributeDefinition`/`DmMText` 兼容空文字样式）及 `DmCustomEntity`/`DmPluginEntity`/`DmProxyEntity` 备忘录；`TableBase.h` 升级 `IDmObjectTable` + `DmTableKind`（暂留 `using ITable = IDmObjectTable;`），6 张表全实现并绑定 `ownerTable()`；`EntityTable` 维护 `m_liveCount` 实现 $O(1)$ `count()` 并同步切换 `EntityTableCmd.cpp` 改调 `setObjectErased()`（顺带初始化 `m_isOwnByCommand`）；修复 `DmBlockTable::~DmBlockTable()` 与 `remove_direct()` 内存泄漏，同步清理 `BlockTableCmd.cpp`、`HostApi.cpp`、`test_persistence_document.cpp` 手工释放避免双重释放；`DmBlockTable::getActiveObject()` 去掉 `reinterpret_cast`；`DmDocument` 拆分 `modelSpace()` / `activeSpace()` / `forEachEntityTable()`，`FilterOcdIO.cpp`、24 个 `Meta*.cpp`、`UIBlockDelete.cpp` 切到 `modelSpace()`；新增 `tests/persistence/test_memento.cpp`（9 个用例）。**偏差与顺带修复**：① 因 `DmId()` 为 `explicit`，`DmObjectRef` 补显式默认/双参构造；② 6 张表 `add_direct()` 补登记读盘时已带有效 ID 的对象到 `DmIdManager`（`MetaTextStyles.cpp` 补 `setDocument()`），保证 `findObject(id)` 命中；③ `DmBlock::~DmBlock()` 补 `m_entityTable.clear_direct()` 并将 `DmBlock::clone()` 改为深拷贝实体（修复原浅拷贝双重释放）；④ `DmDimension::DmDimensionState` 置为 `public` 供派生类匿名命名空间备忘录别名访问；⑤ `test_memento.cpp` 中 `DmLeader` 改为直接改 `data.vertextes` 后 `update()`（因 `DmLeader::addVertex()` 属遗留接口未写 `data.vertextes`）。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过（零错误）；`cmake --install build/Release --config Release` 通过；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1` 下 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**（195.53s：`test_math` 0.48s、`test_geometry` 0.88s、`test_graphics` 0.84s、`test_persistence` 1.45s 含新增 9 个 `MementoTest`、`test_interaction` 2.18s、`test_render` 104.04s、`test_render_vulkan` 83.04s、`shader_toolchain` 2.59s）。 |
| 阶段 2 | 2026-12-31 | `a8aec0a` | 已完成：`YiCadLog.h/.cpp` 新增 `yicad::log::model()` 日志分类（并补 `test_debug_instrumentation.cpp` 断言）；`TableBase.h` 的 `IDmObjectTable` 新增 `ownerBlock()` 虚方法，`EntityTable.h` 补 `override`；新建 `DmUndoOp.h`（7 个封闭原子原语、`IDmUndoStep`、`estimateOpBytes`，显式保证 `ActivePenOp` 与 `DmUndoOp` 支持 `noexcept` 移动并通过 `static_assert` 静态验证）；新建 `DmDependencyPropagator.h/.cpp`（全空间 `TextStyle`/`DimStyle` 刷新 + `Block` 逆向传递闭包 + 环安全 Kahn 自底向上拓扑更新 + 模型空间块参照刷新）；新建纯 C++ `DmUndoManager.h/.cpp`（零 `QObject`/Qt 信号，作用域隔离、`m_scopes`/`m_txStack` 以 `unique_ptr` 持有满足 MSVC 移动语义、`_dupenv_s` 读取环境变量消除 C4996、任意深度嵌套事务、同事务去重、`compactOps` 与 `Add+Remove` 临时对象抵消、双向生命周期 GC 规则 A/B、`StateToken` 与 D2 跨作用域保存点转移、`checkpointScope`/`discardScope`/`rollbackTo`、构造期 `YICAD_UNDO_VERIFY`/`YICAD_UNDO_STRICT` 写屏障）；新建 `DmTransaction.h/.cpp`（RAII `DmTransaction` 含 `Suppressed` 状态与 `DmWriteGuard<T>`；本阶段暂不加 `using Transaction = DmTransaction;` 且不改 `DmDocument`）；新建 `tests/persistence/test_undo_manager.cpp`（11 个 `UndoManagerTest` + 1 个 `DependencyPropagatorTest`）并登记 `tests/persistence/CMakeLists.txt`。**顺带修复与审计收口**：① `recordRemove()` 幂等忽略已擦除对象；② `canUndo()`/`canRedo()`/`getCmdData()` 对齐 `undo()`/`redo()` 增加无活动事务判断；③ `rollbackTo()` 同步清理 `redoStack`；④ `rollbackTransaction()` 空操作快速返回；⑤ 环境变量改为构造期成员避免热路径开销并兼容测试动态覆盖；⑥ 修复 `tests/interaction/test_app_event_bus.cpp` 中 `插入块经声明式EndAll触发否决检查` 释放 `rawMode` 后读取 `endRequests` 的既有 UAF 偶发失败（改用栈变量绑定输出计数）。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过（零错误）；`cmake --install build/Release --config Release` 通过；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1` 下 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**（195.78s：`test_math` 0.41s、`test_geometry` 1.03s、`test_graphics` 0.99s、`test_persistence` 1.63s、`test_interaction` 2.18s、`test_render` 104.70s、`test_render_vulkan` 82.57s、`shader_toolchain` 2.22s）。 |
| 阶段 3 | 2026-12-31 | `d48c518` | 已完成：扩展 `DmChangeSet`（新增 `activePenChanged` 与 `touchActivePen()`，且 `touchBlock()` 改调 `bumpRevisionUnchecked()` 避免编辑块内实体误报写屏障）与 `DmDocumentListener`（新增带默认空实现的 `historyChanged()` 与 `activeSpaceChanged(DmBlock*)`）；`DmObject` 接入 `YICAD_UNDO_VERIFY=1` 写屏障校验并移除死友元 `Cmd`；`DmUndoManager` 补强 `recordRemove()` 临时回放守卫与未入表临时块豁免；`DmTransaction` 新增 `DmDocument*` 构造重载与 `using Transaction = DmTransaction;`（最外层提交调 `regenerate()`），`Transaction.h` 改为薄转发头；`DmDocument` 全面切换至 `std::unique_ptr<DmUndoManager>`（构造先于 6 张表，析构最先释放）与栈式 `m_editBlocks` 作用域块编辑 API（`beginBlockEdit`/`commitBlockEdit`/`discardBlockEdit`/`checkpointBlockEdit`），新增 `setActivePenTransactional()` 与 `modifyVariablesTransactional()`，读盘同步包裹 `beginBulk()`/`endBulk()`；6 张表（`EntityTable`、`DmLayerTable`、`DmLineTypeTable`、`DmTextStyleTable`、`DmDimensionStyleTable`、`DmBlockTable`）全切 `recordAdd/Remove/Modify/Activate` 并移除 `ITable` 过渡别名；将 `MTextEditWidget` 独占的 4 个私有撤销类迁入 `YiCAD/src/extensions/text/editor/MTextEditUndoBase.h`（规避头文件重名）；`UITabDrawWidget` 改为私有 `TabDocumentHistoryBridge` 监听文档纯 C++ 通知并桥接到 `AppEventBus` 与主窗口刷新槽；切换 `UICurrentActivePen`、`UIDlgLineType`、`EditExtension`、`BlockEditTool`、`DrawMTextCommand`（本阶段暂替换为 `std::unique_ptr<DmTransaction>`，阶段 4 再按 D4 切 `HiddenSet`）；`HostApi` 改用 `DmUndoSavepoint` 与 `DmDependencyPropagator::propagate()` 删除重复刷新循环；删除 `YiCAD/src/model/history/` 下全部 23 个旧历史文件并同步更新 `YiCAD/CMakeLists.txt` 注释与 12 个测试文件（修复 `test_change_set.cpp` 中回滚新建实体的旧 UAF 断言并补 `activePenChanged`/`historyChanged` 用例）。**顺带修复**：移除间接头文件后补齐 `DmBlockTable.h`（`<QString>`）、`UIBlockListWidget.cpp`（`"DmBlock.h"`）与 `UIDlgDimensionStyleMgr.cpp`（`"DmEntityContainer.h"`）的直接引用。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过（零错误）；`cmake --install build/Release --config Release` 通过；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下 `ctest --test-dir build/Release -C Release --output-on-failure -V` **8/8 全部通过**（196.41s，真实业务测试零写屏障漏登告警：`test_math` 0.60s/88、`test_geometry` 1.05s/66、`test_graphics` 0.97s/58、`test_persistence` 1.55s/101、`test_interaction` 2.19s/427、`test_render` 104.86s/73、`test_render_vulkan` 82.90s/62、`shader_toolchain` 2.24s）。 |
| 阶段 4 | 2026-12-31 | `1f5e2af` | 已完成：`DmDocumentListener::paintContainerChanged()` 改为带默认空实现的过渡虚函数（保留并行通知），`DmDocument` 新增 `editBlockStack()` 与 `isEditingBlock()`；`GsModel`（`rebuildAll()` 切至 `activeSpace()`）、`GuiDocumentView`、`SelectionSet` 切到 `activeSpaceChanged(DmBlock*)`（`SelectionSet` 仅重写新回调，避免双发 `changed()`），`UITabDrawWidget` 移除空重写；删除 `BlockExtension` 中的 `onDocumentHistoryChanged` 自动重入/退出 Hack；重构 `BlockEditTool` 由单个实例管理文档整棵嵌套块编辑栈（移除 `reenter()`，新增 `resolveTargetBlock()`、`enterNestedBlock()`、`blockDisplayPath()`、`sessionDepth()`、`exitInnerLayer()`，阻止循环编辑已在栈中的块，`onExit()` 循环收尾全部剩余层且 `ViewClosing` 安全丢弃未提交会话，嵌套退回时经 `QPointer<UIBlockEditOptions>` 原地刷新标题避免按钮槽函数栈内销毁选项条）；放开 `BlocksEditCommand` 支持嵌套进入块编辑；`UIBlockEditOptions` 新增 `updateTitle()` 并改用 `HOSTUISERVICE->requestYesNoCancelDialog()`；按 D4 改造 `DrawMTextCommand`，移除 `m_trans` 长驻事务与 `setVisible(false/true)`，编辑期用 `HiddenSet` 隐藏原文字，仅在 `commit()` 时开单条短 `DmTransaction`，`cancel()`/`freeUI()` 对称解除隐藏；同步更新 `block_zh_cn.ts` 与 `text_zh_cn.ts`；更新 `test_app_event_bus.cpp`（验证 D1 作用域隔离与原子撤销停留在模型空间）、`test_document_listener.cpp`（嵌套与 `commitBlockEdit` 空间通知）、`test_selection_set.cpp`（`commitBlockEdit` 单次清空选区），并在 `test_block_extension.cpp` 新增 3 个用例（放弃回滚零污染、多层嵌套 `Assembly > Door` 与循环拦截、`ViewClosing` 安全丢弃栈）、在 `test_text_extension.cpp` 新增 D4 用例（`HiddenSet` 隐藏与取消零污染/确认单步撤销）。**顺带修复**：新建测试中去掉 `GuiDocumentView` 不存在的 `setFactor()` 调用（`m_unitsPerPixel` 默认已为 `1.0`）。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 通过（零错误）；`cmake --install build/Release --config Release` 通过；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下 `ctest --test-dir build/Release -C Release --output-on-failure -V` **8/8 全部通过**（197.87s，零写屏障漏登与校验告警：`test_math` 0.48s/88、`test_geometry` 0.98s/66、`test_graphics` 0.91s/58、`test_persistence` 1.57s/101、`test_interaction` 2.22s/431、`test_render` 105.30s/73、`test_render_vulkan` 84.17s/62、`shader_toolchain` 2.22s）。 |
| 阶段 5 | 2026-12-31 | `f1eba73` | 已完成：补强 `SpacialSearchTree::update()`（支持初始无效包围盒恢复后自动补入与失效/擦除后移出树）；彻底移除 `EntityTable::updateContainer()`、`getEntityContainer()` 与 `m_entContainer`（不再保留渲染容器副本）；移除 `DmDocumentListener::paintContainerChanged()` 过渡虚方法及 `DmDocument::regenerate()` 里的全表 `updateContainer()`（仅保留增量刷出与重绘通知）；`DmClipboard` 与 `EditPasteCommand` 改直读 `modelSpace()`（后者目标表用 `activeSpace()`）；`GuiDocumentView::zoomAuto()` 与 `test_baseline_runtime.cpp` 改用 $O(1)$ `activeSpace()->getSearchBounds()`；清理 `BlockFileCommands.cpp` 与 `BlocksCreateCommand.cpp` 在事务提交后多余的 `regenerate()`；审计收口全仓 `DmDocument::getEntityTable()`/`getDocumentEntityTable()` 并删除两个过渡方法（保留 `DmBlock::getEntityTable()`），其中修复 `LayerExtension::canRemove()`（改查 `modelSpace()`）、`UIDimStyleListBox::canRemoveDimStyle()`（`forEachEntityTable()` 同查标注与引线）、`UITextStyleListBox::canRemoveTextStyle()`（`forEachEntityTable()` 同查文字/属性/多行文字/块参照属性）、`HostApi.cpp`（精确区分模型空间导入导出 `modelSpace()` 与交互式 `activeSpace()`）及 `DmDocument::specifyModifiedEntity()`（优先经 `ownerTable()` 定位表）；`DmUndoManager` 新增 `verifyViolations()`/`resetVerifyViolations()` 计数器并在 `test_render_incremental.cpp` 引入 `ScopedEnvVar` 联动开启 `YICAD_GS_VERIFY=1` 与 `YICAD_UNDO_VERIFY=1` 校验正向零违规与负向双捕获；新增 `SpatialQueryTest.空间搜索树在移动或无效包围盒恢复后同步getSearchBounds` 与 `HostExtensionsTest.块编辑期间删除图层仍检查模型空间引用`。**顺带修复**：① 去掉 `EntityTable.h`/`DmDocument.h` 的 `DmEntityContainer.h` 后为 18 个直接引用 `DmEntityContainer` 的 `.cpp` 补上直接包含；② `UIDimStyleListBox.cpp` 改为非 const `EntityTable&` + `leader->getDataRef().pStyle`；③ `test_document_listener.cpp` 清理冗余 `DmEntityContainer.h` 并保留 `redrawRequested()` 计数；④ 发现并修复 `LayerExtension::remove()` 直接调用 `QMessageBox::information()` 会阻塞无头 CI 的问题，改为经 `UIDialogRunner::exec()` 运行并在新用例中用 `DialogRecorder` 拦截验证（单测耗时由 34.95s 降至 2.20s 整套）。 | `git grep` 确认零残留 `updateContainer`/`paintContainerChanged`/`getDocumentEntityTable` 及非 `DmBlock` 的 `getEntityTable`；`python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 通过（零错误）；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下 `ctest --test-dir build/Release -C Release --output-on-failure -V` **8/8 全部通过**（`test_math` 0.50s/88、`test_geometry` 2.77s/67、`test_graphics` 0.83s/58、`test_persistence` 1.45s/101、`test_interaction` 复测 2.20s/432、`test_render` 104.95s/73、`test_render_vulkan` 83.06s/62、`shader_toolchain` 2.43s/8）；日志核查除蓄意负向用例（`FallbackWithoutTransactionBulkAndWriteBarrier`、`抽查修订号找得到没有登记的修改`）外零写屏障漏登与零 GS 修订号校验告警。 |
| 阶段 6 | 2026-12-31 | `00f84a0` | 已完成：在 `tests/persistence/test_memento.cpp` 新增 `MementoTest.关键高危场景经文档事务UndoRedo往返`（阵列块参照保留 `rows`/`cols`/`spacing` 与属性、4 类表记录重命名后实体事务 Undo/Redo 不断链、`DmBlock` 元数据隔离实体表、`DmImage` 事务 Undo/Redo 不重读磁盘）；在 `tests/persistence/test_undo_manager.cpp` 新增 `UndoManagerTest.RealDocumentBidirectionalGcStress`（真实 `DmDocument` 下 `maxUndoCount = 5`、规则 A 清 Redo 即时销毁新建实体与块及其子实体、100 轮交替创建/修改/删除/块增删/分支覆盖压测、规则 B FIFO 淘汰清空全部墓碑，验证活对象零误删与 `DmIdManager` 无残余 ID）；新建 `tests/interaction/test_block_edit_undo.cpp` 并登记至 `tests/interaction/CMakeLists.txt`（8 个 `BlockEditUndoFixture` 专项用例，覆盖块内 Undo 边界保护、Discard 回滚图元与新建图层且保留主栈 Redo、无修改及撤回再 Save 零污染主栈、10 步增删改含临时线 `Add+Remove` 抵消压缩为单条原子事务并传递刷新嵌套块参照且主空间 Undo 不重入、3 层嵌套块编辑 `Assembly > Door > Handle` 交叉 Save/Discard 及循环拦截、块编辑期间 `FilterOcdIO` 存盘与 D2 全部 4 种 `StateToken` 场景、跨空间 `TextStyle`/`DimStyle` 依赖刷新及 Undo/Redo、MText 就地编辑 D4 经 `HiddenSet` 隐藏且实际输入内容取消零污染/确认单步 Undo/Redo）；在 `tests/render/test_render_incremental.cpp` 新增 `RenderIncrementalTest.块编辑放弃回滚与保存后撤销重做逐像素一致`（在 GL 与 Vulkan 双后端、`YICAD_GS_VERIFY=1` 与 `YICAD_UNDO_VERIFY=1` 下验证 `blocks.dxf` 块内增删改后 Discard 逐像素一致、Save 压缩与整图重建逐像素一致、模型空间 Undo/Redo 走增量更新 `regen == 0` 且逐像素一致）。**验证期间修正 4 处测试夹具问题**：① `test_memento.cpp` 改用有效 `otherTs`/`otherDs` 切换（避免 `DmText::update()` 解引用空样式）；② `test_undo_manager.cpp` 记录 `initialBlockCount`（计入 `DmDimensionStyleTable` 默认创建的 19 个内置箭头块）；③ `test_block_edit_undo.cpp` 用例 5 改为在深度 3 临时插入 `DM::NoUpdate` 的循环参照拦截测试后移除（避免 `DmBlockReference::update()` 递归栈溢出与循环跳过刷新）；④ `test_block_edit_undo.cpp` 用例 8 在 `pumpEvents()` 末尾派发 `QEvent::DeferredDelete` 并断言旧 `MTextEditWidget` 已销毁。安装版 `build/Release/bin/YiCAD.exe` 与 `resources/shaders/` 已就绪，待人工执行第 7.3 节界面走查。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 通过（零错误）；`YICAD_GS_VERIFY=1`、`YICAD_UNDO_VERIFY=1`、`QT_FORCE_STDERR_LOGGING=1` 下 `ctest --test-dir build/Release -C Release --output-on-failure -V` **8/8 全部通过**（198.49s：`test_math` 0.41s/88、`test_geometry` 0.83s/67、`test_graphics` 0.78s/58、`test_persistence` 1.39s/103、`test_interaction` 2.27s/442（440 通过、2 跳过）、`test_render` 106.03s/77（74 通过、3 跳过）、`test_render_vulkan` 84.50s/66（63 通过、3 跳过）、`shader_toolchain` 2.24s/8）；日志核查除蓄意负向用例（`FallbackWithoutTransactionBulkAndWriteBarrier`、`抽查修订号找得到没有登记的修改`）外零写屏障漏登与零 GS 修订号校验告警。 |
| 人工验收 | 2027-01-01 | 本提交 | 已完成第 7.3 节安装版 `build/Release/bin/YiCAD.exe` 人工走查，全部通过。此前 `f67217b` 已修复走查发现的插入块预览为空与复制嵌套块参照无效；本提交修复多行文字拉框光标与编辑态箭头光标、双击未选中多行文字透传进入就地编辑、段落拆分/合并双重释放、单击无拖动删换行后撤销崩溃、选区边界越界及 `Delete` 可撤销化，并在 `tests/interaction/test_text_extension.cpp` 补充回归测试。 | `python tools/check_layering.py` 通过；`cmake --build --preset Release` 与 `cmake --install build/Release --config Release` 通过；`YICAD_UNDO_VERIFY=1` 下 `test_interaction` 通过；全量 `ctest --test-dir build/Release -C Release --output-on-failure` **8/8 全部通过**（204.24s）。 |
