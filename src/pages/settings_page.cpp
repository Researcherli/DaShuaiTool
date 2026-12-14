#include "settings_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/update_service.h"
#include "platform/file_association.h"
#include "ui/sidebar.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/thin_progress_bar.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStringConverter>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace dsto {
namespace {

const QColor kWhite(255, 255, 255);

QString formatSize(qint64 bytes)
{
    if (bytes <= 0)
        return QString();
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(qMax<qint64>(1, bytes / 1024));
    return QStringLiteral("%1 MB").arg(QString::number(double(bytes) / 1024.0 / 1024.0, 'f', 1));
}

/// 圆角图标底座
class IconBadge : public QWidget
{
public:
    IconBadge(const QString &iconName, const QColor &tint, int size, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_iconName(iconName)
        , m_tint(tint)
        , m_size(size)
    {
        setFixedSize(size, size);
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
        gradient.setColorAt(0.0, Theme::withAlpha(m_tint, 0.26));
        gradient.setColorAt(1.0, Theme::withAlpha(m_tint, 0.10));
        painter.fillPath(path, gradient);
        painter.setPen(QPen(Theme::withAlpha(m_tint, 0.28), 1.0));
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
    int m_size = 40;
};

} // namespace

SettingsPage::SettingsPage(QWidget *parent)
    : QWidget(parent)
    , m_updater(new UpdateService(this))
{
    build();

    connect(m_updater, &UpdateService::checkStarted, this, [this]() { applyState(State::Checking); });
    connect(m_updater, &UpdateService::checkFinished, this, &SettingsPage::handleCheckFinished);

    connect(m_updater, &UpdateService::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (total <= 0)
            return;
        const qreal ratio = qreal(received) / qreal(total);
        if (m_progress)
            m_progress->setValue(ratio);
        if (m_updateState)
            m_updateState->setText(QStringLiteral("正在下载… %1%").arg(int(ratio * 100.0)));
    });

    connect(m_updater, &UpdateService::downloadFinished, this,
            [this](const QString &filePath) { installUpdate(filePath); });

    connect(m_updater, &UpdateService::downloadFailed, this, [this](const QString &reason) {
        applyState(State::Failed, reason);
    });

    connect(&Theme::instance(), &Theme::changed, this, &SettingsPage::refreshTheme);
    connect(&Theme::instance(), &Theme::fontChanged, this, [this]() {
        refreshFontControls();
        updateFontPreview();
    });

    refreshTheme();

    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.contains(QStringLiteral("--check-update"))
        || arguments.contains(QStringLiteral("--auto-install"))) {
        selectSection(Section::Update);
        QTimer::singleShot(400, this, [this]() { m_updater->checkForUpdates(); });
    }
}

void SettingsPage::build()
{
    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ------------------------------------------------------------ 二级导航
    auto *nav = new QWidget(this);
    nav->setFixedWidth(196);
    auto *navLayout = new QVBoxLayout(nav);
    navLayout->setContentsMargins(16, 10, 12, 16);
    navLayout->setSpacing(4);

    const struct {
        Section section;
        QString icon;
        QString title;
    } entries[] = {
        {Section::Appearance, QStringLiteral("palette"), QStringLiteral("外观")},
        {Section::Update, QStringLiteral("refresh"), QStringLiteral("更新")},
        {Section::About, QStringLiteral("globe"), QStringLiteral("关于")},
    };

    for (const auto &entry : entries) {
        auto *item = new SidebarItem(QStringLiteral("settings-%1").arg(int(entry.section)),
                                     entry.icon, entry.title, nav);
        const Section section = entry.section;
        connect(item, &QAbstractButton::clicked, this, [this, section]() { selectSection(section); });
        navLayout->addWidget(item);
        m_navItems.append(item);
    }

    navLayout->addStretch(1);

    auto *version = new QLabel(QStringLiteral("v%1").arg(UpdateService::currentVersion()), nav);
    version->setFont(uiFont(11));
    version->setContentsMargins(12, 0, 0, 0);
    version->setObjectName(QStringLiteral("navVersion"));
    navLayout->addWidget(version);

    root->addWidget(nav);

    // ------------------------------------------------------------ 内容区
    m_content = new QStackedWidget(this);
    m_content->addWidget(buildAppearance());
    m_content->addWidget(buildUpdate());
    m_content->addWidget(buildAbout());
    root->addWidget(m_content, 1);

    selectSection(Section::Appearance);
}

