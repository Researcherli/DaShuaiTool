#include "pages/device_upgrade_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/settings_store.h"
#include "ui/widgets/chevron_combo_box.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/status_pill.h"
#include "ui/widgets/thin_progress_bar.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSerialPortInfo>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTextCursor>
#include <QTextStream>
#include <QTime>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace dsto {
namespace {

constexpr int kRoleLibraryIndex = Qt::UserRole + 4;
constexpr int kRoleGroupHeader = Qt::UserRole + 10;
constexpr int kRoleGroupCount = Qt::UserRole + 11;
constexpr int kRoleGroupCurrent = Qt::UserRole + 12;
constexpr int kRoleGroupKey = Qt::UserRole + 13;

const QString kInvalidGroupKey = QStringLiteral("__invalid__");
const QString kUnknownGroupKey = QStringLiteral("__unknown__");

QString imageGroupKey(const FirmwareImage &image)
{
    if (!image.valid)
        return kInvalidGroupKey;
    const QString type = image.deviceType.trimmed();
    if (!type.isEmpty())
        return type.toUpper();
    const QString model = image.deviceModel.trimmed();
    if (!model.isEmpty())
        return model.toUpper();
    return kUnknownGroupKey;
}

QString deviceGroupKey(const upgrade::DeviceVersion &device)
{
    if (!device.valid)
        return QString();
    const QString type = device.deviceType.trimmed();
    if (!type.isEmpty())
        return type.toUpper();
    const QString model = device.deviceModel.trimmed();
    if (!model.isEmpty())
        return model.toUpper();
    return QString();
}

QString groupDisplayLabel(const QString &key)
{
    if (key == kInvalidGroupKey)
        return QStringLiteral("无法识别的固件");
    if (key == kUnknownGroupKey)
        return QStringLiteral("未知设备");
    return key;
}

QVector<int> versionParts(const QString &version)
{
    QVector<int> parts;
    int current = 0;
    bool hasDigits = false;
    for (const QChar ch : version) {
        if (ch.isDigit()) {
            current = current * 10 + ch.digitValue();
            hasDigits = true;
        } else if (hasDigits) {
            parts.append(current);
            current = 0;
            hasDigits = false;
        }
    }
    if (hasDigits)
        parts.append(current);
    return parts;
}

int compareVersions(const QString &a, const QString &b)
{
    if (a == b)
        return 0;
    const QVector<int> pa = versionParts(a);
    const QVector<int> pb = versionParts(b);
    const int n = qMax(pa.size(), pb.size());
    for (int i = 0; i < n; ++i) {
        const int va = i < pa.size() ? pa.at(i) : 0;
        const int vb = i < pb.size() ? pb.at(i) : 0;
        if (va != vb)
            return va < vb ? -1 : 1;
    }
    return QString::compare(a, b, Qt::CaseInsensitive);
}

/// 固件库条目：无表头卡片式列表，主行显示文件名，次行显示设备/版本/大小，右侧显示时间。
class FirmwareItemDelegate : public QStyledItemDelegate
{
public:
    explicit FirmwareItemDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        return {0, index.data(kRoleGroupHeader).toBool() ? 38 : 64};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const Palette &palette = Theme::instance().palette();
        const bool dark = palette.window.lightness() < 128;

        if (index.data(kRoleGroupHeader).toBool()) {
            const QString label = groupDisplayLabel(index.data(kRoleGroupKey).toString());
            const int count = index.data(kRoleGroupCount).toInt();
            const bool current = index.data(kRoleGroupCurrent).toBool();
            const QRectF rect(option.rect);

            const QFont labelFont = [&]() {
                QFont font = uiFont(11, QFont::DemiBold);
                font.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
                return font;
            }();
            const QFont smallFont = uiFont(10);
            const QFontMetrics smallMetrics(smallFont);
            const QString countText = QStringLiteral("%1 个固件").arg(count);
            const int countWidth = smallMetrics.horizontalAdvance(countText);
            const QRectF countRect(rect.right() - 14 - countWidth, rect.top() + 4,
                                   countWidth, rect.height() - 4);
            const qreal rightReserve = 14 + countWidth + (current ? 78 : 10);
            const qreal labelWidth = qMax<qreal>(20, rect.width() - 14 - rightReserve);

            painter->setFont(labelFont);
            painter->setPen(palette.textMuted);
            painter->drawText(QRectF(rect.left() + 14, rect.top() + 4, labelWidth, rect.height() - 4),
                              Qt::AlignVCenter | Qt::AlignLeft,
                              QFontMetrics(labelFont).elidedText(label, Qt::ElideRight,
                                                                 int(labelWidth)));

            painter->setFont(smallFont);
            painter->setPen(palette.textFaint);
            painter->drawText(countRect, Qt::AlignVCenter | Qt::AlignRight, countText);

            if (current) {
                const QString tag = QStringLiteral("当前设备");
                const int tagWidth = smallMetrics.horizontalAdvance(tag) + 14;
                const QRectF chip(rect.right() - 14 - countWidth - 10 - tagWidth,
                                  rect.center().y() - 9, tagWidth, 18);
                painter->setPen(Qt::NoPen);
                painter->setBrush(Theme::withAlpha(palette.accent, dark ? 0.18 : 0.11));
                painter->drawRoundedRect(chip, 9, 9);
                painter->setPen(palette.accent);
                painter->drawText(chip, Qt::AlignCenter, tag);
            }
            painter->restore();
            return;
        }

        const bool selected = option.state & QStyle::State_Selected;
        const bool hover = option.state & QStyle::State_MouseOver;

        const QRectF card = QRectF(option.rect).adjusted(2.0, 2.0, -2.0, -2.0);
        QColor fill;
        QColor edge;
        if (selected) {
            fill = Theme::withAlpha(palette.accent, dark ? 0.15 : 0.085);
            edge = Theme::withAlpha(palette.accent, dark ? 0.50 : 0.40);
        } else if (hover) {
            fill = dark ? Theme::withAlpha(QColor(255, 255, 255), 0.055)
                        : QColor(255, 255, 255, 225);
            edge = dark ? palette.borderStrong : palette.border;
        } else {
            fill = dark ? Theme::withAlpha(QColor(255, 255, 255), 0.028)
                        : QColor(255, 255, 255, 190);
            edge = dark ? Theme::withAlpha(palette.border, 0.80) : palette.border;
        }

        painter->setPen(QPen(edge, 1.0));
        painter->setBrush(fill);
        painter->drawRoundedRect(card, 11.0, 11.0);

        if (selected) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(palette.accent);
            painter->drawRoundedRect(QRectF(card.left() + 5.0, card.center().y() - 10.0, 2.6, 20.0),
                                     1.3, 1.3);
        }

        const bool invalid = index.data(Qt::UserRole + 1).toBool();
        const QColor iconColor = invalid ? palette.danger : palette.accent;
        const QRectF iconBox(card.left() + 15.0, card.center().y() - 17.0, 34.0, 34.0);
        painter->setPen(QPen(Theme::withAlpha(iconColor, dark ? 0.26 : 0.20), 1.0));
        painter->setBrush(Theme::withAlpha(iconColor, dark ? 0.16 : 0.11));
        painter->drawRoundedRect(iconBox, 9.0, 9.0);
        const QPixmap iconPix = icons::pixmap(
            invalid ? QStringLiteral("close") : QStringLiteral("box"), iconColor, 17);
        if (!iconPix.isNull()) {
            const QSize logical = iconPix.deviceIndependentSize().toSize();
            painter->drawPixmap(QPoint(int(iconBox.center().x() - logical.width() / 2.0),
                                       int(iconBox.center().y() - logical.height() / 2.0)),
                                iconPix);
        }

        const QString title = index.data(Qt::UserRole).toString();
        const QString subtitle = index.data(Qt::UserRole + 2).toString();
        const QString time = index.data(Qt::UserRole + 3).toString();

        const QFont timeFont = uiFont(10);
        const QFontMetrics timeMetrics(timeFont);
        const int timeWidth = timeMetrics.horizontalAdvance(time);
        const QRectF timeRect(card.right() - 12.0 - timeWidth - 4.0, card.top() + 10.0,
                              timeWidth + 4.0, 16.0);
        painter->setFont(timeFont);
        painter->setPen(invalid ? Theme::withAlpha(palette.danger, 0.75) : palette.textFaint);
        painter->drawText(timeRect, Qt::AlignVCenter | Qt::AlignRight, time);

        const qreal textLeft = iconBox.right() + 12.0;
        // 第一行文件名避让右上角时间；第二行副标题独占整行宽度，不再扣减时间宽度。
        const qreal titleWidth = qMax<qreal>(20.0, timeRect.left() - 10.0 - textLeft);
        const qreal subWidth = qMax<qreal>(20.0, card.right() - 14.0 - textLeft);
        const QFont titleFont = uiFont(13, QFont::DemiBold);
        const QFont subtitleFont = uiFont(11);
        const QFontMetrics titleMetrics(titleFont);
        const QFontMetrics subtitleMetrics(subtitleFont);

        painter->setFont(titleFont);
        painter->setPen(invalid ? palette.danger : palette.text);
        painter->drawText(QRectF(textLeft, card.top() + 10.0, titleWidth, 18.0),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          titleMetrics.elidedText(title, Qt::ElideMiddle, int(titleWidth)));

        painter->setFont(subtitleFont);
        painter->setPen(invalid ? Theme::blend(palette.danger, palette.textMuted, 0.35)
                                : Theme::blend(palette.textMuted, palette.text, 0.15));
        painter->drawText(QRectF(textLeft, card.top() + 31.0, subWidth, 17.0),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          subtitleMetrics.elidedText(subtitle, Qt::ElideRight, int(subWidth)));

        painter->restore();
    }
};

bool isJcidDevice(const QSerialPortInfo &info)
{
    return info.serialNumber().startsWith(QStringLiteral("JCID_"), Qt::CaseInsensitive)
           || info.description().contains(QStringLiteral("JCID"), Qt::CaseInsensitive)
           || info.manufacturer().contains(QStringLiteral("JCID"), Qt::CaseInsensitive);
}

int comPortNumber(const QString &name)
{
    if (!name.startsWith(QStringLiteral("COM"), Qt::CaseInsensitive))
        return 100000;
    bool ok = false;
    const int number = name.mid(3).toInt(&ok);
    return ok ? number : 100000;
}

} // namespace

