#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QSerialPort>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "core/firmware_image.h"
#include "core/upgrade_protocol.h"

namespace dsto {

/// 设备升级控制器：串口握手、进入 BOOT、分块传输、重连与升级后版本校验。
class DeviceUpgradeController : public QObject
{
    Q_OBJECT

public:
    enum class Phase {
        Idle,
        Handshake,
        Version,
        EnterBoot,
        WaitReconnect,
        RequestUpdate,
        Transferring,
        Done,
        Failed
    };
    Q_ENUM(Phase)

    explicit DeviceUpgradeController(QObject *parent = nullptr);
    ~DeviceUpgradeController() override;

    bool openDevice(const QString &portName, int baudRate);
    void closeDevice();
    bool isOpen() const;
    bool isUpgrading() const { return m_upgrading; }
    Phase phase() const { return m_phase; }
    upgrade::DeviceVersion deviceVersion() const { return m_device; }
    upgrade::Identity deviceIdentity() const { return m_identity; }
    QString portName() const { return m_portName; }

    QString precheckUpgrade(const FirmwareImage &image) const;
    void startUpgrade(const FirmwareImage &image);
    void cancelUpgrade();

signals:
    void openedChanged(bool open);
    void deviceChanged(const dsto::upgrade::DeviceVersion &version,
                       dsto::upgrade::Identity identity);
    void phaseChanged(dsto::DeviceUpgradeController::Phase phase);
    void upgradingChanged(bool upgrading);
    void progressChanged(qint64 written, qint64 total, int blocks, int totalBlocks);
    void logMessage(const QString &text);
    void traffic(bool tx, const QByteArray &data, const QString &summary);
    void upgradeFinished(bool success, const QString &message);

private slots:
    void onPortData();
    void onPortError(QSerialPort::SerialPortError error);
    void onReplyTimeout();
    void onReconnectTick();

private:
    enum class HandshakeExpect { Any, Boot, App };
    enum class VersionPurpose { Display, RequestUpgrade, VerifyApp };

    bool openPort(const QString &portName, int baudRate);
    void closePortInternal();
    bool writeRaw(const QByteArray &data, const QString &summary);
    bool sendTextCommand(const QString &command, int timeoutMs);
    void armReplyTimer(int timeoutMs);

    void setPhase(Phase phase);
    void setUpgrading(bool upgrading);
    void clearDevice();
    void processRxBuffer();
    bool handleFailResponse();
    void handleIdentity(upgrade::Identity identity);
    void handleVersion(const upgrade::DeviceVersion &version);
    void handleEnterBootReset();
    void handleUpdateReady();
    void handleBlockAck();
    void sendUpdateRequest();
    void sendNextChunk();
    void startEnterBoot();
    void beginWaitReconnect(HandshakeExpect expect);
    void resumeWaitReconnect();
    QString findReconnectPortName() const;
    void failUpgrade(const QString &stage, const QString &detail);
    void failConnection(const QString &stage, const QString &detail);
    QString stageNameForPhase() const;
    bool deviceIsBoot() const;

    QSerialPort *m_port = nullptr;
    QTimer m_replyTimer;
    QTimer m_reconnectTimer;
    QElapsedTimer m_reconnectClock;

    QString m_portName;
    QString m_deviceSerial;
    int m_baudRate = 115200;
    QByteArray m_rx;

    Phase m_phase = Phase::Idle;
    upgrade::Identity m_identity = upgrade::Identity::Unknown;
    upgrade::DeviceVersion m_device;
    bool m_upgrading = false;

    HandshakeExpect m_handshakeExpect = HandshakeExpect::Any;
    HandshakeExpect m_reconnectExpect = HandshakeExpect::Any;
    VersionPurpose m_versionPurpose = VersionPurpose::Display;
    bool m_reconnectAttempt = false;
    bool m_reconnectMismatchLogged = false;
    bool m_intentionalClose = false;

    QStringList m_candidates;
    int m_candidateIndex = 0;

    FirmwareImage m_image;
    QByteArray m_transfer;
    qint64 m_written = 0;
    int m_blocks = 0;
    int m_totalBlocks = 0;
    QString m_previousVersion;
};

} // namespace dsto
