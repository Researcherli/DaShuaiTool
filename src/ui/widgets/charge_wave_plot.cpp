#include "charge_wave_plot.h"

#include "app/theme.h"

#include <QEvent>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QWheelEvent>

#include <cmath>

namespace dsto {
namespace {

constexpr int kBlockSize = 128;
constexpr int kMinViewPoints = 4;
constexpr int kInitialReservePoints = 65536;
constexpr double kZoomStep = 1.25;
constexpr double kMinZoomY = 0.00005;
constexpr double kMaxZoomY = 10000.0;

QRectF plotAreaFor(const QRect &rect)
{
    return QRectF(rect).adjusted(64.0, 42.0, -18.0, -30.0);
}

int decimalsForStep(double step)
{
    if (step <= 0.0)
        return 0;
    const double raw = -std::log10(step);
    if (raw <= 0.0)
        return 0;
    return qBound(0, int(std::ceil(raw - 1e-9)), 6);
}

QString formatAxisValue(double value, int decimals)
{
    if (std::fabs(value) < 1e-9)
        value = 0.0;
    return QString::number(value, 'f', decimals);
}

QString formatTimeSpan(double seconds)
{
    seconds = qMax(0.0, seconds);
    if (seconds < 0.0005)
        return QStringLiteral("0ms");
    if (seconds < 1.0)
        return QStringLiteral("%1ms").arg(qRound(seconds * 1000.0));
    if (seconds < 60.0) {
        QString text = QString::number(seconds, 'f', seconds < 10.0 ? 2 : 1);
        while (text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(QLatin1Char('.')))
            text.chop(1);
        return text + QLatin1Char('s');
    }
    if (seconds < 3600.0) {
        const int totalSeconds = int(std::llround(seconds));
        const int minutes = totalSeconds / 60;
        const int secs = totalSeconds % 60;
        if (secs == 0)
            return QStringLiteral("%1m").arg(minutes);
        return QStringLiteral("%1m%2s").arg(minutes).arg(secs, 2, 10, QLatin1Char('0'));
    }
    const int totalMinutes = int(std::llround(seconds / 60.0));
    const int hours = totalMinutes / 60;
    const int minutes = totalMinutes % 60;
    if (minutes == 0)
        return QStringLiteral("%1h").arg(hours);
    return QStringLiteral("%1h%2m").arg(hours).arg(minutes, 2, 10, QLatin1Char('0'));
}

QString formatRelativeTime(double seconds)
{
    if (std::fabs(seconds) < 0.0005)
        return QStringLiteral("0.000s");
    return QStringLiteral("%1s").arg(QString::number(seconds, 'f', 3));
}

QString formatDeltaTime(double seconds)
{
    const double ms = qMax(0.0, seconds * 1000.0);
    if (ms < 999.95) {
        if (std::fabs(ms - std::round(ms)) < 0.05)
            return QStringLiteral("%1 ms").arg(qRound(ms));
        return QStringLiteral("%1 ms").arg(QString::number(ms, 'f', 1));
    }
    return QStringLiteral("%1 s").arg(QString::number(seconds, 'f', 3));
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
    setMouseTracking(true);
    setCursor(Qt::OpenHandCursor);
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void ChargeWavePlot::setChannels(const QStringList &names)
{
    const bool wasChanged = isZoomed() || m_viewEndOffset > 0;
    m_names = names;
    m_channels.clear();
    m_channels.resize(qBound(0, names.size(), 8));
    for (ChannelData &channel : m_channels)
        channel.values.reserve(kInitialReservePoints);
    m_samples = 0;
    m_viewEndOffset = 0;
    m_zoomX = 1.0;
    m_zoomY = 1.0;
    m_hasGeometry = false;
    m_mouseInside = false;
    m_pressed = false;
    m_pressMoved = false;
    m_dragging = false;
    clearMeasurements();
    syncViewPoints();
    update();
    if (wasChanged)
        emit zoomChanged();
}

void ChargeWavePlot::setPlaceholder(const QString &text)
{
    m_placeholder = text;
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
    const int maxView = qMax(m_baseViewPoints, m_samples);
    const double minZoom = double(m_baseViewPoints) / double(qMax(1, maxView));
    const double maxZoom = double(m_baseViewPoints) / double(kMinViewPoints);
    m_zoomX = qBound(minZoom, m_zoomX, maxZoom);
    const int desired = int(std::lround(double(m_baseViewPoints) / m_zoomX));
    m_viewPoints = qBound(kMinViewPoints, desired, maxView);
    const int maxOffset = qMax(0, m_samples - m_viewPoints);
    m_viewEndOffset = qBound(0, m_viewEndOffset, maxOffset);
}

void ChargeWavePlot::clearData()
{
    const double oldZoomX = m_zoomX;
    for (ChannelData &channel : m_channels) {
        channel.values.clear();
        channel.blockMin.clear();
        channel.blockMax.clear();
    }
    m_samples = 0;
    m_viewEndOffset = 0;
    m_hasGeometry = false;
    m_mouseInside = false;
    m_pressed = false;
    m_pressMoved = false;
    m_dragging = false;
    clearMeasurements();
    syncViewPoints();
    update();
    if (std::fabs(oldZoomX - m_zoomX) > 1e-9)
        emit zoomChanged();
}

void ChargeWavePlot::rebuildChannelBlocks(ChannelData &channel, int firstSample)
{
    const int total = channel.values.size();
    if (total <= 0) {
        channel.blockMin.clear();
        channel.blockMax.clear();
        return;
    }
    const int blockCount = (total + kBlockSize - 1) / kBlockSize;
    if (channel.blockMin.size() != blockCount) {
        channel.blockMin.resize(blockCount);
        channel.blockMax.resize(blockCount);
    }
    const int firstBlock = qMax(0, firstSample / kBlockSize);
    for (int block = firstBlock; block < blockCount; ++block) {
        const int start = block * kBlockSize;
        const int end = qMin(start + kBlockSize, total);
        quint16 mn = channel.values.at(start);
        quint16 mx = mn;
        for (int i = start + 1; i < end; ++i) {
            const quint16 value = channel.values.at(i);
            if (value < mn)
                mn = value;
            else if (value > mx)
                mx = value;
        }
        channel.blockMin[block] = mn;
        channel.blockMax[block] = mx;
    }
}

void ChargeWavePlot::rangeMinMax(const ChannelData &channel, int start, int end, quint16 &minOut,
                                 quint16 &maxOut) const
{
    const int count = channel.values.size();
    start = qBound(0, start, count);
    end = qBound(start, end, count);
    if (start >= end) {
        minOut = 0;
        maxOut = 0;
        return;
    }
    quint16 mn = 65535;
    quint16 mx = 0;
    int i = start;
    while (i < end && (i % kBlockSize) != 0) {
        const quint16 value = channel.values.at(i++);
        if (value < mn)
            mn = value;
        if (value > mx)
            mx = value;
    }
    while (i + kBlockSize <= end) {
        const int block = i / kBlockSize;
        const quint16 blockMin = channel.blockMin.at(block);
        const quint16 blockMax = channel.blockMax.at(block);
        if (blockMin < mn)
            mn = blockMin;
        if (blockMax > mx)
            mx = blockMax;
        i += kBlockSize;
    }
    while (i < end) {
        const quint16 value = channel.values.at(i++);
        if (value < mn)
            mn = value;
        if (value > mx)
            mx = value;
    }
    minOut = mn;
    maxOut = mx;
}

void ChargeWavePlot::appendBatch(int channels, const QVector<quint16> &interleavedValues)
{
    const int channelCount = qBound(1, channels, 8);
    if (interleavedValues.isEmpty())
        return;
    const int frames = interleavedValues.size() / channelCount;
    if (frames <= 0)
        return;

    if (m_channels.size() != channelCount) {
        m_channels.clear();
        m_channels.resize(channelCount);
        for (ChannelData &channel : m_channels)
            channel.values.reserve(kInitialReservePoints);
        m_samples = 0;
        m_viewEndOffset = 0;
    }

    const int oldSampleCount = m_samples;
    for (int channel = 0; channel < channelCount; ++channel) {
        ChannelData &data = m_channels[channel];
        const int oldSize = data.values.size();
        data.values.resize(oldSize + frames);
        for (int frame = 0; frame < frames; ++frame)
            data.values[oldSize + frame] = interleavedValues.at(frame * channelCount + channel);
        rebuildChannelBlocks(data, oldSampleCount);
    }
    if (m_viewEndOffset > 0)
        m_viewEndOffset += frames;
    m_samples = oldSampleCount + frames;
    syncViewPoints();
    update();
}

double ChargeWavePlot::latestValue(int channel) const
{
    if (channel < 0 || channel >= m_channels.size() || m_channels.at(channel).values.isEmpty())
        return 0.0;
    return double(m_channels.at(channel).values.last());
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

QString ChargeWavePlot::channelName(int channel) const
{
    if (channel >= 0 && channel < m_names.size() && !m_names.at(channel).isEmpty())
        return m_names.at(channel);
    return QStringLiteral("CH%1").arg(channel + 1);
}

void ChargeWavePlot::clearMeasurements()
{
    m_measureA = MeasurePoint{};
    m_measureB = MeasurePoint{};
}

bool ChargeWavePlot::hitTestWave(const QPointF &pos, bool requireNear, WaveHit &hit) const
{
    hit = WaveHit{};
    if (!m_hasGeometry || m_lastStartIndex >= m_lastEndIndex || m_lastXStep <= 0.0
        || m_channels.isEmpty())
        return false;

    const int visible = m_lastEndIndex - m_lastStartIndex;
    if (visible <= 0)
        return false;

    const double relX = pos.x() - m_lastPlotArea.left();
    if (relX < -4.0 || relX > m_lastPlotArea.width() + 4.0)
        return false;
    if (pos.y() < m_lastPlotArea.top() - 12.0 || pos.y() > m_lastPlotArea.bottom() + 12.0)
        return false;

    const double yScale = m_lastPlotArea.height() / qMax(1e-9, m_lastHigh - m_lastLow);
    auto pointY = [&](double value) {
        return m_lastPlotArea.bottom() - (value - m_lastLow) * yScale;
    };
    auto sampleValue = [&](int channel, int index, double &value) {
        if (channel < 0 || channel >= m_channels.size())
            return false;
        const ChannelData &data = m_channels.at(channel);
        if (index < 0 || index >= data.values.size() || index >= m_lastEndIndex)
            return false;
        value = double(data.values.at(index));
        return true;
    };

    if (!requireNear) {
        int i = int(std::llround(relX / m_lastXStep - double(m_lastStartSlot)));
        i = qBound(0, i, visible - 1);
        const int absIndex = m_lastStartIndex + i;
        int bestChannel = -1;
        double bestDy = 1e30;
        double bestValue = 0.0;
        for (int ch = 0; ch < m_channels.size(); ++ch) {
            double value = 0.0;
            if (!sampleValue(ch, absIndex, value))
                continue;
            const double dy = std::fabs(pos.y() - pointY(value));
            if (dy < bestDy) {
                bestDy = dy;
                bestChannel = ch;
                bestValue = value;
            }
        }
        if (bestChannel < 0)
            return false;
        const double x = m_lastPlotArea.left() + double(m_lastStartSlot + i) * m_lastXStep;
        hit.valid = true;
        hit.sampleIndex = absIndex;
        hit.channel = bestChannel;
        hit.value = bestValue;
        hit.point = QPointF(x, pointY(bestValue));
        return true;
    }

    const double dataLeft = m_lastPlotArea.left() + double(m_lastStartSlot) * m_lastXStep;
    const double dataRight =
        m_lastPlotArea.left() + double(m_lastStartSlot + visible - 1) * m_lastXStep;
    if (pos.x() < dataLeft - 4.0 || pos.x() > dataRight + 4.0)
        return false;

    int bestIndex = -1;
    int bestChannel = -1;
    double bestValue = 0.0;
    double bestDy = 1e30;
    double bestX = 0.0;

    if (m_lastXStep >= 1.0) {
        const double f = qBound(0.0, relX / m_lastXStep - double(m_lastStartSlot),
                                double(visible - 1));
        const int i0 = qBound(0, int(std::floor(f)), visible - 1);
        auto distanceToSegment = [&](const QPointF &point, const QPointF &a, const QPointF &b) {
            const double abx = b.x() - a.x();
            const double aby = b.y() - a.y();
            const double len2 = abx * abx + aby * aby;
            double t = 0.0;
            if (len2 > 1e-12) {
                t = qBound(0.0, ((point.x() - a.x()) * abx + (point.y() - a.y()) * aby) / len2,
                           1.0);
            }
            const double qx = a.x() + abx * t;
            const double qy = a.y() + aby * t;
            return std::hypot(point.x() - qx, point.y() - qy);
        };
        auto considerSample = [&](int ch, int index, const QPointF &point, double distance) {
            if (distance > 12.0 || distance >= bestDy)
                return;
            bestDy = distance;
            bestIndex = index;
            bestChannel = ch;
            bestValue = 0.0;
            sampleValue(ch, index, bestValue);
            bestX = point.x();
        };
        if (visible == 1) {
            for (int ch = 0; ch < m_channels.size(); ++ch) {
                double value = 0.0;
                if (!sampleValue(ch, m_lastStartIndex, value))
                    continue;
                const QPointF point(m_lastPlotArea.left() + double(m_lastStartSlot) * m_lastXStep,
                                    pointY(value));
                considerSample(ch, m_lastStartIndex, point,
                               std::hypot(pos.x() - point.x(), pos.y() - point.y()));
            }
        } else {
            const int from = qMax(0, i0 - 1);
            const int to = qMin(visible - 2, i0 + 1);
            for (int ch = 0; ch < m_channels.size(); ++ch) {
                for (int j = from; j <= to; ++j) {
                    double v0 = 0.0;
                    double v1 = 0.0;
                    if (!sampleValue(ch, m_lastStartIndex + j, v0)
                        || !sampleValue(ch, m_lastStartIndex + j + 1, v1))
                        continue;
                    const QPointF a(m_lastPlotArea.left() + double(m_lastStartSlot + j) * m_lastXStep,
                                    pointY(v0));
                    const QPointF b(m_lastPlotArea.left()
                                        + double(m_lastStartSlot + j + 1) * m_lastXStep,
                                    pointY(v1));
                    const double distance = distanceToSegment(pos, a, b);
                    if (distance > 12.0)
                        continue;
                    const double da = std::hypot(pos.x() - a.x(), pos.y() - a.y());
                    const double db = std::hypot(pos.x() - b.x(), pos.y() - b.y());
                    if (da <= db)
                        considerSample(ch, m_lastStartIndex + j, a, distance);
                    else
                        considerSample(ch, m_lastStartIndex + j + 1, b, distance);
                }
            }
        }
    } else {
        const int pixelWidth = qMax(1, int(std::floor(m_lastPlotArea.width())));
        const int col = int(std::floor(relX));
        if (col >= 0 && col < pixelWidth) {
            const double invStep = 1.0 / m_lastXStep;
            int i0 = int(std::ceil(double(col) * invStep - double(m_lastStartSlot) - 1e-9));
            int i1 = (col == pixelWidth - 1)
                         ? visible
                         : int(std::ceil(double(col + 1) * invStep - double(m_lastStartSlot)
                                         - 1e-9));
            i0 = qBound(0, i0, visible);
            i1 = qBound(0, i1, visible);
            const int rangeStart = qMax(0, i0 - 1);
            if (i1 > rangeStart) {
                for (int ch = 0; ch < m_channels.size(); ++ch) {
                    double minY = 1e30;
                    double maxY = -1e30;
                    double closestDy = 1e30;
                    int closestIndex = -1;
                    double closestValue = 0.0;
                    for (int i = rangeStart; i < i1; ++i) {
                        double value = 0.0;
                        if (!sampleValue(ch, m_lastStartIndex + i, value))
                            continue;
                        const double y = pointY(value);
                        minY = qMin(minY, y);
                        maxY = qMax(maxY, y);
                        const double dy = std::fabs(pos.y() - y);
                        if (dy < closestDy) {
                            closestDy = dy;
                            closestIndex = m_lastStartIndex + i;
                            closestValue = value;
                        }
                    }
                    if (closestIndex < 0)
                        continue;
                    const double verticalGap =
                        pos.y() < minY ? minY - pos.y() : (pos.y() > maxY ? pos.y() - maxY : 0.0);
                    if (verticalGap <= 14.0) {
                        const double score = verticalGap * 8.0 + closestDy;
                        if (score < bestDy) {
                            bestDy = score;
                            bestIndex = closestIndex;
                            bestChannel = ch;
                            bestValue = closestValue;
                            bestX = m_lastPlotArea.left()
                                    + double(m_lastStartSlot + (closestIndex - m_lastStartIndex))
                                          * m_lastXStep;
                        }
                    }
                }
            }
        }
    }

    if (bestIndex < 0)
        return false;
    hit.valid = true;
    hit.sampleIndex = bestIndex;
    hit.channel = bestChannel;
    hit.value = bestValue;
    hit.point = QPointF(bestX, pointY(bestValue));
    return true;
}

void ChargeWavePlot::handleMeasureClick(const QPointF &pos)
{
    WaveHit hit;
    if (!hitTestWave(pos, false, hit))
        return;
    if (!m_measureA.valid || (m_measureA.valid && m_measureB.valid)) {
        m_measureA = MeasurePoint{};
        m_measureA.valid = true;
        m_measureA.sampleIndex = hit.sampleIndex;
        m_measureA.channel = hit.channel;
        m_measureB = MeasurePoint{};
    } else {
        m_measureB = MeasurePoint{};
        m_measureB.valid = true;
        m_measureB.sampleIndex = hit.sampleIndex;
        m_measureB.channel = hit.channel;
    }
    update();
}

bool ChargeWavePlot::isZoomed() const
{
    return std::fabs(m_zoomX - 1.0) > 1e-6 || std::fabs(m_zoomY - 1.0) > 1e-6;
}

bool ChargeWavePlot::zoomXBy(double factor, double anchorRatio)
{
    if (!(factor > 0.0) || !std::isfinite(factor))
        return false;
    const int maxView = qMax(m_baseViewPoints, m_samples);
    const double minZoom = double(m_baseViewPoints) / double(qMax(1, maxView));
    const double maxZoom = double(m_baseViewPoints) / double(kMinViewPoints);
    const double oldZoom = m_zoomX;
    const int oldView = m_viewPoints;
    const int oldOffset = m_viewEndOffset;
    const double newZoom = qBound(minZoom, oldZoom * factor, maxZoom);

    const double ratio = qBound(0.0, anchorRatio, 1.0);
    const double anchorTimeOffset = double(oldOffset)
                                    + (1.0 - ratio) * double(qMax(0, oldView - 1));
    const int newView = qBound(
        kMinViewPoints,
        int(std::lround(double(m_baseViewPoints) / newZoom)),
        maxView);
    const int newMaxOffset = qMax(0, m_samples - newView);
    const int newOffset = qBound(
        0,
        int(std::lround(anchorTimeOffset - (1.0 - ratio) * double(qMax(0, newView - 1)))),
        newMaxOffset);
    if (std::fabs(newZoom - oldZoom) < 1e-9 && newView == oldView && newOffset == oldOffset)
        return false;

    m_zoomX = newZoom;
    m_viewPoints = newView;
    m_viewEndOffset = newOffset;
    update();
    emit zoomChanged();
    return true;
}

bool ChargeWavePlot::zoomYBy(double factor)
{
    if (!(factor > 0.0) || !std::isfinite(factor))
        return false;
    const double oldZoom = m_zoomY;
    const double newZoom = qBound(kMinZoomY, oldZoom * factor, kMaxZoomY);
    if (std::fabs(newZoom - oldZoom) <= 1e-9 * qMax(1.0, oldZoom))
        return false;
    m_zoomY = newZoom;
    update();
    emit zoomChanged();
    return true;
}

bool ChargeWavePlot::zoomXIn()
{
    return zoomXBy(kZoomStep, 1.0);
}

bool ChargeWavePlot::zoomXOut()
{
    return zoomXBy(1.0 / kZoomStep, 1.0);
}

bool ChargeWavePlot::zoomYIn()
{
    return zoomYBy(kZoomStep);
}

bool ChargeWavePlot::zoomYOut()
{
    return zoomYBy(1.0 / kZoomStep);
}

bool ChargeWavePlot::fitAll()
{
    const int maxView = qMax(m_baseViewPoints, m_samples);
    const double targetZoomX = double(m_baseViewPoints) / double(maxView);
    const bool changed = std::fabs(m_zoomX - targetZoomX) > 1e-9
                         || std::fabs(m_zoomY - 1.0) > 1e-6 || m_viewEndOffset != 0;
    if (!changed)
        return false;
    m_zoomX = targetZoomX;
    m_zoomY = 1.0;
    m_viewEndOffset = 0;
    syncViewPoints();
    update();
    emit zoomChanged();
    return true;
}

bool ChargeWavePlot::resetZoom()
{
    if (!isZoomed() && m_viewEndOffset == 0)
        return false;
    m_zoomX = 1.0;
    m_zoomY = 1.0;
    m_viewEndOffset = 0;
    syncViewPoints();
    update();
    emit zoomChanged();
    return true;
}

bool ChargeWavePlot::setViewEndOffset(int offset)
{
    const int maxOffset = qMax(0, m_samples - m_viewPoints);
    const int clamped = qBound(0, offset, maxOffset);
    if (clamped == m_viewEndOffset)
        return false;
    m_viewEndOffset = clamped;
    update();
    emit zoomChanged();
    return true;
}

void ChargeWavePlot::wheelEvent(QWheelEvent *event)
{
    const QPoint angle = event->angleDelta();
    if (angle.y() == 0) {
        if (angle.x() != 0 && m_samples > m_viewPoints) {
            const double steps = double(angle.x()) / 120.0;
            const int panPoints = int(std::lround(double(m_viewPoints) * 0.12 * steps));
            if (panPoints != 0 && setViewEndOffset(m_viewEndOffset + panPoints)) {
                event->accept();
                return;
            }
        }
        event->ignore();
        return;
    }

    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        const double steps = double(angle.y()) / 120.0;
        const double factor = std::pow(kZoomStep, steps);
        if (m_zoomAxis == ZoomAxis::Y) {
            zoomYBy(factor);
        } else {
            const QRectF area = plotAreaFor(rect());
            const double ratio = qBound(
                0.0,
                (event->position().x() - area.left()) / qMax(1.0, area.width()),
                1.0);
            zoomXBy(factor, ratio);
        }
        event->accept();
        return;
    }

    if (m_samples > m_viewPoints) {
        const double steps = double(angle.y()) / 120.0;
        const int panPoints = int(std::lround(double(m_viewPoints) * 0.12 * steps));
        if (panPoints != 0 && setViewEndOffset(m_viewEndOffset + panPoints)) {
            event->accept();
            return;
        }
    }
    event->ignore();
}

void ChargeWavePlot::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::RightButton) {
        clearMeasurements();
        update();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && m_samples > 0 && m_hasGeometry
        && m_lastPlotArea.contains(event->position())) {
        m_pressed = true;
        m_pressMoved = false;
        m_dragging = false;
        m_pressPos = event->position();
        m_dragStartX = m_pressPos.x();
        m_dragStartOffset = m_viewEndOffset;
        m_mousePos = m_pressPos;
        m_mouseInside = true;
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void ChargeWavePlot::mouseMoveEvent(QMouseEvent *event)
{
    m_mousePos = event->position();
    m_mouseInside = rect().contains(event->position().toPoint());
    if (m_pressed) {
        if (!m_dragging) {
            const QPointF delta = event->position() - m_pressPos;
            if (std::hypot(delta.x(), delta.y()) > 4.0) {
                m_pressMoved = true;
                if (m_samples > m_viewPoints) {
                    m_dragging = true;
                    setCursor(Qt::ClosedHandCursor);
                }
            }
        }
        if (m_dragging) {
            const QRectF area = m_hasGeometry ? m_lastPlotArea : plotAreaFor(rect());
            const double xStep = area.width() / double(qMax(1, m_viewPoints - 1));
            if (xStep > 0.0) {
                const double dx = event->position().x() - m_dragStartX;
                const int delta = int(std::llround(dx / xStep));
                setViewEndOffset(m_dragStartOffset + delta);
            }
        }
        update();
        event->accept();
        return;
    }
    update();
    QWidget::mouseMoveEvent(event);
}

void ChargeWavePlot::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && (m_pressed || m_dragging)) {
        const bool wasDragging = m_dragging;
        const bool moved = m_pressMoved;
        m_pressed = false;
        m_dragging = false;
        m_pressMoved = false;
        setCursor(Qt::OpenHandCursor);
        m_mousePos = event->position();
        m_mouseInside = rect().contains(event->position().toPoint());
        if (!wasDragging && !moved)
            handleMeasureClick(event->position());
        else
            update();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void ChargeWavePlot::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_pressed = false;
        m_dragging = false;
        m_pressMoved = false;
        setCursor(Qt::OpenHandCursor);
        clearMeasurements();
        resetZoom();
        update();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void ChargeWavePlot::leaveEvent(QEvent *event)
{
    m_mouseInside = false;
    if (!m_dragging)
        update();
    QWidget::leaveEvent(event);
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
    m_hasGeometry = false;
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

    int legendX = 16;
    const int legendY = 14;
    for (int s = 0; s < m_channels.size(); ++s) {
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

    const int endIndex = qBound(0, m_samples - m_viewEndOffset, m_samples);
    const int visible = qMin(endIndex, m_viewPoints);
    const int startIndex = qMax(0, endIndex - visible);
    const int startSlot = m_viewPoints - visible;

    bool hasData = false;
    double minValue = 0.0;
    double maxValue = 1.0;
    bool first = true;
    if (visible > 0) {
        for (const ChannelData &channel : m_channels) {
            if (channel.values.size() < endIndex)
                continue;
            quint16 mn = 0;
            quint16 mx = 0;
            rangeMinMax(channel, startIndex, endIndex, mn, mx);
            if (first) {
                minValue = double(mn);
                maxValue = double(mx);
                first = false;
            } else {
                minValue = qMin(minValue, double(mn));
                maxValue = qMax(maxValue, double(mx));
            }
            hasData = true;
        }
    }

    if (!hasData) {
        const QRectF area = plotAreaFor(rect());
        if (area.width() < 40.0 || area.height() < 40.0)
            return;
        painter.setFont(uiFont(12));
        painter.setPen(dark ? QColor(0xBE, 0xCA, 0xDB) : palette.textMuted);
        const QString text = m_placeholder.isEmpty() ? QStringLiteral("等待数据") : m_placeholder;
        painter.drawText(area, Qt::AlignCenter | Qt::TextWordWrap, text);
        return;
    }

    double baseLow = minValue;
    double baseHigh = maxValue;
    const double dataSpan = baseHigh - baseLow;
    if (dataSpan < 1.0) {
        const double center = (baseLow + baseHigh) * 0.5;
        const double minSpan = qMax(1.0, std::fabs(center) * 0.02);
        baseLow = center - minSpan * 0.5;
        baseHigh = center + minSpan * 0.5;
    } else {
        const double padding = dataSpan * 0.12;
        baseLow -= padding;
        baseHigh += padding;
    }
    if (minValue >= 0.0 && baseLow < 0.0)
        baseLow = 0.0;
    if (baseHigh <= baseLow)
        baseHigh = baseLow + 1.0;

    double low = baseLow;
    double high = baseHigh;
    if (!qFuzzyCompare(m_zoomY, 1.0)) {
        const double baseRange = baseHigh - baseLow;
        const double pivot = (minValue + maxValue) * 0.5;
        const double half = baseRange / (2.0 * m_zoomY);
        low = pivot - half;
        high = pivot + half;
        if (minValue >= 0.0 && low < 0.0) {
            low = 0.0;
            high = baseRange / m_zoomY;
        }
        if (high <= low)
            high = low + 1e-6;
    }

    const double step = niceStep((high - low) / 4.0);
    low = std::floor(low / step) * step;
    high = std::ceil(high / step) * step;
    if (high <= low)
        high = low + step;
    const int tickCount = qBound(2, int(std::round((high - low) / step)), 8);

    const int decimals = decimalsForStep(step);
    QVector<QString> yTickLabels(tickCount + 1);
    int maxYLabelWidth = 0;
    for (int i = 0; i <= tickCount; ++i) {
        const double ratio = double(i) / double(tickCount);
        const double value = high - (high - low) * ratio;
        yTickLabels[i] = formatAxisValue(value, decimals);
        maxYLabelWidth = qMax(maxYLabelWidth, labelMetrics.horizontalAdvance(yTickLabels.at(i)));
    }

    const double leftMargin = qMax(64.0, double(maxYLabelWidth) + 20.0);
    const QRectF area = QRectF(rect()).adjusted(leftMargin, 42.0, -18.0, -30.0);
    if (area.width() < 40.0 || area.height() < 40.0)
        return;

    painter.setFont(labelFont);
    for (int i = 0; i <= tickCount; ++i) {
        const double ratio = double(i) / double(tickCount);
        const double y = area.top() + area.height() * ratio;
        painter.setPen(QPen(i == 0 || i == tickCount ? gridMajor : gridMinor, 1.0));
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        painter.setPen(axisText);
        painter.drawText(QRectF(6.0, y - labelMetrics.height() * 0.5, area.left() - 14.0,
                                labelMetrics.height()),
                         Qt::AlignRight | Qt::AlignVCenter, yTickLabels.at(i));
    }

    const int xDivisions = 6;
    const double windowSeconds = double(m_viewPoints) * double(m_periodMs) / 1000.0;
    const double offsetSeconds = double(m_viewEndOffset) * double(m_periodMs) / 1000.0;
    for (int i = 0; i <= xDivisions; ++i) {
        const double ratio = double(i) / double(xDivisions);
        const double x = area.left() + area.width() * ratio;
        if (i > 0 && i < xDivisions) {
            painter.setPen(QPen(gridMinor, 1.0));
            painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        }
        if (i == 0 || i == xDivisions / 2 || i == xDivisions) {
            QString label;
            if (i == xDivisions && m_viewEndOffset == 0) {
                label = QStringLiteral("现在");
            } else {
                const double beforeSeconds =
                    offsetSeconds + windowSeconds * (1.0 - ratio);
                label = QStringLiteral("-%1").arg(formatTimeSpan(beforeSeconds));
            }
            painter.setPen(axisText);
            if (i == 0) {
                painter.drawText(QRectF(area.left(), area.bottom() + 7.0, 96.0, 16.0),
                                 Qt::AlignLeft | Qt::AlignVCenter, label);
            } else if (i == xDivisions) {
                painter.drawText(QRectF(area.right() - 96.0, area.bottom() + 7.0, 96.0, 16.0),
                                 Qt::AlignRight | Qt::AlignVCenter, label);
            } else {
                painter.drawText(QRectF(x - 48.0, area.bottom() + 7.0, 96.0, 16.0),
                                 Qt::AlignHCenter | Qt::AlignVCenter, label);
            }
        }
    }

    const int pixelWidth = qMax(1, int(std::floor(area.width())));
    const int baseX = int(std::lround(area.left()));
    const double yScale = area.height() / (high - low);
    const double xStep = area.width() / double(qMax(m_viewPoints - 1, 1));
    const double bottomLimit = area.bottom();

    m_lastPlotArea = area;
    m_lastStartIndex = startIndex;
    m_lastEndIndex = endIndex;
    m_lastStartSlot = startSlot;
    m_lastXStep = xStep;
    m_lastLow = low;
    m_lastHigh = high;
    m_hasGeometry = true;
    const int minTop = qMax(int(area.top()), 0);
    const int maxBottom = qMin(int(area.bottom()), height() - 1);

    for (int s = 0; s < m_channels.size(); ++s) {
        const ChannelData &channel = m_channels.at(s);
        if (channel.values.size() < endIndex || visible <= 0)
            continue;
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

        if (xStep >= 1.0) {
            auto xAt = [&](int i) {
                return area.left() + double(startSlot + i) * xStep;
            };
            double xPrev = xAt(0);
            double yPrev =
                bottomLimit - (double(channel.values.at(startIndex)) - low) * yScale;
            addY(qBound(0, int(std::floor(xPrev - area.left())), pixelWidth - 1), yPrev);

            for (int i = 1; i < visible; ++i) {
                const double xCur = xAt(i);
                const double yCur =
                    bottomLimit - (double(channel.values.at(startIndex + i)) - low) * yScale;
                const double dx = xCur - xPrev;
                if (dx > 1e-9) {
                    const int c0 =
                        qBound(0, int(std::floor(xPrev - area.left())), pixelWidth - 1);
                    const int c1 =
                        qBound(0, int(std::floor(xCur - area.left())), pixelWidth - 1);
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
        } else {
            const double invStep = 1.0 / xStep;
            for (int c = 0; c < pixelWidth; ++c) {
                int i0 = int(std::ceil(double(c) * invStep - double(startSlot) - 1e-9));
                int i1 = (c == pixelWidth - 1)
                             ? visible
                             : int(std::ceil(double(c + 1) * invStep - double(startSlot)
                                             - 1e-9));
                i0 = qBound(0, i0, visible);
                i1 = qBound(0, i1, visible);
                if (i1 <= i0)
                    continue;
                quint16 mn = 0;
                quint16 mx = 0;
                // 并入上一列最后一个采样，保证快速跳变处相邻像素列之间不断线
                const int rangeStart = qMax(0, i0 - 1);
                rangeMinMax(channel, startIndex + rangeStart, startIndex + i1, mn, mx);
                const double yTop = bottomLimit - (double(mx) - low) * yScale;
                const double yBottom = bottomLimit - (double(mn) - low) * yScale;
                addY(c, yTop);
                addY(c, yBottom);
            }
        }

        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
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

        if (m_viewEndOffset == 0) {
            const double lastX = area.left() + double(startSlot + visible - 1) * xStep;
            const double lastY =
                bottomLimit - (double(channel.values.at(endIndex - 1)) - low) * yScale;
            const QPointF last(lastX, lastY);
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

    painter.setRenderHint(QPainter::Antialiasing, true);
    auto sampleAt = [&](int sampleIndex, int channel, double &value) -> bool {
        if (sampleIndex < 0 || sampleIndex >= m_samples)
            return false;
        if (channel < 0 || channel >= m_channels.size())
            return false;
        const ChannelData &data = m_channels.at(channel);
        if (sampleIndex >= data.values.size())
            return false;
        value = double(data.values.at(sampleIndex));
        return true;
    };

    auto drawMeasurePoint = [&](const MeasurePoint &point, const QString &tag,
                                const QColor &tagColor) {
        if (!point.valid || point.sampleIndex < startIndex || point.sampleIndex >= endIndex)
            return;
        const double x =
            area.left() + double(startSlot + (point.sampleIndex - startIndex)) * xStep;
        painter.setPen(QPen(Theme::withAlpha(tagColor, 0.72), 1.0, Qt::DashLine));
        painter.drawLine(QPointF(x, area.top() + 2.0), QPointF(x, area.bottom()));
        double value = 0.0;
        if (sampleAt(point.sampleIndex, point.channel, value)) {
            const double y = bottomLimit - (value - low) * yScale;
            painter.setPen(QPen(dark ? QColor(0x0C, 0x12, 0x1D) : QColor(0xFA, 0xFB, 0xFD), 1.5));
            painter.setBrush(tagColor);
            painter.drawEllipse(QPointF(x, y), 4.0, 4.0);
        }
        const QFont tagFont = uiFont(9, QFont::Bold);
        const QFontMetrics tagMetrics(tagFont);
        const int tagW = qMax(18, tagMetrics.horizontalAdvance(tag) + 10);
        const QRectF chip(x - tagW / 2.0, area.top() + 6.0, tagW, 16.0);
        painter.setPen(QPen(Theme::withAlpha(tagColor, 0.55), 1.0));
        painter.setBrush(Theme::withAlpha(tagColor, dark ? 0.22 : 0.13));
        painter.drawRoundedRect(chip, 5.0, 5.0);
        painter.setFont(tagFont);
        painter.setPen(tagColor);
        painter.drawText(chip, Qt::AlignCenter, tag);
    };

    drawMeasurePoint(m_measureA, QStringLiteral("A"), palette.accent);
    drawMeasurePoint(m_measureB, QStringLiteral("B"), palette.warning);

    if (m_measureA.valid) {
        auto pointText = [&](const QString &tag, const MeasurePoint &point) {
            double value = 0.0;
            if (sampleAt(point.sampleIndex, point.channel, value)) {
                return QStringLiteral("%1 %2 %3 mV")
                    .arg(tag, channelName(point.channel))
                    .arg(qRound(value));
            }
            return QStringLiteral("%1 %2").arg(tag, channelName(point.channel));
        };
        const QFont summaryFont = uiFont(10, QFont::Medium);
        const QFont deltaFont = uiFont(11, QFont::Bold);
        const QFontMetrics summaryMetrics(summaryFont);
        const QFontMetrics deltaMetrics(deltaFont);
        QString line1 = pointText(QStringLiteral("A"), m_measureA);
        QString line2;
        bool hasDelta = false;
        if (m_measureB.valid) {
            line1 += QStringLiteral("    ") + pointText(QStringLiteral("B"), m_measureB);
            const double deltaSeconds =
                std::abs(double(m_measureB.sampleIndex - m_measureA.sampleIndex))
                * double(m_periodMs) / 1000.0;
            line2 = QStringLiteral("Δt = %1").arg(formatDeltaTime(deltaSeconds));
            hasDelta = true;
        } else {
            line2 = QStringLiteral("再点击波形选择 B 点 · 右键清除");
        }
        const int maxBoxW = qMax(100, int(area.width()) - 16);
        const int wantedW =
            qMax(summaryMetrics.horizontalAdvance(line1), deltaMetrics.horizontalAdvance(line2))
            + 22;
        const int boxW = qMin(wantedW, maxBoxW);
        double markerXs[2] = {0.0, 0.0};
        int markerCount = 0;
        auto collectMarkerX = [&](const MeasurePoint &point) {
            if (!point.valid || point.sampleIndex < startIndex || point.sampleIndex >= endIndex)
                return;
            markerXs[markerCount++] =
                area.left() + double(startSlot + (point.sampleIndex - startIndex)) * xStep;
        };
        collectMarkerX(m_measureA);
        collectMarkerX(m_measureB);
        auto overlapsMarkers = [&](double x0) {
            for (int i = 0; i < markerCount; ++i) {
                if (markerXs[i] >= x0 - 12.0 && markerXs[i] <= x0 + double(boxW) + 12.0)
                    return true;
            }
            return false;
        };
        double boxX = area.right() - double(boxW) - 10.0;
        if (overlapsMarkers(boxX)) {
            const double leftX = area.left() + 10.0;
            const double centerX = area.left() + (area.width() - double(boxW)) * 0.5;
            if (!overlapsMarkers(leftX))
                boxX = leftX;
            else if (!overlapsMarkers(centerX))
                boxX = centerX;
        }
        const QRectF box(qMax(area.left() + 4.0, boxX), area.top() + 8.0, boxW, 46.0);
        painter.setPen(QPen(Theme::withAlpha(palette.borderStrong, dark ? 0.85 : 1.0), 1.0));
        painter.setBrush(dark ? QColor(10, 16, 27, 235) : QColor(255, 255, 255, 244));
        painter.drawRoundedRect(box, 9.0, 9.0);
        const QRectF textRect(box.left() + 10.0, box.top() + 5.0, box.width() - 20.0, 16.0);
        painter.setFont(summaryFont);
        painter.setPen(dark ? QColor(0xD8, 0xE2, 0xF0) : palette.text);
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                         summaryMetrics.elidedText(line1, Qt::ElideRight, int(textRect.width())));
        const QRectF deltaRect(box.left() + 10.0, box.top() + 24.0, box.width() - 20.0, 17.0);
        painter.setFont(deltaFont);
        painter.setPen(hasDelta ? palette.accent : palette.textMuted);
        painter.drawText(deltaRect, Qt::AlignVCenter | Qt::AlignLeft,
                         deltaMetrics.elidedText(line2, Qt::ElideRight, int(deltaRect.width())));
    }

    if (m_mouseInside && !m_pressed && !m_dragging) {
        WaveHit hit;
        if (hitTestWave(m_mousePos, true, hit)) {
            const QColor color = seriesColor(hit.channel);
            painter.setPen(QPen(Theme::withAlpha(color, dark ? 0.50 : 0.38), 1.0, Qt::DashLine));
            painter.drawLine(QPointF(hit.point.x(), area.top() + 2.0),
                             QPointF(hit.point.x(), area.bottom()));
            painter.setPen(QPen(Theme::withAlpha(color, 0.90), 1.6));
            painter.setBrush(dark ? QColor(0x0C, 0x12, 0x1D) : QColor(0xFA, 0xFB, 0xFD));
            painter.drawEllipse(hit.point, 4.5, 4.5);
            painter.setPen(Qt::NoPen);
            painter.setBrush(color);
            painter.drawEllipse(hit.point, 2.5, 2.5);

            const QString name = channelName(hit.channel);
            const QString valueText = QStringLiteral("%1 mV").arg(qRound(hit.value));
            const double relativeSeconds =
                double(hit.sampleIndex - (m_samples - 1)) * double(m_periodMs) / 1000.0;
            const QString timeText =
                QStringLiteral("t = %1").arg(formatRelativeTime(relativeSeconds));
            const QFont nameFont = uiFont(10, QFont::DemiBold);
            const QFont valueFont = uiFont(12, QFont::Bold);
            const QFont timeFont = uiFont(10);
            const QFontMetrics nameMetrics(nameFont);
            const QFontMetrics valueMetrics(valueFont);
            const QFontMetrics timeMetrics(timeFont);
            const int line1W = nameMetrics.horizontalAdvance(name) + 8
                               + valueMetrics.horizontalAdvance(valueText);
            const int tooltipW = qMax(line1W, timeMetrics.horizontalAdvance(timeText)) + 22;
            const int tooltipH = 44;
            double bx = hit.point.x() + 14.0;
            if (bx + tooltipW > area.right() - 4.0)
                bx = hit.point.x() - double(tooltipW) - 14.0;
            double by = hit.point.y() - double(tooltipH) - 12.0;
            if (by < area.top() + 4.0)
                by = hit.point.y() + 14.0;
            bx = qBound(area.left() + 4.0, bx,
                        qMax(area.left() + 4.0, area.right() - double(tooltipW) - 4.0));
            by = qBound(area.top() + 4.0, by,
                        qMax(area.top() + 4.0, area.bottom() - double(tooltipH) - 4.0));
            const QRectF box(bx, by, tooltipW, tooltipH);
            painter.setPen(QPen(Theme::withAlpha(color, 0.55), 1.0));
            painter.setBrush(dark ? QColor(13, 20, 32, 242) : QColor(255, 255, 255, 248));
            painter.drawRoundedRect(box, 8.0, 8.0);
            const double textLeft = box.left() + 10.0;
            const double line1Y = box.top() + 5.0;
            painter.setFont(nameFont);
            painter.setPen(color);
            painter.drawText(QRectF(textLeft, line1Y,
                                    nameMetrics.horizontalAdvance(name) + 2.0, 16.0),
                             Qt::AlignVCenter | Qt::AlignLeft, name);
            painter.setFont(valueFont);
            painter.setPen(dark ? QColor(0xF2, 0xF5, 0xFA) : palette.text);
            painter.drawText(QRectF(textLeft + nameMetrics.horizontalAdvance(name) + 8.0, line1Y,
                                    valueMetrics.horizontalAdvance(valueText) + 2.0, 16.0),
                             Qt::AlignVCenter | Qt::AlignLeft, valueText);
            painter.setFont(timeFont);
            painter.setPen(axisText);
            painter.drawText(QRectF(textLeft, box.top() + 23.0, box.width() - 20.0, 15.0),
                             Qt::AlignVCenter | Qt::AlignLeft, timeText);
        }
    }
}

} // namespace dsto
