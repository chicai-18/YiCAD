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

/// @file DmFontManager.cpp
/// @brief 字体管理器实现

#include "DmFontManager.h"

#include <algorithm>
#include <array>

#include <QFileInfo>

#include "DmResourceLocator.h"
#include "DmShxFont.h"
#include "DmTrueTypeFont.h"

namespace
{
/// @brief 将字符串转为小写 UTF-8 键
std::string toLowerKey(const QString& text)
{
    return text.toLower().toUtf8().toStdString();
}

/// @brief 构造已实例化字体的唯一缓存键
std::string makeInstanceKey(const DmFontDescriptor& desc, bool syntheticBold, bool syntheticItalic)
{
    std::string key = toLowerKey(desc.filePath.isEmpty() ? desc.fileName : desc.filePath);
    key.push_back('|');
    key += std::to_string(desc.faceIndex);
    key.push_back('|');
    key.push_back(syntheticBold ? '1' : '0');
    key.push_back(syntheticItalic ? '1' : '0');
    return key;
}

/// @brief 判断是否为中文字符或常见中文标点
bool isCjkCodePoint(char32_t code) noexcept
{
    if ((code >= 0x4E00u && code <= 0x9FFFu)
        || (code >= 0x3400u && code <= 0x4DBFu)
        || (code >= 0xF900u && code <= 0xFAFFu)
        || (code >= 0x20000u && code <= 0x2CEAFu)
        || (code >= 0x3000u && code <= 0x303Fu)
        || (code >= 0xFF00u && code <= 0xFFEFu))
    {
        return true;
    }
    switch (code)
    {
    case 0x2013u:
    case 0x2014u:
    case 0x2018u:
    case 0x2019u:
    case 0x201Cu:
    case 0x201Du:
    case 0x2026u:
        return true;
    default:
        return false;
    }
}

/// @brief 判断是否为 CAD 常用符号
bool isCadSymbolCodePoint(char32_t code) noexcept
{
    switch (code)
    {
    case 0x2248u:
    case 0x2220u:
    case 0xE100u:
    case 0x2104u:
    case 0x0394u:
    case 0x0278u:
    case 0xE101u:
    case 0x2261u:
    case 0xE102u:
    case 0x2260u:
    case 0x2126u:
    case 0x03A9u:
    case 0x214Au:
    case 0x2082u:
    case 0x00B2u:
    case 0x00B3u:
    case 0x00B0u:
    case 0x00B1u:
    case 0x00D8u:
    case 0x2300u:
        return true;
    default:
        return false;
    }
}

/// @brief 在族描述符索引列表中查找指定粗斜体变体
const DmFontDescriptor* pickFamilyVariant(const std::vector<DmFontDescriptor>& descriptors,
                                          const std::vector<std::size_t>& indices,
                                          bool wantBold,
                                          bool wantItalic) noexcept
{
    for (const std::size_t idx : indices)
    {
        const DmFontDescriptor& d = descriptors[idx];
        if (d.valid && d.kind == DmFontKind::TrueType && d.bold == wantBold && d.italic == wantItalic)
        {
            return &d;
        }
    }
    return nullptr;
}
} // namespace

DmFontManager& DmFontManager::instance()
{
    static DmFontManager s_instance;
    return s_instance;
}

DmFontManager::DmFontManager() = default;

DmFontManager::~DmFontManager()
{
    shutdown();
}

void DmFontManager::ensureInitializedLocked()
{
    if (m_initialized)
    {
        return;
    }
    m_descriptors = DmResourceLocator::enumerateFonts();
    rebuildIndicesLocked();
    m_initialized = true;
}

void DmFontManager::rebuildIndicesLocked()
{
    m_byLowerFileName.clear();
    m_byLowerFamily.clear();

    for (std::size_t i = 0; i < m_descriptors.size(); ++i)
    {
        const DmFontDescriptor& d = m_descriptors[i];
        if (!d.valid || d.kind == DmFontKind::Invalid)
        {
            continue;
        }
        const QString baseName = d.fileName.isEmpty() ? QFileInfo(d.filePath).fileName() : d.fileName;
        if (!baseName.isEmpty())
        {
            m_byLowerFileName[toLowerKey(baseName)].push_back(i);
        }
        if (!d.familyName.isEmpty())
        {
            m_byLowerFamily[toLowerKey(d.familyName)].push_back(i);
        }
        if (!d.localizedFamilyName.isEmpty() && d.localizedFamilyName != d.familyName)
        {
            m_byLowerFamily[toLowerKey(d.localizedFamilyName)].push_back(i);
        }
    }
}

