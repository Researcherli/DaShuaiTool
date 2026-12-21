#include "core/device_upgrade_controller.h"

#include <QSerialPortInfo>

namespace dsto {

DeviceUpgradeController::DeviceUpgradeController(QObject *parent)
    : QObject(parent)
    , m_port(new QSerialPort(this))
{
    m_replyTimer.setSingleShot(true);
    connect(&m_replyTimer, &QTimer::timeout, this, &DeviceUpgradeController::onReplyTimeout);

    m_reconnectTimer.setInterval(upgrade::kReconnectPollMs);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &DeviceUpgradeController::onReconnectTick);

    connect(m_port, &QSerialPort::readyRead, this, &DeviceUpgradeController::onPortData);
    connect(m_port, &QSerialPort::errorOccurred, this, &DeviceUpgradeController::onPortError);
}

DeviceUpgradeController::~DeviceUpgradeController()
{
    m_replyTimer.stop();
    m_reconnectTimer.stop();
    if (m_port && m_port->isOpen()) {
        m_intentionalClose = true;
        m_port->close();
        m_intentionalClose = false;
    }
}

bool DeviceUpgradeController::isOpen() const
{
    return m_port && m_port->isOpen();
}

bool DeviceUpgradeController::deviceIsBoot() const
{
    return m_device.isBoot || m_identity == upgrade::Identity::Boot;
}

bool DeviceUpgradeController::openPort(const QString &portName, int baudRate)
{
    if (m_port->isOpen()) {
        m_intentionalClose = true;
        m_port->close();
        m_intentionalClose = false;
    }

    m_port->setPortName(portName);
    const bool configured = m_port->setBaudRate(baudRate)
                            && m_port->setDataBits(QSerialPort::Data8)
                            && m_port->setStopBits(QSerialPort::OneStop)
                            && m_port->setParity(QSerialPort::NoParity)
                            && m_port->setFlowControl(QSerialPort::NoFlowControl);
    if (!configured) {
        emit logMessage(QStringLiteral("串口参数不被驱动支持：%1").arg(m_port->errorString()));
        return false;
    }
    if (!m_port->open(QIODevice::ReadWrite)) {
        emit logMessage(QStringLiteral("打开 %1 失败：%2").arg(portName, m_port->errorString()));
        return false;
    }
    m_port->setDataTerminalReady(true);
    m_port->setRequestToSend(true);
    m_rx.clear();
    return true;
}

void DeviceUpgradeController::closePortInternal()
{
    const bool wasOpen = m_port && m_port->isOpen();
    if (wasOpen) {
        m_intentionalClose = true;
        m_port->close();
        m_intentionalClose = false;
    }
    if (wasOpen)
        emit openedChanged(false);
}

bool DeviceUpgradeController::writeRaw(const QByteArray &data, const QString &summary)
{
    if (!m_port || !m_port->isOpen()) {
        emit logMessage(QStringLiteral("串口未连接，无法发送"));
        return false;
    }
    const qint64 written = m_port->write(data);
    if (written != data.size()) {
        emit logMessage(QStringLiteral("串口写入失败：%1").arg(m_port->errorString()));
        return false;
    }
    emit traffic(true, data, summary);
    return true;
}

bool DeviceUpgradeController::sendTextCommand(const QString &command, int timeoutMs)
{
    const QByteArray bytes = command.toLatin1();
    if (!writeRaw(bytes, command))
        return false;
    armReplyTimer(timeoutMs);
    return true;
}

void DeviceUpgradeController::armReplyTimer(int timeoutMs)
{
    m_replyTimer.start(timeoutMs);
}

void DeviceUpgradeController::setPhase(Phase phase)
{
    if (m_phase == phase)
        return;
    m_phase = phase;
    emit phaseChanged(m_phase);
}

void DeviceUpgradeController::setUpgrading(bool upgrading)
{
    if (m_upgrading == upgrading)
        return;
    m_upgrading = upgrading;
    emit upgradingChanged(m_upgrading);
}

