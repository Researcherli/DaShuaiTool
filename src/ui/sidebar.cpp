#include "sidebar.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/module.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QVBoxLayout>

#include <utility>

namespace dsto {
namespace {

const QColor kWhite(255, 255, 255);

QLabel *makeSectionLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    QFont font = uiFont(10, QFont::DemiBold);
    font.setLetterSpacing(QFont::AbsoluteSpacing, 0.9);
    label->setFont(font);
    label->setContentsMargins(12, 0, 0, 0);

    auto apply = [label]() {
        const Palette &palette = Theme::instance().palette();
        QPalette p = label->palette();
        p.setColor(QPalette::WindowText, palette.textFaint);
        label->setPalette(p);
    };
    apply();
    QObject::connect(&Theme::instance(), &Theme::changed, label, apply);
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
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(box, 11.0, 11.0);

        QLinearGradient gradient(box.topLeft(), box.bottomRight());
        gradient.setColorAt(0.0, QColor(0x1B, 0x4A, 0xD6));
        gradient.setColorAt(0.55, QColor(0x1F, 0x8F, 0xEA));
        gradient.setColorAt(1.0, QColor(0x45, 0xC6, 0xFA));
        painter.fillPath(path, gradient);

        // 顶部受光，和品牌图标保持同一层玻璃质感
        QLinearGradient sheen(box.topLeft(), QPointF(box.left(), box.bottom()));
        sheen.setColorAt(0.0, Theme::withAlpha(kWhite, 0.28));
        sheen.setColorAt(0.48, Theme::withAlpha(kWhite, 0.03));
        sheen.setColorAt(1.0, Qt::transparent);
        painter.fillPath(path, sheen);

        painter.setPen(QPen(Theme::withAlpha(kWhite, 0.24), 1.0));
        painter.drawPath(path);

        const QPixmap pixmap = icons::pixmap(QStringLiteral("logo"), kWhite, 18);
        if (!pixmap.isNull()) {
            const QSize logical = pixmap.deviceIndependentSize().toSize();
            painter.drawPixmap(QPoint((width() - logical.width()) / 2,
                                      (height() - logical.height()) / 2),
                               pixmap);
        }
    }
};

