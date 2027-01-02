/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file ModifyTrimCommand.cpp
/// @brief 修剪命令 ext.modify.trim，取代原 ActionModifyTrim：先逐个选边界实体，小键盘回车后
///        逐个点选要剪掉的部分，再按小键盘回车结束
///
/// 命令没有选项条，只在本文件里定义；工具的事件处理从原 Action 机械改写而来。

#include <algorithm>
#include <memory>
#include <vector>

#include <QCoreApplication>
#include <QKeyEvent>
#include <QMouseEvent>

#include "BasePlaceTool.h"
#include "CommandPreview.h"
#include "CurveTrim.h"
#include "ModifyCommands.h"
#include "GeInterop.h"
#include "ModifySplitHelpers.h"
#include "HostUiService.h"
#include "HiddenSet.h"
#include "HighlightSet.h"
#include "IDocumentView.h"
#include "ISnapService.h"
#include "PlaceCommand.h"

namespace
{
/// @brief 修剪命令；交互由 ModifyTrimTool 驱动
class ModifyTrimCommand : public PlaceCommand
{
    Q_DECLARE_TR_FUNCTIONS(ModifyTrimCommand)

protected:
    std::unique_ptr<BasePlaceTool> createTool() override;
};

/// @brief 修剪工具：选边界实体，再逐个修剪
class ModifyTrimTool : public BasePlaceTool
{
public:
    /// @brief 交互状态
    enum Status
    {
        ChooseLimitEntity, ///< 选择限制边界实体
        ChooseTrimEntity   ///< 选择要修剪的实体
    };

    ModifyTrimTool(ModifyTrimCommand& command, DmDocument* doc, IDocumentView* view)
        : BasePlaceTool(command, doc, view)
        , m_command(command)
    {
    }

    std::optional<DM::CursorType> getCursor() const override { return DM::SelectCursor; }

protected:
    void updateHints() override;
    void onMouseMove(QMouseEvent* e) override;
    void onMouseRelease(QMouseEvent* e) override;
    void onKeyPress(QKeyEvent* e) override;

    void onFinish() override
    {
        // 高亮与临时隐藏由视图在命令结束时清空
        restoreEntityUnderCursor();
        view()->redraw();
    }

private:
    /// @brief 回到某一状态（原 init(status)）；status < 0 时结束命令
    void init(int s)
    {
        if (s < 0)
        {
            command().finish();
            return;
        }
        restoreEntityUnderCursor();
        restart(s);
    }

    /// @brief 预览修剪时临时隐藏了光标下的实体；离开这一步前恢复显示
    /// @details 原先改实体的可见性再要求画布整图重建，现在放进视图的临时隐藏集（RENDER_PLAN.md 第 4.3.9 节，P18），
    ///          实体本身一直可见，捕捉照常能拾取到它
    void restoreEntityUnderCursor()
    {
        if (status() == ChooseTrimEntity && m_entUnderCursor)
        {
            command().hidden()->remove(m_entUnderCursor);
        }
    }

    void trigger();
    void highlightLimitingEntities();

