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

/// @file DmDimensionStyleTable.cpp
/// @brief 标注样式表实现

#include "DmDimensionStyleTable.h"
#include <algorithm>
#include "DmChangeSet.h"
#include "DmSolid.h"
#include "DmBlock.h"
#include "DmLine.h"
#include "DmCircle.h"
#include "DmArc.h"
#include "Math2d.h"
#include "DmDocument.h"

/// @brief 设置关联文档并初始化
void DmDimensionStyleTable::setDocument(DmDocument* pDocument)
{
    DmSymbolTable<DmDimensionStyle>::setDocument(pDocument);
    addMissingDefaults();
}

void DmDimensionStyleTable::notifyTableChanged() const
{
    docTouchTable(DmSymbolTableKind::DimensionStyle);
}

/// @brief 补上缺少的箭头块与 "ISO-25" 标注样式；没有当前标注样式时以 "ISO-25" 为当前
void DmDimensionStyleTable::addMissingDefaults()
{
    initArrowBlocks();
    DmDimensionStyle* defaultStyle = find(DEFAULT_DIMSTYLE_NAME);
    if (!defaultStyle)
    {
        auto pStandardStyle = m_pDoc->getTextStyleTable()->find(DEFAULT_TEXTSTYLE_NAME);
        defaultStyle = new DmDimensionStyle(DEFAULT_DIMSTYLE_NAME, pStandardStyle);
        defaultStyle->setDocument(m_pDoc);
        defaultStyle->setReserved(true);
        add_direct(defaultStyle);
    }
    else
    {
        defaultStyle->setReserved(true);
    }
    if (!getActive())
    {
        activate_direct(defaultStyle);
    }
}

/// @brief 获取箭头块表
DmBlockTable* DmDimensionStyleTable::getArrowBlocks()
{
    return m_pDoc->getBlockTable();
}

