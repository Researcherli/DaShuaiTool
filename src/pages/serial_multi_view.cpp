#include "serial_multi_view.h"

#include "app/theme.h"
#include "core/serial_session.h"
#include "core/settings_store.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/serial_plot.h"
#include "ui/widgets/icon_button.h"
#include "ui/widgets/pill_button.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QScrollBar>
#include <QRegularExpression>
#include <QSerialPortInfo>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace dsto {
namespace {

/// 接收区轻量高亮：数字、关键字、时间戳和 RX/TX 着色。
class PanelHighlighter : public QSyntaxHighlighter
{
public:
    explicit PanelHighlighter(QTextDocument *document)
        : QSyntaxHighlighter(document)
    {
    }

    void setActive(bool active)
    {
        m_active = active;
        rehighlight();
    }

protected:
    void highlightBlock(const QString &text) override
    {
        if (!m_active || text.size() > 400)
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
    bool m_active = true;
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
    QStringList m_keywords = {QStringLiteral("ERROR"), QStringLiteral("error"),
                              QStringLiteral("OK"), QStringLiteral("WARN"),
                              QStringLiteral("FAIL"), QStringLiteral("timeout")};
};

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
        if (!ok)
            return false;
        parsed.append(value);
    }
    if (parsed.isEmpty())
        return false;
    *values = parsed;
    return true;
}

QString multiHex(const QByteArray &data)
{
    return QString::fromLatin1(data.toHex(' ')).toUpper();
}

QString multiTimestamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}

} // namespace

