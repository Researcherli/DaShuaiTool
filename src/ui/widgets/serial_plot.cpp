#include "serial_plot.h"

#include <QPainter>
#include <QPainterPath>

namespace dsto {
namespace {

const QColor kColors[] = {QColor(0x0B, 0x84, 0xCC), QColor(0xC8, 0x2E, 0x39),
                          QColor(0x0B, 0x8A, 0x5F), QColor(0xB9, 0x66, 0x00),
                          QColor(0x7A, 0x4F, 0xC7), QColor(0x0E, 0x9F, 0x9F)};
constexpr int kColorCount = int(sizeof(kColors) / sizeof(kColors[0]));

} // namespace

SerialPlot::SerialPlot(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(120);
}

void SerialPlot::setMaxPoints(int points)
{
    m_maxPoints = qMax(10, points);
}

void SerialPlot::clear()
{
    m_series.clear();
    update();
}

void SerialPlot::appendValues(const QVector<double> &values)
{
    if (values.isEmpty())
        return;

    if (m_series.size() < values.size())
        m_series.resize(values.size());

    for (int i = 0; i < values.size(); ++i) {
        QVector<double> &series = m_series[i];
        series.append(values.at(i));
        if (series.size() > m_maxPoints)
            series.remove(0, series.size() - m_maxPoints);
    }

    update();
}

void SerialPlot::appendValuesBatch(const QVector<QVector<double>> &rows)
{
    if (rows.isEmpty())
        return;

    for (const QVector<double> &values : rows) {
        if (values.isEmpty())
            continue;
        if (m_series.size() < values.size())
            m_series.resize(values.size());
        for (int i = 0; i < values.size(); ++i) {
            QVector<double> &series = m_series[i];
            series.append(values.at(i));
            if (series.size() > m_maxPoints)
                series.remove(0, series.size() - m_maxPoints);
        }
    }

    update();
}

void SerialPlot::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF area = QRectF(rect()).adjusted(42, 16, -16, -26);

    bool hasData = false;
    double minValue = 0.0;
    double maxValue = 1.0;
    bool first = true;

    for (const QVector<double> &series : m_series) {
        for (double value : series) {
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
        painter.setPen(QColor(0x6E, 0x71, 0x76));
        painter.drawText(rect(), Qt::AlignCenter,
                         QStringLiteral("等待数据：收到形如 1,2,3 的行后自动绘图"));
        return;
    }

    if (qFuzzyCompare(minValue, maxValue)) {
        minValue -= 1.0;
        maxValue += 1.0;
    } else {
        const double padding = (maxValue - minValue) * 0.08;
        minValue -= padding;
        maxValue += padding;
    }

    // 网格
    painter.setPen(QPen(QColor(0, 0, 0, 16), 1.0));
    for (int i = 0; i <= 4; ++i) {
        const double y = area.top() + area.height() * i / 4.0;
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
    }

    // 曲线：按像素宽度降采样，数据再多绘制点数也不超过窗口宽度
    const int pixelWidth = qMax(1, int(area.width()));
    for (int s = 0; s < m_series.size(); ++s) {
        const QVector<double> &series = m_series.at(s);
        if (series.size() < 2)
            continue;

        const int step = qMax(1, series.size() / pixelWidth);
        QPainterPath path;
        for (int i = 0; i < series.size(); i += step) {
            const double x = area.left() + area.width() * i / double(series.size() - 1);
            const double normalized = (series.at(i) - minValue) / (maxValue - minValue);
            const double y = area.bottom() - normalized * area.height();
            if (path.elementCount() == 0)
                path.moveTo(x, y);
            else
                path.lineTo(x, y);
        }

        const int last = series.size() - 1;
        const double lastX = area.left() + area.width() * last / double(series.size() - 1);
        const double lastY = area.bottom()
                           - (series.at(last) - minValue) / (maxValue - minValue) * area.height();
        path.lineTo(lastX, lastY);

        QColor color = kColors[s % kColorCount];
        painter.setPen(QPen(color, 1.6));
        painter.drawPath(path);
    }

    // 图例
    painter.setPen(Qt::NoPen);
    int legendX = int(area.left()) + 4;
    for (int s = 0; s < m_series.size(); ++s) {
        if (m_series.at(s).isEmpty())
            continue;
        QColor color = kColors[s % kColorCount];
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(legendX, 4, 10, 10), 2, 2);
        painter.setPen(QColor(0x4A, 0x4D, 0x52));
        painter.drawText(QPointF(legendX + 14, 13), QStringLiteral("CH%1").arg(s + 1));
        painter.setPen(Qt::NoPen);
        legendX += 52;
    }
}

} // namespace dsto
