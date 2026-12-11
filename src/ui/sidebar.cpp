#include "sidebar.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/module.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QVBoxLayout>

#include <utility>

namespace dsto {
namespace {

const QColor kWhite(255, 255, 255);

QLabel *makeGroupLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setFont(uiFont(10, QFont::DemiBold));
    label->setContentsMargins(11, 0, 0, 0);
    return label;
}

/// 品牌标记：圆角渐变方块 + 内嵌 logo
class LogoMark : public QWidget
{
public:
    explicit LogoMark(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedSize(34, 34);
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Palette &palette = Theme::instance().palette();

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(box, 10.0, 10.0);

        QLinearGradient gradient(box.topLeft(), box.bottomRight());
        gradient.setColorAt(0.0, Theme::blend(palette.accent, kWhite, 0.22));
        gradient.setColorAt(1.0, Theme::blend(palette.accent, QColor(0xA8, 0x55, 0xF7), 0.55));
        painter.fillPath(path, gradient);

        painter.setPen(QPen(Theme::withAlpha(kWhite, 0.22), 1.0));
        painter.drawPath(path);

        const QPixmap pixmap = icons::pixmap(QStringLiteral("logo"), kWhite, 19);
        if (!pixmap.isNull()) {
            const QSize logical = pixmap.deviceIndependentSize().toSize();
            painter.drawPixmap(QPoint((width() - logical.width()) / 2,
                                      (height() - logical.height()) / 2),
                               pixmap);
        }
    }
};

} // namespace

// ---------------------------------------------------------------- SidebarItem

SidebarItem::SidebarItem(const QString &id, const QString &iconName, const QString &text,
                         QWidget *parent)
    : QAbstractButton(parent)
    , m_id(id)
    , m_iconName(iconName)
{
    setText(text);
    setCheckable(false);
    setFixedHeight(40);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setFont(uiFont(13, QFont::Medium));
    setAttribute(Qt::WA_Hover, true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void SidebarItem::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    setFont(uiFont(13, active ? QFont::DemiBold : QFont::Medium));
    update();
}

void SidebarItem::setHoverProgress(qreal value)
{
    m_hover = qBound(0.0, value, 1.0);
    update();
}

void SidebarItem::refreshTheme()
{
    update();
}

void SidebarItem::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath path;
    path.addRoundedRect(box, Theme::instance().metrics().radiusControl, Theme::instance().metrics().radiusControl);

    if (m_active) {
        painter.fillPath(path, Theme::withAlpha(palette.accent, dark ? 0.17 : 0.12));

        // 左侧指示条
        QPainterPath bar;
        const qreal barHeight = 16.0;
        bar.addRoundedRect(QRectF(0.0, (height() - barHeight) / 2.0, 2.6, barHeight), 1.3, 1.3);
        painter.fillPath(bar, palette.accent);
    } else if (m_hover > 0.01) {
        painter.fillPath(path, Theme::withAlpha(kWhite, dark ? 0.055 * m_hover : 0.0));
        if (!dark)
            painter.fillPath(path, Theme::withAlpha(QColor(12, 16, 26), 0.04 * m_hover));
    }

    const QColor foreground = m_active ? palette.accent
                                       : Theme::blend(palette.textMuted, palette.text, m_hover);

    const QPixmap pixmap = icons::pixmap(m_iconName, foreground, 18);
    if (!pixmap.isNull()) {
        const QSize logical = pixmap.deviceIndependentSize().toSize();
        painter.drawPixmap(QPoint(12, (height() - logical.height()) / 2), pixmap);
    }

    painter.setFont(uiFont(13, m_active ? QFont::DemiBold : QFont::Medium));
    painter.setPen(foreground);

    const QRect textRect(38, 0, width() - 46, height());
    painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, text());
}

void SidebarItem::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    if (!m_animation) {
        m_animation = new QPropertyAnimation(this, "hoverProgress", this);
        m_animation->setDuration(140);
        m_animation->setEasingCurve(QEasingCurve::OutCubic);
    }
    m_animation->stop();
    m_animation->setStartValue(m_hover);
    m_animation->setEndValue(1.0);
    m_animation->start();
}

void SidebarItem::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    if (!m_animation)
        return;
    m_animation->stop();
    m_animation->setStartValue(m_hover);
    m_animation->setEndValue(0.0);
    m_animation->start();
}

// ------------------------------------------------------------------- Sidebar

