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

/// @file DmTextStyleTable.cpp
/// @brief 文字样式表实现

#include "DmTextStyleTable.h"
#include "TextConsts.h"
#include <algorithm>
#include "DmFontList.h"
#include "DmSettings.h"
#include "DmFont.h"
#include "DmDocument.h"


std::unique_ptr<DmTextStyle> DmTextStyleTable::g_defaultStyle;
bool DmTextStyleTable::g_defaultStyleInit = false;

DmTextStyleTable::~DmTextStyleTable()
{
    for (size_t i = 0; i < m_styles.size(); i++)
    {
        delete m_styles.at(i);
    }
    m_styles.clear();
}

/// @brief 添加文字样式
void DmTextStyleTable::add(DmTextStyle* e)
{
    if (!m_pDoc || !e)
    {
        return;
    }
    DmObjectId id = e->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, e);
    }
    if (find(id) != nullptr)
    {
        return;
    }
    m_pDoc->undoManager().recordAdd(this, e);
    add_direct(e);
}

/// @brief 查找文字样式
DmTextStyle* DmTextStyleTable::find(const QString& name)
{
    for (auto& style : m_styles)
    {
        if (!style->isErased() && style->getName() == name)
        {
            return style;
        }
    }
    return nullptr;
}

/// @brief 获取当前激活的文字样式
DmTextStyle* DmTextStyleTable::getActive()
{
    return m_pActiveStyle;
}

/// @brief 设置关联文档并初始化
void DmTextStyleTable::setDocument(DmDocument* pDoc)
{
    IDmObjectTable::setDocument(pDoc);
    addMissingDefaults();
}

/// @brief 补上缺少的 "Standard" 文字样式；没有当前文字样式时以它为当前
void DmTextStyleTable::addMissingDefaults()
{
    DmTextStyle* pStandardStyle = find(DEFAULT_TEXTSTYLE_NAME);
    if (!pStandardStyle)
    {
        pStandardStyle = new DmTextStyle(DEFAULT_TEXTSTYLE_NAME);
        pStandardStyle->setDocument(m_pDoc);
        add_direct(pStandardStyle);
    }
    if (!m_pActiveStyle)
    {
        m_pActiveStyle = pStandardStyle;
    }
}

/// @brief 直接删除全部文字样式（不产生命令），当前文字样式随之置空
void DmTextStyleTable::clear_direct()
{
    for (DmTextStyle* style : m_styles)
    {
        if (m_pDoc)
        {
            m_pDoc->handleTable().detachDestroyed(style->getId());
        }
        delete style;
    }
    m_styles.clear();
    m_textStyleMap.clear();
    m_pActiveStyle = nullptr;
}

/// @brief 获得默认文字样式
DmTextStyle* DmTextStyleTable::getDefaultStyle()
{
    initDefaultStyle();
    return g_defaultStyle.get();
}

/// @brief 初始化默认文字样式
void DmTextStyleTable::initDefaultStyle()
{
    if (isDefaultStyleInit())
        return;
    g_defaultStyleInit = true;
    DmTextStyleData styleData;
    styleData.pSysFont = DMFONTLIST->requestSysFont(DEFAULT_FONT_FAMILY_NAME, DEFAULT_FONT_FAMILY_BOLD, DEFAULT_FONT_FAMILY_ITALIC);
    if (styleData.pSysFont == nullptr)
        return;
    styleData.defaultHeight = DEFAULT_TEXT_HEIGHT;
    styleData.isReverseDirection = false;
    styleData.isSystemFont = false;
    styleData.isUpsideDown = false;
    styleData.isUseBigfont = false;
    styleData.isVertical = false;
    styleData.name = "defaultTextStyle";
    styleData.pBigFont = nullptr;
    styleData.pSysFont = nullptr;
    styleData.slashAngle = DEFAULT_SLASH_ANGLE;
    styleData.sysFontFamily = DEFAULT_FONT_FAMILY_NAME;
    styleData.isSysFontBold = DEFAULT_FONT_FAMILY_BOLD;
    styleData.isSysFontItalic = DEFAULT_FONT_FAMILY_ITALIC;
    styleData.widhFactor = DEFAULT_WIDTH_FACTOR;

    g_defaultStyle = std::make_unique<DmTextStyle>(styleData);
}

/// @brief 检查默认样式是否已初始化
bool DmTextStyleTable::isDefaultStyleInit()
{
    return g_defaultStyleInit;
}

