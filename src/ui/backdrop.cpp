#include "backdrop.h"

#include "app/theme.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

namespace dsto {

Backdrop::Backdrop(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void Backdrop::paintGlow(QPainter &painter, const QPointF &center, qreal radius,
                         const QColor &color)
{
    if (!color.isValid() || color.alpha() == 0)
        return;

    QRadialGradient gradient(center, radius);
    QColor inner = color;
    inner.setAlphaF(qMin(1.0, color.alphaF() * 1.15));
    QColor middle = color;
    middle.setAlphaF(color.alphaF() * 0.55);
    QColor outer = color;
    outer.setAlphaF(0.0);

    gradient.setColorAt(0.0, inner);
    gradient.setColorAt(0.42, middle);
    gradient.setColorAt(1.0, outer);

    painter.fillRect(QRectF(center.x() - radius, center.y() - radius, radius * 2.0, radius * 2.0),
                     gradient);
}

void Backdrop::setRounded(bool rounded)
{
    if (m_rounded == rounded)
        return;
    m_rounded = rounded;
    update();
}

void Backdrop::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal w = width();
    const qreal h = height();

    // 窗口圆角：整块背景按圆角裁剪，四角透出桌面
    if (m_rounded) {
        const qreal radius = Theme::instance().metrics().radiusWindow;
        QPainterPath clip;
        clip.addRoundedRect(QRectF(rect()), radius, radius);
        painter.setClipPath(clip);
    }

    // 1. 底色：斜向渐变，避免大面积死板的纯色
    QLinearGradient base(0.0, 0.0, w * 0.55, h);
    base.setColorAt(0.0, palette.window);
    base.setColorAt(0.55, Theme::blend(palette.window, palette.windowAlt, 0.55));
    base.setColorAt(1.0, palette.windowAlt);
    painter.fillRect(rect(), base);

    // 2. 光斑：左上靛蓝、右上青、底部紫罗兰（收在角落，中间保持干净）
    const qreal unit = qMax(w, h);
    paintGlow(painter, QPointF(w * 0.06, -h * 0.18), unit * 0.56, palette.glowA);
    paintGlow(painter, QPointF(w * 1.06, h * 0.00), unit * 0.44, palette.glowB);
    paintGlow(painter, QPointF(w * 0.42, h * 1.16), unit * 0.56, palette.glowC);

    // 3. 顶部极淡的受光，制造拱形高光
    QLinearGradient topLight(0.0, 0.0, 0.0, h * 0.45);
    const QColor light = dark ? QColor(255, 255, 255, 10) : QColor(255, 255, 255, 120);
    topLight.setColorAt(0.0, light);
    topLight.setColorAt(1.0, Qt::transparent);
    painter.fillRect(QRectF(0, 0, w, h * 0.45), topLight);

    // 4. 边缘压暗，让内容区更聚焦
    if (dark) {
        QRadialGradient vignette(QPointF(w * 0.5, h * 0.45), unit * 0.95);
        vignette.setColorAt(0.55, Qt::transparent);
        vignette.setColorAt(1.0, QColor(0, 0, 0, 90));
        painter.fillRect(rect(), vignette);
    }
}

} // namespace dsto
