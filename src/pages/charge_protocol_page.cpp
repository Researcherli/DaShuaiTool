#include "pages/charge_protocol_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/charge_cdc_client.h"
#include "core/charge_usb3_client.h"
#include "ui/sidebar.h"
#include "ui/widgets/charge_wave_plot.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"

#include <QAbstractSpinBox>
#include <QClipboard>
#include <QComboBox>
#include <QEnterEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSerialPortInfo>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTextCursor>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace dsto {
namespace {

constexpr int kWaveGroupVbus = 1;
constexpr int kWaveGroupCc = 2;
constexpr int kWaveGroupDpdm = 3;

QString waveGroupName(int group)
{
    switch (group) {
    case kWaveGroupVbus:
        return QStringLiteral("VBUS");
    case kWaveGroupCc:
        return QStringLiteral("CC1 / CC2");
    case kWaveGroupDpdm:
        return QStringLiteral("D+ / D-");
    default:
        return QStringLiteral("波形");
    }
}

QString formatZoomFactor(double factor)
{
    if (factor >= 0.001)
        return QString::number(factor, 'g', 3);
    QString text = QString::number(factor, 'f', 5);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

QString waveGroupCommand(int group)
{
    switch (group) {
    case kWaveGroupVbus:
        return QStringLiteral("wave vbus");
    case kWaveGroupCc:
        return QStringLiteral("wave cc");
    case kWaveGroupDpdm:
        return QStringLiteral("wave dpdm");
    default:
        return QStringLiteral("wave off");
    }
}

/// 协议命令卡片：两行文字 + 可选图标，悬停高亮。
class ActionTile : public QAbstractButton
{
public:
    ActionTile(const QString &title, const QString &subtitle, const QString &iconName,
               bool highlighted, QWidget *parent = nullptr)
        : QAbstractButton(parent)
        , m_title(title)
        , m_subtitle(subtitle)
        , m_iconName(iconName)
        , m_highlighted(highlighted)
    {
        setText(title);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover, true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumHeight(66);
        setMinimumWidth(120);
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }

protected:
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

    void paintEvent(QPaintEvent *) override
    {
        const Palette &palette = Theme::instance().palette();
        const bool dark = palette.window.lightness() < 128;
        const bool hover = underMouse() && isEnabled();

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(box, 13.0, 13.0);

        QColor fill;
        QColor border;
        QColor titleColor;
        QColor subColor;
        if (!isEnabled()) {
            fill = dark ? QColor(255, 255, 255, 12) : QColor(12, 16, 26, 8);
            border = Theme::withAlpha(palette.border, 0.9);
            titleColor = palette.textMuted;
            subColor = palette.textFaint;
        } else if (m_highlighted) {
            fill = Theme::withAlpha(palette.accent,
                                    dark ? (hover ? 0.22 : 0.15) : (hover ? 0.14 : 0.09));
            border = Theme::withAlpha(palette.accent, hover ? 0.62 : 0.42);
            titleColor = palette.accent;
            subColor = palette.textMuted;
        } else {
            if (dark) {
                fill = QColor(255, 255, 255, hover ? 18 : 10);
                border = hover ? palette.borderStrong : palette.border;
            } else {
                fill = hover ? QColor(0xF2, 0xF4, 0xF8) : QColor(0xFF, 0xFF, 0xFF);
                border = hover ? palette.borderStrong : palette.border;
            }
            titleColor = palette.text;
            subColor = dark ? Theme::blend(palette.textMuted, palette.text, 0.3) : palette.textMuted;
        }

        painter.fillPath(path, fill);
        painter.setPen(QPen(border, 1.0));
        painter.drawPath(path);

        qreal left = box.left() + 14.0;
        if (!m_iconName.isEmpty() && isEnabled()) {
            const QColor iconColor =
                m_highlighted ? palette.accent : (dark ? QColor(0xCF, 0xD8, 0xE6) : palette.textMuted);
            const QPixmap pixmap = icons::pixmap(m_iconName, iconColor, 18);
            if (!pixmap.isNull()) {
                const QSize logical = pixmap.deviceIndependentSize().toSize();
                painter.drawPixmap(QPoint(qRound(left),
                                          qRound(box.center().y() - logical.height() / 2.0)),
                                   pixmap);
                left += logical.width() + 10.0;
            }
        }

        const qreal textWidth = box.right() - 12.0 - left;
        if (textWidth <= 8.0)
            return;

        const QFont titleFont = uiFont(13, QFont::DemiBold);
        const QFont subFont = uiFont(11);
        const QFontMetrics titleMetrics(titleFont);
        const QFontMetrics subMetrics(subFont);
        const qreal totalHeight = titleMetrics.height() + 3.0 + subMetrics.height();
        const qreal top = box.center().y() - totalHeight / 2.0;

        painter.setFont(titleFont);
        painter.setPen(titleColor);
        painter.drawText(QRectF(left, top, textWidth, titleMetrics.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         titleMetrics.elidedText(m_title, Qt::ElideRight, int(textWidth)));

        painter.setFont(subFont);
        painter.setPen(subColor);
        painter.drawText(QRectF(left, top + titleMetrics.height() + 3.0, textWidth,
                                subMetrics.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         subMetrics.elidedText(m_subtitle, Qt::ElideRight, int(textWidth)));
    }

private:
    QString m_title;
    QString m_subtitle;
    QString m_iconName;
    bool m_highlighted = false;
};

} // namespace

ChargeProtocolPage::ChargeProtocolPage(QWidget *parent)
    : QWidget(parent)
{
    setProperty("dsto_noFade", true);
    build();

    connect(&Theme::instance(), &Theme::changed, this, &ChargeProtocolPage::refreshTheme);

    m_statusText = QStringLiteral("未连接");
    m_waveStatusText = QStringLiteral("未选择分组");
    refreshTheme();
    applyDisconnectedUi(false);
}

ChargeProtocolPage::~ChargeProtocolPage()
{
    if (m_cdcClient) {
        ChargeCdcClient *client = m_cdcClient;
        m_cdcClient = nullptr;
        client->disconnect(this);
        if (client->isOpen())
            client->sendCommand(QByteArrayLiteral("wave off\n"));
        client->requestStop();
        if (!client->wait(1500)) {
            client->terminate();
            client->wait(500);
        }
        delete client;
    }
    if (m_usb3Client) {
        ChargeUsb3Client *client = m_usb3Client;
        m_usb3Client = nullptr;
        client->disconnect(this);
        if (client->isOpen())
            client->sendCommand(QByteArrayLiteral("wave off\n"));
        client->requestStop();
        if (!client->wait(1500)) {
            client->terminate();
            client->wait(500);
        }
        delete client;
    }
}

void ChargeProtocolPage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ------------------------------------------------------------ 左侧连接方式导航
    auto *nav = new QWidget(this);
    nav->setFixedWidth(196);
    auto *navLayout = new QVBoxLayout(nav);
    navLayout->setContentsMargins(16, 10, 12, 16);
    navLayout->setSpacing(4);

    const struct
    {
        Mode mode;
        QString icon;
        QString title;
    } entries[] = {
        {Mode::Cdc, QStringLiteral("plug"), QStringLiteral("CDC 串口")},
        {Mode::Usb3, QStringLiteral("zap"), QStringLiteral("USB3 设备")},
    };

    for (const auto &entry : entries) {
        auto *item = new SidebarItem(QStringLiteral("charge-mode-%1").arg(int(entry.mode)),
                                     entry.icon, entry.title, nav);
        const Mode mode = entry.mode;
        connect(item, &QAbstractButton::clicked, this, [this, mode]() { selectMode(mode); });
        navLayout->addWidget(item);
        m_modeNav.append(item);
    }
    navLayout->addStretch(1);
    root->addWidget(nav);

    // ------------------------------------------------------------ 右侧内容区
    auto *content = new QWidget(this);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(metrics.pagePadding - 8, 8, metrics.pagePadding, 16);
    contentLayout->setSpacing(12);

    contentLayout->addWidget(buildConnectionBar(content));
    contentLayout->addWidget(buildTabBar(content));

    m_stack = new QStackedWidget(content);
    m_stack->setObjectName(QStringLiteral("chargeStack"));
    m_stack->addWidget(buildProtocolTab());
    m_stack->addWidget(buildWaveTab());
    m_stack->addWidget(buildLogTab());
    contentLayout->addWidget(m_stack, 1);
    root->addWidget(content, 1);

    if (m_protocolScroll)
        m_protocolScroll->viewport()->installEventFilter(this);

    selectTab(int(Tab::Protocol));
    updateModeUi();
    refreshSerialPorts();
}

QLabel *ChargeProtocolPage::makeLabel(const QString &text, int pixelSize, QFont::Weight weight,
                                      Role role, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setFont(uiFont(pixelSize, weight));
    m_labels.append(LabelRef{label, role});
    return label;
}

QWidget *ChargeProtocolPage::buildConnectionBar(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(16);
    card->setContentMargins(QMargins(16, 10, 16, 10));
    card->setSpacing(0);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(12);

    m_deviceBadge = new QLabel(card);
    m_deviceBadge->setFixedSize(36, 36);
    m_deviceBadge->setAlignment(Qt::AlignCenter);
    row->addWidget(m_deviceBadge);

    auto *titleColumn = new QVBoxLayout;
    titleColumn->setContentsMargins(0, 0, 0, 0);
    titleColumn->setSpacing(1);
    m_deviceTitle = makeLabel(QStringLiteral("CDC 虚拟串口"), 13, QFont::DemiBold, Role::Text, card);
    titleColumn->addWidget(m_deviceTitle);
    m_statusLabel = makeLabel(QStringLiteral("未连接"), 11, QFont::Normal, Role::Muted, card);
    m_statusLabel->setMinimumWidth(0);
    titleColumn->addWidget(m_statusLabel);
    row->addLayout(titleColumn, 1);

    m_usb3Controls = new QWidget(card);
    auto *usb3Row = new QHBoxLayout(m_usb3Controls);
    usb3Row->setContentsMargins(0, 0, 0, 0);
    usb3Row->setSpacing(8);
    usb3Row->addWidget(makeLabel(QStringLiteral("设备序号"), 11, QFont::Normal, Role::Muted,
                                 m_usb3Controls));
    m_deviceIndex = new QSpinBox(m_usb3Controls);
    m_deviceIndex->setRange(0, 15);
    m_deviceIndex->setValue(0);
    m_deviceIndex->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_deviceIndex->setAlignment(Qt::AlignCenter);
    m_deviceIndex->setFixedSize(62, 32);
    m_deviceIndex->setToolTip(QStringLiteral("CH375DLL 设备序号"));
    usb3Row->addWidget(m_deviceIndex);
    row->addWidget(m_usb3Controls);

    m_cdcControls = new QWidget(card);
    auto *cdcRow = new QHBoxLayout(m_cdcControls);
    cdcRow->setContentsMargins(0, 0, 0, 0);
    cdcRow->setSpacing(8);
    cdcRow->addWidget(makeLabel(QStringLiteral("串口"), 11, QFont::Normal, Role::Muted,
                                m_cdcControls));
    m_serialPortCombo = new QComboBox(m_cdcControls);
    m_serialPortCombo->setMinimumWidth(200);
    m_serialPortCombo->setFixedHeight(32);
    m_serialPortCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_serialPortCombo->setMinimumContentsLength(18);
    m_serialPortCombo->setToolTip(QStringLiteral("选择 USB CDC 虚拟串口，默认 115200 8N1"));
    cdcRow->addWidget(m_serialPortCombo);

    m_refreshPortsButton = new PillButton(QStringLiteral("刷新"), QStringLiteral("refresh"),
                                          m_cdcControls);
    m_refreshPortsButton->setVariant(PillButton::Variant::Outline);
    m_refreshPortsButton->setPill(false);
    m_refreshPortsButton->setTextPixelSize(11);
    m_refreshPortsButton->setIconSize(13);
    m_refreshPortsButton->setFixedHeight(32);
    m_refreshPortsButton->setMinimumWidth(70);
    connect(m_refreshPortsButton, &QAbstractButton::clicked, this,
            &ChargeProtocolPage::refreshSerialPorts);
    cdcRow->addWidget(m_refreshPortsButton);
    row->addWidget(m_cdcControls);

    m_connectButton = new PillButton(QStringLiteral("连接设备"), QStringLiteral("zap"), card);
    m_connectButton->setVariant(PillButton::Variant::Primary);
    m_connectButton->setTextPixelSize(12);
    m_connectButton->setIconSize(15);
    m_connectButton->setFixedHeight(36);
    m_connectButton->setMinimumWidth(112);
    connect(m_connectButton, &QAbstractButton::clicked, this, [this]() {
        if (hasClient())
            disconnectDevice();
        else
            connectDevice();
    });
    row->addWidget(m_connectButton);

    card->body()->addLayout(row);
    return card;
}

QWidget *ChargeProtocolPage::buildTabBar(QWidget *parent)
{
    auto *bar = new QWidget(parent);
    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);

    const struct
    {
        const char *title;
        const char *icon;
    } tabs[] = {
        {"协议测试", "zap"},
        {"电压波形", "activity"},
        {"运行日志", "terminal"},
    };

    for (int i = 0; i < 3; ++i) {
        auto *button = new PillButton(QString::fromUtf8(tabs[i].title), QString::fromLatin1(tabs[i].icon),
                                       bar);
        button->setPill(false);
        button->setTextPixelSize(12);
        button->setIconSize(16);
        button->setMinimumWidth(118);
        button->setFixedHeight(38);
        connect(button, &QAbstractButton::clicked, this, [this, i]() { selectTab(i); });
        row->addWidget(button);
        m_tabButtons.append(button);
    }
    row->addStretch(1);
    return bar;
}

QWidget *ChargeProtocolPage::buildProtocolTab()
{
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->viewport()->setAutoFillBackground(false);
    m_protocolScroll = scroll;

    auto *content = new QWidget(scroll);
    m_protocolGrid = new QGridLayout(content);
    m_protocolGrid->setContentsMargins(0, 0, 4, 4);
    m_protocolGrid->setHorizontalSpacing(14);
    m_protocolGrid->setVerticalSpacing(12);

    auto *listCard = buildProtocolListCard(content);
    m_protocolGrid->addWidget(listCard, 0, 0);

    m_protocolRightPane = new QWidget(content);
    auto *rightLayout = new QVBoxLayout(m_protocolRightPane);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(12);
    rightLayout->addWidget(buildParameterCard(m_protocolRightPane));
    rightLayout->addWidget(buildCustomCard(m_protocolRightPane));
    rightLayout->addWidget(buildPreviewCard(m_protocolRightPane), 1);
    m_protocolGrid->addWidget(m_protocolRightPane, 0, 1);
    m_protocolGrid->setColumnStretch(0, 1);
    m_protocolGrid->setColumnStretch(1, 0);
    m_protocolRightPane->setFixedWidth(368);

    scroll->setWidget(content);
    return scroll;
}

QWidget *ChargeProtocolPage::buildProtocolListCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(18);
    card->setContentMargins(QMargins(20, 16, 20, 18));
    card->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("协议测试"), 16, QFont::Bold, Role::Text, card));
    header->addStretch(1);
    header->addWidget(makeLabel(QStringLiteral("点击卡片发送命令"), 11, QFont::Normal, Role::Faint,
                                 card));
    card->body()->addLayout(header);

    auto createTile = [this, card](const QString &title, const QString &subtitle,
                                   const QString &icon, const QString &command,
                                   bool highlighted) -> ActionTile * {
        auto *tile = new ActionTile(title, subtitle, icon, highlighted, card);
        tile->setToolTip(QStringLiteral("%1\n发送命令：%2").arg(subtitle, command));
        connect(tile, &QAbstractButton::clicked, this, [this, command]() { sendCommandLine(command); });
        return tile;
    };

    auto createGrid = [](QWidget *owner) {
        auto *grid = new QGridLayout;
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(10);
        for (int c = 0; c < 12; ++c)
            grid->setColumnStretch(c, 1);
        Q_UNUSED(owner)
        return grid;
    };

    auto addSection = [this, card](const QString &title, QLayout *gridLayout) {
        auto *section = new QVBoxLayout;
        section->setContentsMargins(0, 0, 0, 0);
        section->setSpacing(8);
        section->addWidget(makeLabel(title, 11, QFont::DemiBold, Role::Faint, card));
        section->addLayout(gridLayout);
        card->body()->addLayout(section);
    };

    // ------------------------------------------------------------ 常用操作
    auto *commonGrid = createGrid(card);
    commonGrid->addWidget(createTile(QStringLiteral("扫描全部协议"),
                                     QStringLiteral("自动探测并汇总结果"), QStringLiteral("zap"),
                                     QStringLiteral("scan"), true),
                          0, 0, 1, 3);
    commonGrid->addWidget(createTile(QStringLiteral("读取能力"),
                                     QStringLiteral("cap · 查询当前档位"),
                                     QStringLiteral("layers"), QStringLiteral("cap"), false),
                          0, 3, 1, 3);
    commonGrid->addWidget(createTile(QStringLiteral("停止探测"),
                                     QStringLiteral("stop · 中止当前测试"),
                                     QStringLiteral("stop"), QStringLiteral("stop"), false),
                          0, 6, 1, 3);
    commonGrid->addWidget(createTile(QStringLiteral("命令帮助"),
                                     QStringLiteral("help · 查看命令列表"),
                                     QStringLiteral("terminal"), QStringLiteral("help"), false),
                          0, 9, 1, 3);
    addSection(QStringLiteral("常用操作"), commonGrid);

    // ------------------------------------------------------------ 快充协议
    auto *protocolGrid = createGrid(card);
    protocolGrid->addWidget(createTile(QStringLiteral("PD"), QStringLiteral("USB Power Delivery"),
                                       QString(), QStringLiteral("pd"), false),
                            0, 0, 1, 3);
    protocolGrid->addWidget(createTile(QStringLiteral("UFCS"), QStringLiteral("融合快充规范"),
                                       QString(), QStringLiteral("ufcs"), false),
                            0, 3, 1, 3);
    protocolGrid->addWidget(createTile(QStringLiteral("QC"), QStringLiteral("Quick Charge"),
                                       QString(), QStringLiteral("qc"), false),
                            0, 6, 1, 3);
    protocolGrid->addWidget(createTile(QStringLiteral("AFC"), QStringLiteral("三星自适应快充"),
                                       QString(), QStringLiteral("afc"), false),
                            0, 9, 1, 3);
    protocolGrid->addWidget(createTile(QStringLiteral("FCP"), QStringLiteral("华为快充"),
                                       QString(), QStringLiteral("fcp"), false),
                            1, 0, 1, 4);
    protocolGrid->addWidget(createTile(QStringLiteral("SCP"), QStringLiteral("华为超级快充"),
                                       QString(), QStringLiteral("scp"), false),
                            1, 4, 1, 4);
    protocolGrid->addWidget(createTile(QStringLiteral("SFCP"), QStringLiteral("超级快充协议"),
                                       QString(), QStringLiteral("sfcp"), false),
                            1, 8, 1, 4);
    addSection(QStringLiteral("快充协议"), protocolGrid);

    // ------------------------------------------------------------ 端口识别
    auto *portGrid = createGrid(card);
    portGrid->addWidget(createTile(QStringLiteral("DCP"), QStringLiteral("BC1.2 专用充电端口"),
                                   QStringLiteral("plug"), QStringLiteral("dcp"), false),
                        0, 0, 1, 6);
    portGrid->addWidget(createTile(QStringLiteral("Apple"), QStringLiteral("Apple 2.4A 识别"),
                                   QStringLiteral("plug"), QStringLiteral("apple"), false),
                        0, 6, 1, 6);
    addSection(QStringLiteral("端口识别"), portGrid);

    auto *hint = makeLabel(QStringLiteral("命令通过 USB CDC 虚拟串口发送，设备回显可在“运行日志”中查看。"),
                           11, QFont::Normal, Role::Faint, card);
    hint->setWordWrap(true);
    m_transportHintLabel = hint;
    card->body()->addWidget(hint);

    return card;
}

