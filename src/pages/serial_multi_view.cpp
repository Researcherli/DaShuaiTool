#include "serial_multi_view.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/serial_session.h"
#include "core/settings_store.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/icon_button.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/serial_plot.h"
#include "ui/widgets/serial_highlight.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSerialPortInfo>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStringConverter>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>

namespace dsto {
namespace {

constexpr int kMaxPanels = 4;
constexpr int kPageData = 0;
constexpr int kPageHex = 1;
constexpr int kPagePlot = 2;
constexpr int kPageValues = 3;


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

    QVector<double> parsed;
    for (const QString &part : body.split(QLatin1Char(','))) {
        bool ok = false;
        const double value = part.trimmed().toDouble(&ok);
        if (!ok || !qIsFinite(value))
            return false;
        parsed.append(value);
    }
    if (parsed.isEmpty())
        return false;
    *values = parsed;
    return true;
}

QString toHexText(const QByteArray &data)
{
    return QString::fromLatin1(data.toHex(' ')).toUpper();
}

QString formatBytes(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(double(bytes) / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(double(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
}

/// 接收区用自绘的不透明底色：滚动条槽位也跟着一起铺白，
/// 否则滚动条透明时会透出底下的旧像素（表现为右侧一条黑边）。
QPlainTextEdit *createLogView(QWidget *parent, const QString &placeholder, int fontSize)
{
    auto *view = new QPlainTextEdit(parent);
    view->setReadOnly(true);
    view->setFrameShape(QFrame::NoFrame);
    view->setMaximumBlockCount(5000);
    view->setUndoRedoEnabled(false);
    view->setFont(uiFont(fontSize));
    view->setPlaceholderText(placeholder);
    view->setAutoFillBackground(false);
    view->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background:#FFFFFF; border:none; }"
        "QScrollBar:vertical { background:#FFFFFF; width:10px; margin:0; border:none; }"
        "QScrollBar::handle:vertical { background:#D5D7DC; border-radius:3px; min-height:36px;"
        " margin:2px; }"
        "QScrollBar::handle:vertical:hover { background:#B9BCC3; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:#FFFFFF; }"
        "QScrollBar:horizontal { background:#FFFFFF; height:10px; margin:0; border:none; }"
        "QScrollBar::handle:horizontal { background:#D5D7DC; border-radius:3px; min-width:36px;"
        " margin:2px; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width:0; }"
        "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background:#FFFFFF; }"));
    return view;
}

QString timestampFor(int mode)
{
    switch (mode) {
    case 1:
    case 2:
        return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    case 3:
        return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    default:
        return QString();
    }
}

} // namespace

SerialPortPanel::SerialPortPanel(int slot, QWidget *parent)
    : QWidget(parent)
    , m_slot(qMax(1, slot))
{
    m_session = new SerialSession(this);
    build();

    m_flushTimer = new QTimer(this);
    m_flushTimer->setSingleShot(true);
    m_flushTimer->setInterval(m_timeoutMs);
    connect(m_flushTimer, &QTimer::timeout, this, &SerialPortPanel::flushReceive);

    m_loopTimer = new QTimer(this);
    connect(m_loopTimer, &QTimer::timeout, this, &SerialPortPanel::sendInput);

    m_rateTimer = new QTimer(this);
    m_rateTimer->setInterval(1000);
    connect(m_rateTimer, &QTimer::timeout, this, &SerialPortPanel::updateStats);
    m_rateTimer->start();

    connect(m_session, &SerialSession::opened, this, [this]() {
        m_errorLabel->clear();
        updateStatusUi();
        emit stateChanged();
    });
    connect(m_session, &SerialSession::closed, this, [this]() {
        if (m_loopCheck && m_loopCheck->isChecked())
            m_loopCheck->setChecked(false);
        updateStatusUi();
        emit stateChanged();
    });
    connect(m_session, &SerialSession::dataReceived, this, [this](const QByteArray &data) {
        m_rxBytes += data.size();
        m_pendingRx += data;
        if (m_flushTimer && !m_flushTimer->isActive())
            m_flushTimer->start();
    });
    connect(m_session, &SerialSession::errorOccurred, this, [this](const QString &message) {
        if (m_errorLabel)
            m_errorLabel->setText(message);
    });

    connect(m_timeoutSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        m_timeoutMs = value;
        if (m_flushTimer)
            m_flushTimer->setInterval(value);
    });

    refreshPorts();
    loadSettings();
    updateStatusUi();
    updateStats();
}

SerialPortPanel::~SerialPortPanel()
{
    if (m_session)
        m_session->close();
}

void SerialPortPanel::build()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    layout->addWidget(buildConnectRow());
    layout->addWidget(buildReceiveCard(), 1);
    layout->addWidget(buildSendCard());
}

