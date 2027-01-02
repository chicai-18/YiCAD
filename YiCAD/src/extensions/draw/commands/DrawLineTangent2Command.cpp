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

/// @file DrawLineTangent2Command.cpp
/// @brief 两圆公切线命令 ext.draw.line_tangent2，取代原 ActionDrawLineTangent2：
///        选两个圆、圆弧或椭圆，画最靠近鼠标的公切线

#include <cmath>
#include <memory>
#include <vector>

#include <QCoreApplication>
#include <QMouseEvent>

#include "DmCircle.h"
#include "DmArc.h"
#include "BasePlaceTool.h"
#include "CommandPreview.h"
#include "DrawCommands.h"
#include "DmDocument.h"
#include "DmEllipse.h"
#include "DmLine.h"
#include "EntityTable.h"
#include "GeUtility.h"
#include "HostUiService.h"
#include "HighlightSet.h"
#include "IDocumentView.h"
#include "ISnapService.h"
#include "Math2d.h"
#include "PlaceCommand.h"
#include "Transaction.h"

/// @brief 两圆公切线命令；交互由 DrawLineTangent2Tool 驱动
class DrawLineTangent2Command : public PlaceCommand
{
    Q_DECLARE_TR_FUNCTIONS(DrawLineTangent2Command)

public:
    /// @brief 预览切线
    void previewTangent(const LineData& data)
    {
        preview().clear();
        auto l = new DmLine(nullptr, data);
        l->setDocument(document());
        preview().entities().addEntity(l);
        preview().draw();
    }

    /// @brief 提交切线
    void commitTangent(const LineData& data)
    {
        preview().clear();
        DmEntity* newEntity = new DmLine(nullptr, data);
        newEntity->setDocument(document());
        Transaction t(tr("Create line tangent").toStdString(), document());
        t.start();
        document()->activeSpace()->add(newEntity);
        t.commit();
    }

protected:
    std::unique_ptr<BasePlaceTool> createTool() override;
};

