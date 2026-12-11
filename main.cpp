#include "app/app_icon.h"
#include "app/theme.h"
#include "core/module_registry.h"
#include "modules/base_converter_module.h"
#include "modules/system_info_module.h"
#include "ui/main_window.h"

#include <QApplication>
#include <QDir>
#include <QGuiApplication>
#include <QTimer>

#include <memory>

int main(int argc, char *argv[])
{
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("DaSTo"));
    QApplication::setApplicationDisplayName(QStringLiteral("DaSTo"));
    QApplication::setOrganizationName(QStringLiteral("DaSTo"));
    QApplication::setApplicationVersion(QStringLiteral(DSTO_VERSION));

    // 先建立主题（会设置全局样式与默认字体），再构建窗口
    dsto::Theme::instance();
    QApplication::setFont(dsto::uiFont(13));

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

    dsto::MainWindow window;
    window.show();

    // 调试辅助：--page=模块id 直达指定页面
    for (const QString &argument : arguments) {
        const QString prefix = QStringLiteral("--page=");
        if (argument.startsWith(prefix))
            window.showPage(argument.mid(prefix.size()));
    }

    // 调试辅助：--screenshot=路径，渲染完成后截图退出，便于核对界面
    QString screenshotPath;
    for (const QString &argument : arguments) {
        const QString prefix = QStringLiteral("--screenshot=");
        if (argument.startsWith(prefix))
            screenshotPath = argument.mid(prefix.size());
    }
    if (!screenshotPath.isEmpty()) {
        QTimer::singleShot(2600, &window, [&window, screenshotPath]() {
            window.grab().save(screenshotPath);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
