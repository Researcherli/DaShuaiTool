#include "webview.h"

#include "app/theme.h"

#include <QDir>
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

WebView::WebView(QWidget *parent)
    : QWidget(parent)
{
    // 需要独立的原生窗口给 WebView2 当父窗口
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_DontCreateNativeAncestors);
    setFocusPolicy(Qt::StrongFocus);
    setAutoFillBackground(false);

    // 预热：不等 showEvent，事件循环一空就初始化 Chromium 环境
    QTimer::singleShot(0, this, [this]() {
        if (!m_initializing && !m_ready)
            initialize();
    });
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
}

void WebView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);

    if (!m_initializing && !m_ready)
        initialize();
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

    const std::wstring userData = dataDir.toStdWString();

    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, userData.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT result, ICoreWebView2Environment *environment) -> HRESULT {
                if (FAILED(result) || !environment)
                    return result;
                m_environment = environment;
                m_environment->AddRef();

                m_environment->CreateCoreWebView2Controller(
                    reinterpret_cast<HWND>(winId()),
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [this](HRESULT controllerResult,
                               ICoreWebView2Controller *controller) -> HRESULT {
                            if (FAILED(controllerResult) || !controller)
                                return controllerResult;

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
                            applyPendingContent();
                            return S_OK;
                        })
                        .Get());
                return S_OK;
            })
            .Get());

    if (FAILED(hr))
        m_initializing = false;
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
