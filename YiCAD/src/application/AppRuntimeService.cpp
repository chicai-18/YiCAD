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

/// @file AppRuntimeService.cpp
/// @brief Application 层宿主运行时服务实现

#include "AppRuntimeService.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTranslator>

#include "DmFontManager.h"
#include "DmSettings.h"
#include "DmTypeRegistry.h"
#include "FontLocator.h"
#include "ScopedTimer.h"
#include "YiCadLog.h"

AppRuntimeService& AppRuntimeService::instance()
{
    static AppRuntimeService service;
    return service;
}

AppRuntimeService::AppRuntimeService()
    : m_currentFormatType(QStringLiteral("ycd"))
{
}

AppRuntimeService::~AppRuntimeService()
{
    shutdown();
}

void AppRuntimeService::init(const QString& appName,
                             const QString& appVersion,
                             const QString& appDirName,
                             const QString& appDir)
{
    m_appName = appName;
    m_appVersion = appVersion;
    m_appDirName = appDirName;
    m_appDir = appDir.isEmpty() ? QDir::currentPath() : appDir;
    m_initialized = true;

    // 日志分类与耗时埋点的开关来自环境变量 YICAD_LOG / YICAD_PROFILE，
    // 必须在任何子系统输出日志之前配置好。
    yicad::configureLoggingFromEnvironment();
    yicad::Profiler::configureFromEnvironment();

    DmTypeRegistry::initialize();
    DmTypeRegistry::registerNativeFilters();
    DmResourceLocator::setProvider(this);
}

void AppRuntimeService::shutdown()
{
    DmFontManager::instance().shutdown();

    if (DmResourceLocator::provider() == this)
    {
        DmResourceLocator::setProvider(nullptr);
    }

    delete m_pTranslatorQt;
    m_pTranslatorQt = nullptr;
    delete m_pTranslatorYiCAD;
    m_pTranslatorYiCAD = nullptr;
    delete m_pTranslatorPlugIns;
    m_pTranslatorPlugIns = nullptr;
    qDeleteAll(m_extensionTranslators);
    m_extensionTranslators.clear();

    m_fontFiles.clear();
    m_fontFilesCached = false;
    m_fontDescriptors.clear();
    m_fontDescriptorsCached = false;
    m_translationLang.clear();
    m_initialized = false;
}

bool AppRuntimeService::createPaths(const QString& directory) const
{
    QDir dir;
    dir.cd(QDir::homePath());
    return dir.mkpath(directory);
}

QString AppRuntimeService::homeDir() const
{
    return QDir::homePath();
}

QString AppRuntimeService::currentDir() const
{
    return QDir::currentPath();
}

QString AppRuntimeService::appDir() const
{
    return m_appDir;
}

QString AppRuntimeService::appDataDir() const
{
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir dir(appData);
    if (!dir.exists() && !dir.mkpath(appData))
    {
        return QString();
    }
    return appData;
}

QStringList AppRuntimeService::fontFiles()
{
    if (!m_fontFilesCached)
    {
        m_fontFiles = FontLocator::collectFontFiles(directoryList(QStringLiteral("fonts")));
        m_fontFilesCached = true;
    }
    return m_fontFiles;
}

std::vector<DmFontDescriptor> AppRuntimeService::enumerateFonts()
{
    if (!m_fontDescriptorsCached)
    {
        m_fontDescriptors = FontLocator::enumerateFontDescriptors(directoryList(QStringLiteral("fonts")));
        m_fontDescriptorsCached = true;
    }
    return m_fontDescriptors;
}

void AppRuntimeService::invalidateFontCache() noexcept
{
    m_fontFiles.clear();
    m_fontFilesCached = false;
    m_fontDescriptors.clear();
    m_fontDescriptorsCached = false;
}

QStringList AppRuntimeService::patternFiles()
{
    return fileList(QStringLiteral("patterns"), QStringLiteral("pat"));
}

QStringList AppRuntimeService::lineTypeFiles() const
{
    return fileList(QStringLiteral("linetypes"), QStringLiteral("lin"));
}

