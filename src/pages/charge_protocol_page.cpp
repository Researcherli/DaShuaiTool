#include "pages/charge_protocol_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/charge_cdc_client.h"
#include "core/charge_usb3_client.h"
#include "ui/sidebar.h"
#include "ui/widgets/charge_wave_plot.h"
#include "ui/widgets/chevron_combo_box.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/status_pill.h"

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
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QSerialPortInfo>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTextCursor>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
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
    if (factor >= 0.001 || factor < 0.00001)
        return QString::number(factor, 'g', 3);
    QString text = QString::number(factor, 'f', 5);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

QString formatPointCount(int count)
{
    if (count < 10000)
        return QString::number(count);
    if (count < 1000000) {
        const double value = count / 1000.0;
        return QString::number(value, 'f', value >= 100.0 ? 0 : 1) + QLatin1Char('k');
    }
    const double value = count / 1000000.0;
    return QString::number(value, 'f', value >= 100.0 ? 0 : 1) + QLatin1Char('M');
}

QString formatDurationCompact(double seconds)
{
    seconds = qMax(0.0, seconds);
    if (seconds < 0.0005)
        return QStringLiteral("0s");
    if (seconds < 1.0)
        return QStringLiteral("%1ms").arg(qRound(seconds * 1000.0));
    if (seconds < 60.0) {
        QString text = QString::number(seconds, 'f', seconds < 10.0 ? 2 : 1);
        while (text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(QLatin1Char('.')))
            text.chop(1);
        return text + QLatin1Char('s');
    }
    if (seconds < 3600.0) {
        const int total = int(std::llround(seconds));
        const int minutes = total / 60;
        const int secs = total % 60;
        if (secs == 0)
            return QStringLiteral("%1m").arg(minutes);
        return QStringLiteral("%1m%2s").arg(minutes).arg(secs, 2, 10, QLatin1Char('0'));
    }
    const int totalMinutes = int(std::llround(seconds / 60.0));
    const int hours = totalMinutes / 60;
    const int minutes = totalMinutes % 60;
    if (minutes == 0)
        return QStringLiteral("%1h").arg(hours);
    return QStringLiteral("%1h%2m").arg(hours).arg(minutes, 2, 10, QLatin1Char('0'));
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
        setMinimumHeight(72);
        setMinimumWidth(108);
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
        path.addRoundedRect(box, 14.0, 14.0);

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

        qreal left = box.left() + 12.0;
        if (!m_iconName.isEmpty() && isEnabled()) {
            const QColor iconColor =
                m_highlighted ? palette.accent : (dark ? QColor(0xCF, 0xD8, 0xE6) : palette.textMuted);
            const QPixmap pixmap = icons::pixmap(m_iconName, iconColor, 18);
            if (!pixmap.isNull()) {
                const QSize logical = pixmap.deviceIndependentSize().toSize();
                painter.drawPixmap(QPoint(qRound(left),
                                          qRound(box.center().y() - logical.height() / 2.0)),
                                   pixmap);
                left += logical.width() + 8.0;
            }
        }

        const qreal textWidth = box.right() - 10.0 - left;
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

/// 分段切换控件：用于连接方式（CDC / USB3）与波形采集分组切换。
class SegmentSwitcher : public QWidget
{
public:
    SegmentSwitcher(const QStringList &labels, const QStringList &iconNames, int minItemWidth,
                    QWidget *parent = nullptr)
        : QWidget(parent)
        , m_labels(labels)
        , m_icons(iconNames)
    {
        setFixedHeight(36);
        setCursor(Qt::PointingHandCursor);
        setMouseTracking(true);
        const QFontMetrics metrics(uiFont(12, QFont::DemiBold));
        int total = 6;
        for (int i = 0; i < m_labels.size(); ++i) {
            const bool hasIcon = i < m_icons.size() && !m_icons.at(i).isEmpty();
            const int content = metrics.horizontalAdvance(m_labels.at(i)) + (hasIcon ? 21 : 0);
            const int width = qMax(minItemWidth, content + 24);
            m_widths.append(width);
            total += width;
        }
        setFixedSize(total, 36);
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }

    void setCurrentIndex(int index)
    {
        index = qBound(-1, index, int(m_labels.size()) - 1);
        if (m_current == index)
            return;
        m_current = index;
        update();
    }

    int currentIndex() const { return m_current; }

    std::function<void(int)> onActivated;

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Palette &palette = Theme::instance().palette();
        const bool dark = palette.window.lightness() < 128;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath container;
        container.addRoundedRect(box, 12.0, 12.0);
        painter.fillPath(container, palette.surfaceSunken);
        painter.setPen(QPen(palette.border, 1.0));
        painter.drawPath(container);

        qreal x = box.left() + 3.0;
        for (int i = 0; i < m_labels.size(); ++i) {
            const QRectF item(x, box.top() + 3.0, m_widths.at(i), box.height() - 6.0);
            QColor fill = Qt::transparent;
            QColor edge = Qt::transparent;
            QColor foreground = palette.textMuted;
            if (i == m_current && isEnabled()) {
                fill = dark ? Theme::withAlpha(palette.accent, 0.18) : QColor(255, 255, 255);
                edge = dark ? Theme::withAlpha(palette.accent, 0.45) : palette.border;
                foreground = palette.accent;
            } else if (i == m_hover && isEnabled()) {
                fill = dark ? Theme::withAlpha(QColor(255, 255, 255), 0.055)
                            : Theme::withAlpha(QColor(12, 16, 26), 0.045);
                foreground = Theme::blend(palette.textMuted, palette.text, 0.65);
            }
            if (!isEnabled())
                foreground = palette.textFaint;

            if (fill.alpha() > 0) {
                painter.setPen(QPen(edge, 1.0));
                painter.setBrush(fill);
                painter.drawRoundedRect(item, 9.0, 9.0);
            }

            const QFont font = uiFont(12, i == m_current ? QFont::DemiBold : QFont::Medium);
            const QFontMetrics metrics(font);
            const bool hasIcon = i < m_icons.size() && !m_icons.at(i).isEmpty();
            constexpr int iconSize = 15;
            const int contentWidth =
                metrics.horizontalAdvance(m_labels.at(i)) + (hasIcon ? iconSize + 6 : 0);
            qreal cursorX = item.center().x() - contentWidth / 2.0;
            if (hasIcon) {
                const QPixmap icon = icons::pixmap(m_icons.at(i), foreground, iconSize);
                if (!icon.isNull()) {
                    const QSize logical = icon.deviceIndependentSize().toSize();
                    painter.drawPixmap(QPoint(qRound(cursorX),
                                              qRound(item.center().y() - logical.height() / 2.0)),
                                       icon);
                }
                cursorX += iconSize + 6.0;
            }
            painter.setFont(font);
            painter.setPen(foreground);
            painter.drawText(QRectF(cursorX, item.top(), item.right() - cursorX, item.height()),
                             Qt::AlignVCenter | Qt::AlignLeft, m_labels.at(i));
            x += m_widths.at(i);
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int index = indexAt(event->position());
        if (index != m_hover) {
            m_hover = index;
            update();
        }
        QWidget::mouseMoveEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        if (m_hover != -1) {
            m_hover = -1;
            update();
        }
        QWidget::leaveEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && isEnabled()) {
            const int index = indexAt(event->position());
            if (index >= 0 && onActivated)
                onActivated(index);
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

private:
    int indexAt(const QPointF &pos) const
    {
        if (!rect().contains(pos.toPoint()))
            return -1;
        qreal x = 3.5;
        for (int i = 0; i < m_widths.size(); ++i) {
            if (pos.x() >= x && pos.x() < x + m_widths.at(i))
                return i;
            x += m_widths.at(i);
        }
        return -1;
    }

    QStringList m_labels;
    QStringList m_icons;
    QVector<int> m_widths;
    int m_current = -1;
    int m_hover = -1;
};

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

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(metrics.pagePadding, 16, metrics.pagePadding, 22);
    root->setSpacing(14);

    root->addWidget(buildConnectionBar(this));

    auto *body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(14);
    body->addWidget(buildNavigation(this));

    m_stack = new QStackedWidget(this);
    m_stack->setObjectName(QStringLiteral("chargeStack"));
    m_stack->addWidget(buildProtocolTab());
    m_stack->addWidget(buildParameterTab());
    m_stack->addWidget(buildCustomTab());
    m_stack->addWidget(buildWaveTab());
    m_stack->addWidget(buildLogTab());
    body->addWidget(m_stack, 1);
    root->addLayout(body, 1);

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
    m_deviceTitle = makeLabel(QStringLiteral("充电协议调试"), 15, QFont::Bold, Role::Text, card);
    titleColumn->addWidget(m_deviceTitle);
    m_statusLabel = new StatusPill(card);
    m_statusLabel->setText(QStringLiteral("未连接"));
    m_statusLabel->setColor(Theme::instance().palette().textMuted);
    titleColumn->addWidget(m_statusLabel, 0, Qt::AlignLeft);
    row->addWidget(titleBox, 0, Qt::AlignVCenter);

    row->addSpacing(2);
    auto *divider = new QFrame(card);
    divider->setObjectName(QStringLiteral("chargeDivider"));
    divider->setFixedSize(1, 34);
    row->addWidget(divider, 0, Qt::AlignVCenter);
    row->addSpacing(2);

    m_modeSwitch = new SegmentSwitcher({QStringLiteral("CDC 串口"), QStringLiteral("USB3 设备")},
                                       {QStringLiteral("plug"), QStringLiteral("zap")}, 104, card);
    m_modeSwitch->setCurrentIndex(int(m_mode));
    m_modeSwitch->onActivated = [this](int index) {
        selectMode(index == 0 ? Mode::Cdc : Mode::Usb3);
    };
    row->addWidget(m_modeSwitch, 0, Qt::AlignVCenter);

    m_cdcControls = new QWidget(card);
    auto *cdcRow = new QHBoxLayout(m_cdcControls);
    cdcRow->setContentsMargins(0, 0, 0, 0);
    cdcRow->setSpacing(8);
    cdcRow->addWidget(makeLabel(QStringLiteral("串口"), 11, QFont::Normal, Role::Muted,
                                 m_cdcControls),
                      0, Qt::AlignVCenter);
    m_serialPortCombo = new ChevronComboBox(m_cdcControls);
    m_serialPortCombo->setMinimumWidth(180);
    m_serialPortCombo->setFixedHeight(34);
    m_serialPortCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_serialPortCombo->setMinimumContentsLength(18);
    m_serialPortCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_serialPortCombo->setToolTip(QStringLiteral("选择 USB CDC 虚拟串口，默认 115200 8N1"));
    cdcRow->addWidget(m_serialPortCombo, 1, Qt::AlignVCenter);

    m_refreshPortsButton = new PillButton(QStringLiteral("刷新"), QStringLiteral("refresh"),
                                          m_cdcControls);
    m_refreshPortsButton->setVariant(PillButton::Variant::Outline);
    m_refreshPortsButton->setPill(false);
    m_refreshPortsButton->setTextPixelSize(11);
    m_refreshPortsButton->setIconSize(13);
    m_refreshPortsButton->setFixedHeight(34);
    m_refreshPortsButton->setMinimumWidth(70);
    connect(m_refreshPortsButton, &QAbstractButton::clicked, this,
            &ChargeProtocolPage::refreshSerialPorts);
    cdcRow->addWidget(m_refreshPortsButton, 0, Qt::AlignVCenter);
    row->addWidget(m_cdcControls, 1, Qt::AlignVCenter);

    m_usb3Controls = new QWidget(card);
    auto *usb3Row = new QHBoxLayout(m_usb3Controls);
    usb3Row->setContentsMargins(0, 0, 0, 0);
    usb3Row->setSpacing(8);
    usb3Row->addWidget(makeLabel(QStringLiteral("设备序号"), 11, QFont::Normal, Role::Muted,
                                  m_usb3Controls),
                       0, Qt::AlignVCenter);
    m_deviceIndex = new QSpinBox(m_usb3Controls);
    m_deviceIndex->setRange(0, 15);
    m_deviceIndex->setValue(0);
    m_deviceIndex->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_deviceIndex->setAlignment(Qt::AlignCenter);
    m_deviceIndex->setFixedSize(62, 34);
    m_deviceIndex->setToolTip(QStringLiteral("CH375DLL 设备序号"));
    usb3Row->addWidget(m_deviceIndex, 0, Qt::AlignVCenter);
    usb3Row->addStretch(1);
    row->addWidget(m_usb3Controls, 1, Qt::AlignVCenter);

    m_connectButton = new PillButton(QStringLiteral("连接设备"), QStringLiteral("zap"), card);
    m_connectButton->setVariant(PillButton::Variant::Primary);
    m_connectButton->setTextPixelSize(12);
    m_connectButton->setIconSize(15);
    m_connectButton->setFixedHeight(36);
    m_connectButton->setMinimumWidth(116);
    connect(m_connectButton, &QAbstractButton::clicked, this, [this]() {
        if (hasClient())
            disconnectDevice();
        else
            connectDevice();
    });
    row->addWidget(m_connectButton, 0, Qt::AlignVCenter);

    card->body()->addLayout(row);
    return card;
}

QWidget *ChargeProtocolPage::buildNavigation(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setFixedWidth(184);
    card->setContentMargins(QMargins(12, 14, 12, 14));
    card->setSpacing(6);

    QLabel *section = makeLabel(QStringLiteral("功能"), 10, QFont::DemiBold, Role::Faint, card);
    QFont sectionFont = section->font();
    sectionFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.9);
    section->setFont(sectionFont);
    section->setContentsMargins(12, 0, 0, 4);
    card->body()->addWidget(section);

    const struct
    {
        const char *title;
        const char *icon;
        Tab tab;
    } entries[] = {
        {"协议测试", "zap", Tab::Protocol},
        {"参数调节", "sliders", Tab::Parameters},
        {"自定义命令", "terminal", Tab::Custom},
        {"电压波形", "activity", Tab::Wave},
        {"运行日志", "file-text", Tab::Log},
    };
    for (const auto &entry : entries) {
        const int index = int(entry.tab);
        auto *item = new SidebarItem(QStringLiteral("charge-page-%1").arg(index),
                                     QString::fromLatin1(entry.icon),
                                     QString::fromUtf8(entry.title), card);
        connect(item, &QAbstractButton::clicked, this, [this, index]() { selectTab(index); });
        card->body()->addWidget(item);
        m_pageNav.append(item);
    }
    card->body()->addStretch(1);

    auto *foot = new QFrame(card);
    foot->setObjectName(QStringLiteral("chargeHairline"));
    foot->setFixedHeight(1);
    card->body()->addWidget(foot);

    QLabel *hint = makeLabel(QStringLiteral("连接方式与串口在顶部连接栏切换。"), 10, QFont::Normal,
                             Role::Faint, card);
    hint->setWordWrap(true);
    hint->setContentsMargins(4, 2, 4, 2);
    card->body()->addWidget(hint);

    return card;
}

