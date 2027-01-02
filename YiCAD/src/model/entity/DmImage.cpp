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


/// @file DmImage.cpp
/// @brief 光栅图像实体实现，支持图片载入、变换和查询

#include "DmImage.h"

#include <iostream>
#include <fstream>

#include <QImage>
#include <QPolygonF>

#include "DmLine.h"
#include "DmMemento.h"
#include "DmSettings.h"
#include "Debug.h"
#include "Math2d.h"
#include "IDmFiler.h"
#include "IGiGeometry.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmImage, DmEntity, 0)

namespace
{
struct DmImageMemento final : IDmMemento
{
    DmEntityBaseState base;
    ImageData data;
    std::shared_ptr<const QImage> image;
    std::string loadedPath;
    bool isInit = false;

    DmImageMemento(DmEntityBaseState b,
                   ImageData d,
                   std::shared_ptr<const QImage> img,
                   std::string path,
                   bool init)
        : base(std::move(b))
        , data(std::move(d))
        , image(std::move(img))
        , loadedPath(std::move(path))
        , isInit(init)
    {
    }

    std::size_t memoryBytes() const override
    {
        return sizeof(*this) + loadedPath.capacity();
    }
};
}  // namespace

DmImage::DmImage(DmEntity* /*parent*/, const ImageData& d)
    : DmEntity()
    , data(d)
{
    update();
    calculateBorders();
}

DmImage::DmImage(const DmImage& _image)
    : DmEntity(_image)
    , data(_image.data)
    , m_img(_image.m_img)
    , m_loadedPath(_image.m_loadedPath)
    , isInit(_image.isInit)
{
}

DmImage& DmImage::operator=(const DmImage& _image)
{
    if (this != &_image)
    {
        DmEntity::operator=(_image);
        data = _image.data;
        m_img = _image.m_img;
        m_loadedPath = _image.m_loadedPath;
        isInit = _image.isInit;
    }
    return *this;
}

DmImage::DmImage(DmImage&& _image)
    : DmEntity(_image)
    , data(std::move(_image.data))
    , m_img(std::move(_image.m_img))
    , m_loadedPath(std::move(_image.m_loadedPath))
    , isInit(_image.isInit)
{
}

DmImage& DmImage::operator=(DmImage&& _image)
{
    if (this != &_image)
    {
        DmEntity::operator=(_image);
        data = std::move(_image.data);
        m_img = std::move(_image.m_img);
        m_loadedPath = std::move(_image.m_loadedPath);
        isInit = _image.isInit;
    }
    return *this;
}

std::unique_ptr<IDmMemento> DmImage::captureMemento() const
{
    return std::make_unique<DmImageMemento>(
        captureEntityBase(), data, m_img, m_loadedPath, isInit);
}

void DmImage::swapMemento(IDmMemento& memento)
{
    auto* m = dynamic_cast<DmImageMemento*>(&memento);
    assert(m != nullptr);
    if (!m)
    {
        return;
    }
    swapEntityBase(m->base);
    std::swap(data, m->data);
    std::swap(m_img, m->image);
    std::swap(m_loadedPath, m->loadedPath);
    std::swap(isInit, m->isInit);
    calculateBorders();
    bumpRevision();
}

DmEntity* DmImage::clone() const
{
    DmImage* i = new DmImage(*this);
    i->resetId();
    i->setHandle(getHandle());
    i->update();
    return i;
}

DM::EntityType DmImage::getEntityType() const
{
    return DM::EntityImage;
}

void DmImage::updateData(const GeVector3d& size, const GeVector3d& Uv, const GeVector3d& Vv)
{
    data.setSize(size);
    data.setUVector(Uv);
    data.setVVector(Vv);
    update();
    calculateBorders();
}

QString DmImage::getFile() const
{
    return QString::fromStdString(data.getPath());
}

void DmImage::setFile(const QString& file)
{
    data.setPath(file.toStdString());
}

GeVector3d DmImage::getUVector() const
{
    return data.uVector();
}

GeVector3d DmImage::getVVector() const
{
    return data.vVector();
}

int DmImage::getWidth() const
{
    return (int)data.getSize().x;
}

int DmImage::getHeight() const
{
    return (int)data.getSize().y;
}

int DmImage::getBrightness() const
{
    return data.getBrightness();
}

int DmImage::getContrast() const
{
    return data.getContrast();
}

int DmImage::getFade() const
{
    return data.getFade();
}

int DmImage::getHandle() const
{
    return data.getHandle();
}

void DmImage::setHandle(int h)
{
    data.setHandle(h);
}

int DmImage::getBytesPerLine()
{
    return data.getBytesPerLine();
}

void DmImage::setBytesPerLine(const int& len)
{
    data.setBytesPerLine(len);
}

