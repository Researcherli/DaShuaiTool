#pragma once

#include <QAbstractButton>
#include <QString>

class QPropertyAnimation;

namespace dsto {

/// 胶囊按钮：主页主行动按钮、区块操作按钮。
class PillButton : public QAbstractButton
{
    Q_OBJECT
    Q_PROPERTY(qreal hoverProgress READ hoverProgress WRITE setHoverProgress)

public:
    enum class Variant {
        Primary, ///< 强调色实心
        Ghost,   ///< 透明，悬停出底色
        Soft,    ///< 浅底色
        Outline, ///< 仅描边
        Danger,  ///< 危险操作实心（未连接等）
        Success  ///< 成功/已连接实心（已打开串口后的按钮）
    };

    explicit PillButton(const QString &text, const QString &iconName = QString(),
                        QWidget *parent = nullptr);

    void setVariant(Variant variant);
    Variant variant() const { return m_variant; }

    void setIconName(const QString &name);
    void setIconSize(int size);
    void setTextPixelSize(int size);
    void setPill(bool pill);
    void setHoverProgress(qreal value);

    qreal hoverProgress() const { return m_hover; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void animateHover(qreal target);

    Variant m_variant = Variant::Ghost;
    QString m_iconName;
    int m_iconSize = 16;
    int m_textPixelSize = 13;
    bool m_pill = true;
    qreal m_hover = 0.0;
    QPropertyAnimation *m_animation = nullptr;
};

} // namespace dsto
