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
#include <QCloseEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QScreen>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWindow>

#include <utility>

namespace dsto {
namespace {
constexpr int kResizeBorder = 6;
constexpr int kDefaultWidth = 1000;
constexpr int kDefaultHeight = 640;

QSize baseMinimumSize()
{
    return QSize(kDefaultWidth, kDefaultHeight);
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
    resize(1280, 812);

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
        if (m_currentId == QStringLiteral("markdown") && m_router) {
            if (auto *page = qobject_cast<MarkdownPage *>(m_router->currentPage());
                page && !page->maybeSave()) {
                return;
            }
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
        m_homePage = page;
        connect(page, &HomePage::navigateRequested, this, &MainWindow::navigateTo);
        return page;
    });

    for (Module *module : ModuleRegistry::instance().all()) {
        m_router->registerPage(module->id(), [this, module](QWidget *parent) -> QWidget * {
            QWidget *page = module->createPage(parent);
            if (!page) {
                auto *placeholder = new PlaceholderPage(module, parent);
                connect(placeholder, &PlaceholderPage::backRequested, this,
                        [this]() { navigateToInternal(QStringLiteral("home"), true); });
                page = placeholder;
            }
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

void MainWindow::openMarkdownPath(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists())
        return;

    navigateToInternal(QStringLiteral("markdown"), false);
    auto *page = qobject_cast<MarkdownPage *>(m_router ? m_router->currentPage() : nullptr);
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

    const bool inMainView = m_body->currentWidget() == m_mainView && m_sidebar->isVisible();
    if (inMainView && !m_currentId.isEmpty() && m_currentId != QStringLiteral("settings")
        && m_currentId != id) {
        m_lastPage = m_currentId;
    } else if (m_lastPage.isEmpty() || ModuleRegistry::instance().find(m_lastPage)) {
        m_lastPage = QStringLiteral("home");
    }

    QSize minimum = baseMinimumSize();
    const QSize moduleMinimum = module->minimumWindowSize();
    minimum.setWidth(qMax(minimum.width(), moduleMinimum.width()));
    minimum.setHeight(qMax(minimum.height(), moduleMinimum.height()));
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
        m_titleBar->setSubtitle(module->available() ? module->category()
                                                    : QStringLiteral("规划中"));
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
        if (m_chrome)
            m_chrome->refresh();
    }
    QMainWindow::changeEvent(event);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_currentId == QStringLiteral("markdown") && m_router) {
        if (auto *page = qobject_cast<MarkdownPage *>(m_router->currentPage());
            page && !page->maybeSave()) {
            event->ignore();
            return;
        }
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
    // 无边框窗口的边缘缩放：在事件到达目标控件之前拦截左键按下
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

    return QMainWindow::eventFilter(watched, event);
}

} // namespace dsto