bool DmFontManager::ensureFtLibraryLocked() const
{
    std::lock_guard<std::mutex> ftLock(m_ftMutex);
    if (m_ftLibrary != nullptr)
    {
        return true;
    }
    return FT_Init_FreeType(&m_ftLibrary) == 0 && m_ftLibrary != nullptr;
}

IDmFont* DmFontManager::getOrCreateFontLocked(const DmFontDescriptor& desc,
                                              bool syntheticBold,
                                              bool syntheticItalic)
{
    const std::string key = makeInstanceKey(desc, syntheticBold, syntheticItalic);
    if (const auto it = m_fontInstances.find(key); it != m_fontInstances.end())
    {
        return it->second;
    }

    DmFontDescriptor instanceDesc = desc;
    instanceDesc.syntheticBold = syntheticBold;
    instanceDesc.syntheticItalic = syntheticItalic;

    std::unique_ptr<IDmFont> font;
    if (isShxFontKind(instanceDesc.kind))
    {
        font = std::make_unique<DmShxFont>(std::move(instanceDesc));
    }
    else if (isTrueTypeFontKind(instanceDesc.kind))
    {
        if (!ensureFtLibraryLocked())
        {
            return nullptr;
        }
        font = std::make_unique<DmTrueTypeFont>(std::move(instanceDesc), m_ftLibrary, &m_ftMutex);
    }
    else
    {
        return nullptr;
    }

    IDmFont* raw = font.get();
    m_fonts.push_back(std::move(font));
    m_fontInstances.emplace(key, raw);
    return raw;
}

void DmFontManager::initialize()
{
    std::unique_lock<std::shared_mutex> writeLock(m_mutex);
    ensureInitializedLocked();
}

void DmFontManager::initialize(std::vector<DmFontDescriptor> descriptors)
{
    std::unique_lock<std::shared_mutex> writeLock(m_mutex);
    m_descriptors = std::move(descriptors);
    rebuildIndicesLocked();
    m_initialized = true;
}

void DmFontManager::shutdown()
{
    std::vector<std::unique_ptr<IDmFont>> toDestroy;
    {
        std::unique_lock<std::shared_mutex> writeLock(m_mutex);
        toDestroy = std::move(m_fonts);
        m_fonts.clear();
        m_fontInstances.clear();
        m_descriptors.clear();
        m_byLowerFileName.clear();
        m_byLowerFamily.clear();
        m_altFontFile.clear();
        m_initialized = false;
    }

    // 先析构所有字体对象（其析构会安全加 m_ftMutex 调 FT_Done_Face），再销毁 FT_Library
    toDestroy.clear();

    std::lock_guard<std::mutex> ftLock(m_ftMutex);
    if (m_ftLibrary)
    {
        FT_Done_FreeType(m_ftLibrary);
        m_ftLibrary = nullptr;
    }
}

void DmFontManager::invalidateCache()
{
    std::unique_lock<std::shared_mutex> writeLock(m_mutex);
    m_descriptors = DmResourceLocator::enumerateFonts();
    rebuildIndicesLocked();
    m_initialized = true;
}

const std::vector<DmFontDescriptor>& DmFontManager::availableFonts() const
{
    {
        std::shared_lock<std::shared_mutex> readLock(m_mutex);
        if (m_initialized)
        {
            return m_descriptors;
        }
    }
    auto* self = const_cast<DmFontManager*>(this);
    self->initialize();
    std::shared_lock<std::shared_mutex> readLock(m_mutex);
    return m_descriptors;
}

IDmFont* DmFontManager::requestFontByFile(const QString& fileName, int faceIndex, bool allowFallback)
{
    if (fileName.isEmpty())
    {
        return allowFallback ? requestFontByFile(QStringLiteral("arial.ttf"), 0, false) : nullptr;
    }

    const QFileInfo fi(fileName);
    const std::string lowerBase = toLowerKey(fi.fileName().isEmpty() ? fileName : fi.fileName());
    const std::string lowerFull = toLowerKey(fileName);

    IDmFont* found = nullptr;
    {
        std::unique_lock<std::shared_mutex> writeLock(m_mutex);
        ensureInitializedLocked();

        if (const auto it = m_byLowerFileName.find(lowerBase); it != m_byLowerFileName.end())
        {
            const std::vector<std::size_t>& candidates = it->second;
            const DmFontDescriptor* exact = nullptr;
            const DmFontDescriptor* pathMatch = nullptr;
            for (const std::size_t idx : candidates)
            {
                const DmFontDescriptor& d = m_descriptors[idx];
                if (fi.isAbsolute() && toLowerKey(d.filePath) == lowerFull && d.faceIndex == faceIndex)
                {
                    exact = &d;
                    break;
                }
                if (d.faceIndex == faceIndex && !exact)
                {
                    exact = &d;
                }
                if (!pathMatch && d.valid)
                {
                    pathMatch = &d;
                }
            }
            if (exact)
            {
                found = getOrCreateFontLocked(*exact, false, false);
            }
            else if (pathMatch && faceIndex > 0 && isTrueTypeFontKind(pathMatch->kind))
            {
                // 无 DirectWrite 枚举的环境可能仅有 faceIndex=0 的描述符，按需克隆支持 TTC 子族
                DmFontDescriptor clone = *pathMatch;
                clone.faceIndex = faceIndex;
                found = getOrCreateFontLocked(clone, false, false);
            }
        }
    }

    if (!found && allowFallback)
    {
        const QString alt = altFontFile();
        if (!alt.isEmpty() && toLowerKey(alt) != lowerBase)
        {
            found = requestFontByFile(alt, 0, false);
        }
        if (!found && lowerBase != "arial.ttf")
        {
            found = requestFontByFile(QStringLiteral("arial.ttf"), 0, false);
        }
    }
    return found;
}

