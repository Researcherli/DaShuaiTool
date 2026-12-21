#include "splash.h"

#include "app/app_icon.h"

#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>

namespace dsto {

Splash::Splash()
{
    setWindowFlags(Qt::SplashScreen | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setFixedSize(180, 180);

    m_logo = renderAppIcon(96);

    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect available = screen->availableGeometry();
        move(available.center() - rect().center());
    }
}

void Splash::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // 深色圆角底 + logo，与主界面同一套视觉
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath path;
    path.addRoundedRect(box, 32, 32);
    painter.fillPath(path, QColor(0x08, 0x0A, 0x10));
    painter.setPen(QPen(QColor(255, 255, 255, 22), 1.0));
    painter.drawPath(path);

    // 顶部柔光
    QLinearGradient sheen(box.topLeft(), QPointF(box.left(), box.bottom()));
    sheen.setColorAt(0.0, QColor(76, 194, 255, 26));
    sheen.setColorAt(0.55, Qt::transparent);
    painter.fillPath(path, sheen);

    if (!m_logo.isNull()) {
        const QSize logical = m_logo.deviceIndependentSize().toSize();
        painter.drawPixmap(QPoint((width() - logical.width()) / 2,
                                  (height() - logical.height()) / 2),
                           m_logo);
    }
}

} // namespace dsto