QWidget *ChargeProtocolPage::buildProtocolTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QHBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    layout->addWidget(buildProtocolListCard(page), 1);
    QWidget *preview = buildPreviewCard(page, &m_protocolPreview,
                                        QStringLiteral("chargeProtocolPreview"));
    preview->setFixedWidth(288);
    layout->addWidget(preview);
    return page;
}

QWidget *ChargeProtocolPage::buildProtocolListCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 16, 22, 18));
    card->setSpacing(14);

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

    auto createGrid = []() {
        auto *grid = new QGridLayout;
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(10);
        for (int c = 0; c < 12; ++c)
            grid->setColumnStretch(c, 1);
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

    auto *commonGrid = createGrid();
    commonGrid->addWidget(createTile(QStringLiteral("扫描全部协议"),
                                     QStringLiteral("自动探测并汇总"), QStringLiteral("zap"),
                                     QStringLiteral("scan"), true),
                          0, 0, 1, 3);
    commonGrid->addWidget(createTile(QStringLiteral("读取能力"),
                                     QStringLiteral("cap · 查询档位"),
                                     QStringLiteral("layers"), QStringLiteral("cap"), false),
                          0, 3, 1, 3);
    commonGrid->addWidget(createTile(QStringLiteral("停止探测"),
                                     QStringLiteral("stop · 中止测试"),
                                     QStringLiteral("stop"), QStringLiteral("stop"), false),
                          0, 6, 1, 3);
    commonGrid->addWidget(createTile(QStringLiteral("命令帮助"),
                                     QStringLiteral("help · 查看命令"),
                                     QStringLiteral("terminal"), QStringLiteral("help"), false),
                          0, 9, 1, 3);
    addSection(QStringLiteral("常用操作"), commonGrid);

    auto *protocolGrid = createGrid();
    protocolGrid->addWidget(createTile(QStringLiteral("PD"), QStringLiteral("USB PD 快充"),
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

    auto *portGrid = createGrid();
    portGrid->addWidget(createTile(QStringLiteral("DCP"), QStringLiteral("BC1.2 专用充电端口"),
                                   QStringLiteral("plug"), QStringLiteral("dcp"), false),
                        0, 0, 1, 6);
    portGrid->addWidget(createTile(QStringLiteral("Apple"), QStringLiteral("Apple 2.4A 识别"),
                                   QStringLiteral("plug"), QStringLiteral("apple"), false),
                        0, 6, 1, 6);
    addSection(QStringLiteral("端口识别"), portGrid);

    card->body()->addStretch(1);

    auto *hairline = new QFrame(card);
    hairline->setObjectName(QStringLiteral("chargeHairline"));
    hairline->setFixedHeight(1);
    card->body()->addWidget(hairline);

    auto *hint = makeLabel(QStringLiteral("命令通过当前连接通道发送，设备回显可在右侧“最近输出”与“运行日志”中查看。"),
                           11, QFont::Normal, Role::Faint, card);
    hint->setWordWrap(true);
    m_transportHintLabel = hint;
    card->body()->addWidget(hint);

    return card;
}

QWidget *ChargeProtocolPage::buildPreviewCard(QWidget *parent, QPlainTextEdit **preview,
                                               const QString &objectName)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(18, 14, 18, 16));
    card->setSpacing(10);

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

    auto *edit = new QPlainTextEdit(card);
    edit->setObjectName(objectName);
    edit->setReadOnly(true);
    edit->setMaximumBlockCount(80);
    edit->setFont(uiFont(11));
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    edit->setPlaceholderText(QStringLiteral("发送命令后显示设备回显"));
    edit->setMinimumHeight(120);
    card->body()->addWidget(edit, 1);
    *preview = edit;
    return card;
}

