#pragma once

#include <QWidget>
#include <QVector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QSyntaxHighlighter;
class QTabWidget;

namespace dsto {

class SerialSession;
class SerialPlot;
class IconButton;
class PillButton;

/// 多串口视图里的单个串口面板：连接条 + 接收 + 发送。
class SerialPortPanel : public QWidget
{
    Q_OBJECT

public:
    explicit SerialPortPanel(QWidget *parent = nullptr);
    ~SerialPortPanel() override;

    SerialSession *session() const { return m_session; }
    void sendText(const QString &text);
    void selectPortAt(int index);
    void setHighlightEnabled(bool enabled);
    void showPlotTab();
    QString portLabel() const;
    bool isOpen() const;

signals:
    void stateChanged();

private:
    void build();
    void refreshPorts();
    void toggleConnection();
    void appendReceive(const QByteArray &data, bool tx);
    void sendInput();
    void checkAutoReply(const QString &text);
    void flushReceive();
    void clearReceive();

    SerialSession *m_session = nullptr;
    QComboBox *m_portCombo = nullptr;
    QComboBox *m_baudCombo = nullptr;
    PillButton *m_connectButton = nullptr;
    QLabel *m_statusLabel = nullptr;
    QTabWidget *m_receiveTabs = nullptr;
    QPlainTextEdit *m_receive = nullptr;
    QPlainTextEdit *m_receiveHex = nullptr;
    QCheckBox *m_showTxCheck = nullptr;
    QCheckBox *m_showRxCheck = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QComboBox *m_timestampCombo = nullptr;
    QSpinBox *m_timeoutSpin = nullptr;
    QCheckBox *m_loopCheck = nullptr;
    QSpinBox *m_loopInterval = nullptr;
    QCheckBox *m_hexDisplayCheck = nullptr;
    QCheckBox *m_hexSendCheck = nullptr;
    QCheckBox *m_crCheck = nullptr;
    QCheckBox *m_lfCheck = nullptr;
    QPlainTextEdit *m_send = nullptr;
    SerialPlot *m_plot = nullptr;
    QLabel *m_valueLabel = nullptr;
    QSyntaxHighlighter *m_highlighter = nullptr;
    QTimer *m_flushTimer = nullptr;
    QByteArray m_pendingRx;
    bool m_highlightEnabled = true;
    bool m_autoScrollData = true;
    bool m_autoScrollHex = true;
};

/// 多串口标签页视图，最多同时打开 4 个串口。
class SerialMultiView : public QWidget
{
    Q_OBJECT

public:
    explicit SerialMultiView(QWidget *parent = nullptr);

    void ensurePanel();
    int panelCount() const { return m_panels.size(); }

private:
    void addPanel();
    void removePanel(int index);
    void updateTabTitle(SerialPortPanel *panel);

    QTabWidget *m_tabs = nullptr;
    QVector<SerialPortPanel *> m_panels;
};

} // namespace dsto
