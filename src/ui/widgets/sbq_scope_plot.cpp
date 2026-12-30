#include "ui/widgets/sbq_scope_plot.h"

#include "app/theme.h"
#include "core/sbq_daq_protocol.h"

#include <QFont>
#include <QFontMetricsF>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QFile>
#include <QTextStream>
#include <QWheelEvent>

#include <cmath>

namespace dsto {
namespace {
constexpr int kPyramidBlockSize = 128;
constexpr int kMinSamplesInView = 16;
} // namespace

SbqScopePlot::SbqScopePlot(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(160);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

void SbqScopePlot::clearData()
{
    ++m_dataRevision;
    m_data.clear();
    m_blocks.clear();
    m_pairs = 0;
    m_waveCacheValid = false;
    m_viewStartS = 0.0;
    m_follow = true;
    m_hoverInside = false;
    emit viewChanged();
    update();
}

void SbqScopePlot::setSampleRate(double sampleRateHz)
{
    if (sampleRateHz > 1.0)
        m_sampleRateHz = sampleRateHz;
}

void SbqScopePlot::setVref(double vref)
{
    if (vref > 0.1)
        m_vref = vref;
    update();
}

double SbqScopePlot::durationSeconds() const
{
    return m_sampleRateHz > 0 ? static_cast<double>(m_pairs) / m_sampleRateHz : 0.0;
}

void SbqScopePlot::appendSamples(const QVector<quint16> &interleavedRaw, double sampleRateHz)
{
    if (interleavedRaw.isEmpty())
        return;
    if (sampleRateHz > 1.0)
        m_sampleRateHz = sampleRateHz;
    ++m_dataRevision;

    const qsizetype newPairs = interleavedRaw.size() / 2;
    const qsizetype oldPairs = m_pairs;
    m_data.append(interleavedRaw);
    m_pairs = m_data.size() / 2;

    rebuildPyramidFrom(oldPairs);

    if (m_follow) {
        const double totalS = durationSeconds();
        m_viewStartS = qMax(0.0, totalS - m_viewSpanS);
    }
    emit viewChanged();
    update();
}

void SbqScopePlot::setData(const QVector<quint16> &interleavedRaw, double sampleRateHz)
{
    ++m_dataRevision;
    m_data = interleavedRaw;
    m_pairs = m_data.size() / 2;
    if (sampleRateHz > 1.0)
        m_sampleRateHz = sampleRateHz;
    m_blocks.clear();
    m_waveCacheValid = false;
    rebuildPyramidFrom(0);
    m_follow = false;
    fitAll();
}

void SbqScopePlot::reserveSamples(qint64 pairs)
{
    if (pairs <= 0)
        return;
    const qint64 samples = pairs * 2;
    const qint64 maxSamples = 64LL * 1024 * 1024; // 约 128 MB，避免超长采集一次性占用过大
    const qint64 want = qMin(samples, maxSamples);
    if (want <= m_data.size())
        return;
    m_data.reserve(static_cast<qsizetype>(want));
    const qsizetype blockCount =
        (static_cast<qsizetype>(want) + kPyramidBlockSize - 1) / kPyramidBlockSize;
    if (blockCount > m_blocks.capacity())
        m_blocks.reserve(blockCount);
}

void SbqScopePlot::setFollow(bool follow)
{
    m_follow = follow;
    if (m_follow && m_pairs > 0)
        m_viewStartS = qMax(0.0, durationSeconds() - m_viewSpanS);
    emit viewChanged();
    update();
}

void SbqScopePlot::setViewSpanSeconds(double spanSeconds)
{
    const double minSpan = qMax(m_sampleRateHz > 0 ? kMinSamplesInView / m_sampleRateHz : 1e-6, 1e-7);
    const double dur = durationSeconds();
    const double maxSpan = dur > 0.0 ? qMax(dur * 1.02, minSpan) : 10.0;
    m_viewSpanS = qBound(minSpan, spanSeconds, maxSpan);
    if (m_follow && m_pairs > 0)
        m_viewStartS = qMax(0.0, durationSeconds() - m_viewSpanS);
    else
        clampView();
    emit viewChanged();
    update();
}

void SbqScopePlot::setViewWindow(double startS, double spanS)
{
    setViewSpanSeconds(spanS);
    m_viewStartS = startS;
    clampView();
    emit viewChanged();
    update();
}

void SbqScopePlot::fitAll()
{
    const double dur = durationSeconds();
    m_viewStartS = 0.0;
    m_viewSpanS = dur > 0 ? dur * 1.02 : 10.0;
    emit viewChanged();
    update();
}

void SbqScopePlot::showLatestSpan(double spanSeconds)
{
    m_follow = true;
    setViewSpanSeconds(spanSeconds);
    m_viewStartS = qMax(0.0, durationSeconds() - m_viewSpanS);
    emit viewChanged();
    update();
}

void SbqScopePlot::resetYRange()
{
    m_yMinV = 0.0;
    m_yMaxV = m_vref;
    update();
}

void SbqScopePlot::zoomXBy(double factor)
{
    const double dur = durationSeconds();
    const double center = dur > 0.0 ? qBound(0.0, m_viewStartS + m_viewSpanS * 0.5, dur) : 0.0;
    const double oldSpan = m_viewSpanS;
    m_follow = false;
    setViewSpanSeconds(oldSpan * factor);
    m_viewStartS = center - m_viewSpanS * 0.5;
    clampView();
    emit viewChanged();
    update();
}

void SbqScopePlot::zoomYBy(double factor)
{
    const double center = (m_yMinV + m_yMaxV) * 0.5;
    double span = (m_yMaxV - m_yMinV) * factor;
    span = qBound(0.01, span, qMax(m_vref, 0.01));
    m_yMinV = center - span * 0.5;
    m_yMaxV = center + span * 0.5;
    clampYView();
    update();
}

void SbqScopePlot::setChannelVisible(int ch, bool visible)
{
    if (ch == 0)
        m_showCh1 = visible;
    else
        m_showCh2 = visible;
    update();
}

QColor SbqScopePlot::seriesColor(int ch) const
{
    return ch == 0 ? QColor(0x1E, 0x88, 0xFF) : QColor(0xE6, 0x7E, 0x22);
}

bool SbqScopePlot::exportVisibleCsv(const QString &filePath, int maxRows, QString &errMsg) const
{
    QFile f(filePath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        errMsg = QStringLiteral("无法打开文件写入：%1").arg(filePath);
        return false;
    }
    if (m_pairs <= 0 || m_sampleRateHz <= 0)
        return true;

    const qsizetype first = qBound<qsizetype>(
        0, static_cast<qsizetype>(std::floor(m_viewStartS * m_sampleRateHz)), m_pairs);
    const qsizetype last = qBound<qsizetype>(
        first, static_cast<qsizetype>(std::ceil((m_viewStartS + m_viewSpanS) * m_sampleRateHz)), m_pairs);
    const qsizetype span = last - first;
    if (span <= 0)
        return true;

    const qsizetype step = qMax<qsizetype>(1, (span + qMax(1, maxRows) - 1) / qMax(1, maxRows));
    QTextStream ts(&f);
    ts << "sample_index,time_s,ch1_pc4_v,ch2_pc5_v\n";
    for (qsizetype i = first; i < last; i += step) {
        const double v1 = sbq::rawToVolts(m_data[i * 2], m_vref);
        const double v2 = sbq::rawToVolts(m_data[i * 2 + 1], m_vref);
        ts << i << ',' << QString::number(i / m_sampleRateHz, 'g', 9)
           << ',' << QString::number(v1, 'f', 5)
           << ',' << QString::number(v2, 'f', 5) << '\n';
    }
    return true;
}

void SbqScopePlot::rebuildPyramidFrom(qsizetype firstPair)
{
    if (m_pairs <= 0)
        return;
    const qsizetype blockCount = (m_pairs + kPyramidBlockSize - 1) / kPyramidBlockSize;
    if (m_blocks.size() != blockCount)
        m_blocks.resize(blockCount);

    qsizetype b = qMax<qsizetype>(0, firstPair / kPyramidBlockSize);
    for (; b < blockCount; ++b) {
        MinMaxBlock blk;
        const qsizetype s0 = b * kPyramidBlockSize;
        const qsizetype s1 = qMin(m_pairs, s0 + kPyramidBlockSize);
        for (qsizetype i = s0; i < s1; ++i) {
            const quint16 v1 = m_data[i * 2];
            const quint16 v2 = m_data[i * 2 + 1];
            if (v1 < blk.min1) blk.min1 = v1;
            if (v1 > blk.max1) blk.max1 = v1;
            if (v2 < blk.min2) blk.min2 = v2;
            if (v2 > blk.max2) blk.max2 = v2;
        }
        m_blocks[b] = blk;
    }
}

void SbqScopePlot::rangeMinMax(qsizetype s0, qsizetype s1, RangeMinMax &out) const
{
    out = RangeMinMax{};
    s0 = qBound<qsizetype>(0, s0, m_pairs);
    s1 = qBound<qsizetype>(0, s1, m_pairs);
    if (s0 >= s1)
        return;

    out.valid = true;
    auto feed = [&](qsizetype i) {
        const quint16 a = m_data[i * 2];
        const quint16 b = m_data[i * 2 + 1];
        if (a < out.min1) out.min1 = a;
        if (a > out.max1) out.max1 = a;
        if (b < out.min2) out.min2 = b;
        if (b > out.max2) out.max2 = b;
    };

    qsizetype cur = s0;
    while (cur < s1 && (cur % kPyramidBlockSize) != 0)
        feed(cur++);
    const qsizetype endBlockStart = s1 - (s1 % kPyramidBlockSize);
    if (endBlockStart > cur) {
        const qsizetype b0 = cur / kPyramidBlockSize;
        const qsizetype b1 = endBlockStart / kPyramidBlockSize;
        for (qsizetype b = b0; b < b1; ++b) {
            if (b < 0 || b >= m_blocks.size())
                continue;
            const MinMaxBlock &blk = m_blocks[b];
            if (blk.min1 < out.min1) out.min1 = blk.min1;
            if (blk.max1 > out.max1) out.max1 = blk.max1;
            if (blk.min2 < out.min2) out.min2 = blk.min2;
            if (blk.max2 > out.max2) out.max2 = blk.max2;
        }
        cur = endBlockStart;
    }
    while (cur < s1)
        feed(cur++);
}

void SbqScopePlot::ensureWaveformCache(const QRectF &pr)
{
    const QSize sz = size();
    if (m_waveCacheValid
        && m_cacheRevision == m_dataRevision
        && m_cachePairs == m_pairs
        && m_cacheSize == sz
        && m_cacheViewStartS == m_viewStartS
        && m_cacheViewSpanS == m_viewSpanS
        && m_cacheSampleRateHz == m_sampleRateHz
        && m_cacheVref == m_vref
        && m_cacheYMinV == m_yMinV
        && m_cacheYMaxV == m_yMaxV
        && m_cacheShowCh1 == m_showCh1
        && m_cacheShowCh2 == m_showCh2) {
        return;
    }

    rebuildWaveformGeometry(pr);

    m_cacheRevision = m_dataRevision;
    m_cachePairs = m_pairs;
    m_cacheSize = sz;
    m_cacheViewStartS = m_viewStartS;
    m_cacheViewSpanS = m_viewSpanS;
    m_cacheSampleRateHz = m_sampleRateHz;
    m_cacheVref = m_vref;
    m_cacheYMinV = m_yMinV;
    m_cacheYMaxV = m_yMaxV;
    m_cacheShowCh1 = m_showCh1;
    m_cacheShowCh2 = m_showCh2;
    m_waveCacheValid = true;
}

void SbqScopePlot::rebuildWaveformGeometry(const QRectF &pr)
{
    m_cachedTrace1.clear();
    m_cachedTrace2.clear();
    m_cachedEnv1.clear();
    m_cachedEnv2.clear();
    m_cachedHasEnv = false;
    m_cachedDrawDots = false;

    if (m_pairs <= 0 || m_sampleRateHz <= 0.0 || pr.width() <= 0.0
        || (!m_showCh1 && !m_showCh2)) {
        return;
    }

    const double samplesPerPx = m_viewSpanS * m_sampleRateHz / pr.width();
    const qsizetype firstSample =
        qMax<qsizetype>(0, static_cast<qsizetype>(std::floor(m_viewStartS * m_sampleRateHz)));
    const qsizetype lastSample =
        qMin<qsizetype>(m_pairs - 1,
                        static_cast<qsizetype>(std::ceil((m_viewStartS + m_viewSpanS) * m_sampleRateHz)));
    if (lastSample < firstSample)
        return;

    const int plotWidth = qMax(0, static_cast<int>(pr.width()));
    const double invWidth = plotWidth > 0 ? 1.0 / pr.width() : 0.0;

    if (samplesPerPx > 1.0) {
        // 高密度：每个像素只计算原始数据 min/max 包络。
        m_cachedHasEnv = true;
        if (m_showCh1)
            m_cachedEnv1.reserve(plotWidth);
        if (m_showCh2)
            m_cachedEnv2.reserve(plotWidth);

        for (int x = 0; x < plotWidth; ++x) {
            const double t0 = m_viewStartS + static_cast<double>(x) * invWidth * m_viewSpanS;
            const double t1 = m_viewStartS + static_cast<double>(x + 1) * invWidth * m_viewSpanS;
            qsizetype raw0 = static_cast<qsizetype>(std::floor(t0 * m_sampleRateHz));
            qsizetype raw1 = static_cast<qsizetype>(std::ceil(t1 * m_sampleRateHz));
            if (raw1 <= firstSample || raw0 > lastSample)
                continue;
            raw0 = qMax<qsizetype>(raw0, firstSample);
            raw1 = qMin<qsizetype>(qMax<qsizetype>(raw0 + 1, raw1), lastSample + 1);

            RangeMinMax mm;
            rangeMinMax(raw0, raw1, mm);
            if (!mm.valid)
                continue;

            const double px = pr.left() + x + 0.5;
            if (m_showCh1) {
                m_cachedEnv1.append(QLineF(px, voltsToY(sbq::rawToVolts(mm.max1, m_vref)),
                                           px, voltsToY(sbq::rawToVolts(mm.min1, m_vref))));
            }
            if (m_showCh2) {
                m_cachedEnv2.append(QLineF(px, voltsToY(sbq::rawToVolts(mm.max2, m_vref)),
                                           px, voltsToY(sbq::rawToVolts(mm.min2, m_vref))));
            }
        }
    } else {
        // 放大后：直接绘制原始采样折线；采样点很少时叠加圆点。
        const qsizetype viewCount = lastSample - firstSample + 1;
        if (m_showCh1)
            m_cachedTrace1.reserve(viewCount);
        if (m_showCh2)
            m_cachedTrace2.reserve(viewCount);

        for (qsizetype i = firstSample; i <= lastSample; ++i) {
            const double px = timeToX(i / m_sampleRateHz);
            if (m_showCh1) {
                m_cachedTrace1.append(
                    QPointF(px, voltsToY(sbq::rawToVolts(m_data[i * 2], m_vref))));
            }
            if (m_showCh2) {
                m_cachedTrace2.append(
                    QPointF(px, voltsToY(sbq::rawToVolts(m_data[i * 2 + 1], m_vref))));
            }
        }
        m_cachedDrawDots = samplesPerPx < 0.5;
    }
}

QRectF SbqScopePlot::plotRect() const
{
    return QRectF(rect()).adjusted(60, 14, -14, -34);
}

double SbqScopePlot::xToTime(double x) const
{
    const QRectF pr = plotRect();
    if (pr.width() <= 1)
        return 0;
    return m_viewStartS + ((x - pr.left()) / pr.width()) * m_viewSpanS;
}

double SbqScopePlot::timeToX(double t) const
{
    const QRectF pr = plotRect();
    if (m_viewSpanS <= 0)
        return pr.left();
    return pr.left() + ((t - m_viewStartS) / m_viewSpanS) * pr.width();
}

double SbqScopePlot::voltsToY(double v) const
{
    const QRectF pr = plotRect();
    if (m_yMaxV <= m_yMinV)
        return pr.center().y();
    const double ratio = (m_yMaxV - v) / (m_yMaxV - m_yMinV);
    return pr.top() + ratio * pr.height();
}

void SbqScopePlot::clampView()
{
    const double minSpan = qMax(m_sampleRateHz > 0 ? kMinSamplesInView / m_sampleRateHz : 1e-6, 1e-7);
    if (m_viewSpanS < minSpan)
        m_viewSpanS = minSpan;
    const double dur = durationSeconds();
    if (dur <= 0.0) {
        m_viewStartS = 0.0;
        return;
    }
    const double maxStart = qMax(0.0, dur - m_viewSpanS);
    m_viewStartS = qBound(0.0, m_viewStartS, maxStart);
}

void SbqScopePlot::clampYView()
{
    const double minSpan = 0.01;
    const double maxSpan = qMax(m_vref, minSpan);
    const double span = qBound(minSpan, m_yMaxV - m_yMinV, maxSpan);
    if (span >= maxSpan - 1e-9) {
        m_yMinV = 0.0;
        m_yMaxV = maxSpan;
        return;
    }
    m_yMinV = qBound(0.0, m_yMinV, maxSpan - span);
    m_yMaxV = m_yMinV + span;
}

static QString niceTime(double seconds)
{
    const double a = qAbs(seconds);
    if (a < 1e-3)
        return QStringLiteral("%1 µs").arg(seconds * 1e6, 0, 'f', a < 1e-4 ? 2 : 1);
    if (a < 1.0)
        return QStringLiteral("%1 ms").arg(seconds * 1e3, 0, 'f', a < 0.01 ? 2 : 1);
    return QStringLiteral("%1 s").arg(seconds, 0, 'f', a < 10 ? 2 : 1);
}

QString SbqScopePlot::formatDurationValue(double seconds)
{
    return niceTime(seconds);
}

QString SbqScopePlot::formatTimeAxis(double seconds) const
{
    if (m_viewSpanS >= 2.0)
        return QString::number(seconds, 'f', m_viewSpanS > 20 ? 0 : 1) + QStringLiteral(" s");
    if (m_viewSpanS >= 0.01)
        return QString::number(seconds * 1e3, 'f', m_viewSpanS < 0.05 ? 1 : 1) + QStringLiteral(" ms");
    if (m_viewSpanS >= 1e-5)
        return QString::number(seconds * 1e3, 'f', 2) + QStringLiteral(" ms");
    return QString::number(seconds * 1e6, 'f', m_viewSpanS < 1e-5 ? 1 : 1) + QStringLiteral(" µs");
}

void SbqScopePlot::updateHover(const QPointF &pos)
{
    const QRectF pr = plotRect();
    const bool inside = pr.contains(pos) && m_pairs > 0;
    if (!inside) {
        const bool wasInside = m_hoverInside;
        m_hoverInside = false;
        m_lastHoverPixel = QPoint(-1, -1);
        if (wasInside) {
            emit hoverInfoChanged(QString());
            update();
        }
        return;
    }

    const QPoint pixel = pos.toPoint();
    const bool pixelChanged = !m_hoverInside || pixel != m_lastHoverPixel;
    m_hoverInside = true;
    m_mousePos = pos;
    m_lastHoverPixel = pixel;
    if (!pixelChanged)
        return;

    const double t = qBound(0.0, xToTime(pos.x()), durationSeconds());
    const qsizetype idx = qBound<qsizetype>(0, static_cast<qsizetype>(t * m_sampleRateHz), m_pairs - 1);
    const double v1 = sbq::rawToVolts(m_data[idx * 2], m_vref);
    const double v2 = sbq::rawToVolts(m_data[idx * 2 + 1], m_vref);
    emit hoverInfoChanged(QStringLiteral("光标 %1  |  CH1 %2 V  |  CH2 %3 V  |  ΔV %4 V")
                              .arg(niceTime(idx / m_sampleRateHz))
                              .arg(v1, 0, 'f', 3).arg(v2, 0, 'f', 3)
                              .arg(v1 - v2, 0, 'f', 3));
    update();
}

void SbqScopePlot::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);
    const Palette &pal = Theme::instance().palette();

