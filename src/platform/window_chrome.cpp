#include "window_chrome.h"

#include <QWidget>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <dwmapi.h>

// 老版本 SDK 可能缺少这些定义，这里补齐
#  ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#    define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#  endif
#  ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#    define DWMWA_WINDOW_CORNER_PREFERENCE 33
#  endif
#  ifndef DWMWA_BORDER_COLOR
#    define DWMWA_BORDER_COLOR 34
#  endif
#  ifndef DWMWCP_ROUND
#    define DWMWCP_ROUND 2
#  endif
#  ifndef DWMWCP_ROUNDSMALL
#    define DWMWCP_ROUNDSMALL 3
#  endif
#endif

namespace dsto {

WindowChrome::WindowChrome(QWidget *window)
    : QObject(window)
    , m_window(window)
{
}

WindowChrome *WindowChrome::attach(QWidget *window)
{
    if (!window)
        return nullptr;

    if (auto *existing = window->findChild<WindowChrome *>(QString(), Qt::FindDirectChildrenOnly))
        return existing;

    auto *chrome = new WindowChrome(window);
    chrome->refresh();
    return chrome;
}

void WindowChrome::setDarkFrame(bool dark)
{
    if (m_dark == dark)
        return;
    m_dark = dark;
    refresh();
}

void WindowChrome::refresh()
{
#ifdef Q_OS_WIN
    if (!m_window)
        return;

    const WId id = m_window->winId();
    if (!id)
        return;

    m_hwnd = reinterpret_cast<void *>(id);
    auto hwnd = reinterpret_cast<HWND>(m_hwnd);

    // 圆角：与内容自绘的 14px 圆角接近，交给 DWM 裁剪可以同时获得系统投影
    const int corner = DWMWCP_ROUND;
    ::DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    // 深色标记会影响系统绘制的高光与阴影色调
    const BOOL darkMode = m_dark ? TRUE : FALSE;
    ::DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));

    // 去掉系统在无边框窗口外沿画的那条浅色描边
    const COLORREF noBorder = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    ::DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &noBorder, sizeof(noBorder));
#endif
}

} // namespace dsto
