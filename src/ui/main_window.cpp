#include "main_window.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/module.h"
#include "core/module_registry.h"
#include "core/router.h"
#include "core/settings_store.h"
#include "pages/home_page.h"
#include "pages/placeholder_page.h"
#include "pages/settings_page.h"
#include "platform/window_chrome.h"
#include "ui/backdrop.h"
#include "ui/sidebar.h"
#include "ui/title_bar.h"

#include <QApplication>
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

    auto *rootLayout = new QHBoxLayout(m_backdrop);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_sidebar = new Sidebar(m_backdrop);
    rootLayout->addWidget(m_sidebar);

    auto *mainColumn = new QVBoxLayout;
    mainColumn->setContentsMargins(0, 0, 0, 0);
    mainColumn->setSpacing(0);

    m_titleBar = new TitleBar(m_backdrop);
    mainColumn->addWidget(m_titleBar);

    m_pages = new QStackedWidget(m_backdrop);
    m_pages->setContentsMargins(0, 0, 0, 0);
    mainColumn->addWidget(m_pages, 1);

    rootLayout->addLayout(mainColumn, 1);

    connect(m_titleBar, &TitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_titleBar, &TitleBar::maximizeRequested, this, [this]() {
        if (isMaximized())
            showNormal();
        else
            showMaximized();
    });
    connect(m_titleBar, &TitleBar::closeRequested, this, &QWidget::close);
}

void MainWindow::setupRoutes()
{
    m_router = new Router(m_pages, this);

    m_router->registerPage(QStringLiteral("home"), [this](QWidget *parent) -> QWidget * {
        auto *page = new HomePage(parent);
        connect(page, &HomePage::navigateRequested, this, &MainWindow::navigateTo);
        return page;
    });

    m_router->registerPage(QStringLiteral("settings"), [](QWidget *parent) -> QWidget * {
        return new SettingsPage(parent);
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

    // 恢复到上次停留的页面，首次启动回到主页
    const QString lastPage =
        SettingsStore::instance().string(QStringLiteral("window/lastPage"), QStringLiteral("home"));
    navigateTo(m_router->hasPage(lastPage) ? lastPage : QStringLiteral("home"));
}

void MainWindow::showPage(const QString &id)
{
    navigateTo(id);
}

void MainWindow::navigateTo(const QString &id)
{
    if (!m_router)
        return;

    if (m_currentId == id && m_router->currentId() == id)
        return;

    m_router->navigate(id);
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
