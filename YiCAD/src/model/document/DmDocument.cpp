/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */


/// @file DmDocument.cpp
/// @brief 文档类实现

#include "DmDocument.h"

#include <algorithm>
#include <exception>
#include <iostream>
#include <cmath>
#include <memory>
#include <unordered_map>

#include "DmDocumentListener.h"
#include "DmDependencyPropagator.h"
#include "Debug.h"
#include "Math2d.h"
#include "DmUnits.h"
#include "DmSettings.h"
#include "DmLayer.h"
#include "DmBlock.h"
#include "DmText.h"
#include "DmMText.h"
#include "DmDimension.h"
#include "FilterInterface.h"
#include "FilterOcdIO.h"
#include "FilterRegistry.h"
#include "ScopedTimer.h"

namespace
{
/// @brief 调过滤器读或写；过滤器返回 false 时为 Failed，抛出的异常转成 Failed 并取异常信息
template <typename Call>
DmFileResult runFilter(Call&& call)
{
    try
    {
        return call() ? DmFileResult{} : DmFileResult{DmFileStatus::Failed, QString()};
    }
    catch (const std::exception& e)
    {
        return {DmFileStatus::Failed, QString::fromUtf8(e.what())};
    }
    catch (...)
    {
        return {DmFileStatus::Failed, QStringLiteral("unknown exception")};
    }
}

/// @brief 用给定的过滤器读入文档，成功后记为已保存
/// @details 读盘期间不逐个登记变更，结束时（成功与否）记为全部重建并交给监听者
DmFileResult importInto(DmDocument& document, FilterInterface& filter, const QString& file)
{
    document.undoManager().beginBulk();
    document.changeTracker().beginBulk();
    const DmFileResult result = runFilter([&]() { return filter.fileImport(document, file); });
    document.changeTracker().endBulk();
    document.undoManager().endBulk();
    if (result.ok())
    {
        document.markSaved();
    }
    document.flushChanges();
    return result;
}
}  // namespace

DmDocument::DmDocument()
{
    DMSETTINGS->beginGroup("/Defaults");
    setUnit(DmUnits::stringToUnit(DMSETTINGS->readEntry("/Unit", "None")));
    DMSETTINGS->endGroup();
    DMSETTINGS->beginGroup("/Appearance");
    addVariable("$SNAPSTYLE", static_cast<int>(DMSETTINGS->readNumEntry("/IsometricGrid", 0)), 70);
    DMSETTINGS->endGroup();

    m_filename = "";
    m_formatType = DOCDEFAULTFORMAT;

    // ****** 初始化 *******
    // 先创建 Undo 引擎，确保表初始化期间 bumpRevision() 判空与访问安全
    DmUndoCallbacks callbacks;
    callbacks.swapActivePen = [this](DmPen& pen)
    {
        std::swap(m_activePen, pen);
        m_changeTracker.touchActivePen();
    };
    callbacks.swapVariables = [this](std::vector<VariableSwapEntry>& entries)
    {
        auto& dict = m_variableDict.getVariableDict();
        for (VariableSwapEntry& entry : entries)
        {
            const auto it = dict.find(entry.key);
            std::optional<DmVariable> previous;
            if (it != dict.end())
            {
                previous = it.value();
            }
            if (entry.swappedValue.has_value())
            {
                dict.insert(entry.key, *entry.swappedValue);
            }
            else if (it != dict.end())
            {
                dict.erase(it);
            }
            entry.swappedValue = std::move(previous);
        }
        m_changeTracker.touchVariables();
    };
    callbacks.propagateDependencies = [this](DmDependencyDirty dirty)
    {
        DmDependencyPropagator::propagate(*this, std::move(dirty));
    };
    callbacks.flushChanges = [this]()
    {
        flushChanges();
    };
    callbacks.historyChanged = [this]()
    {
        notifyHistoryChanged();
    };
    m_undoManager = std::make_unique<DmUndoManager>(std::move(callbacks));

    // 线型表
    m_LineTypeTable = new DmLineTypeTable();
    m_LineTypeTable->setDocument(this);
    // 当前画笔：随层（线型为本文档线型表里的 ByLayer 记录）
    m_activePen = DmPen(DmColor::byLayer(), DM::WidthByLayer, m_LineTypeTable->getLineTypeByLayer());
    // 层表
    m_layerTable = new DmLayerTable();
    m_layerTable->setDocument(this);
    // 字体样式表
    m_textStyleTable = new DmTextStyleTable();
    m_textStyleTable->setDocument(this);
    // 块表
    m_blockTable = new DmBlockTable();
    m_blockTable->setDocument(this);
    // 标注样式表
    m_dimStyleTable = new DmDimensionStyleTable();
    m_dimStyleTable->setDocument(this);
    // 实体表
    m_entityTable = new EntityTable();
    m_entityTable->setDocument(this);
}

