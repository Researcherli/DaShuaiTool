#pragma once

#include <QWidget>

#include "core/serial_session.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QSyntaxHighlighter;
class QTabWidget;
class QTimer;

namespace dsto {

class IconButton;
class PillButton;
class SerialPlot;

/// 串口助手：参数条 + 接收区 + 发送区 + 状态栏。
class SerialPage : public QWidget
{
    Q_OBJECT

public:
    explicit SerialPage(QWidget *parent = nullptr);
    ~SerialPage() override;

private:
    void build();
    QWidget *buildTopBar();
    QWidget *buildReceiveCard();
    QWidget *buildSendCard();
    QLabel *buildStatusBar();
    void showDisplaySettings();

    void refreshPorts();
    void toggleConnection();
    void sendFromInput();
    void appendReceive(const QByteArray &data, bool tx);
    void clearReceive();
    void saveReceive();
    void showCommandPanel();
    QStringList loadCommands() const;
    void saveCommands(const QStringList &commands);
    void showAutoReplyPanel();
    void checkAutoReply(const QString &text);
    void updateStats();
    void updateConnectionUi();
    void loadSettings();
    void saveSettings();
    SerialSession::Config currentConfig() const;
    QByteArray buildPayload() const;
    QString timestamp() const;
    static QString hexString(const QByteArray &data);
    static QByteArray parseHex(const QString &text, bool *ok);

    SerialSession *m_session = nullptr;

    // 参数
    QComboBox *m_portCombo = nullptr;
    QComboBox *m_baudCombo = nullptr;
    QComboBox *m_dataBitsCombo = nullptr;
    QComboBox *m_stopBitsCombo = nullptr;
    QComboBox *m_parityCombo = nullptr;
    QComboBox *m_flowCombo = nullptr;
    QCheckBox *m_dtrCheck = nullptr;
    QCheckBox *m_rtsCheck = nullptr;
    PillButton *m_connectButton = nullptr;
    IconButton *m_refreshButton = nullptr;
    QLabel *m_connectionLabel = nullptr;

    // 接收
    QTabWidget *m_receiveTabs = nullptr;
    QPlainTextEdit *m_receive = nullptr;
    QPlainTextEdit *m_receiveHex = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    SerialPlot *m_plot = nullptr;
    QLabel *m_valueLabel = nullptr;
    QSyntaxHighlighter *m_highlighter = nullptr;
    QCheckBox *m_hexDisplayCheck = nullptr;
    QCheckBox *m_timestampCheck = nullptr;
    QCheckBox *m_showTxCheck = nullptr;
    QCheckBox *m_showRxCheck = nullptr;
    QCheckBox *m_pauseCheck = nullptr;
    PillButton *m_clearButton = nullptr;
    PillButton *m_saveButton = nullptr;

    // 发送
    QPlainTextEdit *m_send = nullptr;
    QCheckBox *m_hexSendCheck = nullptr;
    QCheckBox *m_crCheck = nullptr;
    QCheckBox *m_lfCheck = nullptr;
    QCheckBox *m_loopCheck = nullptr;
    QSpinBox *m_loopInterval = nullptr;
    PillButton *m_sendButton = nullptr;
    PillButton *m_sendClearButton = nullptr;

    QLabel *m_statusLabel = nullptr;

    QTimer *m_loopTimer = nullptr;
    QTimer *m_rateTimer = nullptr;
    QTimer *m_portTimer = nullptr;

    qint64 m_rxBytes = 0;
    qint64 m_txBytes = 0;
    qint64 m_rxLast = 0;
    qint64 m_txLast = 0;
    qint64 m_rxRate = 0;
    qint64 m_txRate = 0;
    QStringList m_autoReplyRules;
};

} // namespace dsto
