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

/// @file EditPasteCommand.cpp
/// @brief 粘贴命令 ext.edit.paste，取代原 ActionEditPaste：指定参考点，把剪贴板的实体
///        （连同文档里缺少的、实体用到的图层、线型、样式与块，按单位换算）放进文档，然后结束

#include <cmath>
#include <memory>

#include <QCoreApplication>
#include <QMouseEvent>

#include "BasePlaceTool.h"
#include "CommandPreview.h"
#include "EditCommands.h"
#include "DmClipboard.h"
#include "DmDocument.h"
#include "DmEntity.h"
#include "DmDocumentTransfer.h"
#include "DmUnits.h"
#include "EntityTable.h"
#include "GeInterop.h"
#include "HostUiService.h"
#include "IDocumentView.h"
#include "ISnapService.h"
#include "PlaceCommand.h"
#include "SelectionSet.h"
#include "Transaction.h"

namespace
{
/// @brief 粘贴命令；交互由 EditPasteTool 驱动
class EditPasteCommand : public PlaceCommand
{
    Q_DECLARE_TR_FUNCTIONS(EditPasteCommand)

public:
    /// @brief 预览剪贴板内容放在参考点处
    ///
    /// 预览改归本文档，同名的图层、样式与块用本文档的，与提交的结果一致；本文档没有的仍用剪贴板里的，
    /// 预览不能往文档里加东西
    void previewPaste(const DmVector& targetPoint)
    {
        preview().clear();
        DmDocument* clipDoc = DMCLIPBOARD->getDocument();
        Preview& entities = preview().entities();
        for (DmEntity* src : *clipDoc->modelSpace())
        {
            if (src && !src->isErased())
            {
                entities.addCloneOf(src);
            }
        }
        if (document())
        {
            DmDocumentTransfer transfer(*document(), DmDocumentTransfer::Missing::KeepSource);
            for (DmEntity* e : *entities.getEntityContainer())
            {
                e->transferTo(transfer);
            }
        }
        entities.move(targetPoint);
        if (document())
        {
            double const f = DmUnits::convert(1.0, clipDoc->getUnit(), document()->getUnit());
            entities.getEntityContainer()->scale(toGePoint3d(targetPoint), GeVector3d(f, f, 1.0));
        }
        preview().draw();
    }

    /// @brief 把剪贴板内容放在参考点处，然后结束命令（剪贴板为空时直接结束）
    void commitPaste(const DmVector& targetPoint)
    {
        preview().clear();
        if (DMCLIPBOARD->count() == 0)
        {
            finish();
            return;
        }

        Transaction t(tr("Paste").toStdString(), document());
        t.start();
        auto entTable = document()->activeSpace();
        DmDocument* clipDoc = DMCLIPBOARD->getDocument();
        double factor = DmUnits::convert(1.0, clipDoc->getUnit(), document()->getUnit());
        // 同名的图层、样式与块用本文档的，不改动它们；本文档没有的，只把粘贴的实体用到的复制进来，随事务撤销
        DmDocumentTransfer transfer(*document(), DmDocumentTransfer::Missing::AddWithUndo);
        for (auto src : *clipDoc->modelSpace())
        {
            if (!src || src->isErased())
            {
                continue;
            }
            DmEntity* clone = src->clone();
            clone->resetId();
            clone->transferTo(transfer);
            clone->move(toGeVector3d(targetPoint));
            if (std::fabs(factor - 1.0) > DM_TOLERANCE)
            {
                clone->scale(toGePoint3d(targetPoint), GeVector3d(factor, factor, 1.0));
            }
            entTable->add(clone);
        }
        t.commit();
        finish();
    }

protected:
    std::unique_ptr<BasePlaceTool> createTool() override;
};

/// @brief 粘贴工具：只有一步
class EditPasteTool : public BasePlaceTool
{
public:
    EditPasteTool(EditPasteCommand& command, DmDocument* doc, IDocumentView* view)
        : BasePlaceTool(command, doc, view)
        , m_command(command)
    {
        // 原 ActionEditPaste 没有设置 Action 类型，结束时不复位正交零点
        setResetsOrthogonalOnFinish(false);
    }

protected:
    void updateHints() override
    {
        if (status() == 0)
        {
            HOSTUISERVICE->updateMouseWidget(EditPasteCommand::tr("Set reference point"),
                                                EditPasteCommand::tr("Cancel"));
        }
        else
        {
            HOSTUISERVICE->updateMouseWidget();
        }
    }

    void onMouseMove(QMouseEvent* e) override
    {
        if (status() == 0)
        {
            m_command.previewPaste(toDmVector(snapper()->snapPoint(e)));
        }
    }

    void onMouseRelease(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton)
        {
            onCoordinate(toDmVector(snapper()->snapPoint(e)));
        }
        else if (e->button() == Qt::RightButton)
        {
            stepBack();
        }
    }

    void onCoordinate(const DmVector& pos) override { m_command.commitPaste(pos); }

private:
    EditPasteCommand& m_command;
};

std::unique_ptr<BasePlaceTool> EditPasteCommand::createTool()
{
    return std::make_unique<EditPasteTool>(*this, document(), view());
}

}  // namespace

ExclusiveCommandFactory EditCommands::paste()
{
    return exclusiveCommandFactory<EditPasteCommand>();
}
