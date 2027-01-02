/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef YICAD_DXF_MAPPING_H
#define YICAD_DXF_MAPPING_H

#include "YiCadPluginSdk.h"

#include <drw_entities.h>
#include <drw_header.h>
#include <drw_objects.h>
#include <libdxfrw.h>

#include <string>
#include <unordered_map>

namespace dxf
{

using ResourceMap =
    std::unordered_map<std::string, yicad::plugin::ImportResource>;

std::string resourceKey(const std::string& value);
/// @brief 判断块名称是否为 YiCAD 或 DXF 内置箭头块
bool isInternalArrowBlock(const std::string& blockName);
YiCadPoint3d point(const DRW_Coord& value) noexcept;
YiCadVector3d vector(const DRW_Coord& value) noexcept;
YiCadPoint2d point2d(const DRW_Coord& value) noexcept;
YiCadVector2d vector2d(const DRW_Coord& value) noexcept;

/// @brief 归一化 OCS 法向向量；零向量或非有限值回退到 (0, 0, 1)。
YiCadVector3d normalizeNormal(const DRW_Coord& value) noexcept;
/// @brief 归一化三维法向向量；零向量或非有限值回退到 (0, 0, 1)。
YiCadVector3d normalizeNormal(YiCadVector3d value) noexcept;
/// @brief 判断法向是否在容差内等于默认 +Z 轴。
bool isDefaultNormal(YiCadVector3d normal) noexcept;
/// @brief 按 AutoCAD Arbitrary Axis Algorithm 将 OCS 点转换为 WCS 点。
YiCadPoint3d ocsToWcsPoint(YiCadVector3d normal, YiCadPoint3d value) noexcept;
/// @brief 按 AutoCAD Arbitrary Axis Algorithm 将 WCS 点转换为 OCS 点。
YiCadPoint3d wcsToOcsPoint(YiCadVector3d normal, YiCadPoint3d value) noexcept;

YiCadColorData color(int aci, int color24) noexcept;
int32_t lineWidth(DRW_LW_Conv::lineWidth value) noexcept;

bool headerInt(const DRW_Header& header, const char* name, int32_t& value);
bool headerDouble(const DRW_Header& header, const char* name, double& value);
bool headerString(
    const DRW_Header& header,
    const char* name,
    std::string& value);

yicad::plugin::EntityAttributes toAttributes(
    const DRW_Entity& value,
    const ResourceMap& layers,
    const ResourceMap& lineTypes);
yicad::plugin::LineTypeData toLineType(const DRW_LType& value);
yicad::plugin::LayerData toLayer(
    const DRW_Layer& value,
    const ResourceMap& lineTypes);
yicad::plugin::TextStyleData toTextStyle(const DRW_Textstyle& value);
yicad::plugin::DimensionStyleData toDimensionStyle(
    const DRW_Dimstyle& value,
    const yicad::plugin::ImportResource& textStyle,
    const yicad::plugin::ImportResource& lineType);
yicad::plugin::TextData toText(
    const DRW_Text& value,
    const ResourceMap& layers,
    const ResourceMap& lineTypes,
    const ResourceMap& textStyles);
yicad::plugin::InsertData toInsert(
    const DRW_Insert& value,
    const yicad::plugin::ImportResource& block,
    const ResourceMap& layers,
    const ResourceMap& lineTypes);
yicad::plugin::SolidData toSolid(
    const DRW_Trace& value,
    const ResourceMap& layers,
    const ResourceMap& lineTypes);

void writeHeader(
    const yicad::plugin::DocumentSettings& settings,
    DRW_Header& header);
DRW_LType toDxf(const yicad::plugin::LineTypeData& value);
DRW_Layer toDxf(const yicad::plugin::LayerData& value);
DRW_Textstyle toDxf(const yicad::plugin::TextStyleData& value);
DRW_Dimstyle toDxf(const yicad::plugin::DimensionStyleData& value);
DRW_Block toDxf(const yicad::plugin::BlockData& value);

bool writeEntity(dxfRW& writer, const yicad::plugin::PointData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::LineData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::RayData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::XLineData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::ArcData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::CircleData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::EllipseData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::PolylineData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::SplineData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::SolidData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::TextData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::MTextData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::DimensionData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::LeaderData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::HatchData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::InsertData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(
    dxfRW& writer,
    const yicad::plugin::AttributeDefinitionData& value,
    DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::AttributeData& value, DRW::Space space = DRW::ModelSpace);
bool writeEntity(dxfRW& writer, const yicad::plugin::ImageData& value, DRW::Space space = DRW::ModelSpace);

/// @brief 把实体公共属性写进 libdxfrw 实体（图层、线型、颜色、线宽、线型比例、可见性、所在空间）
void applyAttributes(
    DRW_Entity& target,
    const yicad::plugin::EntityAttributes& attributes,
    DRW::Space space = DRW::ModelSpace);

} // namespace dxf

#endif