SerialPortPanel::SerialPortPanel(QWidget *parent)
    : QWidget(parent)
{
    m_session = new SerialSession(this);
    build();

    m_flushTimer = new QTimer(this);
    m_flushTimer->setSingleShot(true);
    m_flushTimer->setInterval(80);
    connect(m_flushTimer, &QTimer::timeout, this, &SerialPortPanel::flushReceive);

    if (QCoreApplication::arguments().contains(QStringLiteral("--serial-stress"))) {
        auto *stressTimer = new QTimer(this);
        stressTimer->setInterval(10);
        connect(stressTimer, &QTimer::timeout, this, [this]() {
            QString text;
            for (int i = 0; i < 100; ++i)
                text += QStringLiteral("1,%2,3 hello\n").arg(i % 10);
            appendReceive(text.toUtf8(), false);
        });
        stressTimer->start();
    }

    connect(m_session, &SerialSession::opened, this, [this]() {
        m_connectButton->setText(QStringLiteral("关闭串口"));
        m_statusLabel->setText(QStringLiteral("● 已连接"));
        m_statusLabel->setStyleSheet(
            QStringLiteral("QLabel { color:#0B8A5F; background:#E8F5EE; border-radius:9px;"
                           " padding:3px 10px; }"));
        m_portCombo->setEnabled(false);
        m_baudCombo->setEnabled(false);
        emit stateChanged();
    });
    connect(m_session, &SerialSession::closed, this, [this]() {
        m_connectButton->setText(QStringLiteral("打开串口"));
        m_statusLabel->setText(QStringLiteral("● 未连接"));
        m_statusLabel->setStyleSheet(
            QStringLiteral("QLabel { color:#6E7176; background:#F0F0F3; border-radius:9px;"
                           " padding:3px 10px; }"));
        m_portCombo->setEnabled(true);
        m_baudCombo->setEnabled(true);
        emit stateChanged();
    });
    connect(m_session, &SerialSession::dataReceived, this, [this](const QByteArray &data) {
        appendReceive(data, false);
    });
    connect(m_session, &SerialSession::errorOccurred, this, [this](const QString &message) {
        m_statusLabel->setText(message);
    });

    refreshPorts();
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

    // 连接卡片
    auto *connectCard = new GlassCard(this);
    connectCard->setRadius(14);
    connectCard->setContentMargins(QMargins(14, 8, 14, 8));

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);

    m_portCombo = new QComboBox(connectCard);
    m_portCombo->setMinimumWidth(280);
    m_portCombo->setFixedHeight(36);
    m_portCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    row->addWidget(m_portCombo, 1);
    connect(m_portCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { emit stateChanged(); });

    auto *refreshButton = new IconButton(QStringLiteral("refresh"), 36, 16, connectCard);
    refreshButton->setToolTip(QStringLiteral("刷新串口列表"));
    connect(refreshButton, &QAbstractButton::clicked, this, &SerialPortPanel::refreshPorts);
    row->addWidget(refreshButton);

    m_baudCombo = new QComboBox(connectCard);
    m_baudCombo->setEditable(true);
    for (int baud : {9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600})
        m_baudCombo->addItem(QString::number(baud), baud);
    m_baudCombo->setCurrentText(QStringLiteral("115200"));
    m_baudCombo->setMinimumWidth(104);
    m_baudCombo->setFixedHeight(36);
    row->addWidget(m_baudCombo);

    m_connectButton = new PillButton(QStringLiteral("打开串口"), QStringLiteral("terminal"), connectCard);
    m_connectButton->setVariant(PillButton::Variant::Danger);
    m_connectButton->setTextPixelSize(12);
    m_connectButton->setMinimumWidth(120);
    m_connectButton->setFixedHeight(36);
    connect(m_connectButton, &QAbstractButton::clicked, this, &SerialPortPanel::toggleConnection);
    row->addWidget(m_connectButton);

    m_statusLabel = new QLabel(QStringLiteral("● 未连接"), connectCard);
    m_statusLabel->setFont(uiFont(11));
    m_statusLabel->setStyleSheet(
        QStringLiteral("QLabel { color:#6E7176; background:#F0F0F3; border-radius:9px;"
                       " padding:3px 10px; }"));
    row->addWidget(m_statusLabel);

    connectCard->body()->addLayout(row);
    layout->addWidget(connectCard);

    // 接收卡片
    auto *receiveCard = new GlassCard(this);
    receiveCard->setRadius(16);
    receiveCard->setContentMargins(QMargins(14, 8, 14, 10));
    receiveCard->setSpacing(8);

    m_receiveTabs = new QTabWidget(receiveCard);
    m_receiveTabs->setDocumentMode(true);

    m_receive = new QPlainTextEdit(m_receiveTabs);
    m_receive->setReadOnly(true);
    m_receive->setFrameShape(QFrame::NoFrame);
    m_receive->setMaximumBlockCount(1200);
    m_receive->setFont(uiFont(13));
    m_receive->setPlaceholderText(QStringLiteral("接收数据"));
    m_receive->setUndoRedoEnabled(false);
    m_receiveTabs->addTab(m_receive, QStringLiteral("数据"));

    m_receiveHex = new QPlainTextEdit(m_receiveTabs);
    m_receiveHex->setReadOnly(true);
    m_receiveHex->setFrameShape(QFrame::NoFrame);
    m_receiveHex->setMaximumBlockCount(1200);
    m_receiveHex->setFont(uiFont(13));
    m_receiveHex->setPlaceholderText(QStringLiteral("HEX：原始字节"));
    m_receiveHex->setUndoRedoEnabled(false);
    m_receiveTabs->addTab(m_receiveHex, QStringLiteral("HEX"));

    m_highlighter = new PanelHighlighter(m_receive->document());

    m_plot = new SerialPlot(m_receiveTabs);
    m_receiveTabs->addTab(m_plot, QStringLiteral("绘图"));

    auto *valuePage = new QWidget(m_receiveTabs);
    auto *valueLayout = new QVBoxLayout(valuePage);
    valueLayout->setContentsMargins(12, 10, 12, 10);
    m_valueLabel = new QLabel(QStringLiteral("等待数据…"), valuePage);
    m_valueLabel->setFont(uiFont(20, QFont::DemiBold));
    m_valueLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    valueLayout->addWidget(m_valueLabel);
    valueLayout->addStretch(1);
    m_receiveTabs->addTab(valuePage, QStringLiteral("数值"));

    connect(m_receiveTabs, &QTabWidget::currentChanged, this, [this](int) {
        if (m_highlighter)
            static_cast<PanelHighlighter *>(m_highlighter)
                ->setActive(m_highlightEnabled && m_receiveTabs->currentWidget() == m_receive);
    });

    connect(m_receive->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        m_autoScrollData = (value >= m_receive->verticalScrollBar()->maximum() - 2);
    });
    connect(m_receiveHex->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        m_autoScrollHex = (value >= m_receiveHex->verticalScrollBar()->maximum() - 2);
    });

    receiveCard->body()->addWidget(m_receiveTabs, 1);

    auto *searchRow = new QHBoxLayout;
    searchRow->setContentsMargins(0, 0, 0, 0);
    searchRow->setSpacing(10);
    m_showTxCheck = new QCheckBox(QStringLiteral("显示 TX"), receiveCard);
    m_showRxCheck = new QCheckBox(QStringLiteral("显示 RX"), receiveCard);
    m_showRxCheck->setChecked(true);
    searchRow->addWidget(m_showTxCheck);
    searchRow->addWidget(m_showRxCheck);

    m_filterEdit = new QLineEdit(receiveCard);
    m_filterEdit->setPlaceholderText(QStringLiteral("过滤关键字"));
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->setMaximumWidth(150);
    searchRow->addWidget(m_filterEdit);

    m_searchEdit = new QLineEdit(receiveCard);
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索接收内容"));
    m_searchEdit->setClearButtonEnabled(true);
    searchRow->addWidget(m_searchEdit, 1);

    receiveCard->body()->addLayout(searchRow);
    layout->addWidget(receiveCard, 1);

    // 发送卡片
    auto *sendCard = new GlassCard(this);
    sendCard->setRadius(16);
    sendCard->setContentMargins(QMargins(14, 10, 14, 10));
    sendCard->setFixedHeight(150);

    auto *sendRow = new QHBoxLayout;
    sendRow->setContentsMargins(0, 0, 0, 0);
    sendRow->setSpacing(10);

    m_send = new QPlainTextEdit(sendCard);
    m_send->setMinimumHeight(96);
    m_send->setPlaceholderText(QStringLiteral("发送内容"));
    m_send->setFont(uiFont(13));
    sendRow->addWidget(m_send, 1);

    auto *options = new QGridLayout;
    options->setContentsMargins(0, 0, 0, 0);
    options->setHorizontalSpacing(8);
    options->setVerticalSpacing(4);

    // 行 1：时间戳 + 超时
    m_timestampCombo = new QComboBox(sendCard);
    m_timestampCombo->addItem(QStringLiteral("时间戳关"), 0);
    m_timestampCombo->addItem(QStringLiteral("时间戳开"), 1);
    m_timestampCombo->addItem(QStringLiteral("每行时间戳"), 2);
    m_timestampCombo->setCurrentIndex(2);
    m_timestampCombo->setFixedWidth(136);
    options->addWidget(m_timestampCombo, 0, 0);

    m_timeoutSpin = new QSpinBox(sendCard);
    m_timeoutSpin->setRange(10, 5000);
    m_timeoutSpin->setValue(100);
    m_timeoutSpin->setFixedWidth(70);
    m_timeoutSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    auto *timeoutRow = new QHBoxLayout;
    timeoutRow->setContentsMargins(0, 0, 0, 0);
    timeoutRow->setSpacing(4);
    timeoutRow->addWidget(m_timeoutSpin);
    timeoutRow->addWidget(new QLabel(QStringLiteral("ms超时"), sendCard));
    timeoutRow->addStretch(1);
    options->addLayout(timeoutRow, 0, 1);

    // 行 2：循环发送
    m_loopCheck = new QCheckBox(QStringLiteral("循环发送"), sendCard);
    options->addWidget(m_loopCheck, 1, 0);

    m_loopInterval = new QSpinBox(sendCard);
    m_loopInterval->setRange(10, 60000);
    m_loopInterval->setValue(10);
    m_loopInterval->setFixedWidth(70);
    m_loopInterval->setButtonSymbols(QAbstractSpinBox::NoButtons);
    auto *loopRow = new QHBoxLayout;
    loopRow->setContentsMargins(0, 0, 0, 0);
    loopRow->setSpacing(4);
    loopRow->addWidget(m_loopInterval);
    loopRow->addWidget(new QLabel(QStringLiteral("ms/次"), sendCard));
    loopRow->addStretch(1);
    options->addLayout(loopRow, 1, 1);

    // 行 3：HEX 显示 / HEX 发送
    m_hexDisplayCheck = new QCheckBox(QStringLiteral("HEX显示"), sendCard);
    m_hexSendCheck = new QCheckBox(QStringLiteral("HEX发送"), sendCard);
    options->addWidget(m_hexDisplayCheck, 2, 0);
    options->addWidget(m_hexSendCheck, 2, 1);

    // 行 4：回车发送 / 追加新行
    m_crCheck = new QCheckBox(QStringLiteral("回车发送"), sendCard);
    m_lfCheck = new QCheckBox(QStringLiteral("追加新行"), sendCard);
    m_lfCheck->setChecked(true);
    options->addWidget(m_crCheck, 3, 0);
    options->addWidget(m_lfCheck, 3, 1);

    options->setColumnStretch(1, 1);
    sendRow->addLayout(options);



    auto *actions = new QVBoxLayout;
    actions->setSpacing(6);
    auto *sendButton = new QPushButton(QStringLiteral("发送"), sendCard);
    sendButton->setMinimumWidth(138);
    sendButton->setMinimumHeight(0);
    sendButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    sendButton->setStyleSheet(
        QStringLiteral("QPushButton { background:#F3F4F6; color:#9A9DA2;"
                       " border:1px solid #E8E8EC; border-radius:8px; font-weight:600;"
                       " font-size:14px; }"
                       "QPushButton:hover { background:#ECEEF1; }"));
    connect(sendButton, &QPushButton::clicked, this, &SerialPortPanel::sendInput);
    actions->addWidget(sendButton, 1);

    auto *clearButton = new QPushButton(QStringLiteral("清空"), sendCard);
    clearButton->setMinimumWidth(138);
    clearButton->setMinimumHeight(0);
    clearButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    clearButton->setStyleSheet(
        QStringLiteral("QPushButton { background:#FFFFFF; color:#6E7176;"
                       " border:1px solid #E8E8EC; border-radius:8px; font-size:14px; }"
                       "QPushButton:hover { background:#F5F6F8; }"));
    connect(clearButton, &QPushButton::clicked, this, &SerialPortPanel::clearReceive);
    actions->addWidget(clearButton, 1);
    sendRow->addLayout(actions);

    sendCard->body()->addLayout(sendRow);
    layout->addWidget(sendCard);
}