QWidget *SettingsPage::buildAppearance()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *page = new QWidget(this);
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->viewport()->setAutoFillBackground(false);
    root->addWidget(scroll);

    auto *content = new QWidget(scroll);
    auto *outer = new QVBoxLayout(content);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto *inner = new QWidget(content);
    auto *layout = new QVBoxLayout(inner);
    layout->setContentsMargins(metrics.pagePadding - 8, 10, metrics.pagePadding, 26);
    layout->setSpacing(14);
    outer->addWidget(inner);
    outer->addStretch(1);
    scroll->setWidget(content);

    // 主题
    auto *themeCard = new GlassCard(content);
    themeCard->setRadius(20);
    themeCard->setContentMargins(QMargins(22, 18, 22, 20));
    themeCard->setSpacing(12);
    themeCard->body()->addWidget(makeLabel(QStringLiteral("主题"), 15, QFont::Bold, Role::Text, themeCard));
    themeCard->body()->addWidget(
        makeLabel(QStringLiteral("选择界面配色，立即生效"), 12, QFont::Normal, Role::Faint, themeCard));

    auto *themeRow = new QHBoxLayout;
    themeRow->setContentsMargins(0, 0, 0, 0);
    themeRow->setSpacing(10);

    const struct {
        Theme::Mode mode;
        QString label;
        QString icon;
    } themeEntries[] = {
        {Theme::Mode::Light, QStringLiteral("浅色"), QStringLiteral("sun")},
        {Theme::Mode::Dark, QStringLiteral("深色"), QStringLiteral("moon")},
        {Theme::Mode::System, QStringLiteral("跟随系统"), QStringLiteral("monitor")},
    };

    for (const auto &entry : themeEntries) {
        auto *button = new PillButton(entry.label, entry.icon, themeCard);
        button->setPill(false);
        button->setTextPixelSize(12);
        const Theme::Mode mode = entry.mode;
        connect(button, &QAbstractButton::clicked, this, [this, mode]() {
            Theme::instance().setMode(mode);
            refreshThemeButtons();
        });
        m_themeButtons.append(button);
        themeRow->addWidget(button, 1);
    }
    themeCard->body()->addLayout(themeRow);

    // 字体与字号
    auto *fontCard = new GlassCard(content);
    fontCard->setRadius(20);
    fontCard->setContentMargins(QMargins(22, 18, 22, 20));
    fontCard->setSpacing(12);
    fontCard->body()->addWidget(makeLabel(QStringLiteral("字体"), 15, QFont::Bold, Role::Text, fontCard));

    auto *fontRow = new QHBoxLayout;
    fontRow->setContentsMargins(0, 0, 0, 0);
    fontRow->setSpacing(12);
    fontRow->addWidget(makeLabel(QStringLiteral("字体系列"), 12, QFont::Normal, Role::Muted, fontCard));

    m_fontCombo = new QComboBox(fontCard);
    m_fontCombo->setCursor(Qt::PointingHandCursor);
    m_fontCombo->setFixedWidth(240);
    m_fontCombo->addItem(QStringLiteral("默认（英文等宽 + 中文等宽）"), QString());
    for (const QString &family : Theme::availableFamilies())
        m_fontCombo->addItem(family, family);
    connect(m_fontCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        const QString family = m_fontCombo->itemData(index).toString();
        Theme::instance().setFontFamily(family);
    });
    fontRow->addWidget(m_fontCombo);
    fontRow->addStretch(1);
    fontCard->body()->addLayout(fontRow);

    auto *sizeRow = new QHBoxLayout;
    sizeRow->setContentsMargins(0, 0, 0, 0);
    sizeRow->setSpacing(12);
    sizeRow->addWidget(makeLabel(QStringLiteral("字号"), 12, QFont::Normal, Role::Muted, fontCard));

    const struct {
        QString label;
        qreal scale;
    } sizeEntries[] = {
        {QStringLiteral("小"), 0.92},
        {QStringLiteral("标准"), 1.00},
        {QStringLiteral("大"), 1.08},
        {QStringLiteral("特大"), 1.16},
    };

    auto *sizeButtons = new QHBoxLayout;
    sizeButtons->setContentsMargins(0, 0, 0, 0);
    sizeButtons->setSpacing(8);
    for (const auto &entry : sizeEntries) {
        auto *button = new PillButton(entry.label, QString(), fontCard);
        button->setPill(false);
        button->setTextPixelSize(12);
        button->setMinimumWidth(64);
        const qreal scale = entry.scale;
        connect(button, &QAbstractButton::clicked, this, [this, scale]() {
            Theme::instance().setFontScale(scale);
            refreshSizeButtons();
        });
        m_sizeButtons.append(button);
        sizeButtons->addWidget(button, 1);
    }
    sizeRow->addLayout(sizeButtons, 1);
    fontCard->body()->addLayout(sizeRow);

    // 主题与字体并排，避免卡片全宽时内容过于稀疏
    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(14);
    topRow->addWidget(themeCard, 1);
    topRow->addWidget(fontCard, 1);
    layout->addLayout(topRow);

    // 预览
    auto *previewCard = new GlassCard(content);
    previewCard->setRadius(20);
    previewCard->setContentMargins(QMargins(22, 18, 22, 20));
    previewCard->setSpacing(8);
    previewCard->body()->addWidget(
        makeLabel(QStringLiteral("预览"), 15, QFont::Bold, Role::Text, previewCard));

    m_previewTitle = makeLabel(QStringLiteral("DaSTo 一体化辅助工具箱"), 18, QFont::Bold, Role::Text,
                               previewCard);
    previewCard->body()->addWidget(m_previewTitle);

    m_previewBody = makeLabel(
        QStringLiteral("0123456789 ABCdef 主题令牌 · 模块化设计 · 实时预览"), 12, QFont::Normal,
        Role::Muted, previewCard);
    previewCard->body()->addWidget(m_previewBody);

    layout->addWidget(previewCard);

    // Markdown 默认打开方式
    auto *mdCard = new GlassCard(content);
    mdCard->setRadius(20);
    mdCard->setContentMargins(QMargins(22, 18, 22, 20));
    mdCard->setSpacing(8);
    mdCard->body()->addWidget(
        makeLabel(QStringLiteral("Markdown"), 15, QFont::Bold, Role::Text, mdCard));
    mdCard->body()->addWidget(makeLabel(
        QStringLiteral("把 DaSTo 登记为 .md / .markdown 的打开程序，双击文件直接进入 Markdown 子界面。"),
        12, QFont::Normal, Role::Muted, mdCard));

    auto *assocRow = new QHBoxLayout;
    assocRow->setContentsMargins(0, 4, 0, 0);
    assocRow->setSpacing(12);
    assocRow->addStretch(1);
    m_defaultAppButton = new PillButton(QStringLiteral("设为默认"), QStringLiteral("file-text"), mdCard);
    m_defaultAppButton->setPill(false);
    m_defaultAppButton->setTextPixelSize(12);
    connect(m_defaultAppButton, &QAbstractButton::clicked, this, [this]() {
        if (md_assoc::isRegistered())
            md_assoc::unregister();
        else
            md_assoc::registerAsDefault();
        refreshDefaultAppButton();
    });
    assocRow->addWidget(m_defaultAppButton);
    mdCard->body()->addLayout(assocRow);

    layout->addWidget(mdCard);
    layout->addStretch(1);

    refreshDefaultAppButton();

    return page;
}

