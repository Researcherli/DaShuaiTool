#include "home_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/module.h"
#include "core/module_registry.h"
#include "core/settings_store.h"
#include "ui/widgets/feature_tile.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/section_header.h"

#include <QAbstractAnimation>
#include <QAbstractButton>
#include <QCoreApplication>
#include <QDate>
#include <QFontMetrics>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QScrollBar>
#include <QTime>
#include <QVBoxLayout>

#include <functional>
#include <utility>

namespace dsto {
namespace {

const QColor kWhite(255, 255, 255);
const QColor kViolet(0x8B, 0x5C, 0xF6);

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

QColor moduleTint(const Module *module)
{
    if (module && module->tint().isValid())
        return module->tint();
    return Theme::instance().palette().accent;
}

/// Hero 右侧的抽象装饰：同心圆环 + 柔光球 + 中心图标
class HeroArtwork : public QWidget
{
public:
    explicit HeroArtwork(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setMinimumSize(190, 156);
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Palette &palette = Theme::instance().palette();
        const bool dark = palette.window.lightness() < 128;

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QPointF center(width() * 0.5, height() * 0.5);
        const qreal unit = qMin(width(), height()) * 0.5;

        // 同心圆环
        painter.setBrush(Qt::NoBrush);
        for (int i = 0; i < 3; ++i) {
            const qreal radius = unit * (0.70 + i * 0.20);
            QColor ring = palette.accent;
            ring.setAlphaF(dark ? (0.20 - i * 0.055) : (0.22 - i * 0.06));
            painter.setPen(QPen(ring, 1.0));
            painter.drawEllipse(center, radius, radius);
        }

        // 柔光
        QRadialGradient halo(center, unit * 0.88);
        QColor inner = palette.accent;
        inner.setAlphaF(dark ? 0.30 : 0.18);
        QColor outer = palette.accent;
        outer.setAlphaF(0.0);
        halo.setColorAt(0.0, inner);
        halo.setColorAt(1.0, outer);
        painter.setPen(Qt::NoPen);
        painter.setBrush(halo);
        painter.drawEllipse(center, unit * 0.88, unit * 0.88);

        // 中心圆盘
        const qreal discRadius = unit * 0.46;
        const QRectF disc(center.x() - discRadius, center.y() - discRadius, discRadius * 2.0,
                          discRadius * 2.0);
        QPainterPath path;
        path.addEllipse(disc);

        QLinearGradient discGradient(disc.topLeft(), disc.bottomRight());
        discGradient.setColorAt(0.0, Theme::withAlpha(palette.accent, dark ? 0.30 : 0.24));
        discGradient.setColorAt(1.0, Theme::withAlpha(kViolet, dark ? 0.16 : 0.12));
        painter.fillPath(path, discGradient);

        painter.setPen(QPen(Theme::withAlpha(dark ? kWhite : palette.accent, dark ? 0.22 : 0.20),
                            1.0));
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
        painter.setBrush(Theme::withAlpha(palette.accent, 0.60));
        painter.drawEllipse(QPointF(center.x() + unit * 0.72, center.y() - unit * 0.46), 3.0, 3.0);
        painter.setBrush(Theme::withAlpha(palette.accent, 0.34));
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
        layout->setContentsMargins(0, 6, 0, 6);
        layout->setSpacing(5);

        layout->addStretch(1);

        auto *icon = new QLabel(this);
        icon->setAlignment(Qt::AlignCenter);
        layout->addWidget(icon);

        auto *titleLabel = new QLabel(title, this);
        titleLabel->setFont(uiFont(12, QFont::Medium));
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
            icon->setPixmap(icons::pixmap(iconName, palette.textFaint, 24));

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

/// 最近使用行：图标 + 工具名 + 分类 + 箭头
class RecentRow : public QAbstractButton
{
public:
    RecentRow(Module *module, QWidget *parent = nullptr)
        : QAbstractButton(parent)
        , m_module(module)
    {
        setFixedHeight(34);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover, true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (module)
            setToolTip(module->description());

        connect(this, &QAbstractButton::clicked, this, [this]() {
            if (onActivate && m_module)
                onActivate(m_module->id());
        });
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }

    std::function<void(const QString &)> onActivate;

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!m_module)
            return;

        const Palette &palette = Theme::instance().palette();
        const bool dark = palette.window.lightness() < 128;

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(box, 10.0, 10.0);
        if (underMouse()) {
            painter.fillPath(path, dark ? Theme::withAlpha(kWhite, 0.06)
                                        : Theme::withAlpha(QColor(12, 16, 26), 0.045));
        }

        const QColor tint = moduleTint(m_module);
        const QRectF badge(4.0, (height() - 26.0) / 2.0, 26.0, 26.0);
        QPainterPath badgePath;
        badgePath.addRoundedRect(badge, 8.0, 8.0);
        painter.fillPath(badgePath, Theme::withAlpha(tint, 0.16));
        painter.setPen(QPen(Theme::withAlpha(tint, 0.28), 1.0));
        painter.drawPath(badgePath);

        const QPixmap icon = icons::pixmap(m_module->iconName(), tint, 15);
        if (!icon.isNull()) {
            const QSize logical = icon.deviceIndependentSize().toSize();
            painter.drawPixmap(QPoint(qRound(badge.center().x() - logical.width() / 2.0),
                                      qRound(badge.center().y() - logical.height() / 2.0)),
                               icon);
        }

        const QFont titleFont = uiFont(12, QFont::DemiBold);
        const QFontMetrics metrics(titleFont);
        painter.setFont(titleFont);
        painter.setPen(palette.text);
        const QRectF titleRect(40.0, 0.0, qMax(10.0, width() - 40.0 - 30.0), height());
        painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                         metrics.elidedText(m_module->title(), Qt::ElideRight,
                                            int(titleRect.width())));