DeviceUpgradePage::DeviceUpgradePage(QWidget *parent)
    : QWidget(parent)
    , m_controller(new DeviceUpgradeController(this))
{
    setProperty("dsto_noFade", true);
    build();

    {
        const QSignalBlocker baudBlock(m_baudCombo);
        const QSignalBlocker showAllBlock(m_showAllPortsCheck);
        const QSignalBlocker hexBlock(m_hexCheck);
        const QSignalBlocker scrollBlock(m_autoScrollCheck);

        const int baud = SettingsStore::instance().integer(QStringLiteral("upgrade/baud"), 115200);
        const int baudIndex = m_baudCombo->findData(baud);
        if (baudIndex >= 0)
            m_baudCombo->setCurrentIndex(baudIndex);
        m_showAllPortsCheck->setChecked(
            SettingsStore::instance().boolean(QStringLiteral("upgrade/showAllPorts"), false));
        m_hexCheck->setChecked(
            SettingsStore::instance().boolean(QStringLiteral("upgrade/hexLog"), false));
        m_autoScrollCheck->setChecked(
            SettingsStore::instance().boolean(QStringLiteral("upgrade/autoScroll"), true));
    }

    connect(&Theme::instance(), &Theme::changed, this, &DeviceUpgradePage::refreshTheme);
    connect(m_controller, &DeviceUpgradeController::openedChanged, this,
            &DeviceUpgradePage::onOpenedChanged);
    connect(m_controller, &DeviceUpgradeController::deviceChanged, this,
            &DeviceUpgradePage::onDeviceChanged);
    connect(m_controller, &DeviceUpgradeController::phaseChanged, this,
            &DeviceUpgradePage::onPhaseChanged);
    connect(m_controller, &DeviceUpgradeController::upgradingChanged, this,
            &DeviceUpgradePage::onUpgradingChanged);
    connect(m_controller, &DeviceUpgradeController::progressChanged, this,
            &DeviceUpgradePage::onProgressChanged);
    connect(m_controller, &DeviceUpgradeController::logMessage, this,
            &DeviceUpgradePage::onLogMessage);
    connect(m_controller, &DeviceUpgradeController::traffic, this,
            &DeviceUpgradePage::onTraffic);
    connect(m_controller, &DeviceUpgradeController::upgradeFinished, this,
            &DeviceUpgradePage::onUpgradeFinished);

    scanLibrary();
    refreshTheme();
    refreshSerialPorts();
    updateDeviceWidgets();
    updateTargetFirmwareWidgets();
    updateProgressWidgets(0, 0, 0, 0);
    setTaskStatus(TaskStatus::Idle, QStringLiteral("就绪：连接设备并选择固件包"));
    applyUiState();
}

DeviceUpgradePage::~DeviceUpgradePage() = default;

void DeviceUpgradePage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(metrics.pagePadding, 14, metrics.pagePadding, 20);
    root->setSpacing(12);

    root->addWidget(buildConnectionCard(this));

    auto *body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(14);

    QWidget *left = buildFirmwarePanel(this);
    left->setMinimumWidth(450);
    left->setMaximumWidth(720);
    body->addWidget(left, 1);

    auto *rightColumn = new QVBoxLayout;
    rightColumn->setContentsMargins(0, 0, 0, 0);
    rightColumn->setSpacing(12);
    rightColumn->addWidget(buildTaskPanel(this), 0);
    rightColumn->addWidget(buildLogCard(this), 1);
    body->addLayout(rightColumn, 2);

    root->addLayout(body, 1);
}

QLabel *DeviceUpgradePage::makeLabel(const QString &text, int pixelSize, QFont::Weight weight,
                                     Role role, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setFont(uiFont(pixelSize, weight));
    m_labels.append(LabelRef{label, role});
    return label;
}

QWidget *DeviceUpgradePage::buildConnectionCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(20, 14, 20, 14));
    card->setSpacing(0);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);

    m_deviceBadge = new QLabel(card);
    m_deviceBadge->setFixedSize(42, 42);
    m_deviceBadge->setAlignment(Qt::AlignCenter);
    row->addWidget(m_deviceBadge, 0, Qt::AlignVCenter);

    auto *titleBox = new QWidget(card);
    titleBox->setAttribute(Qt::WA_TranslucentBackground, true);
    auto *titleColumn = new QVBoxLayout(titleBox);
    titleColumn->setContentsMargins(0, 0, 0, 0);
    titleColumn->setSpacing(4);
    m_titleLabel = makeLabel(QStringLiteral("设备固件升级"), 15, QFont::Bold, Role::Text, card);
    titleColumn->addWidget(m_titleLabel);
    m_topStatusLabel = new StatusPill(card);
    m_topStatusLabel->setText(QStringLiteral("未连接"));
    m_topStatusLabel->setColor(Theme::instance().palette().textMuted);
    titleColumn->addWidget(m_topStatusLabel, 0, Qt::AlignLeft);
    row->addWidget(titleBox, 0, Qt::AlignVCenter);

    row->addSpacing(4);
    m_topDivider = new QFrame(card);
    m_topDivider->setObjectName(QStringLiteral("upgradeDivider"));
    m_topDivider->setFixedSize(1, 34);
    row->addWidget(m_topDivider, 0, Qt::AlignVCenter);
    row->addSpacing(2);

    row->addWidget(makeLabel(QStringLiteral("串口"), 11, QFont::Normal, Role::Muted, card), 0,
                   Qt::AlignVCenter);

    m_portCombo = new ChevronComboBox(card);
    m_portCombo->setMinimumWidth(180);
    m_portCombo->setFixedHeight(34);
    m_portCombo->setMinimumContentsLength(16);
    m_portCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_portCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_portCombo->setToolTip(QStringLiteral("选择 JCID 设备串口，默认只显示 JCID_ 设备"));
    row->addWidget(m_portCombo, 1, Qt::AlignVCenter);

    m_refreshButton = new PillButton(QStringLiteral("刷新"), QStringLiteral("refresh"), card);
    m_refreshButton->setVariant(PillButton::Variant::Outline);
    m_refreshButton->setPill(false);
    m_refreshButton->setTextPixelSize(11);
    m_refreshButton->setIconSize(13);
    m_refreshButton->setFixedHeight(34);
    m_refreshButton->setMinimumWidth(70);
    connect(m_refreshButton, &QAbstractButton::clicked, this, &DeviceUpgradePage::refreshSerialPorts);
    row->addWidget(m_refreshButton, 0, Qt::AlignVCenter);

    row->addWidget(makeLabel(QStringLiteral("波特率"), 11, QFont::Normal, Role::Muted, card), 0,
                   Qt::AlignVCenter);
    m_baudCombo = new ChevronComboBox(card);
    m_baudCombo->setFixedHeight(34);
    m_baudCombo->setMinimumWidth(96);
    for (int baud : {9600, 115200, 230400, 460800, 921600})
        m_baudCombo->addItem(QString::number(baud), baud);
    connect(m_baudCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { onBaudChanged(); });
    row->addWidget(m_baudCombo, 0, Qt::AlignVCenter);

    m_showAllPortsCheck = new QCheckBox(QStringLiteral("显示全部端口"), card);
    connect(m_showAllPortsCheck, &QCheckBox::toggled, this,
            &DeviceUpgradePage::toggleShowAllPorts);
    row->addWidget(m_showAllPortsCheck, 0, Qt::AlignVCenter);

    m_connectButton = new PillButton(QStringLiteral("连接设备"), QStringLiteral("plug"), card);
    m_connectButton->setVariant(PillButton::Variant::Primary);
    m_connectButton->setTextPixelSize(12);
    m_connectButton->setIconSize(15);
    m_connectButton->setFixedHeight(36);
    m_connectButton->setMinimumWidth(116);
    connect(m_connectButton, &QAbstractButton::clicked, this, &DeviceUpgradePage::onConnectClicked);
    row->addWidget(m_connectButton, 0, Qt::AlignVCenter);

    card->body()->addLayout(row);
    return card;
}

