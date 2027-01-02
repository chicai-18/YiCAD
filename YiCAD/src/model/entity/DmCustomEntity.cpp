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

/// @file DmCustomEntity.cpp
/// @brief 自定义实体基类的实现：默认实现、存盘记录

#include "DmCustomEntity.h"

#include <cmath>
#include <cstring>
#include <span>
#include <sstream>

#include "DmCustomEntityRegistry.h"
#include "DmDocument.h"
#include "DmGiReferenceCodec.h"
#include "DmMemento.h"
#include "DmProxyEntity.h"
#include "GiStream.h"
#include "IDmFiler.h"
#include "Information.h"
#include "OcdBinaryFiler.h"
#include "Stream.h"
#include <cassert>

TYPESYSTEM_SOURCE_ABSTRACT(DmCustomEntity, DmEntity, 0)

namespace
{
struct DmCustomEntityMemento final : IDmMemento
{
    DmEntityBaseState base;
    std::string dataBytes;
    std::uint32_t version = 0;
    GiTransform storedTransform;

    DmCustomEntityMemento(DmEntityBaseState b,
                          std::string bytes,
                          std::uint32_t ver,
                          GiTransform tf)
        : base(std::move(b))
        , dataBytes(std::move(bytes))
        , version(ver)
        , storedTransform(tf)
    {
    }

    std::size_t memoryBytes() const override
    {
        return sizeof(*this) + dataBytes.capacity();
    }
};
}  // namespace

std::unique_ptr<IDmMemento> DmCustomEntity::captureMemento() const
{
    return std::make_unique<DmCustomEntityMemento>(
        captureEntityBase(), dataBytes(), classVersion(), storedTransform());
}

void DmCustomEntity::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmCustomEntityMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    std::string currentBytes = dataBytes();
    const std::uint32_t currentVersion = classVersion();
    const GiTransform currentTransform = storedTransform();

    swapEntityBase(m->base);
    assignDataBytes(m->dataBytes, m->version, m->storedTransform);

    m->dataBytes = std::move(currentBytes);
    m->version = currentVersion;
    m->storedTransform = currentTransform;
}

namespace
{
/// @brief 没有文档时写代理图形用：引用都换不出名字
class NullReferenceCodec final : public IGiReferenceCodec
{
public:
    std::string layerName(DmTypedId<DmLayer>) const override { return {}; }
    DmTypedId<DmLayer> findLayer(const std::string&) const override { return {}; }
    std::string lineTypeName(DmTypedId<DmLineType>) const override { return {}; }
    DmTypedId<DmLineType> findLineType(const std::string&) const override { return {}; }
    std::string drawableName(const IGiDrawable*) const override { return {}; }
    const IGiDrawable* findDrawable(const std::string&) const override { return nullptr; }
    std::string fontName(const IGiFont*) const override { return {}; }
    const IGiFont* findFont(const std::string&) const override { return nullptr; }
    std::string imageName(const QImage*) const override { return {}; }
    const QImage* findImage(const std::string&) const override { return nullptr; }
};
}  // namespace

DmCustomEntity::DmCustomEntity(DmEntity* /*parent*/)
    : DmEntity()
{
}

DmCustomEntity::DmCustomEntity(const DmCustomEntity& other)
    : DmEntity(other)
{
    // 默认实现缓存的基本实体属原对象，副本用到时自己生成
}

DmCustomEntity::~DmCustomEntity() = default;

DM::EntityType DmCustomEntity::getEntityType() const
{
    return DM::EntityCustom;
}

QString DmCustomEntity::className() const
{
    return QString::fromUtf8(getTypeId().getName());
}

std::uint32_t DmCustomEntity::classVersion() const
{
    const DmCustomEntityClass* entityClass = DmCustomEntityRegistry::instance().find(className());
    return entityClass ? entityClass->version : 0;
}

DmProxyFlags DmCustomEntity::proxyFlags() const
{
    const DmCustomEntityClass* entityClass = DmCustomEntityRegistry::instance().find(className());
    return entityClass ? entityClass->proxyFlags : DmProxyFlags::None;
}

GiStream DmCustomEntity::proxyGraphics() const
{
    return GiStreamRecorder::record(*this, GiRegenType::ProxyGraphics);
}

void DmCustomEntity::update()
{
    bumpRevision();
    m_hasQueryEntities = false;
    m_queryEntities.clear();
    calculateBorders();
}

