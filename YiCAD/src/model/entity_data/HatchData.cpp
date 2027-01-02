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

/// @file HatchData.cpp
/// @brief 填充数据结构类实现

#include "HatchData.h"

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

HatchData::HatchData()
    : m_solid(false)
    , m_boundary(new DmRegion())
    , m_dAngle(0.0)
    , m_dScale(1.0)
    , m_pPattern(new DmPattern())
{
}

HatchData::HatchData(bool solid, double scale, double angle, DmPattern* pattern)
    : m_solid(solid)
    , m_boundary(new DmRegion())
    , m_dAngle(angle)
    , m_dScale(scale)
{
    if (pattern)
    {
        m_pPattern = std::make_shared<DmPattern>(*pattern);
    }
    else
    {
        m_pPattern = std::make_shared<DmPattern>();
    }
}

HatchData::HatchData(bool solid, double scale, double angle, const std::wstring& pattern)
    : m_solid(solid)
    , m_boundary(new DmRegion())
    , m_dAngle(angle)
    , m_dScale(scale)
    , m_pPattern(new DmPattern(pattern))
{
}

HatchData::HatchData(bool solid, const std::wstring& pattern)
    : m_solid(solid)
    , m_boundary(new DmRegion())
    , m_dAngle(0.0)
    , m_dScale(1.0)
    , m_pPattern(new DmPattern(pattern))
{
}

DmRegionPtr HatchData::getBoundary() const
{
    return m_boundary;
}

void HatchData::setBoundary(DmRegionPtr b)
{
    m_boundary = b;
}

std::wstring HatchData::getPatternName() const
{
    return m_pPattern->getPatternName();
}

void HatchData::setPatternName(const std::wstring& patternName)
{
    m_pPattern->setPatternName(patternName);
    if (patternName == L"SOLID")
    {
        m_solid = true;
    }
}

double HatchData::getPatternAngle() const
{
    return m_dAngle;
}

void HatchData::setPatternAngle(const double& angle)
{
    m_dAngle = angle;
}

double HatchData::getPatternScale() const
{
    return m_dScale;
}

void HatchData::setPatternScale(const double& scale)
{
    m_dScale = scale;
}

DmPattern HatchData::getPattern() const
{
    return *m_pPattern;
}

void HatchData::setPattern(const DmPattern& pattern)
{
    m_pPattern = std::make_shared<DmPattern>(pattern);
}

bool HatchData::isSolid() const
{
    return m_solid;
}

void HatchData::setIsSolid(const bool& solid)
{
    m_solid = solid;
}

int HatchData::getLoops()
{
    return static_cast<int>(m_boundary->size());
}

void HatchData::setNormal(const GeVector3d& n) noexcept
{
    m_normal = normalizeOrZ(n);
}
