#pragma once

#include <QObject>

class QWidget;

namespace dsto {

/// 平台相关的窗口外观：Win11 的 DWM 圆角、深色边框、系统投影。
///
/// 纯 Qt 无法让无边框窗口获得系统级圆角，这里用少量 Win32 调用补足；
/// 非 Windows 平台自动降级为空实现。
class WindowChrome : public QObject
{
    Q_OBJECT

public:
    /// 给窗口挂上外观处理，重复调用返回同一个实例
    static WindowChrome *attach(QWidget *window);

    /// 跟随主题更新系统绘制的部分（圆角、边框、深色标记）
    void setDarkFrame(bool dark);

    /// 重新应用所有 DWM 属性，主题或窗口状态变化后调用
    void refresh();

private:
    explicit WindowChrome(QWidget *window);

    QWidget *m_window = nullptr;
    void *m_hwnd = nullptr;
    bool m_dark = true;
};

} // namespace dsto
