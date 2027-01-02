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

/// @file Main.cpp
/// @brief YiCAD 应用程序主入口实现文件
/// @details 实现应用程序的启动、初始化和主循环逻辑

#include "Main.h"
#ifdef Q_OS_WIN32
#include "qt_windows.h"
#endif

#include <clocale>

#include <QDebug>
#include <QApplication>
#include <QSplashScreen>
#include <QSettings>
#include <QMessageBox>
#include <QFileInfo>
#include <QSurfaceFormat>
#include <qmainwindow.h>

#include "DmFontList.h"
#include "DmTextStyleTable.h"
#include "DmPatternList.h"
#include "DmSettings.h"
#include "AppRuntimeService.h"
#include "DmTypeRegistry.h"
#include "DmLineTypeTable.h"

#include "ApplicationWindow.h"
#include "BuiltinExtensions.h"
#include "GLRhiDevice.h"
#include "GsDevice.h"

#include "Debug.h"
#include "ScopedTimer.h"

// 取消以下注释来引入VLD探测内存泄漏
//#include "vld.h"

// 启动画面尺寸常量（像素）
const int SPLASH_IMAGE_SIZE = 700;

// 注册表配置键名常量
const char* const REG_KEY_SHOW_SPLASH = "/ShowSplash";
const char* const REG_GROUP_STARTUP = "/Startup";
const char* const REG_GROUP_DEFAULTS = "/Defaults";

