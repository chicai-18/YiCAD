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

/// @file CurveTrim.cpp
/// @brief 曲线修剪与两点打断的无状态纯几何算法实现

#include "CurveTrim.h"

#include <cstddef>
#include <iterator>
#include <utility>

#include "DmCurve.h"
#include "DmEntityContainer.h"
#include "Information.h"

namespace
{
/// @brief 计算容器内各子实体与给定实体的交点并追加到 sol
/// @param container 实体容器
/// @param ent 待求交实体
/// @param sol 输出交点集合
void getIntersectionOfContainer(const DmEntityContainer* container,
                                const DmEntity* ent,
                                DmVectorSolutions& sol)
{
    if (!container || !ent)
    {
        return;
    }

    for (DmEntity* subEnt : *container)
    {
        if (!subEnt || subEnt == ent)
        {
            continue;
        }
        DmVectorSolutions subSol = Information::getIntersection(subEnt, ent, true);
        if (subSol.size() > 0)
        {
            sol.push_back(subSol);
        }
    }
}
}  // namespace

bool CurveTrim::trim(std::span<DmEntity* const> boundaries,
                     const DmEntity* target,
                     const DmVector& pickPoint,
                     CurveTrimResult& out)
{
    out.remaining.clear();
    out.removed.reset();

    const auto* targetCurve = yicad_dynamic_cast<const DmCurve>(target);
    if (!targetCurve || !pickPoint.valid || targetCurve->isLocked() || !targetCurve->isVisible() || !targetCurve->canSplit())
    {
        return false;
    }

    DmVectorSolutions sol;
    for (DmEntity* ent : boundaries)
    {
        if (!ent || ent == target)
        {
            continue;
        }

        if (ent->isContainer() && target->isContainer())
        {
            const auto* boundaryContainer = static_cast<const DmEntityContainer*>(ent);
            const auto* targetContainer = static_cast<const DmEntityContainer*>(target);
            for (DmEntity* subEnt : *boundaryContainer)
            {
                getIntersectionOfContainer(targetContainer, subEnt, sol);
            }
        }
        else if (ent->isContainer())
        {
            getIntersectionOfContainer(static_cast<const DmEntityContainer*>(ent), target, sol);
        }
        else if (target->isContainer())
        {
            getIntersectionOfContainer(static_cast<const DmEntityContainer*>(target), ent, sol);
        }
        else
        {
            DmVectorSolutions subSol = Information::getIntersection(ent, target, true);
            if (subSol.size() > 0)
            {
                sol.push_back(subSol);
            }
        }
    }

    sol.distinct();
    if (sol.size() == 0)
    {
        return false;
    }

    double maxDist = DM_MAXDOUBLE;
    const DmVector mouseOnEnt = target->getNearestPointOnEntity(pickPoint, true, &maxDist, nullptr);
    if (!mouseOnEnt.valid)
    {
        return false;
    }

    const std::vector<DmVector>& intersectPts = sol.getVector();
    std::vector<std::unique_ptr<DmEntity>> splitEntities;
    if (intersectPts.size() >= 2)
    {
        targetCurve->splitBetween(intersectPts[0], intersectPts[1], splitEntities);
        std::size_t nextIdx = 2;

        // distinct() 经 KDTree 重排后，开曲线的两个端点可能落在前两位导致 splitBetween 失败，此时向后寻找首个可用内点切分
        if (splitEntities.empty() && targetCurve->canSplitAtPoint())
        {
            for (; nextIdx < intersectPts.size(); ++nextIdx)
            {
                if (targetCurve->splitAt(intersectPts[nextIdx], splitEntities) && !splitEntities.empty())
                {
                    ++nextIdx;
                    break;
                }
            }
        }

        if (!splitEntities.empty())
        {
            for (std::size_t k = nextIdx; k < intersectPts.size(); ++k)
            {
                for (std::size_t idx = 0; idx < splitEntities.size(); ++idx)
                {
                    if (!splitEntities[idx])
                    {
                        continue;
                    }
                    auto* segCurve = yicad_dynamic_cast<DmCurve>(splitEntities[idx].get());
                    std::vector<std::unique_ptr<DmEntity>> subSegs;
                    if (segCurve && segCurve->splitAt(intersectPts[k], subSegs) && !subSegs.empty())
                    {
                        splitEntities[idx] = std::move(subSegs[0]);
                        if (subSegs.size() > 1)
                        {
                            splitEntities.insert(
                                splitEntities.begin() + static_cast<std::ptrdiff_t>(idx + 1),
                                std::make_move_iterator(subSegs.begin() + 1),
                                std::make_move_iterator(subSegs.end()));
                        }
                        break;
                    }
                }
            }
        }
    }
    else
    {
        targetCurve->splitAt(intersectPts[0], splitEntities);
    }

    if (splitEntities.empty())
    {
        return false;
    }

    const DmCurve* deleteSeg = nullptr;
    for (const auto& seg : splitEntities)
    {
        if (seg && seg->isPointOnEntity(mouseOnEnt))
        {
            deleteSeg = yicad_dynamic_cast<const DmCurve>(seg.get());
            break;
        }
    }
    if (!deleteSeg)
    {
        return false;
    }

    const DmVector delBegin = deleteSeg->getStartpoint();
    const DmVector delEnd = deleteSeg->getEndpoint();
    splitEntities.clear();

    // 仅以待删段的两端对原实体重新打断，避免未删除侧被其他交点切碎
    std::vector<std::unique_ptr<DmEntity>> finalPieces;
    if (!targetCurve->splitBetween(delBegin, delEnd, finalPieces) || finalPieces.empty())
    {
        return false;
    }

    for (auto& seg : finalPieces)
    {
        if (!seg)
        {
            continue;
        }
        if (!out.removed && seg->isPointOnEntity(mouseOnEnt))
        {
            out.removed = std::move(seg);
        }
        else
        {
            out.remaining.push_back(std::move(seg));
        }
    }

    if (!out.removed)
    {
        out.remaining.clear();
        return false;
    }

    return true;
}

