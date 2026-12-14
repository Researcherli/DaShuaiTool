#pragma once

#include <QWidget>

#include "core/serial_session.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QSpinBox;
class QPushButton;
class QStackedWidget;
class QHBoxLayout;
class QTabBar;
class QSyntaxHighlighter;
class QTabWidget;
class QTimer;

namespace dsto {

class IconButton;
class PillButton;
class SerialMultiView;
class SerialPlot;
class SerialPortPanel;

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
    QWidget *buildCommandPanel();
    QWidget *buildSendCard();
    QLabel *buildStatusBar();
    void showDisplaySettings();
    void toggleMultiMode();
    QWidget *buildMenuCard();
    QWidget *buildSerialTabBar();
    void addSerialPanel();
    void removeSerialPanel(int index);
    void switchToSerialPanel(SerialPortPanel *panel);
    void updateSerialTab(SerialPortPanel *panel);
    SerialPortPanel *currentSerialPanel() const;
    void flushReceive();
    void zoomFont(int delta);

    void refreshPorts();
    void toggleConnection();
    void sendFromInput();
    void appendReceive(const QByteArray &data, bool tx);
    void clearReceive();
    void saveReceive();
    void showCommandPanel();
    void toggleCommandPanel();
    void refreshCommandList();
    void moveCommand(int delta);
    void renumberCommands();
    void searchNext(bool backward);
    void updateSearchCount();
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

    // 连接参数：顶部只放端口与波特率，其余在“设置”里编辑
    int m_dataBits = 8;
    int m_stopBits = 1;
    int m_parity = 0;
    int m_flowControl = 0;
    bool m_dtr = true;
    bool m_rts = true;
    int m_fontSize = 13;

    QByteArray m_rxBuffer;
    QTimer *m_rxFlushTimer = nullptr;
    PillButton *m_connectButton = nullptr;
    IconButton *m_refreshButton = nullptr;
    QLabel *m_connectionLabel = nullptr;

    // 接收
    QTabWidget *m_receiveTabs = nullptr;
    QPlainTextEdit *m_receive = nullptr;
    QPlainTextEdit *m_receiveHex = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    SerialPlot *m_plot = nullptr;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_connectCard = nullptr;
    QPushButton *m_commandButton = nullptr;
    QPushButton *m_autoReplyButton = nullptr;
    QPushButton *m_highlightButton = nullptr;
    QPushButton *m_multiButton = nullptr;
    QTabBar *m_serialTabBar = nullptr;
    QStackedWidget *m_serialStack = nullptr;
    QVector<SerialPortPanel *> m_serialPanels;
    QHBoxLayout *m_tabLayout = nullptr;
    QVector<QWidget *> m_tabCards;
    QVector<QPushButton *> m_tabMainButtons;
    QVector<QPushButton *> m_tabCloseButtons;
    QPushButton *m_addTabButton = nullptr;
    SerialMultiView *m_multiView = nullptr;
    bool m_multiMode = false;
    QWidget *m_commandPanel = nullptr;
    QListWidget *m_commandList = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QLabel *m_searchCount = nullptr;
    QLabel *m_valueLabel = nullptr;
    QSyntaxHighlighter *m_highlighter = nullptr;
    QCheckBox *m_hexDisplayCheck = nullptr;
    QComboBox *m_timestampCombo = nullptr;
    QCheckBox *m_showTxCheck = nullptr;
    QCheckBox *m_showRxCheck = nullptr;
    bool m_autoScrollData = true;
    bool m_autoScrollHex = true;
    PillButton *m_clearButton = nullptr;
    PillButton *m_saveButton = nullptr;

    // 发送
    QPlainTextEdit *m_send = nullptr;
    QCheckBox *m_hexSendCheck = nullptr;
    QCheckBox *m_crCheck = nullptr;
    QCheckBox *m_lfCheck = nullptr;
    QCheckBox *m_loopCheck = nullptr;
    QSpinBox *m_loopInterval = nullptr;
    QSpinBox *m_timeoutSpin = nullptr;
    int m_timeoutMs = 100;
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

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
};

} // namespace dsto
