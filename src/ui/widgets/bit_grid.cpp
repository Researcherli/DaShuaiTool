#include "bit_grid.h"

#include "app/theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

namespace dsto {
namespace {

constexpr int kCell = 34;
constexpr int kGap = 6;
constexpr int kPerRow = 8;

} // namespace

BitGrid::BitGrid(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void BitGrid::setBits(int bits)
{
    const int clamped = qBound(8, bits, 64);
    if (m_bits == clamped)
        return;

    m_bits = clamped;
    const quint64 mask = (m_bits >= 64) ? ~quint64(0) : ((quint64(1) << m_bits) - 1);
    m_value &= mask;
    updateGeometry();
    update();
}

void BitGrid::setValue(quint64 value)
{
    const quint64 mask = (m_bits >= 64) ? ~quint64(0) : ((quint64(1) << m_bits) - 1);
    value &= mask;
    if (m_value == value)
        return;

    m_value = value;
    update();
}

QSize BitGrid::sizeHint() const
{
    const int rows = qMax(1, m_bits / kPerRow);
    return {kPerRow * kCell + (kPerRow - 1) * kGap,
            rows * kCell + (rows - 1) * kGap};
}

QRect BitGrid::cellRect(int index) const
{
    // index 0 是最低位，画在最后一行最右侧
    const int rows = qMax(1, m_bits / kPerRow);
    const int row = rows - 1 - index / kPerRow;
    const int col = kPerRow - 1 - index % kPerRow;
    return QRect(col * (kCell + kGap), row * (kCell + kGap), kCell, kCell);
}

int BitGrid::indexAt(const QPoint &pos) const
{
    for (int i = 0; i < m_bits; ++i) {
        if (cellRect(i).contains(pos))
            return i;
    }
    return -1;
}

void BitGrid::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    for (int i = 0; i < m_bits; ++i) {
        const QRect rect = cellRect(i);
        const bool set = ((m_value >> i) & 1ULL) != 0;
        const bool hovered = (i == m_hover);

        QPainterPath path;
        path.addRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 9, 9);

        if (set) {
            painter.fillPath(path, palette.accent);
        } else {
            // surface / border 本身已带透明度，直接使用，不要再覆盖 alpha
            painter.fillPath(path, palette.surface);
            painter.setPen(QPen(palette.border, 1.0));
            painter.drawPath(path);
        }

        if (hovered) {
            painter.setPen(QPen(palette.accent, 1.6));
            painter.drawPath(path);
        }

        painter.setFont(uiFont(10));
        painter.setPen(set ? palette.onAccent : palette.textFaint);
        painter.drawText(rect, Qt::AlignCenter, QString::number(i));
    }
}

void BitGrid::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;

    const int index = indexAt(event->pos());
    if (index < 0)
        return;

    m_value ^= (quint64(1) << index);
    update();
    emit valueChanged(m_value);
}

void BitGrid::mouseMoveEvent(QMouseEvent *event)
{
    const int index = indexAt(event->pos());
    if (index != m_hover) {
        m_hover = index;
        update();
    }
}

void BitGrid::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    if (m_hover != -1) {
        m_hover = -1;
        update();
    }
}

} // namespace dsto
