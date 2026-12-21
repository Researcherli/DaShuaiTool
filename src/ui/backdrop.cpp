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
    connect(&Theme::instance(), &Theme::changed, this, [this]() {
        m_cacheValid = false;
        update();
    });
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
    m_cacheValid = false;
    update();
}

void Backdrop::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    m_cacheValid = false;
}

void Backdrop::rebuildCache()
{
    const qreal ratio = devicePixelRatioF();
    m_cache = QPixmap(QSize(qCeil(width() * ratio), qCeil(height() * ratio)));
    m_cache.setDevicePixelRatio(ratio);

    QPainter painter(&m_cache);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;

    const qreal w = width();
    const qreal h = height();

    if (m_rounded) {
        const qreal radius = Theme::instance().metrics().radiusWindow;
        QPainterPath clip;
        clip.addRoundedRect(QRectF(0, 0, w, h), radius, radius);
        painter.setClipPath(clip);
    }

    if (!dark) {
        // 浅色主题：雾白底 + 极淡冷色氛围，让纯白卡片浮起来
        painter.fillRect(QRectF(0, 0, w, h), QColor(0xF4, 0xF6, 0xFA));

        const qreal unit = qMax(w, h);
        paintGlow(painter, QPointF(w * 0.04, -h * 0.16), unit * 0.52, QColor(56, 132, 255, 20));
        paintGlow(painter, QPointF(w * 1.04, -h * 0.04), unit * 0.42, QColor(14, 165, 233, 14));
        paintGlow(painter, QPointF(w * 0.46, h * 1.12), unit * 0.50, QColor(139, 92, 246, 12));

        QLinearGradient topLight(0.0, 0.0, 0.0, h * 0.45);
        topLight.setColorAt(0.0, QColor(255, 255, 255, 150));
        topLight.setColorAt(1.0, Qt::transparent);
        painter.fillRect(QRectF(0, 0, w, h * 0.45), topLight);

        QRadialGradient vignette(QPointF(w * 0.5, h * 0.45), unit * 0.8);
        vignette.setColorAt(0.72, Qt::transparent);
        vignette.setColorAt(1.0, QColor(15, 20, 28, 12));
        painter.fillRect(QRectF(0, 0, w, h), vignette);

        m_cacheSize = size();
        m_cacheValid = true;
        return;
    }

    // 1. 底色：斜向渐变，避免大面积死板的纯色
    QLinearGradient base(0.0, 0.0, w * 0.55, h);
    base.setColorAt(0.0, palette.window);
    base.setColorAt(0.55, Theme::blend(palette.window, palette.windowAlt, 0.55));
    base.setColorAt(1.0, palette.windowAlt);
    painter.fillRect(QRectF(0, 0, w, h), base);

    // 2. 光斑：左上靛蓝、右上青、底部紫罗兰（收在角落，中间保持干净）
    const qreal unit = qMax(w, h);
    paintGlow(painter, QPointF(w * 0.05, -h * 0.20), unit * 0.58, palette.glowA);
    paintGlow(painter, QPointF(w * 1.06, h * 0.00), unit * 0.46, palette.glowB);
    paintGlow(painter, QPointF(w * 0.44, h * 1.18), unit * 0.58, palette.glowC);

    // 3. 顶部极淡的受光，制造拱形高光
    QLinearGradient topLight(0.0, 0.0, 0.0, h * 0.45);
    const QColor light = QColor(255, 255, 255, 11);
    topLight.setColorAt(0.0, light);
    topLight.setColorAt(1.0, Qt::transparent);
    painter.fillRect(QRectF(0, 0, w, h * 0.45), topLight);

    // 4. 边缘压暗，让内容区更聚焦
    QRadialGradient vignette(QPointF(w * 0.5, h * 0.45), qMax(w, h) * 0.75);
    vignette.setColorAt(0.55, Qt::transparent);
    vignette.setColorAt(1.0, QColor(0, 0, 0, 96));
    painter.fillRect(QRectF(0, 0, w, h), vignette);

    m_cacheSize = size();
    m_cacheValid = true;
}

void Backdrop::paintEvent(QPaintEvent *)
{
    if (!m_cacheValid || m_cacheSize != size())
        rebuildCache();

    QPainter painter(this);
    painter.drawPixmap(0, 0, m_cache);
}

} // namespace dsto