QString SerialPortPanel::portLabel() const
{
    return m_portCombo ? m_portCombo->currentData().toString() : QString();
}

bool SerialPortPanel::isOpen() const
{
    return m_session && m_session->isOpen();
}

void SerialPortPanel::selectPortAt(int index)
{
    if (!m_portCombo || m_portCombo->count() == 0)
        return;
    if (index < 0)
        index = 0;
    m_portCombo->setCurrentIndex(index % m_portCombo->count());
}

void SerialPortPanel::refreshPorts()
{
    if (!m_portCombo || isOpen())
        return;

    const QString current = m_portCombo->currentData().toString();
    m_portCombo->clear();
    for (const QSerialPortInfo &info : QSerialPortInfo::availablePorts()) {
        QString label = info.portName();
        if (!info.description().isEmpty())
            label += QStringLiteral(" — ") + info.description();
        m_portCombo->addItem(label, info.portName());
    }
    if (m_portCombo->count() == 0)
        m_portCombo->addItem(QStringLiteral("未发现串口"), QString());
    else {
        const int index = m_portCombo->findData(current);
        if (index >= 0)
            m_portCombo->setCurrentIndex(index);
    }
}

void SerialPortPanel::toggleConnection()
{
    if (isOpen()) {
        m_session->close();
        return;
    }

    SerialSession::Config config;
    config.portName = portLabel();
    bool ok = false;
    const int baud = m_baudCombo->currentText().toInt(&ok);
    config.baudRate = (ok && baud > 0) ? baud : 115200;

    if (config.portName.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("请选择串口"));
        return;
    }
    m_session->open(config);
}

