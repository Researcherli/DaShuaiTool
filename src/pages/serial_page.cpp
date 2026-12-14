#include "serial_page.h"

#include "app/theme.h"
#include "app/icons.h"
#include "core/settings_store.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/icon_button.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/serial_plot.h"
#include "pages/serial_multi_view.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QAbstractItemModel>
#include <QFontMetrics>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QSerialPortInfo>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QStringConverter>
#include <QSyntaxHighlighter>
#include <QTabWidget>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace dsto {
namespace {

bool g_highlightEnabled = false;

/// 命令面板条目：左侧带底色序号，中间命令，右侧含义。
class CommandItemDelegate : public QStyledItemDelegate
{
public:
    explicit CommandItemDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(0, 34);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRect row = option.rect.adjusted(2, 2, -2, -2);
        if (option.state & QStyle::State_Selected) {
            painter->fillRect(row, QColor(0xE8, 0xF0, 0xFB));
        } else if (option.state & QStyle::State_MouseOver) {
            painter->fillRect(row, QColor(0xF4, 0xF5, 0xF8));
        }

        const int number = index.data(Qt::UserRole + 2).toInt();
        const QRect badge(row.left() + 4, row.center().y() - 9, 18, 18);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(0xE3, 0xEF, 0xFB));
        painter->drawRoundedRect(badge, 5, 5);
        painter->setPen(QColor(0x0B, 0x84, 0xCC));
        painter->setFont(uiFont(10, QFont::DemiBold));
        painter->drawText(badge, Qt::AlignCenter, QString::number(number));

        const QString command = index.data(Qt::UserRole).toString();
        const QString meaning = index.data(Qt::UserRole + 1).toString();

        const QRect textRect = row.adjusted(28, 0, -8, 0);
        int meaningWidth = 0;
        if (!meaning.isEmpty()) {
            painter->setFont(uiFont(10));
            const QFontMetrics meaningMetrics(uiFont(10));
            meaningWidth = qMin(meaningMetrics.horizontalAdvance(meaning) + 8, 78);
            const QRect meaningRect(textRect.right() - meaningWidth, textRect.top(),
                                    meaningWidth, textRect.height());
            painter->setPen(QColor(0x8A, 0x8D, 0x92));
            painter->drawText(meaningRect, Qt::AlignVCenter | Qt::AlignRight,
                              meaningMetrics.elidedText(meaning, Qt::ElideRight, meaningWidth));
        }

        painter->setFont(uiFont(12));
        const QFontMetrics commandMetrics(uiFont(12));
        const int commandWidth = qMax(10, textRect.width() - meaningWidth);
        painter->setPen(QColor(0x17, 0x18, 0x1A));
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                          commandMetrics.elidedText(command, Qt::ElideRight, commandWidth));

        painter->restore();
    }
};

QString formatBytes(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(double(bytes) / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(double(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
}

/// 尝试把一行解析成多通道数值：支持 "1,2,3" 和 "{tag}1,2,3"。
bool parseValueLine(const QString &line, QVector<double> *values)
{
    QString body = line.trimmed();
    if (body.startsWith(QLatin1Char('{'))) {
        const int end = body.indexOf(QLatin1Char('}'));
        if (end < 0)
            return false;
        body = body.mid(end + 1).trimmed();
    }

    if (!body.contains(QLatin1Char(',')))
        return false;

    const QStringList parts = body.split(QLatin1Char(','));
    QVector<double> parsed;
    for (const QString &part : parts) {
        bool ok = false;
        const double value = part.trimmed().toDouble(&ok);
        if (!ok)
            return false;
        parsed.append(value);
    }

    if (parsed.isEmpty())
        return false;

    *values = parsed;
    return true;
}

/// 接收区轻量高亮：数字与常见状态词分别着色。
class SerialHighlighter : public QSyntaxHighlighter
{
public:
    explicit SerialHighlighter(QTextDocument *document)
        : QSyntaxHighlighter(document)
    {
    }

protected:
    void highlightBlock(const QString &text) override
    {
        if (!g_highlightEnabled)
            return;

        const QRegularExpression numberRe(QStringLiteral("\\b\\d+(?:\\.\\d+)?\\b"));
        auto it = numberRe.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch match = it.next();
            setFormat(match.capturedStart(), match.capturedLength(), m_number);
        }

        for (const QString &keyword : m_keywords) {
            int index = text.indexOf(keyword, 0, Qt::CaseSensitive);
            while (index >= 0) {
                setFormat(index, keyword.size(), m_keyword);
                index = text.indexOf(keyword, index + keyword.size(), Qt::CaseSensitive);
            }
        }

        // 时间戳与收发方向用颜色区分，日志层次更清楚
        static const QRegularExpression timestampRe(QStringLiteral("^\\[[^\\]]+\\]"));
        const QRegularExpressionMatch tsMatch = timestampRe.match(text);
        if (tsMatch.hasMatch())
            setFormat(tsMatch.capturedStart(), tsMatch.capturedLength(), m_timestamp);

        const int rx = text.indexOf(QStringLiteral("RX:"));
        if (rx >= 0)
            setFormat(rx, 3, m_rx);
        const int tx = text.indexOf(QStringLiteral("TX:"));
        if (tx >= 0)
            setFormat(tx, 3, m_tx);
    }

private:
    QTextCharFormat m_number = [] {
        QTextCharFormat format;
        format.setForeground(QColor(0x0B, 0x84, 0xCC));
        return format;
    }();
    QTextCharFormat m_keyword = [] {
        QTextCharFormat format;
        format.setForeground(QColor(0xC8, 0x2E, 0x39));
        format.setFontWeight(QFont::DemiBold);
        return format;
    }();
    QStringList m_keywords = {QStringLiteral("ERROR"), QStringLiteral("error"),
                              QStringLiteral("OK"), QStringLiteral("WARN"),
                              QStringLiteral("FAIL"), QStringLiteral("timeout")};
    QTextCharFormat m_timestamp = [] {
        QTextCharFormat format;
        format.setForeground(QColor(0x8A, 0x8D, 0x92));
        return format;
    }();
    QTextCharFormat m_rx = [] {
        QTextCharFormat format;
        format.setForeground(QColor(0x0B, 0x8A, 0x5F));
        format.setFontWeight(QFont::DemiBold);
        return format;
    }();
    QTextCharFormat m_tx = [] {
        QTextCharFormat format;
        format.setForeground(QColor(0x0B, 0x84, 0xCC));
        format.setFontWeight(QFont::DemiBold);
        return format;
    }();
};

} // namespace

SerialPage::SerialPage(QWidget *parent)
    : QWidget(parent)
{
    build();

    m_autoReplyRules = SettingsStore::instance()
                           .string(QStringLiteral("serial/autoReply"))
                           .split(QLatin1Char('\n'), Qt::SkipEmptyParts);

    if (m_commandButton)
        m_commandButton->setChecked(m_commandPanel && !m_commandPanel->isHidden());
    if (m_autoReplyButton)
        m_autoReplyButton->setChecked(!m_autoReplyRules.isEmpty());
    if (m_highlightButton)
        m_highlightButton->setChecked(g_highlightEnabled);

    addSerialPanel();

    if (QCoreApplication::arguments().contains(QStringLiteral("--serial-demo"))) {
        addSerialPanel();
        addSerialPanel();
        if (m_serialPanels.size() >= 2)
            switchToSerialPanel(m_serialPanels.at(1));
    }

    if (QCoreApplication::arguments().contains(QStringLiteral("--serial-settings")))
        QTimer::singleShot(600, this, [this]() { showDisplaySettings(); });
}

SerialPage::~SerialPage()
{
    for (SerialPortPanel *panel : m_serialPanels) {
        if (panel)
            panel->deleteLater();
    }
}

void SerialPage::build()
{
    setStyleSheet(QStringLiteral(R"(
        QWidget#serialTopBar, QWidget#serialMenuBar, QWidget#serialTabBar {
            background: #FFFFFF;
            border: 1px solid #E8E8EC;
            border-radius: 14px;
        }
        QPushButton#serialMenuButton {
            background: #F5F6F8;
            border: 1px solid #E8E8EC;
            border-radius: 8px;
            padding: 0 12px;
            font-size: 13px;
            font-weight: 600;
            color: #17181A;
        }
        QPushButton#serialMenuButton:hover { background: #EEF0F3; }
        QPushButton#serialMenuButton:checked {
            background: #E3EFFB;
            border-color: #0B84CC;
            color: #0B84CC;
        }
        QTabBar#serialTabs::tab {
            background: transparent;
            color: #6E7176;
            padding: 4px 10px;
            margin-right: 2px;
            border: none;
            border-bottom: 2px solid transparent;
        }
        QTabBar#serialTabs::tab:selected {
            color: #17181A;
            border-bottom-color: #0B84CC;
            font-weight: 600;
        }
    )"));

    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(metrics.pagePadding, 10, metrics.pagePadding, 14);
    root->setSpacing(8);

    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(8);
    topRow->addWidget(buildSerialTabBar());
    topRow->addStretch(1);
    topRow->addWidget(buildMenuCard());
    root->addLayout(topRow);

    auto *workRow = new QHBoxLayout;
    workRow->setContentsMargins(0, 0, 0, 0);
    workRow->setSpacing(8);

    m_serialStack = new QStackedWidget(this);
    workRow->addWidget(m_serialStack, 1);
    workRow->addWidget(buildCommandPanel());

    root->addLayout(workRow, 1);

}

