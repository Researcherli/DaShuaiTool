#include "chevron_combo_box.h"

#include "app/theme.h"

#include <QPainter>
#include <QPainterPath>

namespace dsto {

ChevronComboBox::ChevronComboBox(QWidget *parent)
    : QComboBox(parent)
{
}

void ChevronComboBox::paintEvent(QPaintEvent *event)
{
    QComboBox::paintEvent(event);

    const Palette &palette = Theme::instance().palette();
    QColor color = palette.textFaint;
    if (!isEnabled())
        color.setAlphaF(color.alphaF() * 0.5);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);

    const qreal cx = width() - 15.5;
    const qreal cy = height() / 2.0 + 0.5;
    QPainterPath path;
    path.moveTo(cx - 4.0, cy - 2.0);
    path.lineTo(cx, cy + 2.0);
    path.lineTo(cx + 4.0, cy - 2.0);
    painter.drawPath(path);
}

} // namespace dsto
