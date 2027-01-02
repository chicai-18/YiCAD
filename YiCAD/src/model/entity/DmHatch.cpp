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


/// @file DmHatch.cpp
/// @brief 填充（Hatch）实体实现，支持实体填充和图案填充

#include <iostream>
#include <cmath>
#include <memory>

#include <QPainterPath>
#include <QBrush>
#include <QString>
#include "InfoArea.h"
#include "Information.h"
#include "DmPattern.h"
#include "DmPatternList.h"
#include "Math2d.h"
#include "Debug.h"
#include "DmLine.h"
#include "DmArc.h"
#include "DmCircle.h"
#include "DmPoint.h"
#include "DmPolyline.h"
#include "DmEllipse.h"
#include "DmHatch.h"
#include "DmSolid.h"
#include "IDmFiler.h"
#include "ConstrainedDelaunayTriangulation.h"
#include "DmDocument.h"
#include "GeometryMethods.h"
#include "IGiGeometry.h"
#include "HatchPatternClipper.h"
#include "IGiSubEntityTraits.h"
#include "DmMemento.h"
#include <cassert>

namespace
{
/// @brief 判断实体是否可接受给定变换（避免圆/弧/带凸度多段线非相似变换导致半变换）
bool canTransformEntity(const DmEntity* e, const GeMatrix3d& xform)
{
    if (!e)
    {
        return true;
    }
    if (e->getEntityType() == DM::EntityCircle)
    {
        return xform.isPlanarSimilarity(static_cast<const DmCircle*>(e)->getData().normal());
    }
    if (e->getEntityType() == DM::EntityArc)
    {
        return xform.isPlanarSimilarity(static_cast<const DmArc*>(e)->getDataConstRef().normal());
    }
    if (e->getEntityType() == DM::EntityPolyline)
    {
        const auto& pdata = static_cast<const DmPolyline*>(e)->getDataConstRef();
        for (double b : pdata.bulges())
        {
            if (std::fabs(b) > 1.0e-5)
            {
                return xform.isPlanarSimilarity(pdata.normal());
            }
        }
        return true;
    }
    return true;
}

bool canTransformGroup(const DmEntityGroup* group, const GeMatrix3d& xform)
{
    if (!group)
    {
        return true;
    }
    for (const DmEntity* child : *group)
    {
        if (!canTransformEntity(child, xform))
        {
            return false;
        }
    }
    return true;
}

bool canTransformRegion(const DmRegionPtr& region, const GeMatrix3d& xform)
{
    if (!region)
    {
        return true;
    }
    const RegionData rd = region->getData();
    if (!canTransformGroup(rd.getBoundary().get(), xform))
    {
        return false;
    }
    for (const DmEntityGroupPtr& hole : rd.getHoles())
    {
        if (!canTransformGroup(hole.get(), xform))
        {
            return false;
        }
    }
    return true;
}
}  // namespace

TYPESYSTEM_SOURCE(DmHatch, DmEntity, 0);

namespace
{
using DmHatchMemento = DmDataMemento<DmEntityBaseState, HatchData>;
}  // namespace

std::unique_ptr<IDmMemento> DmHatch::captureMemento() const
{
    HatchData snapshot = data;
    if (DmRegionPtr boundary = data.getBoundary())
    {
        snapshot.setBoundary(DmRegionPtr(static_cast<DmRegion*>(boundary->clone())));
    }
    else
    {
        snapshot.setBoundary(DmRegionPtr());
    }
    snapshot.setPattern(data.getPattern());
    return std::make_unique<DmHatchMemento>(captureEntityBase(), std::move(snapshot));
}

void DmHatch::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmHatchMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapEntityBase(m->base);
    std::swap(data, m->data);
    if (DmRegionPtr boundary = data.getBoundary())
    {
        boundary->calculateBorders();
    }
    update();
}

DmHatch::DmHatch(DmEntity* /*parent*/, const HatchData& hatchdata)
    : DmEntity()
    , data(hatchdata)
    , m_filledEntities(std::make_shared<DmEntityGroup>(true))
{
    calculateBorders();
}

DmHatch::DmHatch(DmEntity* /*parent*/, DmHatch& hatchdata)
    : DmEntity()
    , m_filledEntities(std::make_shared<DmEntityGroup>(true))
{
    setData(hatchdata.getData());
    calculateBorders();
}