/// @brief 初始化各类箭头块
void DmDimensionStyleTable::initArrowBlocks()
{
    // 以右侧箭头（第二箭头）为标准，箭头顶部坐标为(0,0)，一般箭头整体宽度为1.0（小点等除外）
    DmPen pen(DmColor::byBlock(), DM::WidthByBlock, m_pDoc->getLineTypeTable()->getLineTypeByBlock());
    {
        // 实心闭合
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::ClosedFilled), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        std::vector<GePoint3d> corners{ GePoint3d(0.0, 0.0, 0.0), GePoint3d(-1.0, 0.3, 0.0), GePoint3d(-1.0, -0.3, 0.0) };
        SolidData solidData(corners);
        DmSolid* solid = new DmSolid(nullptr, solidData);
        solid->setPen(pen);
        blk->getEntityTable().add_direct(solid);
        addArrowBlock(blk);
    }

    {
        // 空心闭合
        DmBlockData data = DmBlockData(DmDimensionStyle::getArrowBlockName(DM::ArrowType::ClosedBlank), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        DmLine* line1 = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(-1.0, 0.3, 0.0));
        DmLine* line2 = new DmLine(GePoint3d(-1.0, 0.3, 0.0), GePoint3d(-1.0, -0.3, 0.0));
        DmLine* line3 = new DmLine(GePoint3d(-1.0, -0.3, 0.0), GePoint3d(0.0, 0.0, 0.0));
        line1->setPen(pen);
        line2->setPen(pen);
        line3->setPen(pen);
        blk->getEntityTable().add_direct(line1);
        blk->getEntityTable().add_direct(line2);
        blk->getEntityTable().add_direct(line3);
        addArrowBlock(blk);
    }

    {
        // 闭合
        DmBlockData data = DmBlockData(DmDimensionStyle::getArrowBlockName(DM::ArrowType::Closed), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        DmLine* line1 = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(-1.0, 0.3, 0.0));
        DmLine* line2 = new DmLine(GePoint3d(-1.0, 0.3, 0.0), GePoint3d(-1.0, -0.3, 0.0));
        DmLine* line3 = new DmLine(GePoint3d(-1.0, -0.3, 0.0), GePoint3d(0.0, 0.0, 0.0));
        line1->setPen(pen);
        line2->setPen(pen);
        line3->setPen(pen);
        blk->getEntityTable().add_direct(line1);
        blk->getEntityTable().add_direct(line2);
        blk->getEntityTable().add_direct(line3);
        addArrowBlock(blk);
    }

    {
        // 点
        DmBlockData data = DmBlockData(DmDimensionStyle::getArrowBlockName(DM::ArrowType::Dot), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        double r = 0.5;
        createFillCircle(blk, pen, GePoint3d::kOrigin, r);
        addArrowBlock(blk);
    }

    {
        // 建筑标记
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::ArchitecturalTick), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        GeVector3d slashDir = GeVector3d(1.0, 1.0, 0.0).normalized();
        GeVector3d slashVerticalDir = slashDir.rotateBy(M_PI / 2);
        GePoint3d slashStartPt = GePoint3d::kOrigin - slashDir * (0.5 * sqrt(2.0));
        GePoint3d slashEndPt = GePoint3d::kOrigin + slashDir * (0.5 * sqrt(2.0));
        double slashThickness = 0.15;
        GePoint3d slashStartPtOffset1 = slashStartPt + slashVerticalDir * (slashThickness / 2.0);
        GePoint3d slashStartPtOffset2 = slashStartPt - slashVerticalDir * (slashThickness / 2.0);
        GePoint3d slashEndPtOffset1 = slashEndPt + slashVerticalDir * (slashThickness / 2.0);
        GePoint3d slashEndPtOffset2 = slashEndPt - slashVerticalDir * (slashThickness / 2.0);
        std::vector<GePoint3d> corners{ slashStartPtOffset1, slashStartPtOffset2, slashEndPtOffset2, slashEndPtOffset1 };
        SolidData solidData(corners);
        DmSolid* solid = new DmSolid(nullptr, solidData);
        solid->setPen(pen);
        blk->getEntityTable().add_direct(solid);
        addArrowBlock(blk);
    }

    {
        // 倾斜
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::Oblique), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        GeVector3d slashDir = GeVector3d(1.0, 1.0, 0.0).normalized();
        GePoint3d slashStartPt = GePoint3d::kOrigin - slashDir * (0.5 * sqrt(2.0));
        GePoint3d slashEndPt = GePoint3d::kOrigin + slashDir * (0.5 * sqrt(2.0));
        DmLine* line = new DmLine(slashStartPt, slashEndPt);
        line->setPen(pen);
        blk->getEntityTable().add_direct(line);
        addArrowBlock(blk);
    }

    {
        // 打开
        DmBlockData data = DmBlockData(DmDimensionStyle::getArrowBlockName(DM::ArrowType::Open), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        DmLine* line1 = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(-1.0, 0.3, 0.0));
        DmLine* line3 = new DmLine(GePoint3d(-1.0, -0.3, 0.0), GePoint3d(0.0, 0.0, 0.0));
        blk->getEntityTable().add_direct(line1);
        blk->getEntityTable().add_direct(line3);
        line1->setPen(pen);
        line3->setPen(pen);
        addArrowBlock(blk);
    }

    {
        // 指示原点
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::OriginIndicator), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        CircleData cdata(GePoint3d::kOrigin, 0.5);
        DmCircle* circle = new DmCircle(nullptr, cdata);
        circle->setPen(pen);
        blk->getEntityTable().add_direct(circle);
        addArrowBlock(blk);
    }

    {
        // 指示原点2
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::OriginIndicator2), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        CircleData cdata1(GePoint3d::kOrigin, 0.5);
        DmCircle* circle1 = new DmCircle(nullptr, cdata1);
        circle1->setPen(pen);
        blk->getEntityTable().add_direct(circle1);
        CircleData cdata2(GePoint3d::kOrigin, 0.25);
        DmCircle* circle2 = new DmCircle(nullptr, cdata2);
        circle2->setPen(pen);
        blk->getEntityTable().add_direct(circle2);
        addArrowBlock(blk);
    }

    {
        // 直角
        DmBlockData data = DmBlockData(DmDimensionStyle::getArrowBlockName(DM::ArrowType::RightAngle), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        DmLine* line1 = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(-0.5, 0.5, 0.0));
        DmLine* line3 = new DmLine(GePoint3d(-0.5, -0.5, 0.0), GePoint3d(0.0, 0.0, 0.0));
        line1->setPen(pen);
        line3->setPen(pen);
        blk->getEntityTable().add_direct(line1);
        blk->getEntityTable().add_direct(line3);
        addArrowBlock(blk);
    }

    {
        // 30度角
        DmBlockData data = DmBlockData(DmDimensionStyle::getArrowBlockName(DM::ArrowType::Open30), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        DmLine* line1 = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(-1.0, tan(Math2d::deg2rad(15.0)), 0.0));
        DmLine* line3 = new DmLine(GePoint3d(-1.0, -tan(Math2d::deg2rad(15.0)), 0.0), GePoint3d(0.0, 0.0, 0.0));
        line1->setPen(pen);
        line3->setPen(pen);
        blk->getEntityTable().add_direct(line1);
        blk->getEntityTable().add_direct(line3);
        addArrowBlock(blk);
    }

    {
        // 小点
        DmBlockData data = DmBlockData(DmDimensionStyle::getArrowBlockName(DM::ArrowType::DotSmall), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        double r = 0.3;
        createFillCircle(blk, pen, GePoint3d::kOrigin, r);
        addArrowBlock(blk);
    }

    {
        // 空心点
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::DotBlank), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        CircleData cdata(GePoint3d::kOrigin, 0.5);
        DmCircle* circle = new DmCircle(nullptr, cdata);
        circle->setPen(pen);
        blk->getEntityTable().add_direct(circle);
        addArrowBlock(blk);
    }

    {
        // 空心小点
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::DotSmallBlank), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        CircleData cdata(GePoint3d::kOrigin, 0.25);
        DmCircle* circle = new DmCircle(nullptr, cdata);
        circle->setPen(pen);
        blk->getEntityTable().add_direct(circle);
        addArrowBlock(blk);
    }

    {
        // 方框
        DmBlockData data = DmBlockData(DmDimensionStyle::getArrowBlockName(DM::ArrowType::Box), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        DmLine* line1 = new DmLine(GePoint3d(-0.5, -0.5, 0.0), GePoint3d(0.5, -0.5, 0.0));
        DmLine* line2 = new DmLine(GePoint3d(0.5, -0.5, 0.0), GePoint3d(0.5, 0.5, 0.0));
        DmLine* line3 = new DmLine(GePoint3d(0.5, 0.5, 0.0), GePoint3d(-0.5, 0.5, 0.0));
        DmLine* line4 = new DmLine(GePoint3d(-0.5, 0.5, 0.0), GePoint3d(-0.5, -0.5, 0.0));
        line1->setPen(pen);
        line2->setPen(pen);
        line3->setPen(pen);
        line4->setPen(pen);
        blk->getEntityTable().add_direct(line1);
        blk->getEntityTable().add_direct(line2);
        blk->getEntityTable().add_direct(line3);
        blk->getEntityTable().add_direct(line4);
        addArrowBlock(blk);
    }

    {
        // 实心方框
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::BoxFilled), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        std::vector<GePoint3d> corners{ GePoint3d(-0.5, -0.5, 0.0), GePoint3d(0.5, -0.5, 0.0), GePoint3d(0.5, 0.5, 0.0), GePoint3d(-0.5, 0.5, 0.0) };
        SolidData solidData(corners);
        DmSolid* solid = new DmSolid(nullptr, solidData);
        solid->setPen(pen);
        blk->getEntityTable().add_direct(solid);
        addArrowBlock(blk);
    }

    {
        // 基准三角形
        DmBlockData data = DmBlockData(DmDimensionStyle::getArrowBlockName(DM::ArrowType::DatumTriangle), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        double tan30 = tan(M_PI / 6.0);
        DmLine* line1 = new DmLine(GePoint3d(0.0, tan30, 0.0), GePoint3d(-1.0, 0.0, 0.0));
        DmLine* line2 = new DmLine(GePoint3d(-1.0, 0.0, 0.0), GePoint3d(0.0, -tan30, 0.0));
        DmLine* line3 = new DmLine(GePoint3d(0.0, -tan30, 0.0), GePoint3d(0.0, tan30, 0.0));
        line1->setPen(pen);
        line2->setPen(pen);
        line3->setPen(pen);
        blk->getEntityTable().add_direct(line1);
        blk->getEntityTable().add_direct(line2);
        blk->getEntityTable().add_direct(line3);
        addArrowBlock(blk);
    }

    {
        // 实心基准三角形
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::DatumTriangleFilled), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        double tan30 = tan(M_PI / 6.0);
        std::vector<GePoint3d> corners{ GePoint3d(0.0, tan30, 0.0), GePoint3d(-1.0, 0.0, 0.0), GePoint3d(0.0, -tan30, 0.0) };
        SolidData solidData(corners);
        DmSolid* solid = new DmSolid(nullptr, solidData);
        solid->setPen(pen);
        blk->getEntityTable().add_direct(solid);
        addArrowBlock(blk);
    }

    {
        // 积分
        DmBlockData data(DmDimensionStyle::getArrowBlockName(DM::ArrowType::Integral), GePoint3d::kOrigin, false);
        DmBlock* blk = new DmBlock(nullptr, data);
        blk->setDocument(m_pDoc);
        double radius = 0.35;
        ArcData data1(GePoint3d(radius, 0.0, 0.0), GeVector3d(0.0, 0.0, 1.0), radius, M_PI / 2.0, M_PI);
        DmArc* arc1 = new DmArc(nullptr, data1);
        arc1->setPen(pen);
        blk->getEntityTable().add_direct(arc1);
        ArcData data2(GePoint3d(-radius, 0.0, 0.0), GeVector3d(0.0, 0.0, 1.0), radius, M_PI * 3.0 / 2.0, M_PI * 2.0);
        DmArc* arc2 = new DmArc(nullptr, data2);
        arc2->setPen(pen);
        blk->getEntityTable().add_direct(arc2);
        addArrowBlock(blk);
    }
}

