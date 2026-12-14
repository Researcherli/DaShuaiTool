#include "serial_page.h"

#include "app/theme.h"
#include "core/settings_store.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/icon_button.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/serial_plot.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSerialPortInfo>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStringConverter>
#include <QSyntaxHighlighter>
#include <QTabWidget>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>

namespace dsto {
namespace {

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
};

} // namespace

SerialPage::SerialPage(QWidget *parent)
    : QWidget(parent)
{
    m_session = new SerialSession(this);

    build();
    loadSettings();
    refreshPorts();

    connect(m_session, &SerialSession::opened, this, [this]() { updateConnectionUi(); });
    connect(m_session, &SerialSession::closed, this, [this]() { updateConnectionUi(); });
    connect(m_session, &SerialSession::dataReceived, this, [this](const QByteArray &data) {
        m_rxBytes += data.size();
        appendReceive(data, false);
        updateStats();
        checkAutoReply(QString::fromUtf8(data));
    });

    m_autoReplyRules = SettingsStore::instance()
                           .string(QStringLiteral("serial/autoReply"))
                           .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    connect(m_session, &SerialSession::errorOccurred, this, [this](const QString &message) {
        if (m_statusLabel)
            m_statusLabel->setText(message);
    });

    m_loopTimer = new QTimer(this);
    connect(m_loopTimer, &QTimer::timeout, this, &SerialPage::sendFromInput);

    connect(m_loopCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (on)
            m_loopTimer->start(m_loopInterval->value());
        else
            m_loopTimer->stop();
    });
    connect(m_loopInterval, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int ms) {
        if (m_loopCheck->isChecked())
            m_loopTimer->start(ms);
    });

    m_rateTimer = new QTimer(this);
    connect(m_rateTimer, &QTimer::timeout, this, [this]() {
        m_rxRate = m_rxBytes - m_rxLast;
        m_txRate = m_txBytes - m_txLast;
        m_rxLast = m_rxBytes;
        m_txLast = m_txBytes;
        updateStats();
    });
    m_rateTimer->start(1000);

    m_portTimer = new QTimer(this);
    connect(m_portTimer, &QTimer::timeout, this, [this]() {
        if (!m_session->isOpen())
            refreshPorts();
    });
    m_portTimer->start(3000);

    updateConnectionUi();
    updateStats();
}

SerialPage::~SerialPage()
{
    saveSettings();
    if (m_session)
        m_session->close();
}

void SerialPage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(metrics.pagePadding, 14, metrics.pagePadding, 24);
    root->setSpacing(12);

    root->addWidget(buildConfigCard());

    auto *split = new QSplitter(Qt::Vertical, this);
    split->setChildrenCollapsible(false);
    split->setHandleWidth(8);
    split->addWidget(buildReceiveCard());
    split->addWidget(buildSendCard());
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    split->setSizes({500, 190});
    root->addWidget(split, 1);

    root->addWidget(buildStatusBar());
}