        const QPixmap arrow = icons::pixmap(QStringLiteral("chevron-right"), palette.textFaint, 13);
        if (!arrow.isNull()) {
            const QSize logical = arrow.deviceIndependentSize().toSize();
            painter.drawPixmap(QPoint(width() - 10 - logical.width(),
                                      (height() - logical.height()) / 2),
                               arrow);
        }
    }

    void enterEvent(QEnterEvent *event) override
    {
        QAbstractButton::enterEvent(event);
        update();
    }

    void leaveEvent(QEvent *event) override
    {
        QAbstractButton::leaveEvent(event);
        update();
    }

private:
    Module *m_module = nullptr;
};

} // namespace

HomePage::HomePage(QWidget *parent)
    : QWidget(parent)
{
    build();
    refreshTheme();
    refreshRecent();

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
    m_contentLayout->setContentsMargins(metrics.pagePadding, 6, metrics.pagePadding + 4, 24);
    m_contentLayout->setSpacing(18);
    m_scroll->setWidget(m_content);

    // ------------------------------------------------------------ 欢迎区
    auto *hero = new GlassCard(m_content);
    hero->setRadius(22);
    hero->setContentMargins(QMargins(32, 22, 24, 22));
    hero->setSpacing(0);
    hero->setMinimumHeight(174);

    auto *heroRow = new QHBoxLayout;
    heroRow->setContentsMargins(0, 0, 0, 0);
    heroRow->setSpacing(12);

    auto *textColumn = new QVBoxLayout;
    textColumn->setContentsMargins(0, 0, 0, 0);
    textColumn->setSpacing(0);

    auto *eyebrow = makeLabel(QStringLiteral("%1 · DaSTo 工作台").arg(todayText()), 11,
                              QFont::DemiBold, Role::Faint);
    QFont eyebrowFont = eyebrow->font();
    eyebrowFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
    eyebrow->setFont(eyebrowFont);
    textColumn->addWidget(eyebrow);
    textColumn->addSpacing(10);

    textColumn->addWidget(makeLabel(greetingText(), 27, QFont::Bold, Role::Text));
    textColumn->addSpacing(8);

    auto *description = makeLabel(
        QStringLiteral("把常用工具收进一个工作台，点击即可切换到单个功能视图，返回时回到工作台。"),
        13, QFont::Normal, Role::Muted);
    description->setWordWrap(true);
    description->setMaximumWidth(600);
    textColumn->addWidget(description);
    textColumn->addSpacing(8);

    textColumn->addWidget(makeLabel(QStringLiteral("全窗口功能视图   ·   明暗双主题   ·   离线可用"), 11,
                                    QFont::Normal, Role::Faint));

    textColumn->addStretch(1);
    textColumn->addSpacing(16);

    auto *buttonRow = new QHBoxLayout;
    buttonRow->setContentsMargins(0, 0, 0, 0);
    buttonRow->setSpacing(12);

    auto *browse = new PillButton(QStringLiteral("浏览工具"), QStringLiteral("grid"), hero);
    browse->setVariant(PillButton::Variant::Primary);
    connect(browse, &QAbstractButton::clicked, this, &HomePage::scrollToModules);
    buttonRow->addWidget(browse);

    const int total = ModuleRegistry::instance().count();
    auto *summary = makeLabel(QStringLiteral("%1 个工具可用").arg(total), 12, QFont::Normal,
                              Role::Faint);
    buttonRow->addWidget(summary);
    buttonRow->addStretch(1);

    textColumn->addLayout(buttonRow);

    heroRow->addLayout(textColumn, 1);

    auto *artwork = new HeroArtwork(hero);
    artwork->setFixedSize(222, 166);
    heroRow->addWidget(artwork, 0, Qt::AlignVCenter);

    hero->body()->addLayout(heroRow);
    m_contentLayout->addWidget(hero);

    // ------------------------------------------------------------ 功能模块
    m_moduleSection = new QWidget(m_content);
    auto *sectionLayout = new QVBoxLayout(m_moduleSection);
    sectionLayout->setContentsMargins(0, 0, 0, 0);
    sectionLayout->setSpacing(12);

    auto *header = new SectionHeader(QStringLiteral("工具"), QStringLiteral("点击卡片进入对应功能"),
                                      m_moduleSection);
    sectionLayout->addWidget(header);

    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(12);

    const QList<Module *> modules = ModuleRegistry::instance().homeModules();
    const int columns = qMax(1, qMin(2, int(modules.size())));
    for (int c = 0; c < columns; ++c)
        grid->setColumnStretch(c, 1);

    for (int i = 0; i < modules.size(); ++i) {
        auto *tile = new FeatureTile(modules.at(i), m_moduleSection);
        connect(tile, &FeatureTile::activated, this, &HomePage::navigateRequested);
        grid->addWidget(tile, i / columns, i % columns);
    }
    sectionLayout->addLayout(grid);

    m_contentLayout->addWidget(m_moduleSection);

    // ------------------------------------------------------------ 底部两栏
    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(12);

    auto *recentCard = new GlassCard(m_content);
    recentCard->setRadius(18);
    recentCard->setContentMargins(QMargins(20, 14, 20, 14));
    recentCard->setSpacing(8);
    recentCard->setMinimumHeight(142);

    auto *recentHeader = new QHBoxLayout;
    recentHeader->setContentsMargins(0, 0, 0, 0);
    recentHeader->setSpacing(8);
    recentHeader->addWidget(makeLabel(QStringLiteral("最近使用"), 14, QFont::Bold, Role::Text));
    recentHeader->addStretch(1);
    recentCard->body()->addLayout(recentHeader);

    m_recentHost = new QWidget(recentCard);
    m_recentLayout = new QVBoxLayout(m_recentHost);
    m_recentLayout->setContentsMargins(0, 0, 0, 0);
    m_recentLayout->setSpacing(2);
    recentCard->body()->addWidget(m_recentHost, 1);

    auto *overview = new GlassCard(m_content);
    overview->setRadius(18);
    overview->setContentMargins(QMargins(20, 14, 20, 16));
    overview->setSpacing(6);
    overview->setMinimumHeight(142);
    overview->body()->addWidget(makeLabel(QStringLiteral("系统概览"), 14, QFont::Bold, Role::Text));

    auto addRow = [this, overview](const QString &key, QLabel *value) {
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
        addRow(QStringLiteral("版本"),
               makeLabel(QCoreApplication::applicationVersion(), 12, QFont::Medium, Role::Muted)));
    overview->body()->addWidget(
        addRow(QStringLiteral("模块"),
               makeLabel(QStringLiteral("%1 个").arg(total), 12, QFont::Medium, Role::Muted)));

    m_themeValue = makeLabel(Theme::modeName(Theme::instance().mode()), 12, QFont::Medium,
                             Role::Muted);
    overview->body()->addWidget(addRow(QStringLiteral("外观"), m_themeValue));

    overview->body()->addWidget(
        addRow(QStringLiteral("界面"),
               makeLabel(QStringLiteral("Qt %1").arg(QString::fromLatin1(qVersion())), 12,
                         QFont::Medium, Role::Muted)));

    bottomRow->addWidget(recentCard, 2);
    bottomRow->addWidget(overview, 1);
    m_contentLayout->addLayout(bottomRow);

    // ------------------------------------------------------------ 页脚
    auto *footer = makeLabel(QStringLiteral("DaSTo · 一体化工作台 · 主题令牌驱动"), 11,
                             QFont::Normal, Role::Faint);
    footer->setAlignment(Qt::AlignCenter);
    m_contentLayout->addWidget(footer);
    m_contentLayout->addStretch(1);
}