const std::vector<DmGiExplode::Item>& DmCustomEntity::queryEntities() const
{
    if (!m_hasQueryEntities || m_queryRevision != revision())
    {
        m_queryEntities = DmGiExplode::run(*this, getDocument(), DmGiExplode::Purpose::Query);
        m_queryRevision = revision();
        m_hasQueryEntities = true;
    }
    return m_queryEntities;
}

void DmCustomEntity::calculateBorders()
{
    m_bounds.reset();
    for (const DmGiExplode::Item& item : queryEntities())
    {
        m_bounds.merge(item.entity->boundingBox());
    }
}

double DmCustomEntity::getDistanceToPoint(const GePoint3d& coord, DmEntity** entity, DM::ResolveLevel /*level*/) const
{
    // 与块参照相同，总是交出本实体：拾取、捕捉都对整个自定义实体
    if (entity)
    {
        *entity = const_cast<DmCustomEntity*>(this);
    }
    double best = DM_MAXDOUBLE;
    for (const DmGiExplode::Item& item : queryEntities())
    {
        best = std::min(best, item.entity->getDistanceToPoint(coord, nullptr, DM::ResolveNone));
    }
    return best;
}

bool DmCustomEntity::isPointOnEntity(const GePoint3d& coord, double tolerance) const
{
    for (const DmGiExplode::Item& item : queryEntities())
    {
        if (item.entity->isPointOnEntity(coord, tolerance))
        {
            return true;
        }
    }
    return false;
}

namespace
{
/// @brief 在不来自字形的基本实体里取 pick 给出的最近点
template <typename Pick>
std::optional<GePoint3d> nearestOf(const std::vector<DmGiExplode::Item>& items, double* dist, Pick&& pick)
{
    double best = DM_MAXDOUBLE;
    std::optional<GePoint3d> result;
    for (const DmGiExplode::Item& item : items)
    {
        if (item.fromGlyph)
        {
            continue;
        }
        double d = DM_MAXDOUBLE;
        const std::optional<GePoint3d> p = pick(*item.entity, &d);
        if (p && d < best)
        {
            best = d;
            result = p;
        }
    }
    if (dist)
    {
        *dist = best;
    }
    return result;
}
}  // namespace

std::optional<GePoint3d> DmCustomEntity::getNearestEndpoint(const GePoint3d& coord, double* dist) const
{
    return nearestOf(queryEntities(), dist,
                     [&coord](const DmEntity& e, double* d) { return e.getNearestEndpoint(coord, d); });
}

std::optional<GePoint3d> DmCustomEntity::getNearestPointOnEntity(const GePoint3d& coord, bool onEntity, double* dist,
                                                                 DmEntity** entity) const
{
    if (entity)
    {
        *entity = const_cast<DmCustomEntity*>(this);
    }
    return nearestOf(queryEntities(), dist, [&coord, onEntity](const DmEntity& e, double* d)
                     { return e.getNearestPointOnEntity(coord, onEntity, d, nullptr); });
}

std::optional<GePoint3d> DmCustomEntity::getNearestCenter(const GePoint3d& coord, double* dist) const
{
    return nearestOf(queryEntities(), dist,
                     [&coord](const DmEntity& e, double* d) { return e.getNearestCenter(coord, d); });
}

std::optional<GePoint3d> DmCustomEntity::getNearestMiddle(const GePoint3d& coord, double* dist, int middlePoints) const
{
    return nearestOf(queryEntities(), dist, [&coord, middlePoints](const DmEntity& e, double* d)
                     { return e.getNearestMiddle(coord, d, middlePoints); });
}

GeVectorSolutions DmCustomEntity::intersectWith(const DmEntity* other, bool onEntities) const
{
    GeVectorSolutions result;
    for (const DmGiExplode::Item& item : queryEntities())
    {
        if (item.fromGlyph)
        {
            continue;
        }
        const GeVectorSolutions part = Information::getIntersection(item.entity.get(), other, onEntities);
        for (const GePoint3d& p : part)
        {
            result.push_back(p);
        }
        if (part.isTangent())
        {
            result.setTangent(true);
        }
    }
    return result;
}

void DmCustomEntity::explode(std::vector<std::unique_ptr<DmEntity>>& out) const
{
    for (DmGiExplode::Item& item : DmGiExplode::run(*this, getDocument(), DmGiExplode::Purpose::Explode))
    {
        if (item.entity)
        {
            out.push_back(std::move(item.entity));
        }
    }
}

