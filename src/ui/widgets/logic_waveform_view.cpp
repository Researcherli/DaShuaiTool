#include "ui/widgets/logic_waveform_view.h"

#include "app/theme.h"

#include "core/logic_waveform_data.h"

#include <QEvent>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QResizeEvent>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>

namespace dsto {

namespace {

constexpr int kLeftGutter = 190;
constexpr int kRightMargin = 10;
constexpr int kTopAxis = 44;
constexpr int kBottomArea = 128;
constexpr int kScrollWidth = 12;
constexpr int kOverviewBuckets = 2048;
constexpr int kOverviewHeight = 88;


} // namespace

LogicWaveformView::LogicWaveformView(QWidget *parent)
    : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    setAttribute(Qt::WA_OpaquePaintEvent);

    m_vScroll = new QScrollBar(Qt::Vertical, this);
    m_vScroll->setVisible(false);
    connect(m_vScroll, &QScrollBar::valueChanged, this, [this]() {
        update();
    });
    connect(&Theme::instance(), &Theme::changed, this, &LogicWaveformView::refreshTheme);
    refreshTheme();
}

void LogicWaveformView::refreshTheme()
{
    const Theme &theme = Theme::instance();
    const Palette &palette = theme.palette();
    const bool dark = theme.isDark();

    m_colors.background = palette.window;
    m_colors.panelBackground = dark ? QColor(0x0D, 0x12, 0x1B) : palette.windowAlt;
    m_colors.plotBackground = dark ? QColor(0x08, 0x0D, 0x15)
                                   : QColor(0xF7, 0xF9, 0xFC);
    m_colors.laneEven = dark ? QColor(0x13, 0x1B, 0x27)
                             : QColor(0xFF, 0xFF, 0xFF);
    m_colors.laneOdd = dark ? QColor(0x10, 0x17, 0x21)
                            : QColor(0xF3, 0xF5, 0xF9);
    m_colors.border = palette.borderStrong;
    m_colors.text = palette.text;
    m_colors.mutedText = palette.textFaint;
    m_colors.grid = Theme::withAlpha(palette.text, dark ? 0.06 : 0.07);
    m_colors.overviewActivity = Theme::withAlpha(palette.accent, 0.62);
    m_colors.overviewBackground = dark ? QColor(0x0D, 0x14, 0x1F)
                                       : palette.surfaceSunken;
    m_colors.overviewWindowFill = Theme::withAlpha(palette.text, dark ? 0.09 : 0.07);
    m_colors.overviewWindowBorder = Theme::withAlpha(palette.accent, 0.90);
    m_colors.overviewHandle = palette.accent;
    m_colors.hoverLine = Theme::withAlpha(palette.text, dark ? 0.24 : 0.28);
    m_colors.axisTick = Theme::withAlpha(palette.text, dark ? 0.38 : 0.42);
    m_colors.axisLabel = palette.textMuted;
    m_colors.emptyCard = dark ? QColor(0x12, 0x1A, 0x26)
                              : palette.surface;
    m_colors.emptyCardBorder = palette.borderStrong;
    m_colors.emptyFooter = palette.textFaint;
    update();
}

void LogicWaveformView::setData(const LogicWaveformData *data)
{
    m_data = data;
    m_dragMode = DragMode::None;
    m_pressMoved = false;
    m_hoverActive = false;
    m_hoverY = 0.0;
    m_hoverTimeNs = data ? data->startNs() : 0;
    m_hoverChannel = -1;
    m_vScroll->setValue(0);

    if (!m_data) {
        m_channelVisible.clear();
        m_overviewByChannel.clear();
        m_scrollNeeded = false;
        m_vScroll->setVisible(false);
        update();
        return;
    }

    m_channelVisible.fill(true, m_data->channelCount());
    rebuildOverview();
    updateScrollState();

    const qint64 span = dataSpanNs();
    setView(m_data->startNs(), span);
    update();
}

void LogicWaveformView::setChannelVisible(int channel, bool visible)
{
    if (channel < 0 || channel >= m_channelVisible.size()) {
        return;
    }
    if (m_channelVisible.at(channel) == visible) {
        return;
    }

    m_channelVisible[channel] = visible;
    updateScrollState();
    update();
}

bool LogicWaveformView::isChannelVisible(int channel) const
{
    return channel >= 0 && channel < m_channelVisible.size()
        && m_channelVisible.at(channel);
}

void LogicWaveformView::setChannelHeight(int height)
{
    const int clamped = qBound(MinimumChannelHeight, height, MaximumChannelHeight);
    if (clamped == m_channelHeight) {
        return;
    }

    const int oldMaximum = m_vScroll->maximum();
    const int oldValue = m_vScroll->value();
    const qreal relativePosition = oldMaximum > 0
        ? static_cast<qreal>(oldValue) / static_cast<qreal>(oldMaximum)
        : 0.0;

    m_channelHeight = clamped;
    updateScrollState();

    if (oldMaximum > 0 && m_vScroll->maximum() > 0) {
        m_vScroll->setValue(qRound(relativePosition * m_vScroll->maximum()));
    }
    update();
}

void LogicWaveformView::fitAll()
{
    if (!m_data || m_data->isEmpty()) {
        return;
    }
    setView(m_data->startNs(), dataSpanNs());
}

void LogicWaveformView::zoomIn()
{
    zoomAt(0.75, plotRect().center().x());
}

void LogicWaveformView::zoomOut()
{
    zoomAt(1.3333333333333333, plotRect().center().x());
}

void LogicWaveformView::centerOnTime(qint64 timeNs)
{
    if (!m_data || m_data->isEmpty()) {
        return;
    }

    const qint64 clamped = qBound(m_data->startNs(), timeNs, m_data->endNs());
    const qint64 duration = m_viewEndNs - m_viewStartNs;
    centerAt(clamped, duration);
    update();
}

QSize LogicWaveformView::sizeHint() const
{
    return QSize(1000, 620);
}

QSize LogicWaveformView::minimumSizeHint() const
{
    return QSize(420, 400);
}

qint64 LogicWaveformView::dataSpanNs() const
{
    if (!m_data || m_data->isEmpty()) {
        return 1;
    }
    return qMax<qint64>(1, m_data->durationNs());
}

qint64 LogicWaveformView::minimumViewDurationNs() const
{
    return qMin<qint64>(dataSpanNs(), 10);
}

QRectF LogicWaveformView::plotRect() const
{
    const int rightMargin = kRightMargin + (m_scrollNeeded ? kScrollWidth : 0);
    return QRectF(kLeftGutter,
                  kTopAxis,
                  qMax(1, width() - kLeftGutter - rightMargin),
                  qMax(1, height() - kTopAxis - kBottomArea));
}

QRectF LogicWaveformView::overviewRect() const
{
    const QRectF plot = plotRect();
    return QRectF(plot.left(), plot.bottom() + 10.0, plot.width(), kOverviewHeight);
}

QRectF LogicWaveformView::overviewTrackRect() const
{
    const QRectF overview = overviewRect();
    return QRectF(overview.left(),
                  overview.top() + 22.0,
                  overview.width(),
                  qMax<qreal>(24.0, overview.height() - 30.0));
}