QWidget *SettingsPage::buildUpdate()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *page = new QWidget(this);
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->viewport()->setAutoFillBackground(false);
    root->addWidget(scroll);

    auto *content = new QWidget(scroll);
    auto *outer = new QVBoxLayout(content);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto *inner = new QWidget(content);
    auto *layout = new QVBoxLayout(inner);
    layout->setContentsMargins(metrics.pagePadding - 8, 10, metrics.pagePadding, 26);
    layout->setSpacing(14);
    outer->addWidget(inner);
    outer->addStretch(1);
    scroll->setWidget(content);

    auto *card = new GlassCard(content);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 20, 22, 20));
    card->setSpacing(13);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(13);
    header->addWidget(new IconBadge(QStringLiteral("refresh"), Theme::instance().palette().accent,
                                    40, card),
                      0, Qt::AlignVCenter);

    auto *headerText = new QVBoxLayout;
    headerText->setContentsMargins(0, 0, 0, 0);
    headerText->setSpacing(2);
    headerText->addWidget(makeLabel(QStringLiteral("在线更新"), 15, QFont::Bold, Role::Text, card));
    headerText->addWidget(makeLabel(QStringLiteral("当前版本 %1").arg(UpdateService::currentVersion()),
                                    12, QFont::Normal, Role::Faint, card));
    header->addLayout(headerText, 1);
    card->body()->addLayout(header);

    m_updateState = makeLabel(QString(), 12, QFont::Normal, Role::Muted, card);
    m_updateState->setWordWrap(true);
    card->body()->addWidget(m_updateState);

    m_updateNotes = makeLabel(QString(), 12, QFont::Normal, Role::Muted, card);
    m_updateNotes->setWordWrap(true);
    m_updateNotes->setTextFormat(Qt::RichText);
    m_updateNotes->setVisible(false);
    card->body()->addWidget(m_updateNotes);

    m_progress = new ThinProgressBar(card);
    m_progress->setVisible(false);
    card->body()->addWidget(m_progress);

    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(10);

    m_checkButton = new PillButton(QStringLiteral("检查更新"), QStringLiteral("refresh"), card);
    m_checkButton->setVariant(PillButton::Variant::Primary);
    m_checkButton->setTextPixelSize(12);
    connect(m_checkButton, &QAbstractButton::clicked, this, [this]() { m_updater->checkForUpdates(); });
    actions->addWidget(m_checkButton);

    m_installButton = new PillButton(QStringLiteral("下载并安装"), QStringLiteral("download"), card);
    m_installButton->setVariant(PillButton::Variant::Soft);
    m_installButton->setTextPixelSize(12);
    m_installButton->setVisible(false);
    connect(m_installButton, &QAbstractButton::clicked, this, [this]() {
        if (m_state == State::Available) {
            applyState(State::Downloading);
            m_updater->download(m_info);
        }
    });
    actions->addWidget(m_installButton);
    actions->addStretch(1);
    card->body()->addLayout(actions);

    layout->addWidget(card);
    layout->addStretch(1);

    applyState(State::Idle);
    return page;
}