IDmFont* DmFontManager::requestFontByFileConst(const QString& fileName, int faceIndex) const
{
    return const_cast<DmFontManager*>(this)->requestFontByFile(fileName, faceIndex, false);
}

IDmFont* DmFontManager::requestSystemFont(const QString& family, bool bold, bool italic, bool allowSynthetic)
{
    if (family.isEmpty())
    {
        return nullptr;
    }
    const std::string key = toLowerKey(family);

    std::unique_lock<std::shared_mutex> writeLock(m_mutex);
    ensureInitializedLocked();

    const auto it = m_byLowerFamily.find(key);
    if (it == m_byLowerFamily.end() || it->second.empty())
    {
        return nullptr;
    }
    const std::vector<std::size_t>& indices = it->second;

    // 1. 精确子族匹配
    if (const DmFontDescriptor* exact = pickFamilyVariant(m_descriptors, indices, bold, italic))
    {
        return getOrCreateFontLocked(*exact, false, false);
    }
    if (!allowSynthetic)
    {
        return nullptr;
    }

    // 2. 缺子族时启用合成粗体/合成斜体（决策 D6）
    if (bold && italic)
    {
        if (const DmFontDescriptor* d = pickFamilyVariant(m_descriptors, indices, true, false))
        {
            return getOrCreateFontLocked(*d, false, true);
        }
        if (const DmFontDescriptor* d = pickFamilyVariant(m_descriptors, indices, false, true))
        {
            return getOrCreateFontLocked(*d, true, false);
        }
        if (const DmFontDescriptor* d = pickFamilyVariant(m_descriptors, indices, false, false))
        {
            return getOrCreateFontLocked(*d, true, true);
        }
    }
    else if (bold)
    {
        if (const DmFontDescriptor* d = pickFamilyVariant(m_descriptors, indices, false, false))
        {
            return getOrCreateFontLocked(*d, true, false);
        }
        if (const DmFontDescriptor* d = pickFamilyVariant(m_descriptors, indices, true, true))
        {
            return getOrCreateFontLocked(*d, false, false);
        }
    }
    else if (italic)
    {
        if (const DmFontDescriptor* d = pickFamilyVariant(m_descriptors, indices, false, false))
        {
            return getOrCreateFontLocked(*d, false, true);
        }
        if (const DmFontDescriptor* d = pickFamilyVariant(m_descriptors, indices, true, true))
        {
            return getOrCreateFontLocked(*d, false, false);
        }
    }

    // 3. 兜底返回族内首个有效字体
    for (const std::size_t idx : indices)
    {
        if (m_descriptors[idx].valid && m_descriptors[idx].kind == DmFontKind::TrueType)
        {
            const bool needSynthBold = bold && !m_descriptors[idx].bold;
            const bool needSynthItalic = italic && !m_descriptors[idx].italic;
            return getOrCreateFontLocked(m_descriptors[idx], needSynthBold, needSynthItalic);
        }
    }
    return nullptr;
}

IDmFont* DmFontManager::requestFontClosest(const QString& nameOrFamily, bool& ioBold, bool& ioItalic)
{
    if (nameOrFamily.isEmpty())
    {
        return nullptr;
    }
    const QString lower = nameOrFamily.toLower();
    if (lower.endsWith(QLatin1String(".shx")))
    {
        ioBold = false;
        ioItalic = false;
        return requestFontByFile(nameOrFamily, 0, false);
    }
    if (lower.endsWith(QLatin1String(".ttf")) || lower.endsWith(QLatin1String(".ttc"))
        || lower.endsWith(QLatin1String(".otf")))
    {
        if (IDmFont* f = requestFontByFile(nameOrFamily, 0, false))
        {
            ioBold = f->descriptor().bold || f->descriptor().syntheticBold;
            ioItalic = f->descriptor().italic || f->descriptor().syntheticItalic;
            return f;
        }
    }
    if (IDmFont* f = requestSystemFont(nameOrFamily, ioBold, ioItalic, true))
    {
        ioBold = f->descriptor().bold || f->descriptor().syntheticBold;
        ioItalic = f->descriptor().italic || f->descriptor().syntheticItalic;
        return f;
    }
    return nullptr;
}