QWidget *SerialPortPanel::buildConnectRow()
{
    auto *card = new GlassCard(this);
    card->setRadius(14);
    card->setContentMargins(QMargins(14, 8, 14, 8));

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);

    m_portCombo = new QComboBox(card);
    m_portCombo->setMinimumWidth(250);
    m_portCombo->setFixedHeight(36);
    m_portCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_portCombo->setToolTip(QStringLiteral("串口列表，括号内为设备描述"));
    connect(m_portCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { emit stateChanged(); });
    row->addWidget(m_portCombo, 1);

    m_refreshButton = new IconButton(QStringLiteral("refresh"), 36, 16, card);
    m_refreshButton->setToolTip(QStringLiteral("刷新串口列表"));
    connect(m_refreshButton, &QAbstractButton::clicked, this, &SerialPortPanel::refreshPorts);
    row->addWidget(m_refreshButton);

    m_baudCombo = new QComboBox(card);
    m_baudCombo->setEditable(true);
    for (int baud : {1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600})
        m_baudCombo->addItem(QString::number(baud), baud);
    m_baudCombo->setCurrentText(QStringLiteral("115200"));
    m_baudCombo->setMinimumWidth(104);
    m_baudCombo->setFixedHeight(36);
    m_baudCombo->setToolTip(QStringLiteral("波特率，可直接输入自定义值"));
    row->addWidget(m_baudCombo);

    m_connectButton = new PillButton(QStringLiteral("打开串口"), QStringLiteral("terminal"), card);
    m_connectButton->setVariant(PillButton::Variant::Danger);
    m_connectButton->setTextPixelSize(12);
    m_connectButton->setMinimumWidth(120);
    m_connectButton->setFixedHeight(36);
    connect(m_connectButton, &QAbstractButton::clicked, this, &SerialPortPanel::toggleConnection);
    row->addWidget(m_connectButton);

    m_statusLabel = new QLabel(QStringLiteral("● 未连接"), card);
    m_statusLabel->setFont(uiFont(11));
    m_statusLabel->setStyleSheet(
        QStringLiteral("QLabel { color:#6E7176; background:#F0F0F3; border-radius:9px;"
                       " padding:3px 10px; }"));
    row->addWidget(m_statusLabel);

    card->body()->addLayout(row);

    m_errorLabel = new QLabel(card);
    m_errorLabel->setFont(uiFont(11));
    m_errorLabel->setStyleSheet(QStringLiteral("QLabel { color:#C82E39; }"));
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setVisible(false);
    card->body()->addWidget(m_errorLabel);

    return card;
}

QWidget *SerialPortPanel::buildReceiveCard()
{
    auto *card = new GlassCard(this);
    card->setRadius(16);
    card->setContentMargins(QMargins(14, 8, 14, 10));
    card->setSpacing(8);

    // 自绘标签：QTabWidget 在半透明窗口里会出现局部不重绘，这里改成按钮 + 堆叠页
    m_pageBar = new QWidget(card);
    auto *pageRow = new QHBoxLayout(m_pageBar);
    pageRow->setContentsMargins(0, 0, 0, 0);
    pageRow->setSpacing(2);

    auto *pageRule = new QFrame(card);
    pageRule->setFixedHeight(1);
    pageRule->setStyleSheet(QStringLiteral("background:#ECECEF;"));

    m_pages = new QStackedWidget(card);

    auto addPage = [this, pageRow](const QString &text) {
        auto *button = new QPushButton(text, m_pageBar);
        button->setCheckable(true);
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedHeight(28);
        button->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; background:transparent; color:#6E7176;"
            " font-size:12px; padding:0 10px; border-bottom:2px solid transparent; }"
            "QPushButton:hover { color:#17181A; }"
            "QPushButton:checked { color:#17181A; font-weight:600;"
            " border-bottom-color:#0B84CC; }"));
        pageRow->addWidget(button);
        m_pageButtons.append(button);
        const int index = m_pageButtons.size() - 1;
        connect(button, &QPushButton::clicked, this, [this, index]() { selectPage(index); });
    };

    addPage(QStringLiteral("数据"));
    addPage(QStringLiteral("HEX"));
    addPage(QStringLiteral("绘图"));
    addPage(QStringLiteral("数值"));
    pageRow->addStretch(1);

    m_receive = createLogView(m_pages, QStringLiteral("接收数据"), m_fontSize);
    m_receive->installEventFilter(this);
    m_pages->addWidget(m_receive);

    m_receiveHex = createLogView(m_pages, QStringLiteral("HEX：原始字节"), m_fontSize);
    m_receiveHex->installEventFilter(this);
    m_pages->addWidget(m_receiveHex);

    m_plot = new SerialPlot(m_pages);
    m_pages->addWidget(m_plot);

    auto *valuePage = new QWidget(m_pages);
    auto *valueLayout = new QVBoxLayout(valuePage);
    valueLayout->setContentsMargins(12, 10, 12, 10);
    valueLayout->setSpacing(4);
    m_valueLabel = new QLabel(valuePage);
    m_valueLabel->setFont(uiFont(18, QFont::DemiBold));
    m_valueLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    valueLayout->addWidget(m_valueLabel);
    m_emptyValueLabel = new QLabel(
        QStringLiteral("数值：收到形如 1,2,3 的行后，这里显示各通道最新值"), valuePage);
    m_emptyValueLabel->setFont(uiFont(12));
    m_emptyValueLabel->setStyleSheet(QStringLiteral("QLabel { color:#8A8D92; }"));
    valueLayout->addWidget(m_emptyValueLabel);
    valueLayout->addStretch(1);
    m_pages->addWidget(valuePage);

    m_highlighter = new SerialLogHighlighter(m_receive->document());
    m_highlighter->setActive(m_highlightEnabled);

    connect(m_receive->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        QScrollBar *bar = m_receive->verticalScrollBar();
        m_autoScrollData = (value >= bar->maximum() - 2);
    });
    connect(m_receiveHex->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        QScrollBar *bar = m_receiveHex->verticalScrollBar();
        m_autoScrollHex = (value >= bar->maximum() - 2);
    });

    // 第一行：页签在左，搜索/保存靠右，省掉原来多出来的一整行
    m_searchEdit = new QLineEdit(card);
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索接收内容"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setFixedHeight(26);
    m_searchEdit->setFixedWidth(180);

    m_searchCount = new QLabel(QStringLiteral("0 匹配"), card);
    m_searchCount->setFont(uiFont(11));
    m_searchCount->setStyleSheet(QStringLiteral("QLabel { color:#8A8D92; }"));
    m_searchCount->setMinimumWidth(52);

    auto *prevButton = new PillButton(QStringLiteral("上一个"), QString(), card);
    prevButton->setPill(false);
    prevButton->setTextPixelSize(12);
    prevButton->setFixedHeight(26);
    connect(prevButton, &QAbstractButton::clicked, this, [this]() { searchNext(true); });

    auto *nextButton = new PillButton(QStringLiteral("下一个"), QString(), card);
    nextButton->setPill(false);
    nextButton->setTextPixelSize(12);
    nextButton->setFixedHeight(26);
    connect(nextButton, &QAbstractButton::clicked, this, [this]() { searchNext(false); });

    auto *saveButton = new PillButton(QStringLiteral("保存"), QStringLiteral("download"), card);
    saveButton->setPill(false);
    saveButton->setTextPixelSize(12);
    saveButton->setFixedHeight(26);
    connect(saveButton, &QAbstractButton::clicked, this, &SerialPortPanel::saveLog);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &SerialPortPanel::updateSearchCount);
    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this]() { searchNext(false); });


    auto *headRow = new QHBoxLayout;
    headRow->setContentsMargins(0, 0, 0, 0);
    headRow->setSpacing(6);
    headRow->addWidget(m_pageBar);
    headRow->addStretch(1);
    headRow->addWidget(m_searchEdit);
    headRow->addWidget(m_searchCount);
    headRow->addWidget(prevButton);
    headRow->addWidget(nextButton);
    headRow->addWidget(saveButton);

    // 第二行：收发开关 + 过滤，统计靠右
    m_showTxCheck = new QCheckBox(QStringLiteral("显示 TX"), card);
    m_showTxCheck->setChecked(true);
    m_showRxCheck = new QCheckBox(QStringLiteral("显示 RX"), card);
    m_showRxCheck->setChecked(true);

    m_filterEdit = new QLineEdit(card);
    m_filterEdit->setPlaceholderText(QStringLiteral("过滤关键字"));
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->setFixedHeight(26);
    m_filterEdit->setMaximumWidth(150);

    m_statsLabel = new QLabel(card);
    m_statsLabel->setFont(uiFont(11));
    m_statsLabel->setStyleSheet(QStringLiteral("QLabel { color:#8A8D92; }"));

    auto *toolRow = new QHBoxLayout;
    toolRow->setContentsMargins(0, 0, 0, 0);
    toolRow->setSpacing(10);
    toolRow->addWidget(m_showTxCheck);
    toolRow->addWidget(m_showRxCheck);
    toolRow->addWidget(m_filterEdit);
    toolRow->addStretch(1);
    toolRow->addWidget(m_statsLabel);

    card->body()->addLayout(headRow);
    card->body()->addWidget(pageRule);
    card->body()->addWidget(m_pages, 1);
    card->body()->addLayout(toolRow);

    selectPage(kPageData);
    return card;
}