/// 侧栏中的分类标题
QLabel *makeGroupLabel(const QString &text, QWidget *parent)
{
    QLabel *label = makeSectionLabel(text, parent);
    label->setContentsMargins(12, 8, 0, 2);
    return label;
}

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
    const qreal radius = Theme::instance().metrics().radiusControl;
    QPainterPath path;
    path.addRoundedRect(box, radius, radius);

    if (m_active) {
        QLinearGradient fill(box.topLeft(), box.bottomRight());
        fill.setColorAt(0.0, Theme::withAlpha(palette.accent, dark ? 0.21 : 0.14));
        fill.setColorAt(1.0, Theme::withAlpha(palette.accent, dark ? 0.09 : 0.07));
        painter.fillPath(path, fill);

        painter.setPen(QPen(Theme::withAlpha(palette.accent, dark ? 0.26 : 0.18), 1.0));
        painter.drawPath(path);

        // 左侧指示条
        QPainterPath bar;
        const qreal barHeight = 18.0;
        bar.addRoundedRect(QRectF(0.0, (height() - barHeight) / 2.0, 3.0, barHeight), 1.5, 1.5);
        painter.fillPath(bar, palette.accent);
    } else if (m_hover > 0.01) {
        painter.fillPath(path, Theme::withAlpha(kWhite, dark ? 0.06 * m_hover : 0.0));
        if (!dark)
            painter.fillPath(path, Theme::withAlpha(QColor(12, 16, 26), 0.045 * m_hover));
    }

    const QColor foreground = m_active ? palette.accent
                                       : Theme::blend(palette.textMuted, palette.text, m_hover);

    const QPixmap pixmap = icons::pixmap(m_iconName, foreground, 18);
    if (!pixmap.isNull()) {
        const QSize logical = pixmap.deviceIndependentSize().toSize();
        painter.drawPixmap(QPoint(13, (height() - logical.height()) / 2), pixmap);
    }

    painter.setFont(uiFont(13, m_active ? QFont::DemiBold : QFont::Medium));
    painter.setPen(foreground);

    const QRect textRect(40, 0, width() - 52, height());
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
    tagline->setFont(uiFont(11));
    nameColumn->addWidget(name);
    nameColumn->addWidget(tagline);

    brandRow->addLayout(nameColumn);
    brandRow->addStretch(1);
    root->addLayout(brandRow);

    root->addSpacing(22);

    // 导航：工作区 + 工具分类（动态填充）
    root->addWidget(makeSectionLabel(QStringLiteral("工作区"), this));
    root->addSpacing(4);
    auto *homeItem = createItem(QStringLiteral("home"), QStringLiteral("home"),
                                QStringLiteral("主页"));
    root->addWidget(homeItem);

    root->addSpacing(8);

    m_toolsLayout = new QVBoxLayout;
    m_toolsLayout->setContentsMargins(0, 0, 0, 0);
    m_toolsLayout->setSpacing(3);
    root->addLayout(m_toolsLayout);

    root->addStretch(1);

    auto *settingsItem = createItem(QStringLiteral("settings"), QStringLiteral("sliders"),
                                    QStringLiteral("设置"));
    root->addWidget(settingsItem);

    auto *version = new QLabel(QStringLiteral("v%1")
                                   .arg(QCoreApplication::applicationVersion()),
                               this);
    version->setFont(uiFont(11));
    version->setContentsMargins(12, 10, 0, 0);
    version->setObjectName(QStringLiteral("sidebarVersion"));
    root->addWidget(version);

    // 需要在主题变化时统一刷新文字颜色，这里用对象名配合调色板
    connect(&Theme::instance(), &Theme::changed, this, [this, name, tagline, version]() {
        const Palette &palette = Theme::instance().palette();

        auto apply = [](QLabel *label, const QColor &color) {
            QPalette p = label->palette();
            p.setColor(QPalette::WindowText, color);
            label->setPalette(p);
        };

        apply(name, palette.text);
        apply(tagline, palette.textFaint);
        apply(version, palette.textFaint);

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

        QPalette p3 = version->palette();
        p3.setColor(QPalette::WindowText, palette.textFaint);
        version->setPalette(p3);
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
    // 清空旧工具项与分类标题（保留主页与设置）
    QLayoutItem *child = nullptr;
    while ((child = m_toolsLayout->takeAt(0)) != nullptr) {
        if (QWidget *widget = child->widget()) {
            const QString key = widget->property("moduleId").toString();
            if (!key.isEmpty())
                m_items.remove(key);
            widget->deleteLater();
        }
        delete child;
    }

    QString currentCategory;
    for (Module *module : modules) {
        const QString category = module->category();
        if (category != currentCategory) {
            m_toolsLayout->addWidget(makeGroupLabel(category, this));
            currentCategory = category;
        }

        SidebarItem *item = createItem(module->id(), module->iconName(), module->title());
        item->setProperty("moduleId", module->id());
        item->setToolTip(module->description());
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

    QLinearGradient base(0.0, 0.0, 0.0, height());
    if (dark) {
        base.setColorAt(0.0, QColor(4, 7, 13, 178));
        base.setColorAt(1.0, QColor(8, 11, 18, 138));
    } else {
        base.setColorAt(0.0, QColor(0xED, 0xF0, 0xF6, 246));
        base.setColorAt(1.0, QColor(0xF4, 0xF6, 0xFA, 246));
    }
    painter.fillRect(rect(), base);

    // 右侧用极淡的渐变收边，替代生硬的 1px 分隔线
    QLinearGradient edge(width() - 16, 0, width(), 0);
    edge.setColorAt(0.0, Qt::transparent);
    edge.setColorAt(1.0, Theme::withAlpha(palette.shadow, dark ? 0.16 : 0.07));
    painter.fillRect(QRectF(width() - 16, 0, 16, height()), edge);
}

} // namespace dsto
