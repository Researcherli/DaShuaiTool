#pragma once

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QVector>
#include <QWidget>

class QEvent;
class QMouseEvent;
class QPaintEvent;
class QPainter;
class QResizeEvent;
class QScrollBar;
class QWheelEvent;

namespace dsto {

class LogicChannel;
class LogicWaveformData;
struct LogicTransition;

class LogicWaveformView : public QWidget
{
    Q_OBJECT

public:
    static constexpr int MinimumChannelHeight = 48;
    static constexpr int DefaultChannelHeight = 150;
    static constexpr int MaximumChannelHeight = 240;

    explicit LogicWaveformView(QWidget *parent = nullptr);

    void setData(const LogicWaveformData *data);
    void setChannelHeight(int height);
    int channelHeight() const { return m_channelHeight; }
    void setChannelVisible(int channel, bool visible);
    bool isChannelVisible(int channel) const;

    void fitAll();
    void zoomIn();
    void zoomOut();
    void centerOnTime(qint64 timeNs);

    qint64 viewStartNs() const { return m_viewStartNs; }
    qint64 viewEndNs() const { return m_viewEndNs; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void viewRangeChanged(qint64 startNs, qint64 endNs);
    void hoverChanged(bool active, qint64 timeNs, int channel);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    enum class DragMode
    {
        None,
        Pan,
        OverviewMove,
        OverviewResizeLeft,
        OverviewResizeRight
    };

    qint64 dataSpanNs() const;
    qint64 minimumViewDurationNs() const;
    QRectF plotRect() const;
    QRectF overviewRect() const;
    QRectF overviewTrackRect() const;
    QRectF overviewWindowRect() const;
    int visibleChannelCount() const;
    int channelAtY(qreal y, const QRectF &plot) const;

    void updateScrollState();
    void rebuildOverview();
    void setView(qint64 startNs, qint64 requestedDurationNs);
    void zoomAt(double factor, double anchorX);
    void centerAt(qint64 timeNs, qint64 durationNs);

    qreal mapTimeToX(qint64 timeNs, const QRectF &rect) const;
    qint64 mapXToTime(qreal x, const QRectF &rect) const;
    qreal overviewTimeToX(qint64 timeNs, const QRectF &rect) const;
    qint64 overviewXToTime(qreal x, const QRectF &rect) const;
    static qint64 niceStepNs(qint64 durationNs, int targetTicks);
    QString formatAxisTime(qint64 timeNs, qint64 stepNs) const;

    void paintEmptyState(QPainter &painter) const;
    void paintTimeAxis(QPainter &painter, const QRectF &plot) const;
    void paintChannels(QPainter &painter, const QRectF &plot) const;
    void paintChannelExact(QPainter &painter,
                           const LogicChannel &channel,
                           const QRectF &lane,
                           const QRectF &plot) const;
    void paintChannelDense(QPainter &painter,
                           const LogicChannel &channel,
                           const QRectF &lane,
                           const QRectF &plot) const;
    void paintOverview(QPainter &painter, const QRectF &plot) const;
    void paintBottomHint(QPainter &painter, const QRectF &plot) const;

    struct ThemeColors
    {
        QColor background;
        QColor panelBackground;
        QColor plotBackground;
        QColor laneEven;
        QColor laneOdd;
        QColor border;
        QColor text;
        QColor mutedText;
        QColor grid;
        QColor overviewActivity;
        QColor overviewBackground;
        QColor overviewWindowFill;
        QColor overviewWindowBorder;
        QColor overviewHandle;
        QColor hoverLine;
        QColor axisTick;
        QColor axisLabel;
        QColor emptyCard;
        QColor emptyCardBorder;
        QColor emptyFooter;
    };

    void refreshTheme();
    ThemeColors m_colors;

    const LogicWaveformData *m_data = nullptr;
    QVector<bool> m_channelVisible;
    QVector<QVector<int>> m_overviewByChannel;

    QScrollBar *m_vScroll = nullptr;
    bool m_scrollNeeded = false;

    qint64 m_viewStartNs = 0;
    qint64 m_viewEndNs = 1;

    int m_channelHeight = DefaultChannelHeight;

    bool m_hoverActive = false;
    qreal m_hoverX = 0.0;
    qreal m_hoverY = 0.0;
    qint64 m_hoverTimeNs = 0;
    int m_hoverChannel = -1;

    DragMode m_dragMode = DragMode::None;
    QPointF m_pressPos;
    qint64 m_pressViewStartNs = 0;
    qint64 m_pressViewDurationNs = 1;
    bool m_pressMoved = false;
};

} // namespace dsto
