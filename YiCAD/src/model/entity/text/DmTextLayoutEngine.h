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

/// @file DmTextLayoutEngine.h
/// @brief 统一单行与多行文字排版引擎（严格遵循 D5 宽度因子/倾斜角顺序与 D6 合成斜体）

#ifndef DMTEXTLAYOUTENGINE_H
#define DMTEXTLAYOUTENGINE_H

#include "DmObjectId.h"
#include "DmTextLayout.h"
#include "TextConsts.h"

class DmFontManager;
class DmLineType;
class DmTextStyle;
class IDmFont;
class MTextData;
class TextData;
struct DmMTextAst;

/// @brief 排版引擎直接消费的纯值样式描述符（解耦旧 DmTextStyle 指针，便于单元测试与 S4/S5 切换）
struct DmTextLayoutStyle
{
    IDmFont* primaryFont = nullptr;
    IDmFont* bigFont = nullptr;
    bool isSystemFont = true;
    bool isVertical = false;
    bool isUpsideDown = false;
    bool isReverseDirection = false;
    bool bold = false;
    bool italic = false;
    double defaultHeight = DEFAULT_TEXT_HEIGHT;
    double widthFactor = 1.0;
    double slashAngle = 0.0; ///< 弧度
};

/// @brief 统一文字排版引擎（单行/多行共享真实 advanceWidth、%% 解码、D5 仿射矩阵与合并倾斜装饰线）
class DmTextLayoutEngine
{
public:
    /// @brief 从 DmTextStyle 解析出新字体子系统的排版样式（S3 过渡桥接，不依赖 DmFontList）
    /// @param style 源文字样式（可为空）
    /// @param fontManager 字体管理器（为空时使用全局 DmFontManager::instance()）
    /// @return 解析后的纯值排版样式
    static DmTextLayoutStyle resolveStyle(const DmTextStyle* style,
                                          DmFontManager* fontManager = nullptr);

    /// @brief 排版单行文字（按 DmTextStyle 解析字体）
    static DmTextLayout layoutSingleLine(const TextData& data,
                                         const DmTextStyle* style,
                                         DmTypedId<DmLineType> continuousLineTypeId,
                                         DmFontManager* fontManager = nullptr);

    /// @brief 排版单行文字（直接使用纯值样式）
    static DmTextLayout layoutSingleLine(const TextData& data,
                                         const DmTextLayoutStyle& style,
                                         DmTypedId<DmLineType> continuousLineTypeId,
                                         DmFontManager* fontManager = nullptr);

    /// @brief 排版多行文字 AST（按 DmTextStyle 解析字体）
    static DmTextLayout layoutMultiLine(const MTextData& data,
                                        const DmMTextAst& ast,
                                        const DmTextStyle* style,
                                        DmTypedId<DmLineType> continuousLineTypeId,
                                        DmFontManager* fontManager = nullptr);

    /// @brief 排版多行文字 AST（直接使用纯值样式）
    static DmTextLayout layoutMultiLine(const MTextData& data,
                                        const DmMTextAst& ast,
                                        const DmTextLayoutStyle& style,
                                        DmTypedId<DmLineType> continuousLineTypeId,
                                        DmFontManager* fontManager = nullptr);

    /// @brief 解析并排版多行文字控制串（按 DmTextStyle 解析字体）
    static DmTextLayout layoutMultiLineString(const MTextData& data,
                                              const DmTextStyle* style,
                                              DmTypedId<DmLineType> continuousLineTypeId,
                                              DmFontManager* fontManager = nullptr);

    /// @brief 解析并排版多行文字控制串（直接使用纯值样式）
    static DmTextLayout layoutMultiLineString(const MTextData& data,
                                              const DmTextLayoutStyle& style,
                                              DmTypedId<DmLineType> continuousLineTypeId,
                                              DmFontManager* fontManager = nullptr);
};

#endif // DMTEXTLAYOUTENGINE_H