QWidget *SettingsPage::buildAbout()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *page = new QWidget(this);
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->viewport()->setAutoFillBackground(false);
    root->addWidget(scroll);

    auto *content = new QWidget(scroll);
    auto *outer = new QVBoxLayout(content);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto *inner = new QWidget(content);
    auto *layout = new QVBoxLayout(inner);
    layout->setContentsMargins(metrics.pagePadding - 8, 10, metrics.pagePadding, 26);
    layout->setSpacing(14);
    outer->addWidget(inner);
    outer->addStretch(1);
    scroll->setWidget(content);

    auto *card = new GlassCard(content);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 20, 22, 22));
    card->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(13);
    header->addWidget(new IconBadge(QStringLiteral("logo"), Theme::instance().palette().accent, 44,
                                    card),
                      0, Qt::AlignVCenter);

    auto *headerText = new QVBoxLayout;
    headerText->setContentsMargins(0, 0, 0, 0);
    headerText->setSpacing(2);
    headerText->addWidget(makeLabel(QStringLiteral("DaSTo"), 16, QFont::Bold, Role::Text, card));
    headerText->addWidget(makeLabel(QStringLiteral("一体化辅助工具箱"), 12, QFont::Normal, Role::Faint,
                                    card));
    header->addLayout(headerText, 1);
    card->body()->addLayout(header);

    auto addRow = [this, card](const QString &key, QWidget *value) {
        auto *row = new QWidget(card);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(8);
        line->addWidget(makeLabel(key, 12, QFont::Normal, Role::Faint, row));
        line->addStretch(1);
        line->addWidget(value);
        return row;
    };

    card->body()->addWidget(addRow(QStringLiteral("版本"), makeLabel(
                                                           UpdateService::currentVersion(), 12,
                                                           QFont::Medium, Role::Muted, card)));
    card->body()->addWidget(addRow(
        QStringLiteral("界面"),
        makeLabel(QStringLiteral("Qt %1").arg(QString::fromLatin1(qVersion())), 12, QFont::Medium,
                  Role::Muted, card)));

    auto *repo = makeLabel(QString(), 12, QFont::Medium, Role::Accent, card);
    repo->setTextFormat(Qt::RichText);
    repo->setText(QStringLiteral("<a href=\"%1\" style=\"text-decoration:none;\">%2</a>")
                      .arg(UpdateService::repositoryUrl(), UpdateService::repositorySlug()));
    repo->setOpenExternalLinks(true);
    repo->setObjectName(QStringLiteral("repoLink"));
    card->body()->addWidget(addRow(QStringLiteral("仓库"), repo));

    layout->addWidget(card);
    layout->addStretch(1);
    return page;
}

