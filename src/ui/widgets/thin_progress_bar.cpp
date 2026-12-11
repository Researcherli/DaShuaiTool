#include "thin_progress_bar.h"

#include "app/theme.h"

#include <QPainter>

namespace dsto {

ThinProgressBar::ThinProgressBar(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(m_barHeight);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void ThinProgressBar::setValue(qreal value)
{
    const qreal next = qBound(0.0, value, 1.0);
    if (qFuzzyCompare(next + 1.0, m_value + 1.0))
        return;
    m_value = next;
    update();
}

void ThinProgressBar::setColor(const QColor &color)
{
    m_color = color;
    update();
}

void ThinProgressBar::setBarHeight(int height)
{
    m_barHeight = qMax(2, height);
    setFixedHeight(m_barHeight);
    update();
}

void ThinProgressBar::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const QColor foreground = m_color.isValid() ? m_color : palette.accent;
    const qreal radius = m_barHeight / 2.0;

    const bool dark = palette.window.lightness() < 128;
    const QColor trackColor = Theme::withAlpha(palette.textFaint, dark ? 0.20 : 0.15);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);

    painter.setBrush(trackColor);
    painter.drawRoundedRect(QRectF(0, 0, width(), height()), radius, radius);

    if (m_value > 0.001) {
        painter.setBrush(foreground);
        painter.drawRoundedRect(QRectF(0, 0, width() * m_value, height()), radius, radius);
    }
}

} // namespace dsto
