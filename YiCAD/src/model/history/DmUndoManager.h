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

/// @file DmUndoManager.h
/// @brief 纯 C++ 数据库级 Undo/Redo 引擎（支持作用域隔离、任意嵌套事务、StateToken 与双向 GC）

#ifndef DMUNDOMANAGER_H
#define DMUNDOMANAGER_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "DmDependencyPropagator.h"
#include "DmObjectId.h"
#include "DmUndoOp.h"

class DmObject;
class DmPen;
class IDmObjectTable;

/// @brief 事务保存点（供插件导入等需要回滚到某一历史节点的场景使用）
struct DmUndoSavepoint
{
    std::size_t scopeDepth = 0;   ///< 保存点所在作用域深度（1 为根作用域）
    std::size_t undoDepth = 0;    ///< 保存点所在作用域的 undo 栈深度
    std::uint64_t token = 0;      ///< 保存点对应的状态令牌（0 表示无效）

    /// @brief 是否有效
    bool valid() const { return token != 0; }
};

/// @brief DmUndoManager 外部回调钩子（保持与 DmDocument 解耦，便于单测使用轻量桩）
struct DmUndoCallbacks
{
    std::function<void(DmPen&)> swapActivePen;                           ///< 与文档当前画笔原位交换
    std::function<void(std::vector<VariableSwapEntry>&)> swapVariables;  ///< 与文档变量字典原位交换
    std::function<void(DmDependencyDirty)> propagateDependencies;        ///< 传播样式与块依赖刷新
    std::function<void()> flushChanges;                                  ///< 刷出累积的变更集
    std::function<void()> historyChanged;                                ///< 历史栈或事务状态变化通知
};

/// @brief 单条已提交事务记录
struct DmTransactionRecord
{
    std::string name;                  ///< 事务名称（UI 显示用）
    std::vector<DmUndoOp> ops;         ///< 事务内的原子操作列表
    std::uint64_t beforeToken = 0;     ///< 执行前状态令牌
    std::uint64_t afterToken = 0;      ///< 执行后状态令牌
    std::size_t approxBytes = 0;       ///< 估算内存占用（字节）
};

/// @brief 纯 C++ Undo/Redo 核心管理器（零 QObject / Qt 信号）
/// @details 采用纯内存 Memento 原位对称交换、任意深度嵌套事务、作用域式块编辑会话、
///          StateToken 精确脏标记以及双向生命周期垃圾回收（默认无限上限，可按步数/字节配置）。
class DmUndoManager
{
public:
    /// @brief 构造 Undo 管理器
    /// @param callbacks 外部回调集合
    explicit DmUndoManager(DmUndoCallbacks callbacks = {});

    /// @brief 析构函数：仅释放历史栈与备忘录，绝不调用 destroyObject()
    ~DmUndoManager();

    DmUndoManager(const DmUndoManager&) = delete;
    DmUndoManager& operator=(const DmUndoManager&) = delete;

    /// @brief 设置/替换外部回调钩子
    void setCallbacks(DmUndoCallbacks callbacks);

    // ---- 事务控制（支持任意深度嵌套） ----

    /// @brief 开启一层事务
    /// @param name 事务名称
    /// @return 是否成功开启
    bool beginTransaction(std::string name);

    /// @brief 提交当前最内层事务（内层合并到外层；最外层压缩入栈）
    /// @return 是否成功提交
    bool commitTransaction();

    /// @brief 回滚当前最内层事务（逆序还原并销毁本层新建对象）
    /// @return 是否成功回滚
    bool rollbackTransaction();

    /// @brief 是否存在未提交的活动事务
    bool hasActiveTransaction() const { return !m_txStack.empty(); }

    /// @brief 当前事务嵌套深度（0 表示无活动事务）
    std::size_t transactionDepth() const { return m_txStack.size(); }

    // ---- 7 类原子操作记录 ----

    /// @brief 记录新增对象（对象须已加入表且未标记删除）
    void recordAdd(IDmObjectTable* table, DmObject* obj);

    /// @brief 记录删除对象（立即执行逻辑删除并登记撤销记录）
    void recordRemove(IDmObjectTable* table, DmObject* obj);

    /// @brief 记录即将修改的对象（同事务自动去重，仅首次捕获 Memento）
    void recordModify(IDmObjectTable* table, DmObject* obj);

    /// @brief 通过 obj->ownerTable() 自动定位所属表并记录修改
    void recordModify(DmObject* obj);

    /// @brief 记录符号表激活项切换（立即切换并保存旧值）
    void recordActivate(IDmObjectTable* table, DmObject* newActive);

    /// @brief 记录文档当前画笔切换（经回调原位交换并保存旧值）
    void recordActivePen(DmPen newPen);