QRectF LogicWaveformView::overviewWindowRect() const
{
    const QRectF track = overviewTrackRect();
    qreal left = overviewTimeToX(m_viewStartNs, track);
    qreal right = overviewTimeToX(m_viewEndNs, track);
    const qreal minimumWidth = 10.0;

    if (right - left < minimumWidth) {
        const qreal center = (left + right) / 2.0;
        left = qBound(track.left(), center - minimumWidth / 2.0,
                      track.right() - minimumWidth);
        right = left + minimumWidth;
    }

    const qreal extend = 8.0;
    return QRectF(left,
                  track.top() - extend,
                  qMax<qreal>(2.0, right - left),
                  track.height() + extend * 2.0);
}

int LogicWaveformView::visibleChannelCount() const
{
    int count = 0;
    for (const bool visible : m_channelVisible) {
        if (visible) {
            ++count;
        }
    }
    return count;
}

int LogicWaveformView::channelAtY(qreal y, const QRectF &plot) const
{
    if (!m_data || y < plot.top() || y >= plot.bottom()) {
        return -1;
    }

    const int scrollOffset = m_vScroll->value();
    int visibleRow = 0;
    for (int channel = 0; channel < m_data->channelCount(); ++channel) {
        if (!isChannelVisible(channel)) {
            continue;
        }
        const qreal laneTop = plot.top() + visibleRow * m_channelHeight - scrollOffset;
        if (y >= laneTop && y < laneTop + m_channelHeight) {
            return channel;
        }
        ++visibleRow;
    }
    return -1;
}

void LogicWaveformView::updateScrollState()
{
    const int plotHeight = qMax(0, height() - kTopAxis - kBottomArea);
    const int contentHeight = visibleChannelCount() * m_channelHeight;
    m_scrollNeeded = contentHeight > plotHeight;

    m_vScroll->setVisible(m_scrollNeeded);
    if (m_scrollNeeded) {
        m_vScroll->setRange(0, contentHeight - plotHeight);
        m_vScroll->setPageStep(plotHeight);
        m_vScroll->setSingleStep(m_channelHeight);
        const QRectF plot = plotRect();
        m_vScroll->setGeometry(width() - kRightMargin - kScrollWidth,
                               static_cast<int>(plot.top()),
                               kScrollWidth,
                               static_cast<int>(plot.height()));
    } else {
        m_vScroll->setRange(0, 0);
        m_vScroll->setValue(0);
    }
}

void LogicWaveformView::rebuildOverview()
{
    m_overviewByChannel.clear();
    if (!m_data || m_data->isEmpty()) {
        return;
    }

    const qint64 span = dataSpanNs();
    m_overviewByChannel.resize(m_data->channelCount());

    for (int channel = 0; channel < m_data->channelCount(); ++channel) {
        QVector<int> &buckets = m_overviewByChannel[channel];
        buckets.fill(0, kOverviewBuckets);

        const QVector<LogicTransition> &transitions =
            m_data->channels().at(channel).transitions;
        for (int i = 1; i < transitions.size(); ++i) {
            const qint64 relative = transitions.at(i).timeNs - m_data->startNs();
            int bucket = static_cast<int>(
                (static_cast<long double>(relative) / static_cast<long double>(span))
                * kOverviewBuckets);
            bucket = qBound(0, bucket, kOverviewBuckets - 1);
            buckets[bucket] = qMin(65535, buckets.at(bucket) + 1);
        }
    }
}

void LogicWaveformView::setView(qint64 startNs, qint64 requestedDurationNs)
{
    if (!m_data || m_data->isEmpty()) {
        return;
    }

    const qint64 span = dataSpanNs();
    const qint64 minDuration = minimumViewDurationNs();
    const qint64 duration = qBound(minDuration, requestedDurationNs, span);
    const qint64 maxStart = m_data->startNs() + (span - duration);
    const qint64 clampedStart = qBound(m_data->startNs(), startNs, maxStart);
    const bool changed = clampedStart != m_viewStartNs
        || clampedStart + duration != m_viewEndNs;

    m_viewStartNs = clampedStart;
    m_viewEndNs = clampedStart + duration;

    if (changed) {
        emit viewRangeChanged(m_viewStartNs, m_viewEndNs);
    }
    update();
}

void LogicWaveformView::zoomAt(double factor, double anchorX)
{
    if (!m_data || m_data->isEmpty()) {
        return;
    }

    const QRectF plot = plotRect();
    if (plot.width() <= 1.0) {
        return;
    }

    const qint64 oldDuration = m_viewEndNs - m_viewStartNs;
    const double clampedAnchor = qBound(plot.left(), anchorX, plot.right());
    const double ratio = (clampedAnchor - plot.left()) / plot.width();
    qint64 newDuration = static_cast<qint64>(
        std::llround(static_cast<long double>(oldDuration) * factor));
    newDuration = qBound(minimumViewDurationNs(), newDuration, dataSpanNs());

    const long double anchorTime =
        static_cast<long double>(m_viewStartNs)
        + static_cast<long double>(oldDuration) * ratio;
    const qint64 newStart = static_cast<qint64>(
        std::llround(anchorTime - static_cast<long double>(newDuration) * ratio));
    setView(newStart, newDuration);
}

void LogicWaveformView::centerAt(qint64 timeNs, qint64 durationNs)
{
    if (!m_data || m_data->isEmpty()) {
        return;
    }
    setView(timeNs - durationNs / 2, durationNs);
}


qreal LogicWaveformView::mapTimeToX(qint64 timeNs, const QRectF &rect) const
{
    const qint64 duration = qMax<qint64>(1, m_viewEndNs - m_viewStartNs);
    const long double ratio =
        static_cast<long double>(timeNs - m_viewStartNs)
        / static_cast<long double>(duration);
    return rect.left() + static_cast<qreal>(ratio) * rect.width();
}

qint64 LogicWaveformView::mapXToTime(qreal x, const QRectF &rect) const
{
    if (rect.width() <= 0.0) {
        return m_viewStartNs;
    }

    const qreal ratio = qBound(0.0, (x - rect.left()) / rect.width(), 1.0);
    const qint64 duration = m_viewEndNs - m_viewStartNs;
    return m_viewStartNs + static_cast<qint64>(
        std::llround(static_cast<long double>(duration) * ratio));
}

qreal LogicWaveformView::overviewTimeToX(qint64 timeNs, const QRectF &rect) const
{
    if (!m_data || m_data->isEmpty() || rect.width() <= 0.0) {
        return rect.left();
    }

    const qint64 span = dataSpanNs();
    const long double ratio =
        static_cast<long double>(timeNs - m_data->startNs())
        / static_cast<long double>(span);
    return rect.left()
        + static_cast<qreal>(qBound<long double>(0.0L, ratio, 1.0L))
              * rect.width();
}

qint64 LogicWaveformView::overviewXToTime(qreal x, const QRectF &rect) const
{
    if (!m_data || m_data->isEmpty() || rect.width() <= 0.0) {
        return 0;
    }

    const qreal ratio = qBound(0.0, (x - rect.left()) / rect.width(), 1.0);
    return m_data->startNs() + static_cast<qint64>(
        std::llround(static_cast<long double>(dataSpanNs()) * ratio));
}

