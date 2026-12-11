#include "arc_progress.h"

#include "app/theme.h"

#include <QPainter>
#include <QtMath>

namespace dsto {

ArcProgress::ArcProgress(const QString &label, const QColor &color, QWidget *parent)
    : QWidget(parent)
    , m_label(label)
    , m_color(color)
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    setMinimumSize(120, 148);

    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void ArcProgress::setValue(qreal value)
{
    const qreal next = qBound(0.0, value, 1.0);
    if (qFuzzyCompare(next + 1.0, m_value + 1.0))
        return;
    m_value = next;
    update();
}

void ArcProgress::setDetail(const QString &detail)
{
    if (m_detail == detail)
        return;
    m_detail = detail;
    update();
}

void ArcProgress::setLabel(const QString &label)
{
    m_label = label;
    update();
}

void ArcProgress::setColor(const QColor &color)
{
    m_color = color;
    update();
}

QSize ArcProgress::sizeHint() const
{
    return {140, 160};
}

void ArcProgress::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal thickness = 9.0;
    const qreal detailHeight = 18.0;
    const qreal diameter = qMin(qreal(width()), qreal(height()) - detailHeight - 4.0) - thickness;

    const QRectF arcRect((width() - diameter) / 2.0, thickness / 2.0 + 2.0, diameter, diameter);

    const bool dark = palette.window.lightness() < 128;
    const QColor trackColor = Theme::withAlpha(palette.textFaint, dark ? 0.20 : 0.16);

    // 轨道
    painter.setPen(QPen(trackColor, thickness, Qt::SolidLine, Qt::RoundCap));
    painter.drawArc(arcRect, 90 * 16, -360 * 16);

    // 进度弧：从 12 点方向顺时针
    if (m_value > 0.002) {
        painter.setPen(QPen(m_color, thickness, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(arcRect, 90 * 16, int(-360.0 * 16.0 * m_value));
    }

    // 中心百分比
    painter.setFont(uiFont(21, QFont::Bold));
    painter.setPen(palette.text);
    const QRectF valueRect = arcRect.adjusted(0, -10, 0, -12);
    painter.drawText(valueRect, Qt::AlignCenter, QStringLiteral("%1%").arg(int(m_value * 100.0)));

    // 环内标签
    painter.setFont(uiFont(11, QFont::Bold));
    painter.setPen(palette.textMuted);
    const QRectF labelRect = arcRect.adjusted(0, 26, 0, 10);
    painter.drawText(labelRect, Qt::AlignCenter, m_label);

    // 底部补充信息
    if (!m_detail.isEmpty()) {
        painter.setFont(uiFont(12));
        painter.setPen(palette.textMuted);
        const QRectF detailRect(0, height() - detailHeight, width(), detailHeight);
        painter.drawText(detailRect, Qt::AlignCenter, m_detail);
    }
}

} // namespace dsto
