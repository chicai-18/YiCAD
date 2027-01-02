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

/// @file DmUndoManager.cpp
/// @brief 纯 C++ 数据库级 Undo/Redo 引擎实现

#include "DmUndoManager.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <type_traits>
#include <unordered_map>

#include "DmBlock.h"
#include "DmDimensionStyle.h"
#include "DmObject.h"
#include "DmTextStyle.h"
#include "TableBase.h"
#include "YiCadLog.h"

namespace
{
/// @brief 作用域布尔守卫，确保异常退出时恢复标志位
class ScopedBool
{
public:
    explicit ScopedBool(bool& flag)
        : m_flag(flag)
        , m_prev(flag)
    {
        m_flag = true;
    }

    ~ScopedBool()
    {
        m_flag = m_prev;
    }

    ScopedBool(const ScopedBool&) = delete;
    ScopedBool& operator=(const ScopedBool&) = delete;

private:
    bool& m_flag;
    bool m_prev;
};

/// @brief 读取环境变量整数开关（非零视为 true）
bool envFlagEnabled(const char* name)
{
#ifdef _MSC_VER
    char* buffer = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&buffer, &length, name) != 0 || !buffer)
    {
        return false;
    }
    const bool enabled = (buffer[0] != '\0' && std::atoi(buffer) != 0);
    std::free(buffer);
    return enabled;
#else
    const char* value = std::getenv(name);
    if (!value || *value == '\0')
    {
        return false;
    }
    return std::atoi(value) != 0;
#endif
}

/// @brief 从集合中剔除已被销毁的对象指针，防止传播依赖时解引用悬空指针
template <typename PtrT>
void eraseDestroyed(std::unordered_set<PtrT*>& set, const std::unordered_set<const void*>& destroyedPtrs)
{
    for (auto it = set.begin(); it != set.end(); )
    {
        if (destroyedPtrs.count(*it) > 0)
        {
            it = set.erase(it);
        }
        else
        {
            ++it;
        }
    }
}
}  // namespace

DmUndoManager::DmUndoManager(DmUndoCallbacks callbacks)
    : m_callbacks(std::move(callbacks))
    , m_envVerify(envFlagEnabled("YICAD_UNDO_VERIFY"))
    , m_envStrict(envFlagEnabled("YICAD_UNDO_STRICT"))
{
    auto root = std::make_unique<UndoScope>();
    root->name = "Root";
    root->entryToken = m_nextToken;
    root->currentToken = m_nextToken;
    m_savedToken = m_nextToken;
    ++m_nextToken;
    m_scopes.push_back(std::move(root));
}

DmUndoManager::~DmUndoManager()
{
    // 析构时仅释放栈与 Memento，绝不调用 destroyObject()：文档对象由 ~DmDocument() 按依赖序销毁
    m_txStack.clear();
    m_scopes.clear();
}

void DmUndoManager::setCallbacks(DmUndoCallbacks callbacks)
{
    m_callbacks = std::move(callbacks);
}

bool DmUndoManager::beginTransaction(std::string name)
{
    if (m_bulkDepth > 0 || m_isReplaying)
    {
        return false;
    }
    auto tx = std::make_unique<ActiveTransaction>();
    tx->name = std::move(name);
    m_txStack.push_back(std::move(tx));
    return true;
}

bool DmUndoManager::commitTransaction()
{
    if (m_txStack.empty())
    {
        return false;
    }

    std::unique_ptr<ActiveTransaction> tx = std::move(m_txStack.back());
    m_txStack.pop_back();

    // 先对本事务修改过的活对象执行 update() / 空间树同步 / 变更登记
    applyModifiedObjects(*tx);

    // 嵌套内层事务：合并进外层事务
    if (!m_txStack.empty())
    {
        mergeInto(*m_txStack.back(), *tx);
        return true;
    }

    // 最外层事务：压缩、抵消临时对象
    std::unordered_set<const void*> destroyedPtrs;
    compactOps(tx->ops, destroyedPtrs);

    if (tx->ops.empty())
    {
        // 空事务不入栈、不清 Redo、不推进状态令牌
        if (m_callbacks.flushChanges)
        {
            m_callbacks.flushChanges();
        }
        return true;
    }

    UndoScope& scope = activeScope();
    auto record = std::make_unique<DmTransactionRecord>();
    record->name = std::move(tx->name);
    record->ops = std::move(tx->ops);
    record->beforeToken = scope.currentToken;
    record->afterToken = m_nextToken++;
    record->approxBytes = estimateRecordBytes(record->ops);

    DmDependencyDirty dirty;
    collectDirtyFromOps(record->ops, dirty);
    excludeDestroyedFromDirty(dirty, destroyedPtrs);

    scope.currentToken = record->afterToken;
    scope.totalBytes += record->approxBytes;
    scope.undoStack.push_back(std::move(record));

    clearRedoStack(scope);
    enforceLimits();

    finalizeChange(std::move(dirty), true);
    return true;
}