DmDocument::~DmDocument()
{
    // 释放顺序很重要，因为存在依赖关系：先释放 Undo 引擎与 Memento，再按依赖序销毁各表
    m_undoManager.reset();
    m_editBlocks.clear();
    if (m_entityTable)
    {
        delete m_entityTable;
        m_entityTable = nullptr;
    }
    if (m_dimStyleTable)
    {
        delete m_dimStyleTable;
        m_dimStyleTable = nullptr;
    }
    if (m_blockTable)
    {
        delete m_blockTable;
        m_blockTable = nullptr;
    }
    if (m_textStyleTable)
    {
        delete m_textStyleTable;
        m_textStyleTable = nullptr;
    }
    if (m_layerTable)
    {
        delete m_layerTable;
        m_layerTable = nullptr;
    }
    if (m_LineTypeTable)
    {
        delete m_LineTypeTable;
        m_LineTypeTable = nullptr;
    }
}

DmLayerTable* DmDocument::getLayerTable()
{
    return m_layerTable;
}

DmTextStyleTable* DmDocument::getTextStyleTable()
{
    return m_textStyleTable;
}

DmDimensionStyleTable* DmDocument::getDimStyleTable()
{
    return m_dimStyleTable;
}

DmBlockTable* DmDocument::getBlockTable()
{
    return m_blockTable;
}

DmLineTypeTable* DmDocument::getLineTypeTable()
{
    return m_LineTypeTable;
}

void DmDocument::searchEntities(const DmVector& min, const DmVector& max, std::vector<DmEntity*>& ents, bool onlyVisible /*=true*/, bool searchSubEnts/* = true*/)
{
    activeSpace()->searchEntities(min, max, ents, onlyVisible, searchSubEnts);
}

void DmDocument::specifyModifiedEntity(DmEntity* modifiedEnt)
{
    EntityTable* table = modifiedEnt ? dynamic_cast<EntityTable*>(modifiedEnt->ownerTable()) : nullptr;
    (table ? table : activeSpace())->notifyEntityModified(modifiedEnt);
    notifyDocumentModified();
}

void DmDocument::specifyPenModified()
{
    notifyDocumentModified();
}

void DmDocument::initDoc()
{
    m_editBlocks.clear();
    if (m_undoManager)
    {
        m_undoManager->resetWithoutDestroy();
    }
}

DmFileResult DmDocument::readFile(const QString& file)
{
    YICAD_SCOPED_TIMER(yicad::counters::openDocument());
    initDoc();
    std::unique_ptr<FilterInterface> filter = FilterRegistry::instance().importFilter(file);
    if (!filter)
    {
        return {DmFileStatus::NoFilter, QString()};
    }
    return importInto(*this, *filter, file);
}

DmFileResult DmDocument::readNativeFile(const QString& file)
{
    initDoc();
    FilterOcdIO filter;
    return importInto(*this, filter, file);
}

DmFileResult DmDocument::writeFile(const QString& file, const QString& formatType)
{
    std::unique_ptr<FilterInterface> filter = FilterRegistry::instance().exportFilter(formatType);
    if (!filter)
    {
        return {DmFileStatus::NoFilter, QString()};
    }
    return runFilter([&]() { return filter->fileExport(*this, file, formatType); });
}

void DmDocument::markSaved()
{
    if (m_undoManager)
    {
        m_undoManager->markSaved();
    }
}

