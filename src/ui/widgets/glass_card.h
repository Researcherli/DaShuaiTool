#pragma once

#include <QColor>
#include <QMargins>
#include <QWidget>

class QVBoxLayout;
class QPropertyAnimation;

namespace dsto {

/// 玻璃卡片：所有页面内容的容器基元。
///
/// 视觉由三层叠加而成：
///   1. 半透明填充（透出底层的背景光斑）
///   2. 顶部高光渐变（模拟玻璃边缘受光）
///   3. 渐变描边（上亮下暗，制造厚度）
class GlassCard : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(qreal hoverProgress READ hoverProgress WRITE setHoverProgress)

public:
    enum class Variant {
        Glass,   ///< 默认半透明玻璃
        Solid,   ///< 更实的抬升层
        Outline, ///< 仅描边，无填充
        Accent   ///< 强调色铺底
    };

    explicit GlassCard(QWidget *parent = nullptr);

    void setVariant(Variant variant);
    Variant variant() const { return m_variant; }

    void setRadius(int radius);
    int radius() const { return m_radius; }

    void setContentMargins(const QMargins &margins);
    QMargins contentMargins() const { return m_margins; }

    void setSpacing(int spacing);

    /// 可交互卡片：悬停变亮、手型光标、点击发出 clicked
    void setInteractive(bool interactive);
    bool isInteractive() const { return m_interactive; }

    void setAccent(const QColor &color);
    QColor accent() const { return m_accent; }

    QVBoxLayout *body() const { return m_layout; }

    qreal hoverProgress() const { return m_hover; }
    void setHoverProgress(qreal value);

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void animateHover(qreal target);

    QVBoxLayout *m_layout = nullptr;
    QPropertyAnimation *m_animation = nullptr;
    Variant m_variant = Variant::Glass;
    QMargins m_margins{20, 18, 20, 18};
    int m_radius = 18;
    int m_spacing = 12;
    bool m_interactive = false;
    bool m_pressed = false;
    qreal m_hover = 0.0;
    QColor m_accent;
};

} // namespace dsto
