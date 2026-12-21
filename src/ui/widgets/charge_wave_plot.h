#pragma once

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>
#include <QtGlobal>

class QEvent;
class QMouseEvent;
class QWheelEvent;

namespace dsto {

/// 充电协议波形图：完整历史缓存、实时滚动窗口、X/Y 轴连续缩放与拖动平移。
class ChargeWavePlot : public QWidget
{
    Q_OBJECT

public:
    enum class ZoomAxis { X, Y };

    explicit ChargeWavePlot(QWidget *parent = nullptr);

    /// 设置通道名并清空历史数据（切换分组时调用，同时重置缩放）
    void setChannels(const QStringList &names);
    QStringList channelNames() const { return m_names; }
    int channelCount() const { return m_channels.size(); }

    void setPlaceholder(const QString &text);
    /// 当前显示窗口点数（随 X 轴缩放变化）
    int visiblePoints() const { return m_viewPoints; }
    void setPeriodMs(quint16 periodMs);
    quint16 periodMs() const { return m_periodMs; }

    void clearData();
    void appendBatch(int channels, const QVector<quint16> &interleavedValues);

    int sampleCount() const { return m_samples; }
    double latestValue(int channel) const;

    /// 按通道名映射到固定配色，页面中的电压值圆点也复用这套颜色
    QColor seriesColor(int channel) const;

    double zoomX() const { return m_zoomX; }
    double zoomY() const { return m_zoomY; }
    bool isZoomed() const;
    bool isViewingHistory() const { return m_viewEndOffset > 0 && m_samples > 0; }
    int viewEndOffset() const { return m_viewEndOffset; }
    bool zoomXIn();
    bool zoomXOut();
    bool zoomYIn();
    bool zoomYOut();
    bool fitAll();
    bool resetZoom();

    /// Ctrl + 滚轮缩放的轴（由页面上的 X 轴 / Y 轴选择按钮指定）
    void setZoomAxis(ZoomAxis axis) { m_zoomAxis = axis; }
    ZoomAxis zoomAxis() const { return m_zoomAxis; }

signals:
    void zoomChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    struct ChannelData
    {
        QVector<quint16> values;
        QVector<quint16> blockMin;
        QVector<quint16> blockMax;
    };

    struct WaveHit
    {
        bool valid = false;
        int sampleIndex = -1;
        int channel = -1;
        double value = 0.0;
        QPointF point;
    };

    struct MeasurePoint
    {
        bool valid = false;
        int sampleIndex = -1;
        int channel = 0;
    };

    void syncViewPoints();
    bool zoomXBy(double factor, double anchorRatio);
    bool zoomYBy(double factor);
    bool setViewEndOffset(int offset);
    void rebuildChannelBlocks(ChannelData &channel, int firstSample);
    void rangeMinMax(const ChannelData &channel, int start, int end, quint16 &minOut,
                     quint16 &maxOut) const;
    bool hitTestWave(const QPointF &pos, bool requireNear, WaveHit &hit) const;
    void handleMeasureClick(const QPointF &pos);
    void clearMeasurements();
    QString channelName(int channel) const;

    QStringList m_names;
    QString m_placeholder;
    QVector<ChannelData> m_channels;
    int m_baseViewPoints = 1200;
    int m_viewPoints = 1200;
    quint16 m_periodMs = 5;
    int m_samples = 0;
    int m_viewEndOffset = 0;
    double m_zoomX = 1.0;
    double m_zoomY = 1.0;
    ZoomAxis m_zoomAxis = ZoomAxis::X;

    bool m_dragging = false;
    bool m_pressed = false;
    bool m_pressMoved = false;
    double m_dragStartX = 0.0;
    int m_dragStartOffset = 0;
    QPointF m_pressPos;
    QPointF m_mousePos;
    bool m_mouseInside = false;

    bool m_hasGeometry = false;
    QRectF m_lastPlotArea;
    int m_lastStartIndex = 0;
    int m_lastEndIndex = 0;
    int m_lastStartSlot = 0;
    double m_lastXStep = 1.0;
    double m_lastLow = 0.0;
    double m_lastHigh = 1.0;

    MeasurePoint m_measureA;
    MeasurePoint m_measureB;
};

} // namespace dsto