/// @brief 把箭头块放进块表；块表里已有同名的块时丢弃它
void DmDimensionStyleTable::addArrowBlock(DmBlock* blk)
{
    if (m_pDoc->getBlockTable()->find(blk->getName()))
    {
        // 块内图元加入时已在文档登记了 id，先注销再删除
        blk->getEntityTable().clear_direct();
        delete blk;
        return;
    }
    m_pDoc->getBlockTable()->add_direct(blk);
}

/// @brief 创建填充圆（用三角形拼合）
void DmDimensionStyleTable::createFillCircle(DmBlock* blk, const DmPen& pen, const GePoint3d& center, double r)
{
    constexpr int CIRCLE_SEGMENT = 10;
    constexpr double CIRCLE_DELTA = M_PI * 2.0 / CIRCLE_SEGMENT;
    std::optional<GePoint3d> lastPt;
    for (int i = 0; i <= CIRCLE_SEGMENT; i++)
    {
        double x = std::cos(i * CIRCLE_DELTA) * r;
        double y = std::sin(i * CIRCLE_DELTA) * r;
        GePoint3d curPt(x, y, 0.0);
        if (!lastPt)
        {
            lastPt = curPt;
        }
        else
        {
            DmSolid* s = new DmSolid(nullptr, SolidData({ center, *lastPt, curPt }));
            s->setPen(pen);
            blk->getEntityTable().add_direct(s);
            lastPt = curPt;
        }
    }
}
