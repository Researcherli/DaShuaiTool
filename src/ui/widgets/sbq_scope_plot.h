#pragma once

#include <QColor>
#include <QLineF>
#include <QPoint>
#include <QPointF>
#include <QPolygonF>
#include <QSize>
#include <QString>
#include <QVector>
#include <QWidget>

class QMouseEvent;
class QWheelEvent;

namespace dsto {

/// 双通道电压示波器控件：按 sample_rate 计算精确时间轴，支持全览/局部缩放、拖动平移、悬停读数。
///
/// 数据为 uint16 交错排列 [CH1(PC4), CH2(PC5), ...]，内置 128 点块级 min/max 金字塔，
/// 当每像素对应多个采样点时绘制原始数据 min/max 包络，放大后绘制原始折线与采样点；不做数值平滑。
class SbqScopePlot : public QWidget
{
    Q_OBJECT

public:
    explicit SbqScopePlot(QWidget *parent = nullptr);

    void clearData();
    void setSampleRate(double sampleRateHz);
    double sampleRateHz() const { return m_sampleRateHz; }
    void setVref(double vref);
    double vref() const { return m_vref; }

    void appendSamples(const QVector<quint16> &interleavedRaw, double sampleRateHz);
    void setData(const QVector<quint16> &interleavedRaw, double sampleRateHz);
    void reserveSamples(qint64 pairs);
    qsizetype pairCount() const { return m_pairs; }
    double durationSeconds() const;

    void setFollow(bool follow);
    bool follow() const { return m_follow; }
    void setViewSpanSeconds(double spanSeconds);
    double viewSpanSeconds() const { return m_viewSpanS; }
    double viewStartSeconds() const { return m_viewStartS; }
    void setViewWindow(double startS, double spanS);

    void fitAll();
    void showLatestSpan(double spanSeconds);
    void resetYRange();
    void zoomXBy(double factor); // factor < 1 放大，> 1 缩小
    void zoomYBy(double factor);
    bool channelVisible(int ch) const { return ch == 0 ? m_showCh1 : m_showCh2; }
    void setChannelVisible(int ch, bool visible);
    QColor seriesColor(int ch) const;
    bool exportVisibleCsv(const QString &filePath, int maxRows, QString &errMsg) const;

signals:
    void hoverInfoChanged(const QString &text);
    void viewChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    struct RangeMinMax
    {
        quint16 min1 = 4095, max1 = 0;
        quint16 min2 = 4095, max2 = 0;
        bool valid = false;
    };

    struct MinMaxBlock
    {
        quint16 min1 = 4095, max1 = 0;
        quint16 min2 = 4095, max2 = 0;
    };

    QRectF plotRect() const;
    void rebuildPyramidFrom(qsizetype firstPair);
    void rangeMinMax(qsizetype s0, qsizetype s1, RangeMinMax &out) const;
    void ensureWaveformCache(const QRectF &pr);
    void rebuildWaveformGeometry(const QRectF &pr);
    double xToTime(double x) const;
    double timeToX(double t) const;
    double voltsToY(double v) const;
    void clampView();
    void clampYView();
    void updateHover(const QPointF &pos);
    QString formatTimeAxis(double seconds) const;
    static QString formatDurationValue(double seconds);

    QVector<quint16> m_data; // 交错存放两通道原始 ADC 码值 (0..4095)
    QVector<MinMaxBlock> m_blocks;
    qsizetype m_pairs = 0;
    double m_sampleRateHz = 2000000.0;
    double m_vref = 3.3;

    double m_viewStartS = 0.0;
    double m_viewSpanS = 0.05;
    double m_yMinV = 0.0;
    double m_yMaxV = 3.3;
    bool m_follow = true;
    bool m_showCh1 = true;
    bool m_showCh2 = true;

    bool m_dragging = false;
    QPointF m_pressPos;
    QPointF m_lastPos;
    double m_pressViewStart = 0.0;
    double m_pressYMin = 0.0;
    double m_pressYMax = 3.3;
    bool m_hoverInside = false;
    QPointF m_mousePos;
    QPoint m_lastHoverPixel{-1, -1};

    qint64 m_dataRevision = 0;
    bool m_waveCacheValid = false;
    qint64 m_cacheRevision = -1;
    qsizetype m_cachePairs = -1;
    QSize m_cacheSize;
    double m_cacheViewStartS = 0.0;
    double m_cacheViewSpanS = 0.0;
    double m_cacheSampleRateHz = 0.0;
    double m_cacheVref = 0.0;
    double m_cacheYMinV = 0.0;
    double m_cacheYMaxV = 0.0;
    bool m_cacheShowCh1 = false;
    bool m_cacheShowCh2 = false;
    bool m_cachedHasEnv = false;
    bool m_cachedDrawDots = false;
    QPolygonF m_cachedTrace1;
    QPolygonF m_cachedTrace2;
    QVector<QLineF> m_cachedEnv1;
    QVector<QLineF> m_cachedEnv2;
};

} // namespace dsto