QWidget *ChargeProtocolPage::buildParameterCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(18);
    card->setContentMargins(QMargins(18, 14, 18, 16));
    card->setSpacing(10);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("参数调节"), 14, QFont::DemiBold, Role::Text, card));
    header->addStretch(1);
    header->addWidget(makeLabel(QStringLiteral("fix / adj"), 11, QFont::Normal, Role::Faint, card));
    card->body()->addLayout(header);

    auto *fixRow = new QHBoxLayout;
    fixRow->setContentsMargins(0, 0, 0, 0);
    fixRow->setSpacing(8);
    auto *fixLabel = makeLabel(QStringLiteral("fix"), 12, QFont::DemiBold, Role::Muted, card);
    fixLabel->setFixedWidth(28);
    fixRow->addWidget(fixLabel);
    m_fixIndex = new QSpinBox(card);
    m_fixIndex->setRange(0, 13);
    m_fixIndex->setValue(0);
    m_fixIndex->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_fixIndex->setAlignment(Qt::AlignCenter);
    m_fixIndex->setFixedSize(72, 32);
    m_fixIndex->setToolTip(QStringLiteral("fix 档位（0-13）"));
    fixRow->addWidget(m_fixIndex);
    fixRow->addWidget(makeLabel(QStringLiteral("档位"), 11, QFont::Normal, Role::Faint, card));
    fixRow->addStretch(1);
    m_fixButton = new PillButton(QStringLiteral("发送 fix"), QString(), card);
    m_fixButton->setVariant(PillButton::Variant::Outline);
    m_fixButton->setPill(false);
    m_fixButton->setTextPixelSize(11);
    m_fixButton->setFixedHeight(32);
    m_fixButton->setMinimumWidth(92);
    connect(m_fixButton, &QAbstractButton::clicked, this, [this]() {
        sendCommandLine(QStringLiteral("fix %1").arg(m_fixIndex->value()));
    });
    fixRow->addWidget(m_fixButton);
    card->body()->addLayout(fixRow);

    auto *adjRow = new QHBoxLayout;
    adjRow->setContentsMargins(0, 0, 0, 0);
    adjRow->setSpacing(8);
    auto *adjLabel = makeLabel(QStringLiteral("adj"), 12, QFont::DemiBold, Role::Muted, card);
    adjLabel->setFixedWidth(28);
    adjRow->addWidget(adjLabel);
    m_adjDir = new QComboBox(card);
    m_adjDir->addItem(QStringLiteral("加 (1)"), 1);
    m_adjDir->addItem(QStringLiteral("减 (0)"), 0);
    m_adjDir->setFixedHeight(32);
    m_adjDir->setMinimumWidth(82);
    m_adjDir->setToolTip(QStringLiteral("adj 方向：1 增加 / 0 减少"));
    adjRow->addWidget(m_adjDir, 1);
    m_adjMv = new QSpinBox(card);
    m_adjMv->setRange(10, 5000);
    m_adjMv->setSingleStep(10);
    m_adjMv->setValue(100);
    m_adjMv->setSuffix(QStringLiteral(" mV"));
    m_adjMv->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_adjMv->setFixedHeight(32);
    m_adjMv->setMinimumWidth(98);
    m_adjMv->setToolTip(QStringLiteral("adj 调节电压，单位 mV"));
    adjRow->addWidget(m_adjMv, 1);
    m_adjButton = new PillButton(QStringLiteral("发送 adj"), QString(), card);
    m_adjButton->setVariant(PillButton::Variant::Outline);
    m_adjButton->setPill(false);
    m_adjButton->setTextPixelSize(11);
    m_adjButton->setFixedHeight(32);
    m_adjButton->setMinimumWidth(92);
    connect(m_adjButton, &QAbstractButton::clicked, this, [this]() {
        sendCommandLine(QStringLiteral("adj %1 %2")
                            .arg(m_adjDir->currentData().toInt())
                            .arg(m_adjMv->value()));
    });
    adjRow->addWidget(m_adjButton);
    card->body()->addLayout(adjRow);

    return card;
}

