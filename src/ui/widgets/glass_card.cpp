#include "glass_card.h"

#include "app/theme.h"

#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QVBoxLayout>

namespace dsto {
namespace {

const QColor kWhite(255, 255, 255);
const QColor kInk(12, 16, 26);

/// 按语法糖整理三处颜色计算
QColor sheenColor(const Palette &palette, qreal topAlpha)
{
    return palette.window.lightness() < 128 ? Theme::withAlpha(kWhite, topAlpha)
                                            : Theme::withAlpha(kWhite, topAlpha * 1.6);
}

} // namespace

GlassCard::GlassCard(QWidget *parent)
    : QWidget(parent)
{
    const Metrics &metrics = Theme::instance().metrics();
    m_radius = metrics.radiusCard;
    m_spacing = metrics.gapSm;
    m_accent = Theme::instance().palette().accent;

    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);

    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(m_margins);
    m_layout->setSpacing(m_spacing);

    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void GlassCard::setVariant(Variant variant)
{
    if (m_variant == variant)
        return;
    m_variant = variant;
    update();
}

void GlassCard::setRadius(int radius)
{
    if (m_radius == radius)
        return;
    m_radius = radius;
    update();
}

void GlassCard::setContentMargins(const QMargins &margins)
{
    m_margins = margins;
    if (m_layout)
        m_layout->setContentsMargins(margins);
}

void GlassCard::setSpacing(int spacing)
{
    m_spacing = spacing;
    if (m_layout)
        m_layout->setSpacing(spacing);
}

void GlassCard::setInteractive(bool interactive)
{
    if (m_interactive == interactive)
        return;
    m_interactive = interactive;
    setCursor(interactive ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (!interactive) {
        m_pressed = false;
        animateHover(0.0);
    }
    update();
}

void GlassCard::setAccent(const QColor &color)
{
    m_accent = color;
    update();
}

void GlassCard::setHoverProgress(qreal value)
{
    m_hover = qBound(0.0, value, 1.0);
    update();
}

void GlassCard::animateHover(qreal target)
{
    if (!m_interactive)
        return;

    if (!m_animation) {
        m_animation = new QPropertyAnimation(this, "hoverProgress", this);
        m_animation->setDuration(170);
        m_animation->setEasingCurve(QEasingCurve::OutCubic);
    }

    m_animation->stop();
    m_animation->setStartValue(m_hover);
    m_animation->setEndValue(target);
    m_animation->start();
}

void GlassCard::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;
    const qreal hover = m_hover;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // 内缩 1px，让 1px 描边完整落在控件内部
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = m_radius;

    QPainterPath path;
    path.addRoundedRect(box, radius, radius);

    QColor fill;
    QColor edge = palette.border;

    switch (m_variant) {
    case Variant::Glass:
        fill = palette.surface;
        fill.setAlphaF(fill.alphaF() + 0.035 * hover);
        break;
    case Variant::Solid:
        fill = palette.surfaceRaised;
        fill.setAlphaF(qMin(1.0, fill.alphaF() + 0.04 * hover));
        break;
    case Variant::Outline:
        fill = Qt::transparent;
        edge = palette.borderStrong;
        break;
    case Variant::Accent: {
        fill = Theme::withAlpha(m_accent, 0.13 + 0.05 * hover);
        edge = Theme::withAlpha(m_accent, 0.34 + 0.14 * hover);
        break;
    }
    }

    if (m_pressed) {
        QColor pressed = dark ? Theme::withAlpha(kWhite, 0.02)
                              : Theme::withAlpha(kInk, 0.02);
        fill = Theme::blend(fill, pressed, 1.0);
        fill.setAlphaF(qMax(fill.alphaF(), 0.06));
    }

    // 1. 主体填充
    if (fill.alpha() > 0)
        painter.fillPath(path, fill);

    // 2. 内部高光：从顶部往下衰减，模拟玻璃受光
    if (m_variant != Variant::Outline) {
        const QRectF bounds = box;
        QLinearGradient sheen(bounds.topLeft(), QPointF(bounds.left(), bounds.top() + bounds.height() * 0.7));
        sheen.setColorAt(0.0, sheenColor(palette, dark ? 0.055 : 0.30));
        sheen.setColorAt(0.55, sheenColor(palette, 0.008));
        sheen.setColorAt(1.0, Qt::transparent);
        painter.save();
        painter.setClipPath(path);
        painter.fillRect(bounds, sheen);
        painter.restore();
    }

    // 3. 渐变描边：顶部亮、底部暗，形成厚度感
    QLinearGradient stroke(box.topLeft(), box.bottomLeft());
    if (dark) {
        stroke.setColorAt(0.0, Theme::withAlpha(kWhite, 0.16 + 0.10 * hover));
        stroke.setColorAt(0.12, Theme::withAlpha(kWhite, 0.075 + 0.05 * hover));
        stroke.setColorAt(0.55, edge);
        stroke.setColorAt(1.0, Theme::withAlpha(kWhite, 0.03));
    } else {
        stroke.setColorAt(0.0, Theme::withAlpha(kWhite, 0.85));
        stroke.setColorAt(0.10, Theme::withAlpha(kInk, 0.045));
        stroke.setColorAt(0.55, edge);
        stroke.setColorAt(1.0, Theme::withAlpha(kInk, 0.07));
    }

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QBrush(stroke), 1.0));
    painter.drawPath(path);
}

void GlassCard::enterEvent(QEnterEvent *event)
{
    QWidget::enterEvent(event);
    animateHover(1.0);
}

void GlassCard::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    animateHover(0.0);
}

void GlassCard::mousePressEvent(QMouseEvent *event)
{
    if (m_interactive && event->button() == Qt::LeftButton) {
        m_pressed = true;
        update();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void GlassCard::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_interactive && event->button() == Qt::LeftButton) {
        const bool wasPressed = m_pressed;
        m_pressed = false;
        update();
        if (wasPressed && rect().contains(event->position().toPoint()))
            emit clicked();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

} // namespace dsto
