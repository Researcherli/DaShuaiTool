#include "main_window.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/module.h"
#include "core/module_registry.h"
#include "core/router.h"
#include "core/settings_store.h"
#include "pages/home_page.h"
#include "pages/settings_page.h"
#include "platform/window_chrome.h"
#include "ui/backdrop.h"
#include "ui/sidebar.h"
#include "ui/title_bar.h"

#include <QApplication>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QScreen>
#include <QSizeGrip>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWindow>

#include <utility>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <windowsx.h>
#endif

namespace dsto {
namespace {
constexpr int kResizeBorder = 8;
constexpr int kMinimumWidth = 920;
constexpr int kMinimumHeight = 600;
constexpr int kDefaultWidth = 1120;
constexpr int kDefaultHeight = 720;
constexpr int kWindowSizeRevision = 1;

QSize baseMinimumSize()
{
    return QSize(kMinimumWidth, kMinimumHeight);
}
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
    setMinimumSize(baseMinimumSize());
    resize(kDefaultWidth, kDefaultHeight);

    setupUi();
    setupRoutes();
    restoreWindowState();

    if (qApp)
        qApp->installEventFilter(this);

    connect(&Theme::instance(), &Theme::changed, this, [this]() {
        if (m_chrome)
            m_chrome->setDarkFrame(Theme::instance().isDark());
        updateTitleFor(m_currentId.isEmpty() ? QStringLiteral("home") : m_currentId);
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

    m_sizeGrip = new QSizeGrip(m_backdrop);
    m_sizeGrip->setFixedSize(14, 14);
    m_sizeGrip->setToolTip(QStringLiteral("拖动调整窗口大小"));
    m_sizeGrip->raise();

    // 标题栏横跨整个窗口，下面是可切换的主体（工作台/模块功能视图/设置）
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
        const QString target = m_lastPage.isEmpty() ? QStringLiteral("home") : m_lastPage;
        navigateToInternal(target, true);
    });
}

void MainWindow::setupRoutes()
{
    m_router = new Router(m_pages, this);

    m_router->registerPage(QStringLiteral("home"), [this](QWidget *parent) -> QWidget * {
        auto *page = new HomePage(parent);
        m_homePage = page;
        connect(page, &HomePage::navigateRequested, this, &MainWindow::navigateTo);
        return page;
    });

    for (Module *module : ModuleRegistry::instance().all()) {
        m_router->registerPage(module->id(), [this, module](QWidget *parent) -> QWidget * {
            return module->createPage(parent);
        });
    }

    connect(m_router, &Router::pageChanged, this, [this](const QString &id) {
        m_currentId = id;
        m_sidebar->setCurrent(id);
        updateTitleFor(id);
    });

    m_sidebar->populate(ModuleRegistry::instance().sidebarModules());
    connect(m_sidebar, &Sidebar::navigateRequested, this, &MainWindow::navigateTo);

    // 恢复到上次停留的工作台页面；工具功能视图不自动打开，启动先回到主页。
    QString lastPage =
        SettingsStore::instance().string(QStringLiteral("window/lastPage"), QStringLiteral("home"));
    if (lastPage != QStringLiteral("settings")) {
        if (ModuleRegistry::instance().find(lastPage) || !m_router->hasPage(lastPage))
            lastPage = QStringLiteral("home");
    }
    navigateToInternal(lastPage, false);
}

void MainWindow::showPage(const QString &id)
{
    navigateToInternal(id, false);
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

    if (ModuleRegistry::instance().find(id)) {
        enterModuleView(id, animated);
        return;
    }

    enterMainPage(id, animated);
}

void MainWindow::enterMainPage(const QString &id, bool animated)
{
    if (!m_router)
        return;
    if (!leaveActiveModule())
        return;

    setMinimumSize(baseMinimumSize());
    m_body->setCurrentWidget(m_mainView);
    m_sidebar->setVisible(true);
    m_titleBar->setBackVisible(false);

    if (m_currentId == id && m_router->currentId() == id) {
        m_sidebar->setCurrent(id);
        updateTitleFor(id);
        return;
    }

    if (!m_router->navigate(id, animated)) {
        if (id != QStringLiteral("home"))
            enterMainPage(QStringLiteral("home"), false);
        return;
    }

    m_currentId = id;
    m_sidebar->setCurrent(id);
    updateTitleFor(id);
}

void MainWindow::enterModuleView(const QString &id, bool animated)
{
    if (!m_router)
        return;
    Module *module = ModuleRegistry::instance().find(id);
    if (!module)
        return;
    if (id != m_currentId && !leaveActiveModule())
        return;

    const bool inMainView = m_body->currentWidget() == m_mainView && m_sidebar->isVisible();
    if (inMainView && !m_currentId.isEmpty() && m_currentId != QStringLiteral("settings")
        && m_currentId != id) {
        m_lastPage = m_currentId;
    } else if (m_lastPage.isEmpty() || ModuleRegistry::instance().find(m_lastPage)) {
        m_lastPage = QStringLiteral("home");
    }

    QSize minimum = module->minimumWindowSize();
    if (minimum.isEmpty())
        minimum = baseMinimumSize();
    minimum.setWidth(qMax(minimum.width(), 760));
    minimum.setHeight(qMax(minimum.height(), 520));
    setMinimumSize(minimum);

    m_body->setCurrentWidget(m_mainView);
    m_sidebar->setVisible(false);
    m_titleBar->setBackVisible(true);

    if (!m_router->navigate(id, animated)) {
        m_sidebar->setVisible(true);
        m_titleBar->setBackVisible(false);
        setMinimumSize(baseMinimumSize());
        return;
    }

    m_currentId = id;
    m_sidebar->setCurrent(id);
    updateTitleFor(id);
    recordRecent(id);
}

void MainWindow::recordRecent(const QString &id)
{
    if (id.isEmpty())
        return;

    QStringList recent = SettingsStore::instance()
                             .string(QStringLiteral("window/recentTools"))
                             .split(QLatin1Char(','), Qt::SkipEmptyParts);
    recent.removeAll(id);
    recent.prepend(id);
    while (recent.size() > 4)
        recent.removeLast();
    SettingsStore::instance().setString(QStringLiteral("window/recentTools"),
                                        recent.join(QLatin1Char(',')));

    if (m_homePage)
        m_homePage->refreshRecent();
}

void MainWindow::showSettings()
{
    if (m_currentId != QStringLiteral("settings") && !leaveActiveModule())
        return;

    if (!m_settingsPage) {
        m_settingsPage = new SettingsPage(m_body);
        m_body->addWidget(m_settingsPage);
    }

    if (m_currentId != QStringLiteral("settings") && !m_currentId.isEmpty()
        && !ModuleRegistry::instance().find(m_currentId)) {
        m_lastPage = m_currentId;
    } else if (m_lastPage.isEmpty() || ModuleRegistry::instance().find(m_lastPage)) {
        m_lastPage = QStringLiteral("home");
    }

    setMinimumSize(baseMinimumSize());
    m_body->setCurrentWidget(m_settingsPage);
    m_sidebar->setCurrent(QStringLiteral("settings"));
    m_titleBar->setBackVisible(true);
    m_currentId = QStringLiteral("settings");
    updateTitleFor(m_currentId);
}

void MainWindow::updateTitleFor(const QString &id)
{
    const Palette &palette = Theme::instance().palette();

    if (id == QStringLiteral("home")) {
        m_titleBar->setTitle(QStringLiteral("工作台"));
        m_titleBar->setSubtitle(QStringLiteral("DaSTo · 一体化辅助工具箱"));
        m_titleBar->clearModuleBadge();
        setWindowTitle(QStringLiteral("DaSTo"));
        setWindowIcon(icons::icon(QStringLiteral("logo"), palette.accent, 64));
        return;
    }

    if (id == QStringLiteral("settings")) {
        m_titleBar->setTitle(QStringLiteral("设置"));
        m_titleBar->setSubtitle(QString());
        m_titleBar->clearModuleBadge();
        setWindowTitle(QStringLiteral("设置 - DaSTo"));
        setWindowIcon(icons::icon(QStringLiteral("logo"), palette.accent, 64));
        return;
    }

    if (Module *module = ModuleRegistry::instance().find(id)) {
        const QColor tint = module->tint().isValid() ? module->tint() : palette.accent;
        m_titleBar->setTitle(module->title());
        QString subtitle;
        if (!module->available())
            subtitle = QStringLiteral("规划中");
        else if (id != QStringLiteral("sbq-daq"))
            subtitle = module->category();
        m_titleBar->setSubtitle(subtitle);
        m_titleBar->setModuleBadge(module->iconName(), tint);
        setWindowTitle(QStringLiteral("%1 - DaSTo").arg(module->title()));
        setWindowIcon(icons::icon(module->iconName(), tint, 64));
        return;
    }

    m_titleBar->setTitle(QStringLiteral("DaSTo"));
    m_titleBar->setSubtitle(QString());
    m_titleBar->clearModuleBadge();
    setWindowTitle(QStringLiteral("DaSTo"));
    setWindowIcon(icons::icon(QStringLiteral("logo"), palette.accent, 64));
}

void MainWindow::restoreWindowState()
{
    const int sizeRevision =
        SettingsStore::instance().integer(QStringLiteral("window/sizeRevision"), 0);
    if (sizeRevision < kWindowSizeRevision) {
        SettingsStore::instance().setInt(QStringLiteral("window/sizeRevision"), kWindowSizeRevision);
        if (QScreen *screen = QGuiApplication::primaryScreen()) {
            const QRect available = screen->availableGeometry();
            QSize target = QSize(kDefaultWidth, kDefaultHeight).boundedTo(available.size());
            const QSize minTarget = minimumSize().boundedTo(available.size());
            target = target.expandedTo(minTarget);
            resize(target);
            move(available.center() - rect().center());
        }
        return;
    }

    const QByteArray geometry = SettingsStore::instance().bytes(QStringLiteral("window/geometry"));
    if (!geometry.isEmpty() && restoreGeometry(geometry)) {
        if (!isMaximized() && !isMinimized()) {
            QScreen *screen = QGuiApplication::screenAt(frameGeometry().center());
            if (!screen)
                screen = QGuiApplication::primaryScreen();
            if (screen) {
                const QRect available = screen->availableGeometry();
                QSize target = size().boundedTo(available.size());
                const QSize minTarget = minimumSize().boundedTo(available.size());
                target = target.expandedTo(minTarget);
                QRect clamped(QPoint(x(), y()), target);
                clamped.moveTo(qBound(available.left(), clamped.left(),
                                      available.left() + available.width() - clamped.width()),
                                qBound(available.top(), clamped.top(),
                                      available.top() + available.height() - clamped.height()));
                setGeometry(clamped);
            }
        }
        return;
    }

    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect available = screen->availableGeometry();
        move(available.center() - rect().center());
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (m_sizeGrip) {
        m_sizeGrip->move(width() - m_sizeGrip->width(), height() - m_sizeGrip->height());
        m_sizeGrip->raise();
    }
}

bool MainWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
{
#ifdef Q_OS_WIN
    if (eventType == "windows_generic_MSG" && message && result
        && !isMaximized() && !isFullScreen()) {
        MSG *msg = static_cast<MSG *>(message);
        if (msg->message == WM_NCHITTEST) {
            POINT pt{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
            RECT rc{};
            if (::ScreenToClient(msg->hwnd, &pt) && ::GetClientRect(msg->hwnd, &rc)) {
                const int border = qMax(6, qRound(8.0 * devicePixelRatioF()));
                const int w = rc.right - rc.left;
                const int h = rc.bottom - rc.top;
                const bool left = pt.x >= 0 && pt.x < border;
                const bool right = pt.x <= w && pt.x >= w - border;
                const bool top = pt.y >= 0 && pt.y < border;
                const bool bottom = pt.y <= h && pt.y >= h - border;
                if (top || bottom || left || right) {
                    if (top && left)
                        *result = HTTOPLEFT;
                    else if (top && right)
                        *result = HTTOPRIGHT;
                    else if (bottom && left)
                        *result = HTBOTTOMLEFT;
                    else if (bottom && right)
                        *result = HTBOTTOMRIGHT;
                    else if (left)
                        *result = HTLEFT;
                    else if (right)
                        *result = HTRIGHT;
                    else if (top)
                        *result = HTTOP;
                    else
                        *result = HTBOTTOM;
                    return true;
                }
            }
        }
    }
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);

    if (!m_chrome) {
        m_chrome = WindowChrome::attach(this);
        if (m_chrome)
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
        if (m_sizeGrip)
            m_sizeGrip->setVisible(!maximized);
        if (m_chrome)
            m_chrome->refresh();
    }
    QMainWindow::changeEvent(event);
}

bool MainWindow::leaveActiveModule()
{
    if (!m_router || !ModuleRegistry::instance().find(m_currentId))
        return true;

    QWidget *page = m_router->page(m_currentId);
    auto *session = dynamic_cast<ModulePageSession *>(page);
    if (!session)
        return true;

    QString reason;
    if (session->releaseForLeave(&reason))
        return true;

    QMessageBox::warning(this, QStringLiteral("暂时不能离开"),
                         reason.isEmpty() ? QStringLiteral("当前页面仍有任务正在进行。") : reason);
    return false;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!leaveActiveModule()) {
        event->ignore();
        return;
    }

    QString savePage = m_currentId;
    if (ModuleRegistry::instance().find(savePage))
        savePage = m_lastPage;
    if (savePage.isEmpty() || ModuleRegistry::instance().find(savePage))
        savePage = QStringLiteral("home");
    SettingsStore::instance().setBytes(QStringLiteral("window/geometry"), saveGeometry());
    SettingsStore::instance().setString(QStringLiteral("window/lastPage"), savePage);
    SettingsStore::instance().sync();
    QMainWindow::closeEvent(event);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
#ifndef Q_OS_WIN
    // 非 Windows 平台的无边框窗口边缘缩放回退
    if (event->type() == QEvent::MouseButtonPress && isVisible() && isActiveWindow()
        && !isMaximized()) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton) {
            QWidget *target = qobject_cast<QWidget *>(watched);
            if (target && target->window() != this)
                return QMainWindow::eventFilter(watched, event);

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
#endif

    return QMainWindow::eventFilter(watched, event);
}

} // namespace dsto