QWidget *SerialPage::buildMenuCard()
{
    auto *menuCard = new QWidget(this);
    menuCard->setObjectName(QStringLiteral("serialMenuBar"));
    menuCard->setAttribute(Qt::WA_StyledBackground, true);

    auto *menuRow = new QHBoxLayout(menuCard);
    menuRow->setContentsMargins(12, 6, 12, 6);
    menuRow->setSpacing(6);

    const QColor iconColor = Theme::instance().palette().text;
    auto makeMenuButton = [&](const QString &text, const QString &iconName, bool checkable) {
        auto *button = new QPushButton(text, menuCard);
        button->setObjectName(QStringLiteral("serialMenuButton"));
        button->setFixedHeight(28);
        button->setCursor(Qt::PointingHandCursor);
        button->setCheckable(checkable);
        button->setIcon(icons::icon(iconName, iconColor, 16));
        button->setIconSize(QSize(15, 15));
        return button;
    };

    auto *plotButton = makeMenuButton(QStringLiteral("绘图"), QStringLiteral("monitor"), false);
    connect(plotButton, &QPushButton::clicked, this, [this]() {
        if (SerialPortPanel *panel = currentSerialPanel())
            panel->showPlotTab();
    });
    menuRow->addWidget(plotButton);

    m_commandButton = makeMenuButton(QStringLiteral("命令"), QStringLiteral("terminal"), true);
    connect(m_commandButton, &QPushButton::clicked, this, &SerialPage::toggleCommandPanel);
    menuRow->addWidget(m_commandButton);

    m_autoReplyButton = makeMenuButton(QStringLiteral("自动应答"), QStringLiteral("zap"), true);
    connect(m_autoReplyButton, &QPushButton::clicked, this, &SerialPage::showAutoReplyPanel);
    menuRow->addWidget(m_autoReplyButton);

    m_highlightButton = makeMenuButton(QStringLiteral("高亮"), QStringLiteral("zap"), true);
    connect(m_highlightButton, &QPushButton::clicked, this, [this]() {
        g_highlightEnabled = !g_highlightEnabled;
        if (m_highlighter)
            m_highlighter->rehighlight();
        SettingsStore::instance().setBool(QStringLiteral("serial/highlight"), g_highlightEnabled);
        if (m_highlightButton)
            m_highlightButton->setChecked(g_highlightEnabled);
    });
    menuRow->addWidget(m_highlightButton);

    auto *settingsButton = makeMenuButton(QStringLiteral("设置"), QStringLiteral("settings"), false);
    connect(settingsButton, &QPushButton::clicked, this, &SerialPage::showDisplaySettings);
    menuRow->addWidget(settingsButton);

    return menuCard;
}

QWidget *SerialPage::buildSerialTabBar()
{
    auto *bar = new QWidget(this);
    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    m_tabLayout = row;

    m_addTabButton = new QPushButton(QStringLiteral("+"), bar);
    m_addTabButton->setFixedSize(26, 26);
    m_addTabButton->setCursor(Qt::PointingHandCursor);
    m_addTabButton->setToolTip(QStringLiteral("添加串口"));
    m_addTabButton->setStyleSheet(
        QStringLiteral("QPushButton { background:#FFFFFF; border:1px solid #E8E8EC;"
                       " border-radius:8px; font-size:15px; font-weight:600; color:#17181A; }"
                       "QPushButton:hover { background:#EEF0F3; }"));
    connect(m_addTabButton, &QPushButton::clicked, this, [this]() { addSerialPanel(); });

    row->addWidget(m_addTabButton);
    row->addStretch(1);

    return bar;
}

void SerialPage::addSerialPanel()
{
    if (!m_serialStack || !m_tabLayout)
        return;
    if (m_serialPanels.size() >= 4)
        return;

    auto *panel = new SerialPortPanel(m_serialStack);
    panel->selectPortAt(m_serialPanels.size());
    m_serialPanels.append(panel);
    m_serialStack->addWidget(panel);

    // 每个 COM 标签一张独立小卡片：COM1 ● + ×
    auto *card = new QWidget(this);
    card->setAttribute(Qt::WA_StyledBackground, true);
    auto *cardLayout = new QHBoxLayout(card);
    cardLayout->setContentsMargins(8, 2, 4, 2);
    cardLayout->setSpacing(4);

    auto *mainButton = new QPushButton(card);
    mainButton->setFlat(true);
    mainButton->setCursor(Qt::PointingHandCursor);
    mainButton->setStyleSheet(
        QStringLiteral("QPushButton { border:none; background:transparent; font-weight:600;"
                       " font-size:12px; padding:0; }"));

    auto *closeButton = new QPushButton(QStringLiteral("×"), card);
    closeButton->setFlat(true);
    closeButton->setFixedSize(18, 18);
    closeButton->setCursor(Qt::PointingHandCursor);
    closeButton->setStyleSheet(
        QStringLiteral("QPushButton { border:none; background:transparent; color:#8A8D92;"
                       " font-size:12px; } QPushButton:hover { color:#C82E39; }"));

    cardLayout->addWidget(mainButton);
    cardLayout->addWidget(closeButton);

    m_tabCards.append(card);
    m_tabMainButtons.append(mainButton);
    m_tabCloseButtons.append(closeButton);

    if (m_addTabButton)
        m_tabLayout->insertWidget(m_tabLayout->indexOf(m_addTabButton), card);
    else
        m_tabLayout->insertWidget(0, card);

    connect(mainButton, &QPushButton::clicked, this, [this, panel]() {
        switchToSerialPanel(panel);
    });
    connect(closeButton, &QPushButton::clicked, this, [this, panel]() {
        const int index = m_serialPanels.indexOf(panel);
        if (index >= 0)
            removeSerialPanel(index);
    });
    connect(panel, &SerialPortPanel::stateChanged, this, [this, panel]() {
        updateSerialTab(panel);
    });

    updateSerialTab(panel);
    switchToSerialPanel(panel);
}

