#include "webview.h"

#include "app/theme.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QPainter>
#include <QResizeEvent>
#include <QShowEvent>
#include <QStandardPaths>
#include <QTimer>

#include <windows.h>
#include <wrl.h>

#include "WebView2.h"

namespace dsto {

using Microsoft::WRL::Callback;

namespace {

void logWebView(const QString &line)
{
    qWarning("[webview] %s", qPrintable(line));
    QFile file(QDir::temp().filePath(QStringLiteral("DaSTo-webview.log")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        file.write(line.toUtf8() + '\n');
}

QString hrText(HRESULT hr)
{
    return QStringLiteral("0x%1").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
}

/// Chromium 以独占方式持有 lockfile，能独占打开说明没有活跃进程
bool profileLocked(const QString &dir)
{
    const QString path = QDir(dir).filePath(QStringLiteral("lockfile"));
    const HANDLE handle = ::CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()),
                                        GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return ::GetLastError() != ERROR_FILE_NOT_FOUND;
    ::CloseHandle(handle);
    return false;
}

QString sessionDataDir(const QString &baseDir)
{
    return QDir(baseDir).filePath(
        QStringLiteral("session-%1").arg(QCoreApplication::applicationPid()));
}

} // namespace

WebView::WebView(QWidget *parent)
    : QWidget(parent)
{
    // 需要独立的原生窗口给 WebView2 当父窗口。
    // 顺序很重要：先关掉“顺带把祖先也原生化”，否则 Backdrop / 页面栈全部变成
    // 独立 HWND，Qt 的裁剪与合成都会和原生子窗口错位。
    setAttribute(Qt::WA_DontCreateNativeAncestors);
    setAttribute(Qt::WA_NativeWindow);
    setFocusPolicy(Qt::StrongFocus);
    setAutoFillBackground(false);
}

WebView::~WebView()
{
    if (m_controller) {
        m_controller->Close();
        m_controller->Release();
        m_controller = nullptr;
    }
    if (m_webview) {
        m_webview->Release();
        m_webview = nullptr;
    }
    if (m_environment) {
        m_environment->Release();
        m_environment = nullptr;
    }

    // 本次会话的独立数据目录顺手清掉；浏览器进程未退干净时删除会失败，留给下次启动清理
    if (QFileInfo(m_userDataDir).fileName().startsWith(QStringLiteral("session-")))
        QDir(m_userDataDir).removeRecursively();
}

void WebView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);

    if (m_ready) {
        // 首次显示时布局尺寸才稳定，重新贴一次位置，避免子窗口停在 0 尺寸
        updateBounds();
        if (m_controller)
            m_controller->put_IsVisible(TRUE);
        return;
    }

    if (!m_initializing)
        initialize();
}

void WebView::hideEvent(QHideEvent *event)
{
    // 原生子窗口不会跟着 Qt 控件一起淡出，这里显式把 WebView2 内容隐藏掉，
    // 否则切到别的页面时会短暂露出上一帧的 Chromium 画面。
    if (m_controller)
        m_controller->put_IsVisible(FALSE);
    if (m_webview) {
        RECT empty{};
        if (m_controller)
            m_controller->put_Bounds(empty);
    }
    QWidget::hideEvent(event);
}

