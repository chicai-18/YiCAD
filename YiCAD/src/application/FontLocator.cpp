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

/// @file FontLocator.cpp
/// @brief 系统字体与 SHX 字体文件扫描器实现

#include "FontLocator.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>

#if defined(Q_OS_WIN32)
#include <dwrite.h>
#endif

namespace
{
/// @brief 递归收集指定目录下的 TTF/TTC 文件
void collectFontsRecursive(const QString& dirPath, QStringList& fontPaths)
{
    const QStringList names = QDir(dirPath).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& name : names)
    {
        const QString fullPath = dirPath + QLatin1Char('/') + name;
        const QFileInfo fi(fullPath);
        if (fi.isFile())
        {
            const QString lowerPath = fullPath.toLower();
            if (lowerPath.endsWith(QLatin1String(".ttf")) || lowerPath.endsWith(QLatin1String(".ttc")))
            {
                fontPaths.append(fullPath);
            }
        }
        else if (fi.isDir())
        {
            collectFontsRecursive(fullPath, fontPaths);
        }
    }
}

#if defined(Q_OS_WIN32)
/// @brief 借助 DirectWrite 枚举 Windows 系统与用户安装的字体文件路径（完整释放全部 COM 接口）
QStringList enumWindowsSystemFonts()
{
    QStringList result;
    QSet<QString> seen;

    IDWriteFactory* dwriteFactory = nullptr;
    HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED,
                                     __uuidof(IDWriteFactory),
                                     reinterpret_cast<IUnknown**>(&dwriteFactory));
    if (FAILED(hr) || !dwriteFactory)
    {
        return result;
    }

    IDWriteFontCollection* sysCollection = nullptr;
    hr = dwriteFactory->GetSystemFontCollection(&sysCollection, FALSE);
    if (FAILED(hr) || !sysCollection)
    {
        dwriteFactory->Release();
        return result;
    }

    const UINT32 familyCount = sysCollection->GetFontFamilyCount();
    for (UINT32 i = 0; i < familyCount; ++i)
    {
        IDWriteFontFamily* fontFamily = nullptr;
        hr = sysCollection->GetFontFamily(i, &fontFamily);
        if (FAILED(hr) || !fontFamily)
        {
            continue;
        }

        const UINT32 fontCount = fontFamily->GetFontCount();
        for (UINT32 j = 0; j < fontCount; ++j)
        {
            IDWriteFont* font = nullptr;
            hr = fontFamily->GetFont(j, &font);
            if (FAILED(hr) || !font)
            {
                continue;
            }

            IDWriteFontFace* fontFace = nullptr;
            hr = font->CreateFontFace(&fontFace);
            if (FAILED(hr) || !fontFace)
            {
                font->Release();
                continue;
            }

            UINT32 fileCount = 0;
            hr = fontFace->GetFiles(&fileCount, nullptr);
            if (SUCCEEDED(hr) && fileCount > 0)
            {
                auto** fontFiles = new IDWriteFontFile*[fileCount]();
                hr = fontFace->GetFiles(&fileCount, fontFiles);
                if (SUCCEEDED(hr))
                {
                    for (UINT32 k = 0; k < fileCount; ++k)
                    {
                        IDWriteFontFile* fontFile = fontFiles[k];
                        if (!fontFile)
                        {
                            continue;
                        }

                        const void* refKey = nullptr;
                        UINT32 refKeySize = 0;
                        hr = fontFile->GetReferenceKey(&refKey, &refKeySize);
                        if (SUCCEEDED(hr))
                        {
                            IDWriteFontFileLoader* loader = nullptr;
                            hr = fontFile->GetLoader(&loader);
                            if (SUCCEEDED(hr) && loader)
                            {
                                IDWriteLocalFontFileLoader* localLoader = nullptr;
                                hr = loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader),
                                                            reinterpret_cast<void**>(&localLoader));
                                if (SUCCEEDED(hr) && localLoader)
                                {
                                    UINT32 pathLength = 0;
                                    hr = localLoader->GetFilePathLengthFromKey(refKey, refKeySize, &pathLength);
                                    if (SUCCEEDED(hr))
                                    {
                                        auto* path = new WCHAR[pathLength + 1];
                                        hr = localLoader->GetFilePathFromKey(refKey, refKeySize, path, pathLength + 1);
                                        if (SUCCEEDED(hr))
                                        {
                                            const QString qpath = QString::fromWCharArray(path);
                                            const QString lowerPath = qpath.toLower();
                                            if ((lowerPath.endsWith(QLatin1String(".ttf"))
                                                 || lowerPath.endsWith(QLatin1String(".ttc")))
                                                && !seen.contains(lowerPath))
                                            {
                                                seen.insert(lowerPath);
                                                result.append(qpath);
                                            }
                                        }
                                        delete[] path;
                                    }
                                    localLoader->Release();
                                }
                                loader->Release();
                            }
                        }
                        fontFile->Release();
                    }
                }
                delete[] fontFiles;
            }

            fontFace->Release();
            font->Release();
        }
        fontFamily->Release();
    }

    sysCollection->Release();
    dwriteFactory->Release();
    return result;
}
#endif
} // namespace

QStringList FontLocator::systemFontFiles()
{
#if defined(Q_OS_WIN32)
    return enumWindowsSystemFonts();
#else
    QStringList fontPaths;
    const QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::FontsLocation);
    for (const QString& dir : dirs)
    {
        collectFontsRecursive(dir, fontPaths);
    }
    return fontPaths;
#endif
}

QStringList FontLocator::collectFontFiles(const QStringList& shxDirs)
{
    QStringList fontFiles;
    for (const QString& dirPath : shxDirs)
    {
        const QDir dir(dirPath);
        if (dir.exists() && dir.isReadable())
        {
            const QStringList files = dir.entryList(QStringList{QStringLiteral("*.shx")});
            for (const QString& file : files)
            {
                fontFiles.append(dirPath + QLatin1Char('/') + file.toLower());
            }
        }
    }
    fontFiles.append(systemFontFiles());
    return fontFiles;
}