QWidget *SerialPortPanel::buildSendCard()
{
    auto *card = new GlassCard(this);
    card->setRadius(16);
    card->setContentMargins(QMargins(14, 10, 14, 10));
    card->setFixedHeight(150);

    auto *sendRow = new QHBoxLayout;
    sendRow->setContentsMargins(0, 0, 0, 0);
    sendRow->setSpacing(10);

    m_send = new QPlainTextEdit(card);
    m_send->setMinimumHeight(96);
    m_send->setPlaceholderText(QStringLiteral("发送内容（HEX 发送时用空格或逗号分隔字节）"));
    m_send->setFont(uiFont(13));
    m_send->setStyleSheet(QStringLiteral("QPlainTextEdit { background:#FFFFFF; border:none; }"));
    sendRow->addWidget(m_send, 1);

    // 发送选项：三行，一眼能扫完
    auto *options = new QVBoxLayout;
    options->setContentsMargins(0, 0, 0, 0);
    options->setSpacing(6);

    m_timestampCombo = new QComboBox(card);
    m_timestampCombo->addItem(QStringLiteral("时间戳关"), 0);
    m_timestampCombo->addItem(QStringLiteral("每批次时间戳"), 1);
    m_timestampCombo->addItem(QStringLiteral("每行时间戳"), 2);
    m_timestampCombo->addItem(QStringLiteral("完整时间"), 3);
    m_timestampCombo->setCurrentIndex(2);
    m_timestampCombo->setFixedWidth(126);
    m_timestampCombo->setToolTip(QStringLiteral("接收区每行的时间戳样式"));

    m_timeoutSpin = new QSpinBox(card);
    m_timeoutSpin->setRange(10, 5000);
    m_timeoutSpin->setValue(100);
    m_timeoutSpin->setFixedWidth(64);
    m_timeoutSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_timeoutSpin->setToolTip(QStringLiteral("分包超时：串口数据静默这么久后合并成一批显示"));
    auto *timeoutRow = new QHBoxLayout;
    timeoutRow->setContentsMargins(0, 0, 0, 0);
    timeoutRow->setSpacing(6);
    timeoutRow->addWidget(m_timestampCombo);
    timeoutRow->addWidget(m_timeoutSpin);
    auto *timeoutLabel = new QLabel(QStringLiteral("ms 分包"), card);
    timeoutLabel->setFont(uiFont(12));
    timeoutRow->addWidget(timeoutLabel);
    timeoutRow->addStretch(1);
    options->addLayout(timeoutRow);

    m_loopCheck = new QCheckBox(QStringLiteral("循环发送"), card);
    m_loopInterval = new QSpinBox(card);
    m_loopInterval->setRange(10, 60000);
    m_loopInterval->setValue(200);
    m_loopInterval->setFixedWidth(64);
    m_loopInterval->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_loopInterval->setToolTip(QStringLiteral("循环发送间隔"));
    auto *loopRow = new QHBoxLayout;
    loopRow->setContentsMargins(0, 0, 0, 0);
    loopRow->setSpacing(6);
    loopRow->addWidget(m_loopCheck);
    loopRow->addWidget(m_loopInterval);
    auto *loopLabel = new QLabel(QStringLiteral("ms/次"), card);
    loopLabel->setFont(uiFont(12));
    loopRow->addWidget(loopLabel);
    loopRow->addStretch(1);
    options->addLayout(loopRow);

    connect(m_loopCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (!m_loopTimer)
            return;
        if (!checked) {
            m_loopTimer->stop();
            return;
        }
        if (!isOpen()) {
            m_loopCheck->setChecked(false);
            m_errorLabel->setText(QStringLiteral("串口未打开，无法循环发送"));
            m_errorLabel->setVisible(true);
            return;
        }
        m_loopTimer->setInterval(m_loopInterval->value());
        m_loopTimer->start();
    });
    connect(m_loopInterval, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_loopTimer && m_loopTimer->isActive())
            m_loopTimer->setInterval(value);
    });

    m_hexDisplayCheck = new QCheckBox(QStringLiteral("HEX显示"), card);
    m_hexDisplayCheck->setToolTip(QStringLiteral("数据页按十六进制显示（只影响之后收到的内容）"));
    m_hexSendCheck = new QCheckBox(QStringLiteral("HEX发送"), card);
    m_hexSendCheck->setToolTip(QStringLiteral("发送前把输入内容按十六进制解析"));
    m_crCheck = new QCheckBox(QStringLiteral("回车发送"), card);
    m_lfCheck = new QCheckBox(QStringLiteral("追加新行"), card);
    m_lfCheck->setChecked(true);

    auto *flagsRow = new QHBoxLayout;
    flagsRow->setContentsMargins(0, 0, 0, 0);
    flagsRow->setSpacing(10);
    flagsRow->addWidget(m_hexDisplayCheck);
    flagsRow->addWidget(m_hexSendCheck);
    flagsRow->addWidget(m_crCheck);
    flagsRow->addWidget(m_lfCheck);
    flagsRow->addStretch(1);
    options->addLayout(flagsRow);

    sendRow->addLayout(options);

    auto *actions = new QVBoxLayout;
    actions->setSpacing(6);

    auto *sendButton = new QPushButton(QStringLiteral("发送"), card);
    sendButton->setMinimumWidth(138);
    sendButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    sendButton->setCursor(Qt::PointingHandCursor);
    sendButton->setStyleSheet(
        QStringLiteral("QPushButton { background:#0B84CC; color:#FFFFFF; border:none;"
                       " border-radius:8px; font-weight:600; font-size:14px; }"
                       "QPushButton:hover { background:#0E93E0; }"
                       "QPushButton:disabled { background:#F3F4F6; color:#9A9DA2; }"));
    connect(sendButton, &QPushButton::clicked, this, &SerialPortPanel::sendInput);
    actions->addWidget(sendButton, 1);

    auto *clearButton = new QPushButton(QStringLiteral("清空"), card);
    clearButton->setMinimumWidth(138);
    clearButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    clearButton->setCursor(Qt::PointingHandCursor);
    clearButton->setStyleSheet(
        QStringLiteral("QPushButton { background:#FFFFFF; color:#6E7176;"
                       " border:1px solid #E8E8EC; border-radius:8px; font-size:14px; }"
                       "QPushButton:hover { background:#F5F6F8; }"));
    connect(clearButton, &QPushButton::clicked, this, &SerialPortPanel::clearAll);
    actions->addWidget(clearButton, 1);

    sendRow->addLayout(actions);
    card->body()->addLayout(sendRow);
    return card;
}

