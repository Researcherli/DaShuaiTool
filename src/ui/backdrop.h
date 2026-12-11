#pragma once

#include <QColor>
#include <QPainterPath>
#include <QPixmap>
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
    void resizeEvent(QResizeEvent *event) override;

private:
    void paintGlow(QPainter &painter, const QPointF &center, qreal radius, const QColor &color);
    void rebuildCache();

    bool m_rounded = true;

    // 渐变和光斑只跟尺寸、主题有关，缓存成位图后每次绘制只是贴图
    QPixmap m_cache;
    QSize m_cacheSize;
    bool m_cacheValid = false;
};

} // namespace dsto