QWidget *DeviceUpgradePage::buildFirmwarePanel(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(16, 14, 16, 16));
    card->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("选择固件"), 15, QFont::Bold, Role::Text, card));
    m_libraryHintLabel = makeLabel(QStringLiteral("0 个固件包"), 10, QFont::DemiBold, Role::Faint,
                                   card);
    m_libraryHintLabel->setObjectName(QStringLiteral("upgradeHintChip"));
    m_libraryHintLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    header->addWidget(m_libraryHintLabel);
    header->addStretch(1);

    m_openDirButton = new PillButton(QString(), QStringLiteral("folder"), card);
    m_openDirButton->setVariant(PillButton::Variant::Ghost);
    m_openDirButton->setPill(false);
    m_openDirButton->setFixedHeight(30);
    m_openDirButton->setFixedWidth(34);
    m_openDirButton->setToolTip(QStringLiteral("打开固件库目录"));
    connect(m_openDirButton, &QAbstractButton::clicked, this,
            &DeviceUpgradePage::openLibraryDirectory);
    header->addWidget(m_openDirButton);
    card->body()->addLayout(header);

    auto *filterRow = new QHBoxLayout;
    filterRow->setContentsMargins(0, 0, 0, 0);
    filterRow->setSpacing(8);
    filterRow->addWidget(makeLabel(QStringLiteral("设备筛选"), 11, QFont::Normal, Role::Muted, card));
    m_deviceFilterCombo = new ChevronComboBox(card);
    m_deviceFilterCombo->setFixedHeight(30);
    m_deviceFilterCombo->setFont(uiFont(11));
    m_deviceFilterCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_deviceFilterCombo->setMinimumContentsLength(10);
    m_deviceFilterCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_deviceFilterCombo->setToolTip(QStringLiteral("按设备型号筛选固件库；组内按版本从高到低排序"));
    connect(m_deviceFilterCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (!m_deviceFilterCombo)
                    return;
                m_deviceFilterKey = m_deviceFilterCombo->itemData(index).toString();
                populateFirmwareList();
            });
    filterRow->addWidget(m_deviceFilterCombo, 1);
    card->body()->addLayout(filterRow);

    auto *panel = new QFrame(card);
    panel->setObjectName(QStringLiteral("firmwarePanel"));
    auto *panelLayout = new QVBoxLayout(panel);
    panelLayout->setContentsMargins(4, 4, 4, 4);
    panelLayout->setSpacing(0);

    m_libraryStack = new QStackedWidget(panel);
    m_firmwareList = new QListWidget(m_libraryStack);
    m_firmwareList->setObjectName(QStringLiteral("firmwareList"));
    m_firmwareList->setFrameShape(QFrame::NoFrame);
    m_firmwareList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_firmwareList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_firmwareList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_firmwareList->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_firmwareList->setUniformItemSizes(false);
    m_firmwareList->setMouseTracking(true);
    m_firmwareList->viewport()->setMouseTracking(true);
    m_firmwareList->setItemDelegate(new FirmwareItemDelegate(m_firmwareList));
    connect(m_firmwareList, &QListWidget::itemSelectionChanged, this,
            &DeviceUpgradePage::updateSelectedEntry);

    m_libraryStack->addWidget(m_firmwareList);
    m_libraryStack->addWidget(buildEmptyLibraryState(m_libraryStack));
    panelLayout->addWidget(m_libraryStack);
    card->body()->addWidget(panel, 1);

    auto *targetPanel = new QFrame(card);
    targetPanel->setObjectName(QStringLiteral("upgradeTargetPanel"));
    auto *targetLayout = new QHBoxLayout(targetPanel);
    targetLayout->setContentsMargins(12, 10, 12, 10);
    targetLayout->setSpacing(10);

    m_fwIconBadge = new QLabel(targetPanel);
    m_fwIconBadge->setFixedSize(36, 36);
    m_fwIconBadge->setAlignment(Qt::AlignCenter);
    targetLayout->addWidget(m_fwIconBadge, 0, Qt::AlignTop);

    auto *textBox = new QWidget(targetPanel);
    textBox->setAttribute(Qt::WA_TranslucentBackground, true);
    auto *textColumn = new QVBoxLayout(textBox);
    textColumn->setContentsMargins(0, 0, 0, 0);
    textColumn->setSpacing(4);
    m_fwNameLabel = makeLabel(QStringLiteral("未选择固件包"), 13, QFont::DemiBold, Role::Text,
                              textBox);
    m_fwNameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_fwNameLabel->setWordWrap(true);
    textColumn->addWidget(m_fwNameLabel);
    m_fwInfoLabel = makeLabel(QStringLiteral("请从左侧列表选择或添加固件包"), 11, QFont::Normal,
                              Role::Muted, textBox);
    m_fwInfoLabel->setWordWrap(true);
    textColumn->addWidget(m_fwInfoLabel);
    m_fwExtraLabel = makeLabel(QString(), 11, QFont::Normal, Role::Faint, textBox);
    m_fwExtraLabel->setWordWrap(true);
    m_fwExtraLabel->setVisible(false);
    textColumn->addWidget(m_fwExtraLabel);
    m_fwMetaLabel = makeLabel(QStringLiteral("选中固件后显示 Payload / V3F+V5F 范围与 CRC16"),
                              11, QFont::Normal, Role::Muted, textBox);
    m_fwMetaLabel->setWordWrap(true);
    textColumn->addWidget(m_fwMetaLabel);
    m_fwErrorLabel = makeLabel(QString(), 11, QFont::Normal, Role::Danger, textBox);
    m_fwErrorLabel->setWordWrap(true);
    m_fwErrorLabel->setVisible(false);
    textColumn->addWidget(m_fwErrorLabel);
    targetLayout->addWidget(textBox, 1);
    card->body()->addWidget(targetPanel);

    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(0, 0, 0, 0);
    footer->setSpacing(8);
    m_addButton = new PillButton(QStringLiteral("添加固件"), QStringLiteral("plus"), card);
    m_addButton->setVariant(PillButton::Variant::Soft);
    m_addButton->setPill(false);
    m_addButton->setTextPixelSize(11);
    m_addButton->setIconSize(13);
    m_addButton->setFixedHeight(32);
    connect(m_addButton, &QAbstractButton::clicked, this, &DeviceUpgradePage::addFirmwareFiles);
    footer->addWidget(m_addButton);

    m_removeButton = new PillButton(QStringLiteral("移除"), QString(), card);
    m_removeButton->setVariant(PillButton::Variant::Ghost);
    m_removeButton->setPill(false);
    m_removeButton->setTextPixelSize(11);
    m_removeButton->setFixedHeight(32);
    connect(m_removeButton, &QAbstractButton::clicked, this,
            &DeviceUpgradePage::removeSelectedFirmware);
    footer->addWidget(m_removeButton);
    footer->addStretch(1);
    footer->addWidget(makeLabel(QStringLiteral("按设备分组 · 版本优先"), 10, QFont::Normal,
                                Role::Faint, card));
    card->body()->addLayout(footer);

    return card;
}

QWidget *DeviceUpgradePage::buildEmptyLibraryState(QWidget *parent)
{
    auto *empty = new QWidget(parent);
    empty->setAttribute(Qt::WA_TranslucentBackground, true);

    auto *layout = new QVBoxLayout(empty);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(6);
    layout->setAlignment(Qt::AlignCenter);

    m_libraryEmptyIcon = new QLabel(empty);
    m_libraryEmptyIcon->setFixedSize(44, 44);
    m_libraryEmptyIcon->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_libraryEmptyIcon, 0, Qt::AlignHCenter);
    layout->addSpacing(4);

    QLabel *title = makeLabel(QStringLiteral("暂无固件包"), 13, QFont::DemiBold, Role::Text, empty);
    title->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);

    QLabel *hint = makeLabel(QStringLiteral("点击“添加固件”导入 .bin 固件包"), 11, QFont::Normal,
                             Role::Muted, empty);
    hint->setAlignment(Qt::AlignCenter);
    layout->addWidget(hint);

    return empty;
}

QWidget *DeviceUpgradePage::buildTaskPanel(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(20, 14, 20, 14));
    card->setSpacing(10);

    card->body()->addWidget(makeLabel(QStringLiteral("设备与升级"), 15, QFont::Bold, Role::Text, card));

    auto *deviceRow = new QHBoxLayout;
    deviceRow->setContentsMargins(0, 0, 0, 0);
    deviceRow->setSpacing(12);
    auto addInfoTile = [this, card, deviceRow](const QString &title, QLabel **valueLabel) {
        auto *tile = new QFrame(card);
        tile->setObjectName(QStringLiteral("upgradeStatTile"));
        auto *tileLayout = new QVBoxLayout(tile);
        tileLayout->setContentsMargins(14, 10, 14, 10);
        tileLayout->setSpacing(3);
        tileLayout->addWidget(makeLabel(title, 10, QFont::Normal, Role::Faint, tile));
        QLabel *value = makeLabel(QStringLiteral("--"), 13, QFont::DemiBold, Role::Text, tile);
        value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        tileLayout->addWidget(value);
        *valueLabel = value;
        deviceRow->addWidget(tile, 1);
    };
    addInfoTile(QStringLiteral("设备身份"), &m_identityValue);
    addInfoTile(QStringLiteral("设备型号"), &m_modelValue);
    addInfoTile(QStringLiteral("设备版本"), &m_versionValue);
    card->body()->addLayout(deviceRow);

    m_matchHintLabel = makeLabel(QStringLiteral("连接设备后自动校验固件型号与版本匹配"),
                                 11, QFont::DemiBold, Role::Muted, card);
    m_matchHintLabel->setWordWrap(true);
    card->body()->addWidget(m_matchHintLabel);

    auto *progressBox = new QWidget(card);
    progressBox->setAttribute(Qt::WA_TranslucentBackground, true);
    auto *progressLayout = new QVBoxLayout(progressBox);
    progressLayout->setContentsMargins(0, 0, 0, 0);
    progressLayout->setSpacing(8);

    auto *progressTop = new QHBoxLayout;
    progressTop->setContentsMargins(0, 0, 0, 0);
    progressTop->setSpacing(8);
    m_progressLabel = makeLabel(QStringLiteral("0%"), 30, QFont::Bold, Role::Text, progressBox);
    progressTop->addWidget(m_progressLabel, 0, Qt::AlignBottom);
    m_progressDetailLabel = makeLabel(QStringLiteral("0 / 0 B · 0 / 0 块"), 11, QFont::Normal,
                                      Role::Faint, progressBox);
    progressTop->addWidget(m_progressDetailLabel, 0, Qt::AlignBottom);
    progressTop->addStretch(1);
    progressLayout->addLayout(progressTop);

    m_progressBar = new ThinProgressBar(progressBox);
    m_progressBar->setBarHeight(10);
    m_progressBar->setValue(0.0);
    progressLayout->addWidget(m_progressBar);

    m_taskStatusLabel = makeLabel(QStringLiteral("就绪：连接设备并选择固件包"), 12, QFont::Normal,
                                  Role::Muted, progressBox);
    m_taskStatusLabel->setWordWrap(true);
    progressLayout->addWidget(m_taskStatusLabel);
    card->body()->addWidget(progressBox);

    card->body()->addStretch(1);

    auto *buttonRow = new QHBoxLayout;
    buttonRow->setContentsMargins(0, 0, 0, 0);
    buttonRow->setSpacing(10);
    buttonRow->addWidget(makeLabel(QStringLiteral("升级期间请保持设备连接"), 10, QFont::Normal,
                                   Role::Faint, card),
                         0, Qt::AlignVCenter);
    buttonRow->addStretch(1);

    m_cancelButton = new PillButton(QStringLiteral("取消升级"), QStringLiteral("stop"), card);
    m_cancelButton->setVariant(PillButton::Variant::Outline);
    m_cancelButton->setTextPixelSize(12);
    m_cancelButton->setIconSize(14);
    m_cancelButton->setFixedHeight(40);
    m_cancelButton->setMinimumWidth(112);
    connect(m_cancelButton, &QAbstractButton::clicked, this,
            &DeviceUpgradePage::onCancelUpgradeClicked);
    buttonRow->addWidget(m_cancelButton);

    m_startButton = new PillButton(QStringLiteral("开始升级"), QStringLiteral("rocket"), card);
    m_startButton->setVariant(PillButton::Variant::Primary);
    m_startButton->setTextPixelSize(12);
    m_startButton->setIconSize(15);
    m_startButton->setFixedHeight(40);
    m_startButton->setMinimumWidth(160);
    connect(m_startButton, &QAbstractButton::clicked, this,
            &DeviceUpgradePage::onStartUpgradeClicked);
    buttonRow->addWidget(m_startButton);
    card->body()->addLayout(buttonRow);

    return card;
}

