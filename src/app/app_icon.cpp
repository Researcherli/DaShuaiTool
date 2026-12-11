#include "app_icon.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

namespace dsto {

QPixmap renderAppIcon(int size)
{
    if (size <= 0)
        return {};

    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal s = qreal(size);

    // 圆角矩形
    QPainterPath shape;
    shape.addRoundedRect(QRectF(0.0, 0.0, s, s), s * 0.225, s * 0.225);

    // 对角渐变
    QLinearGradient background(0.0, 0.0, s, s);
    background.setColorAt(0.0, QColor(0x1A, 0x4A, 0xD6));
    background.setColorAt(1.0, QColor(0x38, 0xBD, 0xF8));
    painter.fillPath(shape, background);

    // 顶部受光
    QLinearGradient sheen(0.0, 0.0, 0.0, s * 0.62);
    sheen.setColorAt(0.0, QColor(255, 255, 255, 56));
    sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
    painter.fillPath(shape, sheen);

    // 白色环形，300 度开口
    const qreal thickness = s * 0.072;
    const QRectF ring(s * 0.255, s * 0.255, s * 0.49, s * 0.49);
    QPen pen(QColor(Qt::white), thickness, Qt::SolidLine, Qt::RoundCap);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawArc(ring, 118 * 16, -304 * 16);

    // 中心圆点
    const qreal dot = s * 0.112;
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(Qt::white));
    painter.drawEllipse(QPointF(s / 2.0, s / 2.0), dot / 2.0, dot / 2.0);

    painter.end();
    return pixmap;
}

} // namespace dsto