namespace {
void appendToPage(QPlainTextEdit *target, bool enabled, const QString &content,
                  const QString &prefix, const QString &filter, bool *autoScroll)
{
    if (!target || !enabled)
        return;

    QStringList lines = content.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.isEmpty())
        lines << content;

    const bool follow = *autoScroll;
    QScrollBar *bar = target->verticalScrollBar();
    const int oldValue = bar->value();

    for (const QString &line : lines) {
        if (!filter.isEmpty() && !line.contains(filter, Qt::CaseInsensitive))
            continue;
        target->appendPlainText(prefix + line);
    }

    if (follow)
        bar->setValue(bar->maximum());
    else
        bar->setValue(qMin(oldValue, bar->maximum()));
}
}

void SerialPortPanel::appendReceive(const QByteArray &data, bool tx)
{
    if (tx) {
        if (!m_receive)
            return;
        QString text = QString::fromUtf8(data);
        text.replace(QLatin1Char('\r'), QLatin1Char(' '));
        const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        if (lines.isEmpty())
            return;
        const QString prefix = QStringLiteral("[%1] TX: ").arg(multiTimestamp());
        m_receive->appendPlainText(prefix + lines.join(QStringLiteral("\n") + prefix));
        if (m_autoScrollData)
            m_receive->verticalScrollBar()->setValue(m_receive->verticalScrollBar()->maximum());
        return;
    }

    m_pendingRx += data;
    if (m_flushTimer && !m_flushTimer->isActive())
        m_flushTimer->start();
}