QWidget *DeviceUpgradePage::buildLogCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(20, 12, 20, 14));
    card->setSpacing(10);

    auto smallButton = [card](const QString &text, const QString &icon) {
        auto *button = new PillButton(text, icon, card);
        button->setVariant(PillButton::Variant::Ghost);
        button->setPill(false);
        button->setTextPixelSize(11);
        button->setIconSize(14);
        button->setFixedHeight(30);
        return button;
    };

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("通信日志"), 15, QFont::Bold, Role::Text, card));
    header->addStretch(1);

    m_hexCheck = new QCheckBox(QStringLiteral("HEX"), card);
    m_hexCheck->setToolTip(QStringLiteral("以十六进制显示收发字节（大块仅显示前 48 字节）"));
    connect(m_hexCheck, &QCheckBox::toggled, this, [](bool checked) {
        SettingsStore::instance().setBool(QStringLiteral("upgrade/hexLog"), checked);
    });
    header->addWidget(m_hexCheck);

    m_autoScrollCheck = new QCheckBox(QStringLiteral("自动滚动"), card);
    connect(m_autoScrollCheck, &QCheckBox::toggled, this, [](bool checked) {
        SettingsStore::instance().setBool(QStringLiteral("upgrade/autoScroll"), checked);
    });
    header->addWidget(m_autoScrollCheck);

    m_copyLogButton = smallButton(QStringLiteral("复制"), QStringLiteral("copy"));
    connect(m_copyLogButton, &QAbstractButton::clicked, this, &DeviceUpgradePage::copyLog);
    header->addWidget(m_copyLogButton);

    m_clearLogButton = smallButton(QStringLiteral("清空"), QString());
    connect(m_clearLogButton, &QAbstractButton::clicked, this, &DeviceUpgradePage::clearLog);
    header->addWidget(m_clearLogButton);

    m_exportLogButton = smallButton(QStringLiteral("导出"), QStringLiteral("download"));
    connect(m_exportLogButton, &QAbstractButton::clicked, this, &DeviceUpgradePage::exportLog);
    header->addWidget(m_exportLogButton);
    card->body()->addLayout(header);

    m_logView = new QPlainTextEdit(card);
    m_logView->setObjectName(QStringLiteral("upgradeLog"));
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(4000);
    m_logView->setFont(uiFont(12));
    m_logView->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_logView->setPlaceholderText(QStringLiteral("连接设备并开始升级后，这里显示协议交互与升级日志"));
    card->body()->addWidget(m_logView, 1);

    return card;
}

void DeviceUpgradePage::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();

    const QString sunken = palette.surfaceSunken.name(QColor::HexArgb);
    const QString border = palette.border.name(QColor::HexArgb);
    const QString borderStrong = palette.borderStrong.name(QColor::HexArgb);
    const QString text = palette.text.name(QColor::HexRgb);
    const QString muted = Theme::blend(palette.textMuted, palette.text, 0.22).name(QColor::HexRgb);
    const QString faint = palette.textMuted.name(QColor::HexRgb);
    const QString accent = palette.accent.name(QColor::HexRgb);
    const QString onAccent = palette.onAccent.name(QColor::HexRgb);
    const QString accentSoft = palette.accentSoft.name(QColor::HexArgb);
    const QString windowAlt = palette.windowAlt.name(QColor::HexRgb);
    const QString disabled =
        Theme::blend(palette.textMuted, palette.surfaceSunken, 0.35).name(QColor::HexRgb);

    QString qss = QStringLiteral(
        "QComboBox { background-color: @SUNKEN@; border: 1px solid @BORDER@; border-radius: 9px;"
        " padding: 4px 10px; color: @TEXT@; }"
        "QComboBox:hover { border-color: @BORDER_STRONG@; }"
        "QComboBox:focus { border-color: @ACCENT@; }"
        "QComboBox:disabled { color: @DISABLED@; }"
        "QComboBox::drop-down { border: none; width: 22px; }"
        "QComboBox QAbstractItemView { background-color: @WINDOW_ALT@; border: 1px solid @BORDER@;"
        " outline: none; padding: 4px; color: @TEXT@; }"
        "QComboBox QAbstractItemView::item { padding: 6px 10px; border-radius: 6px; color: @TEXT@; }"
        "QComboBox QAbstractItemView::item:selected { background-color: @ACCENT_SOFT@;"
        " color: @TEXT@; }"
        "QCheckBox { color: @TEXT@; spacing: 6px; }"
        "QCheckBox:disabled { color: @DISABLED@; }"
        "QStackedWidget { background: transparent; border: none; }"
        "QPlainTextEdit#upgradeLog { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 12px; padding: 10px; color: @TEXT@; selection-background-color: @ACCENT@;"
        " selection-color: @ON_ACCENT@; }"
        "QFrame#firmwarePanel { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 14px; }"
        "QFrame#upgradeStatTile { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 12px; }"
        "QFrame#upgradeDetailHero { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 14px; }"
        "QFrame#upgradeDetailBlock { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 14px; }"
        "QFrame#upgradeTargetPanel { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 14px; }"
        "QFrame#upgradeDivider { background-color: @BORDER@; border: none; }"
        "QFrame#upgradeHairline { background-color: @BORDER@; border: none; }"
        "QLabel#upgradeGuideBadge { background-color: @ACCENT_SOFT@; border-radius: 12px;"
        " color: @ACCENT@; }"
        "QListWidget#firmwareList { background: transparent; border: none; outline: none; }"
        "QListWidget#firmwareList::item { background: transparent; border: none; padding: 0px; }"
        "QListWidget#firmwareList::item:selected { background: transparent; }"
        "QLabel#upgradeHintChip { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 9px; padding: 2px 8px; color: @FAINT@; }");
    qss.replace(QStringLiteral("@SUNKEN@"), sunken);
    qss.replace(QStringLiteral("@BORDER_STRONG@"), borderStrong);
    qss.replace(QStringLiteral("@BORDER@"), border);
    qss.replace(QStringLiteral("@TEXT@"), text);
    qss.replace(QStringLiteral("@MUTED@"), muted);
    qss.replace(QStringLiteral("@FAINT@"), faint);
    qss.replace(QStringLiteral("@ACCENT_SOFT@"), accentSoft);
    qss.replace(QStringLiteral("@ACCENT@"), accent);
    qss.replace(QStringLiteral("@ON_ACCENT@"), onAccent);
    qss.replace(QStringLiteral("@WINDOW_ALT@"), windowAlt);
    qss.replace(QStringLiteral("@DISABLED@"), disabled);
    setStyleSheet(qss);

    for (const LabelRef &entry : std::as_const(m_labels)) {
        QColor color;
        switch (entry.role) {
        case Role::Text:
            color = palette.text;
            break;
        case Role::Muted:
            color = Theme::blend(palette.textMuted, palette.text, 0.22);
            break;
        case Role::Faint:
            color = palette.textMuted;
            break;
        case Role::Accent:
            color = palette.accent;
            break;
        case Role::Success:
            color = palette.success;
            break;
        case Role::Warning:
            color = palette.warning;
            break;
        case Role::Danger:
            color = palette.danger;
            break;
        }
        QPalette labelPalette = entry.label->palette();
        labelPalette.setColor(QPalette::WindowText, color);
        entry.label->setPalette(labelPalette);
    }

    if (m_deviceBadge) {
        m_deviceBadge->setPixmap(icons::pixmap(QStringLiteral("rocket"), palette.accent, 21));
        m_deviceBadge->setStyleSheet(
            QStringLiteral("QLabel { background-color: %1; border: 1px solid %2;"
                           " border-radius: 12px; }")
                .arg(accentSoft,
                     Theme::withAlpha(palette.accent, 0.24).name(QColor::HexArgb)));
    }

    if (m_libraryEmptyIcon) {
        m_libraryEmptyIcon->setPixmap(icons::pixmap(QStringLiteral("box"), palette.accent, 22));
        m_libraryEmptyIcon->setStyleSheet(
            QStringLiteral("QLabel { background-color: %1; border-radius: 22px; }")
                .arg(accentSoft));
    }

    if (m_logView) {
        QPalette editPalette = m_logView->palette();
        editPalette.setColor(QPalette::PlaceholderText,
                             Theme::blend(palette.textMuted, palette.text, 0.18));
        m_logView->setPalette(editPalette);
    }

    if (m_firmwareList)
        m_firmwareList->viewport()->update();

    updateTargetFirmwareWidgets();
    updateTaskStatusVisuals();
    updateTopStatus();
}

void DeviceUpgradePage::applyUiState()
{
    const bool portOpen = m_controller->isOpen();
    const bool busy = m_controller->isUpgrading();
    const bool hasPort = m_portCombo && m_portCombo->count() > 0
                         && !m_portCombo->currentData().toString().isEmpty();

    if (m_portCombo)
        m_portCombo->setEnabled(!busy && !portOpen && hasPort);
    if (m_baudCombo)
        m_baudCombo->setEnabled(!busy && !portOpen);
    if (m_showAllPortsCheck)
        m_showAllPortsCheck->setEnabled(!busy && !portOpen);
    if (m_refreshButton)
        m_refreshButton->setEnabled(!busy && !portOpen);

    if (m_connectButton) {
        m_connectButton->setEnabled(!busy);
        if (busy) {
            m_connectButton->setText(QStringLiteral("升级中…"));
            m_connectButton->setIconName(QStringLiteral("rocket"));
            m_connectButton->setVariant(PillButton::Variant::Danger);
        } else if (portOpen) {
            m_connectButton->setText(QStringLiteral("断开设备"));
            m_connectButton->setIconName(QStringLiteral("close"));
            m_connectButton->setVariant(PillButton::Variant::Outline);
        } else {
            m_connectButton->setText(QStringLiteral("连接设备"));
            m_connectButton->setIconName(QStringLiteral("plug"));
            m_connectButton->setVariant(PillButton::Variant::Primary);
        }
    }

    if (m_firmwareList)
        m_firmwareList->setEnabled(!busy);
    if (m_deviceFilterCombo)
        m_deviceFilterCombo->setEnabled(!busy && !m_library.isEmpty());
    if (m_addButton)
        m_addButton->setEnabled(!busy);
    if (m_openDirButton)
        m_openDirButton->setEnabled(!busy);
    if (m_removeButton)
        m_removeButton->setEnabled(!busy && m_selectedRow >= 0 && m_selectedRow < m_library.size());

    if (m_startButton) {
        const bool ready = !busy && portOpen && m_selectedValid;
        m_startButton->setEnabled(ready);
        m_startButton->setText(busy ? QStringLiteral("升级中…") : QStringLiteral("开始升级"));
        if (busy)
            m_startButton->setToolTip(QStringLiteral("正在升级，请稍候"));
        else if (!portOpen)
            m_startButton->setToolTip(QStringLiteral("请先点击顶部“连接设备”"));
        else if (!m_selectedValid)
            m_startButton->setToolTip(QStringLiteral("请先在左侧选择有效的固件包"));
        else
            m_startButton->setToolTip(QStringLiteral("开始将选中固件写入设备"));
    }
    if (m_cancelButton)
        m_cancelButton->setEnabled(busy);

    if (m_matchHintLabel) {
        const Palette &palette = Theme::instance().palette();
        QColor color = palette.textMuted;
        QString text;
        if (busy) {
            color = palette.warning;
            text = QStringLiteral("正在升级，请保持设备连接稳定");
        } else if (!portOpen) {
            text = QStringLiteral("连接设备后自动校验固件型号与版本匹配");
        } else if (!m_selectedValid || m_selectedRow < 0 || m_selectedRow >= m_library.size()) {
            text = QStringLiteral("固件未就绪：请先选择有效的固件包");
        } else {
            const QString precheckError =
                m_controller->precheckUpgrade(m_library.at(m_selectedRow).image);
            if (precheckError.isEmpty()) {
                color = palette.success;
                text = QStringLiteral("设备与固件匹配，可开始升级");
            } else {
                color = palette.warning;
                text = precheckError;
            }
        }
        m_matchHintLabel->setText(text);
        QPalette labelPalette = m_matchHintLabel->palette();
        labelPalette.setColor(QPalette::WindowText, color);
        m_matchHintLabel->setPalette(labelPalette);
    }
}

