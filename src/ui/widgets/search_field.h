#pragma once

#include <QWidget>

class QLineEdit;

namespace dsto {

/// 搜索框：自绘圆角底 + 前置图标，内部托管一个透明的 QLineEdit。
class SearchField : public QWidget
{
    Q_OBJECT

public:
    explicit SearchField(QWidget *parent = nullptr);

    QLineEdit *edit() const { return m_edit; }
    void setPlaceholder(const QString &text);
    QString text() const;

    QSize sizeHint() const override;

signals:
    void textChanged(const QString &text);
    void submitted(const QString &text);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refreshPalette();

    QLineEdit *m_edit = nullptr;
    bool m_focused = false;
};

} // namespace dsto