QString DmDocument::getFilename() const
{
    return m_filename;
}

void DmDocument::setFilename(const QString& filename)
{
    m_filename = filename;
}

QString DmDocument::getFormatType() const
{
    return m_formatType;
}

void DmDocument::setFormatType(const QString& ft)
{
    m_formatType = ft;
}

void DmDocument::addListener(DmDocumentListener* listener)
{
    if (listener && std::find(m_listeners.begin(), m_listeners.end(), listener) == m_listeners.end())
    {
        m_listeners.push_back(listener);
        m_changeTracker.setEnabled(true);
    }
}

void DmDocument::removeListener(DmDocumentListener* listener)
{
    m_listeners.erase(std::remove(m_listeners.begin(), m_listeners.end(), listener), m_listeners.end());
    m_changeTracker.setEnabled(!m_listeners.empty());
}

void DmDocument::notifyDocumentModified()
{
    flushChanges();
    const auto listeners = m_listeners;
    for (DmDocumentListener* listener : listeners)
    {
        if (std::find(m_listeners.begin(), m_listeners.end(), listener) != m_listeners.end())
        {
            listener->documentModified();
        }
    }
}

void DmDocument::flushChanges()
{
    if (!m_changeTracker.hasPendingChanges())
    {
        return;
    }
    const DmChangeSet changes = m_changeTracker.takeChanges();
    const auto listeners = m_listeners;
    for (DmDocumentListener* listener : listeners)
    {
        if (std::find(m_listeners.begin(), m_listeners.end(), listener) != m_listeners.end())
        {
            listener->entitiesChanged(changes);
        }
    }
}

void DmDocument::requestFullRebuild()
{
    m_changeTracker.requestFullRebuild();
}

void DmDocument::requestRedraw()
{
    const auto listeners = m_listeners;
    for (DmDocumentListener* listener : listeners)
    {
        if (std::find(m_listeners.begin(), m_listeners.end(), listener) != m_listeners.end())
        {
            listener->redrawRequested();
        }
    }
}

void DmDocument::notifyHistoryChanged()
{
    const auto listeners = m_listeners;
    for (DmDocumentListener* listener : listeners)
    {
        if (std::find(m_listeners.begin(), m_listeners.end(), listener) != m_listeners.end())
        {
            listener->historyChanged();
        }
    }
}

void DmDocument::notifyActiveSpaceChanged()
{
    DmBlock* currentBlock = activeEditBlock();
    const auto listeners = m_listeners;
    for (DmDocumentListener* listener : listeners)
    {
        if (std::find(m_listeners.begin(), m_listeners.end(), listener) != m_listeners.end())
        {
            listener->activeSpaceChanged(currentBlock);
        }
    }
}

DmPen DmDocument::getActivePen() const
{
    return m_activePen;
}

void DmDocument::setActivePen(DmPen pen)
{
    m_activePen = pen;
}

void DmDocument::setActivePenTransactional(DmPen pen)
{
    if (m_undoManager)
    {
        m_undoManager->recordActivePen(std::move(pen));
    }
    else
    {
        m_activePen = std::move(pen);
        m_changeTracker.touchActivePen();
    }
}

void DmDocument::modifyVariablesTransactional(const QHash<QString, DmVariable>& variables)
{
    if (!m_undoManager || variables.isEmpty())
    {
        return;
    }
    std::vector<VariableSwapEntry> entries;
    entries.reserve(static_cast<std::size_t>(variables.size()));
    for (auto it = variables.cbegin(); it != variables.cend(); ++it)
    {
        VariableSwapEntry entry;
        entry.key = it.key();
        entry.swappedValue = it.value();
        entries.push_back(std::move(entry));
    }
    m_undoManager->recordVariables(std::move(entries));
}

DmObject* DmDocument::findObject(DmObjectId id) const
{
    return (id.document() == this) ? id.resolveIncludingErased() : nullptr;
}

DmObject* DmDocument::findObject(DmHandle handle) const
{
    return m_handleTable.findByHandle(handle).resolveIncludingErased();
}

