/// @file yicad_test_main.cpp
/// @brief 全部测试二进制共用的入口
///
/// YiCAD 的类型系统（MetaType 的 TYPESYSTEM 注册）是在
/// DmTypeRegistry::initialize 里建立的，持久化的读回依赖它；DmSettings 又依赖
/// QCoreApplication 的组织名与应用名。测试因此不能直接用
/// GTest::gtest_main，而要先把这条最小启动链跑一遍。
///
/// 这里刻意只做 App_Run 里与数据模型有关的那几步，不建主窗口、不加载
/// 翻译、不读填充图案——测试不应依赖界面资源是否就位。

#include <gtest/gtest.h>

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>
#include <QSurfaceFormat>

#include "DmFontManager.h"
#include "DmResourceLocator.h"
#include "DmSettings.h"
#include "DmTypeRegistry.h"
#include "ScopedTimer.h"
#include "YiCadLog.h"

#ifdef YICAD_TEST_HAS_APP_RUNTIME
#include "AppRuntimeService.h"
#endif

namespace
{
/// @brief 组织名与应用名。与产品使用的键分开，避免测试写脏开发机的注册表。
const char* const kOrganization = "YiCAD";
const char* const kApplication = "YiAppTest";

#ifndef YICAD_TEST_HAS_APP_RUNTIME
/// @brief 仅链接 YiCadModel 的单元测试所用的轻量资源定位器（零 DirectWrite / GUI 依赖）
class ModelTestResourceLocator final : public IDmResourceLocator
{
public:
    explicit ModelTestResourceLocator(QString appDir)
        : m_appDir(std::move(appDir))
    {
    }

    QStringList fontFiles() override
    {
        QStringList out;
        QStringList dirs;
        dirs.append(m_appDir + QStringLiteral("/resources/fonts"));
        DMSETTINGS->beginGroup(QStringLiteral("/Paths"));
        dirs += DMSETTINGS->readEntry(QStringLiteral("/Fonts"), QString()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
        DMSETTINGS->endGroup();
        dirs += QStandardPaths::standardLocations(QStandardPaths::FontsLocation);

        for (const QString& dirPath : dirs)
        {
            collectRecursive(dirPath, {QStringLiteral("*.shx"), QStringLiteral("*.ttf"), QStringLiteral("*.ttc")}, out);
        }
        return out;
    }

    QStringList patternFiles() override
    {
        QStringList out;
        QStringList dirs;
        dirs.append(m_appDir + QStringLiteral("/resources/patterns"));
        DMSETTINGS->beginGroup(QStringLiteral("/Paths"));
        dirs += DMSETTINGS->readEntry(QStringLiteral("/Patterns"), QString()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
        DMSETTINGS->endGroup();

        for (const QString& dirPath : dirs)
        {
            collectRecursive(dirPath, {QStringLiteral("*.pat")}, out);
        }
        return out;
    }

private:
    static void collectRecursive(const QString& dirPath, const QStringList& nameFilters, QStringList& out)
    {
        const QDir dir(dirPath);
        if (!dir.exists() || !dir.isReadable())
        {
            return;
        }
        for (const QString& file : dir.entryList(nameFilters, QDir::Files))
        {
            out.append(dir.absoluteFilePath(file));
        }
        for (const QString& sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        {
            collectRecursive(dir.absoluteFilePath(sub), nameFilters, out);
        }
    }

    QString m_appDir;
};
#endif
}  // namespace

int main(int argc, char* argv[])
{
    // 用 QApplication 而非 QCoreApplication：内核里有依赖 QWidget/QPixmap
    // 的代码路径（DmImage、预览控件），构造 QCoreApplication 时
    // 一旦被触达就会断言失败。
    //
    // 这意味着测试需要一个可用的窗口站。GitHub Actions 的 windows 运行器
    // 满足这个条件。不要改用 QT_QPA_PLATFORM=offscreen——windeployqt 只
    // 部署了 platforms/qwindows.dll，没有 qoffscreen.dll。
    //
    // 与 Main.cpp 相同：全部 GL 上下文在一个共享组里、都是 4.3 core（RENDER_PLAN.md 第 4.7.3 节），
    // 都要在建 QApplication 之前设置；画布的图形系统建 RHI 设备时要用全局共享上下文。格式同
    // GLRhiDevice::surfaceFormat()，这里不包含它（test_math 等只链接 Model）；test_render 的 MesaLoader
    // 在 main 之前已经设过（另带调试上下文），不覆盖
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    if (QSurfaceFormat::defaultFormat().majorVersion() < 4)
    {
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(4, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        format.setOption(QSurfaceFormat::DeprecatedFunctions);
        QSurfaceFormat::setDefaultFormat(format);
    }
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(kOrganization);
    QCoreApplication::setOrganizationDomain(kOrganization);
    QCoreApplication::setApplicationName(kApplication);

    const QFileInfo prgInfo(QFile::decodeName(argv[0]));
    const QString prgDir = prgInfo.absolutePath();

    DMSETTINGS->init(QCoreApplication::organizationName(),
                     QCoreApplication::applicationName());

    yicad::configureLoggingFromEnvironment();
    yicad::Profiler::configureFromEnvironment();

    // 注册全部实体类型与原生 YCD2 格式；持久化读回时按类型名查表构造，缺了这一步
    // OcdBinaryFiler 会找不到类型。
    DmTypeRegistry::initialize();
    DmTypeRegistry::registerNativeFilters();

#ifdef YICAD_TEST_HAS_APP_RUNTIME
    AppRuntimeService::instance().init(QCoreApplication::applicationName(),
                                       QCoreApplication::applicationVersion(),
                                       QStringLiteral("YiCAD"),
                                       prgDir);
#else
    ModelTestResourceLocator modelLocator(prgDir);
    DmResourceLocator::setProvider(&modelLocator);
#endif

    ::testing::InitGoogleTest(&argc, argv);
    const int exitCode = RUN_ALL_TESTS();

#ifdef YICAD_TEST_HAS_APP_RUNTIME
    AppRuntimeService::instance().shutdown();
#else
    DmFontManager::instance().shutdown();
    DmResourceLocator::setProvider(nullptr);
#endif
    return exitCode;
}
