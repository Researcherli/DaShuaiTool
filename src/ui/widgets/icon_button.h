#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QString>

class QPropertyAnimation;

namespace dsto {

/// 图标按钮：标题栏按钮、卡片角落的操作按钮等。
class IconButton : public QAbstractButton
{
    Q_OBJECT
    Q_PROPERTY(qreal hoverProgress READ hoverProgress WRITE setHoverProgress)

public:
    enum class Variant {
        Ghost, ///< 悬停才出现底色
        Soft,  ///< 常态带微弱底色
        Solid, ///< 实心底色
        Danger,
        Close  ///< 窗口关闭按钮，悬停整块变红
    };

    explicit IconButton(const QString &iconName = QString(), int buttonSize = 34, int iconSize = 18,
                        QWidget *parent = nullptr);

    void setIconName(const QString &name);
    QString iconName() const { return m_iconName; }

    void setVariant(Variant variant);
    Variant variant() const { return m_variant; }

    void setIconSize(int size);
    void setRadius(int radius);
    void setIconColor(const QColor &color);

    qreal hoverProgress() const { return m_hover; }
    void setHoverProgress(qreal value);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void animateHover(qreal target);

    QString m_iconName;
    Variant m_variant = Variant::Ghost;
    int m_buttonSize = 34;
    int m_iconSize = 18;
    int m_radius = 10;
    qreal m_hover = 0.0;
    QColor m_iconColor;
    QPropertyAnimation *m_animation = nullptr;
};

} // namespace dsto