void DeviceUpgradeController::clearDevice()
{
    m_identity = upgrade::Identity::Unknown;
    m_device = upgrade::DeviceVersion();
    emit deviceChanged(m_device, m_identity);
}

bool DeviceUpgradeController::openDevice(const QString &portName, int baudRate)
{
    if (m_upgrading)
        return false;

    m_replyTimer.stop();
    m_reconnectTimer.stop();
    m_reconnectAttempt = false;
    m_reconnectExpect = HandshakeExpect::Any;
    m_handshakeExpect = HandshakeExpect::Any;
    m_versionPurpose = VersionPurpose::Display;
    clearDevice();

    m_portName = portName;
    m_deviceSerial = QSerialPortInfo(portName).serialNumber();
    m_baudRate = baudRate;

    if (!openPort(portName, baudRate)) {
        setPhase(Phase::Idle);
        return false;
    }

    emit logMessage(QStringLiteral("串口已打开：%1（%2 8N1）").arg(portName).arg(baudRate));
    emit openedChanged(true);
    setPhase(Phase::Handshake);
    if (!sendTextCommand(QString::fromLatin1(upgrade::kCmdIdentity), upgrade::kReplyTimeoutMs)) {
        closePortInternal();
        setPhase(Phase::Idle);
        return false;
    }
    return true;
}

void DeviceUpgradeController::closeDevice()
{
    if (m_upgrading) {
        cancelUpgrade();
        return;
    }
    m_replyTimer.stop();
    m_reconnectTimer.stop();
    m_reconnectAttempt = false;
    m_reconnectExpect = HandshakeExpect::Any;
    const bool wasOpen = isOpen();
    closePortInternal();
    clearDevice();
    setPhase(Phase::Idle);
    if (wasOpen)
        emit logMessage(QStringLiteral("串口已断开"));
}

QString DeviceUpgradeController::precheckUpgrade(const FirmwareImage &image) const
{
    if (m_upgrading)
        return QStringLiteral("升级正在进行中");
    if (!isOpen())
        return QStringLiteral("请先连接设备");
    if (!m_device.valid)
        return QStringLiteral("尚未读到设备版本");
    if (!image.valid)
        return QStringLiteral("该文件不是有效的 JCID 固件包");
    if (QString::compare(image.deviceModel, m_device.deviceModel, Qt::CaseInsensitive) != 0) {
        return QStringLiteral("固件型号 %1 与设备 %2 不匹配")
            .arg(image.deviceModel, m_device.deviceModel);
    }
    if (!deviceIsBoot() && image.version == m_device.version) {
        return QStringLiteral("固件版本与设备当前版本相同（%1），无需升级").arg(m_device.version);
    }
    return QString();
}

void DeviceUpgradeController::startUpgrade(const FirmwareImage &image)
{
    if (m_upgrading)
        return;

    m_image = image;
    m_transfer = image.transferData();
    if (m_transfer.isEmpty()) {
        emit logMessage(QStringLiteral("固件数据为空，无法升级"));
        return;
    }

    m_written = 0;
    m_blocks = 0;
    m_totalBlocks = int((m_transfer.size() + upgrade::kChunkSize - 1) / upgrade::kChunkSize);
    m_previousVersion = m_device.version;
    m_candidates.clear();
    m_candidateIndex = 0;
    m_reconnectExpect = HandshakeExpect::Any;
    m_reconnectAttempt = false;
    m_reconnectMismatchLogged = false;
    m_replyTimer.stop();
    m_reconnectTimer.stop();
    m_rx.clear();

    setUpgrading(true);
    emit progressChanged(0, m_transfer.size(), 0, m_totalBlocks);
    emit logMessage(QStringLiteral("--- 开始升级 %1：%2 → %3（%4 字节）---")
                        .arg(image.fileName, m_previousVersion, image.version)
                        .arg(m_transfer.size()));

    if (deviceIsBoot()) {
        emit logMessage(QStringLiteral("设备已处于升级模式，直接开始传输"));
        sendUpdateRequest();
        return;
    }
    startEnterBoot();
}