QWidget *SerialPage::buildConfigCard()
{
    auto *card = new GlassCard(this);
    card->setRadius(20);
    card->setContentMargins(QMargins(20, 16, 20, 16));
    card->setSpacing(10);

    auto *first = new QHBoxLayout;
    first->setContentsMargins(0, 0, 0, 0);
    first->setSpacing(8);

    m_portCombo = new QComboBox(card);
    m_portCombo->setMinimumWidth(250);
    m_portCombo->setToolTip(QStringLiteral("串口列表，括号内为设备描述"));
    first->addWidget(m_portCombo, 2);

    m_refreshButton = new IconButton(QStringLiteral("refresh"), 30, 15, card);
    m_refreshButton->setToolTip(QStringLiteral("刷新串口列表"));
    connect(m_refreshButton, &QAbstractButton::clicked, this, &SerialPage::refreshPorts);
    first->addWidget(m_refreshButton);

    m_baudCombo = new QComboBox(card);
    m_baudCombo->setEditable(true);
    for (int baud : {9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600})
        m_baudCombo->addItem(QString::number(baud), baud);
    m_baudCombo->setCurrentText(QStringLiteral("115200"));
    m_baudCombo->setMinimumWidth(96);
    first->addWidget(m_baudCombo);

    m_dataBitsCombo = new QComboBox(card);
    m_dataBitsCombo->addItem(QStringLiteral("8 数据位"), 8);
    m_dataBitsCombo->addItem(QStringLiteral("7 数据位"), 7);
    m_dataBitsCombo->addItem(QStringLiteral("6 数据位"), 6);
    m_dataBitsCombo->addItem(QStringLiteral("5 数据位"), 5);
    first->addWidget(m_dataBitsCombo);

    m_stopBitsCombo = new QComboBox(card);
    m_stopBitsCombo->addItem(QStringLiteral("1 停止位"), 1);
    m_stopBitsCombo->addItem(QStringLiteral("2 停止位"), 2);
    m_stopBitsCombo->addItem(QStringLiteral("1.5 停止位"), 3);
    first->addWidget(m_stopBitsCombo);

    m_parityCombo = new QComboBox(card);
    m_parityCombo->addItem(QStringLiteral("无校验"), 0);
    m_parityCombo->addItem(QStringLiteral("偶校验"), 1);
    m_parityCombo->addItem(QStringLiteral("奇校验"), 2);
    m_parityCombo->addItem(QStringLiteral("Mark 校验"), 3);
    m_parityCombo->addItem(QStringLiteral("Space 校验"), 4);
    first->addWidget(m_parityCombo);

    m_connectButton = new PillButton(QStringLiteral("打开串口"), QStringLiteral("terminal"), card);
    m_connectButton->setVariant(PillButton::Variant::Primary);
    m_connectButton->setTextPixelSize(12);
    m_connectButton->setMinimumWidth(108);
    connect(m_connectButton, &QAbstractButton::clicked, this, &SerialPage::toggleConnection);
    first->addWidget(m_connectButton);

    card->body()->addLayout(first);

    auto *second = new QHBoxLayout;
    second->setContentsMargins(0, 0, 0, 0);
    second->setSpacing(14);

    m_flowCombo = new QComboBox(card);
    m_flowCombo->addItem(QStringLiteral("无流控"), 0);
    m_flowCombo->addItem(QStringLiteral("硬件流控 RTS/CTS"), 1);
    m_flowCombo->addItem(QStringLiteral("软件流控 XON/XOFF"), 2);
    second->addWidget(m_flowCombo);

    m_dtrCheck = new QCheckBox(QStringLiteral("DTR"), card);
    m_dtrCheck->setChecked(true);
    second->addWidget(m_dtrCheck);

    m_rtsCheck = new QCheckBox(QStringLiteral("RTS"), card);
    m_rtsCheck->setChecked(true);
    second->addWidget(m_rtsCheck);

    second->addStretch(1);

    m_connectionLabel = new QLabel(QStringLiteral("未连接"), card);
    m_connectionLabel->setFont(uiFont(11));
    second->addWidget(m_connectionLabel);

    card->body()->addLayout(second);

    return card;
}