namespace
{
/// @brief 圆心距离容差阈值
constexpr double DISTANCE_TOLERANCE = 1.0e-6;

/// @brief 两个圆、圆弧或椭圆的公切线中最靠近 coord 的一条；没有时返回空
/// @details 从原 ActionDrawLineTangent2::createTangent2 原样搬来
DmLine* createTangent2(const GePoint3d& coord, DmEntity* circle1Entity, DmEntity* circle2Entity)
{
    DmLine* ret = nullptr;
    GePoint3d circleCenter1 = GePoint3d::kOrigin;
    GePoint3d circleCenter2 = GePoint3d::kOrigin;
    double circleRadius1 = 0.0;
    double circleRadius2 = 0.0;

    // 检查给定实体是否有效
    if (!(circle1Entity && circle2Entity))
    {
        return nullptr;
    }
    if (!(GeUtility::isEntityArc(circle1Entity)
          && GeUtility::isEntityArc(circle2Entity)))
    {
        return nullptr;
    }

    std::vector<DmLine*> poss;
    LineData data;

    if (circle1Entity->getTypeId() == DmEllipse::getClassTypeId())
    {
        // 将椭圆移到第二个位置, 统一处理
        std::swap(circle1Entity, circle2Entity);
    }
    circleCenter1 = circle1Entity->getCenter().value_or(GePoint3d::kOrigin);
    circleRadius1 = circle1Entity->getRadius();
    circleCenter2 = circle2Entity->getCenter().value_or(GePoint3d::kOrigin);
    circleRadius2 = circle2Entity->getRadius();
    if (circle2Entity->getTypeId() != DmEllipse::getClassTypeId())
    {
        // 无椭圆情况: 两个都是圆
        // 创建所有可能的公切线

        const double startAngle = (circleCenter2 - circleCenter1).angle2d();
        const double dist1 = circleCenter1.distanceTo(circleCenter2);

        if (dist1 > DISTANCE_TOLERANCE)
        {
            // 外公切线
            const double dist2 = circleRadius2 - circleRadius1;
            if (dist1 > dist2)
            {
                const double endAngle = asin(dist2 / dist1);
                const double angt1 = startAngle + endAngle + M_PI_2;
                const double angt2 = startAngle - endAngle - M_PI_2;
                GeVector3d offs1 = GeVector3d::polar(circleRadius1, angt1);
                GeVector3d offs2 = GeVector3d::polar(circleRadius2, angt1);

                poss.push_back(new DmLine{
                    circleCenter1 + offs1,
                    circleCenter2 + offs2
                });

                offs1 = GeVector3d::polar(circleRadius1, angt2);
                offs2 = GeVector3d::polar(circleRadius2, angt2);

                poss.push_back(new DmLine{
                    circleCenter1 + offs1,
                    circleCenter2 + offs2
                });
            }

            // 内公切线
            const double dist3 = circleRadius2 + circleRadius1;
            if (dist1 > dist3)
            {
                const double angle3 = asin(dist3 / dist1);
                const double angt3 = startAngle + angle3 + M_PI_2;
                const double angt4 = startAngle - angle3 - M_PI_2;

                GeVector3d offs1 = GeVector3d::polar(circleRadius1, angt3);
                GeVector3d offs2 = GeVector3d::polar(circleRadius2, angt3);

                poss.push_back(new DmLine{
                    circleCenter1 - offs1,
                    circleCenter2 + offs2
                });

                offs1 = GeVector3d::polar(circleRadius1, angt4);
                offs2 = GeVector3d::polar(circleRadius2, angt4);

                poss.push_back(new DmLine{
                    circleCenter1 - offs1,
                    circleCenter2 + offs2
                });
            }
        }
    }
    else
    {
        // circle2Entity 是椭圆
        std::unique_ptr<DmEllipse> e2(
            static_cast<DmEllipse*>(circle2Entity->clone()));
        const GeVector3d m0 = circle1Entity->getCenter().value_or(GePoint3d::kOrigin).asVector();
        e2->move(-m0); // 将 circle1Entity 中心移到原点

        double a = 0.0;
        double b = 0.0;
        double a0 = 0.0;

        if (circle1Entity->getTypeId() != DmEllipse::getClassTypeId())
        {
            a = fabs(circle1Entity->getRadius());
            b = a;
            if (fabs(a) < DM_TOLERANCE)
            {
                return nullptr;
            }
        }
        else
        {
            DmEllipse* e1 = static_cast<DmEllipse*>(circle1Entity);
            a0 = e1->getAngle();
            e2->rotate(-a0); // e1 长轴沿 x 轴方向
            a = e1->getMajorRadius();
            b = e1->getRatio() * a;
            if (fabs(a) < DM_TOLERANCE || fabs(b) < DM_TOLERANCE)
            {
                return nullptr;
            }
        }
        GeVector3d factor1(1.0 / a, 1.0 / b, 1.0);
        // 将 circle1Entity 缩放到单位圆
        e2->scale(GePoint3d::kOrigin, factor1);
        factor1 = GeVector3d(a, b, 1.0);
        double a2 = e2->getAngle();
        e2->rotate(-a2);
        a = e2->getMajorP().x;
        b = a * e2->getRatio();
        const GePoint3d e2Center = e2->getCenter().value_or(GePoint3d::kOrigin);
        const GeVector3d v = e2Center.asVector();

        std::vector<double> m(0, 0.0);
        m.push_back(1.0 / (a * a));              // ma000
        m.push_back(1.0 / (b * b));              // ma000(第二项)
        m.push_back(v.y * v.y - 1.0);            // ma100
        m.push_back(v.x * v.y);                  // ma101
        m.push_back(v.x * v.x - 1.0);            // ma111
        m.push_back(2.0 * a * b * v.y);          // mb10
        m.push_back(2.0 * a * b * v.x);          // mb11
        m.push_back(a * a * b * b);              // mc1

        // 求解四次方程组, 获取公切线解集
        const GeVectorSolutions vs0 = Math2d::simultaneousQuadraticSolver(m);
        if (vs0.getNumber() < 1)
        {
            return nullptr;
        }
        for (const GePoint3d& vpecPt : vs0)
        {
            GeVector3d vpec = vpecPt.asVector();
            const GeVector3d vpe2 = e2Center.asVector()
                + GeVector3d(vpec.y / e2->getRatio(),
                             vpec.x * e2->getRatio(), 0.0);
            vpec.x *= -1.0;
            const GeVector3d vpe1 = vpe2 - vpec
                * (vpec.dot2d(vpe2) / vpec.length2dSq());

            DmLine* l = new DmLine{ GePoint3d(vpe1.x, vpe1.y, vpe1.z), GePoint3d(vpe2.x, vpe2.y, vpe2.z) };
            l->rotate(a2);
            l->scale(factor1);
            l->rotate(a0);
            l->move(m0);
            poss.push_back(l);
        }
    }

    // 寻找距离参考点最近的切线
    if (poss.size() < 1)
    {
        return nullptr;
    }
    double minDist = DM_MAXDOUBLE;
    double dist = 0.0;
    int idx = -1;
    for (size_t i = 0; i < poss.size(); ++i)
    {
        if (poss[i])
        {
            poss[i]->getNearestPointOnEntity(coord, false, &dist);
            if (dist < minDist)
            {
                minDist = dist;
                idx = static_cast<int>(i);
            }
        }
    }
    if (idx != -1)
    {
        LineData resultData = poss[idx]->getData();
        for (auto p : poss)
        {
            if (p)
            {
                delete p;
            }
        }
        ret = new DmLine(nullptr, resultData);
    }
    else
    {
        ret = nullptr;
    }

    return ret;
}

/// @brief 两圆公切线工具：选第一个圆，再选第二个圆
class DrawLineTangent2Tool : public BasePlaceTool
{
public:
    /// @brief 交互状态
    enum Status
    {
        SetCircle1, ///< 选择第一个圆或椭圆
        SetCircle2  ///< 选择第二个圆或椭圆
    };