void DeviceUpgradePage::updateTopStatus()
{
    if (!m_topStatusLabel)
        return;

    const Palette &palette = Theme::instance().palette();
    QColor color = palette.textMuted;
    QString text = QStringLiteral("未连接");
    QString detail;

    if (m_upgrading) {
        color = palette.warning;
        switch (m_phase) {
        case DeviceUpgradeController::Phase::EnterBoot:
            text = QStringLiteral("进入升级…");
            detail = QStringLiteral("正在进入升级模式");
            break;
        case DeviceUpgradeController::Phase::WaitReconnect: {
            const bool afterTransfer = m_progressTotal > 0 && m_progressWritten >= m_progressTotal;
            text = QStringLiteral("等待设备…");
            detail = afterTransfer ? QStringLiteral("等待设备重新出现")
                                    : QStringLiteral("等待设备进入升级模式");
            break;
        }
        case DeviceUpgradeController::Phase::Handshake:
        case DeviceUpgradeController::Phase::Version:
            text = QStringLiteral("正在握手…");
            detail = QStringLiteral("正在重新连接设备");
            break;
        case DeviceUpgradeController::Phase::RequestUpdate:
            text = QStringLiteral("请求升级…");
            detail = QStringLiteral("正在请求升级");
            break;
        case DeviceUpgradeController::Phase::Transferring: {
            const int percent = m_progressTotal > 0
                                    ? int(qBound<qint64>(0, m_progressWritten, m_progressTotal) * 100
                                          / m_progressTotal)
                                    : 0;
            text = QStringLiteral("升级中 %1%").arg(percent);
            detail = QStringLiteral("正在升级 %1%").arg(percent);
            break;
        }
        default:
            text = QStringLiteral("升级中…");
            detail = QStringLiteral("正在升级");
            break;
        }
    } else if (m_phase == DeviceUpgradeController::Phase::Failed) {
        color = palette.danger;
        text = QStringLiteral("连接失败");
        detail = text;
    } else if (m_phase == DeviceUpgradeController::Phase::Handshake) {
        color = palette.warning;
        text = QStringLiteral("正在握手…");
        detail = QStringLiteral("正在握手，读取设备身份");
    } else if (m_phase == DeviceUpgradeController::Phase::Version) {
        color = palette.warning;
        text = QStringLiteral("读取版本…");
        detail = QStringLiteral("正在读取设备版本");
    } else if (m_portOpen) {
        if (m_device.valid) {
            color = palette.success;
            upgrade::Identity identity = m_identity;
            if (identity == upgrade::Identity::Unknown)
                identity = m_device.isBoot ? upgrade::Identity::Boot : upgrade::Identity::User;
            text = QStringLiteral("已连接");
            detail = QStringLiteral("已连接 · %1").arg(upgrade::identityLabel(identity));
        } else {
            color = palette.warning;
            text = QStringLiteral("正在握手…");
            detail = text;
        }
    }

    m_topStatusLabel->setColor(color);
    m_topStatusLabel->setText(text);
    m_topStatusLabel->setToolTip(detail.isEmpty() ? text : detail);
}

void DeviceUpgradePage::updateTaskStatusVisuals()
{
    if (!m_taskStatusLabel)
        return;

    const Palette &palette = Theme::instance().palette();
    QColor color = palette.textMuted;
    QColor progressColor = palette.accent;
    switch (m_taskStatus) {
    case TaskStatus::Idle:
        color = palette.textMuted;
        progressColor = palette.accent;
        break;
    case TaskStatus::Running:
        color = palette.warning;
        progressColor = palette.accent;
        break;
    case TaskStatus::Success:
        color = palette.success;
        progressColor = palette.success;
        break;
    case TaskStatus::Error:
        color = palette.danger;
        progressColor = palette.danger;
        break;
    case TaskStatus::Cancelled:
        color = palette.textMuted;
        progressColor = palette.textMuted;
        break;
    }
    QPalette labelPalette = m_taskStatusLabel->palette();
    labelPalette.setColor(QPalette::WindowText, color);
    m_taskStatusLabel->setPalette(labelPalette);
    m_taskStatusLabel->setText(QStringLiteral("● %1").arg(m_taskText));
    if (m_progressLabel) {
        QPalette percentPalette = m_progressLabel->palette();
        percentPalette.setColor(QPalette::WindowText, progressColor);
        m_progressLabel->setPalette(percentPalette);
    }
    if (m_progressBar)
        m_progressBar->setColor(progressColor);
}

void DeviceUpgradePage::setTaskStatus(TaskStatus status, const QString &text)
{
    m_taskStatus = status;
    m_taskText = text;
    updateTaskStatusVisuals();
}

void DeviceUpgradePage::updateDeviceWidgets()
{
    if (!m_identityValue)
        return;

    upgrade::Identity identity = m_identity;
    if (m_device.valid && identity == upgrade::Identity::Unknown)
        identity = m_device.isBoot ? upgrade::Identity::Boot : upgrade::Identity::User;

    const bool hasIdentity = identity != upgrade::Identity::Unknown;
    m_identityValue->setText(hasIdentity ? upgrade::identityLabel(identity) : QStringLiteral("--"));
    m_identityValue->setToolTip(m_identityValue->text());
    m_modelValue->setText(m_device.valid ? m_device.deviceModel : QStringLiteral("--"));
    m_modelValue->setToolTip(m_device.valid ? m_device.deviceType : QString());
    m_versionValue->setText(m_device.valid ? m_device.version : QStringLiteral("--"));
    m_versionValue->setToolTip(m_device.valid ? m_device.raw : QString());
}

void DeviceUpgradePage::updateTargetFirmwareWidgets()
{
    if (!m_fwNameLabel)
        return;

    const Palette &palette = Theme::instance().palette();
    const bool dark = Theme::instance().isDark();
    auto applyBadge = [this, dark](const QColor &color) {
        if (!m_fwIconBadge)
            return;
        m_fwIconBadge->setPixmap(icons::pixmap(QStringLiteral("box"), color, 18));
        m_fwIconBadge->setStyleSheet(
            QStringLiteral("QLabel { background-color: %1; border: 1px solid %2;"
                           " border-radius: 10px; }")
                .arg(Theme::withAlpha(color, dark ? 0.16 : 0.11).name(QColor::HexArgb),
                     Theme::withAlpha(color, dark ? 0.28 : 0.20).name(QColor::HexArgb)));
    };
    auto applyColor = [](QLabel *label, const QColor &color) {
        if (!label)
            return;
        QPalette labelPalette = label->palette();
        labelPalette.setColor(QPalette::WindowText, color);
        label->setPalette(labelPalette);
    };
    auto setValue = [](QLabel *label, const QString &text, const QString &tip = QString()) {
        if (!label)
            return;
        label->setText(text);
        label->setToolTip(tip);
    };

    const QColor mutedText = Theme::blend(palette.textMuted, palette.text, 0.22);

    if (m_selectedRow < 0 || m_selectedRow >= m_library.size()) {
        applyBadge(palette.textMuted);
        applyColor(m_fwNameLabel, mutedText);
        applyColor(m_fwInfoLabel, palette.textMuted);
        setValue(m_fwNameLabel, QStringLiteral("未选择固件包"));
        setValue(m_fwInfoLabel, QStringLiteral("请从左侧列表选择或添加固件包"));
        m_fwExtraLabel->setText(QString());
        m_fwExtraLabel->setVisible(false);
        m_fwErrorLabel->setText(QString());
        m_fwErrorLabel->setVisible(false);
        setValue(m_fwMetaLabel, QStringLiteral("选中固件后显示 Payload / V3F+V5F 范围与 CRC16"));
        return;
    }

    const LibraryEntry &entry = m_library.at(m_selectedRow);
    const FirmwareImage &image = entry.image;
    setValue(m_fwNameLabel, entry.fileName, entry.filePath);

    if (!image.valid) {
        applyBadge(palette.danger);
        applyColor(m_fwNameLabel, palette.text);
        applyColor(m_fwInfoLabel, palette.danger);
        setValue(m_fwInfoLabel, QStringLiteral("无效固件包"), image.error);
        m_fwExtraLabel->setText(QString());
        m_fwExtraLabel->setVisible(false);
        setValue(m_fwErrorLabel, image.error);
        m_fwErrorLabel->setVisible(true);
        setValue(m_fwMetaLabel, QStringLiteral("校验失败：%1").arg(image.error));
        return;
    }

    applyBadge(palette.accent);
    applyColor(m_fwNameLabel, palette.text);
    applyColor(m_fwInfoLabel, mutedText);
    m_fwErrorLabel->setText(QString());
    m_fwErrorLabel->setVisible(false);
    setValue(m_fwInfoLabel, QStringLiteral("%1 · 版本 %2 · %3")
                                 .arg(image.deviceType, image.version,
                                      formatByteSize(image.fileSize)));
    m_fwInfoLabel->setToolTip(QStringLiteral("设备类型：%1\n版本：%2\n文件大小：%3 字节\nPayload：%4 字节")
                                  .arg(image.deviceType, image.version)
                                  .arg(image.fileSize)
                                  .arg(image.payloadSize));
    QString extra;
    if (image.dualCore) {
        extra = QStringLiteral("双核 OTA：V3F %1 + V5F %2")
                    .arg(formatByteSize(image.v3fSize), formatByteSize(image.v5fSize));
    } else {
        extra = QStringLiteral("单核固件 · Payload %1").arg(formatByteSize(image.payloadSize));
    }
    setValue(m_fwExtraLabel, extra, extra);
    m_fwExtraLabel->setVisible(true);

    auto hexRange = [](quint32 offset, quint32 size) {
        const quint32 end = size > 0 ? offset + size - 1u : offset;
        return QStringLiteral("0x%1–0x%2")
            .arg(QString::number(offset, 16).toUpper(),
                 QString::number(end, 16).toUpper());
    };
    // 固件镜像结构为 256 B BIN_INFO 头 + payload；双核偏移字段对应包内文件偏移。
    const QString scopeText = image.dualCore
        ? QStringLiteral("V3F 文件范围：%1\nV5F 文件范围：%2")
              .arg(hexRange(image.v3fOffset, image.v3fSize),
                   hexRange(image.v5fOffset, image.v5fSize))
        : QStringLiteral("Payload 范围：%1（文件偏移）").arg(hexRange(256u, image.payloadSize));
    const QString metaText =
        QStringLiteral("%1\nCRC16：%2").arg(scopeText, formatHex16(image.computedCrc));
    const QString tip = entry.filePath
                        + QStringLiteral("\n添加时间：%1")
                              .arg(entry.addedTime.isValid()
                                       ? entry.addedTime.toString(QStringLiteral("yyyy-MM-dd HH:mm"))
                                       : QStringLiteral("—"));
    setValue(m_fwMetaLabel, metaText, tip);
}