    p.fillRect(rect(), pal.surfaceSunken);
    const QRectF pr = plotRect();

    p.setPen(QPen(pal.border, 1));
    p.drawRect(pr);

    QFont monoFont = font();
    monoFont.setPixelSize(11);
    p.setFont(monoFont);

    // 横向网格（电压）
    const int yDivs = 6;
    for (int i = 0; i <= yDivs; ++i) {
        const double ratio = static_cast<double>(i) / yDivs;
        const double v = m_yMaxV - ratio * (m_yMaxV - m_yMinV);
        const double y = pr.top() + ratio * pr.height();
        p.setPen(QPen(i == 0 || i == yDivs ? pal.borderStrong : pal.border, 1));
        p.drawLine(QPointF(pr.left(), y), QPointF(pr.right(), y));
        p.setPen(pal.textMuted);
        const QString lbl = (m_yMaxV - m_yMinV) < 0.5
                                ? QString::number(v, 'f', 3)
                                : QString::number(v, 'f', 2);
        p.drawText(QRectF(0, y - 10, pr.left() - 8, 20), Qt::AlignRight | Qt::AlignVCenter, lbl);
    }

    // 纵向网格（时间）
    const int xDivs = 10;
    for (int i = 0; i <= xDivs; ++i) {
        const double ratio = static_cast<double>(i) / xDivs;
        const double t = m_viewStartS + ratio * m_viewSpanS;
        const double x = pr.left() + ratio * pr.width();
        p.setPen(QPen(pal.border, 1));
        p.drawLine(QPointF(x, pr.top()), QPointF(x, pr.bottom()));
        p.setPen(pal.textMuted);
        p.drawText(QRectF(x - 45, pr.bottom() + 4, 90, 20), Qt::AlignCenter, formatTimeAxis(t));
    }