QWidget *ChargeProtocolPage::buildParameterTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QHBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto *card = new GlassCard(page);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 18, 22, 18));
    card->setSpacing(14);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("参数调节"), 16, QFont::Bold, Role::Text, card));
    QLabel *chip = makeLabel(QStringLiteral("fix / adj"), 10, QFont::DemiBold, Role::Faint, card);
    chip->setObjectName(QStringLiteral("chargeChip"));
    chip->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    header->addWidget(chip);
    header->addStretch(1);
    card->body()->addLayout(header);

    QLabel *desc = makeLabel(QStringLiteral("直接发送档位或电压调节命令，无需手动输入完整参数。"), 11,
                             QFont::Normal, Role::Muted, card);
    desc->setWordWrap(true);
    card->body()->addWidget(desc);
    card->body()->addStretch(1);

    auto *fixBlock = new QFrame(card);
    fixBlock->setObjectName(QStringLiteral("chargeSettingBlock"));
    auto *fixLayout = new QVBoxLayout(fixBlock);
    fixLayout->setContentsMargins(16, 13, 16, 14);
    fixLayout->setSpacing(10);

    auto *fixHead = new QHBoxLayout;
    fixHead->setContentsMargins(0, 0, 0, 0);
    fixHead->setSpacing(8);
    fixHead->addWidget(makeLabel(QStringLiteral("固定档位"), 13, QFont::DemiBold, Role::Text,
                                 fixBlock));
    QLabel *fixChip = makeLabel(QStringLiteral("fix"), 10, QFont::DemiBold, Role::Faint, fixBlock);
    fixChip->setObjectName(QStringLiteral("chargeChip"));
    fixChip->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    fixHead->addWidget(fixChip);
    fixHead->addStretch(1);
    fixHead->addWidget(makeLabel(QStringLiteral("直接指定 0–13 档"), 11, QFont::Normal, Role::Muted,
                                 fixBlock));
    fixLayout->addLayout(fixHead);

    auto *fixRow = new QHBoxLayout;
    fixRow->setContentsMargins(0, 0, 0, 0);
    fixRow->setSpacing(8);
    fixRow->addWidget(makeLabel(QStringLiteral("档位"), 11, QFont::Normal, Role::Muted, fixBlock),
                      0, Qt::AlignVCenter);
    m_fixIndex = new QSpinBox(fixBlock);
    m_fixIndex->setRange(0, 13);
    m_fixIndex->setValue(0);
    m_fixIndex->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_fixIndex->setAlignment(Qt::AlignCenter);
    m_fixIndex->setFixedSize(84, 36);
    m_fixIndex->setToolTip(QStringLiteral("fix 档位（0-13）"));
    fixRow->addWidget(m_fixIndex, 0, Qt::AlignVCenter);
    fixRow->addWidget(makeLabel(QStringLiteral("0 – 13"), 10, QFont::Normal, Role::Faint, fixBlock),
                      0, Qt::AlignVCenter);
    fixRow->addStretch(1);
    m_fixButton = new PillButton(QStringLiteral("发送 fix"), QString(), fixBlock);
    m_fixButton->setVariant(PillButton::Variant::Primary);
    m_fixButton->setPill(false);
    m_fixButton->setTextPixelSize(12);
    m_fixButton->setFixedHeight(36);
    m_fixButton->setMinimumWidth(110);
    connect(m_fixButton, &QAbstractButton::clicked, this, [this]() {
        sendCommandLine(QStringLiteral("fix %1").arg(m_fixIndex->value()));
    });
    fixRow->addWidget(m_fixButton, 0, Qt::AlignVCenter);
    fixLayout->addLayout(fixRow);
    card->body()->addWidget(fixBlock);

    auto *adjBlock = new QFrame(card);
    adjBlock->setObjectName(QStringLiteral("chargeSettingBlock"));
    auto *adjLayout = new QVBoxLayout(adjBlock);
    adjLayout->setContentsMargins(16, 13, 16, 14);
    adjLayout->setSpacing(10);

    auto *adjHead = new QHBoxLayout;
    adjHead->setContentsMargins(0, 0, 0, 0);
    adjHead->setSpacing(8);
    adjHead->addWidget(makeLabel(QStringLiteral("电压步进"), 13, QFont::DemiBold, Role::Text,
                                 adjBlock));
    QLabel *adjChip = makeLabel(QStringLiteral("adj"), 10, QFont::DemiBold, Role::Faint, adjBlock);
    adjChip->setObjectName(QStringLiteral("chargeChip"));
    adjChip->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    adjHead->addWidget(adjChip);
    adjHead->addStretch(1);
    adjHead->addWidget(makeLabel(QStringLiteral("按方向步进调节"), 11, QFont::Normal, Role::Muted,
                                 adjBlock));
    adjLayout->addLayout(adjHead);

    auto *adjRow = new QHBoxLayout;
    adjRow->setContentsMargins(0, 0, 0, 0);
    adjRow->setSpacing(8);
    adjRow->addWidget(makeLabel(QStringLiteral("方向"), 11, QFont::Normal, Role::Muted, adjBlock),
                      0, Qt::AlignVCenter);
    m_adjDir = new ChevronComboBox(adjBlock);
    m_adjDir->addItem(QStringLiteral("加 (1)"), 1);
    m_adjDir->addItem(QStringLiteral("减 (0)"), 0);
    m_adjDir->setFixedHeight(36);
    m_adjDir->setMinimumWidth(96);
    m_adjDir->setToolTip(QStringLiteral("adj 方向：1 增加 / 0 减少"));
    adjRow->addWidget(m_adjDir, 0, Qt::AlignVCenter);
    adjRow->addSpacing(4);
    adjRow->addWidget(makeLabel(QStringLiteral("电压"), 11, QFont::Normal, Role::Muted, adjBlock),
                      0, Qt::AlignVCenter);
    m_adjMv = new QSpinBox(adjBlock);
    m_adjMv->setRange(10, 5000);
    m_adjMv->setSingleStep(10);
    m_adjMv->setValue(100);
    m_adjMv->setSuffix(QStringLiteral(" mV"));
    m_adjMv->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_adjMv->setFixedHeight(36);
    m_adjMv->setMinimumWidth(120);
    m_adjMv->setToolTip(QStringLiteral("adj 调节电压，单位 mV"));
    adjRow->addWidget(m_adjMv, 0, Qt::AlignVCenter);
    adjRow->addStretch(1);
    m_adjButton = new PillButton(QStringLiteral("发送 adj"), QString(), adjBlock);
    m_adjButton->setVariant(PillButton::Variant::Primary);
    m_adjButton->setPill(false);
    m_adjButton->setTextPixelSize(12);
    m_adjButton->setFixedHeight(36);
    m_adjButton->setMinimumWidth(110);
    connect(m_adjButton, &QAbstractButton::clicked, this, [this]() {
        sendCommandLine(QStringLiteral("adj %1 %2")
                            .arg(m_adjDir->currentData().toInt())
                            .arg(m_adjMv->value()));
    });
    adjRow->addWidget(m_adjButton, 0, Qt::AlignVCenter);
    adjLayout->addLayout(adjRow);
    card->body()->addWidget(adjBlock);

    card->body()->addStretch(1);
    QLabel *hint = makeLabel(QStringLiteral("调节命令会立即通过当前连接发送，响应显示在右侧“最近输出”。"), 11,
                             QFont::Normal, Role::Faint, card);
    hint->setWordWrap(true);
    card->body()->addWidget(hint);

    layout->addWidget(card, 1);
    QWidget *preview = buildPreviewCard(page, &m_parameterPreview,
                                        QStringLiteral("chargeParamPreview"));
    preview->setFixedWidth(288);
    layout->addWidget(preview);
    return page;
}