Sidebar::Sidebar(QWidget *parent)
    : QWidget(parent)
{
    setFixedWidth(kWidth);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 18, 14, 16);
    root->setSpacing(2);

    // 品牌区
    auto *brandRow = new QHBoxLayout;
    brandRow->setContentsMargins(4, 0, 0, 0);
    brandRow->setSpacing(10);
    brandRow->addWidget(new LogoMark(this));

    auto *nameColumn = new QVBoxLayout;
    nameColumn->setContentsMargins(0, 0, 0, 0);
    nameColumn->setSpacing(0);

    auto *name = new QLabel(QStringLiteral("DaSTo"), this);
    name->setFont(uiFont(15, QFont::Bold));
    auto *tagline = new QLabel(QStringLiteral("一体化辅助工具箱"), this);
    tagline->setFont(uiFont(10));
    nameColumn->addWidget(name);
    nameColumn->addWidget(tagline);

    brandRow->addLayout(nameColumn);
    brandRow->addStretch(1);
    root->addLayout(brandRow);

    root->addSpacing(20);

    // 导航分组
    auto *navLabel = makeGroupLabel(QStringLiteral("导航"), this);
    root->addWidget(navLabel);
    root->addSpacing(2);

    auto *homeItem = createItem(QStringLiteral("home"), QStringLiteral("home"),
                                QStringLiteral("主页"));
    root->addWidget(homeItem);

    root->addSpacing(16);

    auto *toolsLabel = makeGroupLabel(QStringLiteral("工具"), this);
    root->addWidget(toolsLabel);
    root->addSpacing(2);

    m_toolsLayout = new QVBoxLayout;
    m_toolsLayout->setContentsMargins(0, 0, 0, 0);
    m_toolsLayout->setSpacing(2);
    root->addLayout(m_toolsLayout);

    root->addStretch(1);

    // 底部分隔线
    auto *divider = new QWidget(this);
    divider->setFixedHeight(1);
    divider->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    divider->setObjectName(QStringLiteral("sidebarDivider"));
    root->addWidget(divider);
    root->addSpacing(8);

    auto *settingsItem = createItem(QStringLiteral("settings"), QStringLiteral("sliders"),
                                    QStringLiteral("设置"));
    root->addWidget(settingsItem);

    auto *version = new QLabel(QStringLiteral("v%1 · 框架预览")
                                   .arg(QCoreApplication::applicationVersion()),
                               this);
    version->setFont(uiFont(10));
    version->setContentsMargins(12, 8, 0, 0);
    version->setObjectName(QStringLiteral("sidebarVersion"));
    root->addWidget(version);

    // 需要在主题变化时统一刷新文字颜色，这里用对象名配合调色板
    connect(&Theme::instance(), &Theme::changed, this, [this, navLabel, toolsLabel, name, tagline,
                                                        version, divider]() {
        const Palette &palette = Theme::instance().palette();

        auto apply = [](QLabel *label, const QColor &color) {
            QPalette p = label->palette();
            p.setColor(QPalette::WindowText, color);
            label->setPalette(p);
        };

        apply(name, palette.text);
        apply(tagline, palette.textFaint);
        apply(navLabel, palette.textFaint);
        apply(toolsLabel, palette.textFaint);
        apply(version, palette.textFaint);

        divider->setStyleSheet(QStringLiteral("background-color: %1;")
                                   .arg(Theme::withAlpha(palette.border, 0.8).name(QColor::HexArgb)));

        for (SidebarItem *item : std::as_const(m_items))
            item->refreshTheme();
        update();
    });

    // 首次手动应用一次颜色
    {
        const Palette &palette = Theme::instance().palette();
        QPalette p = name->palette();
        p.setColor(QPalette::WindowText, palette.text);
        name->setPalette(p);

        QPalette p2 = tagline->palette();
        p2.setColor(QPalette::WindowText, palette.textFaint);
        tagline->setPalette(p2);

        QPalette p3 = navLabel->palette();
        p3.setColor(QPalette::WindowText, palette.textFaint);
        navLabel->setPalette(p3);
        toolsLabel->setPalette(p3);
        version->setPalette(p3);

        divider->setStyleSheet(QStringLiteral("background-color: %1;")
                                   .arg(Theme::withAlpha(palette.border, 0.8).name(QColor::HexArgb)));
    }
}

SidebarItem *Sidebar::createItem(const QString &id, const QString &icon, const QString &text)
{
    auto *item = new SidebarItem(id, icon, text, this);
    connect(item, &QAbstractButton::clicked, this, [this, id]() {
        setCurrent(id);
        emit navigateRequested(id);
    });
    m_items.insert(id, item);
    return item;
}

void Sidebar::populate(const QList<Module *> &modules)
{
    // 清空旧工具项（保留主页与设置）
    QLayoutItem *child = nullptr;
    while ((child = m_toolsLayout->takeAt(0)) != nullptr) {
        if (QWidget *widget = child->widget()) {
            const QString key = widget->property("moduleId").toString();
            m_items.remove(key);
            widget->deleteLater();
        }
        delete child;
    }

    for (Module *module : modules) {
        SidebarItem *item = createItem(module->id(), module->iconName(), module->title());
        item->setProperty("moduleId", module->id());
        m_toolsLayout->addWidget(item);
    }

    if (m_current.isEmpty())
        setCurrent(QStringLiteral("home"));
    else
        setCurrent(m_current);
}

void Sidebar::setCurrent(const QString &id)
{
    m_current = id;
    for (auto it = m_items.cbegin(); it != m_items.cend(); ++it)
        it.value()->setActive(it.key() == id);
}

void Sidebar::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // 跟随窗口左上 / 左下圆角
    const bool rounded = window() && !window()->isMaximized();
    if (rounded) {
        const qreal r = Theme::instance().metrics().radiusWindow;
        QPainterPath path;
        path.moveTo(0.0, r);
        path.quadTo(0.0, 0.0, r, 0.0);
        path.lineTo(width(), 0.0);
        path.lineTo(width(), height());
        path.lineTo(r, height());
        path.quadTo(0.0, height(), 0.0, height() - r);
        path.closeSubpath();
        painter.setClipPath(path);
    }

    const QColor base = dark ? Theme::withAlpha(QColor(0, 0, 0), 0.26)
                             : Theme::withAlpha(kWhite, 0.55);
    painter.fillRect(rect(), base);

    painter.setPen(QPen(Theme::withAlpha(palette.border, 0.85), 1.0));
    painter.drawLine(width() - 1, 0, width() - 1, height());
}

} // namespace dsto