DmHatch::DmHatch(const DmHatch& hatch)
    : DmEntity(hatch)
{
    data = hatch.data;
    if (hatch.getBoundary())
    {
        DmRegion* boundary =
            static_cast<DmRegion*>(hatch.data.getBoundary()->clone());
        data.setBoundary(DmRegionPtr(boundary));
    }
    if (hatch.m_filledEntities)
    {
        m_filledEntities = hatch.m_filledEntities->clone();
    }
    m_solidTriangles = hatch.m_solidTriangles;
    m_patternRuns = hatch.m_patternRuns;
    m_patternLines = hatch.m_patternLines;
}

DmHatch::~DmHatch()
{
}

DmHatch* DmHatch::clone() const
{
    DmHatch* t = new DmHatch(*this);
    t->resetId();
    return t;
}

DM::EntityType DmHatch::getEntityType() const
{
    return DM::EntityHatch;
}

bool DmHatch::isSolid() const
{
    return data.isSolid();
}

void DmHatch::setSolid(bool solid)
{
    data.setIsSolid(solid);
}

void DmHatch::setData(const HatchData& hdata)
{
    data = hdata;
}

QString DmHatch::getPattern() const
{
    return QString::fromStdWString(data.getPatternName());
}

void DmHatch::setPattern(const QString& pattern)
{
    data.setPatternName(pattern.toStdWString());
}

double DmHatch::getScale() const
{
    return data.getPatternScale();
}

void DmHatch::setScale(double scale)
{
    data.setPatternScale(scale);
}

double DmHatch::getAngle() const
{
    return data.getPatternAngle();
}

void DmHatch::setAngle(double angle)
{
    data.setPatternAngle(angle);
}

void DmHatch::setBoundary(DmRegionPtr boundary)
{
    data.setBoundary(boundary);
}

DmRegionPtr DmHatch::getBoundary() const
{
    return data.getBoundary();
}

void DmHatch::transferReferences(DmDocumentTransfer& transfer)
{
    if (DmRegionPtr boundary = data.getBoundary())
    {
        boundary->transferTo(transfer);
    }
}

DmEntityGroupPtr DmHatch::getFilledEntities() const
{
    return m_filledEntities;
}

HatchData& DmHatch::getDataRef()
{
    return data;
}

HatchData DmHatch::getData() const
{
    // 克隆边界信息
    HatchData d = data;
    d.setBoundary(DmRegionPtr()); // 重置边界
    auto boundary = data.getBoundary();
    if (boundary)
    {
        auto boundaryData = boundary->getCloneData();
        boundary->setData(boundaryData);
        d.setBoundary(boundary);
    }
    return d;
}

void DmHatch::calculateBorders()
{
    if (!data.getBoundary())
    {
        m_bounds.reset();
        return;
    }

    m_bounds = data.getBoundary()->boundingBox();
}

void DmHatch::update()
{
    bumpRevision();
    m_patternRuns.clear();
    m_patternLines.clear();
    m_solidTriangles.clear();
    DmRegionPtr boundary = data.getBoundary();
    // 没有轮廓不能创建填充
    if (!boundary || boundary->size() == 0)
    {
        return;
    }
    // 清除原始填充
    if (m_filledEntities)
    {
        m_filledEntities->clear();
    }
    else
    {
        m_filledEntities = std::make_shared<DmEntityGroup>(true);
    }

    // 实体填充
    if (data.isSolid())
    {
        fillSolid();
        calculateBorders();
        return;
    }

    // 图案填充
    calculateBorders();
    DmPattern pattern = data.getPattern();
    auto* pat = &pattern;
    if (pat->getPatternData().size() == 0)
    {
        pat = DMPATTERNLIST->requestPattern(
            QString::fromStdWString(data.getPatternName()));
    }
    if (!pat)
    {
        return;
    }

    pat->scale(data.getPatternScale());
    pat->angle(Math2d::rad2deg(data.getPatternAngle()));
    // 每行 [角度, 基点 x, y, 行距位移在线自身坐标系里的 x, y, 划线...]：换成当前坐标里的方向与位移（GiHatchPatternLine）
    for (const std::vector<double>& row : pat->getPatternData())
    {
        if (row.size() < 5)
        {
            continue;
        }
        GiHatchPatternLine line;
        const double angle = row[0];
        line.direction = GeVector3d(std::cos(angle), std::sin(angle), 0.0);
        line.base = GePoint3d(row[1], row[2], 0.0);
        line.offset = GeVector3d(row[3], row[4], 0.0).rotateBy(angle, GeVector3d::kZAxis);
        line.dashes.assign(row.begin() + 5, row.end());
        m_patternLines.push_back(std::move(line));
    }

    // 图案线在边界里切出的整段（与图形系统切的同一份算法），再逐段切成划线实体供选择、捕捉、炸开
    std::vector<GiLoop> loops;
    boundary->getLoops(loops);
    std::vector<HatchPatternRun> runs;
    for (std::size_t i = 0; i < m_patternLines.size(); ++i)
    {
        runs.clear();
        HatchPatternClipper::clip(loops, m_patternLines[i], runs);
        for (const HatchPatternRun& r : runs)
        {
            DmHatchPatternRun run;
            run.start = r.start;
            run.end = r.end;
            run.pattern = static_cast<std::uint32_t>(i);
            run.phase = r.phase;
            m_patternRuns.push_back(run);
            addDashEntities(run);
        }
    }
}