QWidget *ChargeProtocolPage::buildCustomTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto *card = new GlassCard(page);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 16, 22, 16));
    card->setSpacing(10);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("自定义命令"), 16, QFont::Bold, Role::Text, card));
    QLabel *chip = makeLabel(QStringLiteral("最长 127 字符"), 10, QFont::DemiBold, Role::Faint, card);
    chip->setObjectName(QStringLiteral("chargeChip"));
    chip->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    header->addWidget(chip);
    header->addStretch(1);
    header->addWidget(makeLabel(QStringLiteral("Enter 直接发送"), 11, QFont::Normal, Role::Faint,
                                 card));
    card->body()->addLayout(header);

    QLabel *desc = makeLabel(QStringLiteral("向设备发送任意文本命令，回复会实时显示在下方“最近输出”与运行日志中。"),
                             11, QFont::Normal, Role::Muted, card);
    desc->setWordWrap(true);
    card->body()->addWidget(desc);

    auto *inputRow = new QHBoxLayout;
    inputRow->setContentsMargins(0, 0, 0, 0);
    inputRow->setSpacing(10);
    m_customEdit = new QLineEdit(card);
    m_customEdit->setPlaceholderText(QStringLiteral("例如：sfcp test / cap"));
    m_customEdit->setMaxLength(127);
    m_customEdit->setFixedHeight(40);
    m_customEdit->setFont(uiFont(13));
    connect(m_customEdit, &QLineEdit::returnPressed, this, &ChargeProtocolPage::sendCustomCommand);
    inputRow->addWidget(m_customEdit, 1, Qt::AlignVCenter);
    m_sendButton = new PillButton(QStringLiteral("发送"), QStringLiteral("chevron-right"), card);
    m_sendButton->setVariant(PillButton::Variant::Primary);
    m_sendButton->setTextPixelSize(12);
    m_sendButton->setIconSize(14);
    m_sendButton->setFixedHeight(40);
    m_sendButton->setMinimumWidth(104);
    connect(m_sendButton, &QAbstractButton::clicked, this, &ChargeProtocolPage::sendCustomCommand);
    inputRow->addWidget(m_sendButton, 0, Qt::AlignVCenter);
    card->body()->addLayout(inputRow);

    layout->addWidget(card);
    QWidget *preview = buildPreviewCard(page, &m_customPreview,
                                        QStringLiteral("chargeCustomPreview"));
    layout->addWidget(preview, 1);
    return page;
}