void DeviceUpgradePage::updateProgressWidgets(qint64 written, qint64 total, int blocks,
                                               int totalBlocks)
{
    m_progressWritten = written;
    m_progressTotal = total;
    m_progressBlocks = blocks;
    m_progressTotalBlocks = totalBlocks;

    const double ratio = total > 0
                             ? qBound(0.0, static_cast<double>(written) / static_cast<double>(total),
                                      1.0)
                             : 0.0;
    if (m_progressBar)
        m_progressBar->setValue(ratio);
    if (m_progressLabel) {
        const int percent = int(ratio * 100.0 + 0.5);
        m_progressLabel->setText(QStringLiteral("%1%").arg(percent));
        if (m_progressDetailLabel) {
            m_progressDetailLabel->setText(QStringLiteral("%1 / %2 B · %3 / %4 块")
                                               .arg(written)
                                               .arg(total)
                                               .arg(blocks)
                                               .arg(totalBlocks));
        }
    }
}

void DeviceUpgradePage::refreshSerialPorts()
{
    if (!m_portCombo || m_controller->isOpen() || m_controller->isUpgrading())
        return;

    const QString previous = m_portCombo->currentData().toString();
    const QString savedPort = SettingsStore::instance().string(QStringLiteral("upgrade/lastPort"));
    const bool showAll = m_showAllPortsCheck && m_showAllPortsCheck->isChecked();

    QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    if (!showAll) {
        QList<QSerialPortInfo> filtered;
        for (const QSerialPortInfo &info : ports) {
            if (isJcidDevice(info))
                filtered.append(info);
        }
        ports = filtered;
    }
    std::sort(ports.begin(), ports.end(), [](const QSerialPortInfo &a, const QSerialPortInfo &b) {
        const int na = comPortNumber(a.portName());
        const int nb = comPortNumber(b.portName());
        if (na != nb)
            return na < nb;
        return a.portName().compare(b.portName(), Qt::CaseInsensitive) < 0;
    });

    int previousIndex = -1;
    int savedIndex = -1;
    int jcidIndex = -1;
    {
        const QSignalBlocker blocker(m_portCombo);
        m_portCombo->clear();
        for (const QSerialPortInfo &info : ports) {
            const QString port = info.portName();
            const QString serial = info.serialNumber().trimmed();
            const QString desc = info.description().trimmed();
            QString label = port;
            if (!serial.isEmpty())
                label = QStringLiteral("%1 · %2").arg(port, serial);
            else if (!desc.isEmpty())
                label = desc.contains(port, Qt::CaseInsensitive)
                            ? desc
                            : QStringLiteral("%1 · %2").arg(port, desc);
            m_portCombo->addItem(label, port);

            const int row = m_portCombo->count() - 1;
            QString tip = port;
            if (!desc.isEmpty())
                tip += QStringLiteral(" · %1").arg(desc);
            if (!serial.isEmpty())
                tip += QStringLiteral(" · %1").arg(serial);
            if (info.hasVendorIdentifier() && info.hasProductIdentifier()) {
                tip += QStringLiteral(" · VID:PID %1:%2")
                           .arg(info.vendorIdentifier(), 4, 16, QLatin1Char('0'))
                           .arg(info.productIdentifier(), 4, 16, QLatin1Char('0'));
            }
            m_portCombo->setItemData(row, tip, Qt::ToolTipRole);

            if (port.compare(previous, Qt::CaseInsensitive) == 0)
                previousIndex = row;
            if (!savedPort.isEmpty() && port.compare(savedPort, Qt::CaseInsensitive) == 0)
                savedIndex = row;
            if (jcidIndex < 0 && isJcidDevice(info))
                jcidIndex = row;
        }
        if (m_portCombo->count() == 0) {
            m_portCombo->addItem(showAll ? QStringLiteral("未检测到串口，点击刷新")
                                         : QStringLiteral("未检测到 JCID 设备（可勾选显示全部端口）"),
                                 QString());
        } else {
            const int select = previousIndex >= 0
                                   ? previousIndex
                                   : (savedIndex >= 0 ? savedIndex : (jcidIndex >= 0 ? jcidIndex : 0));
            m_portCombo->setCurrentIndex(select);
        }
    }

    m_portCombo->setToolTip(showAll ? QStringLiteral("显示全部串口")
                                    : QStringLiteral("仅显示 JCID_ 设备（可勾选显示全部端口）"));
    applyUiState();
}

void DeviceUpgradePage::toggleShowAllPorts(bool checked)
{
    SettingsStore::instance().setBool(QStringLiteral("upgrade/showAllPorts"), checked);
    refreshSerialPorts();
}

void DeviceUpgradePage::onBaudChanged()
{
    if (m_baudCombo)
        SettingsStore::instance().setInt(QStringLiteral("upgrade/baud"),
                                         m_baudCombo->currentData().toInt());
}

void DeviceUpgradePage::onConnectClicked()
{
    if (m_controller->isUpgrading())
        return;
    if (m_controller->isOpen()) {
        m_controller->closeDevice();
        return;
    }
    const QString port = m_portCombo ? m_portCombo->currentData().toString() : QString();
    if (port.isEmpty()) {
        appendLog(QStringLiteral("未检测到可用串口，请点击刷新"));
        return;
    }
    const int baud = m_baudCombo ? m_baudCombo->currentData().toInt() : 115200;
    SettingsStore::instance().setString(QStringLiteral("upgrade/lastPort"), port);
    SettingsStore::instance().setInt(QStringLiteral("upgrade/baud"), baud);
    m_controller->openDevice(port, baud);
}

bool DeviceUpgradePage::releaseForLeave(QString *reason)
{
    if (m_controller && m_controller->isUpgrading()) {
        if (reason) {
            *reason = QStringLiteral(
                "固件升级正在进行中，直接断开串口可能导致设备升级失败。\n"
                "请等待升级完成，或先点击「取消升级」后再离开。");
        }
        return false;
    }

    if (m_controller) {
        const bool hadOpenPort = m_controller->isOpen();
        m_controller->closeDevice();
        m_portOpen = m_controller->isOpen();
        updateTopStatus();
        applyUiState();
        if (hadOpenPort)
            appendLog(QStringLiteral("串口已断开（离开升级页自动释放）"));
    }
    return true;
}

void DeviceUpgradePage::ensureLibraryDirectory()
{
    if (m_libraryDir.isEmpty()) {
        QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (base.isEmpty())
            base = QDir::homePath() + QStringLiteral("/.DaSTo");
        m_libraryDir = QDir(base).filePath(QStringLiteral("firmware"));
    }
    if (!QDir(m_libraryDir).exists())
        QDir().mkpath(m_libraryDir);
}

void DeviceUpgradePage::scanLibrary()
{
    ensureLibraryDirectory();
    m_library.clear();
    const QDir dir(m_libraryDir);
    const QFileInfoList files = dir.entryInfoList(
        QStringList{QStringLiteral("*.bin"), QStringLiteral("*.hex"), QStringLiteral("*.mot"),
                    QStringLiteral("*.srec")},
        QDir::Files, QDir::Time);
    for (const QFileInfo &info : files) {
        LibraryEntry entry;
        entry.image = FirmwareImage::parseFile(info.absoluteFilePath());
        entry.filePath = info.absoluteFilePath();
        entry.fileName = info.fileName();
        entry.addedTime = info.lastModified();
        m_library.append(entry);
    }

    // 先按设备型号分组，再在组内按版本从高到低、文件名排序
    std::stable_sort(m_library.begin(), m_library.end(),
                     [](const LibraryEntry &a, const LibraryEntry &b) {
                         const QString ga = imageGroupKey(a.image);
                         const QString gb = imageGroupKey(b.image);
                         const bool invalidA = ga == kInvalidGroupKey;
                         const bool invalidB = gb == kInvalidGroupKey;
                         if (invalidA != invalidB)
                             return !invalidA;
                         const bool unknownA = ga == kUnknownGroupKey;
                         const bool unknownB = gb == kUnknownGroupKey;
                         if (unknownA != unknownB)
                             return !unknownA;
                         const int groupCmp = QString::compare(ga, gb, Qt::CaseInsensitive);
                         if (groupCmp != 0)
                             return groupCmp < 0;
                         if (a.image.valid && b.image.valid) {
                             const int versionCmp = compareVersions(a.image.version, b.image.version);
                             if (versionCmp != 0)
                                 return versionCmp > 0;
                         }
                         const int nameCmp =
                             QString::compare(a.fileName, b.fileName, Qt::CaseInsensitive);
                         if (nameCmp != 0)
                             return nameCmp < 0;
                         return a.addedTime > b.addedTime;
                     });

    populateDeviceFilter();
    populateFirmwareList();
    if (m_libraryHintLabel)
        m_libraryHintLabel->setToolTip(m_libraryDir);
}

