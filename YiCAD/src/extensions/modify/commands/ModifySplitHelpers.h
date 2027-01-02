/**
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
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

/// @file ModifySplitHelpers.h
/// @brief 修改扩展内部共用的打断/修剪编辑态判断、预览着色与事务提交辅助

#ifndef MODIFYSPLITHELPERS_H
#define MODIFYSPLITHELPERS_H

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "DmColor.h"
#include "DmCurve.h"
#include "DmDocument.h"
#include "DmEntity.h"
#include "DmPen.h"
#include "EntityTable.h"
#include "Transaction.h"

/// @brief 打断或修剪预览时待删除段的灰色
inline const DmColor kRemovedPreviewColor(70, 70, 70);

/// @brief 判断实体在当前编辑态下是否支持打断/修剪
/// @param e 待检查的实体指针
/// @return 未锁定、可见且几何支持打断/修剪时返回 true
inline bool isEditableSplitEntity(const DmEntity* e)
{
    const auto* curve = yicad_dynamic_cast<const DmCurve>(e);
    return curve && !curve->isLocked() && curve->isVisible() && curve->canSplit();
}

/// @brief 判断实体在当前编辑态下是否支持单点打断
/// @param e 待检查的实体指针
/// @return 未锁定、可见且几何支持单点打断时返回 true
inline bool isEditableSplitAtPointEntity(const DmEntity* e)
{
    const auto* curve = yicad_dynamic_cast<const DmCurve>(e);
    return curve && !curve->isLocked() && curve->isVisible() && curve->canSplitAtPoint();
}

/// @brief 为预览中的待删除段应用灰色画笔，同时保留源实体的线宽、线型与图层
/// @param removed 待着色的待删除预览段
/// @param source 源实体
inline void applyRemovedPreviewPen(DmEntity& removed, const DmEntity& source)
{
    const DmPen srcPen = source.getPen(false);
    removed.setPen(DmPen(kRemovedPreviewColor, srcPen.getWidth(), srcPen.getLineType()));
    removed.setLayer(source.getLayer(false));
}

/// @brief 在单个事务中提交打断或修剪后的实体替换结果
/// @param doc 目标文档；为空时忽略
/// @param txName 事务名称（撤销显示文案）
/// @param target 被替换的原实体；为空时忽略
/// @param remaining 保留段列表，调用后会清空并转移所有权给文档
inline void commitSplitReplacement(DmDocument* doc,
                                   const std::string& txName,
                                   DmEntity* target,
                                   std::vector<std::unique_ptr<DmEntity>>& remaining)
{
    if (!doc || !target)
    {
        return;
    }

    Transaction t(txName, doc);
    t.start();
    EntityTable* table = doc->activeSpace();
    if (!remaining.empty() && remaining.front() && target->getEntityType() == remaining.front()->getEntityType())
    {
        // 关键时序：必须先 startModify 拍下旧几何快照，再调用 copyGeometryFrom，否则 Undo 失效
        table->startModify(target);
        (void)target->copyGeometryFrom(*remaining.front());
        for (std::size_t i = 1; i < remaining.size(); ++i)
        {
            if (remaining[i])
            {
                table->add(remaining[i].release());
            }
        }
        remaining.clear();
    }
    else
    {
        // 例如 DmCircle 拆成 DmArc（类型不同），或整条实体被完全删去（remaining 为空）
        table->remove(target);
        for (auto& seg : remaining)
        {
            if (seg)
            {
                table->add(seg.release());
            }
        }
        remaining.clear();
    }
    t.commit();
}

#endif // MODIFYSPLITHELPERS_H