unsigned char* DmImage::getbits()
{
    return data.getbits();
}

void DmImage::setBits(unsigned char* bit)
{
    data.setBits(bit);
}

double DmImage::getImageWidth()
{
    return data.getSize().x * data.getScale().x;
}

double DmImage::getImageHeight()
{
    return data.getSize().y * data.getScale().y;
}

void DmImage::update()
{
    bumpRevision();
    const std::string& path = data.getPath();
    if (!path.empty())
    {
        // 仅在首次加载或路径变化时读取磁盘，撤销/重做与普通更新复用同一像素缓冲
        if (!m_img || m_img->isNull() || m_loadedPath != path)
        {
            QImage loaded(QString::fromStdString(path));
            m_img = std::make_shared<const QImage>(std::move(loaded));
            m_loadedPath = path;
        }
        if (m_img && !m_img->isNull())
        {
            data.setSize(GeVector3d(m_img->width(), m_img->height(), 0.0));
            data.setBits(const_cast<unsigned char*>(m_img->constBits()));
            data.setBytesPerLine(m_img->bytesPerLine());
        }
    }
    else
    {
        unsigned char* bits = data.getbits();
        const int w = static_cast<int>(data.size().x);
        const int h = static_cast<int>(data.size().y);
        const int bpl = data.getBytesPerLine();
        const bool needRebuild = !m_img || m_img->isNull() || !m_loadedPath.empty()
            || m_img->width() != w || m_img->height() != h
            || m_img->bytesPerLine() != bpl || m_img->constBits() != bits;
        if (bits != nullptr && w > 0 && h > 0 && needRebuild)
        {
            QImage wrapped(bits, w, h, bpl, QImage::Format_ARGB32_Premultiplied);
            m_img = std::make_shared<const QImage>(std::move(wrapped));
            m_loadedPath.clear();
        }
        if (m_img && !m_img->isNull())
        {
            data.setSize(GeVector3d(m_img->width(), m_img->height(), 0.0));
            data.setBits(const_cast<unsigned char*>(m_img->constBits()));
            data.setBytesPerLine(m_img->bytesPerLine());
        }
    }
    calculateBorders();
}

ImageData DmImage::getData() const
{
    return data;
}

GePoint3d DmImage::getInsertionPoint() const
{
    return data.insertionPoint();
}

void DmImage::setInsertionPoint(const GePoint3d& ip)
{
    data.setInsertionPoint(ip);
    calculateBorders();
}

void DmImage::calculateBorders()
{
    const GeVectorSolutions sol = getCorners();
    m_bounds.reset();
    for (std::size_t i = 0; i < sol.size(); ++i)
    {
        m_bounds.addPoint(sol[i]);
    }
}

GeVectorSolutions DmImage::getCorners() const
{
    GeVectorSolutions sol(4);

    sol.set(0, data.insertionPoint());
    sol.set(1, data.insertionPoint() + data.uVector() * Math2d::round(data.size().x));
    sol.set(3, data.insertionPoint() + data.vVector() * Math2d::round(data.size().y));
    sol.set(2, sol[3] + data.uVector() * Math2d::round(data.size().x));

    return sol;
}

bool DmImage::containsPoint(const GePoint3d& coord) const
{
    QPolygonF paf;
    const GeVectorSolutions corners = getCorners();
    for (const GePoint3d& vp : corners)
    {
        paf.push_back(QPointF(vp.x, vp.y));
    }
    paf.push_back(paf.at(0));
    return paf.containsPoint(QPointF(coord.x, coord.y), Qt::OddEvenFill);
}

std::optional<GePoint3d> DmImage::getNearestEndpoint(const GePoint3d& coord,
    double* dist) const
{
    return getCorners().getClosest(coord, dist);
}

std::optional<GePoint3d> DmImage::getNearestPointOnEntity(const GePoint3d& coord,
    bool onEntity, double* dist, DmEntity** entity) const
{
    if (entity)
    {
        *entity = const_cast<DmImage*>(this);
    }

    const GeVectorSolutions corners = getCorners();
    if (containsPoint(coord))
    {
        if (dist)
        {
            *dist = 0.;
        }
        return coord;
    }
    GeVectorSolutions points;
    for (size_t i = 0; i < corners.size(); ++i)
    {
        size_t const j = (i + 1) % corners.size();
        DmLine const l{corners[i], corners[j]};
        if (const auto vp = l.getNearestPointOnEntity(coord, onEntity))
        {
            points.push_back(*vp);
        }
    }

    return points.getClosest(coord, dist);
}

