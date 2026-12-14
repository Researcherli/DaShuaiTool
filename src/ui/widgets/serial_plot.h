#pragma once

#include <QVector>
#include <QWidget>

namespace dsto {

/// 简易多通道曲线：按收到的数值行追加点，自绘网格与折线。
class SerialPlot : public QWidget
{
    Q_OBJECT

public:
    explicit SerialPlot(QWidget *parent = nullptr);

    void appendValues(const QVector<double> &values);
    void appendValuesBatch(const QVector<QVector<double>> &rows);
    void clear();
    void setMaxPoints(int points);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVector<QVector<double>> m_series;
    int m_maxPoints = 1200;
    int m_samples = 0;
};

} // namespace dsto
