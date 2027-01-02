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

/// @file DmGiReferenceCodec.cpp
/// @brief 文档级 GI 引用编解码的实现

#include "DmGiReferenceCodec.h"

#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmDocument.h"
#include "DmFont.h"
#include "DmFontManager.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "IDmFont.h"

#include <cstdlib>

DmGiReferenceCodec::DmGiReferenceCodec(DmDocument& document)
    : m_document(document)
{
}

std::string DmGiReferenceCodec::layerName(DmTypedId<DmLayer> layerId) const
{
    DmLayer* layer = layerId.get();
    return layer ? layer->getName().toStdString() : std::string();
}

DmTypedId<DmLayer> DmGiReferenceCodec::findLayer(const std::string& name) const
{
    DmLayer* layer = m_document.getLayerTable()->find(QString::fromStdString(name));
    return layer ? DmTypedId<DmLayer>(layer->getId()) : DmTypedId<DmLayer>{};
}

std::string DmGiReferenceCodec::lineTypeName(DmTypedId<DmLineType> lineTypeId) const
{
    DmLineType* lineType = lineTypeId.get();
    return lineType ? lineType->getLineTypeName().toStdString() : std::string();
}

DmTypedId<DmLineType> DmGiReferenceCodec::findLineType(const std::string& name) const
{
    DmLineType* lineType = m_document.getLineTypeTable()->find(QString::fromStdString(name));
    return lineType ? DmTypedId<DmLineType>(lineType->getId()) : DmTypedId<DmLineType>{};
}

std::string DmGiReferenceCodec::drawableName(const IGiDrawable* drawable) const
{
    const auto* block = dynamic_cast<const DmBlock*>(drawable);
    return block ? block->getName().toStdString() : std::string();
}

const IGiDrawable* DmGiReferenceCodec::findDrawable(const std::string& name) const
{
    return m_document.getBlockTable()->find(QString::fromStdString(name));
}

std::string DmGiReferenceCodec::fontName(const IGiFont* font) const
{
    if (const auto* newFont = dynamic_cast<const IDmFont*>(font))
    {
        const DmFontDescriptor& desc = newFont->descriptor();
        if (desc.fileName.isEmpty())
        {
            return std::string();
        }
        std::string encoded = desc.fileName.toStdString();
        if (desc.faceIndex > 0)
        {
            encoded.push_back('#');
            encoded += std::to_string(desc.faceIndex);
        }
        return encoded;
    }
    // 兼容尚未在 S5 迁移的旧 DmMText 所引用的 DmFont
    if (const auto* legacyFont = dynamic_cast<const DmFont*>(font))
    {
        return legacyFont->getFileName().toStdString();
    }
    return std::string();
}

const IGiFont* DmGiReferenceCodec::findFont(const std::string& name) const
{
    if (name.empty())
    {
        return nullptr;
    }
    std::string fileName = name;
    int faceIndex = 0;
    const std::size_t hashPos = name.rfind('#');
    if (hashPos != std::string::npos && hashPos + 1 < name.size())
    {
        const std::string idxText = name.substr(hashPos + 1);
        char* endPtr = nullptr;
        const long parsed = std::strtol(idxText.c_str(), &endPtr, 10);
        if (endPtr == idxText.c_str() + idxText.size() && parsed >= 0)
        {
            fileName = name.substr(0, hashPos);
            faceIndex = static_cast<int>(parsed);
        }
    }
    // 找不到时不退回缺省字体：读回为空，这串字形不画，而不是换一种字体画
    return DmFontManager::instance().requestFontByFile(QString::fromStdString(fileName), faceIndex, false);
}

std::string DmGiReferenceCodec::imageName(const QImage* /*image*/) const
{
    return std::string();
}

const QImage* DmGiReferenceCodec::findImage(const std::string& /*name*/) const
{
    return nullptr;
}