QWidget *SerialPage::buildReceiveCard()
{
    auto *card = new GlassCard(this);
    card->setRadius(20);
    card->setContentMargins(QMargins(20, 16, 20, 16));
    card->setSpacing(10);

    auto *toolbar = new QHBoxLayout;
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->setSpacing(14);

    m_hexDisplayCheck = new QCheckBox(QStringLiteral("HEX 显示"), card);
    m_timestampCheck = new QCheckBox(QStringLiteral("时间戳"), card);
    m_timestampCheck->setChecked(true);
    m_showTxCheck = new QCheckBox(QStringLiteral("显示 TX"), card);
    m_showRxCheck = new QCheckBox(QStringLiteral("显示 RX"), card);
    m_showRxCheck->setChecked(true);
    m_pauseCheck = new QCheckBox(QStringLiteral("暂停"), card);

    toolbar->addWidget(m_hexDisplayCheck);
    toolbar->addWidget(m_timestampCheck);
    toolbar->addWidget(m_showTxCheck);
    toolbar->addWidget(m_showRxCheck);
    toolbar->addWidget(m_pauseCheck);
    toolbar->addStretch(1);
    card->body()->addLayout(toolbar);

    auto *toolbar2 = new QHBoxLayout;
    toolbar2->setContentsMargins(0, 0, 0, 0);
    toolbar2->setSpacing(10);

    m_filterEdit = new QLineEdit(card);
    m_filterEdit->setPlaceholderText(QStringLiteral("过滤关键字"));
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->setMinimumWidth(160);
    m_filterEdit->setMaximumWidth(220);
    toolbar2->addWidget(m_filterEdit);

    auto *commandButton = new PillButton(QStringLiteral("命令"), QStringLiteral("terminal"), card);
    commandButton->setPill(false);
    commandButton->setTextPixelSize(12);
    connect(commandButton, &QAbstractButton::clicked, this, &SerialPage::showCommandPanel);
    toolbar2->addWidget(commandButton);

    auto *autoReplyButton = new PillButton(QStringLiteral("自动应答"), QStringLiteral("zap"), card);
    autoReplyButton->setPill(false);
    autoReplyButton->setTextPixelSize(12);
    connect(autoReplyButton, &QAbstractButton::clicked, this, &SerialPage::showAutoReplyPanel);
    toolbar2->addWidget(autoReplyButton);

    toolbar2->addStretch(1);

    m_clearButton = new PillButton(QStringLiteral("清空"), QStringLiteral("close"), card);
    m_clearButton->setPill(false);
    m_clearButton->setTextPixelSize(12);
    connect(m_clearButton, &QAbstractButton::clicked, this, &SerialPage::clearReceive);
    toolbar2->addWidget(m_clearButton);

    m_saveButton = new PillButton(QStringLiteral("保存"), QStringLiteral("download"), card);
    m_saveButton->setPill(false);
    m_saveButton->setTextPixelSize(12);
    connect(m_saveButton, &QAbstractButton::clicked, this, &SerialPage::saveReceive);
    toolbar2->addWidget(m_saveButton);

    card->body()->addLayout(toolbar2);

    m_receiveTabs = new QTabWidget(card);
    m_receiveTabs->setDocumentMode(true);

    m_receive = new QPlainTextEdit(m_receiveTabs);
    m_receive->setReadOnly(true);
    m_receive->setFrameShape(QFrame::NoFrame);
    m_receive->setMaximumBlockCount(5000);
    m_receive->setPlaceholderText(QStringLiteral("数据：打开串口后这里会显示设备返回的内容"));
    m_receiveTabs->addTab(m_receive, QStringLiteral("数据"));

    m_receiveHex = new QPlainTextEdit(m_receiveTabs);
    m_receiveHex->setReadOnly(true);
    m_receiveHex->setFrameShape(QFrame::NoFrame);
    m_receiveHex->setMaximumBlockCount(5000);
    m_receiveHex->setPlaceholderText(QStringLiteral("HEX：原始字节视图"));
    m_receiveTabs->addTab(m_receiveHex, QStringLiteral("HEX"));

    // 数据页应用轻量高亮
    new SerialHighlighter(m_receive->document());

    m_plot = new SerialPlot(m_receiveTabs);
    m_receiveTabs->addTab(m_plot, QStringLiteral("绘图"));

    auto *valuePage = new QWidget(m_receiveTabs);
    auto *valueLayout = new QVBoxLayout(valuePage);
    valueLayout->setContentsMargins(12, 10, 12, 10);
    valueLayout->setSpacing(6);
    m_valueLabel = new QLabel(QStringLiteral("等待数据…"), valuePage);
    m_valueLabel->setFont(uiFont(19, QFont::DemiBold));
    m_valueLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    valueLayout->addWidget(m_valueLabel);
    valueLayout->addStretch(1);
    m_receiveTabs->addTab(valuePage, QStringLiteral("数值"));

    card->body()->addWidget(m_receiveTabs, 1);

    return card;
}