bool DmUndoManager::rollbackTransaction()
{
    if (m_txStack.empty())
    {
        return false;
    }

    std::unique_ptr<ActiveTransaction> tx = std::move(m_txStack.back());
    m_txStack.pop_back();

    if (tx->ops.empty())
    {
        return true;
    }

    DmDependencyDirty dirty;
    collectDirtyFromOps(tx->ops, dirty);

    std::unordered_set<DmObject*> destroyedSet;
    std::unordered_set<const void*> destroyedPtrs;
    {
        ScopedBool replayGuard(m_isReplaying);
        replayOpsReverse(tx->ops);
        // 规则 A：逆序销毁本事务新增且回滚后处于已删除状态的对象
        destroyErasedAddedOpsReverse(tx->ops, destroyedSet, destroyedPtrs);
    }

    excludeDestroyedFromDirty(dirty, destroyedPtrs);
    finalizeChange(std::move(dirty), !m_txStack.empty() ? false : true);
    return true;
}

void DmUndoManager::recordAdd(IDmObjectTable* table, DmObject* obj)
{
    if (!table || !obj)
    {
        return;
    }
    if (m_bulkDepth > 0 || m_isReplaying)
    {
        return;
    }
    if (m_txStack.empty())
    {
        handleMissingTransaction("recordAdd");
        return;
    }
    ActiveTransaction& tx = *m_txStack.back();
    tx.capturedBefore.insert(obj);
    tx.ops.push_back(AddObjectOp{table, obj});
}

void DmUndoManager::recordRemove(IDmObjectTable* table, DmObject* obj)
{
    if (!table || !obj || obj->isErased())
    {
        return;
    }
    {
        // 标记删除时会连带 touch/bumpRevision，临时置回放标志避免写屏障误报
        ScopedBool replayGuard(m_isReplaying);
        table->setObjectErased(obj, true);
    }
    if (m_bulkDepth > 0 || m_isReplaying)
    {
        return;
    }
    if (m_txStack.empty())
    {
        handleMissingTransaction("recordRemove");
        return;
    }
    m_txStack.back()->ops.push_back(RemoveObjectOp{table, obj});
}

void DmUndoManager::recordModify(IDmObjectTable* table, DmObject* obj)
{
    if (!table || !obj)
    {
        return;
    }
    if (m_bulkDepth > 0 || m_isReplaying)
    {
        return;
    }
    if (m_txStack.empty())
    {
        handleMissingTransaction("recordModify");
        return;
    }
    ActiveTransaction& tx = *m_txStack.back();
    if (tx.capturedBefore.insert(obj).second)
    {
        tx.ops.push_back(ModifyObjectOp{table, obj, obj->captureMemento()});
    }
    if (tx.modifiedSet.insert(obj).second)
    {
        tx.modifiedObjects.emplace_back(table, obj);
    }
}

void DmUndoManager::recordModify(DmObject* obj)
{
    if (!obj)
    {
        return;
    }
    recordModify(obj->ownerTable(), obj);
}

void DmUndoManager::recordActivate(IDmObjectTable* table, DmObject* newActive)
{
    if (!table)
    {
        return;
    }
    DmObject* prev = table->getActiveObject();
    table->setActiveObjectDirect(newActive);
    if (m_bulkDepth > 0 || m_isReplaying || prev == newActive)
    {
        return;
    }
    if (m_txStack.empty())
    {
        handleMissingTransaction("recordActivate");
        return;
    }
    m_txStack.back()->ops.push_back(ActivateObjectOp{table, prev});
}

void DmUndoManager::recordActivePen(DmPen newPen)
{
    if (!m_callbacks.swapActivePen)
    {
        return;
    }
    DmPen swapped = std::move(newPen);
    m_callbacks.swapActivePen(swapped);
    if (m_bulkDepth > 0 || m_isReplaying)
    {
        return;
    }
    if (m_txStack.empty())
    {
        handleMissingTransaction("recordActivePen");
        return;
    }
    m_txStack.back()->ops.push_back(ActivePenOp{std::move(swapped)});
}

void DmUndoManager::recordVariables(std::vector<VariableSwapEntry> entries)
{
    if (entries.empty() || !m_callbacks.swapVariables)
    {
        return;
    }
    m_callbacks.swapVariables(entries);
    if (m_bulkDepth > 0 || m_isReplaying)
    {
        return;
    }
    if (m_txStack.empty())
    {
        handleMissingTransaction("recordVariables");
        return;
    }
    m_txStack.back()->ops.push_back(DocVariablesOp{std::move(entries)});
}

