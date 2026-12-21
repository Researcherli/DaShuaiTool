#include "serial_plot.h"

#include "app/theme.h"

#include <QPainter>
#include <QPainterPath>
#include <QVariant>

#include <cmath>

namespace dsto {
namespace {

const QColor kColors[] = {QColor(0x0B, 0x84, 0xCC), QColor(0xC8, 0x2E, 0x39),
                          QColor(0x0B, 0x8A, 0x5F), QColor(0xB9, 0x66, 0x00),
                          QColor(0x7A, 0x4F, 0xC7), QColor(0x0E, 0x9F, 0x9F),
                          QColor(0xB3, 0x2D, 0x7A), QColor(0x5A, 0x64, 0x00)};
const QColor kColorsDark[] = {QColor(0x4C, 0xC2, 0xFF), QColor(0xFF, 0x6B, 0x7A),
                               QColor(0x43, 0xD9, 0xA3), QColor(0xF5, 0xB9, 0x55),
                               QColor(0xA7, 0x8B, 0xFA), QColor(0x22, 0xD3, 0xEE),
                               QColor(0xF4, 0x72, 0xB6), QColor(0xA3, 0xE6, 0x35)};
constexpr int kColorCount = int(sizeof(kColors) / sizeof(kColors[0]));

/// 最多画 8 条曲线，避免一行几百个数把图挤爆
constexpr int kMaxChannels = 8;

QString formatTick(double value)
{
    const double magnitude = std::fabs(value);
    if (magnitude >= 1000.0)
        return QString::number(value, 'g', 5);
    if (magnitude >= 1.0)
        return QString::number(value, 'f', 2);
    if (magnitude == 0.0)
        return QStringLiteral("0");
    return QString::number(value, 'g', 3);
}

} // namespace

SerialPlot::SerialPlot(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(120);
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void SerialPlot::setSeriesNames(const QStringList &names)
{
    setProperty("dstoSeriesNames", names);
    update();
}

void SerialPlot::setPlaceholder(const QString &text)
{
    setProperty("dstoPlaceholder", text);
    update();
}

void SerialPlot::setMaxPoints(int points)
{
    m_maxPoints = qMax(10, points);
    for (QVector<double> &series : m_series) {
        if (series.size() > m_maxPoints)
            series.remove(0, series.size() - m_maxPoints);
    }
    update();
}

void SerialPlot::clear()
{
    m_series.clear();
    m_samples = 0;
    update();
}

void SerialPlot::appendValues(const QVector<double> &values)
{
    appendValuesBatch({values});
}

void SerialPlot::appendValuesBatch(const QVector<QVector<double>> &rows)
{
    if (rows.isEmpty())
        return;

    foreach (const QVector<double> &values, rows) {
        if (values.isEmpty())
            continue;

        const int channels = qMin(values.size(), kMaxChannels);
        if (m_series.size() < channels)
            m_series.resize(channels);

        for (int i = 0; i < channels; ++i) {
            const double value = values.at(i);
            if (!std::isfinite(value))
                continue;
            QVector<double> &series = m_series[i];
            series.append(value);
            if (series.size() > m_maxPoints)
                series.remove(0, series.size() - m_maxPoints);
        }
        ++m_samples;
    }

    update();
}

void SerialPlot::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;
    const QColor *colors = dark ? kColorsDark : kColors;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF panel = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath panelPath;
    panelPath.addRoundedRect(panel, 12.0, 12.0);
    painter.fillPath(panelPath, dark ? QColor(7, 10, 17, 200) : QColor(255, 255, 255));
    painter.setPen(QPen(palette.border, 1.0));
    painter.drawPath(panelPath);

    const QRectF area = QRectF(rect()).adjusted(54, 16, -14, -30);

    bool hasData = false;
    double minValue = 0.0;
    double maxValue = 1.0;
    bool first = true;
    int points = 0;

    for (const QVector<double> &series : m_series) {
        for (double value : series) {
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
        points = qMax(points, series.size());
    }

    if (!hasData) {
        painter.setPen(palette.textFaint);
        const QString placeholder = property("dstoPlaceholder").toString();
        painter.drawText(rect(), Qt::AlignCenter,
                         placeholder.isEmpty()
                             ? QStringLiteral("等待数据：收到形如 1,2,3 的行后自动绘图")
                             : placeholder);
        return;
    }

    double span = maxValue - minValue;
    if (span <= 1e-9) {
        minValue -= 1.0;
        maxValue += 1.0;
        span = maxValue - minValue;
    } else {
        const double padding = span * 0.08;
        minValue -= padding;
        maxValue += padding;
        span = maxValue - minValue;
    }

    const QFont tickFont = uiFont(10);
    painter.setFont(tickFont);
    const QFontMetrics metrics(tickFont);

    // 网格 + Y 轴刻度值
    const QColor gridColor = Theme::withAlpha(palette.border, dark ? 1.0 : 0.9);
    for (int i = 0; i <= 4; ++i) {
        const double ratio = i / 4.0;
        const double y = area.top() + area.height() * ratio;
        painter.setPen(QPen(gridColor, 1.0));
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));

        const double value = maxValue - span * ratio;
        painter.setPen(palette.textFaint);
        const QRectF labelRect(0, y - metrics.height() / 2.0, area.left() - 6,
                               metrics.height());
        painter.drawText(labelRect, Qt::AlignRight | Qt::AlignVCenter, formatTick(value));
    }

