#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QFont>
#include <QPair>
#include <QString>
#include <QVector>
#include <QWidget>
#include <QtGlobal>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QStackedWidget;

namespace dsto {

class ChargeCdcClient;
class ChargeUsb3Client;
class ChargeWavePlot;
class PillButton;
class SegmentSwitcher;
class SidebarItem;
class StatusPill;

/// 充电协议独立子界面：顶部连接栏 + 左侧功能导航 + 协议测试 / 参数调节 / 自定义命令 / 电压波形 / 运行日志。
class ChargeProtocolPage : public QWidget
{
    Q_OBJECT

public:
    explicit ChargeProtocolPage(QWidget *parent = nullptr);
    ~ChargeProtocolPage() override;

private:
    enum class Role { Text, Muted, Faint, Accent, Success, Warning, Danger };
    enum class WaveStatus { Idle, Waiting, Streaming, Stopped };
    enum class Tab { Protocol = 0, Parameters = 1, Custom = 2, Wave = 3, Log = 4 };
    enum class Mode { Cdc = 0, Usb3 = 1 };

    void build();
    QWidget *buildConnectionBar(QWidget *parent);
    QWidget *buildNavigation(QWidget *parent);
    QWidget *buildProtocolTab();
    QWidget *buildProtocolListCard(QWidget *parent);
    QWidget *buildPreviewCard(QWidget *parent, QPlainTextEdit **preview, const QString &objectName);
    QWidget *buildParameterTab();
    QWidget *buildCustomTab();
    QWidget *buildWaveTab();
    QWidget *buildValueCard(QWidget *parent);
    QWidget *buildStatusCard(QWidget *parent);
    QWidget *buildLogTab();
    QLabel *makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role,
                      QWidget *parent);

    void selectTab(int index);
    void refreshTheme();
    void updateStatusColor();
    void updateWaveStatusColor();
    void updateGroupButtons();
    void selectZoomAxis(bool yAxis);
    void updateZoomUi();
    void updatePlotSubtitle();
    void refreshChannelColors();
    void updateChannelWidgets();
    void updateWaveHint(int group);
    void resetWaveStats();
    void setWaveStatus(WaveStatus status, const QString &text);
    void applyConnectedUi();
    void applyDisconnectedUi(bool keepStatus);
    void selectMode(Mode mode);
    void updateModeUi();
    void refreshSerialPorts();

    bool hasClient() const;
    bool isClientOpen() const;
    bool sendClientCommand(const QByteArray &data);
    QString modeName() const;
    QString linkName() const;
    QString notConnectedHint() const;
    QString wavePlaceholder() const;

    void connectDevice();
    void disconnectDevice();
    bool sendCommandLine(const QString &line);
    void sendCustomCommand();
    void setWaveGroup(int group);
    void stopWave();

    void onDeviceOpened(const QString &libraryName);
    void onError(const QString &message);
    void onLogText(const QString &text);
    void onWaveBatch(quint8 group, quint8 channels, quint16 periodMs,
                     const QVector<quint32> &timestampsMs, const QVector<quint16> &seqs,
                     const QVector<quint16> &values);
    void appendLog(const QString &text);

    struct LabelRef
    {
        QLabel *label = nullptr;
        Role role = Role::Text;
    };

    struct ChannelWidgets
    {
        QWidget *container = nullptr;
        QLabel *dot = nullptr;
        QLabel *name = nullptr;
        QLabel *value = nullptr;
    };

    QVector<SidebarItem *> m_pageNav;
    Mode m_mode = Mode::Cdc;
    ChargeUsb3Client *m_usb3Client = nullptr;
    ChargeCdcClient *m_cdcClient = nullptr;
    bool m_connected = false;
    bool m_connecting = false;
    bool m_statusError = false;
    QString m_statusText;

    QLabel *m_deviceBadge = nullptr;
    QLabel *m_deviceTitle = nullptr;
    StatusPill *m_statusLabel = nullptr;
    SegmentSwitcher *m_modeSwitch = nullptr;
    QWidget *m_usb3Controls = nullptr;
    QWidget *m_cdcControls = nullptr;
    QSpinBox *m_deviceIndex = nullptr;
    QComboBox *m_serialPortCombo = nullptr;
    PillButton *m_refreshPortsButton = nullptr;
    PillButton *m_connectButton = nullptr;

    QStackedWidget *m_stack = nullptr;
    int m_currentTab = 0;

    QSpinBox *m_fixIndex = nullptr;
    PillButton *m_fixButton = nullptr;
    QComboBox *m_adjDir = nullptr;
    QSpinBox *m_adjMv = nullptr;
    PillButton *m_adjButton = nullptr;
    QLineEdit *m_customEdit = nullptr;
    PillButton *m_sendButton = nullptr;
    QLabel *m_transportHintLabel = nullptr;
    QPlainTextEdit *m_protocolPreview = nullptr;
    QPlainTextEdit *m_parameterPreview = nullptr;
    QPlainTextEdit *m_customPreview = nullptr;
    QPlainTextEdit *m_logView = nullptr;

    SegmentSwitcher *m_waveGroupSwitch = nullptr;
    PillButton *m_stopWaveButton = nullptr;
    PillButton *m_zoomXAxisButton = nullptr;
    PillButton *m_zoomYAxisButton = nullptr;
    PillButton *m_zoomResetButton = nullptr;
    PillButton *m_zoomFitAllButton = nullptr;
    ChargeWavePlot *m_plot = nullptr;
    StatusPill *m_waveStatusLabel = nullptr;
    QLabel *m_waveHintLabel = nullptr;
    QLabel *m_plotSubtitleLabel = nullptr;
    QLabel *m_zoomStateLabel = nullptr;
    QLabel *m_valueEmptyLabel = nullptr;
    QVector<ChannelWidgets> m_channels;
    QLabel *m_rateLabel = nullptr;
    QLabel *m_pointsLabel = nullptr;
    QLabel *m_seqLabel = nullptr;
    QLabel *m_droppedLabel = nullptr;

    WaveStatus m_waveStatus = WaveStatus::Idle;
    QString m_waveStatusText;

    QVector<LabelRef> m_labels;

    int m_activeGroup = 0;
    bool m_waveRunning = false;
    quint16 m_lastSeq = 0;
    bool m_hasSeq = false;
    quint32 m_dropped = 0;
    quint16 m_periodMs = 5;
    QVector<int> m_latestValues;
    QElapsedTimer m_labelClock;
};

} // namespace dsto
