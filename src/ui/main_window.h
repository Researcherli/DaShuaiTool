#pragma once

#include <QMainWindow>

class QStackedWidget;

namespace dsto {

class Backdrop;
class Router;
class SettingsPage;
class Sidebar;
class TitleBar;
class WindowChrome;

/// 应用外壳：把背景、侧边栏、标题栏、路由拼装成一个完整窗口。
/// 外壳本身不含任何业务逻辑，功能接入全部通过 Module 契约完成。
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    /// 切换到指定页面（id 为 home 或任一已注册模块）
    void showPage(const QString &id);

    /// 打开外部 Markdown 文件或文件夹（文件关联 / 命令行）
    void openMarkdownPath(const QString &path);

protected:
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setupUi();
    void setupRoutes();
    void navigateTo(const QString &id);
    void navigateToInternal(const QString &id, bool animated);
    void showSettings();
    void updateTitleFor(const QString &id);
    void restoreWindowState();

    Backdrop *m_backdrop = nullptr;
    TitleBar *m_titleBar = nullptr;
    QStackedWidget *m_body = nullptr;
    QWidget *m_mainView = nullptr;
    Sidebar *m_sidebar = nullptr;
    QStackedWidget *m_pages = nullptr;
    SettingsPage *m_settingsPage = nullptr;
    Router *m_router = nullptr;
    WindowChrome *m_chrome = nullptr;
    QString m_currentId;
    QString m_lastPage;
};

} // namespace dsto