void DeviceUpgradeController::cancelUpgrade()
{
    if (!m_upgrading)
        return;

    m_replyTimer.stop();
    m_reconnectTimer.stop();
    m_reconnectAttempt = false;
    m_reconnectExpect = HandshakeExpect::Any;
    closePortInternal();
    clearDevice();
    setUpgrading(false);
    setPhase(Phase::Idle);
    emit logMessage(QStringLiteral("升级已取消"));
    emit upgradeFinished(false, QStringLiteral("升级已取消"));
}

void DeviceUpgradeController::startEnterBoot()
{
    m_candidates.clear();
    if (!m_device.raw.isEmpty())
        m_candidates.append(m_device.raw);
    m_candidates.append(QString::fromLatin1(upgrade::kCmdReset));
    m_candidateIndex = 0;

    setPhase(Phase::EnterBoot);
    const QString candidate = m_candidates.at(0);
    if (!writeRaw(candidate.toLatin1(), candidate)) {
        emit logMessage(QStringLiteral("设备已断开，正在等待其以升级模式重新出现…"));
        beginWaitReconnect(HandshakeExpect::Boot);
        return;
    }
    armReplyTimer(upgrade::kEnterBootReplyTimeoutMs);
}

void DeviceUpgradeController::sendUpdateRequest()
{
    if (!isOpen()) {
        failUpgrade(QStringLiteral("请求升级"), QStringLiteral("串口未连接"));
        return;
    }
    const QString command = upgrade::buildUpdateRequest(m_image.payloadSize,
                                                        m_device.deviceType,
                                                        m_device.version);
    emit logMessage(QStringLiteral("请求升级：%1").arg(command));
    setPhase(Phase::RequestUpdate);
    if (!sendTextCommand(command, upgrade::kReplyTimeoutMs)) {
        failUpgrade(QStringLiteral("请求升级"), QStringLiteral("串口写入失败"));
    }
}

void DeviceUpgradeController::sendNextChunk()
{
    if (!isOpen()) {
        failUpgrade(QStringLiteral("传输固件"), QStringLiteral("串口已断开"));
        return;
    }
    if (m_written >= m_transfer.size()) {
        failUpgrade(QStringLiteral("传输固件"), QStringLiteral("固件数据长度异常"));
        return;
    }

    const qint64 offset = m_written;
    const int chunkLen = int(qMin<qint64>(upgrade::kChunkSize, m_transfer.size() - offset));
    const QByteArray chunk = m_transfer.mid(int(offset), chunkLen);
    const QString summary = QStringLiteral("固件块 %1/%2 · %3 B @ 0x%4")
                                .arg(m_blocks + 1)
                                .arg(m_totalBlocks)
                                .arg(chunkLen)
                                .arg(offset, 8, 16, QLatin1Char('0'));
    setPhase(Phase::Transferring);
    if (!writeRaw(chunk, summary)) {
        failUpgrade(QStringLiteral("传输固件"), QStringLiteral("串口写入失败"));
        return;
    }
    m_written += chunkLen;
    emit progressChanged(m_written, m_transfer.size(), m_blocks, m_totalBlocks);
    armReplyTimer(upgrade::kChunkAckTimeoutMs);
}

void DeviceUpgradeController::handleUpdateReady()
{
    m_replyTimer.stop();
    emit logMessage(QStringLiteral("设备已就绪，开始传输固件（%1 字节）").arg(m_transfer.size()));
    m_written = 0;
    m_blocks = 0;
    setPhase(Phase::Transferring);
    sendNextChunk();
}

void DeviceUpgradeController::handleBlockAck()
{
    m_replyTimer.stop();
    ++m_blocks;
    emit progressChanged(m_written, m_transfer.size(), m_blocks, m_totalBlocks);
    if (m_written < m_transfer.size()) {
        sendNextChunk();
        return;
    }

    emit logMessage(QStringLiteral("固件已全部写入并通过设备校验（%1 块）").arg(m_blocks));
    emit logMessage(QStringLiteral("校验通过，等待设备重启"));
    emit progressChanged(m_transfer.size(), m_transfer.size(), m_totalBlocks, m_totalBlocks);
    beginWaitReconnect(HandshakeExpect::App);
}

