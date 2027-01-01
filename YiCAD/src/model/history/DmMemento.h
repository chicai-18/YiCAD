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
#include "DmColor.h"
#include "DmObjectId.h"

class DmLayer;
class DmLineType;
class DmTextStyle;
class DmDimensionStyle;

/// @brief 纯内存对象状态备忘录基类（Undo/Redo 专用，不走 saveStream）
struct IDmMemento
{
    virtual ~IDmMemento() = default;

    /// @brief 估算当前备忘录占用的堆内存字节数（供按内存上限淘汰历史时统计）
    virtual std::size_t memoryBytes() const { return sizeof(*this); }
};

/// @brief DmObject 基类公共状态快照（不含 ID、文档指针、删除标记与修订号；S3 阶段承接上移的 XData）
struct DmObjectBaseState
{
};

/// @brief 跨表对象引用：优先按稳定 DmObjectId 在文档中还原，从未入文档的独立/静态对象回退 fallback
template <typename T>
struct DmObjectRef
{
    DmObjectId id;
    T* fallback = nullptr;

    DmObjectRef() = default;
    DmObjectRef(DmObjectId objectId, T* objectFallback)
        : id(std::move(objectId))
        , fallback(objectFallback)
    {
    }
};

/// @brief 根据对象指针构造跨表引用
/// @param ptr 目标对象指针，可为空
/// @return 携带稳定 DmObjectId 与回退指针的引用结构
template <typename T>
inline DmObjectRef<T> makeDmObjectRef(T* ptr)
{
    if (!ptr)
    {
        return DmObjectRef<T>();
    }
    return DmObjectRef<T>(ptr->getId(), ptr);
}

/// @brief 标注、引线与标注样式共用的三项跨表引用
struct DmDimStyleRefs
{
    DmObjectRef<DmTextStyle> textStyle;
    DmObjectRef<DmLineType> dimLineType;
    DmObjectRef<DmLineType> boundLineType;
};

/// @brief DmEntity 基类公共属性快照（跨表引用统一保存 DmObjectId，重命名与撤销均安全）
struct DmEntityBaseState
{
    bool visible = true;                           ///< 实体自身可见性
    bool processed = false;                        ///< 算法处理标记
    DmObjectId layerId;                            ///< 图层 ID（空表示无图层或未入文档）
    DmLayer* layerFallback = nullptr;              ///< 从未入文档时的图层回退指针
    DmColor color;                                 ///< 画笔颜色
    DM::LineWidth lineWidth = DM::WidthByLayer;    ///< 画笔线宽
    DmObjectId lineTypeId;                         ///< 线型 ID（空表示随块/无指定或静态线型）
    DmLineType* lineTypeFallback = nullptr;        ///< 从未入文档时的线型回退指针（如静态 Continuous）
    bool penInvalid = false;                       ///< 画笔是否无效（!DmPen::isValid()）
    double lineTypeScale = 1.0;                    ///< 实体线型比例
    std::map<QString, QString> userVars;           ///< 实体扩展属性集合（XData）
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
