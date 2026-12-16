#include "main_window.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/module.h"
#include "core/module_registry.h"
#include "core/router.h"
#include "core/settings_store.h"
#include "pages/home_page.h"
#include "pages/markdown_page.h"
#include "pages/placeholder_page.h"
#include "pages/settings_page.h"
#include "platform/window_chrome.h"
#include "ui/backdrop.h"
#include "ui/sidebar.h"
#include "ui/title_bar.h"

#include <QApplication>
#include <QTimer>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QScreen>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWindow>

namespace dsto {
namespace {
constexpr int kResizeBorder = 6;
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("DaSTo"));
    setWindowIcon(icons::icon(QStringLiteral("logo"), Theme::instance().palette().accent, 64));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    // 透明窗口 + 自绘圆角：DWM 的圆角只对系统边框窗口生效
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setMinimumSize(1000, 640);
    resize(1280, 812);

    setupUi();
    setupRoutes();
    restoreWindowState();

    if (qApp)
        qApp->installEventFilter(this);

    connect(&Theme::instance(), &Theme::changed, this, [this]() {
        if (m_chrome)
            m_chrome->setDarkFrame(Theme::instance().isDark());
        setWindowIcon(icons::icon(QStringLiteral("logo"), Theme::instance().palette().accent, 64));
    });

    // 主界面稳定后空闲预热各页面：串口页构建较重（含串口枚举），预热后首次切换不卡
    QTimer::singleShot(900, this, [this]() {
        if (!m_router)
            return;
        m_router->preload(QStringLiteral("serial"));
        m_router->preload(QStringLiteral("base-converter"));
        m_router->preload(QStringLiteral("system-info"));
    });
}

MainWindow::~MainWindow()
{
    if (qApp)
        qApp->removeEventFilter(this);
}

void MainWindow::setupUi()
{
    m_backdrop = new Backdrop(this);
    setCentralWidget(m_backdrop);

    // 标题栏横跨整个窗口，下面是可切换的主体（主界面 / 设置）
    auto *rootLayout = new QVBoxLayout(m_backdrop);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_titleBar = new TitleBar(m_backdrop);
    rootLayout->addWidget(m_titleBar);

    m_body = new QStackedWidget(m_backdrop);
    rootLayout->addWidget(m_body, 1);

    // 主界面：侧边栏 + 页面区
    m_mainView = new QWidget(m_body);
    auto *mainLayout = new QHBoxLayout(m_mainView);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    m_sidebar = new Sidebar(m_mainView);
    mainLayout->addWidget(m_sidebar);

    m_pages = new QStackedWidget(m_mainView);
    mainLayout->addWidget(m_pages, 1);

    m_body->addWidget(m_mainView);

    connect(m_titleBar, &TitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_titleBar, &TitleBar::maximizeRequested, this, [this]() {
        if (isMaximized())
            showNormal();
        else
            showMaximized();
    });
    connect(m_titleBar, &TitleBar::closeRequested, this, &QWidget::close);
    connect(m_titleBar, &TitleBar::backRequested, this, [this]() {
        // Markdown / 串口助手 / 充电协议是独立子界面，返回直接回主界面
        if (m_currentId == QStringLiteral("markdown") || m_currentId == QStringLiteral("serial")
            || m_currentId == QStringLiteral("charge-protocol")) {
            navigateToInternal(QStringLiteral("home"), true);
            return;
        }
        const QString target = m_lastPage.isEmpty() ? QStringLiteral("home") : m_lastPage;
        navigateToInternal(target, true);
    });
}

void MainWindow::setupRoutes()
{
    m_router = new Router(m_pages, this);

    m_router->registerPage(QStringLiteral("home"), [this](QWidget *parent) -> QWidget * {
        auto *page = new HomePage(parent);
        connect(page, &HomePage::navigateRequested, this, &MainWindow::navigateTo);
        return page;
    });

    for (Module *module : ModuleRegistry::instance().all()) {
        const QString id = module->id();
        m_router->registerPage(id, [this, module, id](QWidget *parent) -> QWidget * {
            QWidget *page = module->createPage(parent);
            if (!page) {
                auto *placeholder = new PlaceholderPage(module, parent);
                connect(placeholder, &PlaceholderPage::backRequested, this,
                        [this]() { navigateTo(QStringLiteral("home")); });
                page = placeholder;
            }
            Q_UNUSED(id)
            return page;
        });
    }

    connect(m_router, &Router::pageChanged, this, [this](const QString &id) {
        m_currentId = id;
        m_sidebar->setCurrent(id);
        updateTitleFor(id);
    });

    m_sidebar->populate(ModuleRegistry::instance().sidebarModules());
    connect(m_sidebar, &Sidebar::navigateRequested, this, &MainWindow::navigateTo);

    // 恢复到上次停留的页面，首次启动回到主页。
    // 首屏不走淡入动画：动画在窗口 show 之前启动会让页面停留在透明状态
    const QString lastPage =
        SettingsStore::instance().string(QStringLiteral("window/lastPage"), QStringLiteral("home"));
    if (lastPage == QStringLiteral("settings")) {
        navigateToInternal(QStringLiteral("settings"), false);
    } else {
        const QString target = m_router->hasPage(lastPage) ? lastPage : QStringLiteral("home");
        navigateToInternal(target, false);
    }
}

