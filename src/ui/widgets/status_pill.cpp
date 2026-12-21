#include "status_pill.h"

#include "app/theme.h"

#include <QFontMetrics>
#include <QPainter>
#include <QSizePolicy>

namespace dsto {

StatusPill::StatusPill(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(24);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void StatusPill::setText(const QString &text)
{
    if (m_text == text)
        return;
    m_text = text;
    updateGeometry();
    update();
}

void StatusPill::setColor(const QColor &color)
{
    if (m_color == color)
        return;
    m_color = color;
    update();
}

QSize StatusPill::sizeHint() const
{
    const QFontMetrics metrics(uiFont(11, QFont::DemiBold));
    return {22 + metrics.horizontalAdvance(m_text) + 10, 24};
}

void StatusPill::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;
    const QColor base = m_color.isValid() ? m_color : palette.textMuted;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = box.height() / 2.0;
    painter.setPen(QPen(Theme::withAlpha(base, dark ? 0.30 : 0.22), 1.0));
    painter.setBrush(Theme::withAlpha(base, dark ? 0.14 : 0.10));
    painter.drawRoundedRect(box, radius, radius);

    painter.setPen(Qt::NoPen);
    painter.setBrush(base);
    painter.drawEllipse(QPointF(12.0, height() / 2.0), 3.0, 3.0);

    painter.setFont(uiFont(11, QFont::DemiBold));
    painter.setPen(Theme::blend(base, palette.text, 0.28));
    painter.drawText(QRectF(22.0, 0.0, width() - 30.0, height()),
                     Qt::AlignVCenter | Qt::AlignLeft, m_text);
}

} // namespace dsto