void SettingsPage::selectSection(Section section)
{
    m_section = section;
    if (m_content)
        m_content->setCurrentIndex(int(section));

    for (int i = 0; i < m_navItems.size(); ++i)
        m_navItems[i]->setActive(i == int(section));
}

void SettingsPage::refreshDefaultAppButton()
{
    if (!m_defaultAppButton)
        return;

    if (md_assoc::isRegistered())
        m_defaultAppButton->setText(QStringLiteral("已设为默认 · 点击取消"));
    else
        m_defaultAppButton->setText(QStringLiteral("设为默认"));
}

QLabel *SettingsPage::makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role,
                                QWidget *parent)
{
    auto *label = new QLabel(text, parent ? parent : this);
    label->setFont(uiFont(pixelSize, weight));
    m_labels.append({label, role});
    return label;
}

void SettingsPage::refreshTheme()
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

        if (entry.first->objectName() == QLatin1String("repoLink")) {
            entry.first->setStyleSheet(
                QStringLiteral("a { color: %1; text-decoration: none; }")
                    .arg(palette.accent.name(QColor::HexRgb)));
        }
    }

    // 二级导航版本号
    if (auto *navVersion = findChild<QLabel *>(QStringLiteral("navVersion"))) {
        QPalette p = navVersion->palette();
        p.setColor(QPalette::WindowText, palette.textFaint);
        navVersion->setPalette(p);
    }

    // 字体下拉框
    if (m_fontCombo) {
        m_fontCombo->setStyleSheet(
            QStringLiteral(
                "QComboBox { background-color: %1; border: 1px solid %2; border-radius: 10px;"
                " padding: 6px 12px; color: %3; }"
                "QComboBox:hover { border-color: %4; }"
                "QComboBox::drop-down { border: none; width: 24px; }"
                "QComboBox QAbstractItemView { background-color: %5; border: 1px solid %2;"
                " outline: none; padding: 4px; }"
                "QComboBox QAbstractItemView::item { padding: 6px 10px; border-radius: 6px;"
                " color: %3; }"
                "QComboBox QAbstractItemView::item:selected { background-color: %6; }")
                .arg(palette.surface.name(QColor::HexArgb), palette.border.name(QColor::HexArgb),
                     palette.text.name(QColor::HexRgb), palette.borderStrong.name(QColor::HexArgb),
                     palette.surfaceRaised.name(QColor::HexArgb),
                     palette.accentSoft.name(QColor::HexArgb)));
    }

    refreshThemeButtons();
    refreshSizeButtons();

    if (m_updateState) {
        const QColor color = m_state == State::Failed ? palette.danger
                             : m_state == State::Available ? palette.success
                                                           : palette.textMuted;
        QPalette p = m_updateState->palette();
        p.setColor(QPalette::WindowText, color);
        m_updateState->setPalette(p);
    }
}

void SettingsPage::refreshThemeButtons()
{
    const Theme::Mode mode = Theme::instance().mode();
    for (PillButton *button : std::as_const(m_themeButtons)) {
        const QString label = button->text();
        const bool active = (label == QStringLiteral("浅色") && mode == Theme::Mode::Light)
                            || (label == QStringLiteral("深色") && mode == Theme::Mode::Dark)
                            || (label == QStringLiteral("跟随系统") && mode == Theme::Mode::System);
        button->setVariant(active ? PillButton::Variant::Primary : PillButton::Variant::Ghost);
    }
}

