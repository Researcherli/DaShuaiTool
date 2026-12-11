#include "icon_button.h"

#include "app/icons.h"
#include "app/theme.h"

#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>

namespace dsto {
namespace {
const QColor kWhite(255, 255, 255);
}

IconButton::IconButton(const QString &iconName, int buttonSize, int iconSize, QWidget *parent)
    : QAbstractButton(parent)
    , m_iconName(iconName)
    , m_buttonSize(buttonSize)
    , m_iconSize(iconSize)
    , m_radius(Theme::instance().metrics().radiusSm)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_Hover, true);
    setFixedSize(buttonSize, buttonSize);

    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void IconButton::setIconName(const QString &name)
{
    if (m_iconName == name)
        return;
    m_iconName = name;
    update();
}

void IconButton::setVariant(Variant variant)
{
    if (m_variant == variant)
        return;
    m_variant = variant;
    update();
}

void IconButton::setIconSize(int size)
{
    if (m_iconSize == size)
        return;
    m_iconSize = size;
    update();
}

void IconButton::setRadius(int radius)
{
    m_radius = radius;
    update();
}

void IconButton::setIconColor(const QColor &color)
{
    m_iconColor = color;
    update();
}

void IconButton::setHoverProgress(qreal value)
{
    m_hover = qBound(0.0, value, 1.0);
    update();
}

QSize IconButton::sizeHint() const
{
    return {m_buttonSize, m_buttonSize};
}

void IconButton::animateHover(qreal target)
{
    if (!m_animation) {
        m_animation = new QPropertyAnimation(this, "hoverProgress", this);
        m_animation->setDuration(150);
        m_animation->setEasingCurve(QEasingCurve::OutCubic);
    }
    m_animation->stop();
    m_animation->setStartValue(m_hover);
    m_animation->setEndValue(target);
    m_animation->start();
}

void IconButton::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal hover = m_hover;
    const bool down = isDown();

    QColor background = Qt::transparent;
    QColor foreground = m_iconColor.isValid() ? m_iconColor : palette.textMuted;

    switch (m_variant) {
    case Variant::Ghost:
        background = dark ? Theme::withAlpha(kWhite, 0.07 * hover)
                          : Theme::withAlpha(QColor(12, 16, 26), 0.055 * hover);
        foreground = m_iconColor.isValid()
                         ? m_iconColor
                         : Theme::blend(palette.textMuted, palette.text, hover);
        break;
    case Variant::Soft:
        background = palette.surface;
        background.setAlphaF(background.alphaF() + 0.04 * hover);
        foreground = Theme::blend(palette.textMuted, palette.text, hover);
        break;
    case Variant::Solid:
        background = palette.surfaceRaised;
        background.setAlphaF(qMin(1.0, background.alphaF() + 0.05 * hover));
        foreground = palette.text;
        break;
    case Variant::Danger:
        background = Theme::withAlpha(palette.danger, 0.14 * hover);
        foreground = Theme::blend(palette.textMuted, palette.danger, hover);
        break;
    case Variant::Close:
        background = Theme::withAlpha(QColor(0xE8, 0x11, 0x23), hover);
        foreground = Theme::blend(palette.textMuted, kWhite, hover);
        break;
    }

    if (down && m_variant != Variant::Close) {
        background.setAlphaF(qMin(1.0, background.alphaF() + 0.05));
    }
    if (down && m_variant == Variant::Close)
        background = QColor(0xC5, 0x0E, 0x1D);

    if (background.alpha() > 0) {
        QPainterPath path;
        path.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), m_radius, m_radius);
        painter.fillPath(path, background);
    }

    if (!m_iconName.isEmpty()) {
        const QPixmap pixmap = icons::pixmap(m_iconName, foreground, m_iconSize);
        if (!pixmap.isNull()) {
            const QSize logical = pixmap.deviceIndependentSize().toSize();
            const QPoint topLeft((width() - logical.width()) / 2, (height() - logical.height()) / 2);
            painter.drawPixmap(topLeft, pixmap);
        }
    }
}

void IconButton::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    animateHover(1.0);
}

void IconButton::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    animateHover(0.0);
}

} // namespace dsto