    /// @brief 记录文档变量批量变更（经回调原位交换并保存旧值）
    void recordVariables(std::vector<VariableSwapEntry> entries);

    /// @brief 记录自定义局部增量操作（Partial Undo）
    /// @param step 增量操作对象
    /// @param executeRedo 是否在记录前立即调用 step->redo()
    void recordCustomStep(std::unique_ptr<IDmUndoStep> step, bool executeRedo = false);

    // ---- 撤销 / 重做与状态查询 ----

    /// @brief 撤销当前作用域最新的一条事务（严守作用域边界）
    bool undo();

    /// @brief 重做当前作用域最近撤销的一条事务
    bool redo();

    /// @brief 当前作用域是否可撤销
    bool canUndo() const;

    /// @brief 当前作用域是否可重做
    bool canRedo() const;

    /// @brief 获取当前可撤销事务名称（不可撤销时返回空字符串）
    std::string undoName() const;

    /// @brief 获取当前可重做事务名称（不可重做时返回空字符串）
    std::string redoName() const;

    /// @brief 一次取得撤销/重做可用状态与名称
    void getCmdData(bool& hasUndo, std::string& undoNameOut, bool& hasRedo, std::string& redoNameOut) const;

    /// @brief 当前作用域撤销栈条数
    std::size_t undoCount() const;

    /// @brief 当前作用域重做栈条数
    std::size_t redoCount() const;

    /// @brief 所有作用域估算总内存占用（字节）
    std::size_t approxMemoryBytes() const;

    // ---- 作用域式会话（块编辑 / 嵌套块编辑） ----

    /// @brief 进入子作用域（有未提交事务时拒绝）
    /// @param name 作用域名称
    /// @param targetBlockId 目标块 ID（可为空）
    bool beginScope(std::string name, DmObjectId targetBlockId = DmObjectId());

    /// @brief 提交并退出当前子作用域（压缩为父作用域单条原子事务，执行 D2 保存点转移）
    /// @param squashedName 压缩后事务名（为空时使用子作用域名称）
    bool commitScope(std::string squashedName = {});

    /// @brief 放弃并退出当前子作用域（逆序回滚全部修改并销毁临时对象，零污染父栈）
    bool discardScope();

    /// @brief 在保持子作用域打开的前提下将已有净变更压缩提交到父作用域（BSAVE 语义）
    /// @param squashedName 压缩后事务名（为空时使用子作用域名称）
    bool checkpointScope(std::string squashedName = {});

    /// @brief 当前作用域栈深度（1 表示根作用域）
    std::size_t scopeDepth() const { return m_scopes.size(); }

    /// @brief 是否处于子作用域（如块编辑会话）中
    bool inChildScope() const { return m_scopes.size() > 1; }

    /// @brief 当前作用域关联的目标块 ID（根作用域返回空 ID）
    DmObjectId activeScopeBlockId() const;

    /// @brief 当前作用域自进入以来是否有净变更
    bool hasActiveScopeChanges() const;

    // ---- StateToken 精确脏检测与保存点 ----

    /// @brief 当前状态相对保存点是否已修改
    bool isModified() const;

    /// @brief 将当前状态标记为已保存
    void markSaved();

    /// @brief 获取当前作用域的状态令牌
    std::uint64_t currentToken() const;

    /// @brief 获取已保存的状态令牌
    std::uint64_t savedToken() const { return m_savedToken; }

    /// @brief 创建保存点（有活动事务时返回无效保存点）
    DmUndoSavepoint createSavepoint() const;

    /// @brief 回滚并丢弃保存点之后的全部已提交事务
    bool rollbackTo(const DmUndoSavepoint& savepoint);

    // ---- 历史上限与批量/重置 ----

    /// @brief 设置根作用域最大撤销步数（0 表示无限，默认 0）
    void setMaxUndoCount(std::size_t maxCount);
    std::size_t maxUndoCount() const { return m_maxUndoCount; }

    /// @brief 设置根作用域最大内存占用字节数（0 表示无限，默认 0）
    void setMaxMemoryBytes(std::size_t maxBytes);
    std::size_t maxMemoryBytes() const { return m_maxMemoryBytes; }

    /// @brief 开始批量改动（如读盘），期间不记录 Undo（可嵌套）
    void beginBulk();

    /// @brief 结束批量改动
    void endBulk();

    /// @brief 是否处于批量改动期间
    bool inBulk() const { return m_bulkDepth > 0; }

    /// @brief 是否正在回放撤销/重做/回滚操作
    bool isReplaying() const { return m_isReplaying; }

    /// @brief 清空所有历史与事务但不销毁任何文档对象（如读新文件前重置）
    void resetWithoutDestroy();