void MainWindow::showPage(const QString &id)
{
    navigateTo(id);
}

void MainWindow::openMarkdownPath(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists())
        return;

    navigateTo(QStringLiteral("markdown"));

    auto *page = m_pages ? m_pages->findChild<MarkdownPage *>() : nullptr;
    if (!page)
        return;

    if (info.isDir())
        page->openFolder(info.absoluteFilePath());
    else
        page->openFile(info.absoluteFilePath());
}

void MainWindow::navigateTo(const QString &id)
{
    navigateToInternal(id, true);
}

void MainWindow::navigateToInternal(const QString &id, bool animated)
{
    if (id == QStringLiteral("settings")) {
        showSettings();
        return;
    }

    if (!m_router)
        return;

    m_body->setCurrentWidget(m_mainView);

    // Markdown / 串口助手 / 充电协议使用独立子界面：隐藏全局侧边栏，让内容占满窗口
    const bool subPage = (id == QStringLiteral("markdown") || id == QStringLiteral("serial")
                          || id == QStringLiteral("charge-protocol"));
    if (m_sidebar)
        m_sidebar->setVisible(!subPage);
    m_titleBar->setBackVisible(subPage);

    if (m_currentId == id && m_router->currentId() == id)
        return;

    m_router->navigate(id, animated);
}

void MainWindow::showSettings()
{
    if (!m_settingsPage) {
        m_settingsPage = new SettingsPage(m_body);
        m_body->addWidget(m_settingsPage);
    }

    if (m_currentId != QStringLiteral("settings") && !m_currentId.isEmpty())
        m_lastPage = m_currentId;

    m_body->setCurrentWidget(m_settingsPage);
    m_sidebar->setCurrent(QStringLiteral("settings"));
    m_titleBar->setTitle(QStringLiteral("设置"));
    m_titleBar->setSubtitle(QString());
    m_titleBar->setBackVisible(true);
    m_currentId = QStringLiteral("settings");
}

void MainWindow::updateTitleFor(const QString &id)
{
    if (id == QStringLiteral("home")) {
        m_titleBar->setTitle(QStringLiteral("主页"));
        m_titleBar->setSubtitle(QString());
        return;
    }

    if (id == QStringLiteral("settings")) {
        m_titleBar->setTitle(QStringLiteral("设置"));
        m_titleBar->setSubtitle(QString());
        return;
    }

    if (Module *module = ModuleRegistry::instance().find(id)) {
        m_titleBar->setTitle(module->title());
        m_titleBar->setSubtitle(module->available() ? QString() : QStringLiteral("规划中"));
        return;
    }

    m_titleBar->setTitle(QStringLiteral("DaSTo"));
}

void MainWindow::restoreWindowState()
{
    const QByteArray geometry = SettingsStore::instance().bytes(QStringLiteral("window/geometry"));
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
        return;
    }

    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect available = screen->availableGeometry();
        move(available.center() - rect().center());
    }
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);


    if (!m_chrome) {
        m_chrome = WindowChrome::attach(this);
        m_chrome->setDarkFrame(Theme::instance().isDark());
    }
}

void MainWindow::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::WindowStateChange) {
        const bool maximized = isMaximized();
        m_titleBar->setMaximized(maximized);
        if (m_backdrop)
            m_backdrop->setRounded(!maximized);
        if (m_chrome)
            m_chrome->refresh();
    }
    QMainWindow::changeEvent(event);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    SettingsStore::instance().setBytes(QStringLiteral("window/geometry"), saveGeometry());
    SettingsStore::instance().setString(QStringLiteral("window/lastPage"), m_currentId);
    SettingsStore::instance().sync();
    QMainWindow::closeEvent(event);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // 无边框窗口的边缘缩放：在事件到达目标控件之前拦截左键按下
    if (event->type() == QEvent::MouseButtonPress && isVisible() && isActiveWindow()
        && !isMaximized()) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton) {
            const QPoint position = mapFromGlobal(mouse->globalPosition().toPoint());
            if (rect().contains(position)) {
                Qt::Edges edges;
                if (position.x() <= kResizeBorder)
                    edges |= Qt::LeftEdge;
                if (position.x() >= width() - kResizeBorder)
                    edges |= Qt::RightEdge;
                if (position.y() <= kResizeBorder)
                    edges |= Qt::TopEdge;
                if (position.y() >= height() - kResizeBorder)
                    edges |= Qt::BottomEdge;

                if (edges) {
                    if (QWindow *handle = windowHandle()) {
                        handle->startSystemResize(edges);
                        return true;
                    }
                }
            }
        }
    }

    return QMainWindow::eventFilter(watched, event);
}

} // namespace dsto