void SerialPage::switchToSerialPanel(SerialPortPanel *panel)
{
    const int index = m_serialPanels.indexOf(panel);
    if (index < 0)
        return;

    m_serialStack->setCurrentIndex(index);
    for (int i = 0; i < m_tabCards.size(); ++i) {
        const bool selected = (i == index);
        m_tabCards.at(i)->setStyleSheet(
            selected ? QStringLiteral("QWidget { background:#E3EFFB; border:1px solid #0B84CC;"
                                      " border-radius:8px; }")
                     : QStringLiteral("QWidget { background:#FFFFFF; border:1px solid #E8E8EC;"
                                      " border-radius:8px; }"));
    }
}

void SerialPage::updateSerialTab(SerialPortPanel *panel)
{
    const int index = m_serialPanels.indexOf(panel);
    if (index < 0 || index >= m_tabMainButtons.size())
        return;

    const QString port = panel->portLabel().isEmpty()
                             ? QStringLiteral("串口 %1").arg(index + 1)
                             : panel->portLabel();
    m_tabMainButtons.at(index)->setText(QStringLiteral("%1 ●").arg(port));
    m_tabMainButtons.at(index)->setStyleSheet(
        QStringLiteral("QPushButton { border:none; background:transparent; font-weight:600;"
                       " font-size:12px; padding:0; color:%1; }")
            .arg(panel->isOpen() ? QStringLiteral("#0B8A5F") : QStringLiteral("#C82E39")));
}

void SerialPage::removeSerialPanel(int index)
{
    if (!m_serialStack)
        return;
    if (index < 0 || index >= m_serialPanels.size())
        return;

    SerialPortPanel *panel = m_serialPanels.takeAt(index);
    m_serialStack->removeWidget(panel);
    panel->deleteLater();

    QWidget *card = m_tabCards.takeAt(index);
    m_tabMainButtons.removeAt(index);
    m_tabCloseButtons.removeAt(index);
    m_tabLayout->removeWidget(card);
    card->deleteLater();

    if (m_serialPanels.isEmpty()) {
        addSerialPanel();
        return;
    }

    const int next = qBound(0, index - 1, m_serialPanels.size() - 1);
    switchToSerialPanel(m_serialPanels.at(next));
}

SerialPortPanel *SerialPage::currentSerialPanel() const
{
    const int index = m_serialTabBar ? m_serialTabBar->currentIndex() : -1;
    if (index < 0 || index >= m_serialPanels.size())
        return nullptr;
    return m_serialPanels.at(index);
}

QWidget *SerialPage::buildTopBar()
{
    auto *container = new QWidget(this);
    auto *outer = new QVBoxLayout(container);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(8);

    // 菜单卡片：多串口在最左，其余功能在右侧
    auto *menuCard = new QWidget(container);
    menuCard->setObjectName(QStringLiteral("serialMenuBar"));
    menuCard->setAttribute(Qt::WA_StyledBackground, true);

    auto *menuRow = new QHBoxLayout(menuCard);
    menuRow->setContentsMargins(12, 6, 12, 6);
    menuRow->setSpacing(6);

    m_multiButton = new QPushButton(QStringLiteral("多串口"), menuCard);
    m_multiButton->setObjectName(QStringLiteral("serialMenuButton"));
    m_multiButton->setCheckable(true);
    m_multiButton->setFixedHeight(28);
    m_multiButton->setCursor(Qt::PointingHandCursor);
    m_multiButton->setToolTip(QStringLiteral("切换单串口 / 多串口模式"));
    m_multiButton->setIcon(icons::icon(QStringLiteral("terminal"),
                                       Theme::instance().palette().text, 16));
    m_multiButton->setIconSize(QSize(15, 15));
    connect(m_multiButton, &QPushButton::clicked, this, &SerialPage::toggleMultiMode);
    menuRow->addWidget(m_multiButton);

    menuRow->addStretch(1);

    const QColor iconColor = Theme::instance().palette().text;
    auto makeMenuButton = [&](const QString &text, const QString &iconName, bool checkable) {
        auto *button = new QPushButton(text, menuCard);
        button->setObjectName(QStringLiteral("serialMenuButton"));
        button->setFixedHeight(28);
        button->setCursor(Qt::PointingHandCursor);
        button->setCheckable(checkable);
        button->setIcon(icons::icon(iconName, iconColor, 16));
        button->setIconSize(QSize(15, 15));
        return button;
    };

    m_commandButton = makeMenuButton(QStringLiteral("命令"), QStringLiteral("terminal"), true);
    connect(m_commandButton, &QPushButton::clicked, this, &SerialPage::toggleCommandPanel);
    menuRow->addWidget(m_commandButton);

    m_autoReplyButton = makeMenuButton(QStringLiteral("自动应答"), QStringLiteral("zap"), true);
    connect(m_autoReplyButton, &QPushButton::clicked, this, &SerialPage::showAutoReplyPanel);
    menuRow->addWidget(m_autoReplyButton);

    m_highlightButton = makeMenuButton(QStringLiteral("高亮"), QStringLiteral("zap"), true);
    connect(m_highlightButton, &QPushButton::clicked, this, [this]() {
        g_highlightEnabled = !g_highlightEnabled;
        if (m_highlighter)
            m_highlighter->rehighlight();
        SettingsStore::instance().setBool(QStringLiteral("serial/highlight"), g_highlightEnabled);
        if (m_highlightButton)
            m_highlightButton->setChecked(g_highlightEnabled);
    });
    menuRow->addWidget(m_highlightButton);

    auto *settingsButton = makeMenuButton(QStringLiteral("设置"), QStringLiteral("settings"), false);
    connect(settingsButton, &QPushButton::clicked, this, &SerialPage::showDisplaySettings);
    menuRow->addWidget(settingsButton);

    outer->addWidget(menuCard);

    // 连接卡片：端口、刷新、波特率、打开、状态
    auto *connectCard = new QWidget(container);
    connectCard->setObjectName(QStringLiteral("serialTopBar"));
    connectCard->setAttribute(Qt::WA_StyledBackground, true);

    auto *row1 = new QHBoxLayout(connectCard);
    row1->setContentsMargins(14, 8, 14, 8);
    row1->setSpacing(8);

    m_portCombo = new QComboBox(connectCard);
    m_portCombo->setFixedHeight(36);
    m_portCombo->setMinimumWidth(280);
    m_portCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_portCombo->setToolTip(QStringLiteral("串口列表，括号内为设备描述"));
    row1->addWidget(m_portCombo, 1);

    m_refreshButton = new IconButton(QStringLiteral("refresh"), 36, 16, connectCard);
    m_refreshButton->setToolTip(QStringLiteral("刷新串口列表"));
    connect(m_refreshButton, &QAbstractButton::clicked, this, &SerialPage::refreshPorts);
    row1->addWidget(m_refreshButton);

    m_baudCombo = new QComboBox(connectCard);
    m_baudCombo->setEditable(true);
    for (int baud : {9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600})
        m_baudCombo->addItem(QString::number(baud), baud);
    m_baudCombo->setCurrentText(QStringLiteral("115200"));
    m_baudCombo->setMinimumWidth(104);
    m_baudCombo->setFixedHeight(36);
    row1->addWidget(m_baudCombo);

    m_connectButton = new PillButton(QStringLiteral("打开串口"), QStringLiteral("terminal"), connectCard);
    m_connectButton->setVariant(PillButton::Variant::Danger);
    m_connectButton->setTextPixelSize(12);
    m_connectButton->setMinimumWidth(120);
    m_connectButton->setFixedHeight(36);
    connect(m_connectButton, &QAbstractButton::clicked, this, &SerialPage::toggleConnection);
    row1->addWidget(m_connectButton);

    m_connectionLabel = new QLabel(QStringLiteral("● 未连接"), connectCard);
    m_connectionLabel->setFont(uiFont(11));
    row1->addWidget(m_connectionLabel);

    outer->addWidget(connectCard);
    m_connectCard = connectCard;

    return container;
}

