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

/// @file DmProxyEntity.cpp
/// @brief 代理实体的实现

#include "DmProxyEntity.h"

#include <cstring>
#include <span>
#include <sstream>

#include "DmBlock.h"
#include "DmDocument.h"
#include "DmDocumentTransfer.h"
#include "DmGiReferenceCodec.h"
#include "DmLayer.h"
#include "DmLineType.h"
#include "DmMemento.h"
#include "IDmFiler.h"
#include "IGiGeometry.h"
#include "Stream.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmProxyEntity, DmCustomEntity, 0)

namespace
{
/// @brief 没有文档时读代理图形用：引用都换不出名字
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
struct DmProxyEntityMemento final : IDmMemento
{
    DmEntityBaseState base;
    std::string data;
    std::uint32_t version = 0;
    GiTransform transform;

    DmProxyEntityMemento(DmEntityBaseState b,
                         std::string d,
                         std::uint32_t ver,
                         GiTransform tf)
        : base(std::move(b))
        , data(std::move(d))
        , version(ver)
        , transform(tf)
    {
    }

    std::size_t memoryBytes() const override
    {
        return sizeof(*this) + data.capacity();
    }
};
}  // namespace

std::unique_ptr<IDmMemento> DmProxyEntity::captureMemento() const
{
    return std::make_unique<DmProxyEntityMemento>(
        captureEntityBase(), m_data, m_version, m_transform);
}

void DmProxyEntity::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmProxyEntityMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapEntityBase(m->base);
    std::swap(m_data, m->data);
    std::swap(m_version, m->version);
    std::swap(m_transform, m->transform);
    update();
}

DmProxyEntity::DmProxyEntity(const QString& originalClassName, DmProxyFlags proxyFlags)
    : m_className(originalClassName)
    , m_proxyFlags(proxyFlags)
{
}

DmEntity* DmProxyEntity::clone() const
{
    auto* copy = new DmProxyEntity(*this);
    copy->resetId();
    return copy;
}

void DmProxyEntity::worldDraw(IGiWorldDraw& wd) const
{
    // 属性按代理自己的（setAttributes 取公共属性，可以改过）；图元重放代理图形的图元段。
    // 没有变换过时不包变换，输出与原实体的 worldDraw 相同
    const bool transformed = !m_transform.isIdentity();
    if (transformed)
    {
        wd.geometry().pushTransform(m_transform);
    }
    GiStreamDrawable(m_graphics).worldDraw(wd);
    if (transformed)
    {
        wd.geometry().popTransform();
    }
}

void DmProxyEntity::accumulate(const GiTransform& step)
{
    if (!hasFlag(m_proxyFlags, DmProxyFlags::Transform))
    {
        return;
    }
    m_transform = step * m_transform;
    update();
}

bool DmProxyEntity::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    if (!hasFlag(m_proxyFlags, DmProxyFlags::Transform))
    {
        return false;
    }
    accumulate(GiTransform::fromGeMatrix3d(xform));
    return true;
}

void DmProxyEntity::saveData(IDmFiler& filer) const
{
    filer.writeBytes(std::span<const std::byte>(
        reinterpret_cast<const std::byte*>(m_data.data()), m_data.size()));
}

bool DmProxyEntity::restoreData(IDmFiler& filer, std::uint32_t version)
{
    const std::vector<std::byte> raw = filer.readBytes();
    m_data.resize(raw.size());
    if (!raw.empty())
    {
        std::memcpy(m_data.data(), raw.data(), raw.size());
    }
    m_version = version;
    return true;
}

void DmProxyEntity::onFilerInProxyMeta(DmProxyFlags flags,
                                       std::vector<std::byte> graphicsBytes,
                                       bool deferPostLoad)
{
    m_proxyFlags = flags;
    m_pendingGraphicsBytes = std::move(graphicsBytes);
    m_hasPendingGraphics = true;
    if (!deferPostLoad)
    {
        decodePendingGraphics();
    }
}

void DmProxyEntity::decodePendingGraphics()
{
    if (!m_hasPendingGraphics)
    {
        return;
    }
    m_hasPendingGraphics = false;
    GiStream graphics;
    if (!m_pendingGraphicsBytes.empty())
    {
        std::string buf(m_pendingGraphicsBytes.size(), '\0');
        std::memcpy(buf.data(), m_pendingGraphicsBytes.data(), m_pendingGraphicsBytes.size());
        std::istringstream iss(buf, std::ios::in | std::ios::binary);
        InputStream graphicsStream(iss);
        if (DmDocument* doc = getDocument())
        {
            graphics.read(graphicsStream, DmGiReferenceCodec(*doc));
        }
        else
        {
            graphics.read(graphicsStream, NullReferenceCodec());
        }
    }
    m_pendingGraphicsBytes.clear();
    m_graphics = std::move(graphics);
}

void DmProxyEntity::postLoadFinalize()
{
    decodePendingGraphics();
    DmCustomEntity::postLoadFinalize();
}

bool DmProxyEntity::restoreDataBytes(const std::string& bytes, std::uint32_t version)
{
    m_data = bytes;
    m_version = version;
    return true;
}

void DmProxyEntity::applyStoredTransform(const GiTransform& transform)
{
    m_transform = transform;
}

void DmProxyEntity::transferReferences(DmDocumentTransfer& transfer)
{
    m_graphics.remapReferences(
        [&transfer](GiReferenceKind kind, const void* object) -> const void*
        {
            if (!object)
            {
                return object;
            }
            if (kind == GiReferenceKind::Drawable)
            {
                const auto* block = dynamic_cast<const DmBlock*>(static_cast<const IGiDrawable*>(object));
                if (!block)
                {
                    return object;
                }
                return static_cast<const IGiDrawable*>(transfer.block(const_cast<DmBlock*>(block)));
            }
            // 字体是全进程的；图片像素不属于文档
            return object;
        },
        [&transfer](GiReferenceKind kind, DmObjectId id) -> DmObjectId
        {
            if (id.isNull())
            {
                return id;
            }
            switch (kind)
            {
            case GiReferenceKind::Layer:
                return transfer.layerId(DmTypedId<DmLayer>(id)).untyped();
            case GiReferenceKind::LineType:
                return transfer.lineTypeId(DmTypedId<DmLineType>(id)).untyped();
            default:
                return id;
            }
        });
}

bool DmProxyEntity::allows(const DmEntity* entity, DmProxyFlags operation)
{
    if (!entity || !entity->isDerivedFrom(DmCustomEntity::getClassTypeId()))
    {
        return true;
    }
    const auto* custom = static_cast<const DmCustomEntity*>(entity);
    return !custom->isProxy() || hasFlag(custom->proxyFlags(), operation);
}

std::vector<DmEntity*> DmProxyEntity::filterAllowed(const std::vector<DmEntity*>& entities, DmProxyFlags operation,
                                                    int* skipped)
{
    std::vector<DmEntity*> allowed;
    allowed.reserve(entities.size());
    int count = 0;
    for (DmEntity* entity : entities)
    {
        if (allows(entity, operation))
        {
            allowed.push_back(entity);
        }
        else
        {
            ++count;
        }
    }
    if (skipped)
    {
        *skipped = count;
    }
    return allowed;
}
