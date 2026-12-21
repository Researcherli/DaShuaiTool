#pragma once

#include <QColor>
#include <QString>
#include <QWidget>

namespace dsto {

/// 胶囊状态标签：圆角底色 + 状态圆点 + 短文本，用于连接/采集状态展示。
class StatusPill : public QWidget
{
public:
    explicit StatusPill(QWidget *parent = nullptr);

    void setText(const QString &text);
    QString text() const { return m_text; }

    void setColor(const QColor &color);
    QColor color() const { return m_color; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_text;
    QColor m_color;
};

} // namespace dsto