    // X 轴：样本序号
    painter.setPen(palette.textFaint);
    painter.drawText(QRectF(area.left(), area.bottom() + 6, area.width(), 18),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("第 1 点"));
    painter.drawText(QRectF(area.left(), area.bottom() + 6, area.width(), 18),
                     Qt::AlignRight | Qt::AlignVCenter,
                     QStringLiteral("第 %1 点").arg(points));

    // 曲线：按像素桶做 min/max 聚合，保尖峰又不超绘制预算
    const int pixelWidth = qMax(1, int(area.width()));
    for (int s = 0; s < m_series.size(); ++s) {
        const QVector<double> &series = m_series.at(s);
        if (series.isEmpty())
            continue;
        if (series.size() < 2) {
            const double normalized = (series.first() - minValue) / span;
            const QPointF point(area.left(), area.bottom() - normalized * area.height());
            painter.setPen(Qt::NoPen);
            painter.setBrush(colors[s % kColorCount]);
            painter.drawEllipse(point, 2.5, 2.5);
            painter.setBrush(Qt::NoBrush);
            continue;
        }

        const double perPoint = area.width() / double(series.size() - 1);
        QPainterPath path;
        bool started = false;

        if (series.size() <= pixelWidth * 2) {
            for (int i = 0; i < series.size(); ++i) {
                const double x = area.left() + perPoint * i;
                const double y = area.bottom()
                                 - (series.at(i) - minValue) / span * area.height();
                if (!started) {
                    path.moveTo(x, y);
                    started = true;
                } else {
                    path.lineTo(x, y);
                }
            }
        } else {
            const int bucket = qMax(1, series.size() / pixelWidth);
            for (int start = 0; start < series.size(); start += bucket) {
                const int end = qMin(series.size(), start + bucket);
                double low = series.at(start);
                double high = low;
                for (int i = start + 1; i < end; ++i) {
                    low = qMin(low, series.at(i));
                    high = qMax(high, series.at(i));
                }
                const double x = area.left() + perPoint * (start + (end - start - 1) / 2.0);
                const double yLow = area.bottom() - (low - minValue) / span * area.height();
                const double yHigh = area.bottom() - (high - minValue) / span * area.height();
                if (!started) {
                    path.moveTo(x, yLow);
                    started = true;
                } else {
                    path.lineTo(x, yLow);
                }
                if (high != low)
                    path.lineTo(x, yHigh);
            }
        }

        painter.setPen(QPen(colors[s % kColorCount], 1.6));
        painter.drawPath(path);
    }

    // 图例：通道名 + 最新值
    const QStringList names = property("dstoSeriesNames").toStringList();
    painter.setPen(Qt::NoPen);
    int legendX = int(area.left()) + 4;
    for (int s = 0; s < m_series.size(); ++s) {
        const QVector<double> &series = m_series.at(s);
        if (series.isEmpty())
            continue;
        const QColor color = colors[s % kColorCount];
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(legendX, 4, 10, 10), 2, 2);
        painter.setPen(palette.textMuted);
        const QString name = (s < names.size() && !names.at(s).isEmpty())
                                 ? names.at(s)
                                 : QStringLiteral("CH%1").arg(s + 1);
        const QString text = QStringLiteral("%1 %2").arg(name, formatTick(series.last()));
        painter.drawText(QPointF(legendX + 14, 13), text);
        painter.setPen(Qt::NoPen);
        legendX += 18 + metrics.horizontalAdvance(text);
    }
}

} // namespace dsto
