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

/// @file GuiOverlayPrimitive.h
/// @brief 工具向文档视图提交的通用世界坐标叠层图元类型定义

#ifndef GUIOVERLAYPRIMITIVE_H
#define GUIOVERLAYPRIMITIVE_H

#include <cstdint>

#include <QColor>

#include "GePoint3d.h"

/// @brief 工具叠层绘制层次
enum class GuiOverlayLayer : std::uint8_t
{
    Underlay,  ///< 位于临时预览实体之下、场景底图之上（如编辑框半透明底板）
    Overlay    ///< 位于临时预览实体之上（如选区遮罩、边框、光标）
};

/// @brief 工具叠层图元类型
enum class GuiOverlayKind : std::uint8_t
{
    FillRect,  ///< 世界坐标实心矩形（支持 alpha 混合）
    Line       ///< 世界坐标线段（像素线宽，支持虚线与 alpha 混合）
};

/// @brief 工具向视图提交的通用世界坐标叠层图元
struct GuiOverlayItem
{
    GuiOverlayLayer layer = GuiOverlayLayer::Overlay;
    GuiOverlayKind kind = GuiOverlayKind::FillRect;
    GePoint3d p0;         ///< FillRect 为左下角（或对角点 1），Line 为起点（世界坐标）
    GePoint3d p1;         ///< FillRect 为右上角（或对角点 2），Line 为终点（世界坐标）
    QColor color;         ///< 颜色（支持 alpha 混合）
    double widthPx = 1.0; ///< Line 的逻辑像素线宽
    bool dashed = false;  ///< Line 是否为虚线
};

#endif // GUIOVERLAYPRIMITIVE_H