QWidget *ChargeProtocolPage::buildCustomCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(18);
    card->setContentMargins(QMargins(18, 14, 18, 16));
    card->setSpacing(10);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("自定义命令"), 14, QFont::DemiBold, Role::Text, card));
    header->addStretch(1);
    header->addWidget(makeLabel(QStringLiteral("最长 127 字符"), 11, QFont::Normal, Role::Faint, card));
    card->body()->addLayout(header);

    auto *inputRow = new QHBoxLayout;
    inputRow->setContentsMargins(0, 0, 0, 0);
    inputRow->setSpacing(8);
    m_customEdit = new QLineEdit(card);
    m_customEdit->setPlaceholderText(QStringLiteral("例如：sfcp test / cap"));
    m_customEdit->setMaxLength(127);
    m_customEdit->setFixedHeight(34);
    connect(m_customEdit, &QLineEdit::returnPressed, this, &ChargeProtocolPage::sendCustomCommand);
    inputRow->addWidget(m_customEdit, 1);
    m_sendButton = new PillButton(QStringLiteral("发送"), QStringLiteral("chevron-right"), card);
    m_sendButton->setVariant(PillButton::Variant::Primary);
    m_sendButton->setTextPixelSize(12);
    m_sendButton->setIconSize(14);
    m_sendButton->setFixedHeight(34);
    m_sendButton->setMinimumWidth(84);
    connect(m_sendButton, &QAbstractButton::clicked, this, &ChargeProtocolPage::sendCustomCommand);
    inputRow->addWidget(m_sendButton);
    card->body()->addLayout(inputRow);

    auto *hint = makeLabel(QStringLiteral("按 Enter 直接发送，回显显示在“最近输出”和运行日志中。"), 11,
                           QFont::Normal, Role::Faint, card);
    hint->setWordWrap(true);
    card->body()->addWidget(hint);

    return card;
}

QWidget *ChargeProtocolPage::buildPreviewCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(18);
    card->setContentMargins(QMargins(16, 12, 16, 14));
    card->setSpacing(8);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("最近输出"), 14, QFont::DemiBold, Role::Text, card));
    header->addStretch(1);
    auto *viewLogButton = new PillButton(QStringLiteral("查看日志"), QString(), card);
    viewLogButton->setVariant(PillButton::Variant::Ghost);
    viewLogButton->setPill(false);
    viewLogButton->setTextPixelSize(11);
    viewLogButton->setFixedHeight(28);
    connect(viewLogButton, &QAbstractButton::clicked, this, [this]() { selectTab(int(Tab::Log)); });
    header->addWidget(viewLogButton);
    card->body()->addLayout(header);

    m_logPreview = new QPlainTextEdit(card);
    m_logPreview->setObjectName(QStringLiteral("chargePreview"));
    m_logPreview->setReadOnly(true);
    m_logPreview->setMaximumBlockCount(80);
    m_logPreview->setFont(uiFont(11));
    m_logPreview->setPlaceholderText(QStringLiteral("发送命令后显示设备回显"));
    m_logPreview->setMinimumHeight(110);
    card->body()->addWidget(m_logPreview, 1);

    return card;
}

