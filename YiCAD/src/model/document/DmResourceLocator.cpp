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

#include <QFileInfo>
#include <QSet>

#include "DmShxParser.h"

namespace
{
IDmResourceLocator* g_provider = nullptr;
} // namespace

std::vector<DmFontDescriptor> IDmResourceLocator::enumerateFonts()
{
    std::vector<DmFontDescriptor> result;
    QSet<QString> seen;

    const QStringList files = fontFiles();
    result.reserve(static_cast<std::size_t>(files.size()));

    for (const QString& path : files)
    {
        const QFileInfo fi(path);
        const QString absPath = fi.absoluteFilePath();
        const QString lowerPath = absPath.toLower();
        if (seen.contains(lowerPath))
        {
            continue;
        }
        seen.insert(lowerPath);

        DmFontDescriptor desc;
        desc.filePath = absPath;
        desc.fileName = fi.fileName();
        desc.faceIndex = 0;

        if (lowerPath.endsWith(QLatin1String(".shx")))
        {
            const DmFontKind shxKind = DmShxParser::probeShxFile(absPath);
            if (shxKind == DmFontKind::Invalid)
            {
                continue;
            }
            desc.kind = shxKind;
            desc.familyName = fi.fileName();
            desc.localizedFamilyName = fi.fileName();
            desc.styleName = QStringLiteral("Regular");
            desc.valid = true;
        }
        else if (lowerPath.endsWith(QLatin1String(".ttf"))
                 || lowerPath.endsWith(QLatin1String(".ttc"))
                 || lowerPath.endsWith(QLatin1String(".otf")))
        {
            desc.kind = DmFontKind::TrueType;
            desc.familyName = fi.completeBaseName();
            desc.localizedFamilyName = desc.familyName;
            desc.styleName = QStringLiteral("Regular");
            desc.valid = true;
        }
        else
        {
            continue;
        }
        result.push_back(std::move(desc));
    }
    return result;
}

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

std::vector<DmFontDescriptor> DmResourceLocator::enumerateFonts()
{
    return g_provider ? g_provider->enumerateFonts() : std::vector<DmFontDescriptor>{};
}

QStringList DmResourceLocator::patternFiles()
{
    return g_provider ? g_provider->patternFiles() : QStringList{};
}