void DeviceUpgradePage::populateDeviceFilter()
{
    if (!m_deviceFilterCombo)
        return;

    struct GroupInfo
    {
        QString key;
        int count = 0;
    };
    QVector<GroupInfo> groups;
    for (const LibraryEntry &entry : std::as_const(m_library)) {
        const QString key = imageGroupKey(entry.image);
        if (groups.isEmpty() || groups.last().key != key)
            groups.append({key, 0});
        groups.last().count += 1;
    }

    bool filterStillExists = m_deviceFilterKey.isEmpty();
    for (const GroupInfo &group : std::as_const(groups)) {
        if (group.key == m_deviceFilterKey) {
            filterStillExists = true;
            break;
        }
    }
    if (!filterStillExists)
        m_deviceFilterKey.clear();

    const QSignalBlocker blocker(m_deviceFilterCombo);
    m_deviceFilterCombo->clear();
    m_deviceFilterCombo->addItem(QStringLiteral("全部设备 (%1)").arg(m_library.size()), QString());
    for (const GroupInfo &group : std::as_const(groups)) {
        m_deviceFilterCombo->addItem(
            QStringLiteral("%1 (%2)").arg(groupDisplayLabel(group.key)).arg(group.count),
            group.key);
    }
    const int selected = m_deviceFilterCombo->findData(m_deviceFilterKey);
    m_deviceFilterCombo->setCurrentIndex(selected >= 0 ? selected : 0);

    const QFontMetrics metrics(m_deviceFilterCombo->font());
    int widest = 0;
    for (int i = 0; i < m_deviceFilterCombo->count(); ++i)
        widest = qMax(widest, metrics.horizontalAdvance(m_deviceFilterCombo->itemText(i)));
    m_deviceFilterCombo->setMinimumWidth(qBound(140, widest + 50, 260));
}

void DeviceUpgradePage::updateFirmwareGroupMarkers()
{
    if (!m_firmwareList)
        return;
    const QString currentKey = m_portOpen ? deviceGroupKey(m_device) : QString();
    for (int row = 0; row < m_firmwareList->count(); ++row) {
        QListWidgetItem *item = m_firmwareList->item(row);
        if (!item || !item->data(kRoleGroupHeader).toBool())
            continue;
        const bool current = !currentKey.isEmpty()
                             && item->data(kRoleGroupKey).toString() == currentKey;
        if (item->data(kRoleGroupCurrent).toBool() != current)
            item->setData(kRoleGroupCurrent, current);
    }
    m_firmwareList->viewport()->update();
}

void DeviceUpgradePage::populateFirmwareList()
{
    if (!m_firmwareList)
        return;

    const QString previousFile =
        SettingsStore::instance().string(QStringLiteral("upgrade/selectedFirmware"));
    QListWidgetItem *targetItem = nullptr;
    QString currentGroup;
    int visibleCount = 0;
    int groupCount = 0;
    const QString connectedKey = m_portOpen ? deviceGroupKey(m_device) : QString();

    {
        const QSignalBlocker blocker(m_firmwareList);
        m_firmwareList->clear();

        for (int index = 0; index < m_library.size(); ++index) {
            const LibraryEntry &entry = m_library.at(index);
            const FirmwareImage &image = entry.image;
            const QString groupKey = imageGroupKey(image);
            if (!m_deviceFilterKey.isEmpty() && groupKey != m_deviceFilterKey)
                continue;

            if (groupKey != currentGroup) {
                currentGroup = groupKey;
                ++groupCount;
                int count = 0;
                for (int k = index; k < m_library.size(); ++k) {
                    if (imageGroupKey(m_library.at(k).image) == groupKey)
                        ++count;
                }
                auto *header = new QListWidgetItem(m_firmwareList);
                header->setText(groupDisplayLabel(groupKey));
                header->setData(kRoleGroupHeader, true);
                header->setData(kRoleGroupCount, count);
                header->setData(kRoleGroupKey, groupKey);
                header->setData(kRoleGroupCurrent,
                                !connectedKey.isEmpty() && connectedKey == groupKey);
                header->setFlags(Qt::ItemIsEnabled);
                header->setSizeHint(QSize(0, 38));
                header->setToolTip(QStringLiteral("%1 · %2 个固件包")
                                       .arg(groupDisplayLabel(groupKey))
                                       .arg(count));
            }

            QString subtitle;
            if (image.valid) {
                subtitle = QStringLiteral("%1 · 版本 %2 · %3")
                               .arg(image.deviceModel, image.version,
                                    formatByteSize(image.fileSize));
            } else {
                subtitle = QStringLiteral("无效固件包：%1").arg(image.error);
            }

            auto *item = new QListWidgetItem(m_firmwareList);
            item->setText(entry.fileName);
            item->setSizeHint(QSize(0, 64));
            item->setData(Qt::UserRole, entry.fileName);
            item->setData(Qt::UserRole + 1, !image.valid);
            item->setData(Qt::UserRole + 2, subtitle);
            item->setData(Qt::UserRole + 3,
                          entry.addedTime.toString(QStringLiteral("MM-dd HH:mm")));
            item->setData(kRoleLibraryIndex, index);

            QString tip;
            if (image.valid) {
                tip = entry.filePath
                      + QStringLiteral("\n设备类型：%1\n版本：%2\n文件大小：%3 字节\n添加时间：%4")
                            .arg(image.deviceType, image.version)
                            .arg(image.fileSize)
                            .arg(entry.addedTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
            } else {
                tip = entry.filePath + QStringLiteral("\n%1").arg(image.error);
            }
            item->setToolTip(tip);

            if (entry.fileName == previousFile)
                targetItem = item;
            ++visibleCount;
        }

        if (targetItem) {
            m_firmwareList->setCurrentItem(targetItem, QItemSelectionModel::ClearAndSelect);
            targetItem->setSelected(true);
            m_firmwareList->scrollToItem(targetItem);
        }
    }

    if (m_libraryStack)
        m_libraryStack->setCurrentIndex(m_library.isEmpty() || visibleCount == 0 ? 1 : 0);

    if (m_libraryHintLabel) {
        if (m_library.isEmpty()) {
            m_libraryHintLabel->setText(QStringLiteral("暂无固件包"));
        } else if (!m_deviceFilterKey.isEmpty()) {
            m_libraryHintLabel->setText(
                QStringLiteral("%1 / %2 个固件包").arg(visibleCount).arg(m_library.size()));
        } else if (groupCount > 1) {
            m_libraryHintLabel->setText(
                QStringLiteral("%1 个固件包 · %2 组设备").arg(m_library.size()).arg(groupCount));
        } else {
            m_libraryHintLabel->setText(
                QStringLiteral("%1 个固件包").arg(m_library.size()));
        }
    }
    updateSelectedEntry();
    m_firmwareList->viewport()->update();
}

void DeviceUpgradePage::selectLibraryRow(int libraryIndex)
{
    if (!m_firmwareList || libraryIndex < 0 || libraryIndex >= m_library.size())
        return;
    QListWidgetItem *target = nullptr;
    for (int row = 0; row < m_firmwareList->count(); ++row) {
        QListWidgetItem *item = m_firmwareList->item(row);
        if (!item || item->data(kRoleGroupHeader).toBool())
            continue;
        if (item->data(kRoleLibraryIndex).toInt() == libraryIndex) {
            target = item;
            break;
        }
    }
    if (!target)
        return;
    m_firmwareList->setCurrentItem(target, QItemSelectionModel::ClearAndSelect);
    target->setSelected(true);
    m_firmwareList->scrollToItem(target);
    updateSelectedEntry();
}

void DeviceUpgradePage::updateSelectedEntry()
{
    int libraryIndex = -1;
    if (m_firmwareList) {
        const QList<QListWidgetItem *> selected = m_firmwareList->selectedItems();
        if (!selected.isEmpty()) {
            QListWidgetItem *item = selected.first();
            if (item && !item->data(kRoleGroupHeader).toBool())
                libraryIndex = item->data(kRoleLibraryIndex).toInt();
        }
    }

    if (libraryIndex < 0 || libraryIndex >= m_library.size()) {
        m_selectedRow = -1;
        m_selectedValid = false;
        updateTargetFirmwareWidgets();
        applyUiState();
        return;
    }

    m_selectedRow = libraryIndex;
    m_selectedValid = m_library.at(libraryIndex).image.valid;
    SettingsStore::instance().setString(QStringLiteral("upgrade/selectedFirmware"),
                                         m_library.at(libraryIndex).fileName);
    updateTargetFirmwareWidgets();
    applyUiState();
}

void DeviceUpgradePage::addFirmwareFiles()
{
    if (m_controller->isUpgrading())
        return;
    ensureLibraryDirectory();
    if (!QDir(m_libraryDir).exists()) {
        QMessageBox::warning(this, QStringLiteral("无法添加固件"),
                             QStringLiteral("无法创建固件库目录：%1").arg(m_libraryDir));
        return;
    }

    QString startDir = SettingsStore::instance().string(QStringLiteral("upgrade/lastAddDir"));
    if (startDir.isEmpty() || !QDir(startDir).exists())
        startDir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);

    const QStringList paths = QFileDialog::getOpenFileNames(
        this, QStringLiteral("添加固件文件"), startDir,
        QStringLiteral("固件文件 (*.bin *.hex *.mot *.srec);;所有文件 (*)"));
    if (paths.isEmpty())
        return;

    if (!paths.isEmpty())
        SettingsStore::instance().setString(QStringLiteral("upgrade/lastAddDir"),
                                            QFileInfo(paths.first()).absolutePath());

    int added = 0;
    QString lastAddedName;
    QStringList errors;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile() || !info.isReadable()) {
            errors << QStringLiteral("文件不存在或不可读：%1").arg(info.fileName());
            continue;
        }
        const QString destination = QDir(m_libraryDir).filePath(info.fileName());
        if (QFileInfo::exists(destination)) {
            errors << QStringLiteral("文件已在固件库中：%1").arg(info.fileName());
            continue;
        }
        const FirmwareImage image = FirmwareImage::parseFile(path);
        if (!image.valid) {
            errors << QStringLiteral("%1：%2").arg(info.fileName(), image.error);
            continue;
        }
        if (!QFile::copy(path, destination)) {
            errors << QStringLiteral("复制固件到固件库失败：%1（%2）")
                          .arg(info.fileName(), destination);
            continue;
        }
        lastAddedName = info.fileName();
        ++added;
    }

    scanLibrary();
    if (!lastAddedName.isEmpty()) {
        for (int index = 0; index < m_library.size(); ++index) {
            if (m_library.at(index).fileName != lastAddedName)
                continue;
            if (!m_deviceFilterKey.isEmpty()
                && imageGroupKey(m_library.at(index).image) != m_deviceFilterKey) {
                m_deviceFilterKey.clear();
                if (m_deviceFilterCombo) {
                    const QSignalBlocker blocker(m_deviceFilterCombo);
                    const int allIndex = m_deviceFilterCombo->findData(QString());
                    if (allIndex >= 0)
                        m_deviceFilterCombo->setCurrentIndex(allIndex);
                }
                populateFirmwareList();
            }
            selectLibraryRow(index);
            break;
        }
    }
    if (!errors.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("添加固件"),
                             errors.join(QLatin1Char('\n')));
    }
    if (added > 0)
        appendLog(QStringLiteral("固件库已添加 %1 个固件包").arg(added));
}