void SerialPortPanel::flushReceive()
{
    if (m_pendingRx.isEmpty() || !m_receive)
        return;

    const QByteArray raw = m_pendingRx;
    m_pendingRx.clear();

    QString text = QString::fromUtf8(raw);
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.isEmpty())
        return;

    checkAutoReply(text);

    const QString prefix = QStringLiteral("[%1] RX: ").arg(multiTimestamp());
    const QString filter = m_filterEdit ? m_filterEdit->text().trimmed() : QString();
    const bool showRx = !m_showRxCheck || m_showRxCheck->isChecked();

    QStringList displayLines;
    displayLines.reserve(lines.size());
    QVector<QVector<double>> plotRows;

    for (const QString &line : lines) {
        if (!filter.isEmpty() && !line.contains(filter, Qt::CaseInsensitive))
            continue;

        displayLines << prefix + line;

        QVector<double> values;
        if (parseValueLine(line, &values))
            plotRows << values;
    }

    if (showRx && !displayLines.isEmpty()) {
        const bool follow = m_autoScrollData;
        QScrollBar *bar = m_receive->verticalScrollBar();
        const int oldValue = bar->value();
        m_receive->appendPlainText(displayLines.join(QLatin1Char('\n')));
        if (follow)
            bar->setValue(bar->maximum());
        else
            bar->setValue(qMin(oldValue, bar->maximum()));
    }

    if (m_receiveTabs && m_receiveTabs->currentWidget() == m_receiveHex && !raw.isEmpty()) {
        m_receiveHex->appendPlainText(prefix + multiHex(raw));
        if (m_autoScrollHex)
            m_receiveHex->verticalScrollBar()->setValue(m_receiveHex->verticalScrollBar()->maximum());
    }

    if (m_plot && !plotRows.isEmpty() && m_receiveTabs
        && m_receiveTabs->currentWidget() == m_plot)
        m_plot->appendValuesBatch(plotRows);

    if (m_valueLabel && !plotRows.isEmpty() && m_receiveTabs
        && m_receiveTabs->currentWidget() == m_valueLabel->parentWidget()) {
        const QVector<double> &values = plotRows.last();
        QStringList rows;
        for (int i = 0; i < values.size() && i < 8; ++i)
            rows << QStringLiteral("CH%1    %2").arg(i + 1).arg(values.at(i), 0, 'g', 7);
        m_valueLabel->setText(rows.join(QLatin1Char('\n')));
    }
}

