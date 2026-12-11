#pragma once

#include "ui/widgets/thin_progress_bar.h"

#include <QColor>
#include <QWidget>

namespace dsto {

/// 环形进度：中心显示百分比，下方显示指标名与补充信息。
class ArcProgress : public QWidget
{
    Q_OBJECT

public:
    explicit ArcProgress(const QString &label, const QColor &color, QWidget *parent = nullptr);

    void setValue(qreal value); ///< 0..1
    void setDetail(const QString &detail);

    void setLabel(const QString &label);
    void setColor(const QColor &color);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_label;
    QString m_detail;
    QColor m_color;
    qreal m_value = 0.0;
};

} // namespace dsto