void DeviceUpgradeController::handleEnterBootReset()
{
    m_replyTimer.stop();
    emit logMessage(QStringLiteral("设备正在重启进入升级模式…"));
    beginWaitReconnect(HandshakeExpect::Boot);
}

void DeviceUpgradeController::handleIdentity(upgrade::Identity identity)
{
    if (m_phase == Phase::Handshake && m_handshakeExpect != HandshakeExpect::Any) {
        const HandshakeExpect expect = m_handshakeExpect;
        const bool matched = (expect == HandshakeExpect::Boot && identity == upgrade::Identity::Boot)
                             || (expect == HandshakeExpect::App
                                 && identity == upgrade::Identity::User);
        if (!matched) {
            if (!m_reconnectMismatchLogged) {
                m_reconnectMismatchLogged = true;
                if (expect == HandshakeExpect::Boot) {
                    emit logMessage(
                        QStringLiteral("设备仍为 APP 模式，继续等待其进入升级模式…"));
                } else {
                    emit logMessage(
                        QStringLiteral("设备重新出现但仍为 BOOT 模式（尚未跳转 App），继续等待…"));
                }
            }
            resumeWaitReconnect();
            return;
        }

        m_identity = identity;
        emit deviceChanged(m_device, m_identity);
        m_handshakeExpect = HandshakeExpect::Any;
        m_versionPurpose = (expect == HandshakeExpect::Boot) ? VersionPurpose::RequestUpgrade
                                                             : VersionPurpose::VerifyApp;
        setPhase(Phase::Version);
        if (!sendTextCommand(QString::fromLatin1(upgrade::kCmdVersion),
                             upgrade::kReplyTimeoutMs)) {
            if (m_reconnectAttempt)
                resumeWaitReconnect();
            else
                failUpgrade(QStringLiteral("读取版本"), QStringLiteral("串口写入失败"));
        }
        return;
    }

    m_identity = identity;
    emit deviceChanged(m_device, m_identity);
    emit logMessage(QStringLiteral("设备身份：%1").arg(upgrade::identityLabel(identity)));
    m_handshakeExpect = HandshakeExpect::Any;
    m_versionPurpose = VersionPurpose::Display;
    setPhase(Phase::Version);
    if (!sendTextCommand(QString::fromLatin1(upgrade::kCmdVersion), upgrade::kReplyTimeoutMs))
        failConnection(QStringLiteral("读取版本"), QStringLiteral("串口写入失败"));
}

void DeviceUpgradeController::handleVersion(const upgrade::DeviceVersion &version)
{
    m_device = version;
    if (m_identity == upgrade::Identity::Unknown) {
        m_identity = version.isBoot ? upgrade::Identity::Boot : upgrade::Identity::User;
    }
    emit deviceChanged(m_device, m_identity);
    emit logMessage(QStringLiteral("设备版本：%1 · %2").arg(version.deviceModel, version.version));

    if (m_versionPurpose == VersionPurpose::Display) {
        m_versionPurpose = VersionPurpose::Display;
        setPhase(Phase::Idle);
        return;
    }

    if (m_versionPurpose == VersionPurpose::RequestUpgrade) {
        m_reconnectAttempt = false;
        m_reconnectExpect = HandshakeExpect::Any;
        if (!deviceIsBoot()) {
            failUpgrade(QStringLiteral("进入升级模式"), QStringLiteral("设备未进入 BOOT 模式"));
            return;
        }
        if (QString::compare(version.deviceModel, m_image.deviceModel, Qt::CaseInsensitive) != 0) {
            failUpgrade(QStringLiteral("进入升级模式"),
                        QStringLiteral("固件型号 %1 与设备 %2 不匹配")
                            .arg(m_image.deviceModel, version.deviceModel));
            return;
        }
        sendUpdateRequest();
        return;
    }

    m_reconnectAttempt = false;
    m_reconnectExpect = HandshakeExpect::Any;
    if (version.version == m_image.version
        && QString::compare(version.deviceModel, m_image.deviceModel, Qt::CaseInsensitive) == 0) {
        const QString message = QStringLiteral("升级成功：%1 → %2（设备 %3，共 %4 字节）")
                                    .arg(m_previousVersion, m_image.version, version.deviceModel)
                                    .arg(m_transfer.size());
        m_replyTimer.stop();
        m_reconnectTimer.stop();
        emit logMessage(message);
        emit progressChanged(m_transfer.size(), m_transfer.size(), m_totalBlocks, m_totalBlocks);
        setUpgrading(false);
        setPhase(Phase::Idle);
        emit upgradeFinished(true, message);
        return;
    }

    const QString seen = version.valid ? version.version : QStringLiteral("未知");
    failUpgrade(QStringLiteral("校验升级结果"),
                QStringLiteral("升级后读到的版本是 %1，与目标 %2 不一致")
                    .arg(seen, m_image.version));
}

