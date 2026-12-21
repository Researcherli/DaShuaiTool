#include "title_bar.h"

#include "app/icons.h"
#include "app/theme.h"
#include "ui/widgets/icon_button.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QWindow>

namespace dsto {
namespace {

IconButton *makeControl(const QString &icon, const QString &tooltip, QWidget *parent)
{
    auto *button = new IconButton(icon, 42, 18, parent);
    button->setFixedSize(42, 32);
    button->setRadius(9);
    button->setVariant(IconButton::Variant::Ghost);
    button->setToolTip(tooltip);
    return button;
}

} // namespace

TitleBar::TitleBar(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(kHeight);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(18, 0, 12, 0);
    layout->setSpacing(8);

    m_back = new IconButton(QStringLiteral("chevron-left"), 32, 17, this);
    m_back->setVariant(IconButton::Variant::Ghost);
    m_back->setRadius(9);
    m_back->setToolTip(QStringLiteral("返回"));
    m_back->setVisible(false);
    layout->addWidget(m_back, 0, Qt::AlignVCenter);

    m_badge = new QLabel(this);
    m_badge->setFixedSize(30, 30);
    m_badge->setAlignment(Qt::AlignCenter);
    m_badge->setVisible(false);
    layout->addWidget(m_badge, 0, Qt::AlignVCenter);

    m_title = new QLabel(this);
    m_title->setFont(uiFont(16, QFont::Bold));

    m_subtitle = new QLabel(this);
    m_subtitle->setFont(uiFont(12));
    m_subtitle->setVisible(false);

    layout->addWidget(m_title);
    layout->addWidget(m_subtitle);
    layout->addStretch(1);

    m_theme = new IconButton(QStringLiteral("monitor"), 38, 19, this);
    m_theme->setVariant(IconButton::Variant::Ghost);
    m_theme->setRadius(10);
    layout->addWidget(m_theme, 0, Qt::AlignVCenter);

    layout->addSpacing(4);

    m_minimize = makeControl(QStringLiteral("minimize"), QStringLiteral("最小化"), this);
    m_maximize = makeControl(QStringLiteral("maximize"), QStringLiteral("最大化"), this);
    m_close = makeControl(QStringLiteral("close"), QStringLiteral("关闭"), this);
    m_close->setVariant(IconButton::Variant::Close);

    layout->addWidget(m_minimize, 0, Qt::AlignVCenter);
    layout->addWidget(m_maximize, 0, Qt::AlignVCenter);
    layout->addSpacing(4);
    layout->addWidget(m_close, 0, Qt::AlignVCenter);

    connect(m_theme, &QAbstractButton::clicked, this, &TitleBar::cycleTheme);
    connect(m_back, &QAbstractButton::clicked, this, &TitleBar::backRequested);
    connect(m_minimize, &QAbstractButton::clicked, this, &TitleBar::minimizeRequested);
    connect(m_maximize, &QAbstractButton::clicked, this, &TitleBar::maximizeRequested);
    connect(m_close, &QAbstractButton::clicked, this, &TitleBar::closeRequested);

    connect(&Theme::instance(), &Theme::changed, this, &TitleBar::refreshTheme);
    refreshTheme();
}

void TitleBar::setTitle(const QString &title)
{
    m_title->setText(title);
}

void TitleBar::setSubtitle(const QString &subtitle)
{
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
}

void TitleBar::setMaximized(bool maximized)
{
    m_maximize->setIconName(maximized ? QStringLiteral("restore") : QStringLiteral("maximize"));
    m_maximize->setToolTip(maximized ? QStringLiteral("还原") : QStringLiteral("最大化"));
}

void TitleBar::setBackVisible(bool visible)
{
    m_back->setVisible(visible);
}

void TitleBar::setModuleBadge(const QString &iconName, const QColor &tint)
{
    m_badgeIcon = iconName;
    m_badgeTint = tint;
    applyBadgeStyle();
    m_badge->setVisible(true);
}

void TitleBar::clearModuleBadge()
{
    m_badgeIcon.clear();
    m_badgeTint = QColor();
    m_badge->clear();
    m_badge->setVisible(false);
}

void TitleBar::applyBadgeStyle()
{
    if (m_badgeIcon.isEmpty() || !m_badgeTint.isValid())
        return;
    m_badge->setPixmap(icons::pixmap(m_badgeIcon, m_badgeTint, 16));
    m_badge->setStyleSheet(
        QStringLiteral("QLabel { background-color: %1; border: 1px solid %2; border-radius: 9px; }")
            .arg(Theme::withAlpha(m_badgeTint, 0.16).name(QColor::HexArgb),
                 Theme::withAlpha(m_badgeTint, 0.30).name(QColor::HexArgb)));
}

void TitleBar::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();
    applyBadgeStyle();

    QPalette titlePalette = m_title->palette();
    titlePalette.setColor(QPalette::WindowText, palette.text);
    m_title->setPalette(titlePalette);

    QPalette subtitlePalette = m_subtitle->palette();
    subtitlePalette.setColor(QPalette::WindowText, palette.textFaint);
    m_subtitle->setPalette(subtitlePalette);

    const Theme::Mode mode = Theme::instance().mode();
    switch (mode) {
    case Theme::Mode::Light:
        m_theme->setIconName(QStringLiteral("sun"));
        break;
    case Theme::Mode::Dark:
        m_theme->setIconName(QStringLiteral("moon"));
        break;
    case Theme::Mode::System:
    default:
        m_theme->setIconName(QStringLiteral("monitor"));
        break;
    }
    m_theme->setToolTip(QStringLiteral("外观：%1（点击切换）").arg(Theme::modeName(mode)));
}

void TitleBar::cycleTheme()
{
    Theme &theme = Theme::instance();
    switch (theme.mode()) {
    case Theme::Mode::System:
        theme.setMode(Theme::Mode::Light);
        break;
    case Theme::Mode::Light:
        theme.setMode(Theme::Mode::Dark);
        break;
    case Theme::Mode::Dark:
        theme.setMode(Theme::Mode::System);
        break;
    }
}

void TitleBar::paintEvent(QPaintEvent *)
{
    // 标题栏保持完全透明，不要分隔线，让背景光斑自然过渡到内容区
}

void TitleBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && window()) {
        if (QWindow *handle = window()->windowHandle()) {
            handle->startSystemMove();
            event->accept();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && window()) {
        QWidget *target = window();
        if (target->isMaximized())
            target->showNormal();
        else
            target->showMaximized();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

} // namespace dsto