void DmUndoManager::recordCustomStep(std::unique_ptr<IDmUndoStep> step, bool executeRedo)
{
    if (!step)
    {
        return;
    }
    if (executeRedo)
    {
        ScopedBool replayGuard(m_isReplaying);
        step->redo();
    }
    if (m_bulkDepth > 0 || m_isReplaying)
    {
        return;
    }
    if (m_txStack.empty())
    {
        handleMissingTransaction("recordCustomStep");
        return;
    }
    m_txStack.back()->ops.push_back(CustomStepOp{std::move(step)});
}

bool DmUndoManager::undo()
{
    if (!m_txStack.empty())
    {
        return false;
    }
    UndoScope& scope = activeScope();
    if (scope.undoStack.empty())
    {
        return false;
    }

    std::unique_ptr<DmTransactionRecord> record = std::move(scope.undoStack.back());
    scope.undoStack.pop_back();

    DmDependencyDirty dirty;
    collectDirtyFromOps(record->ops, dirty);

    {
        ScopedBool replayGuard(m_isReplaying);
        replayOpsReverse(record->ops);
    }

    scope.currentToken = record->beforeToken;
    // push_back 保证 redoStack.front() 为最新提交/最早撤销，redoStack.back() 为下一个要重做的记录
    scope.redoStack.push_back(std::move(record));

    finalizeChange(std::move(dirty), true);
    return true;
}

bool DmUndoManager::redo()
{
    if (!m_txStack.empty())
    {
        return false;
    }
    UndoScope& scope = activeScope();
    if (scope.redoStack.empty())
    {
        return false;
    }

    std::unique_ptr<DmTransactionRecord> record = std::move(scope.redoStack.back());
    scope.redoStack.pop_back();

    DmDependencyDirty dirty;
    collectDirtyFromOps(record->ops, dirty);

    {
        ScopedBool replayGuard(m_isReplaying);
        replayOpsForward(record->ops);
    }

    scope.currentToken = record->afterToken;
    scope.undoStack.push_back(std::move(record));

    finalizeChange(std::move(dirty), true);
    return true;
}

bool DmUndoManager::canUndo() const
{
    return m_txStack.empty() && !activeScope().undoStack.empty();
}

bool DmUndoManager::canRedo() const
{
    return m_txStack.empty() && !activeScope().redoStack.empty();
}

std::string DmUndoManager::undoName() const
{
    const UndoScope& scope = activeScope();
    return scope.undoStack.empty() ? std::string() : scope.undoStack.back()->name;
}

std::string DmUndoManager::redoName() const
{
    const UndoScope& scope = activeScope();
    return scope.redoStack.empty() ? std::string() : scope.redoStack.back()->name;
}

void DmUndoManager::getCmdData(bool& hasUndo, std::string& undoNameOut, bool& hasRedo, std::string& redoNameOut) const
{
    const UndoScope& scope = activeScope();
    hasUndo = m_txStack.empty() && !scope.undoStack.empty();
    undoNameOut = hasUndo ? scope.undoStack.back()->name : std::string();
    hasRedo = m_txStack.empty() && !scope.redoStack.empty();
    redoNameOut = hasRedo ? scope.redoStack.back()->name : std::string();
}

std::size_t DmUndoManager::undoCount() const
{
    return activeScope().undoStack.size();
}

std::size_t DmUndoManager::redoCount() const
{
    return activeScope().redoStack.size();
}

std::size_t DmUndoManager::approxMemoryBytes() const
{
    std::size_t total = 0;
    for (const auto& scope : m_scopes)
    {
        total += scope->totalBytes;
    }
    return total;
}

bool DmUndoManager::beginScope(std::string name, DmObjectId targetBlockId)
{
    if (!m_txStack.empty())
    {
        return false;
    }
    const std::uint64_t token = activeScope().currentToken;
    auto child = std::make_unique<UndoScope>();
    child->name = std::move(name);
    child->targetBlockId = std::move(targetBlockId);
    child->entryToken = token;
    child->currentToken = token;
    m_scopes.push_back(std::move(child));
    if (m_callbacks.historyChanged)
    {
        m_callbacks.historyChanged();
    }
    return true;
}

bool DmUndoManager::commitScope(std::string squashedName)
{
    return squashActiveChildScope(std::move(squashedName), true);
}

bool DmUndoManager::checkpointScope(std::string squashedName)
{
    return squashActiveChildScope(std::move(squashedName), false);
}

