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

/// @file DmMemento.h
/// @brief 纯内存对象状态备忘录基类与公共快照结构（与磁盘持久化流完全解耦）

#ifndef DMMEMENTO_H
#define DMMEMENTO_H

#include <cstddef>
#include <map>
#include <memory>
#include <utility>

#include <QString>

#include "Datamodel.h"
#include "DmObjectId.h"
#include "DmPen.h"

class DmLayer;

/// @brief 纯内存对象状态备忘录基类（Undo/Redo 专用，不走 saveStream）
struct IDmMemento
{
    virtual ~IDmMemento() = default;

    /// @brief 估算当前备忘录占用的堆内存字节数（供按内存上限淘汰历史时统计）
    virtual std::size_t memoryBytes() const { return sizeof(*this); }
};

/// @brief DmObject 基类公共状态快照（不含 ID、文档指针、删除标记与修订号）
struct DmObjectBaseState
{
    std::map<QString, QString> userVars; ///< 对象扩展属性集合（XData）
};

/// @brief DmEntity 基类公共属性快照（跨表引用统一保存强类型 DmTypedId，重命名与撤销均安全）
struct DmEntityBaseState
{
    DmObjectBaseState objectBase;                  ///< 基类 DmObject 状态快照（含 XData）
    bool visible = true;                           ///< 实体自身可见性
    bool processed = false;                        ///< 算法处理标记
    DmTypedId<DmLayer> layerId;                    ///< 图层强类型 ID（空表示无图层或继承外层）
    DmPen pen;                                     ///< 实体画笔（含强类型线型 ID 与有效性标记）
    double lineTypeScale = 1.0;                    ///< 实体线型比例
};

/// @brief 泛型数据备忘录模板：适用于持有单一值语义 Data 结构的实体与表记录
template <typename BaseState, typename DataT>
struct DmDataMemento final : IDmMemento
{
    BaseState base;
    DataT data;

    DmDataMemento(BaseState b, DataT d)
        : base(std::move(b))
        , data(std::move(d))
    {
    }

    std::size_t memoryBytes() const override { return sizeof(*this); }
};

#endif // DMMEMENTO_H