QWidget *SerialPage::buildReceiveCard()
{
    auto *card = new GlassCard(this);
    card->setRadius(18);
    card->setContentMargins(QMargins(14, 10, 14, 12));
    card->setSpacing(6);

    m_receiveTabs = new QTabWidget(card);
    m_receiveTabs->setDocumentMode(true);

    m_saveButton = new PillButton(QStringLiteral("保存"), QStringLiteral("download"), m_receiveTabs);
    m_saveButton->setPill(false);
    m_saveButton->setTextPixelSize(12);
    connect(m_saveButton, &QAbstractButton::clicked, this, &SerialPage::saveReceive);
    m_receiveTabs->setCornerWidget(m_saveButton, Qt::TopRightCorner);

    m_receive = new QPlainTextEdit(m_receiveTabs);
    m_receive->setObjectName(QStringLiteral("serialLog"));
    m_receive->setReadOnly(true);
    m_receive->setFrameShape(QFrame::NoFrame);
    m_receive->setMaximumBlockCount(5000);
    m_receive->setPlaceholderText(QStringLiteral("数据：打开串口后这里会显示设备返回的内容"));
    m_receiveTabs->addTab(m_receive, QStringLiteral("数据"));

    m_receiveHex = new QPlainTextEdit(m_receiveTabs);
    m_receiveHex->setObjectName(QStringLiteral("serialLog"));
    m_receiveHex->setReadOnly(true);
    m_receiveHex->setFrameShape(QFrame::NoFrame);
    m_receiveHex->setMaximumBlockCount(5000);
    m_receiveHex->setPlaceholderText(QStringLiteral("HEX：原始字节视图"));
    m_receiveTabs->addTab(m_receiveHex, QStringLiteral("HEX"));

    m_receive->setFont(uiFont(m_fontSize));
    m_receiveHex->setFont(uiFont(m_fontSize));
    m_receive->installEventFilter(this);
    m_receiveHex->installEventFilter(this);

    m_highlighter = new SerialHighlighter(m_receive->document());

    m_plot = new SerialPlot(m_receiveTabs);
    m_receiveTabs->addTab(m_plot, QStringLiteral("绘图"));

    auto *valuePage = new QWidget(m_receiveTabs);
    auto *valueLayout = new QVBoxLayout(valuePage);
    valueLayout->setContentsMargins(12, 10, 12, 10);
    valueLayout->setSpacing(6);
    m_valueLabel = new QLabel(QStringLiteral("等待数据…"), valuePage);
    m_valueLabel->setFont(uiFont(22, QFont::DemiBold));
    m_valueLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    valueLayout->addWidget(m_valueLabel);
    valueLayout->addStretch(1);
    m_receiveTabs->addTab(valuePage, QStringLiteral("数值"));

    card->body()->addWidget(m_receiveTabs, 1);

    auto *searchRow = new QHBoxLayout;
    searchRow->setContentsMargins(0, 0, 0, 0);
    searchRow->setSpacing(8);

    m_showTxCheck = new QCheckBox(QStringLiteral("显示 TX"), card);
    m_showRxCheck = new QCheckBox(QStringLiteral("显示 RX"), card);
    m_showRxCheck->setChecked(true);
    searchRow->addWidget(m_showTxCheck);
    searchRow->addWidget(m_showRxCheck);

    m_filterEdit = new QLineEdit(card);
    m_filterEdit->setPlaceholderText(QStringLiteral("过滤关键字"));
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->setMinimumWidth(120);
    m_filterEdit->setMaximumWidth(160);
    m_filterEdit->setFixedHeight(28);
    searchRow->addWidget(m_filterEdit);

    m_searchEdit = new QLineEdit(card);
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索接收内容"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setFixedHeight(28);
    searchRow->addWidget(m_searchEdit, 1);

    m_searchCount = new QLabel(QStringLiteral("0 匹配"), card);
    m_searchCount->setFont(uiFont(11));
    searchRow->addWidget(m_searchCount);

    auto *prevButton = new PillButton(QStringLiteral("上一个"), QString(), card);
    prevButton->setPill(false);
    prevButton->setTextPixelSize(12);
    connect(prevButton, &QAbstractButton::clicked, this, [this]() { searchNext(true); });
    searchRow->addWidget(prevButton);

    auto *nextButton = new PillButton(QStringLiteral("下一个"), QString(), card);
    nextButton->setPill(false);
    nextButton->setTextPixelSize(12);
    connect(nextButton, &QAbstractButton::clicked, this, [this]() { searchNext(false); });
    searchRow->addWidget(nextButton);

    auto *againButton = new PillButton(QStringLiteral("重新查找"), QString(), card);
    againButton->setPill(false);
    againButton->setTextPixelSize(12);
    connect(againButton, &QAbstractButton::clicked, this, &SerialPage::updateSearchCount);
    searchRow->addWidget(againButton);

    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this]() { searchNext(false); });

    card->body()->addLayout(searchRow);

    return card;
}

QWidget *SerialPage::buildCommandPanel()
{
    auto *panel = new GlassCard(this);
    panel->setRadius(18);
    panel->setContentMargins(QMargins(12, 10, 12, 12));
    panel->setSpacing(8);
    panel->setMinimumWidth(160);
    panel->setMinimumHeight(200);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    auto *title = new QLabel(QStringLiteral("命令"), panel);
    title->setFont(uiFont(12, QFont::DemiBold));
    header->addWidget(title);
    header->addStretch(1);

    auto *hideButton = new IconButton(QStringLiteral("close"), 24, 12, panel);
    hideButton->setToolTip(QStringLiteral("隐藏命令面板"));
    connect(hideButton, &QAbstractButton::clicked, this, &SerialPage::toggleCommandPanel);
    header->addWidget(hideButton);
    panel->body()->addLayout(header);

    m_commandList = new QListWidget(panel);
    m_commandList->setFrameShape(QFrame::NoFrame);
    m_commandList->setStyleSheet(QStringLiteral("QListWidget { background: transparent; border: none; }"));
    m_commandList->setItemDelegate(new CommandItemDelegate(m_commandList));
    m_commandList->setDragDropMode(QAbstractItemView::InternalMove);
    m_commandList->setDefaultDropAction(Qt::MoveAction);
    m_commandList->setDragEnabled(true);
    m_commandList->setAcceptDrops(true);
    m_commandList->setDropIndicatorShown(true);
    m_commandList->setSelectionMode(QAbstractItemView::SingleSelection);
    connect(m_commandList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (SerialPortPanel *panel = currentSerialPanel())
            panel->sendText(item->data(Qt::UserRole).toString());
    });
    connect(m_commandList->model(), &QAbstractItemModel::rowsMoved, this,
            [this]() { renumberCommands(); });
    panel->body()->addWidget(m_commandList, 1);

    auto *manageButton = new PillButton(QStringLiteral("管理命令"), QStringLiteral("settings"), panel);
    manageButton->setPill(false);
    manageButton->setTextPixelSize(12);
    connect(manageButton, &QAbstractButton::clicked, this, [this]() {
        showCommandPanel();
        refreshCommandList();
    });
    panel->body()->addWidget(manageButton);

    m_commandPanel = panel;
    return panel;
}