QWidget *ChargeProtocolPage::buildWaveTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    auto *toolbar = new QHBoxLayout;
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->setSpacing(8);
    toolbar->addWidget(makeLabel(QStringLiteral("波形分组"), 12, QFont::DemiBold, Role::Muted, page));

    const struct
    {
        const char *name;
        int group;
    } groups[] = {
        {"VBUS", kWaveGroupVbus},
        {"CC1 + CC2", kWaveGroupCc},
        {"D+ + D-", kWaveGroupDpdm},
    };
    for (const auto &item : groups) {
        auto *button = new PillButton(QString::fromUtf8(item.name), QString(), page);
        button->setVariant(PillButton::Variant::Soft);
        button->setPill(false);
        button->setTextPixelSize(12);
        button->setMinimumHeight(38);
        button->setMinimumWidth(112);
        const int group = item.group;
        connect(button, &QAbstractButton::clicked, this, [this, group]() { setWaveGroup(group); });
        toolbar->addWidget(button);
        m_groupButtons.append(button);
    }

    toolbar->addStretch(1);
    m_waveStatusLabel = makeLabel(QStringLiteral("未选择分组"), 12, QFont::DemiBold, Role::Muted, page);
    toolbar->addWidget(m_waveStatusLabel);

    m_stopWaveButton = new PillButton(QStringLiteral("停止波形"), QStringLiteral("stop"), page);
    m_stopWaveButton->setVariant(PillButton::Variant::Outline);
    m_stopWaveButton->setPill(false);
    m_stopWaveButton->setTextPixelSize(12);
    m_stopWaveButton->setIconSize(14);
    m_stopWaveButton->setMinimumHeight(38);
    m_stopWaveButton->setMinimumWidth(112);
    m_stopWaveButton->setToolTip(QStringLiteral("停止波形上传（当前无采集时无操作）"));
    connect(m_stopWaveButton, &QAbstractButton::clicked, this, &ChargeProtocolPage::stopWave);
    toolbar->addWidget(m_stopWaveButton);
    layout->addLayout(toolbar);

    auto *bodyRow = new QHBoxLayout;
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->setSpacing(14);

    auto *plotCard = new GlassCard(page);
    plotCard->setRadius(18);
    plotCard->setContentMargins(QMargins(16, 14, 16, 14));
    plotCard->setSpacing(10);

    auto *plotHeader = new QHBoxLayout;
    plotHeader->setContentsMargins(0, 0, 0, 0);
    plotHeader->setSpacing(8);
    plotHeader->addWidget(makeLabel(QStringLiteral("实时电压曲线"), 15, QFont::Bold, Role::Text,
                                     plotCard));
    plotHeader->addStretch(1);
    m_plotSubtitleLabel = makeLabel(QStringLiteral("200 Hz · 6 s 窗口 · mV"), 11, QFont::Normal,
                                     Role::Faint, plotCard);
    plotHeader->addWidget(m_plotSubtitleLabel);
    plotCard->body()->addLayout(plotHeader);

    auto *zoomRow = new QHBoxLayout;
    zoomRow->setContentsMargins(0, 0, 0, 0);
    zoomRow->setSpacing(6);
    auto makeZoomButton = [plotCard](const QString &text, const QString &tooltip) {
        auto *button = new PillButton(text, QString(), plotCard);
        button->setVariant(PillButton::Variant::Outline);
        button->setPill(false);
        button->setTextPixelSize(11);
        button->setFixedHeight(28);
        button->setMinimumWidth(54);
        button->setToolTip(tooltip);
        return button;
    };
    zoomRow->addWidget(makeLabel(QStringLiteral("缩放轴"), 11, QFont::DemiBold, Role::Muted,
                                 plotCard));
    m_zoomXAxisButton =
        makeZoomButton(QStringLiteral("X 轴"), QStringLiteral("选中 X 轴：按住 Ctrl 滚动滚轮缩放时间轴"));
    m_zoomYAxisButton = makeZoomButton(
        QStringLiteral("Y 轴"), QStringLiteral("选中 Y 轴：按住 Ctrl 滚动滚轮缩放电压轴，可缩小至 5V/格"));
    zoomRow->addWidget(m_zoomXAxisButton);
    zoomRow->addWidget(m_zoomYAxisButton);
    zoomRow->addSpacing(4);
    m_zoomResetButton = makeZoomButton(QStringLiteral("重置"), QStringLiteral("恢复默认 6 秒窗口与自动 Y 轴范围"));
    m_zoomResetButton->setMinimumWidth(52);
    zoomRow->addWidget(m_zoomResetButton);
    zoomRow->addStretch(1);
    zoomRow->addWidget(makeLabel(QStringLiteral("Ctrl + 滚轮缩放所选轴 · 双击重置"), 11,
                                 QFont::Normal, Role::Muted, plotCard));
    zoomRow->addSpacing(8);
    m_zoomStateLabel = makeLabel(QStringLiteral("X 1× · Y 1×"), 11, QFont::Normal, Role::Muted, plotCard);
    zoomRow->addWidget(m_zoomStateLabel);
    plotCard->body()->addLayout(zoomRow);

    m_plot = new ChargeWavePlot(plotCard);
    m_plot->setMaxPoints(4800);
    m_plot->setPeriodMs(5);
    m_plot->setToolTip(
        QStringLiteral("选中 X 轴或 Y 轴后，按住 Ctrl 滚动滚轮缩放所选轴 · 双击重置缩放"));
    m_plot->setPlaceholder(wavePlaceholder());
    connect(m_plot, &ChargeWavePlot::zoomChanged, this, &ChargeProtocolPage::updateZoomUi);
    connect(m_zoomXAxisButton, &QAbstractButton::clicked, this, [this]() { selectZoomAxis(false); });
    connect(m_zoomYAxisButton, &QAbstractButton::clicked, this, [this]() { selectZoomAxis(true); });
    connect(m_zoomResetButton, &QAbstractButton::clicked, this, [this]() {
        if (m_plot)
            m_plot->resetZoom();
    });
    selectZoomAxis(false);
    plotCard->body()->addWidget(m_plot, 1);

    m_waveHintLabel = makeLabel(QString(), 11, QFont::Normal, Role::Faint, plotCard);
    m_waveHintLabel->setWordWrap(true);
    plotCard->body()->addWidget(m_waveHintLabel);
    updateWaveHint(0);

    bodyRow->addWidget(plotCard, 1);

    auto *sidePane = new QWidget(page);
    sidePane->setFixedWidth(272);
    auto *sideLayout = new QVBoxLayout(sidePane);
    sideLayout->setContentsMargins(0, 0, 0, 0);
    sideLayout->setSpacing(12);
    sideLayout->addWidget(buildValueCard(sidePane));
    sideLayout->addWidget(buildStatusCard(sidePane));
    sideLayout->addStretch(1);
    bodyRow->addWidget(sidePane);

    layout->addLayout(bodyRow, 1);
    return page;
}

QWidget *ChargeProtocolPage::buildValueCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(18);
    card->setContentMargins(QMargins(18, 14, 18, 16));
    card->setSpacing(10);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("当前电压"), 14, QFont::DemiBold, Role::Text, card));
    header->addStretch(1);
    header->addWidget(makeLabel(QStringLiteral("mV"), 11, QFont::Normal, Role::Faint, card));
    card->body()->addLayout(header);

    m_valueEmptyLabel = makeLabel(QStringLiteral("选择分组后显示最新电压"), 11, QFont::Normal,
                                   Role::Faint, card);
    m_valueEmptyLabel->setWordWrap(true);
    card->body()->addWidget(m_valueEmptyLabel);

    for (int i = 0; i < 2; ++i) {
        auto *container = new QWidget(card);
        auto *vbox = new QVBoxLayout(container);
        vbox->setContentsMargins(0, 0, 0, 0);
        vbox->setSpacing(0);

        auto *topRow = new QHBoxLayout;
        topRow->setContentsMargins(0, 0, 0, 0);
        topRow->setSpacing(6);
        auto *dot = new QLabel(QStringLiteral("●"), container);
        dot->setFont(uiFont(10));
        dot->setFixedWidth(12);
        dot->setAlignment(Qt::AlignCenter);
        auto *name = makeLabel(QStringLiteral("—"), 12, QFont::DemiBold, Role::Muted, container);
        topRow->addWidget(dot);
        topRow->addWidget(name);
        topRow->addStretch(1);
        vbox->addLayout(topRow);

        auto *valueRow = new QHBoxLayout;
        valueRow->setContentsMargins(0, 0, 0, 0);
        valueRow->setSpacing(6);
        auto *value = makeLabel(QStringLiteral("--"), 28, QFont::Bold, Role::Text, container);
        auto *unit = makeLabel(QStringLiteral("mV"), 11, QFont::Normal, Role::Muted, container);
        valueRow->addWidget(value);
        valueRow->addWidget(unit, 0, Qt::AlignBottom);
        valueRow->addStretch(1);
        vbox->addLayout(valueRow);

        container->setVisible(false);
        card->body()->addWidget(container);
        m_channels.append(ChannelWidgets{container, dot, name, value});
    }

    return card;
}

