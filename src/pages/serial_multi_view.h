#pragma once

#include <QByteArray>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QSyntaxHighlighter;
class QTimer;

namespace dsto {

class SerialSession;
class SerialPlot;
class SerialLogHighlighter;
class IconButton;
class PillButton;

/// 单个串口面板：连接条 + 接收（数据 / HEX / 绘图 / 数值）+ 发送 + 统计。
///
/// 每个面板自成一体：参数、显示选项、搜索、保存、自动应答、持久化都按面板分开，
/// 多开时互不影响。
class SerialPortPanel : public QWidget
{
    Q_OBJECT

public:
    /// slot 用于设置键名（serial/panel<slot>/…），创建后不变。
    explicit SerialPortPanel(int slot, QWidget *parent = nullptr);
    ~SerialPortPanel() override;

    int slot() const { return m_slot; }
    QString portLabel() const;
    bool isOpen() const;

    void setAutoReplyRules(const QStringList &rules);
    void setHighlightEnabled(bool enabled);
    void reloadHighlightRules();
    void sendText(const QString &text);
    void showPlotPage();
    void showParameterDialog();
    void focusInput();
    void zoomFont(int delta);
    void loadSettings();
    void saveSettings();
    void refreshTheme();

signals:
    void stateChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *buildConnectRow();
    QWidget *buildReceiveCard();
    QWidget *buildSendCard();
    void build();

    void refreshPorts();
    void toggleConnection();
    void applyParameterDefaults();

    void appendReceive(const QByteArray &raw, bool tx, const QString &overrideText = QString());
    void flushReceive();
    void writeBytes(const QByteArray &payload, const QString &logText);
    void sendInput();
    void checkAutoReply(const QString &text);

    void selectPage(int index);
    void updatePageStyles();
    void clearAll();
    void saveLog();
    void searchNext(bool backward);
    void updateSearchCount();
    void resetCounters();
    void updateStats();
    void updateStatusUi();
    QString settingsKey(const QString &name) const;

    int m_slot = 1;
    SerialSession *m_session = nullptr;

    // 连接
    QComboBox *m_portCombo = nullptr;
    QComboBox *m_baudCombo = nullptr;
    IconButton *m_refreshButton = nullptr;
    PillButton *m_connectButton = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_errorLabel = nullptr;

    // 连接参数（在“参数”弹窗里编辑）
    int m_dataBits = 8;
    int m_stopBits = 1;
    int m_parity = 0;      // 0 None / 1 Even / 2 Odd / 3 Mark / 4 Space
    int m_flowControl = 0; // 0 None / 1 Hardware / 2 Software
    bool m_dtr = true;
    bool m_rts = true;
    int m_fontSize = 13;

    // 接收
    QWidget *m_pageBar = nullptr;
    QStackedWidget *m_pages = nullptr;
    QVector<QPushButton *> m_pageButtons;
    QPlainTextEdit *m_receive = nullptr;
    QPlainTextEdit *m_receiveHex = nullptr;
    SerialPlot *m_plot = nullptr;
    QLabel *m_valueLabel = nullptr;
    QLabel *m_emptyValueLabel = nullptr;
    QCheckBox *m_showTxCheck = nullptr;
    QCheckBox *m_showRxCheck = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QLabel *m_searchCount = nullptr;
    SerialLogHighlighter *m_highlighter = nullptr;
    bool m_highlightEnabled = false;
    bool m_autoScrollData = true;
    bool m_autoScrollHex = true;
    QByteArray m_pendingRx;
    QTimer *m_flushTimer = nullptr;
    int m_timeoutMs = 100;

    // 发送
    QPlainTextEdit *m_send = nullptr;
    QComboBox *m_timestampCombo = nullptr;
    QSpinBox *m_timeoutSpin = nullptr;
    QCheckBox *m_loopCheck = nullptr;
    QSpinBox *m_loopInterval = nullptr;
    QCheckBox *m_hexDisplayCheck = nullptr;
    QCheckBox *m_hexSendCheck = nullptr;
    QCheckBox *m_crCheck = nullptr;
    QCheckBox *m_lfCheck = nullptr;
    QTimer *m_loopTimer = nullptr;

    // 统计
    QLabel *m_statsLabel = nullptr;
    QTimer *m_rateTimer = nullptr;
    qint64 m_rxBytes = 0;
    qint64 m_txBytes = 0;
    qint64 m_rxRate = 0;
    qint64 m_txRate = 0;
    qint64 m_rxLast = 0;
    qint64 m_txLast = 0;

    QStringList m_autoReplyRules;
    bool m_loading = false;
};

} // namespace dsto
