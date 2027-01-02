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
                     const GePoint3d& insertionPoint,
                     const GeVector3d& uVector,
                     const GeVector3d& vVector,
                     const GeVector3d& size,
                     const std::string& file,
                     int brightness,
                     int contrast,
                     int fade,
                     int perLine,
                     unsigned char* buf)
    : m_iHandle(handle)
    , m_insertionPoint(insertionPoint)
    , m_uVector(uVector)
    , m_vVector(vVector)
    , m_size(size)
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