/// @brief 创建并运行应用程序主窗体
/// @param [in] argc 命令行参数数量
/// @param [in] argv 命令行参数数组
/// @return 应用程序退出码，成功返回0，失败返回EXIT_FAILURE
int App_Run(int argc, char* argv[])
{
    DEBUG->print(Debug::D_INFORMATIONAL, "YiCAD Start!");

    // Qt 6 默认开启高 DPI 缩放，而绘图画布（GL 视口、拾取容差、线宽、帧缓冲）尚未按
    // devicePixelRatio 计算，系统缩放不是 100% 时画布会错位。这里关闭缩放，界面与画布的
    // 表现与 Qt 5 一致；高 DPI 适配归渲染专项。外部已设置该变量时以外部为准，便于调试。
    if (!qEnvironmentVariableIsSet("QT_ENABLE_HIGHDPI_SCALING"))
    {
        qputenv("QT_ENABLE_HIGHDPI_SCALING", "0");
    }

    // Qt 6 的对话框默认不显示帮助按钮，不再需要 AA_DisableWindowContextHelpButton
    QCoreApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    // 全部 GL 上下文共享缓冲、纹理与程序（RENDER_PLAN.md 第 4.7.3 节），并统一为 4.3 core profile。
    // 两者都要在建 QApplication 之前设置：全局共享上下文随 QApplication 一起按默认格式建立
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QSurfaceFormat::setDefaultFormat(GLRhiDevice::surfaceFormat());
    QApplication app(argc, argv);
    // Qt 6.7 起在 Windows 11 上默认使用 windows11 样式，Ribbon 的面板标题几乎不可见、
    // 下拉框改为深色底。沿用 Qt 5 下的 windowsvista 样式，界面与原来一致。
    QApplication::setStyle(QStringLiteral("windowsvista"));
    QCoreApplication::setOrganizationName("YiCAD");
    QCoreApplication::setOrganizationDomain("YiCAD");
    QCoreApplication::setApplicationName("YiApp");

    // 初始化相对路径和翻译资源等
    QFileInfo prgInfo(QFile::decodeName(argv[0]));
    QString prgDir(prgInfo.absolutePath());
    DMSETTINGS->init(
        app.organizationName(), app.applicationName());  // 初始应用程序设置

    AppRuntimeService::instance().init(app.applicationName(),
                   app.applicationVersion(),
                   XSTR(APPDIR),
                   prgDir);  // 初始化系统路径

    // 设置语言 默认中文
    QString lang = "zh_CN";  // settings.value("Language", "zh_CN").toString();
    QSettings settings;
    settings.endGroup();
    AppRuntimeService::instance().loadTranslation(lang);  // 加载语言包

    // 图形后端（RENDER_PLAN.md 第 5 节 9.3 步）：按设置项（系统设置里改，重启后生效；环境变量 YICAD_GRAPHICS_BACKEND 优先），
    // 自动时先试 Vulkan，建不成退回 OpenGL。设备在这里建好并一直持有到退出，全部画布共用
    GsDevice::setPreferredBackend(GsDevice::savedBackendPreference());
    std::shared_ptr<GsDevice> graphics = GsDevice::acquire();

    // 用 OpenGL 时，驱动给不出 4.3 core 上下文就明确提示后退出；不检查的话画布是黑的（RENDER_PLAN.md P15）
    const GLRhiDevice::Support glSupport = !graphics || graphics->backend() == GsBackend::OpenGL
                                               ? GLRhiDevice::checkSupport() : GLRhiDevice::Support{.ok = true};
    if (!glSupport.ok)
    {
        const QString detail = glSupport.contextCreated
            ? QObject::tr("The graphics driver provides OpenGL %1.%2 (%3) on %4.")
                  .arg(glSupport.majorVersion).arg(glSupport.minorVersion)
                  .arg(glSupport.coreProfile ? QStringLiteral("core profile") : QStringLiteral("compatibility profile"),
                       QString::fromStdString(glSupport.renderer))
            : QObject::tr("No OpenGL context could be created.");
        QMessageBox::critical(nullptr, QObject::tr("YiCAD"),
            QObject::tr("YiCAD requires OpenGL 4.3 (core profile).\n%1\n\nPlease update the graphics driver.")
                .arg(detail));
        return EXIT_FAILURE;
    }

    DMPATTERNLIST->init();            // 初始化填充

    /// 读取注册表是否加载动画以及主题颜色数据
    DMSETTINGS->beginGroup(REG_GROUP_STARTUP);
    bool show_splash = DMSETTINGS->readNumEntry(REG_KEY_SHOW_SPLASH, 1) != 0;
    DMSETTINGS->endGroup();

    // 启动界面
    auto* splash = new QSplashScreen;
    if (show_splash)
    {
        // 显示cad启动图片
        QIcon splashIcon(":/ribbon/startup_image.png");
        QPixmap pixmap = splashIcon.pixmap(QSize(SPLASH_IMAGE_SIZE, SPLASH_IMAGE_SIZE));
        splash->setPixmap(pixmap);
        splash->setAttribute(Qt::WA_DeleteOnClose);
        splash->show();
        // splash->showMessage(QObject::tr("YiCAD is Loading.."), Qt::AlignHCenter | Qt::AlignBottom, Qt::black);
        app.processEvents();
    }

    ApplicationWindow w(&registerBuiltinExtensions);
    app.installEventFilter(&w);
    w.setWindowTitle(QObject::tr("YiCAD"));
    w.setWindowIcon(QIcon(":/ribbon/logo.png"));
    w.show();

    // Vulkan 建不成、退回了 OpenGL：在状态栏说明（第 5 节 9.3 步）
    if (graphics && !graphics->fallbackReason().isEmpty())
    {
        w.showStatusNotice(QObject::tr("Vulkan could not be used (%1). Drawing with OpenGL instead.")
                               .arg(graphics->fallbackReason()), 0);
    }
    // GPU 设备丢失（驱动超时恢复之类）：重建设备（第 4.3.12 节）还没有做，提示保存后重启
    GsDevice::setDeviceLostHandler([&w](const QString& detail)
    {
        w.showStatusNotice(QObject::tr("The graphics device was lost (%1). Drawings can no longer be displayed: "
                                       "save your work and restart YiCAD.").arg(detail), 0);
    });

    if (show_splash)
    {
        splash->finish(&w);
    }
    else
    {
        delete splash;
        splash = nullptr;
    }

    const int exitCode = app.exec();
    GsDevice::setDeviceLostHandler({});
    // 埋点开启（YICAD_PROFILE=1）时退出前汇总一次；输出经 qDebug，在调试器输出窗口里看
    if (yicad::Profiler::isEnabled())
    {
        yicad::Profiler::report();
    }
    DEBUG->print(Debug::D_INFORMATIONAL, "YiCAD End!");
    return exitCode;
}

#ifdef Q_OS_WIN32
#ifndef NDEBUG

/// @brief Windows调试模式下的主函数入口
/// @param [in] argc 命令行参数数量
/// @param [in] argv 命令行参数数组
/// @return 应用程序退出码
int main(int argc, char* argv[])
{
    return App_Run(argc, argv);
}
#else

/// @brief Windows发布模式下的主函数入口（使用WinMain）
/// @param [in] hInstance 当前实例句柄
/// @param [in] hPrevInstance 前一个实例句柄（总是NULL）
/// @param [in] lpCmdLine 命令行参数字符串
/// @param [in] nCmdShow 窗口显示方式
/// @return 应用程序退出码
int APIENTRY WinMain(HINSTANCE, HINSTANCE, LPTSTR, int)
{
    return App_Run(__argc, __argv);
}
#endif
#else

/// @brief 非Windows平台的主函数入口
/// @param [in] argc 命令行参数数量
/// @param [in] argv 命令行参数数组
/// @return 应用程序退出码
int main(int argc, char* argv[])
{
    return App_Run(argc, argv);
}
#endif
