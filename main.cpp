#include "app/app_icon.h"
#include "app/icons.h"
#include "app/theme.h"
#include "core/module_registry.h"
#include "modules/base_converter_module.h"
#include "modules/charge_protocol_module.h"
#include "modules/device_upgrade_module.h"
#include "modules/markdown_module.h"
#include "modules/serial_module.h"
#include "modules/system_info_module.h"
#include "ui/main_window.h"
#include "ui/splash.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QGuiApplication>
#include <QTimer>

#include <memory>

int main(int argc, char *argv[])
{
    QElapsedTimer startupTimer;
    startupTimer.start();

    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("DaSTo"));
    QApplication::setApplicationDisplayName(QStringLiteral("DaSTo"));
    QApplication::setOrganizationName(QStringLiteral("DaSTo"));
    QApplication::setApplicationVersion(QStringLiteral(DSTO_VERSION));

    const qint64 appReadyMs = startupTimer.elapsed();

    // 先亮出启动画面：字体系统初始化要 2-3 秒，不能让用户对着空屏等
    dsto::Splash splash;
    splash.show();
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

    // 先建立主题（会设置全局样式与默认字体），再构建窗口
    dsto::Theme::instance();
    QApplication::setFont(dsto::uiFont(13));
    const qint64 themeReadyMs = startupTimer.elapsed();

    // 可选启动参数：--theme=system|light|dark，便于快捷方式固定外观
    const QStringList arguments = QCoreApplication::arguments();
    for (const QString &argument : arguments) {
        const QString prefix = QStringLiteral("--theme=");
        if (!argument.startsWith(prefix))
            continue;

        const QString value = argument.mid(prefix.size()).toLower();
        if (value == QStringLiteral("light"))
            dsto::Theme::instance().setMode(dsto::Theme::Mode::Light);
        else if (value == QStringLiteral("dark"))
            dsto::Theme::instance().setMode(dsto::Theme::Mode::Dark);
        else if (value == QStringLiteral("system"))
            dsto::Theme::instance().setMode(dsto::Theme::Mode::System);
    }

    // 注册功能模块：新增工具只需在这里加一行
    dsto::ModuleRegistry::instance().add(std::make_unique<dsto::SystemInfoModule>());
    dsto::ModuleRegistry::instance().add(std::make_unique<dsto::BaseConverterModule>());
    dsto::ModuleRegistry::instance().add(std::make_unique<dsto::MarkdownModule>());
    dsto::ModuleRegistry::instance().add(std::make_unique<dsto::SerialModule>());
    dsto::ModuleRegistry::instance().add(std::make_unique<dsto::ChargeProtocolModule>());
    dsto::ModuleRegistry::instance().add(std::make_unique<dsto::DeviceUpgradeModule>());

    // 构建期工具：--export-icon=目录，导出各尺寸图标 PNG
    for (const QString &argument : arguments) {
        const QString prefix = QStringLiteral("--export-icon=");
        if (!argument.startsWith(prefix))
            continue;
        const QString targetDir = argument.mid(prefix.size());
        QDir().mkpath(targetDir);
        for (int size : {16, 32, 48, 64, 128, 256, 512, 1024}) {
            dsto::renderAppIcon(size).save(
                QDir(targetDir).filePath(QStringLiteral("icon-%1.png").arg(size)));
        }
        return 0;
    }

    const qint64 beforeConstruct = startupTimer.elapsed();
    dsto::MainWindow window;
    const qint64 afterConstruct = startupTimer.elapsed();
    window.show();
    splash.close();
    const qint64 afterShow = startupTimer.elapsed();

    // 调试：--profile 把启动各阶段耗时写入临时文件后退出
    if (arguments.contains(QStringLiteral("--profile"))) {
        QFile log(QCoreApplication::applicationDirPath() + QStringLiteral("/startup.txt"));
        if (log.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream stream(&log);
            stream << "app=" << appReadyMs << " theme=" << (themeReadyMs - appReadyMs)
                   << " construct=" << (afterConstruct - beforeConstruct)
                   << " show=" << (afterShow - afterConstruct)
                   << " total=" << startupTimer.elapsed() << "\n";
        }
        return 0;
    }

    // 文件关联 / 命令行：DaSTo.exe <文件或文件夹>，启动后直接进入 Markdown
    for (int i = 1; i < arguments.size(); ++i) {
        const QString argument = arguments.at(i);
        if (argument.startsWith(QStringLiteral("--")))
            continue;

        const QFileInfo info(argument);
        if (!info.exists())
            continue;

        const QString suffix = info.suffix().toLower();
        if (info.isDir() || suffix == QStringLiteral("md")
            || suffix == QStringLiteral("markdown")) {
            window.openMarkdownPath(info.absoluteFilePath());
            break;
        }
    }

    // 调试辅助：--page=模块id 直达指定页面
    for (const QString &argument : arguments) {
        const QString prefix = QStringLiteral("--page=");
        if (argument.startsWith(prefix))
            window.showPage(argument.mid(prefix.size()));
    }

    // 调试辅助：--screenshot=路径，渲染完成后截取主窗口并退出，便于核对界面
    QString screenshotPath;
    for (const QString &argument : arguments) {
        if (argument.startsWith(QStringLiteral("--screenshot=")))
            screenshotPath = argument.mid(13);
    }
    if (!screenshotPath.isEmpty()) {
        QTimer::singleShot(2600, &window, [&window, screenshotPath]() {
            window.grab().save(screenshotPath);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
