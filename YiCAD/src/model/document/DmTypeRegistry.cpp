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

/// @file DmTypeRegistry.cpp
/// @brief Model 层纯 C++ 类型与原生格式注册器实现

#include "DmTypeRegistry.h"

#include <memory>

#include "DmArc.h"
#include "DmAttribute.h"
#include "DmAttributeDefinition.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmCircle.h"
#include "DmCurve.h"
#include "DmCustomEntity.h"
#include "DmDictionary.h"
#include "DmDimAligned.h"
#include "DmDimAngular.h"
#include "DmDimDiametric.h"
#include "DmDimLinear.h"
#include "DmDimRadial.h"
#include "DmDimension.h"
#include "DmDimensionStyle.h"
#include "DmEllipse.h"
#include "DmEntity.h"
#include "DmHatch.h"
#include "DmImage.h"
#include "DmLayer.h"
#include "DmLayout.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmLineType.h"
#include "DmMText.h"
#include "DmObject.h"
#include "DmPluginEntity.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmProxyEntity.h"
#include "DmRay.h"
#include "DmRegion.h"
#include "DmSolid.h"
#include "DmSpline.h"
#include "DmSymbolTableRecord.h"
#include "DmText.h"
#include "DmTextStyle.h"
#include "DmXline.h"
#include "FilterOcdIO.h"
#include "FilterRegistry.h"
#include "MetaType.h"
#include "Type.h"

namespace
{
bool g_typesInitialized = false;
bool g_nativeFiltersRegistered = false;
} // namespace

void DmTypeRegistry::initialize()
{
    if (g_typesInitialized)
    {
        return;
    }

    Type::initialize();
    MetaType::initialize();
    DmObject::initialize();
    DmSymbolTableRecord::initialize();
    DmLayer::initialize();
    DmLineType::initialize();
    DmTextStyle::initialize();
    DmDimensionStyle::initialize();
    DmBlock::initialize();
    DmDictionary::initialize();
    DmLayout::initialize();
    DmEntity::initialize();
    DmCurve::initialize();
    initializeEntities();

    g_typesInitialized = true;
}

void DmTypeRegistry::initializeEntities()
{
    DmLine::initialize();
    DmCircle::initialize();
    DmArc::initialize();
    DmSolid::initialize();
    DmRay::initialize();
    DmXline::initialize();
    DmPoint::initialize();
    DmEllipse::initialize();

    DmSpline::initialize();
    DmPolyline::initialize();
    DmBlockReference::initialize();
    DmHatch::initialize();
    DmRegion::initialize();
    DmText::initialize();
    DmMText::initialize();
    DmAttribute::initialize();
    DmAttributeDefinition::initialize();
    DmDimension::initialize();
    DmDimAligned::initialize();
    DmDimLinear::initialize();
    DmDimRadial::initialize();
    DmDimDiametric::initialize();
    DmDimAngular::initialize();
    DmLeader::initialize();

    // 自定义实体的基类、代理实体与插件实体；扩展的自定义实体类在注册时初始化（DmCustomEntityRegistry::describe）
    DmCustomEntity::initialize();
    DmProxyEntity::initialize();
    DmPluginEntity::initialize();

    DmImage::initialize();
}

void DmTypeRegistry::registerNativeFilters()
{
    if (g_nativeFiltersRegistered)
    {
        return;
    }

    FilterRegistry& filters = FilterRegistry::instance();
    filters.addImport(QString::fromLatin1(FilterOcdIO::kImportFilter),
                      []() -> std::unique_ptr<FilterInterface> { return std::make_unique<FilterOcdIO>(); });
    filters.addExport(QString::fromLatin1(FilterOcdIO::kExportFormat),
                      QString::fromLatin1(FilterOcdIO::kExportFormat),
                      []() -> std::unique_ptr<FilterInterface> { return std::make_unique<FilterOcdIO>(); });
    g_nativeFiltersRegistered = true;
}

bool DmTypeRegistry::isInitialized() noexcept
{
    return g_typesInitialized;
}

void DmTypeRegistry::shutdown()
{
    if (!g_typesInitialized)
    {
        return;
    }
    Type::destruct();
    g_typesInitialized = false;
    g_nativeFiltersRegistered = false;
}