QWidget *ChargeProtocolPage::buildStatusCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(18);
    card->setContentMargins(QMargins(18, 14, 18, 16));
    card->setSpacing(10);

    card->body()->addWidget(makeLabel(QStringLiteral("采集状态"), 14, QFont::DemiBold, Role::Text, card));

    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);

    int row = 0;
    auto addRow = [this, card, grid, &row](const QString &key, const QString &initial,
                                          QLabel *&valueLabel) {
        grid->addWidget(makeLabel(key, 11, QFont::Normal, Role::Muted, card), row, 0);
        valueLabel = makeLabel(initial, 11, QFont::DemiBold, Role::Text, card);
        valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(valueLabel, row, 1);
        ++row;
    };
    addRow(QStringLiteral("采样周期"), QStringLiteral("5 ms · 200 Hz"), m_rateLabel);
    addRow(QStringLiteral("窗口点数"), QStringLiteral("0 / 1200"), m_pointsLabel);
    addRow(QStringLiteral("帧序号"), QStringLiteral("--"), m_seqLabel);
    addRow(QStringLiteral("丢帧"), QStringLiteral("0"), m_droppedLabel);

    card->body()->addLayout(grid);
    return card;
}

QWidget *ChargeProtocolPage::buildLogTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *card = new GlassCard(page);
    card->setRadius(18);
    card->setContentMargins(QMargins(20, 16, 20, 18));
    card->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("运行日志"), 16, QFont::Bold, Role::Text, card));
    header->addWidget(makeLabel(QStringLiteral("设备输出与发送命令回显"), 11, QFont::Normal,
                                Role::Faint, card));
    header->addStretch(1);

    auto *copyButton = new PillButton(QStringLiteral("复制全部"), QStringLiteral("copy"), card);
    copyButton->setVariant(PillButton::Variant::Ghost);
    copyButton->setPill(false);
    copyButton->setTextPixelSize(11);
    copyButton->setIconSize(14);
    copyButton->setFixedHeight(32);
    connect(copyButton, &QAbstractButton::clicked, this, [this]() {
        if (m_logView)
            QGuiApplication::clipboard()->setText(m_logView->toPlainText());
    });
    header->addWidget(copyButton);

    auto *clearButton = new PillButton(QStringLiteral("清空"), QString(), card);
    clearButton->setVariant(PillButton::Variant::Ghost);
    clearButton->setPill(false);
    clearButton->setTextPixelSize(11);
    clearButton->setFixedHeight(32);
    connect(clearButton, &QAbstractButton::clicked, this, [this]() {
        if (m_logView)
            m_logView->clear();
        if (m_logPreview)
            m_logPreview->clear();
    });
    header->addWidget(clearButton);
    card->body()->addLayout(header);

    m_logView = new QPlainTextEdit(card);
    m_logView->setObjectName(QStringLiteral("chargeLog"));
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(2000);
    m_logView->setFont(uiFont(12));
    m_logView->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_logView->setPlaceholderText(QStringLiteral("连接 CDC 虚拟串口后，这里显示设备日志与命令回显"));
    card->body()->addWidget(m_logView, 1);

    layout->addWidget(card, 1);
    return page;
}

void ChargeProtocolPage::selectTab(int index)
{
    if (index < 0 || index >= m_tabButtons.size())
        return;
    m_currentTab = index;
    for (int i = 0; i < m_tabButtons.size(); ++i) {
        m_tabButtons[i]->setVariant(i == index ? PillButton::Variant::Primary
                                               : PillButton::Variant::Soft);
    }
    if (m_stack)
        m_stack->setCurrentIndex(index);
    if (index == int(Tab::Log) && m_logView) {
        m_logView->moveCursor(QTextCursor::End);
        m_logView->ensureCursorVisible();
    }
}

void ChargeProtocolPage::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();

    // 先应用样式表：stylesheets 会重新 polish 子控件并影响调色板继承，之后再写标签调色板
    setStyleSheet(QStringLiteral(
                      "QLineEdit, QSpinBox, QComboBox {"
                      " background-color: %1; border: 1px solid %2; border-radius: 9px;"
                      " padding: 4px 8px; color: %3; selection-background-color: %4;"
                      " selection-color: %5; }"
                      "QLineEdit:hover, QSpinBox:hover, QComboBox:hover { border-color: %6; }"
                      "QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border-color: %4; }"
                      "QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled { color: %8; }"
                      "QSpinBox::up-button, QSpinBox::down-button { width: 0px; border: none;"
                      " background: transparent; }"
                      "QComboBox::drop-down { border: none; width: 22px; }"
                      "QComboBox QAbstractItemView { background-color: %7; border: 1px solid %2;"
                      " outline: none; padding: 4px; color: %3; }"
                      "QComboBox QAbstractItemView::item { padding: 6px 10px; border-radius: 6px;"
                      " color: %3; }"
                      "QComboBox QAbstractItemView::item:selected { background-color: %9;"
                      " color: %3; }"
                      "QPlainTextEdit#chargeLog, QPlainTextEdit#chargePreview {"
                      " background-color: %7; border: 1px solid %2; border-radius: 10px;"
                      " padding: 8px; color: %3; selection-background-color: %4;"
                      " selection-color: %5; }")
                      .arg(palette.surfaceSunken.name(QColor::HexArgb),
                           palette.border.name(QColor::HexArgb),
                           palette.text.name(QColor::HexRgb),
                           palette.accent.name(QColor::HexRgb),
                           palette.onAccent.name(QColor::HexRgb),
                           palette.borderStrong.name(QColor::HexArgb),
                           palette.windowAlt.name(QColor::HexRgb),
                           Theme::blend(palette.textMuted, palette.text, 0.12).name(QColor::HexRgb),
                           palette.accentSoft.name(QColor::HexArgb)));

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
        const QString iconName = m_mode == Mode::Cdc ? QStringLiteral("plug")
                                                     : QStringLiteral("zap");
        m_deviceBadge->setPixmap(icons::pixmap(iconName, palette.accent, 19));
        m_deviceBadge->setStyleSheet(
            QStringLiteral("QLabel { background-color: %1; border-radius: 10px; }")
                .arg(palette.accentSoft.name(QColor::HexArgb)));
    }

    const QColor placeholderColor = Theme::blend(palette.textMuted, palette.text, 0.18);
    for (QWidget *edit : {static_cast<QWidget *>(m_customEdit), static_cast<QWidget *>(m_logView),
                           static_cast<QWidget *>(m_logPreview)}) {
        if (!edit)
            continue;
        QPalette editPalette = edit->palette();
        editPalette.setColor(QPalette::PlaceholderText, placeholderColor);
        edit->setPalette(editPalette);
    }

    updateStatusColor();
    updateWaveStatusColor();
    refreshChannelColors();
    updateZoomUi();
}

void ChargeProtocolPage::updateStatusColor()
{
    if (!m_statusLabel)
        return;

    const Palette &palette = Theme::instance().palette();
    QColor color = palette.textMuted;
    if (m_statusError)
        color = palette.danger;
    else if (m_connected)
        color = palette.success;
    else if (m_connecting)
        color = palette.warning;

    QPalette labelPalette = m_statusLabel->palette();
    labelPalette.setColor(QPalette::WindowText, color);
    m_statusLabel->setPalette(labelPalette);
    m_statusLabel->setText(QStringLiteral("● %1").arg(m_statusText));
    m_statusLabel->setToolTip(m_statusText);
}

void ChargeProtocolPage::updateWaveStatusColor()
{
    if (!m_waveStatusLabel)
        return;

    const Palette &palette = Theme::instance().palette();
    QColor color = palette.textMuted;
    switch (m_waveStatus) {
    case WaveStatus::Waiting:
        color = palette.warning;
        break;
    case WaveStatus::Streaming:
        color = palette.success;
        break;
    case WaveStatus::Idle:
    case WaveStatus::Stopped:
    default:
        color = palette.textMuted;
        break;
    }

    QPalette labelPalette = m_waveStatusLabel->palette();
    labelPalette.setColor(QPalette::WindowText, color);
    m_waveStatusLabel->setPalette(labelPalette);
    m_waveStatusLabel->setText(QStringLiteral("● %1").arg(m_waveStatusText));
}

void ChargeProtocolPage::setWaveStatus(WaveStatus status, const QString &text)
{
    if (m_waveStatus == status && m_waveStatusText == text)
        return;
    m_waveStatus = status;
    m_waveStatusText = text;
    updateWaveStatusColor();
}

