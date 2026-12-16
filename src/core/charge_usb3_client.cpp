#include "core/charge_usb3_client.h"

#include <QLibrary>
#include <QStringList>

/* CH375DLL 导出函数使用 stdcall（仅 32 位 Windows 有意义；x64 统一调用约定）。 */
#if defined(Q_OS_WIN) && (defined(_M_IX86) || defined(__i386__))
#  define DSTO_CH375_CALL __stdcall
#else
#  define DSTO_CH375_CALL
#endif

namespace dsto {
namespace {

using Ch375OpenFn = void *(DSTO_CH375_CALL *)(unsigned long);
using Ch375CloseFn = void (DSTO_CH375_CALL *)(unsigned long);
using Ch375TimeoutFn = unsigned long (DSTO_CH375_CALL *)(unsigned long, unsigned long,
                                                        unsigned long);
using Ch375EndpFn = unsigned long (DSTO_CH375_CALL *)(unsigned long, unsigned long, void *,
                                                      unsigned long *);

constexpr int kEp3 = 3;
constexpr int kReadSize = 1024;
constexpr int kWaveVersion = 1;
constexpr quint8 kWaveMagic0 = 0xA5;
constexpr quint8 kWaveMagic1 = 0x5A;
constexpr int kWaveHeaderLen = 14;
constexpr int kMaxBatchFrames = 64;
constexpr qint64 kBatchIntervalMs = 30;

} // namespace

ChargeUsb3Client::ChargeUsb3Client(int deviceIndex, QObject *parent)
    : QThread(parent)
    , m_index(deviceIndex)
{
}

ChargeUsb3Client::~ChargeUsb3Client()
{
    requestStop();
    if (isRunning()) {
        if (!wait(1500)) {
            terminate();
            wait(500);
        }
    }
}

void ChargeUsb3Client::requestStop()
{
    m_stop.store(true);
}

bool ChargeUsb3Client::sendCommand(const QByteArray &data)
{
    if (!isOpen() || data.isEmpty())
        return false;

    QMutexLocker locker(&m_cmdMutex);
    if (m_cmdQueue.size() >= 128)
        return false;
    m_cmdQueue.enqueue(data);
    return true;
}

void ChargeUsb3Client::resetParser()
{
    m_rxBuffer.clear();
    m_pendingTimestamps.clear();
    m_pendingSeqs.clear();
    m_pendingValues.clear();
    m_pendingGroup = 0;
    m_pendingChannels = 0;
    m_pendingPeriodMs = 0;
}

void ChargeUsb3Client::queueWaveFrame(quint8 group, quint8 channels, quint16 seq,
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

void ChargeUsb3Client::flushWaveBatch(bool force)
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

void ChargeUsb3Client::flushCommands()
{
    const auto writeFn = reinterpret_cast<Ch375EndpFn>(m_writeEndP);
    if (!writeFn)
        return;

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

        QByteArray buffer = cmd;
        unsigned long len = static_cast<unsigned long>(buffer.size());
        const unsigned long ok = writeFn(static_cast<unsigned long>(m_index),
                                         static_cast<unsigned long>(kEp3), buffer.data(), &len);
        if (ok == 0UL || len != static_cast<unsigned long>(cmd.size())) {
            emit errorOccurred(QStringLiteral("EP3 OUT 写入失败（%1/%2 字节）")
                                   .arg(qulonglong(len))
                                   .arg(int(cmd.size())));
        }
    }
}

void ChargeUsb3Client::consumeBytes(const char *data, int len)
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

void ChargeUsb3Client::run()
{
    resetParser();
    if (m_stop.load())
        return;

    QStringList candidates;
    if (sizeof(void *) == 8)
        candidates << QStringLiteral("CH375DLL64.DLL") << QStringLiteral("CH375DLL.DLL");
    else
        candidates << QStringLiteral("CH375DLL.DLL");

    QLibrary library;
    QString loadedName;
    bool loaded = false;
    for (const QString &name : candidates) {
        library.setFileName(name);
        if (library.load()) {
            loadedName = name;
            loaded = true;
            break;
        }
    }
    if (!loaded) {
        emit errorOccurred(QStringLiteral(
            "未找到 CH375DLL64.DLL / CH375DLL.DLL，请确认已安装 CH372/CH375 驱动"));
        return;
    }

    const auto openFn = reinterpret_cast<Ch375OpenFn>(library.resolve("CH375OpenDevice"));
    const auto closeFn = reinterpret_cast<Ch375CloseFn>(library.resolve("CH375CloseDevice"));
    const auto readFn = reinterpret_cast<Ch375EndpFn>(library.resolve("CH375ReadEndP"));
    const auto writeFn = reinterpret_cast<Ch375EndpFn>(library.resolve("CH375WriteEndP"));
    const auto timeoutFn =
        reinterpret_cast<Ch375TimeoutFn>(library.resolve("CH375SetTimeout"));
    if (!openFn || !closeFn || !readFn || !writeFn) {
        emit errorOccurred(QStringLiteral("CH375DLL 缺少所需的端点读写接口"));
        return;
    }

    void *handle = openFn(static_cast<unsigned long>(m_index));
    const void *invalidHandle = reinterpret_cast<void *>(~quintptr(0));
    if (!handle || handle == invalidHandle) {
        emit errorOccurred(QStringLiteral("CH375OpenDevice(%1) 失败：设备未枚举或驱动未就绪")
                               .arg(m_index));
        return;
    }
    m_handle = handle;

    if (timeoutFn)
        timeoutFn(static_cast<unsigned long>(m_index), 1000UL, 20UL);
    m_writeEndP = reinterpret_cast<quintptr>(writeFn);
    m_open.store(true);
    m_batchTimer.start();
    emit deviceOpened(loadedName);

    QByteArray readBuf(kReadSize, '\0');
    while (!m_stop.load()) {
        flushCommands();

        unsigned long len = static_cast<unsigned long>(readBuf.size());
        const unsigned long ok = readFn(static_cast<unsigned long>(m_index),
                                        static_cast<unsigned long>(kEp3), readBuf.data(), &len);
        if (ok != 0UL && len > 0UL && len <= static_cast<unsigned long>(readBuf.size())) {
            consumeBytes(readBuf.constData(), int(len));
        } else {
            msleep(4);
        }
        flushWaveBatch(false);
    }

    flushWaveBatch(true);
    flushCommands(); // 退出前把排队的 wave off 发出去
    if (closeFn)
        closeFn(static_cast<unsigned long>(m_index));
    m_open.store(false);
    m_writeEndP = 0;
    m_handle = nullptr;
}

} // namespace dsto
