#include "charge_wave_plot.h"

#include "app/theme.h"

#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QWheelEvent>

#include <cmath>

namespace dsto {
namespace {

const double kXZoomLevels[] = {0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0};
constexpr int kXZoomLevelCount = int(sizeof(kXZoomLevels) / sizeof(kXZoomLevels[0]));

// Y 轴独立档位：相邻档位不超过 2.1 倍，配合 1/2/5/10 刻度步进，
// 任意量程都能通过 Ctrl+滚轮缩小到 5V/格。
const double kYZoomLevels[] = {0.00005, 0.0001, 0.0002, 0.0004, 0.0008, 0.0015,
                               0.003,   0.006,  0.0125, 0.025,  0.05,   0.1,
                               0.2,     0.4,    0.75,   1.0,    1.5,    2.0,
                               3.0,     4.0,    6.0,    8.0};
constexpr int kYZoomLevelCount = int(sizeof(kYZoomLevels) / sizeof(kYZoomLevels[0]));

QString formatAxisValue(double value)
{
    if (std::fabs(value - std::round(value)) < 0.05)
        return QString::number(qint64(std::llround(value)));
    return QString::number(value, 'f', 1);
}

double niceStep(double raw)
{
    if (raw <= 0.0)
        return 1.0;
    const double exponent = std::floor(std::log10(raw));
    const double base = std::pow(10.0, exponent);
    const double fraction = raw / base;
    double factor = 10.0;
    if (fraction <= 1.5)
        factor = 1.0;
    else if (fraction <= 3.5)
        factor = 2.0;
    else if (fraction <= 7.5)
        factor = 5.0;
    return factor * base;
}

} // namespace

ChargeWavePlot::ChargeWavePlot(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void ChargeWavePlot::setChannels(const QStringList &names)
{
    m_names = names;
    m_series.clear();
    m_series.resize(qBound(0, names.size(), 8));
    for (QVector<double> &series : m_series)
        series.reserve(m_maxPoints + 32);
    m_samples = 0;

    const bool zoomWasChanged = isZoomed();
    m_zoomX = 1.0;
    m_zoomY = 1.0;
    syncViewPoints();
    update();
    if (zoomWasChanged)
        emit zoomChanged();
}

void ChargeWavePlot::setPlaceholder(const QString &text)
{
    m_placeholder = text;
    update();
}

void ChargeWavePlot::setMaxPoints(int points)
{
    m_maxPoints = qMax(20, points);
    if (m_baseViewPoints > m_maxPoints)
        m_baseViewPoints = m_maxPoints;
    syncViewPoints();
    for (QVector<double> &series : m_series) {
        if (series.size() > m_maxPoints)
            series.remove(0, series.size() - m_maxPoints);
    }
    update();
}

void ChargeWavePlot::setPeriodMs(quint16 periodMs)
{
    if (periodMs == 0 || periodMs == m_periodMs)
        return;
    m_periodMs = periodMs;
    update();
}

void ChargeWavePlot::syncViewPoints()
{
    const int points = int(std::lround(double(m_baseViewPoints) / m_zoomX));
    m_viewPoints = qBound(20, points, m_maxPoints);
}

void ChargeWavePlot::clearData()
{
    for (QVector<double> &series : m_series)
        series.clear();
    m_samples = 0;
    update();
}

void ChargeWavePlot::appendBatch(int channels, const QVector<quint16> &interleavedValues)
{
    const int channelCount = qBound(1, channels, 8);
    if (interleavedValues.isEmpty())
        return;

    const int frames = interleavedValues.size() / channelCount;
    if (frames <= 0)
        return;

    if (m_series.size() != channelCount)
        m_series.resize(channelCount);

    const int capacity = m_maxPoints + 32;
    for (QVector<double> &series : m_series) {
        if (series.capacity() < capacity)
            series.reserve(capacity);
    }

    for (int frame = 0; frame < frames; ++frame) {
        const int base = frame * channelCount;
        for (int channel = 0; channel < channelCount; ++channel)
            m_series[channel].append(double(interleavedValues.at(base + channel)));
    }

    for (QVector<double> &series : m_series) {
        if (series.size() > m_maxPoints)
            series.remove(0, series.size() - m_maxPoints);
    }
    m_samples += frames;
    update();
}

double ChargeWavePlot::latestValue(int channel) const
{
    if (channel < 0 || channel >= m_series.size() || m_series.at(channel).isEmpty())
        return 0.0;
    return m_series.at(channel).last();
}

QColor ChargeWavePlot::seriesColor(int channel) const
{
    const bool dark = Theme::instance().isDark();
    const QString name = channel < m_names.size() ? m_names.at(channel).toUpper() : QString();
    if (name.contains(QStringLiteral("VBUS")))
        return dark ? QColor(0x4C, 0xC3, 0xFF) : QColor(0x0B, 0x84, 0xCC);
    if (name == QLatin1String("CC1"))
        return dark ? QColor(0xF6, 0xB8, 0x4C) : QColor(0xB9, 0x66, 0x00);
    if (name == QLatin1String("CC2"))
        return dark ? QColor(0x3E, 0xD9, 0xA0) : QColor(0x0B, 0x8A, 0x5F);
    if (name == QLatin1String("D+"))
        return dark ? QColor(0xA7, 0x8B, 0xFA) : QColor(0x7A, 0x4F, 0xC7);
    if (name == QLatin1String("D-"))
        return dark ? QColor(0xFB, 0x71, 0x85) : QColor(0xC8, 0x2E, 0x39);
    return dark ? QColor(0x38, 0xBD, 0xF8) : QColor(0x0B, 0x84, 0xCC);
}

bool ChargeWavePlot::zoomXIn()
{
    for (double level : kXZoomLevels) {
        if (level > m_zoomX + 1e-6) {
            m_zoomX = level;
            syncViewPoints();
            update();
            emit zoomChanged();
            return true;
        }
    }
    return false;
}

bool ChargeWavePlot::zoomXOut()
{
    for (int i = kXZoomLevelCount - 1; i >= 0; --i) {
        if (kXZoomLevels[i] < m_zoomX - 1e-6) {
            m_zoomX = kXZoomLevels[i];
            syncViewPoints();
            update();
            emit zoomChanged();
            return true;
        }
    }
    return false;
}

bool ChargeWavePlot::zoomYIn()
{
    for (double level : kYZoomLevels) {
        if (level > m_zoomY + 1e-6) {
            m_zoomY = level;
            update();
            emit zoomChanged();
            return true;
        }
    }
    return false;
}

bool ChargeWavePlot::zoomYOut()
{
    for (int i = kYZoomLevelCount - 1; i >= 0; --i) {
        if (kYZoomLevels[i] < m_zoomY - 1e-6) {
            m_zoomY = kYZoomLevels[i];
            update();
            emit zoomChanged();
            return true;
        }
    }
    return false;
}

bool ChargeWavePlot::resetZoom()
{
    if (!isZoomed())
        return false;
    m_zoomX = 1.0;
    m_zoomY = 1.0;
    syncViewPoints();
    update();
    emit zoomChanged();
    return true;
}

void ChargeWavePlot::wheelEvent(QWheelEvent *event)
{
    const int delta = event->angleDelta().y();
    if (delta == 0 || !event->modifiers().testFlag(Qt::ControlModifier)) {
        event->ignore();
        return;
    }
    if (m_zoomAxis == ZoomAxis::Y) {
        if (delta > 0)
            zoomYIn();
        else
            zoomYOut();
    } else {
        if (delta > 0)
            zoomXIn();
        else
            zoomXOut();
    }
    event->accept();
}

void ChargeWavePlot::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        resetZoom();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void ChargeWavePlot::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = Theme::instance().isDark();

    const QColor panel = dark ? QColor(0x0C, 0x12, 0x1D) : QColor(0xFA, 0xFB, 0xFD);
    const QColor gridMajor = dark ? QColor(255, 255, 255, 30) : QColor(12, 16, 26, 24);
    const QColor gridMinor = dark ? QColor(255, 255, 255, 14) : QColor(12, 16, 26, 12);
    const QColor borderColor = dark ? QColor(255, 255, 255, 42) : palette.borderStrong;
    const QColor axisText = dark ? QColor(0xAC, 0xB8, 0xCA) : palette.textMuted;
    const QColor legendText = dark ? QColor(0xE6, 0xEC, 0xF6) : palette.textMuted;

    QPainter painter(this);
    painter.fillRect(rect(), panel);

    const QRectF outer = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(borderColor, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(outer, 12.0, 12.0);

    const QFont labelFont = uiFont(10);
    const QFont legendFont = uiFont(11, QFont::Medium);
    const QFontMetrics labelMetrics(labelFont);
    const QFontMetrics legendMetrics(legendFont);
    painter.setRenderHint(QPainter::Antialiasing, false);

    // ------------------------------------------------------------ 顶部图例与单位
    int legendX = 16;
    const int legendY = 14;
    for (int s = 0; s < m_series.size(); ++s) {
        const QColor color = seriesColor(s);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(legendX, legendY, 10, 10), 3.0, 3.0);
        painter.setPen(legendText);
        painter.setFont(legendFont);
        const QString name =
            s < m_names.size() && !m_names.at(s).isEmpty()
                ? m_names.at(s)
                : QStringLiteral("CH%1").arg(s + 1);
        painter.drawText(QPointF(legendX + 16, legendY + 9), name);
        legendX += 26 + legendMetrics.horizontalAdvance(name);
    }

    painter.setFont(labelFont);
    painter.setPen(axisText);
    painter.drawText(QRectF(outer.left(), 9, outer.width() - 16, 16),
                     Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("mV"));

    const QRectF area = QRectF(rect()).adjusted(64.0, 42.0, -18.0, -30.0);
    if (area.width() < 40.0 || area.height() < 40.0)
        return;

    bool hasData = false;
    double minValue = 0.0;
    double maxValue = 1.0;
    bool first = true;
    for (const QVector<double> &series : m_series) {
        const int count = series.size();
        const int visible = qMin(count, m_viewPoints);
        for (int i = count - visible; i < count; ++i) {
            const double value = series.at(i);
            if (!std::isfinite(value))
                continue;
            if (first) {
                minValue = maxValue = value;
                first = false;
            } else {
                minValue = qMin(minValue, value);
                maxValue = qMax(maxValue, value);
            }
            hasData = true;
        }
    }

    if (!hasData) {
        painter.setFont(uiFont(12));
        painter.setPen(dark ? QColor(0xBE, 0xCA, 0xDB) : palette.textMuted);
        const QString text = m_placeholder.isEmpty() ? QStringLiteral("等待数据") : m_placeholder;
        painter.drawText(area, Qt::AlignCenter | Qt::TextWordWrap, text);
        return;
    }

    // ------------------------------------------------------------ Y 轴范围
    double low = minValue;
    double high = maxValue;
    const double span = high - low;
    if (span < 1.0) {
        const double center = (low + high) * 0.5;
        const double minSpan = qMax(100.0, std::fabs(center) * 0.02);
        low = center - minSpan * 0.5;
        high = center + minSpan * 0.5;
    } else {
        const double padding = span * 0.12;
        low -= padding;
        high += padding;
    }
    if (!qFuzzyCompare(m_zoomY, 1.0)) {
        const double center = (low + high) * 0.5;
        const double range = (high - low) / m_zoomY;
        low = center - range * 0.5;
        high = center + range * 0.5;
    }
    if (minValue >= 0.0 && low < 0.0)
        low = 0.0;

    const double step = niceStep((high - low) / 4.0);
    low = std::floor(low / step) * step;
    high = std::ceil(high / step) * step;
    if (high <= low)
        high = low + step;
    const int tickCount = qBound(2, int(std::round((high - low) / step)), 8);

    // ------------------------------------------------------------ 网格与 Y 轴刻度
    painter.setFont(labelFont);
    for (int i = 0; i <= tickCount; ++i) {
        const double ratio = double(i) / double(tickCount);
        const double y = area.top() + area.height() * ratio;
        painter.setPen(QPen(i == 0 || i == tickCount ? gridMajor : gridMinor, 1.0));
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));