bool DmUndoManager::squashActiveChildScope(std::string squashedName, bool popScope)
{
    if (m_scopes.size() <= 1 || !m_txStack.empty())
    {
        return false;
    }

    UndoScope& child = *m_scopes.back();
    UndoScope& parent = *m_scopes[m_scopes.size() - 2];

    const std::uint64_t childCurrentToken = child.currentToken;
    const std::string effectiveName = squashedName.empty() ? child.name : std::move(squashedName);

    // 先清理子作用域 Redo 栈（规则 A）
    clearRedoStack(child);

    // 按时间正序汇总子作用域全部操作
    std::vector<DmUndoOp> squashedOps;
    for (auto& rec : child.undoStack)
    {
        for (auto& op : rec->ops)
        {
            squashedOps.push_back(std::move(op));
        }
    }
    child.undoStack.clear();
    child.totalBytes = 0;

    std::unordered_set<const void*> destroyedPtrs;
    compactOps(squashedOps, destroyedPtrs);

    DmDependencyDirty dirty;
    if (!squashedOps.empty())
    {
        auto squashed = std::make_unique<DmTransactionRecord>();
        squashed->name = effectiveName;
        squashed->ops = std::move(squashedOps);
        squashed->beforeToken = parent.currentToken;
        squashed->afterToken = m_nextToken++;
        squashed->approxBytes = estimateRecordBytes(squashed->ops);

        collectDirtyFromOps(squashed->ops, dirty);
        excludeDestroyedFromDirty(dirty, destroyedPtrs);

        // D2 跨作用域保存点转移：若在子作用域当前态执行过保存，则把保存点同步转移到压缩后的父事务令牌
        if (m_savedToken == childCurrentToken)
        {
            m_savedToken = squashed->afterToken;
        }

        parent.currentToken = squashed->afterToken;
        parent.totalBytes += squashed->approxBytes;
        parent.undoStack.push_back(std::move(squashed));
        clearRedoStack(parent);
    }
    else
    {
        // 无净变更：若保存点停在子作用域当前态，也同步转移回父作用域当前令牌
        if (m_savedToken == childCurrentToken)
        {
            m_savedToken = parent.currentToken;
        }
    }

    if (popScope)
    {
        m_scopes.pop_back();
        enforceLimits();
    }
    else
    {
        child.entryToken = parent.currentToken;
        child.currentToken = parent.currentToken;
    }

    finalizeChange(std::move(dirty), true);
    return true;
}

bool DmUndoManager::discardScope()
{
    if (m_scopes.size() <= 1 || !m_txStack.empty())
    {
        return false;
    }

    std::unique_ptr<UndoScope> child = std::move(m_scopes.back());
    m_scopes.pop_back();

    // 先清理子作用域 Redo 栈（规则 A）
    clearRedoStack(*child);

    DmDependencyDirty dirty;
    std::unordered_set<DmObject*> destroyedSet;
    std::unordered_set<const void*> destroyedPtrs;
    {
        ScopedBool replayGuard(m_isReplaying);
        // 逆序回滚子作用域所有已提交记录
        for (auto it = child->undoStack.rbegin(); it != child->undoStack.rend(); ++it)
        {
            collectDirtyFromOps((*it)->ops, dirty);
            replayOpsReverse((*it)->ops);
        }
        // 规则 A：按从最新到最旧、每条记录从尾到头销毁新建且已擦除的对象
        for (auto it = child->undoStack.rbegin(); it != child->undoStack.rend(); ++it)
        {
            destroyErasedAddedOpsReverse((*it)->ops, destroyedSet, destroyedPtrs);
        }
    }
    child->undoStack.clear();
    child->totalBytes = 0;

    excludeDestroyedFromDirty(dirty, destroyedPtrs);
    // D2：绝不修改 m_savedToken！若曾在子作用域保存过，回父作用域后 token 不相等自然判脏
    finalizeChange(std::move(dirty), true);
    return true;
}

DmObjectId DmUndoManager::activeScopeBlockId() const
{
    return activeScope().targetBlockId;
}

bool DmUndoManager::hasActiveScopeChanges() const
{
    const UndoScope& scope = activeScope();
    return scope.currentToken != scope.entryToken;
}

bool DmUndoManager::isModified() const
{
    return activeScope().currentToken != m_savedToken;
}

void DmUndoManager::markSaved()
{
    m_savedToken = activeScope().currentToken;
}

std::uint64_t DmUndoManager::currentToken() const
{
    return activeScope().currentToken;
}

DmUndoSavepoint DmUndoManager::createSavepoint() const
{
    if (!m_txStack.empty())
    {
        return {};
    }
    DmUndoSavepoint sp;
    sp.scopeDepth = m_scopes.size();
    sp.undoDepth = activeScope().undoStack.size();
    sp.token = activeScope().currentToken;
    return sp;
}

