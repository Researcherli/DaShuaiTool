#include "feature_tile.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/module.h"
#include "ui/widgets/icon_button.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

namespace dsto {
namespace {

/// 磁贴左侧的圆角图标底座
class TileIcon : public QWidget
{
public:
    TileIcon(const QString &iconName, const QColor &tint, int size, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_iconName(iconName)
        , m_tint(tint)
        , m_size(size)
    {
        setFixedSize(size, size);
    }

    void setContent(const QString &iconName, const QColor &tint)
    {
        m_iconName = iconName;
        m_tint = tint;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(box, m_size * 0.30, m_size * 0.30);

        QLinearGradient gradient(box.topLeft(), box.bottomRight());
        gradient.setColorAt(0.0, Theme::withAlpha(m_tint, 0.24));
        gradient.setColorAt(1.0, Theme::withAlpha(m_tint, 0.11));
        painter.fillPath(path, gradient);

        painter.setPen(QPen(Theme::withAlpha(m_tint, 0.26), 1.0));
        painter.drawPath(path);

        const QPixmap pixmap = icons::pixmap(m_iconName, m_tint, qRound(m_size * 0.50));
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
    int m_size = 38;
};

/// 按模块 id 稳定分配一个蓝色系点缀色
QColor tintForModule(const Module *module)
{
    if (!module)
        return Theme::instance().palette().accent;

    if (module->tint().isValid())
        return module->tint();

    // 蓝系点缀：从深蓝到浅天蓝，保证同一页面里的色彩统一
    static const QColor palette[] = {
        QColor(0x25, 0x63, 0xEB), // 深蓝
        QColor(0x3B, 0x82, 0xF6), // 蓝
        QColor(0x4F, 0x9C, 0xF9), // 中蓝
        QColor(0x0E, 0xA5, 0xE9), // 天蓝
        QColor(0x22, 0xC3, 0xE6), // 青蓝
        QColor(0x38, 0xBD, 0xF8), // 浅天蓝
    };

    const uint hash = qHash(module->id());
    return palette[hash % (sizeof(palette) / sizeof(palette[0]))];
}

} // namespace

FeatureTile::FeatureTile(Module *module, QWidget *parent)
    : GlassCard(parent)
    , m_module(module)
{
    setInteractive(true);
    setVariant(Variant::Glass);
    setContentMargins(QMargins(14, 13, 12, 13));
    setSpacing(0);
    setFixedHeight(84);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    const QColor tint = tintForModule(module);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(12);

    m_iconTile = new TileIcon(module->iconName(), tint, 38, this);
    row->addWidget(m_iconTile, 0, Qt::AlignVCenter);

    auto *textColumn = new QVBoxLayout;
    textColumn->setContentsMargins(0, 0, 0, 0);
    textColumn->setSpacing(2);

    m_title = new QLabel(module->title(), this);
    m_title->setFont(uiFont(14, QFont::Bold));
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    textColumn->addWidget(m_title);

    m_status = new QLabel(this);
    m_status->setFont(uiFont(11));
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    textColumn->addWidget(m_status);

    row->addLayout(textColumn, 1);

    m_arrow = new IconButton(QStringLiteral("arrow-up-right"), 26, 14, this);
    m_arrow->setVariant(IconButton::Variant::Ghost);
    m_arrow->setRadius(7);
    row->addWidget(m_arrow, 0, Qt::AlignVCenter);

    body()->addLayout(row);

    const bool available = module && module->available();
    if (!available && module && !module->badge().isEmpty())
        m_status->setText(module->badge());
    else
        m_status->setText(available ? QStringLiteral("可用") : QStringLiteral("规划中"));

    connect(this, &GlassCard::clicked, this,
            [this]() { emit activated(m_module ? m_module->id() : QString()); });
    connect(m_arrow, &QAbstractButton::clicked, this,
            [this]() { emit activated(m_module ? m_module->id() : QString()); });
    connect(&Theme::instance(), &Theme::changed, this, &FeatureTile::refreshTheme);

    refreshTheme();
}

void FeatureTile::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();
    const bool available = m_module && m_module->available();

    QPalette titlePalette = m_title->palette();
    titlePalette.setColor(QPalette::WindowText, palette.text);
    m_title->setPalette(titlePalette);

    QPalette statusPalette = m_status->palette();
    statusPalette.setColor(QPalette::WindowText, available ? palette.success : palette.textMuted);
    m_status->setPalette(statusPalette);

    if (auto *tile = static_cast<TileIcon *>(m_iconTile))
        tile->setContent(m_module ? m_module->iconName() : QString(), tintForModule(m_module));
}

} // namespace dsto
