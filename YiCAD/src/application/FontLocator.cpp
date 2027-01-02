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

#include "DmShxParser.h"

#if defined(Q_OS_WIN32)
# ifndef NOMINMAX
#  define NOMINMAX
# endif
#include <Windows.h>
#include <dwrite.h>
#endif

namespace
{
/// @brief 递归收集指定目录下的 TTF/TTC/OTF 文件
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
            if (lowerPath.endsWith(QLatin1String(".ttf"))
                || lowerPath.endsWith(QLatin1String(".ttc"))
                || lowerPath.endsWith(QLatin1String(".otf")))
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
/// @brief 文件内轻量 COM RAII 智能指针（确保任意退出路径严格 Release）
template <typename T>
class LocalComPtr
{
public:
    LocalComPtr() noexcept = default;
    ~LocalComPtr() { reset(); }

    LocalComPtr(const LocalComPtr&) = delete;
    LocalComPtr& operator=(const LocalComPtr&) = delete;

    T* get() const noexcept { return m_ptr; }
    T* operator->() const noexcept { return m_ptr; }
    explicit operator bool() const noexcept { return m_ptr != nullptr; }

    T** put() noexcept
    {
        reset();
        return &m_ptr;
    }

    void reset() noexcept
    {
        if (m_ptr)
        {
            m_ptr->Release();
            m_ptr = nullptr;
        }
    }

private:
    T* m_ptr = nullptr;
};

/// @brief 从 DirectWrite 本地化字符串集合中按指定 Locale 读取名称
QString readLocalizedStringByLocale(IDWriteLocalizedStrings* strings, const wchar_t* localeName)
{
    if (!strings || !localeName || localeName[0] == L'\0')
    {
        return QString();
    }
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (FAILED(strings->FindLocaleName(localeName, &index, &exists)) || !exists)
    {
        return QString();
    }
    UINT32 length = 0;
    if (FAILED(strings->GetStringLength(index, &length)) || length == 0)
    {
        return QString();
    }
    std::wstring buf(static_cast<std::size_t>(length) + 1u, L'\0');
    if (FAILED(strings->GetString(index, buf.data(), length + 1u)))
    {
        return QString();
    }
    return QString::fromWCharArray(buf.c_str(), static_cast<qsizetype>(length));
}

/// @brief 从 DirectWrite 本地化字符串集合中按索引读取名称
QString readLocalizedStringAt(IDWriteLocalizedStrings* strings, UINT32 index)
{
    if (!strings || index >= strings->GetCount())
    {
        return QString();
    }
    UINT32 length = 0;
    if (FAILED(strings->GetStringLength(index, &length)) || length == 0)
    {
        return QString();
    }
    std::wstring buf(static_cast<std::size_t>(length) + 1u, L'\0');
    if (FAILED(strings->GetString(index, buf.data(), length + 1u)))
    {
        return QString();
    }
    return QString::fromWCharArray(buf.c_str(), static_cast<qsizetype>(length));
}

/// @brief 提取 IDWriteFontFace 关联的首个本地 TTF/TTC/OTF 绝对路径
QString extractFontFaceFilePath(IDWriteFontFace* fontFace)
{
    if (!fontFace)
    {
        return QString();
    }
    UINT32 fileCount = 0;
    if (FAILED(fontFace->GetFiles(&fileCount, nullptr)) || fileCount == 0)
    {
        return QString();
    }

    std::vector<IDWriteFontFile*> rawFiles(fileCount, nullptr);
    QString foundPath;
    if (SUCCEEDED(fontFace->GetFiles(&fileCount, rawFiles.data())))
    {
        for (UINT32 k = 0; k < fileCount; ++k)
        {
            IDWriteFontFile* fontFile = rawFiles[k];
            if (!fontFile)
            {
                continue;
            }

            if (foundPath.isEmpty())
            {
                const void* refKey = nullptr;
                UINT32 refKeySize = 0;
                if (SUCCEEDED(fontFile->GetReferenceKey(&refKey, &refKeySize)))
                {
                    LocalComPtr<IDWriteFontFileLoader> loader;
                    if (SUCCEEDED(fontFile->GetLoader(loader.put())) && loader)
                    {
                        LocalComPtr<IDWriteLocalFontFileLoader> localLoader;
                        if (SUCCEEDED(loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader),
                                                             reinterpret_cast<void**>(localLoader.put())))
                            && localLoader)
                        {
                            UINT32 pathLength = 0;
                            if (SUCCEEDED(localLoader->GetFilePathLengthFromKey(refKey, refKeySize, &pathLength)))
                            {
                                std::wstring pathBuf(static_cast<std::size_t>(pathLength) + 1u, L'\0');
                                if (SUCCEEDED(localLoader->GetFilePathFromKey(refKey, refKeySize,
                                                                              pathBuf.data(), pathLength + 1u)))
                                {
                                    const QString qpath = QString::fromWCharArray(pathBuf.c_str(),
                                                                                  static_cast<qsizetype>(pathLength));
                                    const QString lowerPath = qpath.toLower();
                                    if (lowerPath.endsWith(QLatin1String(".ttf"))
                                        || lowerPath.endsWith(QLatin1String(".ttc"))
                                        || lowerPath.endsWith(QLatin1String(".otf")))
                                    {
                                        foundPath = qpath;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            fontFile->Release();
            rawFiles[k] = nullptr;
        }
    }
    return foundPath;
}

/// @brief 借助 DirectWrite 零 FT_New_Face 枚举 Windows 系统与用户安装的字体描述符
std::vector<DmFontDescriptor> enumWindowsSystemFontDescriptors()
{
    std::vector<DmFontDescriptor> result;
    QSet<QString> seenKeys;

    LocalComPtr<IDWriteFactory> dwriteFactory;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED,
                                   __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwriteFactory.put())))
        || !dwriteFactory)
    {
        return result;
    }

    LocalComPtr<IDWriteFontCollection> sysCollection;
    if (FAILED(dwriteFactory->GetSystemFontCollection(sysCollection.put(), FALSE)) || !sysCollection)
    {
        return result;
    }

    wchar_t userLocale[LOCALE_NAME_MAX_LENGTH] = {};
    GetUserDefaultLocaleName(userLocale, LOCALE_NAME_MAX_LENGTH);

    const UINT32 familyCount = sysCollection->GetFontFamilyCount();
    for (UINT32 i = 0; i < familyCount; ++i)
    {
        LocalComPtr<IDWriteFontFamily> fontFamily;
        if (FAILED(sysCollection->GetFontFamily(i, fontFamily.put())) || !fontFamily)
        {
            continue;
        }

        QString familyName;
        QString localizedFamilyName;
        LocalComPtr<IDWriteLocalizedStrings> familyNames;
        if (SUCCEEDED(fontFamily->GetFamilyNames(familyNames.put())) && familyNames)
        {
            familyName = readLocalizedStringByLocale(familyNames.get(), L"en-us");
            if (familyName.isEmpty())
            {
                familyName = readLocalizedStringAt(familyNames.get(), 0);
            }
            localizedFamilyName = readLocalizedStringByLocale(familyNames.get(), userLocale);
            if (localizedFamilyName.isEmpty() || localizedFamilyName == familyName)
            {
                const QString zhName = readLocalizedStringByLocale(familyNames.get(), L"zh-cn");
                if (!zhName.isEmpty())
                {
                    localizedFamilyName = zhName;
                }
            }
            if (localizedFamilyName.isEmpty())
            {
                localizedFamilyName = familyName;
            }
        }

        const UINT32 fontCount = fontFamily->GetFontCount();
        for (UINT32 j = 0; j < fontCount; ++j)
        {
            LocalComPtr<IDWriteFont> font;
            if (FAILED(fontFamily->GetFont(j, font.put())) || !font)
            {
                continue;
            }

            // 过滤模拟粗斜体，确保 D6 合成粗斜体基于真实子族缺失正确触发
            if (font->GetSimulations() != DWRITE_FONT_SIMULATIONS_NONE)
            {
                continue;
            }

            LocalComPtr<IDWriteFontFace> fontFace;
            if (FAILED(font->CreateFontFace(fontFace.put())) || !fontFace)
            {
                continue;
            }

            const QString filePath = extractFontFaceFilePath(fontFace.get());
            if (filePath.isEmpty())
            {
                continue;
            }

            const int faceIndex = static_cast<int>(fontFace->GetIndex());
            const QString dedupKey = filePath.toLower() + QLatin1Char('#') + QString::number(faceIndex);
            if (seenKeys.contains(dedupKey))
            {
                continue;
            }
            seenKeys.insert(dedupKey);

            QString styleName;
            LocalComPtr<IDWriteLocalizedStrings> faceNames;
            if (SUCCEEDED(font->GetFaceNames(faceNames.put())) && faceNames)
            {
                styleName = readLocalizedStringByLocale(faceNames.get(), L"en-us");
                if (styleName.isEmpty())
                {
                    styleName = readLocalizedStringAt(faceNames.get(), 0);
                }
            }

            const QFileInfo fi(filePath);
            DmFontDescriptor desc;
            desc.filePath = filePath;
            desc.fileName = fi.fileName();
            desc.familyName = familyName.isEmpty() ? fi.completeBaseName() : familyName;
            desc.localizedFamilyName = localizedFamilyName.isEmpty() ? desc.familyName : localizedFamilyName;
            desc.styleName = styleName.isEmpty() ? QStringLiteral("Regular") : styleName;
            desc.faceIndex = faceIndex;
            desc.kind = DmFontKind::TrueType;
            desc.bold = (font->GetWeight() >= DWRITE_FONT_WEIGHT_SEMI_BOLD);
            desc.italic = (font->GetStyle() != DWRITE_FONT_STYLE_NORMAL);
            desc.valid = true;
            result.push_back(std::move(desc));
        }
    }

    return result;
}

/// @brief 借助 DirectWrite 枚举 Windows 系统与用户安装的字体文件路径
QStringList enumWindowsSystemFonts()
{
    QStringList result;
    QSet<QString> seen;
    const std::vector<DmFontDescriptor> descs = enumWindowsSystemFontDescriptors();
    for (const DmFontDescriptor& desc : descs)
    {
        const QString lowerPath = desc.filePath.toLower();
        if (!seen.contains(lowerPath))
        {
            seen.insert(lowerPath);
            result.append(desc.filePath);
        }
    }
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

std::vector<DmFontDescriptor> FontLocator::enumerateSystemFontDescriptors()
{
#if defined(Q_OS_WIN32)
    return enumWindowsSystemFontDescriptors();
#else
    std::vector<DmFontDescriptor> result;
    QStringList paths;
    const QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::FontsLocation);
    for (const QString& dir : dirs)
    {
        collectFontsRecursive(dir, paths);
    }
    QSet<QString> seen;
    for (const QString& path : paths)
    {
        const QString lower = path.toLower();
        if (seen.contains(lower))
        {
            continue;
        }
        seen.insert(lower);
        const QFileInfo fi(path);
        DmFontDescriptor desc;
        desc.filePath = fi.absoluteFilePath();
        desc.fileName = fi.fileName();
        desc.familyName = fi.completeBaseName();
        desc.localizedFamilyName = desc.familyName;
        desc.styleName = QStringLiteral("Regular");
        desc.faceIndex = 0;
        desc.kind = DmFontKind::TrueType;
        desc.valid = true;
        result.push_back(std::move(desc));
    }
    return result;
#endif
}

std::vector<DmFontDescriptor> FontLocator::enumerateFontDescriptors(const QStringList& shxDirs)
{
    std::vector<DmFontDescriptor> result;
    QSet<QString> seenShx;

    for (const QString& dirPath : shxDirs)
    {
        const QDir dir(dirPath);
        if (!dir.exists() || !dir.isReadable())
        {
            continue;
        }
        const QStringList files = dir.entryList(QStringList{QStringLiteral("*.shx")}, QDir::Files);
        for (const QString& file : files)
        {
            const QString absPath = dir.absoluteFilePath(file);
            const QString lowerName = file.toLower();
            if (seenShx.contains(lowerName))
            {
                continue;
            }
            const DmFontKind shxKind = DmShxParser::probeShxFile(absPath);
            if (shxKind == DmFontKind::Invalid)
            {
                continue;
            }
            seenShx.insert(lowerName);

            DmFontDescriptor desc;
            desc.filePath = absPath;
            desc.fileName = file;
            desc.familyName = file;
            desc.localizedFamilyName = file;
            desc.styleName = QStringLiteral("Regular");
            desc.faceIndex = 0;
            desc.kind = shxKind;
            desc.valid = true;
            result.push_back(std::move(desc));
        }
    }

    std::vector<DmFontDescriptor> sysDescs = enumerateSystemFontDescriptors();
    result.reserve(result.size() + sysDescs.size());
    for (DmFontDescriptor& d : sysDescs)
    {
        result.push_back(std::move(d));
    }
    return result;
}