bool CurveTrim::breakBetween(const DmEntity* target,
                             const DmVector& firstCoord,
                             const DmVector& secondCoord,
                             CurveTrimResult& out)
{
    out.remaining.clear();
    out.removed.reset();

    const auto* targetCurve = yicad_dynamic_cast<const DmCurve>(target);
    if (!targetCurve || targetCurve->isLocked() || !targetCurve->isVisible() || !targetCurve->canSplit())
    {
        return false;
    }
    if (!firstCoord.valid || !secondCoord.valid || firstCoord.distanceTo(secondCoord) < DM_TOLERANCE)
    {
        return false;
    }

    std::vector<std::unique_ptr<DmEntity>> pieces;
    if (!targetCurve->splitBetween(firstCoord, secondCoord, pieces) || pieces.empty())
    {
        return false;
    }

    // 闭合曲线（圆、闭合椭圆、闭合样条）约定 pieces[0] 为待删段，其余为保留段
    if (!targetCurve->canSplitAtPoint())
    {
        if (pieces.size() < 2 || !pieces[0])
        {
            return false;
        }
        out.removed = std::move(pieces[0]);
        for (std::size_t i = 1; i < pieces.size(); ++i)
        {
            if (pieces[i])
            {
                out.remaining.push_back(std::move(pieces[i]));
            }
        }
        return true;
    }

    for (auto& seg : pieces)
    {
        if (!seg)
        {
            continue;
        }
        if (!out.removed && seg->isPointOnEntity(firstCoord) && seg->isPointOnEntity(secondCoord))
        {
            out.removed = std::move(seg);
        }
        else
        {
            out.remaining.push_back(std::move(seg));
        }
    }

    if (!out.removed)
    {
        out.remaining.clear();
        return false;
    }

    return true;
}