QWidget *ChargeProtocolPage::buildWaveTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto *controlCard = new GlassCard(page);
    controlCard->setRadius(20);
    controlCard->setContentMargins(QMargins(20, 12, 20, 12));
    controlCard->setSpacing(0);

    auto *toolbar = new QHBoxLayout;
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->setSpacing(10);
    toolbar->addWidget(makeLabel(QStringLiteral("采集分组"), 11, QFont::Normal, Role::Muted,
                                 controlCard),
                       0, Qt::AlignVCenter);

    m_waveGroupSwitch = new SegmentSwitcher(
        {QStringLiteral("VBUS"), QStringLiteral("CC1 + CC2"), QStringLiteral("D+ + D-")}, {}, 84,
        controlCard);
    m_waveGroupSwitch->onActivated = [this](int index) { setWaveGroup(index + 1); };
    toolbar->addWidget(m_waveGroupSwitch, 0, Qt::AlignVCenter);
    toolbar->addStretch(1);

    m_waveStatusLabel = new StatusPill(controlCard);
    m_waveStatusLabel->setText(QStringLiteral("未选择分组"));
    m_waveStatusLabel->setColor(Theme::instance().palette().textMuted);
    toolbar->addWidget(m_waveStatusLabel, 0, Qt::AlignVCenter);

    m_stopWaveButton = new PillButton(QStringLiteral("停止波形"), QStringLiteral("stop"),
                                      controlCard);
    m_stopWaveButton->setVariant(PillButton::Variant::Outline);
    m_stopWaveButton->setPill(false);
    m_stopWaveButton->setTextPixelSize(12);
    m_stopWaveButton->setIconSize(14);
    m_stopWaveButton->setFixedHeight(36);
    m_stopWaveButton->setMinimumWidth(112);
    m_stopWaveButton->setToolTip(QStringLiteral("停止波形上传（当前无采集时无操作）"));
    connect(m_stopWaveButton, &QAbstractButton::clicked, this, &ChargeProtocolPage::stopWave);
    toolbar->addWidget(m_stopWaveButton, 0, Qt::AlignVCenter);
    controlCard->body()->addLayout(toolbar);
    layout->addWidget(controlCard);

    auto *bodyRow = new QHBoxLayout;
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->setSpacing(14);

    auto *plotCard = new GlassCard(page);
    plotCard->setRadius(20);
    plotCard->setContentMargins(QMargins(20, 16, 20, 16));
    plotCard->setSpacing(12);

    auto *plotHeader = new QHBoxLayout;
    plotHeader->setContentsMargins(0, 0, 0, 0);
    plotHeader->setSpacing(8);
    plotHeader->addWidget(makeLabel(QStringLiteral("实时电压曲线"), 15, QFont::Bold, Role::Text,
                                     plotCard));
    plotHeader->addStretch(1);
    m_plotSubtitleLabel = makeLabel(QStringLiteral("200 Hz · 6s 窗口 · mV"), 10, QFont::DemiBold,
                                     Role::Faint, plotCard);
    m_plotSubtitleLabel->setObjectName(QStringLiteral("chargeChip"));
    m_plotSubtitleLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    plotHeader->addWidget(m_plotSubtitleLabel);
    plotCard->body()->addLayout(plotHeader);

    auto makeZoomButton = [plotCard](const QString &text, const QString &tooltip) {
        auto *button = new PillButton(text, QString(), plotCard);
        button->setVariant(PillButton::Variant::Outline);
        button->setPill(false);
        button->setTextPixelSize(11);
        button->setFixedHeight(30);
        button->setMinimumWidth(56);
        button->setToolTip(tooltip);
        return button;
    };

    auto *zoomRow = new QHBoxLayout;
    zoomRow->setContentsMargins(0, 0, 0, 0);
    zoomRow->setSpacing(8);
    zoomRow->addWidget(makeLabel(QStringLiteral("缩放轴"), 11, QFont::DemiBold, Role::Muted,
                                 plotCard),
                       0, Qt::AlignVCenter);
    m_zoomXAxisButton =
        makeZoomButton(QStringLiteral("X 轴"),
                       QStringLiteral("选中 X 轴：Ctrl + 滚轮连续缩放时间轴，拖动或滚轮平移历史"));
    m_zoomYAxisButton = makeZoomButton(
        QStringLiteral("Y 轴"),
        QStringLiteral("选中 Y 轴：Ctrl + 滚轮连续缩放电压轴，支持宽范围到毫伏级精细缩放"));
    zoomRow->addWidget(m_zoomXAxisButton);
    zoomRow->addWidget(m_zoomYAxisButton);
    zoomRow->addSpacing(2);
    m_zoomResetButton = makeZoomButton(
        QStringLiteral("重置"), QStringLiteral("恢复默认 6 秒窗口、最新数据位置与自动 Y 轴范围"));
    m_zoomResetButton->setMinimumWidth(54);
    zoomRow->addWidget(m_zoomResetButton);
    m_zoomFitAllButton = makeZoomButton(
        QStringLiteral("全览"), QStringLiteral("缩放至显示全部已保存历史数据并恢复自动 Y 轴"));
    m_zoomFitAllButton->setMinimumWidth(54);
    zoomRow->addWidget(m_zoomFitAllButton);
    zoomRow->addStretch(1);
    zoomRow->addWidget(makeLabel(QStringLiteral("拖动平移 · Ctrl 缩放"), 11, QFont::Normal,
                                 Role::Faint, plotCard),
                       0, Qt::AlignVCenter);
    zoomRow->addSpacing(4);
    m_zoomStateLabel = makeLabel(QStringLiteral("X 1× · Y 1×"), 10, QFont::DemiBold, Role::Faint,
                                 plotCard);
    m_zoomStateLabel->setObjectName(QStringLiteral("chargeChip"));
    m_zoomStateLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    zoomRow->addWidget(m_zoomStateLabel, 0, Qt::AlignVCenter);
    plotCard->body()->addLayout(zoomRow);

    m_plot = new ChargeWavePlot(plotCard);
    m_plot->setPeriodMs(5);
    m_plot->setToolTip(QStringLiteral(
        "拖动平移历史 · 滚轮前后浏览 · Ctrl + 滚轮缩放所选轴 · 双击重置 · "
        "悬停查看采样值 · 点击两点测量时间间隔 · 右键清除测距"));
    m_plot->setPlaceholder(wavePlaceholder());
    connect(m_plot, &ChargeWavePlot::zoomChanged, this, &ChargeProtocolPage::updateZoomUi);
    connect(m_zoomXAxisButton, &QAbstractButton::clicked, this, [this]() { selectZoomAxis(false); });
    connect(m_zoomYAxisButton, &QAbstractButton::clicked, this, [this]() { selectZoomAxis(true); });
    connect(m_zoomResetButton, &QAbstractButton::clicked, this, [this]() {
        if (m_plot)
            m_plot->resetZoom();
    });
    connect(m_zoomFitAllButton, &QAbstractButton::clicked, this, [this]() {
        if (m_plot)
            m_plot->fitAll();
    });
    selectZoomAxis(false);
    plotCard->body()->addWidget(m_plot, 1);

    m_waveHintLabel = makeLabel(QString(), 11, QFont::Normal, Role::Faint, plotCard);
    m_waveHintLabel->setWordWrap(true);
    plotCard->body()->addWidget(m_waveHintLabel);
    updateWaveHint(0);

    bodyRow->addWidget(plotCard, 1);

    auto *sidePane = new QWidget(page);
    sidePane->setFixedWidth(300);
    auto *sideLayout = new QVBoxLayout(sidePane);
    sideLayout->setContentsMargins(0, 0, 0, 0);
    sideLayout->setSpacing(14);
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
    card->setRadius(20);
    card->setContentMargins(QMargins(18, 14, 18, 16));
    card->setSpacing(10);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("当前电压"), 14, QFont::DemiBold, Role::Text, card));
    header->addStretch(1);
    QLabel *chip = makeLabel(QStringLiteral("mV"), 10, QFont::DemiBold, Role::Faint, card);
    chip->setObjectName(QStringLiteral("chargeChip"));
    chip->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    header->addWidget(chip);
    card->body()->addLayout(header);

    m_valueEmptyLabel = makeLabel(QStringLiteral("选择分组后显示最新电压"), 11, QFont::Normal,
                                   Role::Faint, card);
    m_valueEmptyLabel->setWordWrap(true);
    card->body()->addWidget(m_valueEmptyLabel);

    for (int i = 0; i < 2; ++i) {
        auto *container = new QFrame(card);
        container->setObjectName(QStringLiteral("chargeChannelBox"));
        auto *vbox = new QVBoxLayout(container);
        vbox->setContentsMargins(12, 10, 12, 10);
        vbox->setSpacing(2);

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
    card->setRadius(20);
    card->setContentMargins(QMargins(18, 14, 18, 16));
    card->setSpacing(10);

    card->body()->addWidget(makeLabel(QStringLiteral("采集状态"), 14, QFont::DemiBold, Role::Text,
                                      card));

    auto *list = new QVBoxLayout;
    list->setContentsMargins(0, 0, 0, 0);
    list->setSpacing(8);

    auto addStat = [this, card, list](const QString &caption, const QString &initial,
                                      QLabel *&valueLabel) {
        auto *row = new QFrame(card);
        row->setObjectName(QStringLiteral("chargeStatTile"));
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(12, 9, 12, 9);
        rowLayout->setSpacing(10);
        rowLayout->addWidget(makeLabel(caption, 11, QFont::Normal, Role::Muted, row), 0,
                             Qt::AlignVCenter);
        rowLayout->addStretch(1);
        valueLabel = makeLabel(initial, 13, QFont::DemiBold, Role::Text, row);
        valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        rowLayout->addWidget(valueLabel, 0, Qt::AlignVCenter);
        list->addWidget(row);
    };
    addStat(QStringLiteral("采样周期"), QStringLiteral("5 ms · 200 Hz"), m_rateLabel);
    addStat(QStringLiteral("显示 / 总点数"), QStringLiteral("0 / 0"), m_pointsLabel);
    addStat(QStringLiteral("帧序号"), QStringLiteral("--"), m_seqLabel);
    addStat(QStringLiteral("丢帧"), QStringLiteral("0"), m_droppedLabel);

    card->body()->addLayout(list);
    return card;
}

