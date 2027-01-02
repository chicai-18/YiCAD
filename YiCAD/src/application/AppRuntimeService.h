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

/// @file AppRuntimeService.h
/// @brief Application 层宿主运行时服务：承载路径查找、资源定位、翻译加载与默认文件格式状态

#ifndef APPRUNTIMESERVICE_H
#define APPRUNTIMESERVICE_H

#include <QList>
#include <QString>
#include <QStringList>

#include "DmResourceLocator.h"

class QTranslator;

/// @brief 宿主运行时服务单例（取代原错放于 Model 层的 DmSystem）
class AppRuntimeService final : public IDmResourceLocator
{
public:
    /// @brief 获取进程唯一的宿主运行时服务实例
    static AppRuntimeService& instance();

    AppRuntimeService(const AppRuntimeService&) = delete;
    AppRuntimeService& operator=(const AppRuntimeService&) = delete;

    /// @brief 初始化宿主运行时（配置日志/计时、初始化 Model 类型树、注册原生格式与资源定位器）
    /// @param appName 应用程序名称
    /// @param appVersion 应用程序版本
    /// @param appDirName 应用目录名（如 "YiCAD"）
    /// @param appDir 应用程序可执行文件所在绝对路径，为空时取当前工作目录
    void init(const QString& appName,
              const QString& appVersion,
              const QString& appDirName,
              const QString& appDir = QString());

    /// @brief 释放已加载的翻译器、清除资源提供者并复位字体缓存
    void shutdown();

    /// @brief 是否已完成初始化
    bool isInitialized() const noexcept { return m_initialized; }

    /// @brief 创建用户主目录下的相对路径
    bool createPaths(const QString& directory) const;

    /// @brief 用户主目录
    QString homeDir() const;
    /// @brief 当前工作目录
    QString currentDir() const;
    /// @brief 应用程序目录
    QString appDir() const;
    /// @brief 应用数据目录（不存在时自动创建）
    QString appDataDir() const;

    /// @brief 获取全部可用字体文件路径（SHX / TTF / TTC，惰性缓存）
    QStringList fontFiles() override;
    /// @brief 枚举全部可用字体描述符（零 FT_New_Face，惰性缓存）
    std::vector<DmFontDescriptor> enumerateFonts() override;
    /// @brief 失效字体文件与描述符缓存，使下次访问重新扫描
    void invalidateFontCache() noexcept;

    /// @brief 获取全部填充图案文件路径（.pat）
    QStringList patternFiles() override;
    /// @brief 获取全部线型定义文件路径（.lin）
    QStringList lineTypeFiles() const;
    /// @brief 获取全部脚本文件路径（.qs）
    QStringList scriptFiles() const;
    /// @brief 获取全部机床配置文件路径（.cxm）
    QStringList machineFiles() const;
    /// @brief 获取帮助文档路径
    QString docPath() const;

    /// @brief 应用名称
    QString appName() const;
    /// @brief 应用版本
    QString appVersion() const;

    /// @brief 搜索指定子目录中具有给定扩展名的全部文件
    QStringList fileList(const QString& subDirectory, const QString& fileExtension) const;
    /// @brief 获取存在且可读的共享子目录搜索路径列表
    QStringList directoryList(const QString& subDirectory) const;

    /// @brief 加载主程序、插件与 Qt 标准对话框翻译包
    void loadTranslation(const QString& lang);

    /// @brief 加载进程内扩展自带的翻译包 <name>_<语言>.qm
    /// @param name 扩展目录名（如 "ai"）
    /// @return 找到并安装返回 true
    bool loadExtensionTranslation(const QString& name);

    /// @brief 获取当前默认文件格式过滤标记
    QString currentFormatType() const;
    /// @brief 设置当前默认文件格式过滤标记
    void setCurrentFormatType(const QString& formatType);

private:
    AppRuntimeService();
    ~AppRuntimeService() override;

    QString             m_appName;
    QString             m_appVersion;
    QString             m_appDirName;
    QString             m_appDir;

    QStringList         m_fontFiles;
    bool                m_fontFilesCached = false;
    std::vector<DmFontDescriptor> m_fontDescriptors;
    bool                m_fontDescriptorsCached = false;
    bool                m_initialized = false;

    QTranslator*        m_pTranslatorQt = nullptr;
    QTranslator*        m_pTranslatorYiCAD = nullptr;
    QTranslator*        m_pTranslatorPlugIns = nullptr;
    QList<QTranslator*> m_extensionTranslators;
    QString             m_translationLang;
    QString             m_currentFormatType;
};

#endif // APPRUNTIMESERVICE_H