/// @brief 开始修改文字样式
void DmTextStyleTable::startModify(DmObject *e)
{
    if (!m_pDoc || !e)
    {
        return;
    }
    m_pDoc->undoManager().recordModify(this, e);
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::TextStyle);
}

/// @brief 按名称激活文字样式
void DmTextStyleTable::activate(const QString &name)
{
    activate(find(name));
}

/// @brief 激活文字样式
void DmTextStyleTable::activate(DmTextStyle *textStyle)
{
    if (!m_pDoc || !textStyle || !find(textStyle->getId()))
    {
        return;
    }
    m_pDoc->undoManager().recordActivate(this, textStyle);
}

/// @brief 直接激活文字样式
void DmTextStyleTable::activate_direct(DmTextStyle *textStyle)
{
    m_pActiveStyle = textStyle;
}

/// @brief 通过 id 移除文字样式
void DmTextStyleTable::remove(DmObjectId id)
{
    if (!m_pDoc)
    {
        return;
    }
    auto it = m_textStyleMap.find(id);
    if (it == m_textStyleMap.end())
    {
        return;
    }
    m_pDoc->undoManager().recordRemove(this, it->second);
}

/// @brief 移除文字样式
void DmTextStyleTable::remove(DmTextStyle *e)
{
    if (!e)
    {
        return;
    }
    remove(e->getId());
}

/// @brief 直接删除文字样式
bool DmTextStyleTable::remove_direct(DmTextStyle* e)
{
    if (!e)
        return false;
    const DmObjectId id = e->getId();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::TextStyle);
    }
    auto it2 = std::find(m_styles.begin(), m_styles.end(), e);
    if (it2 != m_styles.end())
    {
        m_styles.erase(it2);
    }
    m_textStyleMap.erase(id);
    if (m_pActiveStyle == e)
    {
        m_pActiveStyle = nullptr;
    }
    if (m_pDoc)
    {
        m_pDoc->handleTable().detachDestroyed(id);
    }
    delete e;
    return true;
}

/// @brief 通过 id 查找文字样式
DmTextStyle *DmTextStyleTable::find(DmObjectId id)
{
    auto it = m_textStyleMap.find(id);
    if (it == m_textStyleMap.end())
        return nullptr;
    return it->second;
}

/// @brief 直接添加文字样式
bool DmTextStyleTable::add_direct(DmTextStyle *e)
{
    if (!m_pDoc || !e)
        return false;
    DmObjectId id = e->getId();
    if (!id.isValid() || id.document() != m_pDoc)
    {
        id = m_pDoc->handleTable().bindNew(m_pDoc, e);
    }
    auto it = m_textStyleMap.find(id);
    if (it != m_textStyleMap.end())
        return false;
    if (e->getDocument() != m_pDoc)
    {
        e->setDocument(m_pDoc);
    }
    e->setOwnerTable(this);
    m_textStyleMap[id] = e;
    m_styles.emplace_back(e);
    m_pDoc->changeTracker().touchTable(DmSymbolTableKind::TextStyle);
    return true;
}

void DmTextStyleTable::setObjectErased(DmObject* obj, bool erased)
{
    auto* style = static_cast<DmTextStyle*>(obj);
    if (!style || style->isErased() == erased)
    {
        return;
    }
    style->setErased(erased);
    if (erased && m_pActiveStyle == style)
    {
        m_pActiveStyle = nullptr;
    }
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::TextStyle);
    }
}

void DmTextStyleTable::onObjectModified(DmObject* obj)
{
    if (!obj)
    {
        return;
    }
    obj->update();
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::TextStyle);
    }
}

void DmTextStyleTable::destroyObject(DmObject* obj)
{
    remove_direct(static_cast<DmTextStyle*>(obj));
}

void DmTextStyleTable::setActiveObjectDirect(DmObject* obj)
{
    m_pActiveStyle = static_cast<DmTextStyle*>(obj);
    if (m_pDoc)
    {
        m_pDoc->changeTracker().touchTable(DmSymbolTableKind::TextStyle);
    }
}

DmTextStyleTable::iterator DmTextStyleTable::begin()
{
    return DmTextStyleTable::iterator(m_styles.begin(), m_styles.end());
}

DmTextStyleTable::iterator DmTextStyleTable::end()
{
    return DmTextStyleTable::iterator(m_styles.end());
}
