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

/// @file IMTextEditHost.h
/// @brief 多行文字编辑内部撤销命令所需的最小宿主接口（阶段 3 过渡接口，阶段 5 移除）

#ifndef IMTEXTEDITHOST_H
#define IMTEXTEDITHOST_H

#include "DmVector.h"

class DmChar;
class QString;

/// @brief 多行文字编辑内部命令（MTextEditCmd 子类）依赖的宿主抽象
class IMTextEditHost
{
public:
    virtual ~IMTextEditHost() = default;

    /// @brief 读取当前选区的 4 个字符缝隙端点
    virtual void getSelectionBounds(DmChar*& beginPre, DmChar*& beginPost,
                                    DmChar*& endPre, DmChar*& endPost) const = 0;

    /// @brief 写入当前选区的 4 个字符缝隙端点
    virtual void setSelectionBounds(DmChar* beginPre, DmChar* beginPost,
                                    DmChar* endPre, DmChar* endPost) = 0;

    /// @brief 按前后字符格式创建新字符（例如换行符）
    virtual DmChar* createChar(QString& charStr, const DmChar* preChar, const DmChar* postChar) = 0;

    /// @brief 获取编辑框右下角世界坐标
    virtual DmVector getRightBottom() const = 0;

    /// @brief 设置编辑框右下角世界坐标
    virtual void setRightBottom(const DmVector& rightBottom) = 0;

    /// @brief 通知宿主编辑框边界已变化，需要刷新界面或叠层
    virtual void onBoundsChanged() = 0;
};

#endif  // IMTEXTEDITHOST_H