    // ---- 调试期写屏障开关（YICAD_UNDO_VERIFY=1 / YICAD_UNDO_STRICT=1） ----

    /// @brief 检查对象是否已登记在当前活动事务的初始状态集中
    bool isObjectRecordedInActiveTransaction(const DmObject* obj) const;

    /// @brief 校验对象变更前是否已正确登记到活动事务
    /// @return 未开启校验、处于 bulk/replay/无事务/无所属表或已登记时返回 true；漏登时打印警告并返回 false
    bool verifyObjectRecorded(const DmObject* obj) const;

    /// @brief 显式覆盖 YICAD_UNDO_VERIFY 开关（std::nullopt 恢复读环境变量）
    void setVerifyOverride(std::optional<bool> enabled) { m_verifyOverride = enabled; }
    bool isVerifyEnabled() const;

    /// @brief YICAD_UNDO_VERIFY=1 时检测到的"未登记到活动事务的对象修改"累计次数
    std::uint64_t verifyViolations() const { return m_verifyViolations; }

    /// @brief 清零写屏障违规计数
    void resetVerifyViolations() { m_verifyViolations = 0; }

    /// @brief 显式覆盖 YICAD_UNDO_STRICT 开关（std::nullopt 恢复读环境变量）
    void setStrictOverride(std::optional<bool> enabled) { m_strictOverride = enabled; }
    bool isStrictEnabled() const;

private:
    struct ActiveTransaction
    {
        std::string name;
        std::vector<DmUndoOp> ops;
        std::unordered_set<DmObject*> capturedBefore;
        std::vector<std::pair<IDmObjectTable*, DmObject*>> modifiedObjects;
        std::unordered_set<DmObject*> modifiedSet;
    };

    struct UndoScope
    {
        std::string name;
        DmObjectId targetBlockId;
        std::deque<std::unique_ptr<DmTransactionRecord>> undoStack;
        std::deque<std::unique_ptr<DmTransactionRecord>> redoStack;
        std::uint64_t entryToken = 0;
        std::uint64_t currentToken = 0;
        std::size_t totalBytes = 0;
    };

    UndoScope& activeScope() { return *m_scopes.back(); }
    const UndoScope& activeScope() const { return *m_scopes.back(); }

    void handleMissingTransaction(const char* opName) const;
    void applyModifiedObjects(const ActiveTransaction& tx);
    void mergeInto(ActiveTransaction& parent, ActiveTransaction& child);

    /// @brief 压缩操作列表：去重 Modify/Activate/ActivePen，并在无 CustomStep 时抵消 New+Del
    /// @param ops 待压缩的操作列表
    /// @param destroyedOut 输出：因 New+Del 抵消而被立即销毁的对象指针（供从脏集剔除）
    void compactOps(std::vector<DmUndoOp>& ops, std::unordered_set<const void*>& destroyedOut);

    void replayOpsForward(std::vector<DmUndoOp>& ops);
    void replayOpsReverse(std::vector<DmUndoOp>& ops);

    void clearRedoStack(UndoScope& scope);
    void destroyErasedAddedOpsReverse(
        const std::vector<DmUndoOp>& ops,
        std::unordered_set<DmObject*>& destroyedSet,
        std::unordered_set<const void*>& destroyedPtrs);
    void enforceLimits();

    static void collectDirtyFromOps(const std::vector<DmUndoOp>& ops, DmDependencyDirty& dirty);
    static void excludeDestroyedFromDirty(DmDependencyDirty& dirty, const std::unordered_set<const void*>& destroyedPtrs);
    static std::size_t estimateRecordBytes(const std::vector<DmUndoOp>& ops);

    void finalizeChange(DmDependencyDirty dirty, bool notifyHistory);
    bool squashActiveChildScope(std::string squashedName, bool popScope);

private:
    DmUndoCallbacks m_callbacks;
    std::vector<std::unique_ptr<UndoScope>> m_scopes;
    std::vector<std::unique_ptr<ActiveTransaction>> m_txStack;

    std::uint64_t m_nextToken = 1;
    std::uint64_t m_savedToken = 1;
    std::size_t m_maxUndoCount = 0;    ///< 默认 0 = 无限（D3）
    std::size_t m_maxMemoryBytes = 0;  ///< 默认 0 = 无限（D3）
    int m_bulkDepth = 0;
    bool m_isReplaying = false;

    bool m_envVerify = false;
    bool m_envStrict = false;
    std::optional<bool> m_verifyOverride;
    std::optional<bool> m_strictOverride;
    mutable std::uint64_t m_verifyViolations = 0;
};

#endif // DMUNDOMANAGER_H