void SettingsPage::refreshSizeButtons()
{
    const qreal scale = Theme::instance().fontScale();
    static const qreal scales[] = {0.92, 1.00, 1.08, 1.16};
    for (int i = 0; i < m_sizeButtons.size(); ++i) {
        const bool active = i < 4 && qAbs(scale - scales[i]) < 0.01;
        m_sizeButtons[i]->setVariant(active ? PillButton::Variant::Primary
                                            : PillButton::Variant::Ghost);
    }
}

void SettingsPage::refreshFontControls()
{
    if (!m_fontCombo)
        return;
    const QString current = Theme::instance().fontFamily();
    const int index = m_fontCombo->findData(current);
    if (index >= 0 && index != m_fontCombo->currentIndex()) {
        QSignalBlocker blocker(m_fontCombo);
        m_fontCombo->setCurrentIndex(index);
    }
    refreshSizeButtons();
}

void SettingsPage::updateFontPreview()
{
    if (m_previewTitle)
        m_previewTitle->setFont(uiFont(18, QFont::Bold));
    if (m_previewBody)
        m_previewBody->setFont(uiFont(12));
}

void SettingsPage::applyState(State state, const QString &message)
{
    m_state = state;

    const bool showInstall = (state == State::Available || state == State::Downloading
                              || state == State::Ready);

    if (m_progress) {
        m_progress->setVisible(state == State::Downloading);
        if (state != State::Downloading)
            m_progress->setValue(0.0);
    }

    if (m_installButton) {
        m_installButton->setVisible(showInstall);
        m_installButton->setEnabled(state == State::Available || state == State::Ready);
        m_installButton->setText(state == State::Downloading ? QStringLiteral("下载中…")
                                                             : QStringLiteral("下载并安装"));
    }

    if (m_checkButton) {
        m_checkButton->setEnabled(state != State::Checking && state != State::Downloading);
        m_checkButton->setText(state == State::Checking
                                   ? QStringLiteral("正在检查…")
                                   : (showInstall ? QStringLiteral("重新检查")
                                                  : QStringLiteral("检查更新")));
    }

    if (m_updateNotes)
        m_updateNotes->setVisible(false);

    if (m_updateState) {
        switch (state) {
        case State::Idle:
            m_updateState->setText(QStringLiteral("点击「检查更新」获取最新版本"));
            break;
        case State::Checking:
            m_updateState->setText(QStringLiteral("正在检查更新…"));
            break;
        case State::UpToDate:
            m_updateState->setText(
                message.isEmpty()
                    ? QStringLiteral("已是最新版本（%1）").arg(UpdateService::currentVersion())
                    : message);
            break;
        case State::Available:
            m_updateState->setText(message);
            break;
        case State::Downloading:
            m_updateState->setText(QStringLiteral("正在下载… 0%"));
            break;
        case State::Ready:
            m_updateState->setText(QStringLiteral("下载完成，正在安装并重启…"));
            break;
        case State::Failed:
            m_updateState->setText(message.isEmpty() ? QStringLiteral("检查失败") : message);
            break;
        }
    }

    refreshTheme();
}

void SettingsPage::handleCheckFinished(const UpdateInfo &info)
{
    m_info = info;

    if (!info.error.isEmpty() && !info.available) {
        applyState(State::Failed, info.error);
        return;
    }

    if (!info.available) {
        applyState(State::UpToDate);
        return;
    }

    QString message = QStringLiteral("发现新版本 %1").arg(info.version);
    const QString size = formatSize(info.downloadSize);
    if (!size.isEmpty())
        message += QStringLiteral("（%1）").arg(size);

    applyState(State::Available, message);

    if (!info.notes.isEmpty()) {
        m_updateNotes->setText(info.notes);
        m_updateNotes->setVisible(true);
    }

    if (QCoreApplication::arguments().contains(QStringLiteral("--auto-install"))) {
        QTimer::singleShot(400, this, [this]() {
            applyState(State::Downloading);
            m_updater->download(m_info);
        });
    }
}