QWidget *SerialPage::buildSendCard()
{
    auto *card = new GlassCard(this);
    card->setRadius(20);
    card->setContentMargins(QMargins(20, 14, 20, 14));
    card->setSpacing(10);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(12);

    m_send = new QPlainTextEdit(card);
    m_send->setPlaceholderText(
        QStringLiteral("输入要发送的内容，支持多行；HEX 发送时用空格或逗号分隔字节"));
    m_send->setMaximumHeight(92);
    row->addWidget(m_send, 1);

    auto *options = new QVBoxLayout;
    options->setContentsMargins(0, 0, 0, 0);
    options->setSpacing(6);

    auto *optRow1 = new QHBoxLayout;
    optRow1->setSpacing(12);
    m_hexSendCheck = new QCheckBox(QStringLiteral("HEX 发送"), card);
    m_crCheck = new QCheckBox(QStringLiteral("回车 CR"), card);
    m_lfCheck = new QCheckBox(QStringLiteral("换行 LF"), card);
    optRow1->addWidget(m_hexSendCheck);
    optRow1->addWidget(m_crCheck);
    optRow1->addWidget(m_lfCheck);
    options->addLayout(optRow1);

    auto *optRow2 = new QHBoxLayout;
    optRow2->setSpacing(10);
    m_loopCheck = new QCheckBox(QStringLiteral("循环发送"), card);
    m_loopInterval = new QSpinBox(card);
    m_loopInterval->setRange(10, 60000);
    m_loopInterval->setValue(200);
    m_loopInterval->setSuffix(QStringLiteral(" ms"));
    optRow2->addWidget(m_loopCheck);
    optRow2->addWidget(m_loopInterval);
    optRow2->addStretch(1);
    options->addLayout(optRow2);

    row->addLayout(options, 1);

    auto *actions = new QVBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(6);

    m_sendButton = new PillButton(QStringLiteral("发送"), QStringLiteral("arrow-up-right"), card);
    m_sendButton->setVariant(PillButton::Variant::Primary);
    m_sendButton->setTextPixelSize(12);
    m_sendButton->setFixedHeight(34);
    connect(m_sendButton, &QAbstractButton::clicked, this, &SerialPage::sendFromInput);
    actions->addWidget(m_sendButton);

    m_sendClearButton = new PillButton(QStringLiteral("清空输入"), QString(), card);
    m_sendClearButton->setPill(false);
    m_sendClearButton->setTextPixelSize(12);
    m_sendClearButton->setFixedHeight(30);
    connect(m_sendClearButton, &QAbstractButton::clicked, this, [this]() { m_send->clear(); });
    actions->addWidget(m_sendClearButton);

    row->addLayout(actions);
    card->body()->addLayout(row);

    return card;
}