QString SerialPortPanel::portLabel() const
{
    return m_portCombo ? m_portCombo->currentData().toString() : QString();
}

bool SerialPortPanel::isOpen() const
{
    return m_session && m_session->isOpen();
}

void SerialPortPanel::refreshPorts()
{
    if (!m_portCombo || isOpen())
        return;

    const QString current = m_portCombo->currentData().toString();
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
    } else {
        int index = m_portCombo->findData(current);
        if (index < 0 && !m_loading)
            index = 0;
        if (index >= 0)
            m_portCombo->setCurrentIndex(index);
    }
}

void SerialPortPanel::toggleConnection()
{
    if (isOpen()) {
        m_session->close();
        saveSettings();
        return;
    }

    SerialSession::Config config;
    config.portName = portLabel();
    bool ok = false;
    const int baud = m_baudCombo->currentText().toInt(&ok);
    config.baudRate = (ok && baud > 0) ? baud : 115200;
    config.dataBits = m_dataBits;
    config.stopBits = m_stopBits;
    config.parity = m_parity;
    config.flowControl = m_flowControl;
    config.dtr = m_dtr;
    config.rts = m_rts;

    if (config.portName.isEmpty()) {
        m_errorLabel->setText(QStringLiteral("请先选择串口"));
        m_errorLabel->setVisible(true);
        return;
    }

    if (!m_session->open(config))
        return;

    resetCounters();
    saveSettings();
}

