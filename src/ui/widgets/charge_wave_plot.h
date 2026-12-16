#pragma once

#include <QColor>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>
#include <QtGlobal>

class QMouseEvent;
class QWheelEvent;

namespace dsto {

/// 充电协议波形图：主题自适应、批量追加、实时滚动窗口、X/Y 轴独立缩放。
class ChargeWavePlot : public QWidget
{
    Q_OBJECT

public:
    enum class ZoomAxis { X, Y };

    explicit ChargeWavePlot(QWidget *parent = nullptr);

    /// 设置通道名并清空历史数据（切换分组时调用，同时重置缩放）
    void setChannels(const QStringList &names);
    QStringList channelNames() const { return m_names; }
    int channelCount() const { return m_series.size(); }

    void setPlaceholder(const QString &text);
    /// 历史缓存上限（默认 4800 点 ≈ 24 秒）
    void setMaxPoints(int points);
    int maxPoints() const { return m_maxPoints; }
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
    bool isZoomed() const { return !qFuzzyCompare(m_zoomX, 1.0) || !qFuzzyCompare(m_zoomY, 1.0); }
    bool zoomXIn();
    bool zoomXOut();
    bool zoomYIn();
    bool zoomYOut();
    bool resetZoom();

    /// Ctrl + 滚轮缩放的轴（由页面上的 X 轴 / Y 轴选择按钮指定）
    void setZoomAxis(ZoomAxis axis) { m_zoomAxis = axis; }
    ZoomAxis zoomAxis() const { return m_zoomAxis; }

signals:
    void zoomChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void syncViewPoints();

    QStringList m_names;
    QString m_placeholder;
    QVector<QVector<double>> m_series;
    int m_maxPoints = 4800;
    int m_baseViewPoints = 1200;
    int m_viewPoints = 1200;
    quint16 m_periodMs = 5;
    int m_samples = 0;
    double m_zoomX = 1.0;
    double m_zoomY = 1.0;
    ZoomAxis m_zoomAxis = ZoomAxis::X;
};

} // namespace dsto