QLabel *SerialPage::buildStatusBar()
{
    m_statusLabel = new QLabel(QStringLiteral("未连接"), this);
    m_statusLabel->setFont(uiFont(11));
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
    config.dataBits = m_dataBitsCombo->currentData().toInt();
    config.stopBits = m_stopBitsCombo->currentData().toInt();
    config.parity = m_parityCombo->currentData().toInt();
    config.flowControl = m_flowCombo->currentData().toInt();
    config.dtr = m_dtrCheck->isChecked();
    config.rts = m_rtsCheck->isChecked();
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
    if (!m_receive || m_pauseCheck->isChecked())
        return;
    if (tx && !m_showTxCheck->isChecked())
        return;
    if (!tx && !m_showRxCheck->isChecked())
        return;

    QString text = QString::fromUtf8(data);
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    const QString hex = hexString(data);

    QString prefix;
    if (m_timestampCheck->isChecked())
        prefix = QStringLiteral("[%1] ").arg(timestamp());
    prefix += tx ? QStringLiteral("TX: ") : QStringLiteral("RX: ");

    const QString filter = m_filterEdit ? m_filterEdit->text().trimmed() : QString();

    auto appendTo = [&](QPlainTextEdit *target, const QString &content) {
        if (!target)
            return;
        const QStringList lines = content.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        const QStringList effective = lines.isEmpty() ? QStringList{content} : lines;
        for (const QString &line : effective) {
            if (!filter.isEmpty() && !line.contains(filter, Qt::CaseInsensitive))
                continue;
            target->appendPlainText(prefix + line);

            if (!tx && target == m_receive) {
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
    };

    // 数据页：按当前显示模式
    appendTo(m_receive, m_hexDisplayCheck->isChecked() ? hex : text);
    // HEX 页：始终原始字节
    appendTo(m_receiveHex, hex);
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

void SerialPage::updateStats()
{
    if (!m_statusLabel || !m_session)
        return;

    const QString state = m_session->isOpen()
        ? QStringLiteral("已连接 %1").arg(m_portCombo->currentData().toString())
        : QStringLiteral("未连接");

    m_statusLabel->setText(
        QStringLiteral("%1    TX %2   RX %3    ↑ %4   ↓ %5")
            .arg(state, formatBytes(m_txBytes), formatBytes(m_rxBytes),
                 formatBytes(m_txRate), formatBytes(m_rxRate)));
}

void SerialPage::updateConnectionUi()
{
    if (!m_connectButton)
        return;

    const bool open = m_session->isOpen();

    m_connectButton->setText(open ? QStringLiteral("关闭串口") : QStringLiteral("打开串口"));
    m_connectButton->setVariant(open ? PillButton::Variant::Ghost
                                     : PillButton::Variant::Primary);

    QWidget *const paramWidgets[] = {m_portCombo, m_refreshButton, m_baudCombo,
                                     m_dataBitsCombo, m_stopBitsCombo, m_parityCombo,
                                     m_flowCombo, m_dtrCheck, m_rtsCheck};
    for (QWidget *widget : paramWidgets) {
        if (widget)
            widget->setEnabled(!open);
    }

    if (m_connectionLabel)
        m_connectionLabel->setText(open ? QStringLiteral("已连接") : QStringLiteral("未连接"));

    if (!open && m_loopCheck && m_loopCheck->isChecked())
        m_loopCheck->setChecked(false);

    updateStats();
}

void SerialPage::loadSettings()
{
    SettingsStore &store = SettingsStore::instance();

    m_baudCombo->setCurrentText(store.string(QStringLiteral("serial/baud"),
                                             QStringLiteral("115200")));

    auto setCombo = [](QComboBox *combo, int value) {
        const int index = combo->findData(value);
        if (index >= 0)
            combo->setCurrentIndex(index);
    };

    setCombo(m_dataBitsCombo, store.integer(QStringLiteral("serial/dataBits"), 8));
    setCombo(m_stopBitsCombo, store.integer(QStringLiteral("serial/stopBits"), 1));
    setCombo(m_parityCombo, store.integer(QStringLiteral("serial/parity"), 0));
    setCombo(m_flowCombo, store.integer(QStringLiteral("serial/flow"), 0));

    m_dtrCheck->setChecked(store.boolean(QStringLiteral("serial/dtr"), true));
    m_rtsCheck->setChecked(store.boolean(QStringLiteral("serial/rts"), true));

    m_hexDisplayCheck->setChecked(store.boolean(QStringLiteral("serial/hexDisplay"), false));
    m_timestampCheck->setChecked(store.boolean(QStringLiteral("serial/timestamp"), true));
    m_showTxCheck->setChecked(store.boolean(QStringLiteral("serial/showTx"), false));
    m_showRxCheck->setChecked(store.boolean(QStringLiteral("serial/showRx"), true));

    m_hexSendCheck->setChecked(store.boolean(QStringLiteral("serial/hexSend"), false));
    m_crCheck->setChecked(store.boolean(QStringLiteral("serial/cr"), false));
    m_lfCheck->setChecked(store.boolean(QStringLiteral("serial/lf"), true));
    m_loopInterval->setValue(store.integer(QStringLiteral("serial/loopInterval"), 200));
}

void SerialPage::saveSettings()
{
    SettingsStore &store = SettingsStore::instance();

    store.setString(QStringLiteral("serial/port"), m_portCombo->currentData().toString());
    store.setString(QStringLiteral("serial/baud"), m_baudCombo->currentText());
    store.setInt(QStringLiteral("serial/dataBits"), m_dataBitsCombo->currentData().toInt());
    store.setInt(QStringLiteral("serial/stopBits"), m_stopBitsCombo->currentData().toInt());
    store.setInt(QStringLiteral("serial/parity"), m_parityCombo->currentData().toInt());
    store.setInt(QStringLiteral("serial/flow"), m_flowCombo->currentData().toInt());
    store.setBool(QStringLiteral("serial/dtr"), m_dtrCheck->isChecked());
    store.setBool(QStringLiteral("serial/rts"), m_rtsCheck->isChecked());

    store.setBool(QStringLiteral("serial/hexDisplay"), m_hexDisplayCheck->isChecked());
    store.setBool(QStringLiteral("serial/timestamp"), m_timestampCheck->isChecked());
    store.setBool(QStringLiteral("serial/showTx"), m_showTxCheck->isChecked());
    store.setBool(QStringLiteral("serial/showRx"), m_showRxCheck->isChecked());

    store.setBool(QStringLiteral("serial/hexSend"), m_hexSendCheck->isChecked());
    store.setBool(QStringLiteral("serial/cr"), m_crCheck->isChecked());
    store.setBool(QStringLiteral("serial/lf"), m_lfCheck->isChecked());
    store.setInt(QStringLiteral("serial/loopInterval"), m_loopInterval->value());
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