bool DmCustomEntity::transformBy(const GiTransform& transform)
{
    if (transform.isIdentity())
    {
        return true;
    }
    const bool ok = transformBy(transform.toGeMatrix3d());
    if (ok)
    {
        update();
    }
    return ok;
}

void DmCustomEntity::onFilerInProxyMeta(DmProxyFlags /*flags*/,
                                        std::vector<std::byte> /*graphicsBytes*/,
                                        bool /*deferPostLoad*/)
{
}

void DmCustomEntity::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);
    if (filer.isCollectingReferences())
    {
        if (!isProxy())
        {
            saveData(filer);
        }
        return;
    }

    filer.writeUInt32(static_cast<std::uint32_t>(proxyFlags()));
    filer.writeUInt32(classVersion());

    const std::string bytes = dataBytes();
    filer.writeBytes(std::span<const std::byte>(
        reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()));

    const GiTransform t = storedTransform();
    filer.writeDouble(t.a());
    filer.writeDouble(t.b());
    filer.writeDouble(t.c());
    filer.writeDouble(t.d());
    filer.writeDouble(t.tx());
    filer.writeDouble(t.ty());

    std::ostringstream graphics;
    {
        OutputStream graphicsStream(graphics);
        const GiStream stream = proxyGraphics();
        if (DmDocument* doc = getDocument())
        {
            stream.write(graphicsStream, DmGiReferenceCodec(*doc));
        }
        else
        {
            stream.write(graphicsStream, NullReferenceCodec());
        }
    }
    const std::string graphicsStr = graphics.str();
    filer.writeBytes(std::span<const std::byte>(
        reinterpret_cast<const std::byte*>(graphicsStr.data()), graphicsStr.size()));
}

void DmCustomEntity::filerIn(IDmFiler& filer)
{
    m_restoreFailed = false;
    m_hasPendingTransform = false;
    DmEntity::filerIn(filer);

    const auto flags = static_cast<DmProxyFlags>(filer.readUInt32());
    const std::uint32_t dataVersion = filer.readUInt32();
    const std::vector<std::byte> rawData = filer.readBytes();
    const double a = filer.readDouble();
    const double b = filer.readDouble();
    const double c = filer.readDouble();
    const double d = filer.readDouble();
    const double tx = filer.readDouble();
    const double ty = filer.readDouble();
    std::vector<std::byte> rawGraphics = filer.readBytes();

    onFilerInProxyMeta(flags, std::move(rawGraphics), filer.deferPostLoad());

    std::string bytes(rawData.size(), '\0');
    if (!rawData.empty())
    {
        std::memcpy(bytes.data(), rawData.data(), rawData.size());
    }
    if (!restoreDataBytes(bytes, dataVersion))
    {
        m_restoreFailed = true;
        return;
    }

    m_pendingTransform = GiTransform(a, b, c, d, tx, ty);
    m_hasPendingTransform = true;
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmCustomEntity::postLoadFinalize()
{
    if (m_hasPendingTransform)
    {
        const GiTransform tf = m_pendingTransform;
        m_hasPendingTransform = false;
        applyStoredTransform(tf);
    }
    update();
}

bool DmCustomEntity::restoreDataBytes(const std::string& bytes, std::uint32_t version)
{
    const std::span<const std::byte> dataSpan(
        reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
    OcdBinaryFiler dataFiler(dataSpan, getDocument(), version, OcdBinaryFiler::kFormatVersion, false);
    return restoreData(dataFiler, version);
}

std::string DmCustomEntity::dataBytes() const
{
    OcdBinaryFiler memFiler(getDocument(), classVersion(), OcdBinaryFiler::kFormatVersion);
    saveData(memFiler);
    return memFiler.takeString();
}

bool DmCustomEntity::assignDataBytes(const std::string& bytes, std::uint32_t version, const GiTransform& accumulated)
{
    if (!restoreDataBytes(bytes, version))
    {
        return false;
    }
    applyStoredTransform(accumulated);
    update();
    return true;
}

void DmCustomEntity::applyStoredTransform(const GiTransform& transform)
{
    // 代理被变换过：按累计的变换改动读回的原实体
    transformBy(transform);
}

GiTransform DmCustomEntity::storedTransform() const
{
    return GiTransform();
}