QWidget *SerialPage::buildSendCard()
{
    auto *card = new GlassCard(this);
    card->setRadius(18);
    card->setContentMargins(QMargins(14, 12, 14, 12));
    card->setSpacing(8);
    card->setMinimumHeight(130);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(12);

    m_send = new QPlainTextEdit(card);
    m_send->setObjectName(QStringLiteral("serialInput"));
    m_send->setPlaceholderText(
        QStringLiteral("输入要发送的内容，支持多行；HEX 发送时用空格或逗号分隔字节"));
    m_send->setMinimumHeight(96);
    m_send->installEventFilter(this);
    row->addWidget(m_send, 1);

    auto *options = new QVBoxLayout;
    options->setContentsMargins(0, 0, 0, 0);
    options->setSpacing(4);

    // 每行时间戳 + 超时
    auto *optRow1 = new QHBoxLayout;
    optRow1->setSpacing(8);
    m_timestampCombo = new QComboBox(card);
    m_timestampCombo->addItem(QStringLiteral("时间戳关"), 0);
    m_timestampCombo->addItem(QStringLiteral("时间戳开"), 1);
    m_timestampCombo->addItem(QStringLiteral("每行时间戳"), 2);
    m_timestampCombo->addItem(QStringLiteral("自定义时间"), 3);
    m_timestampCombo->setCurrentIndex(2);
    m_timestampCombo->setFixedHeight(30);
    m_timeoutSpin = new QSpinBox(card);
    m_timeoutSpin->setRange(10, 5000);
    m_timeoutSpin->setValue(m_timeoutMs);
    m_timeoutSpin->setFixedWidth(96);
    m_timeoutSpin->setSuffix(QStringLiteral("ms"));
    m_timeoutSpin->setToolTip(QStringLiteral("数据包超时：接收分包合并显示的时间窗口"));
    optRow1->addWidget(m_timestampCombo);
    optRow1->addWidget(m_timeoutSpin);
    options->addLayout(optRow1, 1);

    // 循环发送
    auto *optRow2 = new QHBoxLayout;
    optRow2->setSpacing(8);
    m_loopCheck = new QCheckBox(QStringLiteral("循环发送"), card);
    m_loopInterval = new QSpinBox(card);
    m_loopInterval->setRange(10, 60000);
    m_loopInterval->setValue(200);
    m_loopInterval->setFixedWidth(96);
    m_loopInterval->setSuffix(QStringLiteral("ms"));
    m_loopInterval->setToolTip(QStringLiteral("循环发送间隔"));
    optRow2->addWidget(m_loopCheck);
    optRow2->addWidget(m_loopInterval);
    options->addLayout(optRow2, 1);

    // HEX 显示 / HEX 发送
    auto *optRow3 = new QHBoxLayout;
    optRow3->setSpacing(8);
    m_hexDisplayCheck = new QCheckBox(QStringLiteral("HEX 显示"), card);
    m_hexSendCheck = new QCheckBox(QStringLiteral("HEX 发送"), card);
    optRow3->addWidget(m_hexDisplayCheck);
    optRow3->addWidget(m_hexSendCheck);
    options->addLayout(optRow3, 1);

    // 回车发送 / 追加新行
    auto *optRow4 = new QHBoxLayout;
    optRow4->setSpacing(8);
    m_crCheck = new QCheckBox(QStringLiteral("回车发送"), card);
    m_lfCheck = new QCheckBox(QStringLiteral("追加新行"), card);
    m_lfCheck->setChecked(true);
    optRow4->addWidget(m_crCheck);
    optRow4->addWidget(m_lfCheck);
    options->addLayout(optRow4, 1);
    row->addLayout(options);

    auto *actions = new QVBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(6);

    m_sendButton = new PillButton(QStringLiteral("发送"), QStringLiteral("arrow-up-right"), card);
    m_sendButton->setVariant(PillButton::Variant::Primary);
    m_sendButton->setPill(false);
    m_sendButton->setTextPixelSize(13);
    m_sendButton->setMinimumWidth(136);
    m_sendButton->setMinimumHeight(40);
    m_sendButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    connect(m_sendButton, &QAbstractButton::clicked, this, &SerialPage::sendFromInput);
    actions->addWidget(m_sendButton, 1);

    m_clearButton = new PillButton(QStringLiteral("清空"), QStringLiteral("close"), card);
    m_clearButton->setVariant(PillButton::Variant::Outline);
    m_clearButton->setPill(false);
    m_clearButton->setTextPixelSize(13);
    m_clearButton->setMinimumWidth(136);
    m_clearButton->setMinimumHeight(40);
    m_clearButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    connect(m_clearButton, &QAbstractButton::clicked, this, &SerialPage::clearReceive);
    actions->addWidget(m_clearButton, 1);


    row->addLayout(actions);

    card->body()->addLayout(row);
    return card;
}

QLabel *SerialPage::buildStatusBar()
{
    m_statusLabel = new QLabel(QStringLiteral("未连接"), this);
    m_statusLabel->setFont(uiFont(11));
    m_statusLabel->setStyleSheet(
        QStringLiteral("color:%1;").arg(Theme::instance().palette().textMuted.name()));
    return m_statusLabel;
}

void SerialPage::refreshPorts()
{
    if (!m_portCombo)
        return;

    if (m_session && m_session->isOpen())
        return;

    const QString current = m_portCombo->currentData().toString();
    QSignalBlocker blocker(m_portCombo);
    m_portCombo->clear();

    const QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : ports) {
        QString label = info.portName();
        if (!info.description().isEmpty())
            label += QStringLiteral(" — ") + info.description();
        m_portCombo->addItem(label, info.portName());
    }

    if (m_portCombo->count() == 0) {
        m_portCombo->addItem(QStringLiteral("未发现串口"), QString());
        return;
    }

    int index = m_portCombo->findData(current);
    if (index < 0)
        index = m_portCombo->findData(
            SettingsStore::instance().string(QStringLiteral("serial/port")));
    if (index >= 0)
        m_portCombo->setCurrentIndex(index);
}

void SerialPage::toggleConnection()
{
    if (m_session->isOpen()) {
        m_session->close();
        saveSettings();
        updateConnectionUi();
        return;
    }

    const SerialSession::Config config = currentConfig();
    if (config.portName.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("请先选择串口"));
        return;
    }

    if (!m_session->open(config)) {
        updateConnectionUi();
        return;
    }

    m_rxBytes = m_txBytes = m_rxLast = m_txLast = m_rxRate = m_txRate = 0;
    saveSettings();
    updateConnectionUi();
    updateStats();
}

SerialSession::Config SerialPage::currentConfig() const
{
    SerialSession::Config config;
    config.portName = m_portCombo->currentData().toString();

    bool ok = false;
    const int baud = m_baudCombo->currentText().trimmed().toInt(&ok);
    config.baudRate = (ok && baud > 0) ? baud : 115200;
    config.dataBits = m_dataBits;
    config.stopBits = m_stopBits;
    config.parity = m_parity;
    config.flowControl = m_flowControl;
    config.dtr = m_dtr;
    config.rts = m_rts;
    return config;
}