bool DmDocument::beginBlockEdit(DmBlock* block)
{
    if (!block || block->isErased() || !m_undoManager || m_undoManager->hasActiveTransaction())
    {
        return false;
    }
    if (std::find(m_editBlocks.begin(), m_editBlocks.end(), block) != m_editBlocks.end())
    {
        return false;
    }

    m_editBlocks.push_back(block);
    // 先切换空间并通知监听者，确保随后 beginScope 触发 historyChanged 时监听者已看到新空间
    notifyActiveSpaceChanged();
    if (!m_undoManager->beginScope("Edit Block: " + block->getName().toStdString(), block->getId()))
    {
        m_editBlocks.pop_back();
        notifyActiveSpaceChanged();
        return false;
    }
    regenerate();
    return true;
}

bool DmDocument::commitBlockEdit()
{
    if (m_editBlocks.empty() || !m_undoManager || !m_undoManager->inChildScope()
        || m_undoManager->hasActiveTransaction())
    {
        return false;
    }

    DmBlock* edited = m_editBlocks.back();
    m_editBlocks.pop_back();
    if (!m_undoManager->commitScope())
    {
        m_editBlocks.push_back(edited);
        return false;
    }
    // 先切回父空间通知监听者（SelectionSet 仅清空发一次 changed），再 regenerate()
    notifyActiveSpaceChanged();
    regenerate();
    return true;
}

bool DmDocument::discardBlockEdit()
{
    if (m_editBlocks.empty() || !m_undoManager || !m_undoManager->inChildScope()
        || m_undoManager->hasActiveTransaction())
    {
        return false;
    }

    DmBlock* edited = m_editBlocks.back();
    m_editBlocks.pop_back();
    if (!m_undoManager->discardScope())
    {
        m_editBlocks.push_back(edited);
        return false;
    }
    notifyActiveSpaceChanged();
    regenerate();
    return true;
}

bool DmDocument::checkpointBlockEdit()
{
    if (m_editBlocks.empty() || !m_undoManager || !m_undoManager->inChildScope()
        || m_undoManager->hasActiveTransaction())
    {
        return false;
    }
    if (!m_undoManager->checkpointScope())
    {
        return false;
    }
    regenerate();
    return true;
}

DmBlock* DmDocument::activeEditBlock() const
{
    return m_editBlocks.empty() ? nullptr : m_editBlocks.back();
}

bool DmDocument::isEditingBlock(const DmBlock* block) const
{
    return block && std::find(m_editBlocks.begin(), m_editBlocks.end(), block) != m_editBlocks.end();
}

bool DmDocument::hasActiveEditSessionChanges() const
{
    return m_undoManager && m_undoManager->inChildScope() && m_undoManager->hasActiveScopeChanges();
}

void DmDocument::setEditBlock(DmBlock* block)
{
    if (activeEditBlock() == block)
    {
        return;
    }
    m_editBlocks.clear();
    if (block)
    {
        m_editBlocks.push_back(block);
    }
    notifyActiveSpaceChanged();
}

void DmDocument::clearVariables()
{
    m_variableDict.clear();
}

int DmDocument::countVariables()
{
    return m_variableDict.count();
}

void DmDocument::addVariable(const QString& key, const DmVector& value, int code)
{
    m_variableDict.add(key, value, code);
    m_changeTracker.touchVariables();
}

void DmDocument::addVariable(const QString& key, const QString& value, int code)
{
    m_variableDict.add(key, value, code);
    m_changeTracker.touchVariables();
}

void DmDocument::addVariable(const QString& key, int value, int code)
{
    m_variableDict.add(key, value, code);
    m_changeTracker.touchVariables();
}

void DmDocument::addVariable(const QString& key, double value, int code)
{
    m_variableDict.add(key, value, code);
    m_changeTracker.touchVariables();
}

DmVector DmDocument::getVariableVector(const QString& key, const DmVector& def)
{
    return m_variableDict.getVector(key, def);
}

QString DmDocument::getVariableString(const QString& key, const QString& def)
{
    return m_variableDict.getString(key, def);
}