qint64 LogicWaveformView::niceStepNs(qint64 durationNs, int targetTicks)
{
    if (durationNs <= 0 || targetTicks <= 0) {
        return 1;
    }

    const long double raw =
        static_cast<long double>(durationNs) / static_cast<long double>(targetTicks);
    const long double power = std::floor(std::log10(raw));
    const long double base = std::pow(10.0L, power);
    const long double normalized = raw / base;

    long double nice = 10.0L;
    if (normalized <= 1.0L) {
        nice = 1.0L;
    } else if (normalized <= 2.0L) {
        nice = 2.0L;
    } else if (normalized <= 5.0L) {
        nice = 5.0L;
    }

    long double step = nice * base;
    if (step < 1.0L) {
        step = 1.0L;
    }

    const long double maximum =
        static_cast<long double>(std::numeric_limits<qint64>::max());
    if (step > maximum) {
        step = maximum;
    }
    return qMax<qint64>(1, static_cast<qint64>(std::llround(step)));
}

QString LogicWaveformView::formatAxisTime(qint64 timeNs, qint64 stepNs) const
{
    const long double magnitude = qMax(
        std::fabs(static_cast<long double>(m_viewStartNs)),
        std::fabs(static_cast<long double>(m_viewEndNs)));

    qint64 scale = 1;
    const char *unit = "ns";
    if (magnitude >= 1000000000.0L) {
        scale = 1000000000LL;
        unit = "s";
    } else if (magnitude >= 1000000.0L) {
        scale = 1000000LL;
        unit = "ms";
    } else if (magnitude >= 1000.0L) {
        scale = 1000LL;
        unit = "µs";
    }

    const long double stepInUnit =
        static_cast<long double>(stepNs) / static_cast<long double>(scale);
    int precision = 0;
    if (stepInUnit < 1.0L && stepInUnit > 0.0L) {
        precision = static_cast<int>(
            std::ceil(-std::log10(stepInUnit) - 1e-12L));
        precision = std::clamp(precision, 0, 9);
    }

    const double value =
        static_cast<double>(static_cast<long double>(timeNs)
                            / static_cast<long double>(scale));
    return QStringLiteral("%1 %2")
        .arg(QString::number(value, 'f', precision), QString::fromUtf8(unit));
}

void LogicWaveformView::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), m_colors.background);

    if (!m_data || m_data->isEmpty()) {
        paintEmptyState(painter);
        return;
    }

    const QRectF plot = plotRect();
    const QRectF overview = overviewRect();

    painter.fillRect(QRectF(0, 0, width(), plot.top()), m_colors.panelBackground);
    painter.fillRect(QRectF(0, plot.top(), kLeftGutter, plot.height()), m_colors.panelBackground);
    painter.fillRect(plot, m_colors.plotBackground);

    paintTimeAxis(painter, plot);
    paintChannels(painter, plot);
    paintOverview(painter, plot);
    paintBottomHint(painter, plot);

    painter.setPen(QPen(m_colors.border, 1.0));
    painter.drawLine(QPointF(0, plot.top()), QPointF(plot.right(), plot.top()));
    painter.drawLine(QPointF(plot.left(), plot.top()), QPointF(plot.left(), plot.bottom()));

    if (m_hoverActive && m_dragMode == DragMode::None) {
        const Palette &palette = Theme::instance().palette();
        const QColor accent = palette.accent;
        const qreal x = qBound(plot.left(), m_hoverX, plot.right());

        painter.setPen(QPen(Theme::withAlpha(accent, 0.18), 4.0));
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        painter.setPen(QPen(Theme::withAlpha(accent, 0.92), 1.4, Qt::DashLine));
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));

        const QString timeText = LogicWaveformData::formatTime(m_hoverTimeNs);
        QFont badgeFont = uiFont(10, QFont::DemiBold);
        painter.setFont(badgeFont);
        const QFontMetrics badgeMetrics(badgeFont);
        const qreal badgeWidth = badgeMetrics.horizontalAdvance(timeText) + 20.0;
        const qreal badgeX = qBound(plot.left() + 4.0,
                                    x - badgeWidth / 2.0,
                                    plot.right() - badgeWidth - 4.0);
        const QRectF badge(badgeX, plot.top() - 31.0, badgeWidth, 24.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent);
        painter.drawRoundedRect(badge, 7.0, 7.0);
        painter.setPen(palette.onAccent);
        painter.drawText(badge, Qt::AlignCenter, timeText);
    }
}

void LogicWaveformView::paintEmptyState(QPainter &painter) const
{
    painter.save();

    const qreal cardWidth = qMin<qreal>(560.0, qMax<qreal>(320.0, width() - 80.0));
    const QRectF card((width() - cardWidth) / 2.0,
                      height() / 2.0 - 145.0,
                      cardWidth,
                      290.0);

    painter.setPen(QPen(m_colors.emptyCardBorder, 1.0));
    painter.setBrush(m_colors.emptyCard);
    painter.drawRoundedRect(card, 14.0, 14.0);

    const auto drawStepWave = [&](qreal y, qreal amplitude, const QColor &color, int phase) {
        const qreal left = card.left() + 54.0;
        const qreal right = card.right() - 54.0;
        const qreal segment = (right - left) / 8.0;
        QVector<QPointF> points;
        points.reserve(26);

        bool high = ((phase % 2) == 0);
        qreal previousY = y + (high ? -amplitude : amplitude);
        points.append(QPointF(left, previousY));
        for (int i = 0; i < 8; ++i) {
            high = (((i + phase) % 2) == 0);
            const qreal nextY = y + (high ? -amplitude : amplitude);
            const qreal x = left + i * segment;
            points.append(QPointF(x, previousY));
            points.append(QPointF(x, nextY));
            points.append(QPointF(x + segment, nextY));
            previousY = nextY;
        }

        QPen pen(color, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(points.constData(), static_cast<int>(points.size()));
    };

    drawStepWave(card.top() + 64.0, 18.0, Theme::withAlpha(Theme::instance().palette().accent, 0.78), 0);
    drawStepWave(card.top() + 106.0, 14.0, Theme::withAlpha(Theme::instance().palette().success, 0.68), 1);

    QFont titleFont = font();
    titleFont.setPointSize(15);
    titleFont.setBold(true);
    painter.setFont(titleFont);
    painter.setPen(m_colors.text);
    painter.drawText(QRectF(card.left() + 24.0, card.top() + 143.0,
                            card.width() - 48.0, 36.0),
                     Qt::AlignCenter,
                     QStringLiteral("拖入或打开逻辑分析仪 TXT 文件"));

    QFont hintFont = font();
    hintFont.setPointSize(10);
    painter.setFont(hintFont);
    painter.setPen(m_colors.mutedText);
    painter.drawText(QRectF(card.left() + 36.0, card.top() + 188.0,
                            card.width() - 72.0, 28.0),
                     Qt::AlignCenter,
                     QStringLiteral("支持 UTF-8 / UTF-16 / GB18030，动态通道与 1 ns 时间戳"));

    QFont footerFont = font();
    footerFont.setPointSize(9);
    painter.setFont(footerFont);
    painter.setPen(m_colors.emptyFooter);
    painter.drawText(QRectF(card.left() + 24.0, card.bottom() - 44.0,
                            card.width() - 48.0, 24.0),
                     Qt::AlignCenter,
                     QStringLiteral("滚轮缩放  ·  拖动平移  ·  鼠标悬停自动测量"));

    painter.restore();
}
void LogicWaveformView::paintTimeAxis(QPainter &painter, const QRectF &plot) const
{
    const qint64 duration = qMax<qint64>(1, m_viewEndNs - m_viewStartNs);
    const int targetTicks = qMax(4, static_cast<int>(plot.width() / 115.0));
    const qint64 step = niceStepNs(duration, targetTicks);

    const qint64 remainder = m_viewStartNs % step;
    qint64 first = m_viewStartNs;
    if (remainder != 0) {
        const qint64 offset = step - remainder;
        if (offset > std::numeric_limits<qint64>::max() - first) {
            return;
        }
        first += offset;
    }

    QFont axisFont = font();
    axisFont.setPointSize(9);
    painter.setFont(axisFont);

    painter.save();
    painter.setClipRect(plot);
    for (qint64 tick = first; tick <= m_viewEndNs;) {
        const qreal x = mapTimeToX(tick, plot);
        painter.setPen(QPen(m_colors.grid, 1.0));
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        painter.setPen(QPen(m_colors.axisTick, 1.0));
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.top() + 6.0));
        painter.drawLine(QPointF(x, plot.bottom() - 6.0), QPointF(x, plot.bottom()));
        if (tick > m_viewEndNs - step) {
            break;
        }
        tick += step;
    }
    painter.restore();

    painter.setPen(m_colors.mutedText);
    painter.drawText(QRectF(12, 8, kLeftGutter - 24, 22),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("通道 / 状态"));

    painter.setPen(m_colors.axisLabel);
    for (qint64 tick = first; tick <= m_viewEndNs;) {
        const qreal x = mapTimeToX(tick, plot);
        const QString label = formatAxisTime(tick, step);
        painter.drawText(QRectF(x - 70.0, 4.0, 140.0, 24.0),
                         Qt::AlignHCenter | Qt::AlignVCenter,
                         label);
        if (tick > m_viewEndNs - step) {
            break;
        }
        tick += step;
    }
}