void SerialPage::sendFromInput()
{
    if (!m_session->isOpen()) {
        m_statusLabel->setText(QStringLiteral("串口未打开，无法发送"));
        if (m_loopCheck->isChecked())
            m_loopCheck->setChecked(false);
        return;
    }

    const QByteArray payload = buildPayload();
    if (payload.isEmpty())
        return;

    m_session->write(payload);
    m_txBytes += payload.size();
    appendReceive(payload, true);
    updateStats();
}

QByteArray SerialPage::buildPayload() const
{
    const QString text = m_send->toPlainText();
    if (text.isEmpty())
        return {};

    QByteArray payload;
    if (m_hexSendCheck->isChecked()) {
        bool ok = false;
        payload = parseHex(text, &ok);
        if (!ok) {
            m_statusLabel->setText(QStringLiteral("HEX 格式错误，请检查输入"));
            return {};
        }
    } else {
        payload = text.toUtf8();
    }

    if (m_crCheck->isChecked())
        payload.append('\r');
    if (m_lfCheck->isChecked())
        payload.append('\n');
    return payload;
}

void SerialPage::appendReceive(const QByteArray &data, bool tx)
{
    if (!m_receive)
        return;
    if (tx && !m_showTxCheck->isChecked())
        return;
    if (!tx && !m_showRxCheck->isChecked())
        return;

    QString text = QString::fromUtf8(data);
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    const QString hex = hexString(data);

    const int tsMode = m_timestampCombo ? m_timestampCombo->currentData().toInt() : 2;
    QString tsText;
    if (tsMode == 1 || tsMode == 2)
        tsText = QStringLiteral("[%1] ").arg(timestamp());
    else if (tsMode == 3)
        tsText = QStringLiteral("[%1] ").arg(QDateTime::currentDateTime().toString(
            QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")));

    const QString prefix = tx ? QStringLiteral("TX: ") : QStringLiteral("RX: ");

    const QString filter = m_filterEdit ? m_filterEdit->text().trimmed() : QString();

    auto appendBlock = [&](QPlainTextEdit *target, const QString &content, bool feedValues) {
        if (!target)
            return;

        QStringList lines = content.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        if (lines.isEmpty()) {
            if (content.isEmpty())
                return;
            lines << content;
        }

        QStringList kept;
        for (const QString &line : lines) {
            if (!filter.isEmpty() && !line.contains(filter, Qt::CaseInsensitive))
                continue;
            kept << line;

            if (feedValues && !tx) {
                QVector<double> values;
                if (parseValueLine(line, &values)) {
                    if (m_plot)
                        m_plot->appendValues(values);
                    if (m_valueLabel) {
                        QStringList rows;
                        for (int i = 0; i < values.size() && i < 8; ++i)
                            rows << QStringLiteral("CH%1    %2")
                                        .arg(i + 1)
                                        .arg(values.at(i), 0, 'g', 7);
                        m_valueLabel->setText(rows.join(QLatin1Char('\n')));
                    }
                }
            }
        }

        if (kept.isEmpty())
            return;

        // 用户向上翻阅历史时保持视口不动；回到底部后恢复自动滚动
        const bool follow = (target == m_receive) ? m_autoScrollData : m_autoScrollHex;
        QScrollBar *scrollBar = target->verticalScrollBar();
        const int oldValue = scrollBar->value();

        // 每行单独成记录；时间戳按“关 / 开 / 每行 / 自定义”模式插入
        for (int i = 0; i < kept.size(); ++i) {
            QString linePrefix = prefix;
            if (tsMode == 2 || tsMode == 3 || (tsMode == 1 && i == 0))
                linePrefix = tsText + prefix;
            target->appendPlainText(linePrefix + kept.at(i));
        }

        if (follow)
            scrollBar->setValue(scrollBar->maximum());
        else
            scrollBar->setValue(qMin(oldValue, scrollBar->maximum()));
    };

    // 数据页：按当前显示模式
    appendBlock(m_receive, m_hexDisplayCheck->isChecked() ? hex : text, true);
    // HEX 页：始终原始字节
    appendBlock(m_receiveHex, hex, false);
}

void SerialPage::flushReceive()
{
    if (m_rxBuffer.isEmpty())
        return;

    const QByteArray chunk = m_rxBuffer;
    m_rxBuffer.clear();
    appendReceive(chunk, false);
    checkAutoReply(QString::fromUtf8(chunk));
}

void SerialPage::zoomFont(int delta)
{
    const int next = qBound(9, m_fontSize + delta, 28);
    if (next == m_fontSize)
        return;

    m_fontSize = next;
    const QFont font = uiFont(m_fontSize);
    if (m_receive)
        m_receive->setFont(font);
    if (m_receiveHex)
        m_receiveHex->setFont(font);
    SettingsStore::instance().setInt(QStringLiteral("serial/fontSize"), m_fontSize);
}

bool SerialPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_send && event->type() == QEvent::Resize) {
        const int height = qMax(40, (m_send->height() - 6) / 2);
        if (m_sendButton)
            m_sendButton->setFixedHeight(height);
        if (m_clearButton)
            m_clearButton->setFixedHeight(height);
    }

    if ((watched == m_receive || watched == m_receiveHex) && event->type() == QEvent::Wheel) {
        auto *wheelEvent = static_cast<QWheelEvent *>(event);
        if (wheelEvent->modifiers() & Qt::ControlModifier) {
            zoomFont(wheelEvent->angleDelta().y() > 0 ? 1 : -1);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SerialPage::clearReceive()
{
    if (m_receive)
        m_receive->clear();
    if (m_receiveHex)
        m_receiveHex->clear();
    if (m_plot)
        m_plot->clear();
    if (m_valueLabel)
        m_valueLabel->clear();
}

void SerialPage::saveReceive()
{
    if (!m_receive)
        return;

    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存接收数据"), QStringLiteral("serial-log.txt"),
        QStringLiteral("文本文件 (*.txt)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    QPlainTextEdit *source = m_receiveTabs && m_receiveTabs->currentIndex() == 1 ? m_receiveHex
                                                                                : m_receive;
    if (source)
        stream << source->toPlainText();
}

QStringList SerialPage::loadCommands() const
{
    return SettingsStore::instance()
        .string(QStringLiteral("serial/commands"))
        .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

void SerialPage::saveCommands(const QStringList &commands)
{
    SettingsStore::instance().setString(QStringLiteral("serial/commands"),
                                        commands.join(QLatin1Char('\n')));
}

void SerialPage::showAutoReplyPanel()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("自动应答"));
    dialog.resize(520, 420);

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    auto *hint = new QLabel(
        QStringLiteral("每行一条规则：关键字=回复内容（按 UTF-8 文本发送）。\n"
                       "收到包含关键字的 RX 数据时，自动回复一次。"),
        &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *edit = new QPlainTextEdit(&dialog);
    edit->setPlainText(m_autoReplyRules.join(QLatin1Char('\n')));
    edit->setPlaceholderText(QStringLiteral("例如：\nOK=AT+ACK\nVERSION=AT+VER?"));
    layout->addWidget(edit, 1);

    auto *row = new QHBoxLayout;
    row->addStretch(1);
    auto *saveButton = new QPushButton(QStringLiteral("保存"), &dialog);
    saveButton->setDefault(true);
    auto *cancelButton = new QPushButton(QStringLiteral("取消"), &dialog);
    row->addWidget(saveButton);
    row->addWidget(cancelButton);
    layout->addLayout(row);

    connect(saveButton, &QPushButton::clicked, &dialog, [this, edit, &dialog]() {
        m_autoReplyRules = edit->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        SettingsStore::instance().setString(QStringLiteral("serial/autoReply"),
                                            m_autoReplyRules.join(QLatin1Char('\n')));
        if (m_autoReplyButton)
            m_autoReplyButton->setChecked(!m_autoReplyRules.isEmpty());
        dialog.accept();
    });
    connect(cancelButton, &QPushButton::clicked, &dialog, &QDialog::reject);

    dialog.exec();
}

void SerialPage::checkAutoReply(const QString &text)
{
    if (!m_session->isOpen() || m_autoReplyRules.isEmpty() || text.isEmpty())
        return;

    for (const QString &rule : m_autoReplyRules) {
        const int equal = rule.indexOf(QLatin1Char('='));
        if (equal <= 0)
            continue;

        const QString key = rule.left(equal).trimmed();
        const QString reply = rule.mid(equal + 1);
        if (key.isEmpty() || reply.isEmpty())
            continue;
        if (!text.contains(key, Qt::CaseInsensitive))
            continue;

        const QByteArray payload = reply.toUtf8();
        m_session->write(payload);
        m_txBytes += payload.size();
        appendReceive(payload, true);
        updateStats();
        break;
    }
}

void SerialPage::toggleCommandPanel()
{
    if (!m_commandPanel)
        return;

    const bool visible = !m_commandPanel->isVisible();
    m_commandPanel->setVisible(visible);
    if (m_commandButton)
        m_commandButton->setChecked(visible);
    SettingsStore::instance().setBool(QStringLiteral("serial/commandPanel"), visible);
}

void SerialPage::refreshCommandList()
{
    if (!m_commandList)
        return;

    m_commandList->clear();
    const QStringList lines = loadCommands();
    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines.at(i);
        const int separator = line.indexOf(QLatin1Char('|'));
        const QString command = separator >= 0 ? line.left(separator) : line;
        const QString meaning = separator >= 0 ? line.mid(separator + 1) : QString();

        auto *item = new QListWidgetItem(m_commandList);
        item->setData(Qt::UserRole, command);
        item->setData(Qt::UserRole + 1, meaning);
        item->setData(Qt::UserRole + 2, i + 1);
        item->setFlags(item->flags() | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
    }
}

void SerialPage::renumberCommands()
{
    if (!m_commandList)
        return;

    QStringList lines;
    for (int i = 0; i < m_commandList->count(); ++i) {
        QListWidgetItem *item = m_commandList->item(i);
        item->setData(Qt::UserRole + 2, i + 1);

        const QString command = item->data(Qt::UserRole).toString();
        const QString meaning = item->data(Qt::UserRole + 1).toString();
        lines << (meaning.isEmpty() ? command : command + QLatin1Char('|') + meaning);
    }
    saveCommands(lines);
    m_commandList->viewport()->update();
}

void SerialPage::moveCommand(int delta)
{
    if (!m_commandList)
        return;

    const int row = m_commandList->currentRow();
    const int target = row + delta;
    if (row < 0 || target < 0 || target >= m_commandList->count())
        return;

    QListWidgetItem *item = m_commandList->takeItem(row);
    m_commandList->insertItem(target, item);
    m_commandList->setCurrentRow(target);
    renumberCommands();
}

void SerialPage::searchNext(bool backward)
{
    if (!m_receive || !m_searchEdit)
        return;

    const QString text = m_searchEdit->text();
    if (text.isEmpty()) {
        if (m_searchCount)
            m_searchCount->setText(QStringLiteral("0 匹配"));
        return;
    }

    QTextDocument::FindFlags flags;
    if (backward)
        flags |= QTextDocument::FindBackward;

    if (!m_receive->find(text, flags)) {
        QTextCursor cursor = m_receive->textCursor();
        cursor.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
        m_receive->setTextCursor(cursor);
        m_receive->find(text, flags);
    }

    updateSearchCount();
}

void SerialPage::updateSearchCount()
{
    if (!m_receive || !m_searchEdit || !m_searchCount)
        return;

    const QString text = m_searchEdit->text();
    if (text.isEmpty()) {
        m_searchCount->setText(QStringLiteral("0 匹配"));
        return;
    }

    int count = 0;
    const QString content = m_receive->toPlainText();
    int index = content.indexOf(text, 0, Qt::CaseInsensitive);
    while (index >= 0) {
        ++count;
        index = content.indexOf(text, index + text.size(), Qt::CaseInsensitive);
    }
    m_searchCount->setText(QStringLiteral("%1 匹配").arg(count));
}

void SerialPage::showCommandPanel()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("命令面板"));
    dialog.resize(460, 460);

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    auto *list = new QListWidget(&dialog);
    list->addItems(loadCommands());
    layout->addWidget(list, 1);

    auto *editRow = new QHBoxLayout;
    auto *edit = new QLineEdit(&dialog);
    edit->setPlaceholderText(QStringLiteral("新增命令，例如 AT+RST"));
    editRow->addWidget(edit, 1);

    auto *addButton = new QPushButton(QStringLiteral("添加"), &dialog);
    auto *removeButton = new QPushButton(QStringLiteral("删除"), &dialog);
    editRow->addWidget(addButton);
    editRow->addWidget(removeButton);
    layout->addLayout(editRow);

    auto *actionRow = new QHBoxLayout;
    actionRow->addStretch(1);
    auto *sendButton = new QPushButton(QStringLiteral("发送选中"), &dialog);
    sendButton->setDefault(true);
    auto *closeButton = new QPushButton(QStringLiteral("关闭"), &dialog);
    actionRow->addWidget(sendButton);
    actionRow->addWidget(closeButton);
    layout->addLayout(actionRow);

    auto persist = [list]() {
        QStringList commands;
        for (int i = 0; i < list->count(); ++i)
            commands << list->item(i)->text();
        return commands;
    };

    connect(addButton, &QPushButton::clicked, &dialog, [list, edit, persist, this]() {
        const QString text = edit->text().trimmed();
        if (text.isEmpty())
            return;
        list->addItem(text);
        edit->clear();
        saveCommands(persist());
    });

    connect(removeButton, &QPushButton::clicked, &dialog, [list, persist, this]() {
        const int row = list->currentRow();
        if (row < 0)
            return;
        delete list->takeItem(row);
        saveCommands(persist());
    });

    auto sendCurrent = [this, list, &dialog]() {
        QListWidgetItem *item = list->currentItem();
        if (!item)
            return;
        m_send->setPlainText(item->text());
        sendFromInput();
        dialog.accept();
    };

    connect(list, &QListWidget::itemDoubleClicked, &dialog, [&dialog, sendCurrent](QListWidgetItem *) {
        sendCurrent();
    });
    connect(sendButton, &QPushButton::clicked, &dialog, sendCurrent);
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);

    dialog.exec();
}

void SerialPage::toggleMultiMode()
{
    m_multiMode = !m_multiMode;
    if (m_stack)
        m_stack->setCurrentIndex(m_multiMode ? 1 : 0);
    if (m_connectCard)
        m_connectCard->setVisible(!m_multiMode);
    if (m_multiButton)
        m_multiButton->setChecked(m_multiMode);
}

void SerialPage::showDisplaySettings()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("串口设置"));
    dialog.resize(380, 160);

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);

    auto *label = new QLabel(
        QStringLiteral("端口、波特率、时间戳等设置现在跟随每个串口标签保存。\n"
                       "在对应串口面板上直接调整即可。"),
        &dialog);
    label->setWordWrap(true);
    layout->addWidget(label);
    layout->addStretch(1);

    auto *closeButton = new QPushButton(QStringLiteral("关闭"), &dialog);
    closeButton->setDefault(true);
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(closeButton);
    layout->addLayout(row);

    dialog.exec();
}