void DmHatch::fillSolid()
{
    if (m_filledEntities)
    {
        m_filledEntities->clear();
    }
    m_solidTriangles.clear();
    if (DmRegionPtr boundary = data.getBoundary())
    {
        boundary->getTriangles(m_solidTriangles, true);
    }
}

void DmHatch::addDashEntities(const DmHatchPatternRun& run)
{
    const DmTypedId<DmLineType> continuousId = (getDocument() && getDocument()->getLineTypeTable())
        ? getDocument()->getLineTypeTable()->continuousId()
        : DmTypedId<DmLineType>{};
    DmPen pen(DmColor::byBlock(), DM::Width00, continuousId);
    auto addLine = [this, &pen](const GePoint3d& a, const GePoint3d& b) {
        DmLine* line = new DmLine(nullptr, LineData(a, b));
        line->setPen(pen);
        line->setLayer(nullptr);
        m_filledEntities->addEntity(line);
    };
    const std::vector<double>& dashes =
        run.pattern < m_patternLines.size() ? m_patternLines[run.pattern].dashes : std::vector<double>();
    // 划线画成直线，点画成点
    HatchPatternRun r;
    r.start = run.start;
    r.end = run.end;
    r.phase = run.phase;
    std::vector<std::pair<GePoint3d, GePoint3d>> segments;
    std::vector<GePoint3d> dots;
    HatchPatternClipper::splitRun(r, dashes, segments, dots);
    for (const auto& [a, b] : segments)
    {
        addLine(a, b);
    }
    for (const GePoint3d& p : dots)
    {
        DmPoint* point = new DmPoint(nullptr, PointData(p));
        point->setPen(pen);
        point->setLayer(nullptr);
        m_filledEntities->addEntity(point);
    }
}

