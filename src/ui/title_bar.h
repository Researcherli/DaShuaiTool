#pragma once

#include <QColor>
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

    /// 设置等独立界面下显示返回按钮
    void setBackVisible(bool visible);

    /// 模块功能视图下显示模块徽标
    void setModuleBadge(const QString &iconName, const QColor &tint);
    void clearModuleBadge();

    void refreshTheme();

    static constexpr int kHeight = 60;

signals:
    void minimizeRequested();
    void maximizeRequested();
    void closeRequested();
    void backRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void cycleTheme();
    void applyBadgeStyle();

    IconButton *m_back = nullptr;
    QLabel *m_badge = nullptr;
    QString m_badgeIcon;
    QColor m_badgeTint;
    QLabel *m_title = nullptr;
    QLabel *m_subtitle = nullptr;
    IconButton *m_theme = nullptr;
    IconButton *m_minimize = nullptr;
    IconButton *m_maximize = nullptr;
    IconButton *m_close = nullptr;
};

} // namespace dsto