    ModifyTrimCommand& m_command;
    std::vector<DmEntity*> m_seleltedEnts; ///< 选择的实体，作为求交的边界
    DmEntity* m_entToTrim = nullptr;       ///< 待修剪的实体
    DmEntity* m_entUnderCursor = nullptr;  ///< 当前鼠标下的实体
    DmVector m_trimPt;                     ///< 确认修剪时，鼠标点下的位置
};

/// @brief 执行修剪操作
///
/// 使用选中的边界实体对目标实体执行修剪，
/// 修剪点由 m_trimPt 指定。
void ModifyTrimTool::trigger()
{
    if (!m_seleltedEnts.empty() && m_entToTrim != nullptr)
    {
        CurveTrimResult result;
        if (CurveTrim::trim(m_seleltedEnts, m_entToTrim, toGePoint3d(m_trimPt), result))
        {
            commitSplitReplacement(document(),
                                   ModifyTrimCommand::tr("Trim").toStdString(),
                                   m_entToTrim,
                                   result.remaining);
            std::erase(m_seleltedEnts, m_entToTrim);
            m_entToTrim = nullptr;
            m_trimPt = {};
            m_entUnderCursor = nullptr;
            // 被修剪掉的边界已移出边界列表，重新同步高亮集
            highlightLimitingEntities();
        }

        updateHints();
    }
}

void ModifyTrimTool::onMouseMove(QMouseEvent* e)
{
    DmVector mouse = toDmVector(view()->toGraph(e->pos().x(), e->pos().y()));
    DmEntity* se = snapper()->catchEntity(e);

    switch (status())
    {
        case ChooseLimitEntity:
        {
            // 如果与上次选择的实体一样，不做操作
            if ((se != nullptr) && (se == m_entUnderCursor))
            {
                break;
            }

            // 上次鼠标移动时，下面没有点击选择的实体，这个实体需要还原为不高亮
            if ((nullptr != m_entUnderCursor) && (std::find(m_seleltedEnts.begin(), m_seleltedEnts.end(), m_entUnderCursor) == m_seleltedEnts.end()))
            {
                command().highlight()->remove(m_entUnderCursor);
            }

            // 设置当前光标下的实体
            m_entUnderCursor = se;
            command().highlight()->add(m_entUnderCursor);
        }
            break;

        case ChooseTrimEntity:
        {
            // 上次光标下的实体与现在不同，恢复显示
            if (m_entUnderCursor && (m_entUnderCursor != se))
            {
                command().hidden()->remove(m_entUnderCursor);
            }

            m_entUnderCursor = se;
            m_command.preview().clear();

            if (nullptr != m_entUnderCursor)
            {
                DmVector pointOnEnt = toDmVector(m_entUnderCursor->getNearestPointOnEntity(toGePoint3d(mouse)));
                CurveTrimResult result;
                if (CurveTrim::trim(m_seleltedEnts, m_entUnderCursor, toGePoint3d(pointOnEnt), result))
                {
                    // 原实体换成修剪后的预览
                    command().hidden()->add(m_entUnderCursor);

                    if (result.removed)
                    {
                        applyRemovedPreviewPen(*result.removed, *m_entUnderCursor);
                        m_command.preview().entities().addEntity(result.removed.release());
                    }

                    for (auto& seg : result.remaining)
                    {
                        if (seg)
                        {
                            m_command.preview().entities().addEntity(seg.release());
                        }
                    }
                }
            }

            m_command.preview().draw();
        }
            break;

        default:
            break;
    }
}

void ModifyTrimTool::onMouseRelease(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton)
    {
        DmVector mouse = toDmVector(view()->toGraph(e->pos().x(), e->pos().y()));
        DmEntity* se = snapper()->catchEntity(e);

        switch (status())
        {
            case ChooseLimitEntity:
            {
                if ((se != nullptr) && (m_seleltedEnts.end() == std::find(m_seleltedEnts.begin(), m_seleltedEnts.end(), se)))
                {
                    command().highlight()->add(se);
                    m_seleltedEnts.emplace_back(se);
                }
            }
                break;

            case ChooseTrimEntity:
            {
                if (nullptr != se)
                {
                    DmVector pointOnEnt = toDmVector(se->getNearestPointOnEntity(toGePoint3d(mouse)));
                    m_entToTrim = se;
                    command().hidden()->remove(m_entToTrim);
                    m_trimPt = pointOnEnt;
                    trigger();
                    m_command.preview().clear();
                    m_command.preview().draw();
                }
            }
                break;

            default:
                break;
        }
    }
    else if (e->button() == Qt::RightButton)
    {
        m_command.preview().clear();
        init(status() - 1);
    }
    else
    {
        // 其他按钮不做处理
    }
}

void ModifyTrimTool::updateHints()
{
    switch (status())
    {
        case ChooseLimitEntity:
            HOSTUISERVICE->updateMouseWidget(ModifyTrimCommand::tr("Select entitys"), ModifyTrimCommand::tr("Back"));
            break;

        case ChooseTrimEntity:
            HOSTUISERVICE->updateMouseWidget(ModifyTrimCommand::tr("Select entity to be cut"), ModifyTrimCommand::tr("Back"));
            break;

        default:
            HOSTUISERVICE->updateMouseWidget();
            break;
    }
}

void ModifyTrimTool::onKeyPress(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Enter)
    {
        if (status() == ChooseLimitEntity)
        {
            setStatus(ChooseTrimEntity);
            // 选边界时光标下还没点选的实体不再高亮
            highlightLimitingEntities();
        }
        else if (status() == ChooseTrimEntity)
        {
            // 结束命令
            init(ChooseLimitEntity - 1);
        }
        else
        {
            // 其他状态下不处理 Enter 键
        }
    }

    // 与原 ActionInterface::keyPressEvent 一样不接受该键
    e->ignore();
}

/// @brief 让高亮集只含边界实体：去掉选边界时悬停的实体，以及已被修剪掉、移出边界列表的实体
void ModifyTrimTool::highlightLimitingEntities()
{
    HighlightSet* highlight = command().highlight();
    highlight->clear();
    for (auto ent : m_seleltedEnts)
    {
        highlight->add(ent);
    }
}

std::unique_ptr<BasePlaceTool> ModifyTrimCommand::createTool()
{
    return std::make_unique<ModifyTrimTool>(*this, document(), view());
}

}  // namespace

ExclusiveCommandFactory ModifyCommands::trim()
{
    return exclusiveCommandFactory<ModifyTrimCommand>();
}