std::optional<GePoint3d> DmImage::getNearestCenter(const GePoint3d& coord,
    double* dist) const
{
    const GeVectorSolutions corners = getCorners();
    GeVectorSolutions points;
    for (size_t i = 0; i < corners.size(); ++i)
    {
        size_t const j = (i + 1) % corners.size();
        points.push_back(corners[i] + (corners[j] - corners[i]) * 0.5);
    }
    points.push_back(corners[0] + (corners[2] - corners[0]) * 0.5);

    return points.getClosest(coord, dist);
}

// TODO: implement middlePoints
std::optional<GePoint3d> DmImage::getNearestMiddle(const GePoint3d& coord,
    double* dist, const int /*middlePoints*/) const
{
    return getNearestCenter(coord, dist);
}

double DmImage::getDistanceToPoint(const GePoint3d& coord,
    DmEntity** entity, DM::ResolveLevel /*level*/) const
{
    if (entity)
    {
        *entity = const_cast<DmImage*>(this);
    }

    const GeVectorSolutions corners = getCorners();

    if (containsPoint(coord))
    {
        DMSETTINGS->beginGroup("/Appearance");
        bool draftMode = (bool)DMSETTINGS->readNumEntry("/DraftMode", 0);
        DMSETTINGS->endGroup();
        if (!draftMode)
        {
            return double(0.);
        }
    }
    // continue to allow selecting by image edges
    double minDist = DM_MAXDOUBLE;

    for (size_t i = 0; i < corners.size(); ++i)
    {
        size_t const j = (i + 1) % corners.size();
        DmLine const l{corners[i], corners[j]};
        double const d = l.getDistanceToPoint(coord, nullptr);
        minDist = std::min(minDist, d);
    }

    return minDist;
}

bool DmImage::transformBy(const GeMatrix3d& xform)
{
    if (!isValidTransform(xform))
    {
        return false;
    }
    const GePoint3d oldIns = data.insertionPoint();
    const GeVector3d oldU = data.uVector();
    const GeVector3d oldV = data.vVector();
    const GeVector3d newU = xform.transformVector(oldU);
    const GeVector3d newV = xform.transformVector(oldV);

    const double oldULen = oldU.length();
    const double oldVLen = oldV.length();
    GeVector3d newScale = data.scale();
    if (oldULen > GeTol::defaultTol().equalVector)
    {
        newScale.x *= newU.length() / oldULen;
    }
    if (oldVLen > GeTol::defaultTol().equalVector)
    {
        newScale.y *= newV.length() / oldVLen;
    }

    GeVector3d normal = data.normal();
    double elevation = data.elevation();
    transformOcsPlane(xform, normal, elevation, &oldIns);

    data.setInsertionPoint(xform.transformPoint(oldIns));
    data.setUVector(newU);
    data.setVVector(newV);
    data.setScale(newScale);
    data.setNormal(normal);
    data.setElevation(elevation);
    calculateBorders();
    return true;
}

void DmImage::filerOut(IDmFiler& filer) const
{
    DmEntity::filerOut(filer);
    filer.writePoint3d(data.insertionPoint());
    filer.writeVector3d(data.uVector());
    filer.writeVector3d(data.vVector());
    filer.writeVector3d(data.size());
    filer.writeString(data.getPath());
    filer.writeInt32(data.getBrightness());
    filer.writeInt32(data.getContrast());
    filer.writeInt32(data.getFade());
    filer.writeVector3d(data.scale());
    filer.writeVector3d(data.normal());
    filer.writeDouble(data.elevation());
}

void DmImage::filerIn(IDmFiler& filer)
{
    DmEntity::filerIn(filer);
    data.setInsertionPoint(filer.readPoint3d());
    data.setUVector(filer.readVector3d());
    data.setVVector(filer.readVector3d());
    data.setSize(filer.readVector3d());
    const std::string path = filer.readString();
    if (!path.empty())
    {
        data.setPath(path);
    }
    data.setBrightness(filer.readInt32());
    data.setContrast(filer.readInt32());
    data.setFade(filer.readInt32());
    data.setScale(filer.readVector3d());
    data.setNormal(filer.readVector3d());
    data.setElevation(filer.readDouble());
    if (!filer.deferPostLoad())
    {
        postLoadFinalize();
    }
}

void DmImage::postLoadFinalize()
{
    update();
    calculateBorders();
}

void DmImage::worldDraw(IGiWorldDraw& wd) const
{
    // 四个角与 getCorners() 相同：像素数取整后乘以每像素的 u、v 向量
    GiImage image;
    image.origin = data.insertionPoint();
    image.width = static_cast<int>(Math2d::round(data.size().x));
    image.height = static_cast<int>(Math2d::round(data.size().y));
    image.u = data.uVector() * Math2d::round(data.size().x);
    image.v = data.vVector() * Math2d::round(data.size().y);
    image.path = QString::fromStdString(data.getPath());
    image.pixels = m_img.get();
    wd.geometry().image(image);
}
