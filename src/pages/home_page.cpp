#include "home_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/module.h"
#include "core/module_registry.h"
#include "ui/widgets/feature_tile.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/section_header.h"

#include <QAbstractAnimation>
#include <QCoreApplication>
#include <QDate>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QScrollBar>
#include <QTime>
#include <QVBoxLayout>

#include <utility>

namespace dsto {
namespace {

const QColor kWhite(255, 255, 255);
const QColor kViolet(0xA8, 0x55, 0xF7);

QString greetingText()
{
    const int hour = QTime::currentTime().hour();
    if (hour < 5)
        return QStringLiteral("凌晨好，注意休息");
    if (hour < 12)
        return QStringLiteral("早上好，开始新的一天");
    if (hour < 14)
        return QStringLiteral("中午好，先歇一会儿");
    if (hour < 18)
        return QStringLiteral("下午好，继续保持");
    return QStringLiteral("晚上好，今天想做点什么");
}

QString todayText()
{
    const QLocale locale(QLocale::Chinese, QLocale::China);
    return locale.toString(QDate::currentDate(), QStringLiteral("M月d日 dddd"));
}

/// Hero 右侧的抽象装饰：同心圆环 + 柔光球 + 中心图标
class HeroArtwork : public QWidget
{
public:
    explicit HeroArtwork(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setMinimumSize(180, 160);
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Palette &palette = Theme::instance().palette();

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QPointF center(width() * 0.5, height() * 0.5);
        const qreal unit = qMin(width(), height()) * 0.5;

        // 同心圆环
        painter.setBrush(Qt::NoBrush);
        for (int i = 0; i < 3; ++i) {
            const qreal radius = unit * (0.72 + i * 0.20);
            QColor ring = palette.accent;
            ring.setAlphaF(0.18 - i * 0.05);
            painter.setPen(QPen(ring, 1.0));
            painter.drawEllipse(center, radius, radius);
        }

        // 柔光
        QRadialGradient halo(center, unit * 0.85);
        QColor inner = palette.accent;
        inner.setAlphaF(0.30);
        QColor outer = palette.accent;
        outer.setAlphaF(0.0);
        halo.setColorAt(0.0, inner);
        halo.setColorAt(1.0, outer);
        painter.setPen(Qt::NoPen);
        painter.setBrush(halo);
        painter.drawEllipse(center, unit * 0.85, unit * 0.85);

        // 中心圆盘
        const qreal discRadius = unit * 0.46;
        const QRectF disc(center.x() - discRadius, center.y() - discRadius, discRadius * 2.0,
                          discRadius * 2.0);
        QPainterPath path;
        path.addEllipse(disc);

        QLinearGradient discGradient(disc.topLeft(), disc.bottomRight());
        discGradient.setColorAt(0.0, Theme::withAlpha(palette.accent, 0.26));
        discGradient.setColorAt(1.0, Theme::withAlpha(kViolet, 0.14));
        painter.fillPath(path, discGradient);

        painter.setPen(QPen(Theme::withAlpha(kWhite, 0.20), 1.0));
        painter.drawPath(path);

        const QPixmap pixmap = icons::pixmap(QStringLiteral("sparkles"), palette.text, 30);
        if (!pixmap.isNull()) {
            const QSize logical = pixmap.deviceIndependentSize().toSize();
            painter.drawPixmap(QPoint(qRound(center.x() - logical.width() / 2.0),
                                      qRound(center.y() - logical.height() / 2.0)),
                               pixmap);
        }

        // 两个小光点，打破对称
        painter.setPen(Qt::NoPen);
        painter.setBrush(Theme::withAlpha(palette.accent, 0.55));
        painter.drawEllipse(QPointF(center.x() + unit * 0.72, center.y() - unit * 0.46), 3.0, 3.0);
        painter.setBrush(Theme::withAlpha(palette.accent, 0.30));
        painter.drawEllipse(QPointF(center.x() - unit * 0.80, center.y() + unit * 0.34), 2.0, 2.0);
    }
};

/// 空状态：图标 + 主文字 + 提示
class EmptyState : public QWidget
{
public:
    EmptyState(const QString &iconName, const QString &title, const QString &hint,
               QWidget *parent = nullptr)
        : QWidget(parent)
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 18, 0, 18);
        layout->setSpacing(7);

        layout->addStretch(1);

        auto *icon = new QLabel(this);
        icon->setAlignment(Qt::AlignCenter);
        layout->addWidget(icon);

        auto *titleLabel = new QLabel(title, this);
        titleLabel->setFont(uiFont(13, QFont::Medium));
        titleLabel->setAlignment(Qt::AlignCenter);
        layout->addWidget(titleLabel);

        auto *hintLabel = new QLabel(hint, this);
        hintLabel->setFont(uiFont(11));
        hintLabel->setAlignment(Qt::AlignCenter);
        hintLabel->setWordWrap(true);
        layout->addWidget(hintLabel);

        layout->addStretch(1);