void SerialPortPanel::applyParameterDefaults()
{
    // 参数由 loadSettings / 参数弹窗维护，这里只负责把状态反映到按钮提示上
    if (m_connectButton) {
        m_connectButton->setToolTip(QStringLiteral("%1%2%3%4")
                                        .arg(m_dataBits)
                                        .arg(m_parity == 0 ? QStringLiteral("N")
                                                           : m_parity == 1 ? QStringLiteral("E")
                                                                           : QStringLiteral("O"))
                                        .arg(m_stopBits)
                                        .arg(m_flowControl == 0 ? QString()
                                                                : m_flowControl == 1
                                                                      ? QStringLiteral(" RTS/CTS")
                                                                      : QStringLiteral(" XON/XOFF")));
    }
}

void SerialPortPanel::updateStatusUi()
{
    const bool open = isOpen();

    if (m_connectButton) {
        m_connectButton->setText(open ? QStringLiteral("关闭串口")
                                      : QStringLiteral("打开串口"));
        // 已连接：绿色（状态一眼可见）；未连接：红色（提示可以打开）
        m_connectButton->setVariant(open ? PillButton::Variant::Success
                                         : PillButton::Variant::Danger);
    }

    if (m_portCombo)
        m_portCombo->setEnabled(!open);
    if (m_baudCombo)
        m_baudCombo->setEnabled(!open);
    if (m_refreshButton)
        m_refreshButton->setEnabled(!open);

    if (m_statusLabel) {
        m_statusLabel->setText(open ? QStringLiteral("● 已连接") : QStringLiteral("● 未连接"));
        m_statusLabel->setStyleSheet(
            open ? QStringLiteral("QLabel { color:#0B8A5F; background:#E8F5EE; border-radius:9px;"
                                  " padding:3px 10px; }")
                 : QStringLiteral("QLabel { color:#6E7176; background:#F0F0F3; border-radius:9px;"
                                  " padding:3px 10px; }"));
    }

    if (m_statsLabel)
        updateStats();
}

void SerialPortPanel::resetCounters()
{
    m_rxBytes = m_txBytes = 0;
    m_rxRate = m_txRate = 0;
    m_rxLast = m_txLast = 0;
    updateStats();
}

void SerialPortPanel::zoomFont(int delta)
{
    // delta == -100 视为“恢复默认字号”
    const int next = (delta == -100) ? 13 : qBound(9, m_fontSize + delta, 28);
    if (next == m_fontSize)
        return;

    m_fontSize = next;
    const QFont font = uiFont(m_fontSize);
    if (m_receive)
        m_receive->setFont(font);
    if (m_receiveHex)
        m_receiveHex->setFont(font);
    if (m_send)
        m_send->setFont(font);

    if (m_receive)
        m_receive->viewport()->update();
    if (m_receiveHex)
        m_receiveHex->viewport()->update();

    SettingsStore::instance().setInt(settingsKey(QStringLiteral("fontSize")), m_fontSize);
}