    if (m_pairs > 0 && m_sampleRateHz > 0 && (m_showCh1 || m_showCh2)) {
        ensureWaveformCache(pr);
        p.save();
        p.setClipRect(pr.adjusted(0, -2, 0, 2));

        if (m_cachedHasEnv) {
            p.setRenderHint(QPainter::Antialiasing, false);
            if (m_showCh1 && !m_cachedEnv1.isEmpty()) {
                p.setPen(QPen(seriesColor(0), 1.0));
                p.drawLines(m_cachedEnv1);
            }
            if (m_showCh2 && !m_cachedEnv2.isEmpty()) {
                p.setPen(QPen(seriesColor(1), 1.0));
                p.drawLines(m_cachedEnv2);
            }
        } else {
            p.setRenderHint(QPainter::Antialiasing, true);
            auto drawTrace = [&](const QColor &color, const QPolygonF &poly) {
                if (poly.isEmpty())
                    return;
                p.setPen(QPen(color, 1.4));
                p.drawPolyline(poly);
                if (m_cachedDrawDots) {
                    p.setBrush(color);
                    for (const QPointF &pt : poly)
                        p.drawEllipse(pt, 2.5, 2.5);
                    p.setBrush(Qt::NoBrush);
                }
            };
            drawTrace(seriesColor(0), m_cachedTrace1);
            drawTrace(seriesColor(1), m_cachedTrace2);
        }
        p.restore();
    }