void ChargeProtocolPage::updateGroupButtons()
{
    for (int i = 0; i < m_groupButtons.size(); ++i) {
        const int group = i + 1;
        m_groupButtons[i]->setVariant(group == m_activeGroup ? PillButton::Variant::Primary
                                                             : PillButton::Variant::Soft);
    }
    if (m_stopWaveButton)
        m_stopWaveButton->setEnabled(true);
}

void ChargeProtocolPage::selectZoomAxis(bool yAxis)
{
    if (m_plot)
        m_plot->setZoomAxis(yAxis ? ChargeWavePlot::ZoomAxis::Y : ChargeWavePlot::ZoomAxis::X);
    if (m_zoomXAxisButton)
        m_zoomXAxisButton->setVariant(yAxis ? PillButton::Variant::Outline : PillButton::Variant::Primary);
    if (m_zoomYAxisButton)
        m_zoomYAxisButton->setVariant(yAxis ? PillButton::Variant::Primary : PillButton::Variant::Outline);
}

void ChargeProtocolPage::updatePlotSubtitle()
{
    if (!m_plotSubtitleLabel || !m_plot)
        return;
    const int hz = qMax(1, int(qRound(1000.0 / double(m_periodMs))));
    const double windowSeconds = m_plot->visiblePoints() * double(m_periodMs) / 1000.0;
    m_plotSubtitleLabel->setText(QStringLiteral("%1 Hz · %2 s 窗口 · mV")
                                     .arg(hz)
                                     .arg(QString::number(windowSeconds, 'g', 3)));
}

void ChargeProtocolPage::updateZoomUi()
{
    if (!m_plot)
        return;
    if (m_zoomStateLabel) {
        m_zoomStateLabel->setText(QStringLiteral("X %1× · Y %2×")
                                      .arg(formatZoomFactor(m_plot->zoomX()),
                                           formatZoomFactor(m_plot->zoomY())));
    }
    if (m_pointsLabel) {
        m_pointsLabel->setText(QStringLiteral("%1 / %2")
                                   .arg(qMin(m_plot->sampleCount(), m_plot->visiblePoints()))
                                   .arg(m_plot->visiblePoints()));
    }
    updatePlotSubtitle();
}

void ChargeProtocolPage::refreshChannelColors()
{
    const Palette &palette = Theme::instance().palette();
    for (int i = 0; i < m_channels.size(); ++i) {
        QColor color = palette.accent;
        if (m_plot && m_plot->channelCount() > i)
            color = m_plot->seriesColor(i);
        QPalette dotPalette = m_channels[i].dot->palette();
        dotPalette.setColor(QPalette::WindowText, color);
        m_channels[i].dot->setPalette(dotPalette);
    }
}

void ChargeProtocolPage::updateChannelWidgets()
{
    const bool hasGroup = m_activeGroup >= kWaveGroupVbus && m_activeGroup <= kWaveGroupDpdm;
    if (m_valueEmptyLabel)
        m_valueEmptyLabel->setVisible(!hasGroup);

    for (int i = 0; i < m_channels.size(); ++i) {
        ChannelWidgets &channel = m_channels[i];
        bool visible = false;
        QString name;
        if (m_activeGroup == kWaveGroupVbus) {
            visible = (i == 0);
            name = QStringLiteral("VBUS");
        } else if (m_activeGroup == kWaveGroupCc) {
            visible = (i < 2);
            name = i == 0 ? QStringLiteral("CC1") : QStringLiteral("CC2");
        } else if (m_activeGroup == kWaveGroupDpdm) {
            visible = (i < 2);
            name = i == 0 ? QStringLiteral("D+") : QStringLiteral("D-");
        }
        channel.container->setVisible(visible);
        if (visible) {
            channel.name->setText(name);
            channel.value->setText(QStringLiteral("--"));
        }
    }
    refreshChannelColors();
}

void ChargeProtocolPage::updateWaveHint(int group)
{
    if (!m_waveHintLabel)
        return;
    QString hint;
    switch (group) {
    case kWaveGroupVbus:
        hint = QStringLiteral("VBUS：每 5ms 采样一次（200 Hz），默认窗口约 6 秒（1200 点），单位 mV。");
        break;
    case kWaveGroupCc:
        hint = QStringLiteral("CC1 / CC2：来自 USBPD 比较器离散档位（0 / 220 / 450 / 550 / 660 / 950 / "
                              "1230 mV）。");
        break;
    case kWaveGroupDpdm:
        hint = QStringLiteral("D+ / D-：ADC2 平均电压，每 5ms 采样一次，默认窗口约 6 秒。");
        break;
    default:
        hint = QStringLiteral("每 5ms 采样一次（200 Hz），默认窗口约 6 秒；通过顶部按钮切换上传分组。");
        break;
    }
    m_waveHintLabel->setText(hint);
}

void ChargeProtocolPage::resetWaveStats()
{
    m_periodMs = 5;
    if (m_plot) {
        m_plot->setPeriodMs(5);
        m_plot->setMaxPoints(4800);
    }
    if (m_rateLabel)
        m_rateLabel->setText(QStringLiteral("5 ms · 200 Hz"));
    if (m_seqLabel)
        m_seqLabel->setText(QStringLiteral("--"));
    if (m_droppedLabel)
        m_droppedLabel->setText(QStringLiteral("0"));
    m_labelClock.invalidate();
    updateZoomUi();
}

void ChargeProtocolPage::applyConnectedUi()
{
    if (m_deviceIndex)
        m_deviceIndex->setEnabled(false);
    if (m_serialPortCombo)
        m_serialPortCombo->setEnabled(false);
    if (m_refreshPortsButton)
        m_refreshPortsButton->setEnabled(false);
    if (m_connectButton) {
        m_connectButton->setText(QStringLiteral("断开设备"));
        m_connectButton->setIconName(QStringLiteral("close"));
        m_connectButton->setVariant(PillButton::Variant::Danger);
        m_connectButton->setEnabled(true);
    }
    updateGroupButtons();
}

void ChargeProtocolPage::applyDisconnectedUi(bool keepStatus)
{
    const bool hasPort = m_serialPortCombo && m_serialPortCombo->count() > 0
                         && !m_serialPortCombo->currentData().toString().isEmpty();
    if (m_deviceIndex)
        m_deviceIndex->setEnabled(m_mode == Mode::Usb3);
    if (m_serialPortCombo)
        m_serialPortCombo->setEnabled(m_mode == Mode::Cdc && hasPort);
    if (m_refreshPortsButton)
        m_refreshPortsButton->setEnabled(m_mode == Mode::Cdc);
    if (m_connectButton) {
        m_connectButton->setText(QStringLiteral("连接设备"));
        m_connectButton->setIconName(QStringLiteral("zap"));
        m_connectButton->setVariant(PillButton::Variant::Primary);
        m_connectButton->setEnabled(true);
    }

    m_activeGroup = 0;
    m_waveRunning = false;
    m_hasSeq = false;
    m_dropped = 0;
    m_latestValues.clear();
    if (m_plot) {
        m_plot->setChannels(QStringList());
        m_plot->clearData();
        m_plot->setPeriodMs(5);
        m_plot->setPlaceholder(wavePlaceholder());
    }
    updateChannelWidgets();
    resetWaveStats();
    updateGroupButtons();
    updateWaveHint(0);
    setWaveStatus(WaveStatus::Idle, QStringLiteral("未选择分组"));

    if (!keepStatus) {
        m_statusText = QStringLiteral("未连接");
        m_statusError = false;
        m_connecting = false;
    }
    updateStatusColor();
}

void ChargeProtocolPage::selectMode(Mode mode)
{
    if (hasClient())
        disconnectDevice();

    if (mode == m_mode) {
        updateModeUi();
        return;
    }
    m_mode = mode;
    if (m_mode == Mode::Cdc)
        refreshSerialPorts();
    applyDisconnectedUi(false);
    updateModeUi();
    appendLog(QStringLiteral("[模式] 已切换到 %1\n").arg(modeName()));
}

bool ChargeProtocolPage::hasClient() const
{
    return (m_usb3Client != nullptr) || (m_cdcClient != nullptr);
}

bool ChargeProtocolPage::isClientOpen() const
{
    if (m_cdcClient)
        return m_cdcClient->isOpen();
    if (m_usb3Client)
        return m_usb3Client->isOpen();
    return false;
}

bool ChargeProtocolPage::sendClientCommand(const QByteArray &data)
{
    if (m_cdcClient)
        return m_cdcClient->sendCommand(data);
    if (m_usb3Client)
        return m_usb3Client->sendCommand(data);
    return false;
}

QString ChargeProtocolPage::modeName() const
{
    return m_mode == Mode::Cdc ? QStringLiteral("CDC 串口") : QStringLiteral("USB3 设备");
}

QString ChargeProtocolPage::linkName() const
{
    return m_mode == Mode::Cdc ? QStringLiteral("CDC 虚拟串口") : QStringLiteral("USB3 EP3");
}

QString ChargeProtocolPage::notConnectedHint() const
{
    return m_mode == Mode::Cdc ? QStringLiteral("请先连接 CDC 虚拟串口")
                               : QStringLiteral("请先连接 USB3 设备");
}

