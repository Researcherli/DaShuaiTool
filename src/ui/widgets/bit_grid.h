#pragma once

#include <QWidget>

namespace dsto {

/// 位编辑器：按字节分行绘制可点击的位方块，点一下翻转对应位。
class BitGrid : public QWidget
{
    Q_OBJECT

public:
    explicit BitGrid(QWidget *parent = nullptr);

    void setBits(int bits); ///< 8 / 16 / 32 / 64
    int bits() const { return m_bits; }

    quint64 value() const { return m_value; }
    void setValue(quint64 value);

signals:
    void valueChanged(quint64 value);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    QSize sizeHint() const override;

private:
    QRect cellRect(int index) const;
    int indexAt(const QPoint &pos) const;

    quint64 m_value = 0;
    int m_bits = 32;
    int m_hover = -1;
};

} // namespace dsto