        auto apply = [icon, titleLabel, hintLabel, iconName]() {
            const Palette &palette = Theme::instance().palette();
            icon->setPixmap(icons::pixmap(iconName, palette.textFaint, 26));

            QPalette titlePalette = titleLabel->palette();
            titlePalette.setColor(QPalette::WindowText, palette.textMuted);
            titleLabel->setPalette(titlePalette);

            QPalette hintPalette = hintLabel->palette();
            hintPalette.setColor(QPalette::WindowText, palette.textFaint);
            hintLabel->setPalette(hintPalette);
        };

        apply();
        connect(&Theme::instance(), &Theme::changed, this, apply);
    }
};

} // namespace

HomePage::HomePage(QWidget *parent)
    : QWidget(parent)
{
    build();
    refreshTheme();

    // 避免首个可聚焦控件把滚动区域带到中间
    if (m_scroll)
        m_scroll->verticalScrollBar()->setValue(0);

    connect(&Theme::instance(), &Theme::changed, this, &HomePage::refreshTheme);
}

void HomePage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_scroll->viewport()->setAutoFillBackground(false);
    rootLayout->addWidget(m_scroll);

    m_content = new QWidget(m_scroll);
    m_contentLayout = new QVBoxLayout(m_content);
    m_contentLayout->setContentsMargins(metrics.pagePadding, 6, metrics.pagePadding + 4, 26);
    m_contentLayout->setSpacing(metrics.gapLg);
    m_scroll->setWidget(m_content);

    // ------------------------------------------------------------ 欢迎区
    auto *hero = new GlassCard(m_content);
    hero->setRadius(22);
    hero->setContentMargins(QMargins(32, 26, 24, 26));
    hero->setSpacing(0);
    hero->setMinimumHeight(188);

    auto *heroRow = new QHBoxLayout;
    heroRow->setContentsMargins(0, 0, 0, 0);
    heroRow->setSpacing(12);

    auto *textColumn = new QVBoxLayout;
    textColumn->setContentsMargins(0, 0, 0, 0);
    textColumn->setSpacing(0);

    auto *eyebrow = makeLabel(todayText(), 10, QFont::DemiBold, Role::Faint);
    QFont eyebrowFont = eyebrow->font();
    eyebrowFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
    eyebrow->setFont(eyebrowFont);
    textColumn->addWidget(eyebrow);
    textColumn->addSpacing(12);

    textColumn->addWidget(makeLabel(greetingText(), 26, QFont::Bold, Role::Text));
    textColumn->addSpacing(9);

    auto *description = makeLabel(
        QStringLiteral("DaSTo 把常用的小工具收进一个窗口。选一个模块开始，或者继续上次的进度。"),
        13, QFont::Normal, Role::Muted);
    description->setWordWrap(true);
    description->setMaximumWidth(560);
    textColumn->addWidget(description);

    textColumn->addStretch(1);
    textColumn->addSpacing(20);

    auto *buttonRow = new QHBoxLayout;
    buttonRow->setContentsMargins(0, 0, 0, 0);
    buttonRow->setSpacing(12);

    auto *browse = new PillButton(QStringLiteral("浏览全部模块"), QStringLiteral("grid"), hero);
    browse->setVariant(PillButton::Variant::Primary);
    connect(browse, &QAbstractButton::clicked, this, &HomePage::scrollToModules);
    buttonRow->addWidget(browse);

    const int total = ModuleRegistry::instance().count();
    const int planned = total - ModuleRegistry::instance().availableCount();
    auto *summary = makeLabel(
        QStringLiteral("%1 个模块 · %2 个规划中").arg(total).arg(qMax(0, planned)), 12,
        QFont::Normal, Role::Faint);
    buttonRow->addWidget(summary);
    buttonRow->addStretch(1);

    textColumn->addLayout(buttonRow);

    heroRow->addLayout(textColumn, 1);

    auto *artwork = new HeroArtwork(hero);
    artwork->setFixedSize(236, 180);
    heroRow->addWidget(artwork, 0, Qt::AlignVCenter);

    hero->body()->addLayout(heroRow);
    m_contentLayout->addWidget(hero);

    // ------------------------------------------------------------ 功能模块
    m_moduleSection = new QWidget(m_content);
    auto *sectionLayout = new QVBoxLayout(m_moduleSection);
    sectionLayout->setContentsMargins(0, 0, 0, 0);
    sectionLayout->setSpacing(14);

    auto *header = new SectionHeader(QStringLiteral("功能模块"), QString(), m_moduleSection);
    m_moduleCount = new QLabel(m_moduleSection);
    m_moduleCount->setFont(uiFont(11, QFont::Medium));
    m_moduleCount->setText(QStringLiteral("%1 个").arg(total));
    m_moduleCount->setStyleSheet(
        QStringLiteral("QLabel { color: %1; background-color: %2; border-radius: 7px;"
                       " padding: 3px 9px; }")
            .arg(Theme::instance().palette().textFaint.name(QColor::HexArgb),
                 Theme::instance().palette().surface.name(QColor::HexArgb)));
    header->actions()->addWidget(m_moduleCount);
    sectionLayout->addWidget(header);

    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(12);

    int column = 0;
    int row = 0;
    const QList<Module *> modules = ModuleRegistry::instance().homeModules();
    for (Module *module : modules) {
        auto *tile = new FeatureTile(module, m_moduleSection);
        connect(tile, &FeatureTile::activated, this, &HomePage::navigateRequested);
        grid->addWidget(tile, row, column);
        if (++column == 3) {
            column = 0;
            ++row;
        }
    }
    for (int c = 0; c < 3; ++c)
        grid->setColumnStretch(c, 1);

    sectionLayout->addLayout(grid);
    m_contentLayout->addWidget(m_moduleSection);

    // ------------------------------------------------------------ 底部两栏
    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(14);

    auto *activity = new GlassCard(m_content);
    activity->setRadius(20);
    activity->setContentMargins(QMargins(24, 20, 24, 20));
    activity->setSpacing(10);
    activity->body()->addWidget(makeLabel(QStringLiteral("最近活动"), 14, QFont::DemiBold, Role::Text));
    activity->body()->addWidget(new EmptyState(QStringLiteral("clock"), QStringLiteral("还没有记录"),
                                               QStringLiteral("使用任意模块后，最近的操作会出现在这里"),
                                               activity),
                                1);

    auto *overview = new GlassCard(m_content);
    overview->setRadius(20);
    overview->setContentMargins(QMargins(24, 20, 24, 22));
    overview->setSpacing(13);
    overview->body()->addWidget(makeLabel(QStringLiteral("系统概览"), 14, QFont::DemiBold, Role::Text));

    auto addInfoRow = [this, overview](const QString &key, QLabel *value) {
        auto *row = new QWidget(overview);
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);
        layout->addWidget(makeLabel(key, 12, QFont::Normal, Role::Faint));
        layout->addStretch(1);
        layout->addWidget(value);
        return row;
    };

    overview->body()->addWidget(
        addInfoRow(QStringLiteral("版本"),
                   makeLabel(QCoreApplication::applicationVersion(), 12, QFont::Medium, Role::Muted)));
    overview->body()->addWidget(
        addInfoRow(QStringLiteral("模块"), makeLabel(QStringLiteral("%1 个").arg(total), 12, QFont::Medium, Role::Muted)));

    m_themeValue = makeLabel(Theme::modeName(Theme::instance().mode()), 12, QFont::Medium, Role::Muted);
    overview->body()->addWidget(addInfoRow(QStringLiteral("外观"), m_themeValue));

    overview->body()->addWidget(
        addInfoRow(QStringLiteral("界面"), makeLabel(QStringLiteral("Qt %1").arg(QString::fromLatin1(qVersion())),
                                                     12, QFont::Medium, Role::Muted)));

    bottomRow->addWidget(activity, 2);
    bottomRow->addWidget(overview, 1);
    m_contentLayout->addLayout(bottomRow);

    // ------------------------------------------------------------ 页脚
    auto *footer = makeLabel(QStringLiteral("DaSTo · 框架预览版 · 模块化设计与主题令牌驱动"),
                             11, QFont::Normal, Role::Faint);
    footer->setAlignment(Qt::AlignCenter);
    m_contentLayout->addWidget(footer);
}