QString ChargeProtocolPage::wavePlaceholder() const
{
    return QStringLiteral("选择上方的波形分组开始采集\n通过 %1 实时接收 200 Hz 采样数据")
        .arg(linkName());
}

void ChargeProtocolPage::updateModeUi()
{
    for (int i = 0; i < m_modeNav.size(); ++i)
        m_modeNav[i]->setActive(i == int(m_mode));

    if (m_deviceTitle)
        m_deviceTitle->setText(m_mode == Mode::Cdc ? QStringLiteral("CDC 虚拟串口")
                                                   : QStringLiteral("USB3 协议设备"));
    if (m_usb3Controls)
        m_usb3Controls->setVisible(m_mode == Mode::Usb3);
    if (m_cdcControls)
        m_cdcControls->setVisible(m_mode == Mode::Cdc);
    if (m_transportHintLabel) {
        m_transportHintLabel->setText(
            m_mode == Mode::Cdc
                ? QStringLiteral("命令通过 USB CDC 虚拟串口发送，设备回显可在“运行日志”中查看。")
                : QStringLiteral("命令通过 USB3 EP3 文本通道发送，设备回显可在“运行日志”中查看。"));
    }
    if (m_logView) {
        m_logView->setPlaceholderText(
            m_mode == Mode::Cdc
                ? QStringLiteral("连接 CDC 虚拟串口后，这里显示设备日志与命令回显")
                : QStringLiteral("连接 USB3 设备后，这里显示设备日志与命令回显"));
    }
    if (m_plot && !m_waveRunning)
        m_plot->setPlaceholder(wavePlaceholder());
    if (m_deviceBadge) {
        const Palette &palette = Theme::instance().palette();
        const QString iconName = m_mode == Mode::Cdc ? QStringLiteral("plug")
                                                     : QStringLiteral("zap");
        m_deviceBadge->setPixmap(icons::pixmap(iconName, palette.accent, 19));
    }
}

void ChargeProtocolPage::refreshSerialPorts()
{
    if (!m_serialPortCombo || hasClient())
        return;

    const QString previous = m_serialPortCombo->currentData().toString();
    QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    auto isTarget = [](const QSerialPortInfo &info) {
        return info.hasVendorIdentifier() && info.hasProductIdentifier()
               && info.vendorIdentifier() == 0x1A86 && info.productIdentifier() == 0xFE0C;
    };
    std::sort(ports.begin(), ports.end(), [&isTarget](const QSerialPortInfo &a,
                                                      const QSerialPortInfo &b) {
        const bool targetA = isTarget(a);
        const bool targetB = isTarget(b);
        if (targetA != targetB)
            return targetA;
        const int cmp = a.portName().compare(b.portName(), Qt::CaseInsensitive);
        if (cmp != 0)
            return cmp < 0;
        return a.systemLocation() < b.systemLocation();
    });

    QSignalBlocker blocker(m_serialPortCombo);
    m_serialPortCombo->clear();
    int previousIndex = -1;
    int targetIndex = -1;
    for (const QSerialPortInfo &info : ports) {
        const QString port = info.portName();
        const QString desc = info.description().trimmed();
        QString label = port;
        if (isTarget(info)) {
            label = QStringLiteral("%1 · CH32H417 CDC").arg(port);
            if (targetIndex < 0)
                targetIndex = m_serialPortCombo->count();
        } else if (!desc.isEmpty()) {
            label = desc.contains(port, Qt::CaseInsensitive)
                        ? desc
                        : QStringLiteral("%1 · %2").arg(port, desc);
        }
        if (port == previous)
            previousIndex = m_serialPortCombo->count();
        m_serialPortCombo->addItem(label, port);

        QString tip = port;
        if (!desc.isEmpty())
            tip += QStringLiteral(" · %1").arg(desc);
        if (info.hasVendorIdentifier() && info.hasProductIdentifier()) {
            tip += QStringLiteral(" · VID:PID %1:%2")
                       .arg(info.vendorIdentifier(), 4, 16, QLatin1Char('0'))
                       .arg(info.productIdentifier(), 4, 16, QLatin1Char('0'));
        }
        m_serialPortCombo->setItemData(m_serialPortCombo->count() - 1, tip.toUpper(),
                                       Qt::ToolTipRole);
    }

    if (m_serialPortCombo->count() == 0) {
        m_serialPortCombo->addItem(QStringLiteral("未检测到串口，点击刷新"), QString());
        m_serialPortCombo->setEnabled(false);
        m_serialPortCombo->setToolTip(QStringLiteral("请确认 CH32H417 CDC 已枚举为 COM 口后点击刷新"));
        return;
    }

    const int select = previousIndex >= 0 ? previousIndex : (targetIndex >= 0 ? targetIndex : 0);
    m_serialPortCombo->setCurrentIndex(select);
    m_serialPortCombo->setEnabled(m_mode == Mode::Cdc);
    m_serialPortCombo->setToolTip(QStringLiteral("选择 USB CDC 虚拟串口，固定 115200 8N1"));
}

bool ChargeProtocolPage::eventFilter(QObject *watched, QEvent *event)
{
    if (m_protocolScroll && watched == m_protocolScroll->viewport()
        && event->type() == QEvent::Resize) {
        updateProtocolLayout();
    }
    return QWidget::eventFilter(watched, event);
}

void ChargeProtocolPage::updateProtocolLayout()
{
    if (!m_protocolGrid || !m_protocolScroll || !m_protocolRightPane)
        return;

    const int width = m_protocolScroll->viewport()->width();
    if (width <= 0)
        return;

    const int layoutMode = width >= 940 ? 1 : 0;
    if (layoutMode == m_protocolLayoutMode)
        return;
    m_protocolLayoutMode = layoutMode;

    m_protocolGrid->removeWidget(m_protocolRightPane);
    if (layoutMode == 1) {
        m_protocolGrid->addWidget(m_protocolRightPane, 0, 1);
        m_protocolRightPane->setFixedWidth(368);
    } else {
        m_protocolGrid->addWidget(m_protocolRightPane, 1, 0);
        m_protocolRightPane->setMinimumWidth(0);
        m_protocolRightPane->setMaximumWidth(QWIDGETSIZE_MAX);
    }
    m_protocolGrid->setColumnStretch(0, 1);
    m_protocolGrid->setColumnStretch(1, 0);
    m_protocolRightPane->updateGeometry();
}

void ChargeProtocolPage::connectDevice()
{
    if (hasClient())
        return;

    QString cdcPort;
    if (m_mode == Mode::Cdc) {
        cdcPort = m_serialPortCombo ? m_serialPortCombo->currentData().toString() : QString();
        if (cdcPort.isEmpty()) {
            m_statusError = true;
            m_statusText = QStringLiteral("未检测到可用串口，请点击刷新");
            updateStatusColor();
            appendLog(QStringLiteral("[CDC] 未检测到可用串口，请检查设备连接后点击刷新\n"));
            return;
        }
    }

    m_statusError = false;
    m_connecting = true;
    m_statusText = m_mode == Mode::Cdc
                       ? QStringLiteral("正在连接 %1 ...").arg(cdcPort)
                       : QStringLiteral("正在连接设备 #%1 ...").arg(m_deviceIndex->value());
    updateStatusColor();
    if (m_deviceIndex)
        m_deviceIndex->setEnabled(false);
    if (m_serialPortCombo)
        m_serialPortCombo->setEnabled(false);
    if (m_refreshPortsButton)
        m_refreshPortsButton->setEnabled(false);
    if (m_connectButton)
        m_connectButton->setEnabled(false);

    if (m_mode == Mode::Cdc) {
        auto *client = new ChargeCdcClient(cdcPort, this);
        m_cdcClient = client;
        connect(client, &ChargeCdcClient::deviceOpened, this, &ChargeProtocolPage::onDeviceOpened);
        connect(client, &ChargeCdcClient::logText, this, &ChargeProtocolPage::onLogText);
        connect(client, &ChargeCdcClient::waveBatch, this, &ChargeProtocolPage::onWaveBatch);
        connect(client, &ChargeCdcClient::errorOccurred, this, &ChargeProtocolPage::onError);
        connect(client, &QThread::finished, this, [this, client]() {
            if (m_cdcClient != client)
                return;
            m_cdcClient = nullptr;
            client->deleteLater();
            if (m_connected) {
                m_connected = false;
                m_connecting = false;
                appendLog(QStringLiteral("[CDC] 连接已断开\n"));
                applyDisconnectedUi(false);
            } else {
                m_connecting = false;
                applyDisconnectedUi(true);
            }
        });
        client->start();
        return;
    }

    auto *client = new ChargeUsb3Client(m_deviceIndex->value(), this);
    m_usb3Client = client;
    connect(client, &ChargeUsb3Client::deviceOpened, this, &ChargeProtocolPage::onDeviceOpened);
    connect(client, &ChargeUsb3Client::logText, this, &ChargeProtocolPage::onLogText);
    connect(client, &ChargeUsb3Client::waveBatch, this, &ChargeProtocolPage::onWaveBatch);
    connect(client, &ChargeUsb3Client::errorOccurred, this, &ChargeProtocolPage::onError);
    connect(client, &QThread::finished, this, [this, client]() {
        if (m_usb3Client != client)
            return;
        m_usb3Client = nullptr;
        client->deleteLater();
        if (m_connected) {
            m_connected = false;
            m_connecting = false;
            appendLog(QStringLiteral("[USB3] 连接已断开\n"));
            applyDisconnectedUi(false);
        } else {
            m_connecting = false;
            applyDisconnectedUi(true);
        }
    });
    client->start();
}