QLabel *HomePage::makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role)
{
    auto *label = new QLabel(text, m_content ? m_content : this);
    label->setFont(uiFont(pixelSize, weight));
    m_labels.append({label, role});
    return label;
}

void HomePage::refreshRecent()
{
    if (!m_recentLayout || !m_recentHost)
        return;

    while (QLayoutItem *item = m_recentLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }

    const QStringList recent = SettingsStore::instance()
                                   .string(QStringLiteral("window/recentTools"))
                                   .split(QLatin1Char(','), Qt::SkipEmptyParts);
    int shown = 0;
    for (const QString &id : recent) {
        Module *module = ModuleRegistry::instance().find(id);
        if (!module || shown >= 3)
            continue;

        auto *row = new RecentRow(module, m_recentHost);
        row->onActivate = [this](const QString &moduleId) { emit navigateRequested(moduleId); };
        m_recentLayout->addWidget(row);
        ++shown;
    }

    if (shown == 0) {
        auto *empty = new EmptyState(QStringLiteral("clock"), QStringLiteral("还没有记录"),
                                      QStringLiteral("打开任意工具后，最近使用会出现在这里"),
                                      m_recentHost);
        m_recentLayout->addWidget(empty, 1);
    } else {
        m_recentLayout->addStretch(1);
    }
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