void DeviceUpgradeController::beginWaitReconnect(HandshakeExpect expect)
{
    m_replyTimer.stop();
    m_rx.clear();
    m_reconnectExpect = expect;
    m_reconnectAttempt = true;
    m_reconnectMismatchLogged = false;
    m_candidateIndex = 0;
    closePortInternal();
    setPhase(Phase::WaitReconnect);
    m_reconnectClock.restart();
    m_reconnectTimer.start(upgrade::kReconnectPollMs);
}

void DeviceUpgradeController::resumeWaitReconnect()
{
    m_replyTimer.stop();
    m_rx.clear();
    closePortInternal();
    setPhase(Phase::WaitReconnect);
    if (!m_reconnectTimer.isActive())
        m_reconnectTimer.start(upgrade::kReconnectPollMs);
}

QString DeviceUpgradeController::findReconnectPortName() const
{
    const QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : ports) {
        if (QString::compare(info.portName(), m_portName, Qt::CaseInsensitive) == 0
            || QString::compare(info.systemLocation(), m_portName, Qt::CaseInsensitive) == 0) {
            return info.portName();
        }
    }
    if (!m_deviceSerial.isEmpty()) {
        for (const QSerialPortInfo &info : ports) {
            if (info.serialNumber().compare(m_deviceSerial, Qt::CaseInsensitive) == 0)
                return info.portName();
        }
    }
    for (const QSerialPortInfo &info : ports) {
        if (info.serialNumber().startsWith(QStringLiteral("JCID_"), Qt::CaseInsensitive)
            || info.description().contains(QStringLiteral("JCID"), Qt::CaseInsensitive)
            || info.manufacturer().contains(QStringLiteral("JCID"), Qt::CaseInsensitive)) {
            return info.portName();
        }
    }
    return QString();
}

void DeviceUpgradeController::onReconnectTick()
{
    if (m_phase != Phase::WaitReconnect) {
        m_reconnectTimer.stop();
        return;
    }
    if (!m_reconnectClock.isValid())
        m_reconnectClock.start();
    if (m_reconnectClock.elapsed() >= upgrade::kReconnectTimeoutMs) {
        m_reconnectTimer.stop();
        const QString stage = (m_reconnectExpect == HandshakeExpect::Boot)
                                  ? QStringLiteral("等待设备进入升级模式")
                                  : QStringLiteral("等待设备重新出现");
        failUpgrade(stage, QStringLiteral("超时未检测到设备"));
        return;
    }
    if (isOpen())
        return;

    const QString candidatePort = findReconnectPortName();
    if (candidatePort.isEmpty())
        return;
    if (!openPort(candidatePort, m_baudRate))
        return;

    m_portName = candidatePort;
    emit logMessage(QStringLiteral("设备已重新出现：%1").arg(candidatePort));
    emit openedChanged(true);
    m_reconnectTimer.stop();
    m_rx.clear();
    setPhase(Phase::Handshake);
    m_handshakeExpect = m_reconnectExpect;
    if (!sendTextCommand(QString::fromLatin1(upgrade::kCmdIdentity), upgrade::kReplyTimeoutMs)) {
        m_replyTimer.stop();
        resumeWaitReconnect();
    }
}

