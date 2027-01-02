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

/// @file ImageData.cpp
/// @brief 图像数据结构类实现

#include "ImageData.h"

#include <cmath>

#include "GeInterop.h"

namespace
{
GeVector3d normalizeOrZ(const GeVector3d& n) noexcept
{
    return (std::isfinite(n.x) && std::isfinite(n.y) && std::isfinite(n.z)
            && n.lengthSq() > GeTol::defaultTol().equalVectorSq())
        ? n.normalized()
        : GeVector3d::kZAxis;
}
}  // namespace

ImageData::ImageData(int handle,
                     const DmVector& insertionPoint,
                     const DmVector& uVector,
                     const DmVector& vVector,
                     const DmVector& size,
                     const std::string& file,
                     int brightness,
                     int contrast,
                     int fade,
                     int perLine,
                     unsigned char* buf)
    : m_iHandle(handle)
    , m_insertionPoint(toGePoint3d(insertionPoint))
    , m_uVector(toGeVector3d(uVector))
    , m_vVector(toGeVector3d(vVector))
    , m_size(toGeVector3d(size))
    , m_strFilePath(file)
    , m_iBrightness(brightness)
    , m_iContrast(contrast)
    , m_iFade(fade)
    , m_length(perLine)
    , m_pFirst(buf)
{
}

void ImageData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}

int ImageData::getHandle() const
{
    return m_iHandle;
}

void ImageData::setHandle(const int& handle)
{
    m_iHandle = handle;
}

DmVector ImageData::getInsertionPoint() const
{
    return toDmVector(m_insertionPoint);
}

void ImageData::setInsertionPoint(const DmVector& pos)
{
    m_insertionPoint = toGePoint3d(pos);
}

DmVector ImageData::getUVector() const
{
    return toDmVector(m_uVector);
}

void ImageData::setUVector(const DmVector& vec)
{
    m_uVector = toGeVector3d(vec);
}

DmVector ImageData::getVVector() const
{
    return toDmVector(m_vVector);
}

void ImageData::setVVector(const DmVector& vec)
{
    m_vVector = toGeVector3d(vec);
}

DmVector ImageData::getSize() const
{
    return toDmVector(m_size);
}

void ImageData::setSize(const DmVector& size)
{
    m_size = toGeVector3d(size);
}

std::string ImageData::getPath() const
{
    return m_strFilePath;
}

void ImageData::setPath(const std::string& path)
{
    m_strFilePath = path;
}

int ImageData::getBrightness() const
{
    return m_iBrightness;
}

void ImageData::setBrightness(const int& bri)
{
    m_iBrightness = bri;
}

int ImageData::getContrast() const
{
    return m_iContrast;
}

void ImageData::setContrast(const int& contrast)
{
    m_iContrast = contrast;
}

int ImageData::getFade() const
{
    return m_iFade;
}

void ImageData::setFade(const int& fade)
{
    m_iFade = fade;
}

DmRect ImageData::getRoundPoint() const
{
    return toDmRect(m_boundsBox);
}

void ImageData::setRoundPoint(const DmRect& pt)
{
    m_boundsBox = toGeBox3d(pt);
}

DmVector ImageData::getScale() const
{
    return toDmVector(m_scale);
}

void ImageData::setScale(const DmVector& scale)
{
    m_scale = toGeVector3d(scale);
}

int ImageData::getBytesPerLine()
{
    return m_length;
}

void ImageData::setBytesPerLine(const int& len)
{
    m_length = len;
}

unsigned char* ImageData::getbits()
{
    return m_pFirst;
}

void ImageData::setBits(unsigned char* bit)
{
    m_pFirst = bit;
}