    // 光标线
    if (m_hoverInside && pr.contains(m_mousePos)) {
        p.setPen(QPen(pal.textMuted, 1, Qt::DashLine));
        p.drawLine(QPointF(m_mousePos.x(), pr.top()), QPointF(m_mousePos.x(), pr.bottom()));
    }

    // 图例和窗口/采样率信息由页面工具条统一显示，绘图区只保留波形。

    if (m_pairs == 0) {
        p.setPen(pal.textMuted);
        QFont tipFont = font();
        tipFont.setPixelSize(14);
        p.setFont(tipFont);
        p.drawText(pr, Qt::AlignCenter,
                   QStringLiteral("暂无波形\n\n点击“开始采集”"));
    }
}

void SbqScopePlot::wheelEvent(QWheelEvent *event)
{
    const double delta = event->angleDelta().y();
    if (delta == 0)
        return;
    if (event->modifiers() & Qt::ControlModifier || event->modifiers() & Qt::ShiftModifier) {
        const QRectF pr = plotRect();
        if (pr.height() > 0) {
            const double ratio = qBound(0.0, (event->position().y() - pr.top()) / pr.height(), 1.0);
            const double anchorV = m_yMaxV - ratio * (m_yMaxV - m_yMinV);
            double span = (m_yMaxV - m_yMinV) * (delta > 0 ? 0.85 : 1.18);
            span = qBound(0.01, span, qMax(m_vref, 0.01));
            m_yMinV = anchorV - (1.0 - ratio) * span;
            m_yMaxV = m_yMinV + span;
            clampYView();
            update();
        }
    } else {
        const QRectF pr = plotRect();
        if (pr.width() <= 0)
            return;
        const double anchorRatio = qBound(0.0, (event->position().x() - pr.left()) / pr.width(), 1.0);
        const double anchorT = m_viewStartS + anchorRatio * m_viewSpanS;
        const double factor = delta > 0 ? 0.82 : 1.22;
        const double dur = durationSeconds();
        const double minSpan = qMax(m_sampleRateHz > 0 ? kMinSamplesInView / m_sampleRateHz : 1e-6, 1e-7);
        const double maxSpan = dur > 0.0 ? qMax(dur * 1.02, minSpan) : 10.0;
        m_follow = false;
        m_viewSpanS = qBound(minSpan, m_viewSpanS * factor, maxSpan);
        m_viewStartS = anchorT - anchorRatio * m_viewSpanS;
        clampView();
        emit viewChanged();
        update();
    }
    event->accept();
}

