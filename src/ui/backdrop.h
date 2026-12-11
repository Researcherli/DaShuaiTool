#pragma once

#include <QColor>
#include <QPointF>
#include <QWidget>

namespace dsto {

/// 窗口背景：底色渐变 + 三团柔和光斑。
/// 卡片是半透明的，透过它们能看到这层模糊的光晕，从而产生玻璃质感。
class Backdrop : public QWidget
{
    Q_OBJECT

public:
    explicit Backdrop(QWidget *parent = nullptr);

    /// 最大化时窗口贴边，不再需要圆角
    void setRounded(bool rounded);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void paintGlow(QPainter &painter, const QPointF &center, qreal radius, const QColor &color);

    bool m_rounded = true;
};

} // namespace dsto