QWidget *ChargeProtocolPage::buildLogTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *card = new GlassCard(page);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 16, 22, 20));
    card->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("运行日志"), 16, QFont::Bold, Role::Text, card));
    QLabel *chip = makeLabel(QStringLiteral("设备输出与发送命令回显"), 10, QFont::DemiBold,
                             Role::Faint, card);
    chip->setObjectName(QStringLiteral("chargeChip"));
    chip->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    header->addWidget(chip);
    header->addStretch(1);

    auto *copyButton = new PillButton(QStringLiteral("复制全部"), QStringLiteral("copy"), card);
    copyButton->setVariant(PillButton::Variant::Ghost);
    copyButton->setPill(false);
    copyButton->setTextPixelSize(11);
    copyButton->setIconSize(14);
    copyButton->setFixedHeight(30);
    connect(copyButton, &QAbstractButton::clicked, this, [this]() {
        if (m_logView)
            QGuiApplication::clipboard()->setText(m_logView->toPlainText());
    });
    header->addWidget(copyButton);

    auto *clearButton = new PillButton(QStringLiteral("清空"), QString(), card);
    clearButton->setVariant(PillButton::Variant::Ghost);
    clearButton->setPill(false);
    clearButton->setTextPixelSize(11);
    clearButton->setFixedHeight(30);
    connect(clearButton, &QAbstractButton::clicked, this, [this]() {
        for (QPlainTextEdit *edit :
             {m_logView, m_protocolPreview, m_parameterPreview, m_customPreview}) {
            if (edit)
                edit->clear();
        }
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
    if (index < 0 || index >= m_pageNav.size())
        return;
    m_currentTab = index;
    for (int i = 0; i < m_pageNav.size(); ++i)
        m_pageNav[i]->setActive(i == index);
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

    const QString sunken = palette.surfaceSunken.name(QColor::HexArgb);
    const QString border = palette.border.name(QColor::HexArgb);
    const QString borderStrong = palette.borderStrong.name(QColor::HexArgb);
    const QString text = palette.text.name(QColor::HexRgb);
    const QString faint = palette.textMuted.name(QColor::HexRgb);
    const QString accent = palette.accent.name(QColor::HexRgb);
    const QString onAccent = palette.onAccent.name(QColor::HexRgb);
    const QString accentSoft = palette.accentSoft.name(QColor::HexArgb);
    const QString windowAlt = palette.windowAlt.name(QColor::HexRgb);
    const QString disabled =
        Theme::blend(palette.textMuted, palette.surfaceSunken, 0.35).name(QColor::HexRgb);

    QString qss = QStringLiteral(
        "QLineEdit, QSpinBox, QComboBox { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 9px; padding: 4px 10px; color: @TEXT@; selection-background-color: @ACCENT@;"
        " selection-color: @ON_ACCENT@; }"
        "QLineEdit:hover, QSpinBox:hover, QComboBox:hover { border-color: @BORDER_STRONG@; }"
        "QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border-color: @ACCENT@; }"
        "QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled { color: @DISABLED@; }"
        "QSpinBox::up-button, QSpinBox::down-button { width: 0px; border: none;"
        " background: transparent; }"
        "QComboBox::drop-down { border: none; width: 22px; }"
        "QComboBox QAbstractItemView { background-color: @WINDOW_ALT@; border: 1px solid @BORDER@;"
        " outline: none; padding: 4px; color: @TEXT@; }"
        "QComboBox QAbstractItemView::item { padding: 6px 10px; border-radius: 6px; color: @TEXT@; }"
        "QComboBox QAbstractItemView::item:selected { background-color: @ACCENT_SOFT@;"
        " color: @TEXT@; }"
        "QPlainTextEdit#chargeLog, QPlainTextEdit#chargeProtocolPreview,"
        " QPlainTextEdit#chargeParamPreview, QPlainTextEdit#chargeCustomPreview {"
        " background-color: @SUNKEN@; border: 1px solid @BORDER@; border-radius: 12px;"
        " padding: 10px; color: @TEXT@; selection-background-color: @ACCENT@;"
        " selection-color: @ON_ACCENT@; }"
        "QStackedWidget#chargeStack { background: transparent; border: none; }"
        "QFrame#chargeDivider { background-color: @BORDER@; border: none; }"
        "QFrame#chargeSettingBlock { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 14px; }"
        "QFrame#chargeChannelBox { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 12px; }"
        "QFrame#chargeStatTile { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 10px; }"
        "QFrame#chargeHairline { background-color: @BORDER@; border: none; }"
        "QLabel#chargeChip { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 9px; padding: 2px 8px; color: @FAINT@; }");
    qss.replace(QStringLiteral("@SUNKEN@"), sunken);
    qss.replace(QStringLiteral("@BORDER_STRONG@"), borderStrong);
    qss.replace(QStringLiteral("@BORDER@"), border);
    qss.replace(QStringLiteral("@TEXT@"), text);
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
        const QString iconName = m_mode == Mode::Cdc ? QStringLiteral("plug")
                                                     : QStringLiteral("zap");
        m_deviceBadge->setPixmap(icons::pixmap(iconName, palette.accent, 21));
        m_deviceBadge->setStyleSheet(
            QStringLiteral("QLabel { background-color: %1; border: 1px solid %2;"
                           " border-radius: 12px; }")
                .arg(accentSoft,
                     Theme::withAlpha(palette.accent, 0.24).name(QColor::HexArgb)));
    }

    for (SidebarItem *item : std::as_const(m_pageNav)) {
        if (item)
            item->refreshTheme();
    }

    const QColor placeholderColor = Theme::blend(palette.textMuted, palette.text, 0.18);
    for (QWidget *edit :
         {static_cast<QWidget *>(m_customEdit), static_cast<QWidget *>(m_logView),
          static_cast<QWidget *>(m_protocolPreview), static_cast<QWidget *>(m_parameterPreview),
          static_cast<QWidget *>(m_customPreview)}) {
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

    m_statusLabel->setColor(color);
    m_statusLabel->setText(m_statusText);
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

    m_waveStatusLabel->setColor(color);
    m_waveStatusLabel->setText(m_waveStatusText);
    m_waveStatusLabel->setToolTip(m_waveStatusText);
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
    if (m_waveGroupSwitch) {
        m_waveGroupSwitch->setCurrentIndex(
            m_activeGroup >= kWaveGroupVbus && m_activeGroup <= kWaveGroupDpdm
                ? m_activeGroup - 1
                : -1);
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
    QString text = QStringLiteral("%1 Hz · %2 窗口")
                       .arg(hz)
                       .arg(formatDurationCompact(windowSeconds));
    if (m_plot->sampleCount() > 0) {
        const double storedSeconds = m_plot->sampleCount() * double(m_periodMs) / 1000.0;
        text += QStringLiteral(" · 已存 %1").arg(formatDurationCompact(storedSeconds));
    }
    text += QStringLiteral(" · mV");
    if (m_plotSubtitleLabel->text() != text)
        m_plotSubtitleLabel->setText(text);
}

void ChargeProtocolPage::updateZoomUi()
{
    if (!m_plot)
        return;
    if (m_zoomStateLabel) {
        QString zoomText = QStringLiteral("X %1× · Y %2×")
                               .arg(formatZoomFactor(m_plot->zoomX()),
                                    formatZoomFactor(m_plot->zoomY()));
        if (m_plot->isViewingHistory())
            zoomText += QStringLiteral(" · 回看");
        if (m_zoomStateLabel->text() != zoomText)
            m_zoomStateLabel->setText(zoomText);
    }
    if (m_pointsLabel) {
        const QString text = QStringLiteral("%1 / %2")
                                 .arg(formatPointCount(qMin(m_plot->sampleCount(),
                                                            m_plot->visiblePoints())),
                                      formatPointCount(m_plot->sampleCount()));
        if (m_pointsLabel->text() != text)
            m_pointsLabel->setText(text);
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
        hint = QStringLiteral("VBUS：每 5ms 采样一次（200 Hz），默认 6 秒窗口；完整历史自动保留，可拖动平移、缩放或全览。");
        break;
    case kWaveGroupCc:
        hint = QStringLiteral("CC1 / CC2：来自 USBPD 比较器离散档位（0 / 220 / 450 / 550 / 660 / 950 / "
                              "1230 mV），完整保留采样记录。");
        break;
    case kWaveGroupDpdm:
        hint = QStringLiteral("D+ / D-：ADC2 平均电压，每 5ms 采样一次；默认 6 秒窗口，完整历史自动保留。");
        break;
    default:
        hint = QStringLiteral("每 5ms 采样一次（200 Hz），默认 6 秒窗口；完整历史自动保留，可拖动平移或缩放查看。");
        break;
    }
    m_waveHintLabel->setText(hint
                             + QStringLiteral(" 悬停查看采样值 · 点击两点测间隔（右键清除）。"));
}

void ChargeProtocolPage::resetWaveStats()
{
    m_periodMs = 5;
    if (m_plot) {
        m_plot->setPeriodMs(5);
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
        m_connectButton->setVariant(PillButton::Variant::Outline);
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
    if (mode == m_mode) {
        updateModeUi();
        return;
    }
    if (hasClient())
        disconnectDevice();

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
    if (m_modeSwitch)
        m_modeSwitch->setCurrentIndex(int(m_mode));
    if (m_usb3Controls)
        m_usb3Controls->setVisible(m_mode == Mode::Usb3);
    if (m_cdcControls)
        m_cdcControls->setVisible(m_mode == Mode::Cdc);
    if (m_transportHintLabel) {
        m_transportHintLabel->setText(
            m_mode == Mode::Cdc
                ? QStringLiteral("命令通过 USB CDC 虚拟串口发送，设备回显可在右侧“最近输出”与“运行日志”中查看。")
                : QStringLiteral("命令通过 USB3 EP3 文本通道发送，设备回显可在右侧“最近输出”与“运行日志”中查看。"));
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
        m_deviceBadge->setPixmap(icons::pixmap(iconName, palette.accent, 21));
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

void ChargeProtocolPage::connectDevice()
{
    if (hasClient())
        return;

    QString cdcPort;
    if (m_mode == Mode::Cdc) {
        cdcPort = m_serialPortCombo ? m_serialPortCombo->currentData().toString() : QString();
        if (cdcPort.isEmpty()) {
            m_statusError = true;
            m_statusText = QStringLiteral("连接失败");
            updateStatusColor();
            appendLog(QStringLiteral("[CDC] 未检测到可用串口，请检查设备连接后点击刷新\n"));
            return;
        }
    }

    m_statusError = false;
    m_connecting = true;
    m_statusText = QStringLiteral("正在连接…");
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
    m_statusText = QStringLiteral("已连接");
    if (m_mode == Mode::Cdc) {
        appendLog(QStringLiteral("[CDC] 已连接 %1（115200 8N1）\n").arg(libraryName));
    } else {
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
    m_statusText = m_connecting ? QStringLiteral("连接失败") : QStringLiteral("连接异常");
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
        updateZoomUi();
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
    appendTo(m_protocolPreview, text);
    appendTo(m_parameterPreview, text);
    appendTo(m_customPreview, text);
}

} // namespace dsto