void LogicWaveformView::paintChannels(QPainter &painter, const QRectF &plot) const
{
    if (!m_data) {
        return;
    }

    const int scrollOffset = m_vScroll->value();
    const qint64 stateReferenceNs = m_hoverTimeNs;
    int visibleRow = 0;
    int drawnRows = 0;

    for (int channelIndex = 0; channelIndex < m_data->channelCount(); ++channelIndex) {
        if (!isChannelVisible(channelIndex)) {
            continue;
        }

        const qreal laneTop = plot.top() + visibleRow * m_channelHeight - scrollOffset;
        const QRectF lane(plot.left(), laneTop, plot.width(), m_channelHeight);
        ++visibleRow;

        if (!lane.intersects(plot)) {
            continue;
        }
        ++drawnRows;

        const bool laneHovered = m_hoverActive
            && m_hoverY >= lane.top()
            && m_hoverY < lane.bottom();
        QColor laneColor = ((visibleRow - 1) % 2 == 0) ? m_colors.laneEven : m_colors.laneOdd;
        if (laneHovered) {
            laneColor = Theme::blend(laneColor, Theme::instance().palette().accent, 0.10);
        }

        painter.save();
        painter.setClipRect(QRectF(0, plot.top(), plot.right(), plot.height()));
        painter.fillRect(QRectF(0, lane.top(), plot.right(), lane.height()), laneColor);

        painter.setPen(QPen(Theme::withAlpha(m_colors.text, 0.05), 1.0));
        painter.drawLine(QPointF(plot.left(), lane.center().y()),
                         QPointF(plot.right(), lane.center().y()));

        painter.setPen(QPen(m_colors.border, 1.0));
        painter.drawLine(QPointF(0, lane.bottom()), QPointF(plot.right(), lane.bottom()));
        painter.restore();

        const LogicChannel &channel = m_data->channels().at(channelIndex);

        painter.save();
        painter.setClipRect(QRectF(0, plot.top(), kLeftGutter - 1, plot.height()));

        const QRectF indicator(10.0,
                               lane.top() + 12.0,
                               4.0,
                               qMax<qreal>(8.0, lane.height() - 24.0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(channel.color);
        painter.drawRoundedRect(indicator, 2.0, 2.0);

        QFont nameFont = font();
        nameFont.setBold(true);
        nameFont.setPointSize(10);
        painter.setFont(nameFont);
        painter.setPen(m_colors.text);

        const QFontMetrics nameMetrics(nameFont);
        const QString elidedName = nameMetrics.elidedText(
            channel.name, Qt::ElideRight, kLeftGutter - 44);
        painter.drawText(QRectF(24.0,
                                lane.top() + lane.height() * 0.10,
                                kLeftGutter - 36.0,
                                24.0),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         elidedName);

        const qreal detailTop = lane.top() + lane.height() * 0.52;
        QFont detailFont = font();
        detailFont.setPointSize(8);
        painter.setFont(detailFont);
        painter.setPen(m_colors.mutedText);
        painter.drawText(QRectF(24.0, detailTop, kLeftGutter - 92.0, 22.0),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("跳变 %1").arg(channel.edgeCount));

        const quint8 currentState = m_data->stateAt(channelIndex, stateReferenceNs);
        const QRectF statePill(kLeftGutter - 64.0, detailTop - 1.0, 52.0, 24.0);
        QColor pillFill = channel.color;
        pillFill.setAlpha(laneHovered ? 76 : 48);
        QColor pillBorder = channel.color;
        pillBorder.setAlpha(190);

        painter.setPen(QPen(pillBorder, 1.0));
        painter.setBrush(pillFill);
        painter.drawRoundedRect(statePill, 7.0, 7.0);
        QFont stateFont = font();
        stateFont.setPointSize(8);
        stateFont.setBold(true);
        painter.setFont(stateFont);
        painter.setPen(m_colors.text);
        painter.drawText(statePill,
                         Qt::AlignCenter,
                         QStringLiteral("状态 %1").arg(static_cast<int>(currentState)));
        painter.restore();

        painter.save();
        painter.setClipRect(plot);
        painter.setPen(QPen(channel.color, 2.0, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        painter.setBrush(Qt::NoBrush);

        const auto firstAfterStart = std::upper_bound(
            channel.transitions.cbegin(),
            channel.transitions.cend(),
            m_viewStartNs,
            [](qint64 value, const LogicTransition &transition) {
                return value < transition.timeNs;
            });
        const auto firstAfterEnd = std::upper_bound(
            channel.transitions.cbegin(),
            channel.transitions.cend(),
            m_viewEndNs,
            [](qint64 value, const LogicTransition &transition) {
                return value < transition.timeNs;
            });
        const qsizetype visibleTransitionCount = firstAfterEnd - firstAfterStart;
        const qsizetype denseThreshold =
            qMax<qsizetype>(64, static_cast<qsizetype>(plot.width() * 4.0));

        if (visibleTransitionCount > denseThreshold) {
            paintChannelDense(painter, channel, lane, plot);
        } else {
            paintChannelExact(painter, channel, lane, plot);
        }

        if (m_hoverActive && m_hoverChannel == channelIndex) {
            const LogicMeasurement measurement =
                m_data->measureAt(channelIndex, m_hoverTimeNs);
            if (measurement.hasPulseWidth
                && measurement.segmentEndNs > measurement.segmentStartNs) {
                const qreal startX = qBound(
                    plot.left(),
                    mapTimeToX(measurement.segmentStartNs, plot),
                    plot.right());
                const qreal endX = qBound(
                    plot.left(),
                    mapTimeToX(measurement.segmentEndNs, plot),
                    plot.right());

                if (endX - startX >= 6.0) {
                    const Palette &palette = Theme::instance().palette();
                    const QColor accent = palette.accent;
                    const QColor pulseFill = Theme::withAlpha(
                        accent, Theme::instance().isDark() ? 0.14 : 0.10);

                    painter.setPen(Qt::NoPen);
                    painter.setBrush(pulseFill);
                    painter.drawRoundedRect(
                        QRectF(startX,
                               lane.top() + 4.0,
                               endX - startX,
                               qMax<qreal>(8.0, lane.height() - 8.0)),
                        6.0,
                        6.0);

                    painter.setPen(QPen(Theme::withAlpha(accent, 0.72), 1.2));
                    painter.drawLine(QPointF(startX, lane.top() + 9.0),
                                     QPointF(startX, lane.bottom() - 9.0));
                    painter.drawLine(QPointF(endX, lane.top() + 9.0),
                                     QPointF(endX, lane.bottom() - 9.0));

                    const qreal arrowLeft = startX + 7.0;
                    const qreal arrowRight = endX - 7.0;
                    const qreal arrowY = lane.center().y() + 8.0;
                    if (arrowRight > arrowLeft + 6.0) {
                        painter.setPen(QPen(accent, 1.5, Qt::SolidLine, Qt::RoundCap));
                        painter.drawLine(QPointF(arrowLeft, arrowY),
                                         QPointF(arrowRight, arrowY));
                        painter.drawLine(QPointF(arrowLeft, arrowY),
                                         QPointF(arrowLeft + 7.0, arrowY - 5.0));
                        painter.drawLine(QPointF(arrowLeft, arrowY),
                                         QPointF(arrowLeft + 7.0, arrowY + 5.0));
                        painter.drawLine(QPointF(arrowRight, arrowY),
                                         QPointF(arrowRight - 7.0, arrowY - 5.0));
                        painter.drawLine(QPointF(arrowRight, arrowY),
                                         QPointF(arrowRight - 7.0, arrowY + 5.0));
                    }

                    const QString pulseLabel =
                        QStringLiteral("脉宽 %1")
                            .arg(LogicWaveformData::formatDurationCompact(
                                measurement.pulseWidthNs));
                    QFont labelFont = uiFont(10, QFont::DemiBold);
                    painter.setFont(labelFont);
                    const QFontMetrics labelMetrics(labelFont);
                    const qreal labelWidth = labelMetrics.horizontalAdvance(pulseLabel) + 16.0;
                    const qreal labelX = qBound(
                        plot.left() + 4.0,
                        (startX + endX) / 2.0 - labelWidth / 2.0,
                        plot.right() - labelWidth - 4.0);
                    const QRectF labelRect(labelX,
                                           lane.top() + 7.0,
                                           labelWidth,
                                           23.0);
                    painter.setPen(QPen(Theme::withAlpha(accent, 0.85), 1.0));
                    painter.setBrush(m_colors.panelBackground);
                    painter.drawRoundedRect(labelRect, 7.0, 7.0);
                    painter.setPen(accent);
                    painter.drawText(labelRect, Qt::AlignCenter, pulseLabel);
                }
            }
        }
        painter.restore();
    }

    if (drawnRows == 0) {
        painter.setPen(m_colors.mutedText);
        painter.drawText(plot, Qt::AlignCenter, QStringLiteral("所有通道均已隐藏"));
    }
}
void LogicWaveformView::paintChannelExact(QPainter &painter,
                                     const LogicChannel &channel,
                                     const QRectF &lane,
                                     const QRectF &plot) const
{
    const QVector<LogicTransition> &transitions = channel.transitions;
    if (transitions.isEmpty()) {
        return;
    }

    const qreal highY = lane.top() + lane.height() * 0.20;
    const qreal lowY = lane.top() + lane.height() * 0.80;

    auto it = std::upper_bound(
        transitions.cbegin(),
        transitions.cend(),
        m_viewStartNs,
        [](qint64 value, const LogicTransition &transition) {
            return value < transition.timeNs;
        });

    quint8 state = 0;
    if (it != transitions.cbegin()) {
        state = std::prev(it)->state;
    }

    qint64 segmentStart = m_viewStartNs;
    for (; it != transitions.cend() && it->timeNs <= m_viewEndNs; ++it) {
        const qint64 edgeTime = it->timeNs;
        const qreal x0 = mapTimeToX(segmentStart, plot);
        const qreal x1 = mapTimeToX(edgeTime, plot);
        const qreal oldY = state ? highY : lowY;
        const qreal newY = it->state ? highY : lowY;

        if (x1 >= x0) {
            painter.drawLine(QPointF(x0, oldY), QPointF(x1, oldY));
        }
        if (edgeTime >= m_viewStartNs) {
            painter.drawLine(QPointF(x1, oldY), QPointF(x1, newY));
        }

        state = it->state;
        segmentStart = edgeTime;
    }

    const qreal finalX0 = mapTimeToX(segmentStart, plot);
    const qreal finalX1 = mapTimeToX(m_viewEndNs, plot);
    const qreal finalY = state ? highY : lowY;
    if (finalX1 >= finalX0) {
        painter.drawLine(QPointF(finalX0, finalY), QPointF(finalX1, finalY));
    }
}

void LogicWaveformView::paintChannelDense(QPainter &painter,
                                     const LogicChannel &channel,
                                     const QRectF &lane,
                                     const QRectF &plot) const
{
    const QVector<LogicTransition> &transitions = channel.transitions;
    if (transitions.isEmpty()) {
        return;
    }

    const qreal highY = lane.top() + lane.height() * 0.20;
    const qreal lowY = lane.top() + lane.height() * 0.80;
    const int leftPixel = qMax(0, static_cast<int>(std::floor(plot.left())));
    const int rightPixel = qMin(width(), static_cast<int>(std::ceil(plot.right())));
    if (rightPixel <= leftPixel) {
        return;
    }

    auto iterator = std::upper_bound(
        transitions.cbegin(),
        transitions.cend(),
        m_viewStartNs,
        [](qint64 value, const LogicTransition &transition) {
            return value < transition.timeNs;
        });
    qsizetype index = iterator - transitions.cbegin();

    quint8 activeState = 0;
    if (index > 0) {
        activeState = transitions.at(index - 1).state;
    }

    const qint64 duration = qMax<qint64>(1, m_viewEndNs - m_viewStartNs);
    bool havePreviousState = false;
    quint8 previousEndState = activeState;

    for (int pixel = leftPixel; pixel < rightPixel; ++pixel) {
        const qreal ratio0 = qBound(0.0, (pixel - plot.left()) / plot.width(), 1.0);
        const qreal ratio1 = qBound(0.0, (pixel + 1 - plot.left()) / plot.width(), 1.0);
        const qint64 pixelStart = m_viewStartNs + static_cast<qint64>(
            std::llround(static_cast<long double>(duration) * ratio0));
        const qint64 pixelEnd = m_viewStartNs + static_cast<qint64>(
            std::llround(static_cast<long double>(duration) * ratio1));

        while (index < transitions.size() && transitions.at(index).timeNs < pixelStart) {
            activeState = transitions.at(index).state;
            ++index;
        }

        const quint8 startState = activeState;
        if (havePreviousState && previousEndState != startState) {
            painter.drawLine(QPointF(pixel, highY), QPointF(pixel, lowY));
        }

        bool changed = false;
        qint64 firstEdgeTime = pixelStart;
        while (index < transitions.size() && transitions.at(index).timeNs < pixelEnd) {
            if (!changed) {
                firstEdgeTime = transitions.at(index).timeNs;
                changed = true;
            }
            activeState = transitions.at(index).state;
            ++index;
        }

        const qreal activeY = activeState ? highY : lowY;
        painter.drawLine(QPointF(pixel, activeY), QPointF(pixel + 1, activeY));

        if (changed) {
            const qreal edgeX = qBound(
                static_cast<qreal>(pixel),
                mapTimeToX(firstEdgeTime, plot),
                static_cast<qreal>(pixel + 1));
            painter.drawLine(QPointF(edgeX, highY), QPointF(edgeX, lowY));
        }

        previousEndState = activeState;
        havePreviousState = true;
    }
}
void LogicWaveformView::paintOverview(QPainter &painter, const QRectF &plot) const
{
    Q_UNUSED(plot)

    const QRectF overview = overviewRect();
    const QRectF track = overviewTrackRect();
    const bool hasData = m_data && !m_data->isEmpty();
    const Palette &palette = Theme::instance().palette();

    QFont titleFont = uiFont(10, QFont::DemiBold);
    painter.setFont(titleFont);
    painter.setPen(m_colors.text);
    painter.drawText(QRectF(12, overview.top() + 20.0, kLeftGutter - 24.0, 22.0),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("全局概览"));

    QFont detailFont = uiFont(9);
    painter.setFont(detailFont);
    painter.setPen(m_colors.mutedText);
    painter.drawText(QRectF(12, overview.top() + 41.0, kLeftGutter - 24.0, 20.0),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     hasData ? LogicWaveformData::formatDurationCompact(dataSpanNs())
                             : QStringLiteral("—"));

    QPainterPath trackPath;
    trackPath.addRoundedRect(track.adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);
    painter.fillPath(trackPath, m_colors.overviewBackground);
    painter.setPen(QPen(m_colors.border, 1.0));
    painter.drawPath(trackPath);

    painter.save();
    painter.setClipRect(overview);

    if (!hasData) {
        painter.restore();
        return;
    }

    const qint64 span = dataSpanNs();

    // 全局时间刻度
    QFont tickFont = uiFont(9);
    painter.setFont(tickFont);
    const QFontMetrics tickMetrics(tickFont);
    for (int i = 0; i <= 4; ++i) {
        const qreal x = track.left() + track.width() * (static_cast<qreal>(i) / 4.0);
        painter.setPen(QPen(Theme::withAlpha(m_colors.text, 0.10), 1.0));
        painter.drawLine(QPointF(x, track.top() + 2.0),
                         QPointF(x, track.bottom() - 2.0));

        const qint64 tickTime = static_cast<qint64>(
            static_cast<long double>(span) * static_cast<long double>(i) / 4.0L);
        const QString label = i == 0
            ? QStringLiteral("0")
            : LogicWaveformData::formatDurationCompact(tickTime);

        QRectF labelRect(x - 44.0, overview.top() + 2.0, 88.0, 18.0);
        Qt::Alignment alignment = Qt::AlignHCenter | Qt::AlignVCenter;
        if (i == 0) {
            labelRect = QRectF(track.left(), overview.top() + 2.0, 88.0, 18.0);
            alignment = Qt::AlignLeft | Qt::AlignVCenter;
        } else if (i == 4) {
            labelRect = QRectF(track.right() - 88.0, overview.top() + 2.0, 88.0, 18.0);
            alignment = Qt::AlignRight | Qt::AlignVCenter;
        }
        painter.setPen(m_colors.mutedText);
        painter.drawText(labelRect,
                         alignment,
                         tickMetrics.elidedText(label, Qt::ElideRight, 86));
    }

    QVector<int> visibleChannels;
    for (int channel = 0; channel < m_data->channelCount(); ++channel) {
        if (isChannelVisible(channel)) {
            visibleChannels.append(channel);
        }
    }

    painter.save();
    painter.setClipPath(trackPath);

    if (visibleChannels.isEmpty()) {
        painter.setPen(m_colors.mutedText);
        painter.setFont(uiFont(10));
        painter.drawText(track, Qt::AlignCenter, QStringLiteral("所有通道均已隐藏"));
    } else if (visibleChannels.size() <= 4) {
        const int count = visibleChannels.size();
        const qreal laneHeight = track.height() / static_cast<qreal>(count);
        const int leftPixel = qMax(0, static_cast<int>(std::floor(track.left())));
        const int rightPixel = qMin(width(), static_cast<int>(std::ceil(track.right())));

        for (int row = 0; row < count; ++row) {
            const int channelIndex = visibleChannels.at(row);
            const LogicChannel &channel = m_data->channels().at(channelIndex);
            const QRectF lane(track.left() + 2.0,
                              track.top() + row * laneHeight + 2.0,
                              track.width() - 4.0,
                              laneHeight - 4.0);
            painter.fillRect(lane, Theme::withAlpha(m_colors.text, row % 2 == 0 ? 0.018 : 0.035));

            if (row + 1 < count) {
                const qreal dividerY = track.top() + (row + 1) * laneHeight;
                painter.setPen(QPen(Theme::withAlpha(m_colors.border, 0.55), 1.0));
                painter.drawLine(QPointF(track.left() + 4.0, dividerY),
                                 QPointF(track.right() - 4.0, dividerY));
            }

            const qreal highY = lane.top() + lane.height() * 0.22;
            const qreal lowY = lane.top() + lane.height() * 0.78;
            QColor waveColor = channel.color;
            waveColor.setAlpha(220);
            painter.setPen(QPen(waveColor, 1.15));

            const QVector<LogicTransition> &transitions = channel.transitions;
            qsizetype index = transitions.isEmpty() ? 0 : 1;
            quint8 state = transitions.isEmpty() ? 0 : transitions.first().state;

            for (int pixel = leftPixel; pixel < rightPixel; ++pixel) {
                const qint64 t0 = overviewXToTime(static_cast<qreal>(pixel), track);
                const qint64 t1 = overviewXToTime(static_cast<qreal>(pixel + 1), track);
                const qint64 pixelEnd = qMax(t0, t1);

                while (index < transitions.size() && transitions.at(index).timeNs < t0) {
                    state = transitions.at(index).state;
                    ++index;
                }

                const quint8 startState = state;
                bool changed = false;
                quint8 endState = state;
                while (index < transitions.size() && transitions.at(index).timeNs < pixelEnd) {
                    endState = transitions.at(index).state;
                    changed = true;
                    ++index;
                }

                const qreal startY = startState ? highY : lowY;
                if (changed) {
                    const qreal endY = endState ? highY : lowY;
                    painter.drawLine(QPointF(pixel, startY), QPointF(pixel, endY));
                } else {
                    painter.drawLine(QPointF(pixel, startY), QPointF(pixel + 1, startY));
                }
                state = endState;
            }
        }
    } else {
        QVector<int> combined(kOverviewBuckets, 0);
        for (int channelIndex : visibleChannels) {
            const QVector<int> &buckets = m_overviewByChannel.at(channelIndex);
            for (int i = 0; i < kOverviewBuckets; ++i) {
                combined[i] += buckets.at(i);
            }
        }

        const int maximum = *std::max_element(combined.cbegin(), combined.cend());
        const int pixelCount = qMax(1, static_cast<int>(std::ceil(track.width())));
        if (maximum > 0) {
            for (int pixel = 0; pixel < pixelCount; ++pixel) {
                const int bucket = qBound(
                    0,
                    static_cast<int>(static_cast<long double>(pixel) / pixelCount
                                     * kOverviewBuckets),
                    kOverviewBuckets - 1);
                if (combined.at(bucket) <= 0) {
                    continue;
                }
                const qreal height = qMax(
                    1.0,
                    static_cast<qreal>(combined.at(bucket))
                        / static_cast<qreal>(maximum) * (track.height() - 6.0));
                painter.fillRect(QRectF(track.left() + pixel,
                                        track.bottom() - height - 2.0,
                                        1.0,
                                        height),
                                 m_colors.overviewActivity);
            }
        }
        painter.setFont(uiFont(9));
        painter.setPen(m_colors.mutedText);
        painter.drawText(track.adjusted(8, 4, -8, -4),
                         Qt::AlignRight | Qt::AlignTop,
                         QStringLiteral("%1 个通道活动").arg(visibleChannels.size()));
    }
    painter.restore();

    // 卡尺式当前视窗：上下突出轨道，便于辨认和拖动。
    const QRectF window = overviewWindowRect();
    const QColor accent = palette.accent;
    painter.setPen(QPen(Theme::withAlpha(accent, 0.95), 2.0));
    painter.setBrush(Theme::withAlpha(accent, Theme::instance().isDark() ? 0.16 : 0.12));
    painter.drawRoundedRect(window, 6.0, 6.0);
    painter.setPen(QPen(Theme::withAlpha(palette.onAccent, 0.28), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(window.adjusted(2.0, 2.0, -2.0, -2.0), 4.0, 4.0);

    const qreal handleWidth = 6.0;
    const QRectF leftHandle(window.left() + 2.0,
                            window.top() + 8.0,
                            handleWidth,
                            qMax<qreal>(8.0, window.height() - 16.0));
    const QRectF rightHandle(window.right() - handleWidth - 2.0,
                             window.top() + 8.0,
                             handleWidth,
                             qMax<qreal>(8.0, window.height() - 16.0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(accent);
    painter.drawRoundedRect(leftHandle, 3.0, 3.0);
    painter.drawRoundedRect(rightHandle, 3.0, 3.0);

    const QColor gripColor = Theme::withAlpha(
        Theme::instance().isDark() ? palette.onAccent : palette.window, 0.55);
    painter.setPen(QPen(gripColor, 1.0));
    for (int i = 0; i < 2; ++i) {
        const qreal offset = (i == 0 ? -2.0 : 2.0);
        painter.drawLine(QPointF(leftHandle.center().x() + offset, leftHandle.top() + 5.0),
                         QPointF(leftHandle.center().x() + offset, leftHandle.bottom() - 5.0));
        painter.drawLine(QPointF(rightHandle.center().x() + offset, rightHandle.top() + 5.0),
                         QPointF(rightHandle.center().x() + offset, rightHandle.bottom() - 5.0));
    }

    const bool fullRange = m_viewStartNs <= m_data->startNs()
        && m_viewEndNs >= m_data->endNs();
    const QString badgeText = QStringLiteral("%1  %2")
        .arg(fullRange ? QStringLiteral("完整范围") : QStringLiteral("当前视窗"),
             LogicWaveformData::formatDurationCompact(m_viewEndNs - m_viewStartNs));
    QFont badgeFont = uiFont(10, QFont::DemiBold);
    painter.setFont(badgeFont);
    const QFontMetrics badgeMetrics(badgeFont);
    const qreal badgeWidth = badgeMetrics.horizontalAdvance(badgeText) + 18.0;
    const qreal badgeHeight = 22.0;
    const qreal badgeX = qBound(track.left() + 4.0,
                                window.center().x() - badgeWidth / 2.0,
                                track.right() - badgeWidth - 4.0);
    const QRectF badge(badgeX, overview.top() + 1.0, badgeWidth, badgeHeight);
    painter.setPen(Qt::NoPen);
    painter.setBrush(accent);
    painter.drawRoundedRect(badge, 7.0, 7.0);
    painter.setPen(palette.onAccent);
    painter.drawText(badge, Qt::AlignCenter, badgeText);

    painter.restore();
}

void LogicWaveformView::paintBottomHint(QPainter &painter, const QRectF &plot) const
{
    if (!m_data || m_data->isEmpty()) {
        return;
    }

    QFont hintFont = uiFont(9);
    painter.setFont(hintFont);
    const QFontMetrics metrics(hintFont);

    const QRectF hintRect(plot.left(),
                          overviewRect().bottom() + 4.0,
                          plot.width(),
                          18.0);

    const QString rightText = QStringLiteral("拖动视窗 · 拖边缘缩放 · 双击全览");
    const qreal rightWidth = metrics.horizontalAdvance(rightText);
    const qreal leftWidth = qMax<qreal>(0.0, hintRect.width() - rightWidth - 18.0);

    QString leftText;
    QColor leftColor = m_colors.mutedText;
    if (m_hoverActive && plot.contains(QPointF(m_hoverX, plot.center().y()))) {
        const int channel = channelAtY(m_hoverY, plot);
        if (channel >= 0 && channel < m_data->channelCount()) {
            leftText = QStringLiteral("鼠标 %1   |   %2   |   右侧自动测量")
                           .arg(LogicWaveformData::formatTime(m_hoverTimeNs),
                                m_data->channels().at(channel).name);
        } else {
            leftText = QStringLiteral("鼠标 %1").arg(LogicWaveformData::formatTime(m_hoverTimeNs));
        }
        leftColor = m_colors.text;
    } else {
        leftText = QStringLiteral("视窗 %1 → %2  ·  %3")
                       .arg(LogicWaveformData::formatTime(m_viewStartNs),
                            LogicWaveformData::formatTime(m_viewEndNs),
                            LogicWaveformData::formatDurationCompact(m_viewEndNs - m_viewStartNs));
    }

    painter.setPen(leftColor);
    painter.drawText(QRectF(hintRect.left(), hintRect.top(), leftWidth, hintRect.height()),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     metrics.elidedText(leftText, Qt::ElideRight, static_cast<int>(leftWidth)));
    painter.setPen(m_colors.mutedText);
    painter.drawText(QRectF(hintRect.right() - rightWidth,
                            hintRect.top(),
                            rightWidth,
                            hintRect.height()),
                     Qt::AlignRight | Qt::AlignVCenter,
                     rightText);
}
void LogicWaveformView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateScrollState();
}

void LogicWaveformView::wheelEvent(QWheelEvent *event)
{
    if (!m_data || m_data->isEmpty()) {
        event->ignore();
        return;
    }

    const int delta = event->angleDelta().y();
    if (delta == 0) {
        event->ignore();
        return;
    }

    const double steps = static_cast<double>(delta) / 120.0;
    const QPointF pos = event->position();
    const QRectF overview = overviewRect();
    const QRectF track = overviewTrackRect();

    if (overview.contains(pos)) {
        const qint64 anchorTime = overviewXToTime(pos.x(), track);
        const qint64 oldDuration = m_viewEndNs - m_viewStartNs;
        qint64 newDuration = static_cast<qint64>(
            std::llround(static_cast<long double>(oldDuration)
                         * std::pow(0.78, steps)));
        newDuration = qBound(minimumViewDurationNs(), newDuration, dataSpanNs());

        const long double ratio = oldDuration > 0
            ? static_cast<long double>(anchorTime - m_viewStartNs)
                  / static_cast<long double>(oldDuration)
            : 0.5L;
        const qint64 newStart = static_cast<qint64>(
            std::llround(static_cast<long double>(anchorTime)
                         - static_cast<long double>(newDuration) * ratio));
        setView(newStart, newDuration);
    } else if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        const qint64 duration = m_viewEndNs - m_viewStartNs;
        const qint64 shift = static_cast<qint64>(
            std::llround(-steps * static_cast<long double>(duration) * 0.12L));
        setView(m_viewStartNs + shift, duration);
    } else {
        zoomAt(std::pow(0.78, steps), pos.x());
    }

    event->accept();
}

void LogicWaveformView::mousePressEvent(QMouseEvent *event)
{
    if (!m_data || m_data->isEmpty() || event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }

    const QPointF pos = event->position();
    const QRectF plot = plotRect();
    const QRectF overview = overviewRect();
    const QRectF track = overviewTrackRect();

    if (overview.contains(pos)) {
        const QRectF window = overviewWindowRect();
        const qreal edgeTolerance = 8.0;
        const qint64 duration = m_viewEndNs - m_viewStartNs;

        m_pressPos = pos;
        m_pressViewStartNs = m_viewStartNs;
        m_pressViewDurationNs = duration;
        m_pressMoved = false;

        if (qAbs(pos.x() - window.left()) <= edgeTolerance) {
            m_dragMode = DragMode::OverviewResizeLeft;
            setCursor(Qt::SizeHorCursor);
        } else if (qAbs(pos.x() - window.right()) <= edgeTolerance) {
            m_dragMode = DragMode::OverviewResizeRight;
            setCursor(Qt::SizeHorCursor);
        } else {
            if (!window.contains(pos)) {
                centerAt(overviewXToTime(pos.x(), track), duration);
                m_pressViewStartNs = m_viewStartNs;
                m_pressViewDurationNs = m_viewEndNs - m_viewStartNs;
            }
            m_dragMode = DragMode::OverviewMove;
            setCursor(Qt::ClosedHandCursor);
        }

        event->accept();
        return;
    }

    if (plot.contains(pos)) {
        m_dragMode = DragMode::Pan;
        m_pressPos = pos;
        m_pressViewStartNs = m_viewStartNs;
        m_pressViewDurationNs = m_viewEndNs - m_viewStartNs;
        m_pressMoved = false;
        event->accept();
        return;
    }

    QWidget::mousePressEvent(event);
}

void LogicWaveformView::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF pos = event->position();
    const QRectF plot = plotRect();
    const QRectF overview = overviewRect();
    const QRectF track = overviewTrackRect();

    const bool wasHoverActive = m_hoverActive;
    const qint64 previousHoverTime = m_hoverTimeNs;
    const int previousHoverChannel = m_hoverChannel;
    m_hoverActive = plot.contains(pos);
    m_hoverX = pos.x();
    m_hoverY = pos.y();

    if (m_hoverActive) {
        m_hoverTimeNs = mapXToTime(m_hoverX, plot);
        m_hoverChannel = channelAtY(m_hoverY, plot);
        if (!wasHoverActive
            || m_hoverTimeNs != previousHoverTime
            || m_hoverChannel != previousHoverChannel) {
            emit hoverChanged(true, m_hoverTimeNs, m_hoverChannel);
        }
    } else if (wasHoverActive) {
        emit hoverChanged(false, m_hoverTimeNs, m_hoverChannel);
    }

    if (m_dragMode == DragMode::OverviewMove
        && event->buttons().testFlag(Qt::LeftButton)) {
        const qint64 delta = overviewXToTime(pos.x(), track)
            - overviewXToTime(m_pressPos.x(), track);
        setView(m_pressViewStartNs + delta, m_pressViewDurationNs);
    } else if (m_dragMode == DragMode::OverviewResizeLeft
               && event->buttons().testFlag(Qt::LeftButton)) {
        const qint64 fixedEnd = m_pressViewStartNs + m_pressViewDurationNs;
        const qint64 minimumDuration = minimumViewDurationNs();
        const qint64 maximumStart = qMax(m_data->startNs(), fixedEnd - minimumDuration);
        qint64 newStart = overviewXToTime(pos.x(), track);
        newStart = qBound(m_data->startNs(), newStart, maximumStart);
        setView(newStart, fixedEnd - newStart);
    } else if (m_dragMode == DragMode::OverviewResizeRight
               && event->buttons().testFlag(Qt::LeftButton)) {
        const qint64 fixedStart = m_pressViewStartNs;
        const qint64 newEnd = overviewXToTime(pos.x(), track);
        const qint64 duration = qMax(minimumViewDurationNs(), newEnd - fixedStart);
        setView(fixedStart, duration);
    } else if (m_dragMode == DragMode::Pan
               && event->buttons().testFlag(Qt::LeftButton)) {
        if (!m_pressMoved && qAbs(pos.x() - m_pressPos.x()) >= 4.0) {
            m_pressMoved = true;
            setCursor(Qt::ClosedHandCursor);
        }

        if (m_pressMoved && plot.width() > 0.0) {
            const long double deltaRatio =
                (m_pressPos.x() - pos.x()) / plot.width();
            const qint64 shift = static_cast<qint64>(
                std::llround(deltaRatio * m_pressViewDurationNs));
            setView(m_pressViewStartNs + shift, m_pressViewDurationNs);
        }
    } else if (m_dragMode == DragMode::None && overview.contains(pos)) {
        const QRectF window = overviewWindowRect();
        if (qAbs(pos.x() - window.left()) <= 8.0
            || qAbs(pos.x() - window.right()) <= 8.0) {
            setCursor(Qt::SizeHorCursor);
        } else if (window.contains(pos)) {
            setCursor(Qt::OpenHandCursor);
        } else {
            setCursor(Qt::PointingHandCursor);
        }
    } else if (m_dragMode == DragMode::None && plot.contains(pos)) {
        setCursor(Qt::CrossCursor);
    }

    update();
    event->accept();
}

void LogicWaveformView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragMode = DragMode::None;
        m_pressMoved = false;

        const QPointF pos = event->position();
        if (overviewRect().contains(pos)) {
            const QRectF window = overviewWindowRect();
            if (qAbs(pos.x() - window.left()) <= 8.0
                || qAbs(pos.x() - window.right()) <= 8.0) {
                setCursor(Qt::SizeHorCursor);
            } else if (window.contains(pos)) {
                setCursor(Qt::OpenHandCursor);
            } else {
                setCursor(Qt::PointingHandCursor);
            }
        } else {
            setCursor(Qt::CrossCursor);
        }

        event->accept();
        return;
    }

    QWidget::mouseReleaseEvent(event);
}

void LogicWaveformView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton
        && overviewRect().contains(event->position())) {
        fitAll();
        event->accept();
        return;
    }

    QWidget::mouseDoubleClickEvent(event);
}

void LogicWaveformView::leaveEvent(QEvent *event)
{
    const bool wasHoverActive = m_hoverActive;
    m_hoverActive = false;
    m_hoverY = 0.0;
    setCursor(Qt::CrossCursor);
    if (wasHoverActive) {
        emit hoverChanged(false, m_hoverTimeNs, m_hoverChannel);
    }
    update();
    QWidget::leaveEvent(event);
}

} // namespace dsto