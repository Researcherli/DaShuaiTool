#include "core/charge_cdc_client.h"

#include <QEventLoop>
#include <QMutexLocker>
#include <QSerialPort>
#include <QTimer>

namespace dsto {
namespace {

constexpr int kWaveVersion = 1;
constexpr quint8 kWaveMagic0 = 0xA5;
constexpr quint8 kWaveMagic1 = 0x5A;
constexpr int kWaveHeaderLen = 14;
constexpr int kMaxBatchFrames = 64;
constexpr qint64 kBatchIntervalMs = 30;

} // namespace

ChargeCdcClient::ChargeCdcClient(const QString &portName, QObject *parent)
    : QThread(parent)
    , m_portName(portName)
{
}

ChargeCdcClient::~ChargeCdcClient()
{
    requestStop();
    if (isRunning()) {
        if (!wait(1500)) {
            terminate();
            wait(500);
        }
    }
}

void ChargeCdcClient::requestStop()
{
    m_stop.store(true);
}

bool ChargeCdcClient::sendCommand(const QByteArray &data)
{
    if (!isOpen() || data.isEmpty())
        return false;

    QMutexLocker locker(&m_cmdMutex);
    if (m_cmdQueue.size() >= 128)
        return false;
    m_cmdQueue.enqueue(data);
    return true;
}

void ChargeCdcClient::resetParser()
{
    m_rxBuffer.clear();
    m_pendingTimestamps.clear();
    m_pendingSeqs.clear();
    m_pendingValues.clear();
    m_pendingGroup = 0;
    m_pendingChannels = 0;
    m_pendingPeriodMs = 0;
}

void ChargeCdcClient::queueWaveFrame(quint8 group, quint8 channels, quint16 seq,
                                     quint16 periodMs, quint32 timestampMs,
                                     const quint16 *mvValues)
{
    if (!m_pendingSeqs.isEmpty()
        && (group != m_pendingGroup || channels != m_pendingChannels
            || periodMs != m_pendingPeriodMs)) {
        flushWaveBatch(true);
    }
    if (m_pendingSeqs.isEmpty()) {
        m_pendingGroup = group;
        m_pendingChannels = channels;
        m_pendingPeriodMs = periodMs;
        m_pendingTimestamps.reserve(kMaxBatchFrames);
        m_pendingSeqs.reserve(kMaxBatchFrames);
        m_pendingValues.reserve(kMaxBatchFrames * channels);
    }
    m_pendingTimestamps.append(timestampMs);
    m_pendingSeqs.append(seq);
    for (int i = 0; i < channels; ++i)
        m_pendingValues.append(mvValues[i]);
}

void ChargeCdcClient::flushWaveBatch(bool force)
{
    if (m_pendingSeqs.isEmpty())
        return;
    if (!force && m_batchTimer.isValid() && m_batchTimer.elapsed() < kBatchIntervalMs
        && m_pendingSeqs.size() < kMaxBatchFrames) {
        return;
    }

    emit waveBatch(m_pendingGroup, m_pendingChannels, m_pendingPeriodMs, m_pendingTimestamps,
                   m_pendingSeqs, m_pendingValues);
    m_pendingTimestamps.clear();
    m_pendingSeqs.clear();
    m_pendingValues.clear();
    m_pendingGroup = 0;
    m_pendingChannels = 0;
    m_pendingPeriodMs = 0;
    m_batchTimer.restart();
}

bool ChargeCdcClient::flushCommands()
{
    if (!m_port || !m_port->isOpen())
        return false;

    for (;;) {
        QByteArray cmd;
        {
            QMutexLocker locker(&m_cmdMutex);
            if (m_cmdQueue.isEmpty())
                break;
            cmd = m_cmdQueue.dequeue();
        }
        if (cmd.isEmpty())
            continue;

        const qint64 accepted = m_port->write(cmd);
        if (accepted != cmd.size()) {
            emit errorOccurred(QStringLiteral("CDC 串口写入失败：%1").arg(m_port->errorString()));
            return false;
        }
    }
    return true;
}

void ChargeCdcClient::consumeBytes(const char *data, int len)
{
    if (len <= 0)
        return;

    m_rxBuffer.append(data, len);

    int pos = 0;
    while (pos < m_rxBuffer.size()) {
        const int magic = m_rxBuffer.indexOf(char(kWaveMagic0), pos);
        if (magic < 0) {
            emit logText(QString::fromUtf8(m_rxBuffer.constData() + pos, m_rxBuffer.size() - pos));
            pos = m_rxBuffer.size();
            break;
        }
        if (magic > pos) {
            emit logText(QString::fromUtf8(m_rxBuffer.constData() + pos, magic - pos));
            pos = magic;
        }
        if (m_rxBuffer.size() - pos < kWaveHeaderLen)
            break;

        const auto *p = reinterpret_cast<const quint8 *>(m_rxBuffer.constData() + pos);
        const bool valid = p[1] == kWaveMagic1 && p[2] == kWaveVersion
                           && p[3] >= 1 && p[3] <= 3
                           && p[4] >= 1 && p[4] <= 2
                           && p[5] == 0
                           && ((p[3] == 1 && p[4] == 1) || (p[3] != 1 && p[4] == 2));
        if (!valid) {
            ++pos;
            continue;
        }

        const int channels = int(p[4]);
        const int frameLen = kWaveHeaderLen + channels * 2;
        if (m_rxBuffer.size() - pos < frameLen)
            break;

        const quint16 seq = quint16(p[6]) | (quint16(p[7]) << 8);
        const quint16 periodMs = quint16(p[8]) | (quint16(p[9]) << 8);
        const quint32 timestampMs = quint32(p[10]) | (quint32(p[11]) << 8)
                                    | (quint32(p[12]) << 16) | (quint32(p[13]) << 24);

        quint16 mvValues[2] = {0, 0};
        const auto *frame = reinterpret_cast<const quint8 *>(m_rxBuffer.constData() + pos);
        for (int i = 0; i < channels; ++i) {
            const int off = kWaveHeaderLen + i * 2;
            mvValues[i] = quint16(frame[off]) | (quint16(frame[off + 1]) << 8);
        }

        queueWaveFrame(p[3], p[4], seq, periodMs, timestampMs, mvValues);
        pos += frameLen;
    }

    if (pos > 0)
        m_rxBuffer.remove(0, pos);
    if (m_rxBuffer.size() > 8192)
        resetParser();
}

void ChargeCdcClient::run()
{
    resetParser();
    if (m_stop.load())
        return;

    QSerialPort port;
    port.setPortName(m_portName);
    if (!port.setBaudRate(115200) || !port.setDataBits(QSerialPort::Data8)
        || !port.setStopBits(QSerialPort::OneStop) || !port.setParity(QSerialPort::NoParity)
        || !port.setFlowControl(QSerialPort::NoFlowControl)) {
        emit errorOccurred(QStringLiteral("CDC 串口参数设置失败：%1").arg(port.errorString()));
        return;
    }
    if (!port.open(QIODevice::ReadWrite)) {
        emit errorOccurred(QStringLiteral("打开 %1 失败：%2")
                               .arg(m_portName, port.errorString()));
        return;
    }
    port.setDataTerminalReady(true);
    port.setRequestToSend(true);

    m_port = &port;
    m_open.store(true);
    m_batchTimer.start();
    emit deviceOpened(m_portName);

    QEventLoop loop;
    bool fatalError = false;

    QObject::connect(&port, &QSerialPort::readyRead, &port, [this, &port]() {
        const QByteArray data = port.readAll();
        if (!data.isEmpty())
            consumeBytes(data.constData(), data.size());
    });
    QObject::connect(&port, &QSerialPort::errorOccurred, &port,
                     [&](QSerialPort::SerialPortError error) {
                         if (error == QSerialPort::NoError || fatalError)
                             return;
                         if (error == QSerialPort::ResourceError
                             || error == QSerialPort::DeviceNotFoundError
                             || error == QSerialPort::PermissionError
                             || error == QSerialPort::WriteError
                             || error == QSerialPort::ReadError) {
                             emit errorOccurred(
                                 QStringLiteral("CDC 串口连接中断：%1").arg(port.errorString()));
                             fatalError = true;
                             loop.quit();
                         }
                     });

    QTimer pollTimer;
    pollTimer.setInterval(2);
    QObject::connect(&pollTimer, &QTimer::timeout, &port, [&]() {
        if (m_stop.load()) {
            loop.quit();
            return;
        }
        if (!flushCommands()) {
            fatalError = true;
            loop.quit();
            return;
        }
        flushWaveBatch(false);
    });

    pollTimer.start();
    loop.exec();
    pollTimer.stop();
    QObject::disconnect(&port, nullptr, nullptr, nullptr);

    flushWaveBatch(true);
    if (!fatalError) {
        flushCommands(); // 退出前把排队的 wave off 发出去
        if (port.isOpen() && port.bytesToWrite() > 0)
            port.waitForBytesWritten(200);
    }
    if (port.isOpen())
        port.close();
    m_port = nullptr;
    m_open.store(false);
}

} // namespace dsto