bool SerialPortPanel::eventFilter(QObject *watched, QEvent *event)
{
    // 接收区 / HEX 区里 Ctrl + 滚轮缩放字号（与常见串口工具一致）
    if ((watched == m_receive || watched == m_receiveHex) && event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (wheel->modifiers() & Qt::ControlModifier) {
            const int steps = wheel->angleDelta().y();
            zoomFont(steps > 0 ? 1 : -1);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SerialPortPanel::updateStats()
{
    if (!m_statsLabel)
        return;

    m_rxRate = qMax<qint64>(0, m_rxBytes - m_rxLast);
    m_txRate = qMax<qint64>(0, m_txBytes - m_txLast);
    m_rxLast = m_rxBytes;
    m_txLast = m_txBytes;

    m_statsLabel->setText(QStringLiteral("TX %1（%2/s）   ·   RX %3（%4/s）%5")
                              .arg(formatBytes(m_txBytes), formatBytes(m_txRate),
                                   formatBytes(m_rxBytes), formatBytes(m_rxRate),
                                   isOpen() ? QStringLiteral("   ·   ")
                                                  + portLabel()
                                            : QString()));
}

void SerialPortPanel::selectPage(int index)
{
    if (!m_pages || index < 0 || index >= m_pageButtons.size())
        return;

    m_pages->setCurrentIndex(index);
    updatePageStyles();
}

void SerialPortPanel::updatePageStyles()
{
    if (!m_pages)
        return;
    for (int i = 0; i < m_pageButtons.size(); ++i)
        m_pageButtons.at(i)->setChecked(i == m_pages->currentIndex());
}

void SerialPortPanel::showPlotPage()
{
    selectPage(kPagePlot);
}

void SerialPortPanel::setHighlightEnabled(bool enabled)
{
    m_highlightEnabled = enabled;
    if (m_highlighter)
        m_highlighter->setActive(enabled);
}

void SerialPortPanel::reloadHighlightRules()
{
    if (m_highlighter)
        m_highlighter->setRules(loadHighlightRules());
}

void SerialPortPanel::setAutoReplyRules(const QStringList &rules)
{
    m_autoReplyRules = rules;
}

void SerialPortPanel::sendText(const QString &text)
{
    if (!m_send)
        return;
    m_send->setPlainText(text);
    sendInput();
}

void SerialPortPanel::focusInput()
{
    if (m_send)
        m_send->setFocus();
}

void SerialPortPanel::showParameterDialog()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("串口参数 · %1")
                              .arg(portLabel().isEmpty() ? QStringLiteral("未选择端口")
                                                         : portLabel()));
    dialog.resize(320, 260);

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(12);

    auto *form = new QFormLayout;
    form->setSpacing(8);

    auto *bitsCombo = new QComboBox(&dialog);
    for (int bits : {5, 6, 7, 8})
        bitsCombo->addItem(QString::number(bits), bits);
    bitsCombo->setCurrentIndex(bitsCombo->findData(m_dataBits));
    form->addRow(QStringLiteral("数据位"), bitsCombo);

    auto *stopCombo = new QComboBox(&dialog);
    stopCombo->addItem(QStringLiteral("1"), 1);
    stopCombo->addItem(QStringLiteral("1.5"), 3);
    stopCombo->addItem(QStringLiteral("2"), 2);
    stopCombo->setCurrentIndex(stopCombo->findData(m_stopBits));
    form->addRow(QStringLiteral("停止位"), stopCombo);

    auto *parityCombo = new QComboBox(&dialog);
    parityCombo->addItem(QStringLiteral("无 (None)"), 0);
    parityCombo->addItem(QStringLiteral("偶 (Even)"), 1);
    parityCombo->addItem(QStringLiteral("奇 (Odd)"), 2);
    parityCombo->addItem(QStringLiteral("Mark"), 3);
    parityCombo->addItem(QStringLiteral("Space"), 4);
    parityCombo->setCurrentIndex(qBound(0, parityCombo->findData(m_parity), 4));
    form->addRow(QStringLiteral("校验位"), parityCombo);

    auto *flowCombo = new QComboBox(&dialog);
    flowCombo->addItem(QStringLiteral("无"), 0);
    flowCombo->addItem(QStringLiteral("硬件 RTS/CTS"), 1);
    flowCombo->addItem(QStringLiteral("软件 XON/XOFF"), 2);
    flowCombo->setCurrentIndex(qBound(0, flowCombo->findData(m_flowControl), 2));
    form->addRow(QStringLiteral("流控"), flowCombo);

    auto *flags = new QHBoxLayout;
    auto *dtrCheck = new QCheckBox(QStringLiteral("DTR"), &dialog);
    dtrCheck->setChecked(m_dtr);
    auto *rtsCheck = new QCheckBox(QStringLiteral("RTS"), &dialog);
    rtsCheck->setChecked(m_rts);
    flags->addWidget(dtrCheck);
    flags->addWidget(rtsCheck);
    flags->addStretch(1);
    form->addRow(QStringLiteral("控制线"), flags);

    layout->addLayout(form);

    auto *hint = new QLabel(QStringLiteral("参数在下次打开串口时生效；已连接时也可先保存，关闭后重开。"),
                            &dialog);
    hint->setWordWrap(true);
    hint->setFont(uiFont(11));
    layout->addWidget(hint);
    layout->addStretch(1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted)
        return;

    m_dataBits = bitsCombo->currentData().toInt();
    m_stopBits = stopCombo->currentData().toInt();
    m_parity = parityCombo->currentData().toInt();
    m_flowControl = flowCombo->currentData().toInt();
    m_dtr = dtrCheck->isChecked();
    m_rts = rtsCheck->isChecked();

    applyParameterDefaults();
    saveSettings();
}

void SerialPortPanel::sendInput()
{
    if (!m_send)
        return;

    if (!isOpen()) {
        m_errorLabel->setText(QStringLiteral("串口未打开，无法发送"));
        m_errorLabel->setVisible(true);
        if (m_loopCheck && m_loopCheck->isChecked())
            m_loopCheck->setChecked(false);
        return;
    }

    const QString text = m_send->toPlainText();
    if (text.isEmpty())
        return;

    QByteArray payload;
    QString logText = text;
    if (m_hexSendCheck && m_hexSendCheck->isChecked()) {
        QString cleaned;
        for (const QChar &ch : text) {
            const ushort code = ch.unicode();
            if ((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f')
                || (code >= 'A' && code <= 'F'))
                cleaned.append(ch);
        }
        if (cleaned.isEmpty() || cleaned.size() % 2 != 0) {
            m_errorLabel->setText(QStringLiteral("HEX 发送格式错误：请填入偶数个十六进制字符"));
            m_errorLabel->setVisible(true);
            return;
        }
        payload = QByteArray::fromHex(cleaned.toLatin1());
        logText = toHexText(payload);
    } else {
        payload = text.toUtf8();
    }

    if (m_crCheck && m_crCheck->isChecked())
        payload.append('\r');
    if (m_lfCheck && m_lfCheck->isChecked())
        payload.append('\n');

    if (payload.isEmpty())
        return;

    m_errorLabel->clear();
    m_errorLabel->setVisible(false);
    writeBytes(payload, logText);
}

void SerialPortPanel::writeBytes(const QByteArray &payload, const QString &logText)
{
    if (!m_session || !m_session->isOpen())
        return;

    m_session->write(payload);
    m_txBytes += payload.size();
    appendReceive(payload, true, logText);
    updateStats();
}

void SerialPortPanel::appendReceive(const QByteArray &raw, bool tx, const QString &overrideText)
{
    if (!m_receive || !m_receiveHex)
        return;

    if (tx && m_showTxCheck && !m_showTxCheck->isChecked())
        return;
    if (!tx && m_showRxCheck && !m_showRxCheck->isChecked())
        return;

    QString text = overrideText;
    if (text.isEmpty())
        text = QString::fromUtf8(raw);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.isEmpty())
        return;

    const int mode = m_timestampCombo ? m_timestampCombo->currentData().toInt() : 2;
    const QString stamp = timestampFor(mode);
    const QString tag = tx ? QStringLiteral("TX") : QStringLiteral("RX");

    const bool hexDisplay = m_hexDisplayCheck && m_hexDisplayCheck->isChecked();
    const QString filter = m_filterEdit ? m_filterEdit->text().trimmed() : QString();

    // 数据页
    QStringList kept;
    for (int i = 0; i < lines.size(); ++i) {
        if (!filter.isEmpty() && !lines.at(i).contains(filter, Qt::CaseInsensitive))
            continue;

        QString body = hexDisplay ? toHexText(lines.at(i).toUtf8()) : lines.at(i);
        QString prefix;
        if (mode == 2 || mode == 3)
            prefix = QStringLiteral("[%1] ").arg(stamp);
        else if (mode == 1 && kept.isEmpty())
            prefix = QStringLiteral("[%1] ").arg(stamp);
        kept << prefix + tag + QStringLiteral(": ") + body;
    }

    if (!kept.isEmpty()) {
        const bool follow = m_autoScrollData;
        QScrollBar *bar = m_receive->verticalScrollBar();
        const int oldValue = bar->value();
        m_receive->appendPlainText(kept.join(QLatin1Char('\n')));
        bar->setValue(follow ? bar->maximum() : qMin(oldValue, bar->maximum()));
        m_receive->viewport()->update();
    }

    // HEX 页：始终累积
    {
        QString hexPrefix;
        if (mode == 2 || mode == 3)
            hexPrefix = QStringLiteral("[%1] ").arg(stamp);
        else if (mode == 1)
            hexPrefix = QStringLiteral("[%1] ").arg(stamp);
        const QString hexLine = hexPrefix + tag + QStringLiteral(": ") + toHexText(raw);
        const bool follow = m_autoScrollHex;
        QScrollBar *bar = m_receiveHex->verticalScrollBar();
        const int oldValue = bar->value();
        m_receiveHex->appendPlainText(hexLine);
        bar->setValue(follow ? bar->maximum() : qMin(oldValue, bar->maximum()));
        m_receiveHex->viewport()->update();
    }

    if (tx)
        return;

    // 绘图 / 数值：始终累积，不依赖当前页
    QVector<QVector<double>> rows;
    for (const QString &line : lines) {
        QVector<double> values;
        if (parseValueLine(line, &values))
            rows << values;
    }

    if (!rows.isEmpty()) {
        if (m_plot)
            m_plot->appendValuesBatch(rows);
        if (m_valueLabel) {
            const QVector<double> &values = rows.last();
            QStringList valueRows;
            for (int i = 0; i < values.size() && i < 8; ++i)
                valueRows << QStringLiteral("CH%1    %2").arg(i + 1).arg(values.at(i), 0, 'g', 7);
            m_valueLabel->setText(valueRows.join(QLatin1Char('\n')));
        }
        if (m_emptyValueLabel)
            m_emptyValueLabel->setVisible(false);
    }

    if (m_searchEdit && !m_searchEdit->text().isEmpty())
        updateSearchCount();
}

void SerialPortPanel::flushReceive()
{
    if (m_pendingRx.isEmpty())
        return;

    const QByteArray raw = m_pendingRx;
    m_pendingRx.clear();

    appendReceive(raw, false, QString());
    checkAutoReply(QString::fromUtf8(raw));
}


void SerialPortPanel::checkAutoReply(const QString &text)
{
    if (!isOpen() || m_autoReplyRules.isEmpty() || text.isEmpty())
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

        writeBytes(reply.toUtf8(), reply);
        break;
    }
}