void DeviceUpgradeController::onPortData()
{
    if (!m_port || !m_port->isOpen())
        return;
    const QByteArray data = m_port->readAll();
    if (data.isEmpty())
        return;

    const QByteArray trimmed = data.trimmed();
    bool printable = !trimmed.isEmpty();
    for (const char ch : trimmed) {
        const unsigned char value = static_cast<unsigned char>(ch);
        if (value < 0x20 || value > 0x7E) {
            printable = false;
            break;
        }
    }
    const QString summary = (printable && trimmed.size() <= 80)
                                ? QString::fromLatin1(trimmed)
                                : QStringLiteral("%1 字节").arg(data.size());
    emit traffic(false, data, summary);

    m_rx.append(data);
    if (m_rx.size() > 65536)
        m_rx = m_rx.right(4096);
    processRxBuffer();
}

void DeviceUpgradeController::processRxBuffer()
{
    if (m_rx.isEmpty())
        return;
    if (handleFailResponse())
        return;

    switch (m_phase) {
    case Phase::Handshake: {
        const upgrade::Identity identity = upgrade::parseIdentity(m_rx);
        if (identity == upgrade::Identity::Unknown)
            return;
        m_rx.clear();
        handleIdentity(identity);
        break;
    }
    case Phase::Version: {
        const upgrade::DeviceVersion version = upgrade::parseVersion(m_rx);
        if (!version.valid)
            return;
        m_rx.clear();
        m_replyTimer.stop();
        handleVersion(version);
        break;
    }
    case Phase::EnterBoot:
        if (m_rx.contains(upgrade::kCmdReset)) {
            m_rx.clear();
            handleEnterBootReset();
        }
        break;
    case Phase::RequestUpdate:
        if (m_rx.contains(upgrade::kRespUpdate)) {
            m_rx.clear();
            handleUpdateReady();
        }
        break;
    case Phase::Transferring:
        if (m_rx.contains(upgrade::kRespAck)) {
            m_rx.clear();
            handleBlockAck();
        }
        break;
    default:
        if (m_phase != Phase::WaitReconnect)
            m_rx.clear();
        break;
    }
}

bool DeviceUpgradeController::handleFailResponse()
{
    const upgrade::FailInfo fail = upgrade::parseFail(m_rx);
    if (!fail.isFail)
        return false;

    m_rx.clear();
    m_replyTimer.stop();
    QString detail = QStringLiteral("设备返回失败");
    if (!fail.reason.isEmpty()) {
        const QString description = upgrade::failReasonText(fail.reason);
        detail = (description == fail.reason)
                     ? QStringLiteral("设备返回失败：%1").arg(fail.reason)
                     : QStringLiteral("设备返回失败：%1（%2）").arg(fail.reason, description);
    }
    if (m_upgrading)
        failUpgrade(stageNameForPhase(), detail);
    else
        failConnection(stageNameForPhase(), detail);
    return true;
}

void DeviceUpgradeController::onReplyTimeout()
{
    switch (m_phase) {
    case Phase::Handshake:
        if (m_reconnectAttempt) {
            emit logMessage(QStringLiteral("握手等待回复超时，继续等待设备重新出现…"));
            resumeWaitReconnect();
        } else {
            failConnection(QStringLiteral("握手"), QStringLiteral("等待回复超时"));
        }
        break;
    case Phase::Version:
        if (m_reconnectAttempt) {
            emit logMessage(QStringLiteral("读取版本等待回复超时，继续等待设备重新出现…"));
            resumeWaitReconnect();
        } else if (m_versionPurpose == VersionPurpose::Display) {
            failConnection(QStringLiteral("读取版本"), QStringLiteral("等待回复超时"));
        } else {
            failUpgrade(QStringLiteral("读取版本"), QStringLiteral("等待回复超时"));
        }
        break;
    case Phase::EnterBoot: {
        if (isOpen() && (m_candidateIndex + 1) < m_candidates.size()) {
            ++m_candidateIndex;
            const QString candidate = m_candidates.at(m_candidateIndex);
            emit logMessage(QStringLiteral("改用 %1 再试一次…").arg(candidate));
            if (!writeRaw(candidate.toLatin1(), candidate)) {
                emit logMessage(QStringLiteral("设备已断开，正在等待其以升级模式重新出现…"));
                beginWaitReconnect(HandshakeExpect::Boot);
                break;
            }
            armReplyTimer(upgrade::kEnterBootReplyTimeoutMs);
            break;
        }
        emit logMessage(QStringLiteral("设备正在重启进入升级模式…"));
        beginWaitReconnect(HandshakeExpect::Boot);
        break;
    }
    case Phase::RequestUpdate:
        failUpgrade(QStringLiteral("请求升级"), QStringLiteral("等待回复超时"));
        break;
    case Phase::Transferring:
        failUpgrade(QStringLiteral("传输固件"), QStringLiteral("等待回复超时"));
        break;
    default:
        break;
    }
}