void SerialPage::updateStats()
{
    if (!m_statusLabel || !m_session)
        return;

    const QString state = m_session->isOpen()
        ? QStringLiteral("已连接 %1").arg(m_portCombo->currentData().toString())
        : QStringLiteral("未连接");

    m_statusLabel->setText(
        QStringLiteral("%1   ·   TX %2   ·   RX %3   ·   ↑ %4   ·   ↓ %5")
            .arg(state, formatBytes(m_txBytes), formatBytes(m_rxBytes),
                 formatBytes(m_txRate), formatBytes(m_rxRate)));
}

void SerialPage::updateConnectionUi()
{
    if (!m_connectButton)
        return;

    const bool open = m_session->isOpen();

    m_connectButton->setText(open ? QStringLiteral("关闭串口") : QStringLiteral("打开串口"));
    m_connectButton->setVariant(PillButton::Variant::Danger);

    QWidget *const paramWidgets[] = {m_portCombo, m_refreshButton, m_baudCombo};
    for (QWidget *widget : paramWidgets) {
        if (widget)
            widget->setEnabled(!open);
    }

    if (m_connectionLabel) {
        m_connectionLabel->setText(open ? QStringLiteral("● 已连接") : QStringLiteral("● 未连接"));
        m_connectionLabel->setStyleSheet(
            open ? QStringLiteral("QLabel { color:#0B8A5F; background:#E8F5EE;"
                                  " border-radius:9px; padding:3px 10px; }")
                 : QStringLiteral("QLabel { color:#6E7176; background:#F0F0F3;"
                                  " border-radius:9px; padding:3px 10px; }"));
    }

    if (!open && m_loopCheck && m_loopCheck->isChecked())
        m_loopCheck->setChecked(false);

    updateStats();
}