        const double value = high - (high - low) * ratio;
        painter.setPen(axisText);
        painter.drawText(QRectF(6.0, y - labelMetrics.height() * 0.5, area.left() - 14.0,
                                labelMetrics.height()),
                         Qt::AlignRight | Qt::AlignVCenter, formatAxisValue(value));
    }

    // 垂直网格与时间刻度（随 X 轴缩放显示当前窗口时长）
    const int xDivisions = 6;
    const double windowSeconds = m_viewPoints * double(m_periodMs) / 1000.0;
    for (int i = 0; i <= xDivisions; ++i) {
        const double ratio = double(i) / double(xDivisions);
        const double x = area.left() + area.width() * ratio;
        if (i > 0 && i < xDivisions) {
            painter.setPen(QPen(gridMinor, 1.0));
            painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        }
        if (i == 0 || i == xDivisions / 2 || i == xDivisions) {
            QString label;
            if (i == xDivisions)
                label = QStringLiteral("现在");
            else
                label = QStringLiteral("-%1s").arg(
                    QString::number(windowSeconds * (1.0 - ratio), 'g', 3));
            painter.setPen(axisText);
            if (i == 0) {
                painter.drawText(QRectF(area.left(), area.bottom() + 7.0, 88.0, 16.0),
                                 Qt::AlignLeft | Qt::AlignVCenter, label);
            } else if (i == xDivisions) {
                painter.drawText(QRectF(area.right() - 88.0, area.bottom() + 7.0, 88.0, 16.0),
                                 Qt::AlignRight | Qt::AlignVCenter, label);
            } else {
                painter.drawText(QRectF(x - 44.0, area.bottom() + 7.0, 88.0, 16.0),
                                 Qt::AlignHCenter | Qt::AlignVCenter, label);
            }
        }
    }

    // ------------------------------------------------------------ 曲线
    // 按像素列聚合折线（min/max 包络 + 线性插值），直接填列绘制，
    // 避免每帧对上千段做粗线描边/抗锯齿，Debug 构建下也能保持很低开销。
    const int pixelWidth = qMax(1, int(std::floor(area.width())));
    const int baseX = int(std::lround(area.left()));
    const double yScale = area.height() / (high - low);
    const double xStep = area.width() / double(qMax(m_viewPoints - 1, 1));
    const double topLimit = area.top();
    const double bottomLimit = area.bottom();

    for (int s = 0; s < m_series.size(); ++s) {
        const QVector<double> &series = m_series.at(s);
        const int count = series.size();
        const int visible = qMin(count, m_viewPoints);
        if (visible <= 0)
            continue;

        const int firstIndex = count - visible;
        const int startSlot = m_viewPoints - visible;
        const QColor color = seriesColor(s);

        QVector<float> colTop(pixelWidth, 1e30f);
        QVector<float> colBottom(pixelWidth, -1e30f);
        auto addY = [&](int col, double y) {
            if (col < 0 || col >= pixelWidth)
                return;
            const float value = float(y);
            if (value < colTop[col])
                colTop[col] = value;
            if (value > colBottom[col])
                colBottom[col] = value;
        };

        auto xAt = [&](int i) {
            return area.left() + double(startSlot + i) * xStep;
        };

        double xPrev = xAt(0);
        double yPrev = bottomLimit - (series.at(firstIndex) - low) * yScale;
        addY(qBound(0, int(std::floor(xPrev - area.left())), pixelWidth - 1), yPrev);

        for (int i = 1; i < visible; ++i) {
            const double xCur = xAt(i);
            const double yCur = bottomLimit - (series.at(firstIndex + i) - low) * yScale;
            const double dx = xCur - xPrev;
            if (dx > 1e-9) {
                const int c0 = qBound(0, int(std::floor(xPrev - area.left())), pixelWidth - 1);
                const int c1 = qBound(0, int(std::floor(xCur - area.left())), pixelWidth - 1);
                if (c0 == c1) {
                    addY(c0, yPrev);
                    addY(c0, yCur);
                } else {
                    for (int c = c0; c <= c1; ++c) {
                        const double colLeft = area.left() + c;
                        const double segX0 = qMax(xPrev, colLeft);
                        const double segX1 = qMin(xCur, colLeft + 1.0);
                        if (segX1 < segX0)
                            continue;
                        const double t0 = (segX0 - xPrev) / dx;
                        const double t1 = (segX1 - xPrev) / dx;
                        const double ya = yPrev + (yCur - yPrev) * t0;
                        const double yb = yPrev + (yCur - yPrev) * t1;
                        addY(c, qMin(ya, yb));
                        addY(c, qMax(ya, yb));
                    }
                }
            }
            xPrev = xCur;
            yPrev = yCur;
        }

        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        const int minTop = qMax(int(area.top()), 0);
        const int maxBottom = qMin(int(area.bottom()), height() - 1);
        for (int c = 0; c < pixelWidth; ++c) {
            if (colTop[c] > colBottom[c])
                continue;
            const int x = baseX + c;
            if (x < 0 || x >= width())
                continue;
            int top = int(std::floor(colTop[c])) - 1;
            int bottom = int(std::ceil(colBottom[c])) + 1;
            top = qBound(minTop, top, maxBottom);
            bottom = qBound(minTop, bottom, maxBottom);
            if (bottom < top)
                continue;
            painter.fillRect(x, top, 1, bottom - top + 1, color);
        }

        // 最新点高亮
        const QPointF last(xPrev, yPrev);
        QColor halo = color;
        halo.setAlpha(dark ? 80 : 55);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(halo);
        painter.drawEllipse(last, 6.0, 6.0);
        painter.setBrush(color);
        painter.drawEllipse(last, 3.2, 3.2);
        painter.setRenderHint(QPainter::Antialiasing, false);
    }
}

} // namespace dsto