void SettingsPage::installUpdate(const QString &filePath)
{
    QString source = filePath;

    const QString fileName = QFileInfo(source).fileName();
    const QString appPath = QCoreApplication::applicationFilePath();
    if (appPath.isEmpty()) {
        applyState(State::Failed, QStringLiteral("无法定位当前程序路径"));
        return;
    }

    // 安装包：静默安装后重启，交给安装器覆盖文件
    if (fileName.contains(QStringLiteral("setup"), Qt::CaseInsensitive)) {
        const QString scriptPath =
            QFileInfo(source).absolutePath() + QStringLiteral("/apply_update.bat");

        QFile script(scriptPath);
        if (!script.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            applyState(State::Failed, QStringLiteral("无法创建更新脚本"));
            return;
        }

        QTextStream stream(&script);
        stream.setEncoding(QStringConverter::Utf8);
        stream << "@echo off\r\n";
        stream << "timeout /t 2 /nobreak >nul\r\n";
        stream << "powershell -NoProfile -WindowStyle Hidden -Command \"Start-Process -FilePath '"
               << QDir::toNativeSeparators(source)
               << "' -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART' -Verb RunAs -Wait\"\r\n";
        stream << "start \"\" \"" << QDir::toNativeSeparators(appPath) << "\"\r\n";
        stream << "del \"%~f0\"\r\n";
        script.close();

        applyState(State::Ready);

        QProcess::startDetached(QStringLiteral("cmd.exe"),
                                {QStringLiteral("/c"), QDir::toNativeSeparators(scriptPath)});
        return;
    }

    // 压缩包先解压，再取里面的可执行文件
    if (source.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) {
        const QString unpackDir = QFileInfo(source).absolutePath() + QStringLiteral("/unpacked");
        QDir().mkpath(unpackDir);

        QProcess process;
        process.start(QStringLiteral("powershell.exe"),
                      {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"),
                       QStringLiteral("Bypass"), QStringLiteral("-Command"),
                       QStringLiteral("Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -Force")
                           .arg(source, unpackDir)});
        if (!process.waitForFinished(120000)) {
            applyState(State::Failed, QStringLiteral("解压更新包超时"));
            return;
        }

        const QStringList candidates =
            QDir(unpackDir).entryList({QStringLiteral("*.exe")}, QDir::Files);
        if (candidates.isEmpty()) {
            applyState(State::Failed, QStringLiteral("更新包里没有可执行文件"));
            return;
        }
        source = QDir(unpackDir).filePath(candidates.first());
    }

    const QString scriptPath = QFileInfo(source).absolutePath() + QStringLiteral("/apply_update.bat");
    const QString appName = QFileInfo(appPath).fileName();

    QFile script(scriptPath);
    if (!script.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        applyState(State::Failed, QStringLiteral("无法创建更新脚本"));
        return;
    }

    QTextStream stream(&script);
    stream.setEncoding(QStringConverter::Utf8);
    stream << "@echo off\r\n";
    stream << "timeout /t 2 /nobreak >nul\r\n";
    stream << ":waitloop\r\n";
    stream << "tasklist /FI \"IMAGENAME eq " << appName << "\" 2>nul | find /I \"" << appName
           << "\" >nul\r\n";
    stream << "if not errorlevel 1 (\r\n";
    stream << "  timeout /t 1 /nobreak >nul\r\n";
    stream << "  goto waitloop\r\n";
    stream << ")\r\n";
    stream << "copy /y \"" << QDir::toNativeSeparators(source) << "\" \""
           << QDir::toNativeSeparators(appPath) << "\" >nul\r\n";
    stream << "start \"\" \"" << QDir::toNativeSeparators(appPath) << "\"\r\n";
    stream << "del \"%~f0\"\r\n";
    script.close();

    applyState(State::Ready);

    QProcess::startDetached(QStringLiteral("cmd.exe"),
                            {QStringLiteral("/c"), QDir::toNativeSeparators(scriptPath)});

    if (QWidget *top = window())
        top->close();
}

} // namespace dsto
