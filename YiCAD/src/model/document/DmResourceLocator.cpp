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

/// @file DmResourceLocator.cpp
/// @brief Model 层外部资源定位门面实现

#include "DmResourceLocator.h"

namespace
{
IDmResourceLocator* g_provider = nullptr;
} // namespace

void DmResourceLocator::setProvider(IDmResourceLocator* locator) noexcept
{
    g_provider = locator;
}

IDmResourceLocator* DmResourceLocator::provider() noexcept
{
    return g_provider;
}

QStringList DmResourceLocator::fontFiles()
{
    return g_provider ? g_provider->fontFiles() : QStringList{};
}

QStringList DmResourceLocator::patternFiles()
{
    return g_provider ? g_provider->patternFiles() : QStringList{};
}