void DeviceUpgradeController::onPortError(QSerialPort::SerialPortError error)
{
    if (error == QSerialPort::NoError || m_intentionalClose)
        return;

    const bool fatal = (error == QSerialPort::ResourceError)
                       || (error == QSerialPort::DeviceNotFoundError)
                       || (error == QSerialPort::PermissionError);
    if (!fatal)
        return;

    const bool portOpen = m_port && m_port->isOpen();
    if (!portOpen && !m_upgrading)
        return;

    const QString message = m_port->errorString();
    emit logMessage(QStringLiteral("[串口] %1").arg(message));

    if (!m_upgrading) {
        m_replyTimer.stop();
        m_reconnectTimer.stop();
        closePortInternal();
        clearDevice();
        setPhase(Phase::Idle);
        emit logMessage(QStringLiteral("设备连接已断开"));
        return;
    }

    if (m_phase == Phase::EnterBoot) {
        m_replyTimer.stop();
        emit logMessage(QStringLiteral("设备正在重启进入升级模式…"));
        beginWaitReconnect(HandshakeExpect::Boot);
        return;
    }
    if (m_reconnectAttempt && (m_phase == Phase::Handshake || m_phase == Phase::Version)) {
        resumeWaitReconnect();
        return;
    }
    if (m_phase == Phase::WaitReconnect)
        return;
    failUpgrade(stageNameForPhase(), QStringLiteral("串口已断开：%1").arg(message));
}

void DeviceUpgradeController::failConnection(const QString &stage, const QString &detail)
{
    m_replyTimer.stop();
    m_reconnectTimer.stop();
    const QString message = QStringLiteral("%1：%2").arg(stage, detail);
    emit logMessage(message);
    closePortInternal();
    clearDevice();
    setPhase(Phase::Failed);
}

void DeviceUpgradeController::failUpgrade(const QString &stage, const QString &detail)
{
    m_replyTimer.stop();
    m_reconnectTimer.stop();
    m_reconnectAttempt = false;
    m_reconnectExpect = HandshakeExpect::Any;
    const QString message = QStringLiteral("升级失败（%1）：%2").arg(stage, detail);
    emit logMessage(message);
    closePortInternal();
    clearDevice();
    if (m_upgrading)
        setUpgrading(false);
    setPhase(Phase::Failed);
    emit upgradeFinished(false, message);
}

QString DeviceUpgradeController::stageNameForPhase() const
{
    switch (m_phase) {
    case Phase::Handshake:
        return QStringLiteral("握手");
    case Phase::Version:
        return QStringLiteral("读取版本");
    case Phase::EnterBoot:
        return QStringLiteral("进入升级模式");
    case Phase::WaitReconnect:
        return (m_reconnectExpect == HandshakeExpect::Boot)
                   ? QStringLiteral("等待设备进入升级模式")
                   : QStringLiteral("等待设备重新出现");
    case Phase::RequestUpdate:
        return QStringLiteral("请求升级");
    case Phase::Transferring:
        return QStringLiteral("传输固件");
    case Phase::Idle:
    case Phase::Done:
    case Phase::Failed:
    default:
        return QStringLiteral("通信");
    }
}

} // namespace dsto