void SerialPortPanel::clearAll()
{
    if (m_receive) {
        m_receive->clear();
        m_receive->viewport()->update();
    }
    if (m_receiveHex) {
        m_receiveHex->clear();
        m_receiveHex->viewport()->update();
    }
    if (m_plot)
        m_plot->clear();
    if (m_valueLabel)
        m_valueLabel->clear();
    if (m_emptyValueLabel)
        m_emptyValueLabel->setVisible(true);
    m_pendingRx.clear();
    updateSearchCount();
}

void SerialPortPanel::saveLog()
{
    const int page = m_pages ? m_pages->currentIndex() : kPageData;
    QPlainTextEdit *source = (page == kPageHex) ? m_receiveHex : m_receive;
    if (!source)
        return;

    const QString defaultName =
        QStringLiteral("serial-%1-%2.txt")
            .arg(portLabel().isEmpty() ? QStringLiteral("log") : portLabel(),
                 QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存接收数据"), defaultName, QStringLiteral("文本文件 (*.txt)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_errorLabel->setText(QStringLiteral("保存失败：%1").arg(file.errorString()));
        m_errorLabel->setVisible(true);
        return;
    }

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << source->toPlainText();
}

void SerialPortPanel::searchNext(bool backward)
{
    if (!m_searchEdit || !m_receive)
        return;

    QPlainTextEdit *target = (m_pages && m_pages->currentIndex() == kPageHex) ? m_receiveHex
                                                                             : m_receive;
    const QString text = m_searchEdit->text();
    if (text.isEmpty())
        return;

    QTextDocument::FindFlags flags;
    if (backward)
        flags |= QTextDocument::FindBackward;

    if (!target->find(text, flags)) {
        QTextCursor cursor = target->textCursor();
        cursor.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
        target->setTextCursor(cursor);
        target->find(text, flags);
    }
    updateSearchCount();
}

void SerialPortPanel::updateSearchCount()
{
    if (!m_searchCount || !m_receive)
        return;

    const QString text = m_searchEdit ? m_searchEdit->text() : QString();
    if (text.isEmpty()) {
        m_searchCount->setText(QStringLiteral("0 匹配"));
        return;
    }

    const QString content = m_receive->toPlainText();
    int count = 0;
    int index = content.indexOf(text, 0, Qt::CaseInsensitive);
    while (index >= 0) {
        ++count;
        index = content.indexOf(text, index + text.size(), Qt::CaseInsensitive);
    }
    m_searchCount->setText(QStringLiteral("%1 匹配").arg(count));
}

