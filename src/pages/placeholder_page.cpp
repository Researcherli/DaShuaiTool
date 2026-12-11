#include "placeholder_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/module.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

namespace dsto {
namespace {

const QColor kWhite(255, 255, 255);

class BigIcon : public QWidget
{
public:
    BigIcon(const QString &iconName, const QColor &tint, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_iconName(iconName)
        , m_tint(tint)
    {
        setFixedSize(76, 76);
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(box, 21.0, 21.0);

        QLinearGradient gradient(box.topLeft(), box.bottomRight());
        gradient.setColorAt(0.0, Theme::withAlpha(m_tint, 0.28));
        gradient.setColorAt(1.0, Theme::withAlpha(m_tint, 0.10));
        painter.fillPath(path, gradient);
        painter.setPen(QPen(Theme::withAlpha(m_tint, 0.30), 1.0));
        painter.drawPath(path);

        const QPixmap pixmap = icons::pixmap(m_iconName, m_tint, 34);
        if (!pixmap.isNull()) {
            const QSize logical = pixmap.deviceIndependentSize().toSize();
            painter.drawPixmap(QPoint((width() - logical.width()) / 2,
                                      (height() - logical.height()) / 2),
                               pixmap);
        }
    }

private:
    QString m_iconName;
    QColor m_tint;
};

} // namespace

PlaceholderPage::PlaceholderPage(Module *module, QWidget *parent)
    : QWidget(parent)
    , m_module(module)
{
    const Palette &palette = Theme::instance().palette();

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(28, 12, 28, 28);
    outer->addStretch(1);

    auto *card = new GlassCard(this);
    card->setVariant(GlassCard::Variant::Glass);
    card->setRadius(22);
    card->setContentMargins(QMargins(44, 40, 44, 40));
    card->setSpacing(16);
    card->setFixedWidth(520);

    const QColor tint = module && module->tint().isValid() ? module->tint() : palette.accent;

    auto *iconRow = new QHBoxLayout;
    iconRow->setContentsMargins(0, 0, 0, 0);
    iconRow->addStretch(1);
    iconRow->addWidget(new BigIcon(module ? module->iconName() : QStringLiteral("box"), tint, card));
    iconRow->addStretch(1);
    card->body()->addLayout(iconRow);

    auto *title = new QLabel(module ? module->title() : QStringLiteral("未知模块"), card);
    title->setFont(uiFont(21, QFont::Bold));
    title->setAlignment(Qt::AlignCenter);
    card->body()->addWidget(title);

    auto *description =
        new QLabel(module ? module->description() : QString(), card);
    description->setFont(uiFont(13));
    description->setAlignment(Qt::AlignCenter);
    description->setWordWrap(true);
    card->body()->addWidget(description);

    auto *status = new QLabel(QStringLiteral("该模块尚未接入，正在规划中"), card);
    status->setFont(uiFont(11, QFont::Medium));
    status->setAlignment(Qt::AlignCenter);
    status->setStyleSheet(
        QStringLiteral("QLabel { color: %1; background-color: %2; border-radius: 8px;"
                       " padding: 5px 12px; }")
            .arg(palette.textMuted.name(QColor::HexArgb),
                 Theme::withAlpha(palette.textFaint, 0.12).name(QColor::HexArgb)));
    card->body()->addWidget(status, 0, Qt::AlignHCenter);

    card->body()->addSpacing(6);

    auto *backRow = new QHBoxLayout;
    backRow->setContentsMargins(0, 0, 0, 0);
    backRow->addStretch(1);
    auto *back = new PillButton(QStringLiteral("返回主页"), QStringLiteral("home"), card);
    back->setVariant(PillButton::Variant::Primary);
    backRow->addWidget(back);
    backRow->addStretch(1);
    card->body()->addLayout(backRow);

    connect(back, &QAbstractButton::clicked, this, &PlaceholderPage::backRequested);

    // 主题切换后刷新文字颜色
    connect(&Theme::instance(), &Theme::changed, this, [this, title, description, status]() {
        const Palette &p = Theme::instance().palette();

        QPalette tp = title->palette();
        tp.setColor(QPalette::WindowText, p.text);
        title->setPalette(tp);

        QPalette dp = description->palette();
        dp.setColor(QPalette::WindowText, p.textMuted);
        description->setPalette(dp);

        status->setStyleSheet(QStringLiteral("QLabel { color: %1; background-color: %2;"
                                             " border-radius: 8px; padding: 5px 12px; }")
                                  .arg(p.textMuted.name(QColor::HexArgb),
                                       Theme::withAlpha(p.textFaint, 0.12).name(QColor::HexArgb)));
    });

    QPalette tp = title->palette();
    tp.setColor(QPalette::WindowText, palette.text);
    title->setPalette(tp);

    QPalette dp = description->palette();
    dp.setColor(QPalette::WindowText, palette.textMuted);
    description->setPalette(dp);

    outer->addWidget(card, 0, Qt::AlignHCenter);
    outer->addStretch(1);
}

} // namespace dsto