bool DmUndoManager::rollbackTo(const DmUndoSavepoint& savepoint)
{
    if (!savepoint.valid() || !m_txStack.empty())
    {
        return false;
    }
    if (savepoint.scopeDepth != m_scopes.size())
    {
        return false;
    }

    UndoScope& scope = activeScope();
    if (savepoint.undoDepth > scope.undoStack.size())
    {
        return false;
    }

    const std::uint64_t expectedToken = (savepoint.undoDepth == 0)
        ? scope.entryToken
        : scope.undoStack[savepoint.undoDepth - 1]->afterToken;
    if (expectedToken != savepoint.token)
    {
        return false;
    }

    if (savepoint.undoDepth == scope.undoStack.size())
    {
        return true;
    }

    std::vector<std::unique_ptr<DmTransactionRecord>> popped;
    popped.reserve(scope.undoStack.size() - savepoint.undoDepth);
    while (scope.undoStack.size() > savepoint.undoDepth)
    {
        auto rec = std::move(scope.undoStack.back());
        scope.undoStack.pop_back();
        if (scope.totalBytes >= rec->approxBytes)
        {
            scope.totalBytes -= rec->approxBytes;
        }
        else
        {
            scope.totalBytes = 0;
        }
        popped.push_back(std::move(rec));
    }

    // popped 本身已按从最新到最旧排列
    DmDependencyDirty dirty;
    std::unordered_set<DmObject*> destroyedSet;
    std::unordered_set<const void*> destroyedPtrs;
    {
        ScopedBool replayGuard(m_isReplaying);
        for (auto& rec : popped)
        {
            collectDirtyFromOps(rec->ops, dirty);
            replayOpsReverse(rec->ops);
        }
        for (auto& rec : popped)
        {
            destroyErasedAddedOpsReverse(rec->ops, destroyedSet, destroyedPtrs);
        }
    }

    scope.currentToken = savepoint.token;
    clearRedoStack(scope);
    excludeDestroyedFromDirty(dirty, destroyedPtrs);
    finalizeChange(std::move(dirty), true);
    return true;
}

void DmUndoManager::setMaxUndoCount(std::size_t maxCount)
{
    m_maxUndoCount = maxCount;
    enforceLimits();
}

void DmUndoManager::setMaxMemoryBytes(std::size_t maxBytes)
{
    m_maxMemoryBytes = maxBytes;
    enforceLimits();
}

void DmUndoManager::beginBulk()
{
    ++m_bulkDepth;
}

void DmUndoManager::endBulk()
{
    if (m_bulkDepth > 0)
    {
        --m_bulkDepth;
    }
}

void DmUndoManager::resetWithoutDestroy()
{
    m_txStack.clear();
    m_scopes.clear();
    m_bulkDepth = 0;
    m_isReplaying = false;
    m_verifyViolations = 0;

    auto root = std::make_unique<UndoScope>();
    root->name = "Root";
    root->entryToken = m_nextToken;
    root->currentToken = m_nextToken;
    m_savedToken = m_nextToken;
    ++m_nextToken;
    m_scopes.push_back(std::move(root));

    if (m_callbacks.historyChanged)
    {
        m_callbacks.historyChanged();
    }
}

bool DmUndoManager::isObjectRecordedInActiveTransaction(const DmObject* obj) const
{
    if (!obj || m_txStack.empty())
    {
        return false;
    }
    return m_txStack.back()->capturedBefore.count(const_cast<DmObject*>(obj)) > 0;
}

bool DmUndoManager::verifyObjectRecorded(const DmObject* obj) const
{
    if (!obj || !isVerifyEnabled() || m_bulkDepth > 0 || m_isReplaying)
    {
        return true;
    }
    if (m_txStack.empty() || !obj->ownerTable())
    {
        return true;
    }
    // 尚未加入块表的临时块定义内部用 add_direct 填充图元（如创建/导入块），跳过写屏障校验
    if (const DmBlock* ownerBlk = obj->ownerTable()->ownerBlock())
    {
        if (!ownerBlk->ownerTable())
        {
            return true;
        }
    }
    if (isObjectRecordedInActiveTransaction(obj))
    {
        return true;
    }
    ++m_verifyViolations;
    YICAD_LOG(yicad::log::model(), yicad::LogLevel::Warning)
        << "写屏障检测到未登记到活动事务的对象修改: class="
        << obj->getTypeId().getName()
        << ", id=" << obj->getId().handle().toHexString();
    return false;
}

bool DmUndoManager::isVerifyEnabled() const
{
    return m_verifyOverride.value_or(m_envVerify);
}

bool DmUndoManager::isStrictEnabled() const
{
    return m_strictOverride.value_or(m_envStrict);
}

void DmUndoManager::handleMissingTransaction(const char* opName) const
{
    YICAD_LOG(yicad::log::model(), yicad::LogLevel::Warning)
        << "DmUndoManager::" << opName << " 在无活动事务的情况下被调用（已容错忽略 Undo 记录）";
    if (isStrictEnabled())
    {
        assert(false && "DmUndoManager recorded operation without active transaction");
    }
}

void DmUndoManager::applyModifiedObjects(const ActiveTransaction& tx)
{
    if (tx.modifiedObjects.empty())
    {
        return;
    }
    ScopedBool replayGuard(m_isReplaying);
    for (const auto& [table, obj] : tx.modifiedObjects)
    {
        if (table && obj && !obj->isErased())
        {
            table->onObjectModified(obj);
        }
    }
}

