#include "pill_button.h"

#include "app/icons.h"
#include "app/theme.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>

namespace dsto {
namespace {
const QColor kWhite(255, 255, 255);
const int kHorizontalPadding = 18;
const int kVerticalPadding = 10;
const int kIconGap = 8;
} // namespace

PillButton::PillButton(const QString &text, const QString &iconName, QWidget *parent)
    : QAbstractButton(parent)
    , m_iconName(iconName)
{
    setText(text);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setFont(uiFont(m_textPixelSize, QFont::DemiBold));
    setAttribute(Qt::WA_Hover, true);

    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void PillButton::setVariant(Variant variant)
{
    if (m_variant == variant)
        return;
    m_variant = variant;
    update();
}

void PillButton::setIconName(const QString &name)
{
    if (m_iconName == name)
        return;
    m_iconName = name;
    updateGeometry();
    update();
}

void PillButton::setIconSize(int size)
{
    m_iconSize = size;
    updateGeometry();
    update();
}

void PillButton::setTextPixelSize(int size)
{
    m_textPixelSize = size;
    setFont(uiFont(size, QFont::DemiBold));
    updateGeometry();
    update();
}

void PillButton::setPill(bool pill)
{
    if (m_pill == pill)
        return;
    m_pill = pill;
    update();
}

void PillButton::setHoverProgress(qreal value)
{
    m_hover = qBound(0.0, value, 1.0);
    update();
}

QSize PillButton::sizeHint() const
{
    const QFontMetrics metrics(uiFont(m_textPixelSize, QFont::DemiBold));
    int width = metrics.horizontalAdvance(text()) + kHorizontalPadding * 2;
    if (!m_iconName.isEmpty())
        width += m_iconSize + kIconGap;

    const int height = qMax(metrics.height() + kVerticalPadding * 2, 36);
    return {width, height};
}

QSize PillButton::minimumSizeHint() const
{
    return sizeHint();
}

void PillButton::animateHover(qreal target)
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

void PillButton::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;
    const qreal hover = m_hover;
    const bool down = isDown();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = m_pill ? box.height() / 2.0 : Theme::instance().metrics().radiusControl;

    QPainterPath path;
    path.addRoundedRect(box, radius, radius);

    // 禁用态：统一画成低对比度，避免“看起来能点其实点不动”
    if (!isEnabled()) {
        const QColor disabledFill = dark ? QColor(255, 255, 255, 14) : QColor(0x0C, 0x10, 0x1A, 10);
        painter.fillPath(path, disabledFill);
        painter.setPen(QPen(Theme::withAlpha(palette.border, 0.7), 1.0));
        painter.drawPath(path);

        painter.setFont(font());
        painter.setPen(Theme::withAlpha(palette.textFaint, 0.8));
        painter.drawText(rect(), Qt::AlignCenter, text());
        return;
    }

    QColor background = Qt::transparent;
    QColor border = Qt::transparent;
    QColor foreground = palette.text;

    switch (m_variant) {
    case Variant::Primary: {
        const QColor from = Theme::blend(palette.accent, palette.accentHover, hover);
        QLinearGradient gradient(box.topLeft(), box.bottomLeft());
        gradient.setColorAt(0.0, Theme::blend(from, kWhite, 0.10));
        gradient.setColorAt(1.0, from);
        painter.fillPath(path, gradient);
        foreground = palette.onAccent;
        if (hover > 0.01) {
            // 强调色按钮的柔和外发光
            painter.setPen(QPen(Theme::withAlpha(palette.accent, 0.35 * hover), 1.0));
            painter.drawPath(path);
        }
        break;
    }
    case Variant::Ghost:
        background = dark ? Theme::withAlpha(kWhite, 0.075 * hover)
                          : Theme::withAlpha(QColor(12, 16, 26), 0.05 * hover);
        foreground = Theme::blend(palette.text, palette.text, 0.0);
        foreground = Theme::blend(palette.textMuted, palette.text, hover);
        break;
    case Variant::Soft:
        background = palette.surface;
        background.setAlphaF(background.alphaF() + 0.05 * hover);
        foreground = Theme::blend(palette.textMuted, palette.text, hover);
        break;
    case Variant::Outline:
        border = Theme::withAlpha(palette.borderStrong, 0.9 + 0.1 * hover);
        foreground = Theme::blend(palette.textMuted, palette.text, hover);
        break;
    case Variant::Danger: {
        const QColor from = Theme::blend(palette.danger, Theme::blend(palette.danger, kWhite, 0.15), hover);
        QLinearGradient gradient(box.topLeft(), box.bottomLeft());
        gradient.setColorAt(0.0, Theme::blend(from, kWhite, 0.10));
        gradient.setColorAt(1.0, from);
        painter.fillPath(path, gradient);
        foreground = kWhite;
        if (hover > 0.01) {
            painter.setPen(QPen(Theme::withAlpha(palette.danger, 0.35 * hover), 1.0));
            painter.drawPath(path);
        }
        break;
    }
    case Variant::Success: {
        const QColor from = Theme::blend(palette.success,
                                         Theme::blend(palette.success, kWhite, 0.15), hover);
        QLinearGradient gradient(box.topLeft(), box.bottomLeft());
        gradient.setColorAt(0.0, Theme::blend(from, kWhite, 0.10));
        gradient.setColorAt(1.0, from);
        painter.fillPath(path, gradient);
        foreground = kWhite;
        if (hover > 0.01) {
            painter.setPen(QPen(Theme::withAlpha(palette.success, 0.35 * hover), 1.0));
            painter.drawPath(path);
        }
        break;
    }
    }

    if (down && m_variant != Variant::Primary)
        background = Theme::blend(background, dark ? kWhite : QColor(12, 16, 26), 0.06);

    if (background.alpha() > 0)
        painter.fillPath(path, background);
    if (border.alpha() > 0) {
        painter.setPen(QPen(border, 1.0));
        painter.drawPath(path);
    }

    // 图标 + 文字整体居中
    const QFont buttonFont = uiFont(m_textPixelSize, QFont::DemiBold);
    const QFontMetrics metrics(buttonFont);
    const bool hasIcon = !m_iconName.isEmpty();
    const int iconWidth = hasIcon ? m_iconSize + kIconGap : 0;
    const int textWidth = metrics.horizontalAdvance(text());
    const int total = iconWidth + textWidth;

    int x = (width() - total) / 2;

    if (hasIcon) {
        const QPixmap pixmap = icons::pixmap(m_iconName, foreground, m_iconSize);
        if (!pixmap.isNull()) {
            const QSize logical = pixmap.deviceIndependentSize().toSize();
            const int y = (height() - logical.height()) / 2;
            painter.drawPixmap(QPoint(x, y), pixmap);
        }
        x += m_iconSize + kIconGap;
    }

    painter.setFont(buttonFont);
    painter.setPen(foreground);
    const int textBaseline = (height() + metrics.ascent() - metrics.descent()) / 2;
    painter.drawText(QPoint(x, textBaseline), text());
}

void PillButton::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    animateHover(1.0);
}

void PillButton::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    animateHover(0.0);
}

} // namespace dsto