void WebView::initialize()
{
    m_initializing = true;

    // 用户数据放在应用数据目录，避免污染程序安装目录
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dataDir.isEmpty())
        dataDir = QDir::tempPath();
    dataDir = QDir(dataDir).filePath(QStringLiteral("WebView2"));
    QDir().mkpath(dataDir);

    // WebView2 会在传入的目录下再建 EBWebView 作为真正的 Profile。
    // 上一次异常退出可能留下 msedgewebview2 进程占着它，复用同一目录
    // 会让新浏览器进程创建 ProcessSingleton 失败（controller 报 ERROR_BUSY）。
    QString userDataDir = dataDir;
    if (profileLocked(QDir(dataDir).filePath(QStringLiteral("EBWebView")))) {
        userDataDir = sessionDataDir(dataDir);
        logWebView(QStringLiteral("profile locked, using %1").arg(userDataDir));
    }
    QDir().mkpath(userDataDir);
    m_userDataDir = userDataDir;

    // 清理历史会话目录；仍被浏览器进程占用的删除会失败，直接跳过
    const QFileInfoList staleDirs = QDir(dataDir).entryInfoList(
        QStringList{QStringLiteral("session-*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &info : staleDirs) {
        if (info.absoluteFilePath() != userDataDir)
            QDir(info.absoluteFilePath()).removeRecursively();
    }

    const std::wstring userData = userDataDir.toStdWString();

    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, userData.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT result, ICoreWebView2Environment *environment) -> HRESULT {
                if (FAILED(result) || !environment) {
                    logWebView(QStringLiteral("CreateEnvironment FAILED hr=%1").arg(hrText(result)));
                    return result;
                }
                m_environment = environment;
                m_environment->AddRef();

                m_environment->CreateCoreWebView2Controller(
                    reinterpret_cast<HWND>(winId()),
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [this](HRESULT controllerResult,
                               ICoreWebView2Controller *controller) -> HRESULT {
                            if (FAILED(controllerResult) || !controller) {
                                logWebView(QStringLiteral("CreateController FAILED hr=%1")
                                               .arg(hrText(controllerResult)));
                                return controllerResult;
                            }

                            m_controller = controller;
                            m_controller->AddRef();
                            m_controller->get_CoreWebView2(&m_webview);

                            if (m_webview) {
                                // 关闭默认的右键菜单与状态栏，让预览更像文档
                                if (ICoreWebView2Settings *settings = nullptr;
                                    SUCCEEDED(m_webview->get_Settings(&settings))
                                    && settings) {
                                    settings->put_AreDefaultContextMenusEnabled(FALSE);
                                    settings->put_IsStatusBarEnabled(FALSE);
                                    settings->Release();
                                }
                            }

                            m_ready = true;
                            m_initializing = false;
                            updateBounds();
                            m_controller->put_IsVisible(TRUE);
                            QTimer::singleShot(0, this, [this]() {
                                if (m_controller)
                                    updateBounds();
                            });
                            applyPendingContent();
                            return S_OK;
                        })
                        .Get());
                return S_OK;
            })
            .Get());

    if (FAILED(hr)) {
        logWebView(QStringLiteral("CreateEnvironment sync FAILED hr=%1").arg(hrText(hr)));
        m_initializing = false;
    }
}

void WebView::updateBounds()
{
    if (!m_controller)
        return;

    const qreal ratio = devicePixelRatioF();
    RECT bounds{};
    bounds.left = 0;
    bounds.top = 0;
    bounds.right = static_cast<LONG>(width() * ratio);
    bounds.bottom = static_cast<LONG>(height() * ratio);
    m_controller->put_Bounds(bounds);
}

void WebView::applyPendingContent()
{
    if (!m_ready || !m_webview || m_pendingHtml.isEmpty())
        return;

    m_webview->NavigateToString(reinterpret_cast<LPCWSTR>(m_pendingHtml.utf16()));
    m_pendingHtml.clear();
}

void WebView::setHtml(const QString &html)
{
    m_pendingHtml = html;
    applyPendingContent();
}

void WebView::exportPdf(const QString &path)
{
    if (!m_webview) {
        logWebView(QStringLiteral("exportPdf: webview not ready"));
        emit pdfExported(path, false);
        return;
    }

    Microsoft::WRL::ComPtr<ICoreWebView2_7> webview7;
    if (FAILED(m_webview->QueryInterface(IID_PPV_ARGS(&webview7))) || !webview7) {
        logWebView(QStringLiteral("exportPdf: ICoreWebView2_7 unavailable"));
        emit pdfExported(path, false);
        return;
    }

    const std::wstring file = path.toStdWString();
    QPointer<WebView> guard(this);
    const QString target = path;
    const HRESULT hr = webview7->PrintToPdf(
        file.c_str(), nullptr,
        Callback<ICoreWebView2PrintToPdfCompletedHandler>(
            [guard, target](HRESULT errorCode, BOOL isSuccessful) -> HRESULT {
                const bool ok = SUCCEEDED(errorCode) && isSuccessful;
                if (auto *view = guard.data()) {
                    logWebView(QStringLiteral("PrintToPdf ok=%1 hr=%2")
                                   .arg(ok)
                                   .arg(hrText(errorCode)));
                    emit view->pdfExported(target, ok);
                }
                return S_OK;
            })
            .Get());

    if (FAILED(hr)) {
        logWebView(QStringLiteral("PrintToPdf FAILED hr=%1").arg(hrText(hr)));
        emit pdfExported(path, false);
    }
}

void WebView::setBackgroundColor(const QColor &color)
{
    // 预览页的底色由 HTML 的 body 背景负责，这里只记录下来给初始化前垫底用
    m_background = color;
}

void WebView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateBounds();
}

void WebView::paintEvent(QPaintEvent *)
{
    // 初始化完成前先铺一层底色，避免闪白
    if (m_ready)
        return;

    QPainter painter(this);
    painter.fillRect(rect(), m_background.isValid() ? m_background
                                                    : Theme::instance().palette().window);
}

} // namespace dsto