bool DmHatch::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    DmRegionPtr boundary = data.getBoundary();
    if (!canTransformRegion(boundary, xform))
    {
        return false;
    }
    if (boundary && !boundary->transformBy(xform))
    {
        return false;
    }
    if (m_filledEntities)
    {
        (void)m_filledEntities->transformBy(xform);
    }
    for (GeTriangle3d& tri : m_solidTriangles)
    {
        tri.a = xform.transformPoint(tri.a);
        tri.b = xform.transformPoint(tri.b);
        tri.c = xform.transformPoint(tri.c);
    }

    // 图案线的定义按仿射变换：基点变换点，偏移与方向变换向量，划线与相位按方向伸缩比缩放
    std::vector<double> stretch(m_patternLines.size(), 1.0);
    for (std::size_t i = 0; i < m_patternLines.size(); ++i)
    {
        GiHatchPatternLine& line = m_patternLines[i];
        line.base = xform.transformPoint(line.base);
        line.offset = xform.transformVector(line.offset);
        const GeVector3d dir = xform.transformVector(line.direction);
        const double len = dir.length();
        if (len > GeTol::defaultTol().equalVector)
        {
            line.direction = dir / len;
            stretch[i] = len;
            for (double& d : line.dashes)
            {
                d *= len;
            }
        }
    }
    for (DmHatchPatternRun& run : m_patternRuns)
    {
        run.start = xform.transformPoint(run.start);
        run.end = xform.transformPoint(run.end);
        if (run.pattern < stretch.size())
        {
            run.phase *= stretch[run.pattern];
        }
    }

    GeVector3d ocsX;
    GeVector3d ocsY;
    GeVector3d ocsZ;
    GeVector3d::arbitraryAxisBasis(data.normal(), ocsX, ocsY, ocsZ);
    GeVector3d newNormal = data.normal();
    double newElevation = data.elevation();
    transformOcsPlane(xform, newNormal, newElevation);
    GeVector3d newOcsX;
    GeVector3d newOcsY;
    GeVector3d newOcsZ;
    GeVector3d::arbitraryAxisBasis(newNormal, newOcsX, newOcsY, newOcsZ);

    const double oldAng = data.getPatternAngle();
    const GeVector3d oldPatDir = ocsX * std::cos(oldAng) + ocsY * std::sin(oldAng);
    const GeVector3d newPatDir = xform.transformVector(oldPatDir);
    const double patLen = newPatDir.length();
    if (patLen > GeTol::defaultTol().equalVector)
    {
        data.setPatternAngle(geNormalizeAngle(std::atan2(newPatDir.dot(newOcsY), newPatDir.dot(newOcsX))));
        data.setPatternScale(data.getPatternScale() * patLen);
    }
    data.setNormal(newNormal);
    data.setElevation(newElevation);

    calculateBorders();
    return true;
}

void DmHatch::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    if (!data.getBoundary())
    {
        return;
    }
    DmDocument* doc = getDocument();
    const DmTypedId<DmLayer> lid = m_layerId;
    const DmPen p = pen;
    const double ltScale = getLineTypeScale();
    if (isSolid())
    {
        for (const GeTriangle3d& tri : m_solidTriangles)
        {
            auto solid = std::make_unique<DmSolid>(
                nullptr,
                SolidData({ tri.a, tri.b, tri.c }));
            if (doc)
            {
                solid->setDocument(doc);
            }
            solid->setLayerId(lid);
            solid->setPen(p);
            solid->setLineTypeScale(ltScale);
            solid->calculateBorders();
            out.push_back(std::move(solid));
        }
        return;
    }
    if (!m_filledEntities)
    {
        return;
    }
    for (const DmEntity* e : *m_filledEntities)
    {
        if (!e)
        {
            continue;
        }
        std::unique_ptr<DmEntity> copy(e->clone());
        copy->resetId();
        if (doc)
        {
            copy->setDocument(doc);
        }
        copy->setLayerId(lid);
        copy->setPen(p);
        copy->setLineTypeScale(ltScale);
        copy->calculateBorders();
        out.push_back(std::move(copy));
    }
}

GeVectorSolutions DmHatch::getRefPoints() const
{
    if (!data.getBoundary() || !m_filledEntities)
    {
        return GeVectorSolutions();
    }

    const GePoint3d min = data.getBoundary()->getMin();
    const GePoint3d max = data.getBoundary()->getMax();
    const GePoint3d mid = min + (max - min) * 0.5;
    return GeVectorSolutions({ mid });
}

void DmHatch::moveRef(const GePoint3d& /*ref*/, const GeVector3d& offset)
{
    move(offset);
    calculateBorders();
}

std::optional<GePoint3d> DmHatch::getNearestRef(const GePoint3d& coord, double* dist) const
{
    return DmEntity::getNearestRef(coord, dist);
}

std::optional<GePoint3d> DmHatch::getNearestEndpoint(const GePoint3d& /*coord*/,
    double* /*dist*/) const
{
    return std::nullopt;
}

std::optional<GePoint3d> DmHatch::getNearestPointOnEntity(const GePoint3d& coord,
    bool /*onEntity*/, double* dist, DmEntity** entity) const
{
    if (entity)
    {
        *entity = const_cast<DmHatch*>(this);
    }
    bool onBoundary = false;
    if (data.getBoundary() && data.getBoundary()->isPointInside(coord, &onBoundary))
    {
        if (dist)
        {
            *dist = 0.0;
            return coord;
        }
    }
    // 区域外
    else if (data.getBoundary())
    {
        data.getBoundary()->getNearestPointOnEntity(coord, true, dist, nullptr);
    }

    return std::nullopt;
}

