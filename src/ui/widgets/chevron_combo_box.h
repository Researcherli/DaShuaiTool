#pragma once

#include <QComboBox>

namespace dsto {

/// 下拉框：在 QSS 隐藏原生箭头后，自绘统一风格的 V 形箭头。
class ChevronComboBox : public QComboBox
{
    Q_OBJECT

public:
    explicit ChevronComboBox(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
};

} // namespace dsto