void DmFontManager::setAltFontFile(const QString& fileName)
{
    std::unique_lock<std::shared_mutex> writeLock(m_mutex);
    m_altFontFile = fileName;
}

QString DmFontManager::altFontFile() const
{
    std::shared_lock<std::shared_mutex> readLock(m_mutex);
    return m_altFontFile;
}

DmFontManager::ResolvedGlyph DmFontManager::resolveGlyph(char32_t code,
                                                         IDmFont* primaryFont,
                                                         IDmFont* bigFont) const
{
    auto tryFont = [code](IDmFont* font) -> ResolvedGlyph {
        if (!font)
        {
            return {};
        }
        if (const DmGlyph* g = font->findGlyph(code))
        {
            return ResolvedGlyph{font, g, font->descriptor().syntheticItalic};
        }
        return {};
    };

    // 1. 主字体
    if (auto r = tryFont(primaryFont); r.glyph)
    {
        return r;
    }

    // 2. 大字体（SHX 配对）
    if (auto r = tryFont(bigFont); r.glyph)
    {
        return r;
    }

    // 3. FONTALT
    const QString alt = altFontFile();
    if (!alt.isEmpty())
    {
        if (auto r = tryFont(requestFontByFileConst(alt, 0)); r.glyph)
        {
            return r;
        }
    }

    // 4. 语种默认字体
    if (isCjkCodePoint(code))
    {
        const std::array<const char*, 2> cjkDefaults = {"simsun.ttc", "msyh.ttc"};
        for (const char* name : cjkDefaults)
        {
            if (auto r = tryFont(requestFontByFileConst(QLatin1String(name), 0)); r.glyph)
            {
                return r;
            }
        }
    }
    else if (code <= 0x7Fu)
    {
        if (auto r = tryFont(requestFontByFileConst(QStringLiteral("arial.ttf"), 0)); r.glyph)
        {
            return r;
        }
    }
    else if (isCadSymbolCodePoint(code))
    {
        const std::array<const char*, 2> symDefaults = {"isocpeur.ttf", "arial.ttf"};
        for (const char* name : symDefaults)
        {
            if (auto r = tryFont(requestFontByFileConst(QLatin1String(name), 0)); r.glyph)
            {
                return r;
            }
        }
    }

    const std::array<const char*, 3> generalDefaults = {"arial.ttf", "simsun.ttc", "msyh.ttc"};
    for (const char* name : generalDefaults)
    {
        if (auto r = tryFont(requestFontByFileConst(QLatin1String(name), 0)); r.glyph)
        {
            return r;
        }
    }

    // 5. 保证有效的 '?' 兜底字形
    constexpr char32_t kQuestionMark = U'?';
    auto tryQuestion = [](IDmFont* font) -> ResolvedGlyph {
        if (!font)
        {
            return {};
        }
        if (const DmGlyph* g = font->findGlyph(kQuestionMark))
        {
            return ResolvedGlyph{font, g, font->descriptor().syntheticItalic};
        }
        return {};
    };

    if (auto r = tryQuestion(primaryFont); r.glyph)
    {
        return r;
    }
    if (auto r = tryQuestion(requestFontByFileConst(QStringLiteral("arial.ttf"), 0)); r.glyph)
    {
        return r;
    }
    if (auto r = tryQuestion(requestFontByFileConst(QStringLiteral("simsun.ttc"), 0)); r.glyph)
    {
        return r;
    }
    if (auto r = tryQuestion(requestFontByFileConst(QStringLiteral("msyh.ttc"), 0)); r.glyph)
    {
        return r;
    }
    if (!alt.isEmpty())
    {
        if (auto r = tryQuestion(requestFontByFileConst(alt, 0)); r.glyph)
        {
            return r;
        }
    }

    // 最后兜底：遍历已注册描述符，寻找任一包含 '?' 的有效字体
    const std::vector<DmFontDescriptor> descSnapshot = availableFonts();
    for (const DmFontDescriptor& d : descSnapshot)
    {
        if (!d.valid || d.kind == DmFontKind::Invalid)
        {
            continue;
        }
        IDmFont* candidate = requestFontByFileConst(d.filePath.isEmpty() ? d.fileName : d.filePath, d.faceIndex);
        if (auto r = tryQuestion(candidate); r.glyph)
        {
            return r;
        }
    }
    return {};
}
