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

/// @file DmFontManager.h
/// @brief 字体管理器（unique_ptr 独占生命周期、双键索引、FONTALT、合成粗斜体与分级回退链）

#ifndef DMFONTMANAGER_H
#define DMFONTMANAGER_H

#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <ft2build.h>
#include FT_FREETYPE_H

#include <QString>

#include "DmFontTypes.h"
#include "IDmFont.h"

/// @brief 进程级（或单测独立实例）字体管理器
class DmFontManager
{
public:
    /// @brief 分级字形回退查询结果
    struct ResolvedGlyph
    {
        const IDmFont* font = nullptr;
        const DmGlyph* glyph = nullptr;
        bool syntheticItalic = false;  ///< 是否需要排版层叠加 +12° 合成斜体切变
    };

    /// @brief 获取进程全局唯一实例
    static DmFontManager& instance();

    DmFontManager();
    ~DmFontManager();

    DmFontManager(const DmFontManager&) = delete;
    DmFontManager& operator=(const DmFontManager&) = delete;
    DmFontManager(DmFontManager&&) = delete;
    DmFontManager& operator=(DmFontManager&&) = delete;

    /// @brief 通过 DmResourceLocator::enumerateFonts() 惰性初始化描述符列表与双键索引
    void initialize();

    /// @brief 使用指定描述符列表初始化（供单元测试隔离使用，不依赖全局定位器）
    void initialize(std::vector<DmFontDescriptor> descriptors);

    /// @brief 显式关闭并释放全部字体对象与 FreeType 库句柄（零泄漏）
    void shutdown();

    /// @brief 重扫描述符列表并重建索引（不销毁已返回的存活 IDmFont*，避免悬空）
    void invalidateCache();

    /// @brief 当前可用的全部字体描述符快照（线程安全返回常量引用）
    const std::vector<DmFontDescriptor>& availableFonts() const;

    /// @brief 按文件名（可含或不含路径）请求字体，支持 TTC faceIndex
    /// @param fileName 字体文件名或路径
    /// @param faceIndex TTC 子族索引（默认 0）
    /// @param allowFallback 找不到时是否回退到默认字体（Arial / FONTALT）
    /// @return 字体指针（由 DmFontManager 独占持有）；失败返回 nullptr
    IDmFont* requestFontByFile(const QString& fileName, int faceIndex = 0, bool allowFallback = false);

    /// @brief 按系统字体族名（中英文双键不区分大小写）请求字体
    /// @param family 英文或本地化族名（如 "SimSun" 或 "宋体"）
    /// @param bold 是否请求粗体
    /// @param italic 是否请求斜体
    /// @param allowSynthetic 缺失粗/斜子族时是否自动生成合成粗体/标记合成斜体
    /// @return 字体指针；族不存在时返回 nullptr
    IDmFont* requestSystemFont(const QString& family, bool bold, bool italic, bool allowSynthetic = true);

    /// @brief 自动识别文件名或族名并返回最匹配的字体（必要时回写 ioBold/ioItalic）
    IDmFont* requestFontClosest(const QString& nameOrFamily, bool& ioBold, bool& ioItalic);

    /// @brief 设置 FONTALT 全局替代字体文件名
    void setAltFontFile(const QString& fileName);

    /// @brief 获取 FONTALT 全局替代字体文件名
    QString altFontFile() const;

    /// @brief 按 5 级回退链解析单个 Unicode 码点的字形
    /// @details 顺序：主字体 -> 大字体 -> FONTALT -> 语种默认字体 -> 保证有效的 '?' 字形
    ResolvedGlyph resolveGlyph(char32_t code, IDmFont* primaryFont, IDmFont* bigFont = nullptr) const;

private:
    void ensureInitializedLocked();
    void rebuildIndicesLocked();
    bool ensureFtLibraryLocked() const;
    IDmFont* getOrCreateFontLocked(const DmFontDescriptor& desc, bool syntheticBold, bool syntheticItalic);
    IDmFont* requestFontByFileConst(const QString& fileName, int faceIndex = 0) const;

    mutable std::shared_mutex m_mutex;
    mutable std::mutex m_ftMutex;
    mutable FT_Library m_ftLibrary = nullptr;

    bool m_initialized = false;
    QString m_altFontFile;
    std::vector<DmFontDescriptor> m_descriptors;
    std::unordered_map<std::string, std::vector<std::size_t>> m_byLowerFileName;
    std::unordered_map<std::string, std::vector<std::size_t>> m_byLowerFamily;

    std::vector<std::unique_ptr<IDmFont>> m_fonts;
    std::unordered_map<std::string, IDmFont*> m_fontInstances;
};

#endif // DMFONTMANAGER_H
