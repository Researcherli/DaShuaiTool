#pragma once

#include <QColor>
#include <QWidget>

namespace dsto {

/// 细进度条：用于磁盘占用等横向比例展示。
class ThinProgressBar : public QWidget
{
    Q_OBJECT

public:
    explicit ThinProgressBar(QWidget *parent = nullptr);

    void setValue(qreal value); ///< 0..1
    qreal value() const { return m_value; }

    void setColor(const QColor &color); ///< 不设置则使用主题强调色
    void setBarHeight(int height);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    qreal m_value = 0.0;
    QColor m_color;
    int m_barHeight = 6;
};

} // namespace dsto