    DrawLineTangent2Tool(DrawLineTangent2Command& command, DmDocument* doc, IDocumentView* view)
        : BasePlaceTool(command, doc, view)
        , m_command(command)
    {
    }

    std::optional<DM::CursorType> getCursor() const override { return DM::SelectCursor; }

protected:
    void updateHints() override
    {
        switch (status())
        {
        case SetCircle1:
            HOSTUISERVICE->updateMouseWidget(DrawLineTangent2Command::tr("Select first circle or ellipse"),
                                                DrawLineTangent2Command::tr("Cancel"));
            break;
        case SetCircle2:
            HOSTUISERVICE->updateMouseWidget(DrawLineTangent2Command::tr("Select second circle or ellipse"),
                                                DrawLineTangent2Command::tr("Back"));
            break;
        default:
            HOSTUISERVICE->updateMouseWidget();
            break;
        }
    }

    void onMouseMove(QMouseEvent* e) override
    {
        if (status() != SetCircle2)
        {
            return;
        }

        DmEntity* en = snapper()->catchEntity(
            e, EntityTypeList{DmArc::getClassTypeId(), DmCircle::getClassTypeId(), DmEllipse::getClassTypeId()}, DM::ResolveAll);
        if (!en || en == m_circle1)
        {
            return;
        }
        if (m_circle2 != en)
        {
            command().highlight()->remove(m_circle2);
        }
        m_circle2 = en;
        command().highlight()->add(m_circle2);

        const GePoint3d mouse(view()->toGraphX(e->pos().x()), view()->toGraphY(e->pos().y()), 0.0);
        std::unique_ptr<DmLine> tangent(createTangent2(mouse, m_circle1, m_circle2));
        if (!tangent)
        {
            m_valid = false;
            return;
        }
        m_valid = true;
        m_lineData = tangent->getData();
        m_command.previewTangent(m_lineData);
    }

    void onMouseRelease(QMouseEvent* e) override
    {
        if (e->button() == Qt::RightButton)
        {
            m_command.preview().clear();
            if (status() <= 0)
            {
                command().finish();
                return;
            }
            restart(status() - 1);
            clearHighlighted();
            return;
        }

        switch (status())
        {
        case SetCircle1:
            m_circle1 = snapper()->catchEntity(
                e, EntityTypeList{DmArc::getClassTypeId(), DmCircle::getClassTypeId(), DmEllipse::getClassTypeId()}, DM::ResolveAll);
            if (!m_circle1)
            {
                return;
            }
            command().highlight()->add(m_circle1);
            setStatus(status() + 1);
            break;

        case SetCircle2:
            // 与原 Action 一致：m_valid 提交后不复位
            if (m_valid)
            {
                m_command.commitTangent(m_lineData);
                clearHighlighted();
                setStatus(SetCircle1);
            }
            break;

        default:
            break;
        }
    }

private:
    /// @brief 取消两个圆的高亮，忘掉它们
    void clearHighlighted()
    {
        command().highlight()->clear();
        m_circle1 = nullptr;
        m_circle2 = nullptr;
    }

    DrawLineTangent2Command& m_command;
    LineData m_lineData;          ///< 最近一次求出的切线
    DmEntity* m_circle1 = nullptr; ///< 第一个被选中的实体
    DmEntity* m_circle2 = nullptr; ///< 第二个被选中的实体
    bool m_valid = false;         ///< 最近一次是否求出了切线
};
}  // namespace

std::unique_ptr<BasePlaceTool> DrawLineTangent2Command::createTool()
{
    return std::make_unique<DrawLineTangent2Tool>(*this, document(), view());
}

ExclusiveCommandFactory DrawCommands::lineTangent2()
{
    return exclusiveCommandFactory<DrawLineTangent2Command>();
}