void DmUndoManager::mergeInto(ActiveTransaction& parent, ActiveTransaction& child)
{
    for (auto& op : child.ops)
    {
        if (auto* modify = std::get_if<ModifyObjectOp>(&op))
        {
            if (parent.capturedBefore.insert(modify->object).second)
            {
                parent.ops.push_back(std::move(op));
            }
            // 若外层已捕获初始快照或已新建该对象，直接丢弃内层冗余备忘录
        }
        else if (auto* add = std::get_if<AddObjectOp>(&op))
        {
            parent.capturedBefore.insert(add->object);
            parent.ops.push_back(std::move(op));
        }
        else
        {
            parent.ops.push_back(std::move(op));
        }
    }
}

void DmUndoManager::compactOps(std::vector<DmUndoOp>& ops, std::unordered_set<const void*>& destroyedOut)
{
    if (ops.empty())
    {
        return;
    }

    // Pass 1：正序去重 ModifyObjectOp，同一表仅保留首条 ActivateObjectOp，仅保留首条 ActivePenOp
    std::vector<DmUndoOp> compacted;
    compacted.reserve(ops.size());
    std::unordered_set<DmObject*> seenInitial;
    std::unordered_set<IDmObjectTable*> seenActivateTables;
    bool seenActivePen = false;
    bool hasCustomStep = false;

    for (auto& op : ops)
    {
        if (auto* add = std::get_if<AddObjectOp>(&op))
        {
            seenInitial.insert(add->object);
            compacted.push_back(std::move(op));
        }
        else if (auto* modify = std::get_if<ModifyObjectOp>(&op))
        {
            if (seenInitial.insert(modify->object).second)
            {
                compacted.push_back(std::move(op));
            }
        }
        else if (auto* activate = std::get_if<ActivateObjectOp>(&op))
        {
            if (seenActivateTables.insert(activate->table).second)
            {
                compacted.push_back(std::move(op));
            }
        }
        else if (std::holds_alternative<ActivePenOp>(op))
        {
            if (!seenActivePen)
            {
                seenActivePen = true;
                compacted.push_back(std::move(op));
            }
        }
        else if (std::holds_alternative<CustomStepOp>(op))
        {
            hasCustomStep = true;
            compacted.push_back(std::move(op));
        }
        else
        {
            compacted.push_back(std::move(op));
        }
    }

    // Pass 2：无 CustomStepOp 时抵消同批次 Add+Remove 且最终已擦除的临时对象
    if (!hasCustomStep)
    {
        std::vector<std::pair<IDmObjectTable*, DmObject*>> addedOrder;
        std::unordered_set<DmObject*> addedSet;
        std::unordered_set<DmObject*> removedSet;
        std::unordered_set<DmObject*> protectedByActivate;

        for (const auto& op : compacted)
        {
            if (const auto* add = std::get_if<AddObjectOp>(&op))
            {
                if (add->table && add->object && addedSet.insert(add->object).second)
                {
                    addedOrder.emplace_back(add->table, add->object);
                }
            }
            else if (const auto* rem = std::get_if<RemoveObjectOp>(&op))
            {
                if (rem->object)
                {
                    removedSet.insert(rem->object);
                }
            }
            else if (const auto* act = std::get_if<ActivateObjectOp>(&op))
            {
                if (act->swappedActive)
                {
                    protectedByActivate.insert(act->swappedActive);
                }
            }
        }

        std::unordered_set<DmObject*> cancelled;
        std::vector<std::pair<IDmObjectTable*, DmObject*>> toDestroyReverse;
        for (auto it = addedOrder.rbegin(); it != addedOrder.rend(); ++it)
        {
            DmObject* obj = it->second;
            if (removedSet.count(obj) > 0
                && obj->isErased()
                && protectedByActivate.count(obj) == 0)
            {
                cancelled.insert(obj);
                toDestroyReverse.push_back(*it);
            }
        }

        if (!cancelled.empty())
        {
            std::vector<DmUndoOp> filtered;
            filtered.reserve(compacted.size());
            for (auto& op : compacted)
            {
                DmObject* obj = nullptr;
                if (const auto* add = std::get_if<AddObjectOp>(&op))
                {
                    obj = add->object;
                }
                else if (const auto* rem = std::get_if<RemoveObjectOp>(&op))
                {
                    obj = rem->object;
                }
                else if (const auto* modify = std::get_if<ModifyObjectOp>(&op))
                {
                    obj = modify->object;
                }
                if (obj && cancelled.count(obj) > 0)
                {
                    continue;
                }
                filtered.push_back(std::move(op));
            }
            compacted = std::move(filtered);

            ScopedBool replayGuard(m_isReplaying);
            for (const auto& [table, obj] : toDestroyReverse)
            {
                destroyedOut.insert(obj);
                table->destroyObject(obj);
            }
        }
    }

    ops = std::move(compacted);
}

