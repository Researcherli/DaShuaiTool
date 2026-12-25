#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QFont>
#include <QHash>
#include <QString>
#include <QVector>
#include <QWidget>
#include <QtGlobal>

#include "core/module.h"

class QCheckBox;
class QAbstractButton;
class QComboBox;
class QLabel;
class QScrollArea;
class QSpinBox;
class QSplitter;
class QStackedWidget;

namespace dsto {

class ChargeConsolePanel;
class ChargeCdcClient;
class ChargeUsb3Client;
class ChargeWavePlot;
class PillButton;
class SegmentSwitcher;
class StatusPill;

/// 充电协议工作台：顶部连接栏 + 协议调试/电压波形切换 + 右侧常驻输出与自定义命令。
class ChargeProtocolPage : public QWidget, public ModulePageSession
{
    Q_OBJECT

public:
    explicit ChargeProtocolPage(QWidget *parent = nullptr);
    ~ChargeProtocolPage() override;

    bool releaseForLeave(QString *reason = nullptr) override;

private:
    enum class Role { Text, Muted, Faint, Accent, Success, Warning, Danger };
    enum class WaveStatus { Idle, Waiting, Streaming, Stopped };
    enum class View { Protocol = 0, Wave = 1 };
    enum class Mode { Cdc = 0, Usb3 = 1 };

    void build();
    QWidget *buildConnectionBar(QWidget *parent);
    QWidget *buildProtocolWorkbench();
    QWidget *buildQuickCard(QWidget *parent);
    QWidget *buildProtocolLaunchCard(QWidget *parent);
    QWidget *buildParameterCard(QWidget *parent);
    QWidget *buildTfcpCard(QWidget *parent);
    QWidget *buildVsCard(QWidget *parent);
    QWidget *buildWaveView();
    QWidget *buildValueCard(QWidget *parent);
    QWidget *buildStatusCard(QWidget *parent);
    QLabel *makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role,
                      QWidget *parent);

    void selectView(int index);
    void selectProtocol(const QString &proto, bool sendLaunch);
    void updateProtocolControls();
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
    void sendQuickInfo();
    void sendVsConfig();
    void sendTfcpVset();
    void sendTfcpSniff();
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

    SegmentSwitcher *m_viewSwitch = nullptr;
    QStackedWidget *m_viewStack = nullptr;

    QString m_selectedProto = QStringLiteral("tfcp");
    QHash<QString, QAbstractButton *> m_protoTiles;
    QLabel *m_activeProtoLabel = nullptr;
    QLabel *m_protoHintLabel = nullptr;
    QSpinBox *m_fixIndex = nullptr;
    PillButton *m_fixButton = nullptr;
    QComboBox *m_adjDir = nullptr;
    QSpinBox *m_adjMv = nullptr;
    PillButton *m_adjButton = nullptr;

    QWidget *m_tfcpPanel = nullptr;
    QSpinBox *m_vsetMv = nullptr;
    QSpinBox *m_vsetMa = nullptr;
    QCheckBox *m_vsetUseMa = nullptr;
    QComboBox *m_sniffSwap = nullptr;
    QSpinBox *m_sniffMv = nullptr;
    QSpinBox *m_sniffMs = nullptr;

    QWidget *m_vsPanel = nullptr;
    QLabel *m_vsTitleLabel = nullptr;
    QComboBox *m_vsSwap = nullptr;
    QSpinBox *m_vsMv = nullptr;
    PillButton *m_vsInfoButton = nullptr;

    ChargeConsolePanel *m_console = nullptr;
    QScrollArea *m_controlScroll = nullptr;
    QSplitter *m_workbenchSplitter = nullptr;
    PillButton *m_leftPaneToggleButton = nullptr;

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