std::optional<GePoint3d> DmHatch::getNearestCenter(const GePoint3d& /*coord*/,
    double* /*dist*/) const
{
    return std::nullopt;
}

std::optional<GePoint3d> DmHatch::getNearestMiddle(const GePoint3d& /*coord*/,
    double* /*dist*/, int /*middlePoints*/) const
{
    return std::nullopt;
}

void DmHatch::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);

    filer.writeQString(getPattern());
    filer.writeDouble(getAngle());
    filer.writeDouble(getScale());
    filer.writeBool(data.isSolid());
    filer.writeVector3d(data.normal());
    filer.writeDouble(data.elevation());

    // 图案定义行数据
    const auto pattern = data.getPattern().getPatternData();
    filer.writeUInt32(static_cast<std::uint32_t>(pattern.size()));
    for (const auto& patline : pattern)
    {
        filer.writeUInt32(static_cast<std::uint32_t>(patline.size()));
        for (double dat : patline)
        {
            filer.writeDouble(dat);
        }
    }

    // 边界区域（可能为空）
    DmRegionPtr boundary = data.getBoundary();
    filer.writeBool(boundary != nullptr);
    if (boundary)
    {
        boundary->filerOut(filer);
    }
}

void DmHatch::filerIn(IDmFiler& filer)
{
    DmEntity::filerIn(filer);

    const QString name = filer.readQString();
    const double angle = filer.readDouble();
    const double scale = filer.readDouble();
    const bool isSolid = filer.readBool();
    const GeVector3d norm = filer.readVector3d();
    const double elev = filer.readDouble();

    setPattern(name);
    setAngle(angle);
    setScale(scale);
    data.setIsSolid(isSolid);
    data.setNormal(norm);
    data.setElevation(elev);

    const std::uint32_t patternSize = filer.readUInt32();
    std::vector<std::vector<double>> patdata;
    patdata.reserve(patternSize);
    for (std::uint32_t i = 0; i < patternSize; ++i)
    {
        const std::uint32_t patlineSize = filer.readUInt32();
        std::vector<double> patline;
        patline.reserve(patlineSize);
        for (std::uint32_t j = 0; j < patlineSize; ++j)
        {
            patline.emplace_back(filer.readDouble());
        }
        patdata.emplace_back(std::move(patline));
    }

    DmPattern pattern(name.toStdWString());
    pattern.setPatternData(patdata);
    data.setPattern(pattern);

    const bool hasBoundary = filer.readBool();
    if (hasBoundary)
    {
        DmRegionPtr boundary = std::make_shared<DmRegion>();
        DmDocument* doc = filer.document() ? filer.document() : getDocument();
        if (doc)
        {
            boundary->setDocument(doc);
        }
        boundary->filerIn(filer);
        data.setBoundary(boundary);
    }
    else
    {
        data.setBoundary(nullptr);
    }

    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmHatch::postLoadFinalize()
{
    if (DmRegionPtr boundary = data.getBoundary())
    {
        boundary->postLoadFinalize();
        update();
    }
    else
    {
        calculateBorders();
    }
}

void DmHatch::worldDraw(IGiWorldDraw& wd) const
{
    DmRegionPtr boundary = data.getBoundary();
    if (!boundary || boundary->size() == 0)
    {
        return;
    }
    // 边界与孔洞的环（圆弧精确），按奇偶规则填充
    std::vector<GiLoop> loops;
    boundary->getLoops(loops);
    if (loops.empty())
    {
        return;
    }
    if (isSolid())
    {
        wd.geometry().fill(loops, GiFillRule::EvenOdd);
        return;
    }
    if (m_patternLines.empty())
    {
        return;
    }
    // 图案：交出图案线的定义与边界，图案线由接收方切出（与 update() 切的同一份算法），按图案线自己的划线画，
    // 颜色、线宽随填充自己的；图形系统在线太密时改画实心（RENDER_PLAN.md 第 4.3.10 节）。对应 ODA 的 setFill(OdGiHatchPattern)
    GiHatchPattern pattern;
    pattern.lines = m_patternLines;
    wd.traits().setFill(&pattern);
    wd.geometry().fill(loops, GiFillRule::EvenOdd);
    wd.traits().setFill(nullptr);
}