void DmUndoManager::replayOpsForward(std::vector<DmUndoOp>& ops)
{
    for (auto& op : ops)
    {
        std::visit([&](auto& item)
        {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, AddObjectOp>)
            {
                if (item.table && item.object)
                {
                    item.table->setObjectErased(item.object, false);
                }
            }
            else if constexpr (std::is_same_v<T, RemoveObjectOp>)
            {
                if (item.table && item.object)
                {
                    item.table->setObjectErased(item.object, true);
                }
            }
            else if constexpr (std::is_same_v<T, ModifyObjectOp>)
            {
                if (item.table && item.object && item.memento)
                {
                    item.object->swapMemento(*item.memento);
                    item.table->onObjectModified(item.object);
                }
            }
            else if constexpr (std::is_same_v<T, ActivateObjectOp>)
            {
                if (item.table)
                {
                    DmObject* current = item.table->getActiveObject();
                    item.table->setActiveObjectDirect(item.swappedActive);
                    item.swappedActive = current;
                }
            }
            else if constexpr (std::is_same_v<T, ActivePenOp>)
            {
                if (m_callbacks.swapActivePen)
                {
                    m_callbacks.swapActivePen(item.swappedPen);
                }
            }
            else if constexpr (std::is_same_v<T, DocVariablesOp>)
            {
                if (m_callbacks.swapVariables)
                {
                    m_callbacks.swapVariables(item.entries);
                }
            }
            else if constexpr (std::is_same_v<T, CustomStepOp>)
            {
                if (item.step)
                {
                    item.step->redo();
                }
            }
        }, op);
    }
}

void DmUndoManager::replayOpsReverse(std::vector<DmUndoOp>& ops)
{
    for (auto it = ops.rbegin(); it != ops.rend(); ++it)
    {
        std::visit([&](auto& item)
        {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, AddObjectOp>)
            {
                if (item.table && item.object)
                {
                    item.table->setObjectErased(item.object, true);
                }
            }
            else if constexpr (std::is_same_v<T, RemoveObjectOp>)
            {
                if (item.table && item.object)
                {
                    item.table->setObjectErased(item.object, false);
                }
            }
            else if constexpr (std::is_same_v<T, ModifyObjectOp>)
            {
                if (item.table && item.object && item.memento)
                {
                    item.object->swapMemento(*item.memento);
                    item.table->onObjectModified(item.object);
                }
            }
            else if constexpr (std::is_same_v<T, ActivateObjectOp>)
            {
                if (item.table)
                {
                    DmObject* current = item.table->getActiveObject();
                    item.table->setActiveObjectDirect(item.swappedActive);
                    item.swappedActive = current;
                }
            }
            else if constexpr (std::is_same_v<T, ActivePenOp>)
            {
                if (m_callbacks.swapActivePen)
                {
                    m_callbacks.swapActivePen(item.swappedPen);
                }
            }
            else if constexpr (std::is_same_v<T, DocVariablesOp>)
            {
                if (m_callbacks.swapVariables)
                {
                    // 含重复键时须按与正向完全相反的顺序交换并还原向量顺序
                    std::reverse(item.entries.begin(), item.entries.end());
                    m_callbacks.swapVariables(item.entries);
                    std::reverse(item.entries.begin(), item.entries.end());
                }
            }
            else if constexpr (std::is_same_v<T, CustomStepOp>)
            {
                if (item.step)
                {
                    item.step->undo();
                }
            }
        }, *it);
    }
}

void DmUndoManager::clearRedoStack(UndoScope& scope)
{
    if (scope.redoStack.empty())
    {
        return;
    }

    // 规则 A：redoStack.front() 为最新提交记录，begin()->end() + 每条记录内 rbegin()->rend()
    // 严格保证依赖对象（实体）先于被依赖对象（图层/样式/块）销毁
    std::unordered_set<DmObject*> destroyedSet;
    std::unordered_set<const void*> destroyedPtrs;
    {
        ScopedBool replayGuard(m_isReplaying);
        for (const auto& rec : scope.redoStack)
        {
            destroyErasedAddedOpsReverse(rec->ops, destroyedSet, destroyedPtrs);
            if (scope.totalBytes >= rec->approxBytes)
            {
                scope.totalBytes -= rec->approxBytes;
            }
            else
            {
                scope.totalBytes = 0;
            }
        }
    }
    scope.redoStack.clear();
}

void DmUndoManager::destroyErasedAddedOpsReverse(
    const std::vector<DmUndoOp>& ops,
    std::unordered_set<DmObject*>& destroyedSet,
    std::unordered_set<const void*>& destroyedPtrs)
{
    for (auto it = ops.rbegin(); it != ops.rend(); ++it)
    {
        if (const auto* add = std::get_if<AddObjectOp>(&(*it)))
        {
            if (add->table && add->object && add->object->isErased()
                && destroyedSet.insert(add->object).second)
            {
                destroyedPtrs.insert(add->object);
                add->table->destroyObject(add->object);
            }
        }
    }
}

