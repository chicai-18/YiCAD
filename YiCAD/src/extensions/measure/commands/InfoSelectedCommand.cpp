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

/// @file InfoSelectedCommand.cpp
/// @brief 选中实体信息：即时命令 ext.measure.selected，取代原 ActionInfoSelected
///
/// 在命令行输出每个选中实体的类型、ID、图层，样条另列节点与控制点。

#include <QCoreApplication>

#include "MeasureCommands.h"
#include "DmCustomEntity.h"
#include "DmLayer.h"
#include "DmSpline.h"
#include "GeInterop.h"
#include "HostUiService.h"
#include "IDocumentView.h"
#include "SelectionSet.h"

/// @brief 选中实体信息的实现；只提供翻译上下文与静态方法，没有命令对象
class InfoSelectedCommand
{
    Q_DECLARE_TR_FUNCTIONS(InfoSelectedCommand)

public:
    /// @brief 在命令行输出选中实体的信息
    /// @param selection 文档的选择集；为空（没有打开的图纸）时什么也不做
    /// @param view 视图；可为空
    static void run(const SelectionSet* selection, IDocumentView* view)
    {
        if (!selection)
        {
            return;
        }
        QString str;
        for (auto e : selection->entities())
        {
            getInfo(e, str);
            str.append("\n");
        }
        HOSTUISERVICE->commandMessage(str);
        // 原 ActionInfoSelected 设置了 Action 类型，结束时复位正交零点
        if (view)
        {
            view->setOrthogonalZero(GePoint3d::kOrigin);
        }
    }

private:
    /// @brief 获取实体信息
    /// @param e 实体指针
    /// @param info 输出信息字符串
    static void getInfo(const DmEntity* e, QString& info)
    {
        // 基本信息
        info.append(tr("Type: "));
        if (e->getEntityType() == DM::EntityCustom)
        {
            info.append(static_cast<const DmCustomEntity*>(e)->className());
        }
        else
        {
            info.append(QString::fromUtf8(e->getTypeId().getName()));
        }
        info.append("\n");
        info.append(tr("ID: "));
        info.append(QString::fromStdString(e->getId().handle().toHexString()));
        info.append("\n");
        info.append(tr("Layer: "));
        DmLayer* layer = e->getLayer(false);
        if (layer)
        {
            info.append(layer->getName());
        }
        else
        {
            info.append("NULL");
        }
        info.append("\n");

        // 针对不同的实体类型，获得不同的信息
        switch (e->getEntityType())
        {
        case DM::EntitySpline:
            getInfoForSpline(static_cast<const DmSpline*>(e), info);
            break;
        default:
            break;
        }
    }

    /// @brief 格式化向量信息
    /// @param vec 向量
    /// @param info 输出信息字符串
    static void infoVector(const DmVector& vec, QString& info)
    {
        info.append("(");
        info.append(QString::number(vec.x, 'f'));
        info.append(", ");
        info.append(QString::number(vec.y, 'f'));
        info.append(")");
    }

    /// @brief 获取样条曲线专用信息
    /// @param spline 样条曲线指针
    /// @param info 输出信息字符串
    static void getInfoForSpline(const DmSpline* spline, QString& info)
    {
        const DmVector startPt = toDmVector(spline->getStartpoint());
        const DmVector endPt = toDmVector(spline->getEndpoint());
        auto knots = spline->getKnots();
        int knotCount = static_cast<int>(knots.size());
        const auto ctrlPts = toDmVectors(spline->getControlPoints());
        int ctrlPtCount = static_cast<int>(ctrlPts.size());

        info.append(tr("start point: "));
        infoVector(startPt, info);
        info.append("\n");
        info.append(tr("end point: "));
        infoVector(endPt, info);
        info.append("\n");
        info.append(tr("knots count: "));
        info.append(QString::number(knotCount));
        info.append("\n");
        info.append(tr("knots: "));
        for (int i = 0; i < knotCount; i++)
        {
            info.append(QString::number(knots.at(i)));
            if (i != knotCount - 1)
            {
                info.append(", ");
            }
        }
        info.append("\n");

        info.append(tr("control point count: "));
        info.append(QString::number(ctrlPtCount));
        info.append("\n");
        info.append(tr("control points: "));
        for (int i = 0; i < ctrlPtCount; i++)
        {
            infoVector(ctrlPts.at(i), info);
            if (i != ctrlPtCount - 1)
            {
                info.append(", ");
            }
        }
    }
};

InstantCommand MeasureCommands::selected()
{
    return [](const CommandContext& ctx) { InfoSelectedCommand::run(ctx.selection, ctx.view); };
}