int DmDocument::getVariableInt(const QString& key, int def) const
{
    return m_variableDict.getInt(key, def);
}

double DmDocument::getVariableDouble(const QString& key, double def)
{
    return m_variableDict.getDouble(key, def);
}

void DmDocument::removeVariable(const QString& key)
{
    m_variableDict.remove(key);
    m_changeTracker.touchVariables();
}

QHash<QString, DmVariable>& DmDocument::getVariableDict()
{
    return m_variableDict.getVariableDict();
}

/// @return true if the grid is switched on (visible).
bool DmDocument::isGridOn()
{
    int on = getVariableInt("$GRIDMODE", 1);
    return on != 0;
}

// Enables / disables the grid.
void DmDocument::setGridOn(bool on)
{
    addVariable("$GRIDMODE", (int)on, 70);
}

void DmDocument::setUnit(DM::Unit u)
{
    addVariable("$INSUNITS", (int)u, 70);
}

// Gets the unit of this document
DM::Unit DmDocument::getUnit() const
{
    return (DM::Unit)getVariableInt("$INSUNITS", 0);
}

/// @return The linear format type for this document.
/// This is determined by the variable "$LUNITS".
DM::LinearFormat DmDocument::getLinearFormat()
{
    int lunits = getVariableInt("$LUNITS", 2);
    return getLinearFormat(lunits);
}

/// @return The linear format type used by the variable "$LUNITS" & "$DIMLUNIT".
DM::LinearFormat DmDocument::getLinearFormat(int f)
{
    switch (f)
    {
    default:
    case 2:
        return DM::Decimal;
    case 1:
        return DM::Scientific;
    case 3:
        return DM::Engineering;
    case 4:
        return DM::Architectural;
    case 5:
        return DM::Fractional;
    case 6:
        return DM::ArchitecturalMetric;
    }
}

/// @return The linear precision for this document.
/// This is determined by the variable "$LUPREC".
int DmDocument::getLinearPrecision()
{
    return getVariableInt("$LUPREC", 4);
}

/// @return The angle format type for this document.
/// This is determined by the variable "$AUNITS".
DM::AngleFormat DmDocument::getAngleFormat()
{
    int aunits = getVariableInt("$AUNITS", 0);

    switch (aunits)
    {
    default:
    case 0:
        return DM::DegreesDecimal;
    case 1:
        return DM::DegreesMinutesSeconds;
    case 2:
        return DM::Gradians;
    case 3:
        return DM::Radians;
    case 4:
        return DM::Surveyors;
    }
}

/// @return The linear precision for this document.
/// This is determined by the variable "$LUPREC".
int DmDocument::getAnglePrecision()
{
    return getVariableInt("$AUPREC", 4);
}

bool DmDocument::isModified() const
{
    return m_undoManager && m_undoManager->isModified();
}

bool DmDocument::canUndo() const
{
    return m_undoManager && m_undoManager->canUndo();
}

bool DmDocument::canRedo() const
{
    return m_undoManager && m_undoManager->canRedo();
}

void DmDocument::redo()
{
    if (m_undoManager && m_undoManager->redo())
    {
        regenerate();
    }
}

void DmDocument::undo()
{
    if (m_undoManager && m_undoManager->undo())
    {
        regenerate();
    }
}

void DmDocument::getCmdData(bool& hasUndo, std::string& undoName, bool& hasRedo, std::string& redoName) const
{
    if (m_undoManager)
    {
        m_undoManager->getCmdData(hasUndo, undoName, hasRedo, redoName);
    }
    else
    {
        hasUndo = false;
        undoName.clear();
        hasRedo = false;
        redoName.clear();
    }
}

void DmDocument::regenerate()
{
    notifyDocumentModified();
    requestRedraw();
}

EntityTable* DmDocument::activeSpace()
{
    if (DmBlock* block = activeEditBlock())
    {
        return &block->getEntityTable();
    }
    return m_entityTable;
}

const EntityTable* DmDocument::activeSpace() const
{
    if (const DmBlock* block = activeEditBlock())
    {
        return &block->getEntityTable();
    }
    return m_entityTable;
}
