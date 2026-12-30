#pragma once

#include <QByteArray>
#include <QMainWindow>

class QSizeGrip;
class QStackedWidget;

namespace dsto {

class Backdrop;
class HomePage;
class Router;
class SettingsPage;
class Sidebar;
class TitleBar;
class WindowChrome;

/// 应用外壳：背景、侧边栏、标题栏、主页/设置页，以及主窗口内的模块功能视图。
/// 外壳本身不含业务逻辑，功能接入全部通过 Module 契约完成。
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    /// 打开指定页面或模块功能视图（id 为 home / settings / 已注册模块 id）
    void showPage(const QString &id);

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;

private:
    void setupUi();
    void setupRoutes();
    void navigateTo(const QString &id);
    void navigateToInternal(const QString &id, bool animated);
    void enterMainPage(const QString &id, bool animated);
    void enterModuleView(const QString &id, bool animated);
    bool leaveActiveModule();
    void showSettings();
    void updateTitleFor(const QString &id);
    void restoreWindowState();
    void recordRecent(const QString &id);

    Backdrop *m_backdrop = nullptr;
    TitleBar *m_titleBar = nullptr;
    QStackedWidget *m_body = nullptr;
    QWidget *m_mainView = nullptr;
    Sidebar *m_sidebar = nullptr;
    QStackedWidget *m_pages = nullptr;
    HomePage *m_homePage = nullptr;
    SettingsPage *m_settingsPage = nullptr;
    Router *m_router = nullptr;
    WindowChrome *m_chrome = nullptr;
    QSizeGrip *m_sizeGrip = nullptr;
    QString m_currentId;
    QString m_lastPage;
};

} // namespace dsto
