#pragma once

#include <QWidget>

class QLabel;

namespace dsto {

class IconButton;

/// 自绘标题栏：页面标题 + 主题切换 + 窗口控制，同时承担窗口拖动与双击最大化。
class TitleBar : public QWidget
{
    Q_OBJECT

public:
    explicit TitleBar(QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setSubtitle(const QString &subtitle);
    void setMaximized(bool maximized);

    void refreshTheme();

    static constexpr int kHeight = 62;

signals:
    void minimizeRequested();
    void maximizeRequested();
    void closeRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void cycleTheme();

    QLabel *m_title = nullptr;
    QLabel *m_subtitle = nullptr;
    IconButton *m_theme = nullptr;
    IconButton *m_minimize = nullptr;
    IconButton *m_maximize = nullptr;
    IconButton *m_close = nullptr;
};

} // namespace dsto