QLabel *HomePage::makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role)
{
    auto *label = new QLabel(text, m_content ? m_content : this);
    label->setFont(uiFont(pixelSize, weight));
    m_labels.append({label, role});
    return label;
}

void HomePage::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();

    for (const auto &entry : std::as_const(m_labels)) {
        QColor color;
        switch (entry.second) {
        case Role::Text:
            color = palette.text;
            break;
        case Role::Muted:
            color = palette.textMuted;
            break;
        case Role::Faint:
            color = palette.textFaint;
            break;
        case Role::Accent:
            color = palette.accent;
            break;
        }

        QPalette labelPalette = entry.first->palette();
        labelPalette.setColor(QPalette::WindowText, color);
        entry.first->setPalette(labelPalette);
    }

    if (m_themeValue)
        m_themeValue->setText(Theme::modeName(Theme::instance().mode()));

    if (m_moduleCount) {
        m_moduleCount->setStyleSheet(
            QStringLiteral("QLabel { color: %1; background-color: %2; border-radius: 7px;"
                           " padding: 3px 9px; }")
                .arg(palette.textFaint.name(QColor::HexArgb), palette.surface.name(QColor::HexArgb)));
    }

    update();
}

void HomePage::scrollToModules()
{
    if (!m_scroll || !m_moduleSection)
        return;

    QScrollBar *bar = m_scroll->verticalScrollBar();
    if (!bar)
        return;

    auto *animation = new QPropertyAnimation(bar, "value", this);
    animation->setDuration(320);
    animation->setStartValue(bar->value());
    animation->setEndValue(qMax(0, m_moduleSection->y() - 14));
    animation->setEasingCurve(QEasingCurve::OutCubic);
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

} // namespace dsto