QStringList AppRuntimeService::scriptFiles() const
{
    return fileList(QStringLiteral("scripts/qsa"), QStringLiteral("qs"));
}

QStringList AppRuntimeService::machineFiles() const
{
    return fileList(QStringLiteral("machines"), QStringLiteral("cxm"));
}

QString AppRuntimeService::docPath() const
{
    const QStringList lst = directoryList(QStringLiteral("doc"));
    return lst.isEmpty() ? QString() : lst.first();
}

QString AppRuntimeService::appName() const
{
    return m_appName;
}

QString AppRuntimeService::appVersion() const
{
    return m_appVersion;
}

QStringList AppRuntimeService::fileList(const QString& subDirectory, const QString& fileExtension) const
{
    const QStringList dirList = directoryList(subDirectory);
    QStringList results;
    for (const QString& path : dirList)
    {
        const QDir dir(path);
        if (dir.exists() && dir.isReadable())
        {
            const QStringList files = dir.entryList(QStringList{QStringLiteral("*.") + fileExtension});
            for (const QString& file : files)
            {
                results.append(path + QLatin1Char('/') + file.toLower());
            }
        }
    }
    return results;
}

QStringList AppRuntimeService::directoryList(const QString& rawSubDirectory) const
{
    QStringList dirList;
    const QString subDirectory = QDir::fromNativeSeparators(rawSubDirectory);

#if defined(Q_OS_MAC) || defined(Q_OS_WIN32)
    dirList.append(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                   + QLatin1Char('/') + m_appDirName + QLatin1Char('/') + subDirectory);
#endif

    dirList.append(homeDir() + QStringLiteral("/.") + m_appDirName + QLatin1Char('/') + subDirectory);

    if (!m_appDir.isEmpty() && m_appDir != QLatin1String("/") && m_appDir != homeDir() && m_appDir != currentDir())
    {
        dirList.append(m_appDir + QLatin1Char('/') + subDirectory);
    }

    dirList.append(QStringLiteral("/usr/share/doc/") + m_appDirName + QLatin1Char('/') + subDirectory);
    dirList.append(QStringLiteral("/usr/share/") + m_appDirName + QLatin1Char('/') + subDirectory);

#ifdef Q_OS_MAC
    if (!m_appDir.isEmpty() && m_appDir != QLatin1String("/"))
    {
        dirList.append(m_appDir + QStringLiteral("/../Resources/") + subDirectory);
    }
#else
    dirList.append(m_appDir + QStringLiteral("/resources/") + subDirectory);
#endif

    DMSETTINGS->beginGroup(QStringLiteral("/Paths"));
    if (subDirectory == QLatin1String("fonts"))
    {
        dirList += DMSETTINGS->readEntry(QStringLiteral("/Fonts"), QString()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
    }
    else if (subDirectory == QLatin1String("patterns"))
    {
        dirList += DMSETTINGS->readEntry(QStringLiteral("/Patterns"), QString()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
    }
    else if (subDirectory.startsWith(QLatin1String("scripts")))
    {
        dirList += DMSETTINGS->readEntry(QStringLiteral("/Scripts"), QString()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
    }
    else if (subDirectory.startsWith(QLatin1String("library")))
    {
        dirList += DMSETTINGS->readEntry(QStringLiteral("/Library"), QString()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
    }
    else if (subDirectory.startsWith(QLatin1String("po")))
    {
        dirList += DMSETTINGS->readEntry(QStringLiteral("/Translations"), QString()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
    }
    DMSETTINGS->endGroup();

    QStringList ret;
    for (const QString& candidate : dirList)
    {
        if (QFileInfo(candidate).isDir())
        {
            ret.append(candidate);
        }
    }
    return ret;
}

void AppRuntimeService::loadTranslation(const QString& lang)
{
    m_translationLang = lang;

    QString langLower;
    QString langUpper;
    const int i0 = lang.indexOf(QLatin1Char('_'));
    if (i0 >= 2 && lang.size() - i0 >= 2)
    {
        langLower = lang.left(i0) + QLatin1Char('_') + lang.mid(i0 + 1).toLower();
        langUpper = lang.left(i0) + QLatin1Char('_') + lang.mid(i0 + 1).toUpper();
    }
    else
    {
        langLower = lang;
    }

    QStringList lst = directoryList(QStringLiteral("qm"));
    DMSETTINGS->beginGroup(QStringLiteral("/Paths"));
    lst += DMSETTINGS->readEntry(QStringLiteral("/Translations"), QString()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
    DMSETTINGS->endGroup();

    const QString langFileLower = QStringLiteral("YiCAD_") + langLower + QStringLiteral(".qm");
    const QString langFileUpper = QStringLiteral("YiCAD_") + langUpper + QStringLiteral(".qm");
    const QString langPlugInsLower = QStringLiteral("plugins_") + langLower + QStringLiteral(".qm");
    const QString langPlugInsUpper = QStringLiteral("plugins_") + langUpper + QStringLiteral(".qm");
    const QString langQtLower = QStringLiteral("qtbase_") + langLower + QStringLiteral(".qm");
    const QString langQtUpper = QStringLiteral("qtbase_") + langUpper + QStringLiteral(".qm");

    auto* t = new QTranslator(nullptr);
    for (const QString& dir : lst)
    {
        if (!m_pTranslatorYiCAD)
        {
            if (t->load(langFileLower, dir) || (!langUpper.isEmpty() && t->load(langFileUpper, dir)))
            {
                m_pTranslatorYiCAD = t;
                qApp->installTranslator(m_pTranslatorYiCAD);
                t = new QTranslator(nullptr);
            }
        }
        if (!m_pTranslatorPlugIns)
        {
            if (t->load(langPlugInsLower, dir) || (!langUpper.isEmpty() && t->load(langPlugInsUpper, dir)))
            {
                m_pTranslatorPlugIns = t;
                qApp->installTranslator(m_pTranslatorPlugIns);
                t = new QTranslator(nullptr);
            }
        }
        if (!m_pTranslatorQt)
        {
            if (t->load(langQtLower, dir) || (!langUpper.isEmpty() && t->load(langQtUpper, dir)))
            {
                m_pTranslatorQt = t;
                qApp->installTranslator(m_pTranslatorQt);
                t = new QTranslator(nullptr);
            }
        }
        if (m_pTranslatorYiCAD && m_pTranslatorPlugIns && m_pTranslatorQt)
        {
            break;
        }
    }
    delete t;
}

bool AppRuntimeService::loadExtensionTranslation(const QString& name)
{
    if (m_translationLang.isEmpty())
    {
        return false;
    }

    QStringList fileNames;
    const int i0 = m_translationLang.indexOf(QLatin1Char('_'));
    if (i0 >= 2 && m_translationLang.size() - i0 >= 2)
    {
        fileNames << name + QLatin1Char('_') + m_translationLang.left(i0) + QLatin1Char('_')
                         + m_translationLang.mid(i0 + 1).toLower() + QStringLiteral(".qm");
        fileNames << name + QLatin1Char('_') + m_translationLang.left(i0) + QLatin1Char('_')
                         + m_translationLang.mid(i0 + 1).toUpper() + QStringLiteral(".qm");
    }
    else
    {
        fileNames << name + QLatin1Char('_') + m_translationLang + QStringLiteral(".qm");
    }

    for (const QString& dir : directoryList(QStringLiteral("qm")))
    {
        for (const QString& fileName : fileNames)
        {
            auto* translator = new QTranslator(nullptr);
            if (translator->load(fileName, dir))
            {
                qApp->installTranslator(translator);
                m_extensionTranslators.append(translator);
                return true;
            }
            delete translator;
        }
    }
    return false;
}

QString AppRuntimeService::currentFormatType() const
{
    return m_currentFormatType;
}

void AppRuntimeService::setCurrentFormatType(const QString& formatType)
{
    m_currentFormatType = formatType;
}