void SerialPage::loadSettings()
{
    SettingsStore &store = SettingsStore::instance();

    m_baudCombo->setCurrentText(store.string(QStringLiteral("serial/baud"),
                                             QStringLiteral("115200")));

    m_dataBits = store.integer(QStringLiteral("serial/dataBits"), 8);
    m_stopBits = store.integer(QStringLiteral("serial/stopBits"), 1);
    m_parity = store.integer(QStringLiteral("serial/parity"), 0);
    m_flowControl = store.integer(QStringLiteral("serial/flow"), 0);
    m_dtr = store.boolean(QStringLiteral("serial/dtr"), true);
    m_rts = store.boolean(QStringLiteral("serial/rts"), true);
    m_fontSize = qBound(9, store.integer(QStringLiteral("serial/fontSize"), 13), 28);

    m_hexDisplayCheck->setChecked(store.boolean(QStringLiteral("serial/hexDisplay"), false));
    if (m_timestampCombo) {
        const int tsMode = store.integer(QStringLiteral("serial/timestampMode"), 2);
        const int index = m_timestampCombo->findData(tsMode);
        m_timestampCombo->setCurrentIndex(index >= 0 ? index : 2);
    }
    m_showTxCheck->setChecked(store.boolean(QStringLiteral("serial/showTx"), false));
    m_showRxCheck->setChecked(store.boolean(QStringLiteral("serial/showRx"), true));

    g_highlightEnabled = store.boolean(QStringLiteral("serial/highlight"), true);

    m_hexSendCheck->setChecked(store.boolean(QStringLiteral("serial/hexSend"), false));
    m_crCheck->setChecked(store.boolean(QStringLiteral("serial/cr"), false));
    m_lfCheck->setChecked(store.boolean(QStringLiteral("serial/lf"), true));
    m_loopInterval->setValue(store.integer(QStringLiteral("serial/loopInterval"), 200));
    m_timeoutMs = qBound(10, store.integer(QStringLiteral("serial/timeoutMs"), 100), 5000);
    if (m_timeoutSpin)
        m_timeoutSpin->setValue(m_timeoutMs);

    const QFont font = uiFont(m_fontSize);
    if (m_receive)
        m_receive->setFont(font);
    if (m_receiveHex)
        m_receiveHex->setFont(font);

    refreshCommandList();
    if (m_commandPanel)
        m_commandPanel->setVisible(store.boolean(QStringLiteral("serial/commandPanel"), true));
}

void SerialPage::saveSettings()
{
    SettingsStore &store = SettingsStore::instance();

    store.setString(QStringLiteral("serial/port"), m_portCombo->currentData().toString());
    store.setString(QStringLiteral("serial/baud"), m_baudCombo->currentText());
    store.setInt(QStringLiteral("serial/dataBits"), m_dataBits);
    store.setInt(QStringLiteral("serial/stopBits"), m_stopBits);
    store.setInt(QStringLiteral("serial/parity"), m_parity);
    store.setInt(QStringLiteral("serial/flow"), m_flowControl);
    store.setBool(QStringLiteral("serial/dtr"), m_dtr);
    store.setBool(QStringLiteral("serial/rts"), m_rts);
    store.setInt(QStringLiteral("serial/fontSize"), m_fontSize);

    store.setBool(QStringLiteral("serial/hexDisplay"), m_hexDisplayCheck->isChecked());
    store.setInt(QStringLiteral("serial/timestampMode"),
                 m_timestampCombo ? m_timestampCombo->currentData().toInt() : 2);
    store.setBool(QStringLiteral("serial/showTx"), m_showTxCheck->isChecked());
    store.setBool(QStringLiteral("serial/showRx"), m_showRxCheck->isChecked());

    store.setBool(QStringLiteral("serial/hexSend"), m_hexSendCheck->isChecked());
    store.setBool(QStringLiteral("serial/cr"), m_crCheck->isChecked());
    store.setBool(QStringLiteral("serial/lf"), m_lfCheck->isChecked());
    store.setInt(QStringLiteral("serial/loopInterval"), m_loopInterval->value());
    store.setInt(QStringLiteral("serial/timeoutMs"), m_timeoutSpin ? m_timeoutSpin->value() : m_timeoutMs);
}

QString SerialPage::timestamp() const
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}

QString SerialPage::hexString(const QByteArray &data)
{
    return QString::fromLatin1(data.toHex(' ')).toUpper();
}

QByteArray SerialPage::parseHex(const QString &text, bool *ok)
{
    QString cleaned;
    for (const QChar &ch : text) {
        const ushort code = ch.unicode();
        if ((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f')
            || (code >= 'A' && code <= 'F'))
            cleaned.append(ch);
    }

    if (cleaned.isEmpty() || cleaned.size() % 2 != 0) {
        if (ok)
            *ok = false;
        return {};
    }

    QByteArray out;
    for (int i = 0; i < cleaned.size(); i += 2) {
        bool byteOk = false;
        const int value = cleaned.mid(i, 2).toInt(&byteOk, 16);
        if (!byteOk) {
            if (ok)
                *ok = false;
            return {};
        }
        out.append(static_cast<char>(value));
    }

    if (ok)
        *ok = true;
    return out;
}

} // namespace dsto