void DeviceUpgradePage::removeSelectedFirmware()
{
    if (m_controller->isUpgrading())
        return;
    if (m_selectedRow < 0 || m_selectedRow >= m_library.size()) {
        QMessageBox::information(this, QStringLiteral("移除固件"),
                                 QStringLiteral("请先在固件库中选择要移除的固件包"));
        return;
    }
    const LibraryEntry entry = m_library.at(m_selectedRow);
    if (QMessageBox::question(this, QStringLiteral("移除固件"),
                              QStringLiteral("确定从固件库移除 %1 吗？").arg(entry.fileName))
        != QMessageBox::Yes) {
        return;
    }
    if (!QFile::remove(entry.filePath)) {
        QMessageBox::warning(this, QStringLiteral("移除固件"),
                             QStringLiteral("删除文件失败：%1").arg(entry.filePath));
        return;
    }
    SettingsStore::instance().setString(QStringLiteral("upgrade/selectedFirmware"), QString());
    m_selectedRow = -1;
    scanLibrary();
    appendLog(QStringLiteral("已移除固件包：%1").arg(entry.fileName));
}

void DeviceUpgradePage::openLibraryDirectory()
{
    ensureLibraryDirectory();
    if (!QDir(m_libraryDir).exists()) {
        QMessageBox::warning(this, QStringLiteral("打开目录"),
                             QStringLiteral("无法创建固件库目录：%1").arg(m_libraryDir));
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(m_libraryDir)))
        appendLog(QStringLiteral("无法打开目录：%1").arg(m_libraryDir));
}

void DeviceUpgradePage::onDeviceChanged(const upgrade::DeviceVersion &version,
                                        upgrade::Identity identity)
{
    m_device = version;
    m_identity = identity;
    updateDeviceWidgets();
    updateFirmwareGroupMarkers();
    updateTopStatus();
    applyUiState();
}

void DeviceUpgradePage::onOpenedChanged(bool open)
{
    m_portOpen = open;
    updateFirmwareGroupMarkers();
    if (!open && !m_controller->isUpgrading()) {
        QTimer::singleShot(0, this, [this]() {
            if (!m_controller->isOpen() && !m_controller->isUpgrading())
                refreshSerialPorts();
        });
    }
    applyUiState();
}

void DeviceUpgradePage::onPhaseChanged(DeviceUpgradeController::Phase phase)
{
    m_phase = phase;
    switch (phase) {
    case DeviceUpgradeController::Phase::Handshake:
        setTaskStatus(TaskStatus::Running,
                      m_upgrading ? QStringLiteral("正在重新连接设备…")
                                  : QStringLiteral("正在握手，读取设备身份…"));
        break;
    case DeviceUpgradeController::Phase::Version:
        setTaskStatus(TaskStatus::Running, QStringLiteral("正在读取设备版本…"));
        break;
    case DeviceUpgradeController::Phase::EnterBoot:
        setTaskStatus(TaskStatus::Running, QStringLiteral("正在让设备进入升级模式…"));
        break;
    case DeviceUpgradeController::Phase::WaitReconnect: {
        const bool afterTransfer =
            m_progressTotal > 0 && m_progressWritten >= m_progressTotal;
        setTaskStatus(TaskStatus::Running,
                      afterTransfer
                          ? QStringLiteral("等待设备重启并以 APP 模式重新出现…")
                          : QStringLiteral("等待设备重启进入升级模式…"));
        break;
    }
    case DeviceUpgradeController::Phase::RequestUpdate:
        setTaskStatus(TaskStatus::Running, QStringLiteral("正在请求升级并等待设备就绪…"));
        break;
    case DeviceUpgradeController::Phase::Transferring:
        setTaskStatus(TaskStatus::Running, QStringLiteral("正在传输固件…"));
        break;
    case DeviceUpgradeController::Phase::Failed:
        if (!m_upgrading)
            setTaskStatus(TaskStatus::Error, QStringLiteral("连接失败，请检查设备或串口"));
        break;
    case DeviceUpgradeController::Phase::Idle:
        if (!m_upgrading) {
            setTaskStatus(TaskStatus::Idle,
                          m_device.valid
                              ? QStringLiteral("已连接，就绪：选择固件包后点击开始升级")
                              : QStringLiteral("就绪：连接设备并选择固件包"));
        }
        break;
    case DeviceUpgradeController::Phase::Done:
    default:
        break;
    }
    updateTopStatus();
    applyUiState();
}

void DeviceUpgradePage::onUpgradingChanged(bool upgrading)
{
    m_upgrading = upgrading;
    updateTopStatus();
    applyUiState();
}

void DeviceUpgradePage::onProgressChanged(qint64 written, qint64 total, int blocks,
                                           int totalBlocks)
{
    updateProgressWidgets(written, total, blocks, totalBlocks);
    updateTopStatus();
}

void DeviceUpgradePage::onUpgradeFinished(bool success, const QString &message)
{
    if (message == QStringLiteral("升级已取消")) {
        setTaskStatus(TaskStatus::Cancelled, QStringLiteral("升级已取消"));
        applyUiState();
        return;
    }
    if (success) {
        setTaskStatus(TaskStatus::Success, message);
        updateTopStatus();
        applyUiState();
        QMessageBox::information(this, QStringLiteral("升级成功"), message);
    } else {
        setTaskStatus(TaskStatus::Error, message);
        updateTopStatus();
        applyUiState();
        QMessageBox::warning(this, QStringLiteral("升级失败"), message);
    }
}

void DeviceUpgradePage::onLogMessage(const QString &text)
{
    appendLog(text);
}

void DeviceUpgradePage::onTraffic(bool tx, const QByteArray &data, const QString &summary)
{
    appendTraffic(tx, data, summary);
}

QString DeviceUpgradePage::timestamp() const
{
    return QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}

void DeviceUpgradePage::appendLogLine(const QString &line)
{
    if (!m_logView)
        return;
    m_logView->appendPlainText(line);
    if (m_autoScrollCheck && m_autoScrollCheck->isChecked()) {
        QTextCursor cursor = m_logView->textCursor();
        cursor.movePosition(QTextCursor::End);
        m_logView->setTextCursor(cursor);
        m_logView->ensureCursorVisible();
    }
}

void DeviceUpgradePage::appendLog(const QString &text)
{
    appendLogLine(QStringLiteral("[%1] %2").arg(timestamp(), text));
}

void DeviceUpgradePage::appendTraffic(bool tx, const QByteArray &data, const QString &summary)
{
    const QString direction = tx ? QStringLiteral("TX") : QStringLiteral("RX");
    const QString text = summary.isEmpty() ? QStringLiteral("%1 字节").arg(data.size()) : summary;
    appendLogLine(QStringLiteral("[%1] %2  %3").arg(timestamp(), direction, text));

    if (!m_hexCheck || !m_hexCheck->isChecked())
        return;

    constexpr int limit = 48;
    const int count = int(qMin<qsizetype>(data.size(), limit));
    QString hex;
    hex.reserve(count * 3 + 24);
    for (int i = 0; i < count; ++i) {
        if (i > 0)
            hex += QLatin1Char(' ');
        hex += QStringLiteral("%1")
                   .arg(static_cast<quint8>(data.at(i)), 2, 16, QLatin1Char('0'))
                   .toUpper();
    }
    if (data.size() > limit)
        hex += QStringLiteral(" …（共 %1 字节）").arg(data.size());
    appendLogLine(QStringLiteral("[%1]     HEX: %2").arg(timestamp(), hex));
}

void DeviceUpgradePage::onStartUpgradeClicked()
{
    if (m_controller->isUpgrading())
        return;
    if (m_selectedRow < 0 || m_selectedRow >= m_library.size()) {
        QMessageBox::warning(this, QStringLiteral("无法升级"),
                             QStringLiteral("无法升级：请先选择固件文件"));
        return;
    }
    const LibraryEntry &entry = m_library.at(m_selectedRow);
    if (!entry.image.valid) {
        QMessageBox::warning(this, QStringLiteral("无法升级"),
                             QStringLiteral("无法升级：该文件不是有效的 JCID 固件包\n%1")
                                 .arg(entry.image.error));
        return;
    }
    const QString error = m_controller->precheckUpgrade(entry.image);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("无法升级"),
                             QStringLiteral("无法升级：%1").arg(error));
        return;
    }
    m_controller->startUpgrade(entry.image);
}

void DeviceUpgradePage::onCancelUpgradeClicked()
{
    if (m_controller->isUpgrading())
        m_controller->cancelUpgrade();
}

void DeviceUpgradePage::copyLog()
{
    if (m_logView)
        QGuiApplication::clipboard()->setText(m_logView->toPlainText());
}

void DeviceUpgradePage::clearLog()
{
    if (m_logView)
        m_logView->clear();
}

void DeviceUpgradePage::exportLog()
{
    if (!m_logView)
        return;
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString defaultPath =
        QDir(documents).filePath(QStringLiteral("upgrade_log_%1.log")
                                     .arg(QDateTime::currentDateTime().toString(
                                         QStringLiteral("yyyyMMdd_HHmmss"))));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出通信日志"), defaultPath,
        QStringLiteral("日志文件 (*.log *.txt);;所有文件 (*)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                             QStringLiteral("无法写入文件：%1\n%2")
                                 .arg(path, file.errorString()));
        return;
    }
    QTextStream stream(&file);
    stream << m_logView->toPlainText();
    file.close();
    appendLog(QStringLiteral("日志已导出：%1").arg(path));
}

} // namespace dsto