QString SerialPortPanel::settingsKey(const QString &name) const
{
    return QStringLiteral("serial/panel%1/%2").arg(m_slot).arg(name);
}

void SerialPortPanel::loadSettings()
{
    m_loading = true;
    SettingsStore &store = SettingsStore::instance();

    const QString baud = store.string(settingsKey(QStringLiteral("baud")),
                                      QStringLiteral("115200"));
    m_baudCombo->setCurrentText(baud);
    m_dataBits = store.integer(settingsKey(QStringLiteral("dataBits")), 8);
    m_stopBits = store.integer(settingsKey(QStringLiteral("stopBits")), 1);
    m_parity = store.integer(settingsKey(QStringLiteral("parity")), 0);
    m_flowControl = store.integer(settingsKey(QStringLiteral("flow")), 0);
    m_dtr = store.boolean(settingsKey(QStringLiteral("dtr")), true);
    m_rts = store.boolean(settingsKey(QStringLiteral("rts")), true);
    m_fontSize = qBound(9, store.integer(settingsKey(QStringLiteral("fontSize")), 13), 28);

    m_timeoutMs = qBound(10, store.integer(settingsKey(QStringLiteral("timeoutMs")), 100), 5000);
    if (m_timeoutSpin)
        m_timeoutSpin->setValue(m_timeoutMs);
    if (m_flushTimer)
        m_flushTimer->setInterval(m_timeoutMs);

    if (m_timestampCombo) {
        const int mode = store.integer(settingsKey(QStringLiteral("timestampMode")), 2);
        const int index = m_timestampCombo->findData(mode);
        m_timestampCombo->setCurrentIndex(index >= 0 ? index : 2);
    }

    if (m_showTxCheck)
        m_showTxCheck->setChecked(store.boolean(settingsKey(QStringLiteral("showTx")), true));
    if (m_showRxCheck)
        m_showRxCheck->setChecked(store.boolean(settingsKey(QStringLiteral("showRx")), true));
    if (m_hexDisplayCheck)
        m_hexDisplayCheck->setChecked(store.boolean(settingsKey(QStringLiteral("hexDisplay")), false));
    if (m_hexSendCheck)
        m_hexSendCheck->setChecked(store.boolean(settingsKey(QStringLiteral("hexSend")), false));
    if (m_crCheck)
        m_crCheck->setChecked(store.boolean(settingsKey(QStringLiteral("cr")), false));
    if (m_lfCheck)
        m_lfCheck->setChecked(store.boolean(settingsKey(QStringLiteral("lf")), true));
    if (m_loopInterval)
        m_loopInterval->setValue(store.integer(settingsKey(QStringLiteral("loopInterval")), 200));

    const QFont font = uiFont(m_fontSize);
    if (m_receive)
        m_receive->setFont(font);
    if (m_receiveHex)
        m_receiveHex->setFont(font);

    setHighlightEnabled(store.boolean(QStringLiteral("serial/highlight"), true));
    m_autoReplyRules = store.string(QStringLiteral("serial/autoReply"))
                           .split(QLatin1Char('\n'), Qt::SkipEmptyParts);

    const QString port = store.string(settingsKey(QStringLiteral("port")));
    if (!port.isEmpty()) {
        const int index = m_portCombo->findData(port);
        if (index >= 0)
            m_portCombo->setCurrentIndex(index);
    }

    m_loading = false;
    applyParameterDefaults();
}

void SerialPortPanel::saveSettings()
{
    SettingsStore &store = SettingsStore::instance();

    store.setString(settingsKey(QStringLiteral("port")), portLabel());
    store.setString(settingsKey(QStringLiteral("baud")), m_baudCombo->currentText());
    store.setInt(settingsKey(QStringLiteral("dataBits")), m_dataBits);
    store.setInt(settingsKey(QStringLiteral("stopBits")), m_stopBits);
    store.setInt(settingsKey(QStringLiteral("parity")), m_parity);
    store.setInt(settingsKey(QStringLiteral("flow")), m_flowControl);
    store.setBool(settingsKey(QStringLiteral("dtr")), m_dtr);
    store.setBool(settingsKey(QStringLiteral("rts")), m_rts);
    store.setInt(settingsKey(QStringLiteral("fontSize")), m_fontSize);
    store.setInt(settingsKey(QStringLiteral("timeoutMs")), m_timeoutMs);
    store.setInt(settingsKey(QStringLiteral("timestampMode")),
                 m_timestampCombo ? m_timestampCombo->currentData().toInt() : 2);
    store.setBool(settingsKey(QStringLiteral("showTx")),
                  m_showTxCheck && m_showTxCheck->isChecked());
    store.setBool(settingsKey(QStringLiteral("showRx")),
                  m_showRxCheck && m_showRxCheck->isChecked());
    store.setBool(settingsKey(QStringLiteral("hexDisplay")),
                  m_hexDisplayCheck && m_hexDisplayCheck->isChecked());
    store.setBool(settingsKey(QStringLiteral("hexSend")),
                  m_hexSendCheck && m_hexSendCheck->isChecked());
    store.setBool(settingsKey(QStringLiteral("cr")), m_crCheck && m_crCheck->isChecked());
    store.setBool(settingsKey(QStringLiteral("lf")), m_lfCheck && m_lfCheck->isChecked());
    store.setInt(settingsKey(QStringLiteral("loopInterval")),
                 m_loopInterval ? m_loopInterval->value() : 200);
}

} // namespace dsto