void SbqScopePlot::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton) {
        m_dragging = true;
        m_pressPos = event->pos();
        m_lastPos = m_pressPos;
        m_pressViewStart = m_viewStartS;
        m_pressYMin = m_yMinV;
        m_pressYMax = m_yMaxV;
        if (event->button() == Qt::LeftButton && m_follow)
            m_follow = false;
        setCursor(Qt::ClosedHandCursor);
    }
}

void SbqScopePlot::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging) {
        const QRectF pr = plotRect();
        const QPointF d = event->pos() - m_pressPos;
        if (qAbs(d.x()) + qAbs(d.y()) > 3)
            m_follow = false;
        m_viewStartS = m_pressViewStart - (d.x() / qMax(1.0, pr.width())) * m_viewSpanS;
        const double yShift = (d.y() / qMax(1.0, pr.height())) * (m_pressYMax - m_pressYMin);
        m_yMinV = m_pressYMin + yShift;
        m_yMaxV = m_pressYMax + yShift;
        clampView();
        clampYView();
        emit viewChanged();
        update();
        return;
    }
    updateHover(event->pos());
}

void SbqScopePlot::mouseReleaseEvent(QMouseEvent *event)
{
    Q_UNUSED(event);
    if (m_dragging) {
        m_dragging = false;
        unsetCursor();
    }
}

void SbqScopePlot::mouseDoubleClickEvent(QMouseEvent *event)
{
    Q_UNUSED(event);
    fitAll();
    resetYRange();
}

void SbqScopePlot::leaveEvent(QEvent *event)
{
    m_hoverInside = false;
    emit hoverInfoChanged(QString());
    update();
    QWidget::leaveEvent(event);
}

} // namespace dsto