void DmUndoManager::enforceLimits()
{
    // 仅在根作用域执行淘汰；子块编辑作用域绝不淘汰记录，否则无法完整回滚或压缩
    if (m_scopes.size() != 1)
    {
        return;
    }
    if (m_maxUndoCount == 0 && m_maxMemoryBytes == 0)
    {
        return;
    }

    UndoScope& root = *m_scopes.front();
    std::unordered_set<DmObject*> destroyedSet;
    ScopedBool replayGuard(m_isReplaying);

    while (!root.undoStack.empty())
    {
        const bool overCount = (m_maxUndoCount > 0 && root.undoStack.size() > m_maxUndoCount);
        const bool overBytes = (m_maxMemoryBytes > 0 && root.totalBytes > m_maxMemoryBytes && root.undoStack.size() > 1);
        if (!overCount && !overBytes)
        {
            break;
        }

        std::unique_ptr<DmTransactionRecord> oldest = std::move(root.undoStack.front());
        root.undoStack.pop_front();
        if (root.totalBytes >= oldest->approxBytes)
        {
            root.totalBytes -= oldest->approxBytes;
        }
        else
        {
            root.totalBytes = 0;
        }

        // 规则 B：FIFO 淘汰最旧记录时，正序扫描 RemoveObjectOp 并销毁仍处于已删除状态的对象
        for (const auto& op : oldest->ops)
        {
            if (const auto* rem = std::get_if<RemoveObjectOp>(&op))
            {
                if (rem->table && rem->object && rem->object->isErased()
                    && destroyedSet.insert(rem->object).second)
                {
                    rem->table->destroyObject(rem->object);
                }
            }
        }
    }
}

void DmUndoManager::collectDirtyFromOps(const std::vector<DmUndoOp>& ops, DmDependencyDirty& dirty)
{
    for (const auto& op : ops)
    {
        IDmObjectTable* table = nullptr;
        DmObject* obj = nullptr;
        if (const auto* add = std::get_if<AddObjectOp>(&op))
        {
            table = add->table;
            obj = add->object;
        }
        else if (const auto* rem = std::get_if<RemoveObjectOp>(&op))
        {
            table = rem->table;
            obj = rem->object;
        }
        else if (const auto* mod = std::get_if<ModifyObjectOp>(&op))
        {
            table = mod->table;
            obj = mod->object;
        }
        else
        {
            continue;
        }

        if (!table || !obj)
        {
            continue;
        }

        switch (table->tableKind())
        {
        case DmTableKind::Entity:
            if (const DmBlock* owner = table->ownerBlock())
            {
                if (!owner->isSpaceBlock())
                {
                    dirty.blocks.insert(const_cast<DmBlock*>(owner));
                }
            }
            break;
        case DmTableKind::TextStyle:
            if (auto* style = dynamic_cast<DmTextStyle*>(obj))
            {
                dirty.textStyles.insert(style);
            }
            break;
        case DmTableKind::DimensionStyle:
            if (auto* style = dynamic_cast<DmDimensionStyle*>(obj))
            {
                dirty.dimStyles.insert(style);
            }
            break;
        case DmTableKind::Block:
            if (auto* block = dynamic_cast<DmBlock*>(obj))
            {
                if (!block->isSpaceBlock())
                {
                    dirty.blocks.insert(block);
                }
            }
            break;
        default:
            break;
        }
    }
}

void DmUndoManager::excludeDestroyedFromDirty(DmDependencyDirty& dirty, const std::unordered_set<const void*>& destroyedPtrs)
{
    if (destroyedPtrs.empty())
    {
        return;
    }
    eraseDestroyed(dirty.textStyles, destroyedPtrs);
    eraseDestroyed(dirty.dimStyles, destroyedPtrs);
    eraseDestroyed(dirty.blocks, destroyedPtrs);
}

std::size_t DmUndoManager::estimateRecordBytes(const std::vector<DmUndoOp>& ops)
{
    std::size_t total = sizeof(DmTransactionRecord);
    for (const auto& op : ops)
    {
        total += estimateOpBytes(op);
    }
    return total;
}

void DmUndoManager::finalizeChange(DmDependencyDirty dirty, bool notifyHistory)
{
    if (!dirty.empty() && m_callbacks.propagateDependencies)
    {
        ScopedBool replayGuard(m_isReplaying);
        m_callbacks.propagateDependencies(std::move(dirty));
    }
    if (m_callbacks.flushChanges)
    {
        m_callbacks.flushChanges();
    }
    if (notifyHistory && m_callbacks.historyChanged)
    {
        m_callbacks.historyChanged();
    }
}