void ChargeProtocolPage::disconnectDevice()
{
    if (m_cdcClient) {
        ChargeCdcClient *client = m_cdcClient;
        m_cdcClient = nullptr;
        m_connected = false;
        m_connecting = false;
        client->disconnect(this);
        if (client->isOpen())
            client->sendCommand(QByteArrayLiteral("wave off\n"));
        client->requestStop();
        if (!client->wait(1500)) {
            client->terminate();
            client->wait(500);
        }
        delete client;

        appendLog(QStringLiteral("[CDC] 已断开\n"));
        applyDisconnectedUi(false);
        return;
    }

    if (!m_usb3Client)
        return;

    ChargeUsb3Client *client = m_usb3Client;
    m_usb3Client = nullptr;
    m_connected = false;
    m_connecting = false;
    client->disconnect(this);
    if (client->isOpen())
        client->sendCommand(QByteArrayLiteral("wave off\n"));
    client->requestStop();
    if (!client->wait(1500)) {
        client->terminate();
        client->wait(500);
    }
    delete client;

    appendLog(QStringLiteral("[USB3] 已断开\n"));
    applyDisconnectedUi(false);
}

bool ChargeProtocolPage::sendCommandLine(const QString &line)
{
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty())
        return false;

    if (!isClientOpen()) {
        appendLog(QStringLiteral("[未连接] %1\n").arg(notConnectedHint()));
        return false;
    }

    appendLog(QStringLiteral("> %1\n").arg(trimmed));
    const bool queued = sendClientCommand((trimmed + QLatin1Char('\n')).toUtf8());
    if (!queued)
        appendLog(QStringLiteral("[错误] 命令发送失败（设备未就绪或发送队列已满）\n"));
    return queued;
}

void ChargeProtocolPage::sendCustomCommand()
{
    if (!m_customEdit)
        return;
    if (sendCommandLine(m_customEdit->text()))
        m_customEdit->clear();
}

void ChargeProtocolPage::setWaveGroup(int group)
{
    if (!isClientOpen()) {
        appendLog(QStringLiteral("[未连接] %1\n").arg(notConnectedHint()));
        return;
    }
    if (group < kWaveGroupVbus || group > kWaveGroupDpdm)
        return;

    m_activeGroup = group;
    m_waveRunning = true;
    m_hasSeq = false;
    m_dropped = 0;
    m_latestValues.clear();

    QStringList names;
    if (group == kWaveGroupVbus)
        names << QStringLiteral("VBUS");
    else if (group == kWaveGroupCc)
        names << QStringLiteral("CC1") << QStringLiteral("CC2");
    else
        names << QStringLiteral("D+") << QStringLiteral("D-");

    if (m_plot) {
        m_plot->setMaxPoints(4800);
        m_plot->setPeriodMs(5);
        m_plot->setChannels(names);
        m_plot->setPlaceholder(
            QStringLiteral("等待 %1 数据…").arg(waveGroupName(group)));
    }
    updateChannelWidgets();
    resetWaveStats();
    updateGroupButtons();
    updateWaveHint(group);
    setWaveStatus(WaveStatus::Waiting, QStringLiteral("等待 %1 数据…").arg(waveGroupName(group)));
    sendCommandLine(waveGroupCommand(group));
}

void ChargeProtocolPage::stopWave()
{
    if (!m_waveRunning)
        return;
    m_waveRunning = false;
    m_hasSeq = false;
    updateGroupButtons();
    if (isClientOpen())
        sendCommandLine(QStringLiteral("wave off"));
    if (m_plot && m_plot->sampleCount() == 0)
        m_plot->setPlaceholder(QStringLiteral("波形已停止"));
    setWaveStatus(WaveStatus::Stopped, QStringLiteral("波形已停止"));
}

void ChargeProtocolPage::onDeviceOpened(const QString &libraryName)
{
    m_connected = true;
    m_connecting = false;
    m_statusError = false;
    if (m_mode == Mode::Cdc) {
        m_statusText = QStringLiteral("已连接 · %1 · 115200 8N1").arg(libraryName);
        appendLog(QStringLiteral("[CDC] 已连接 %1（115200 8N1）\n").arg(libraryName));
    } else {
        m_statusText = QStringLiteral("已连接 · %1 · 设备 #%2")
                           .arg(libraryName)
                           .arg(m_deviceIndex->value());
        appendLog(QStringLiteral("[USB3] 已连接 %1（设备 #%2）\n")
                      .arg(libraryName)
                      .arg(m_deviceIndex->value()));
    }
    if (isClientOpen())
        sendClientCommand(QByteArrayLiteral("wave off\n"));
    applyConnectedUi();
    updateStatusColor();
}

void ChargeProtocolPage::onError(const QString &message)
{
    m_statusError = true;
    m_statusText = message;
    appendLog(QStringLiteral("[错误] %1\n").arg(message));
    updateStatusColor();
}

void ChargeProtocolPage::onLogText(const QString &text)
{
    if (!text.isEmpty())
        appendLog(text);
}

void ChargeProtocolPage::onWaveBatch(quint8 group, quint8 channels, quint16 periodMs,
                                     const QVector<quint32> &timestampsMs,
                                     const QVector<quint16> &seqs,
                                     const QVector<quint16> &values)
{
    Q_UNUSED(timestampsMs)
    if (!m_connected || !m_waveRunning || int(group) != m_activeGroup)
        return;
    if (!m_plot || channels == 0 || values.isEmpty())
        return;
    if (m_plot->channelCount() != int(channels))
        return;

    const int channelCount = int(channels);
    const int frames = values.size() / channelCount;
    if (frames <= 0)
        return;

    const int seqCount = qMin(frames, seqs.size());
    for (int i = 0; i < seqCount; ++i) {
        const quint16 seq = seqs.at(i);
        if (m_hasSeq) {
            const quint16 expected = quint16(m_lastSeq + 1);
            if (seq != expected)
                m_dropped += quint16(seq - expected);
        }
        m_lastSeq = seq;
        m_hasSeq = true;
    }

    if (periodMs > 0 && periodMs != m_periodMs) {
        m_periodMs = periodMs;
        m_plot->setPeriodMs(periodMs);
        const int hz = qMax(1, int(qRound(1000.0 / double(periodMs))));
        if (m_rateLabel)
            m_rateLabel->setText(QStringLiteral("%1 ms · %2 Hz").arg(periodMs).arg(hz));
        updatePlotSubtitle();
    }

    m_plot->appendBatch(channelCount, values);

    m_latestValues.resize(channelCount);
    const int lastBase = (frames - 1) * channelCount;
    for (int c = 0; c < channelCount; ++c)
        m_latestValues[c] = int(values.at(lastBase + c));

    // 数值与统计标签按 10Hz 刷新，避免高频 setText 反复触发布局；曲线仍按 ~30fps 平滑更新
    const bool refreshText = !m_labelClock.isValid() || m_labelClock.elapsed() >= 100;
    if (refreshText) {
        m_labelClock.restart();
        for (int c = 0; c < m_channels.size() && c < channelCount; ++c) {
            if (m_channels[c].container->isVisible())
                m_channels[c].value->setText(QString::number(m_latestValues.at(c)));
        }
        if (m_pointsLabel) {
            m_pointsLabel->setText(
                QStringLiteral("%1 / %2")
                    .arg(qMin(m_plot->sampleCount(), m_plot->visiblePoints()))
                    .arg(m_plot->visiblePoints()));
        }
        if (m_seqLabel)
            m_seqLabel->setText(QStringLiteral("#%1").arg(m_lastSeq));
        if (m_droppedLabel)
            m_droppedLabel->setText(QString::number(m_dropped));
    }

    const int hz = qMax(1, int(qRound(1000.0 / double(m_periodMs))));
    setWaveStatus(WaveStatus::Streaming,
                  QStringLiteral("正在采集 %1 · %2 Hz").arg(waveGroupName(m_activeGroup)).arg(hz));
}

void ChargeProtocolPage::appendLog(const QString &text)
{
    if (text.isEmpty())
        return;

    auto appendTo = [](QPlainTextEdit *edit, const QString &chunk) {
        if (!edit)
            return;
        QTextCursor cursor = edit->textCursor();
        cursor.movePosition(QTextCursor::End);
        cursor.insertText(chunk);
        edit->setTextCursor(cursor);
        edit->ensureCursorVisible();
    };
    appendTo(m_logView, text);
    appendTo(m_logPreview, text);
}

} // namespace dsto