void SerialPortPanel::sendText(const QString &text)
{
    if (!m_send)
        return;
    m_send->setPlainText(text);
    sendInput();
}

void SerialPortPanel::checkAutoReply(const QString &text)
{
    if (!m_session || !m_session->isOpen() || text.isEmpty())
        return;

    const QString rules = SettingsStore::instance().string(QStringLiteral("serial/autoReply"));
    if (rules.isEmpty())
        return;

    for (const QString &rule : rules.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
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
        appendReceive(payload, true);
        break;
    }
}

void SerialPortPanel::setHighlightEnabled(bool enabled)
{
    m_highlightEnabled = enabled;
    if (m_highlighter)
        static_cast<PanelHighlighter *>(m_highlighter)
            ->setActive(enabled && m_receiveTabs && m_receiveTabs->currentWidget() == m_receive);
}

void SerialPortPanel::showPlotTab()
{
    if (m_plot && m_receiveTabs)
        m_receiveTabs->setCurrentWidget(m_plot);
}

void SerialPortPanel::sendInput()
{
    if (!isOpen()) {
        m_statusLabel->setText(QStringLiteral("串口未打开"));
        return;
    }

    const QString text = m_send->toPlainText();
    QByteArray payload;
    if (m_hexSendCheck && m_hexSendCheck->isChecked()) {
        QString hex = text;
        hex.remove(QRegularExpression(QStringLiteral("[^0-9A-Fa-f]")));
        payload = QByteArray::fromHex(hex.toLatin1());
    } else {
        payload = text.toUtf8();
    }

    if (m_crCheck && m_crCheck->isChecked())
        payload.append('\r');
    if (m_lfCheck && m_lfCheck->isChecked())
        payload.append('\n');

    if (payload.isEmpty())
        return;

    m_session->write(payload);
    appendReceive(payload, true);
}

void SerialPortPanel::clearReceive()
{
    if (m_receive)
        m_receive->clear();
    if (m_receiveHex)
        m_receiveHex->clear();
}

SerialMultiView::SerialMultiView(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout;
    auto *title = new QLabel(QStringLiteral("多串口"), this);
    title->setFont(uiFont(13, QFont::DemiBold));
    header->addWidget(title);
    header->addStretch(1);

    auto *addButton = new PillButton(QStringLiteral("添加串口"), QStringLiteral("plus"), this);
    addButton->setPill(false);
    addButton->setTextPixelSize(12);
    connect(addButton, &QAbstractButton::clicked, this, [this]() { addPanel(); });
    header->addWidget(addButton);

    layout->addLayout(header);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setTabsClosable(true);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, [this](int index) {
        removePanel(index);
    });
    layout->addWidget(m_tabs, 1);

    ensurePanel();
}

void SerialMultiView::ensurePanel()
{
    if (m_panels.isEmpty())
        addPanel();
}

void SerialMultiView::addPanel()
{
    if (m_panels.size() >= 4)
        return;

    auto *panel = new SerialPortPanel(m_tabs);
    m_panels.append(panel);
    const int index = m_tabs->addTab(panel, QStringLiteral("串口 %1").arg(m_panels.size()));
    m_tabs->setCurrentIndex(index);

    connect(panel, &SerialPortPanel::stateChanged, this, [this, panel]() {
        updateTabTitle(panel);
    });
    updateTabTitle(panel);
}

void SerialMultiView::removePanel(int index)
{
    if (index < 0 || index >= m_panels.size())
        return;

    SerialPortPanel *panel = m_panels.takeAt(index);
    m_tabs->removeTab(index);
    panel->deleteLater();

    if (m_panels.isEmpty())
        addPanel();
}

void SerialMultiView::updateTabTitle(SerialPortPanel *panel)
{
    const int index = m_panels.indexOf(panel);
    if (index < 0)
        return;

    const QString port = panel->portLabel().isEmpty() ? QStringLiteral("串口 %1").arg(index + 1)
                                                      : panel->portLabel();
    m_tabs->setTabText(index, QStringLiteral("%1 %2").arg(port, panel->isOpen() ? QStringLiteral("●")
                                                                                : QStringLiteral("○")));
}

} // namespace dsto
