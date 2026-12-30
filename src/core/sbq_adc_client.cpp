#include "core/sbq_adc_client.h"

#include "core/sbq_daq_protocol.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QStringList>
#include <QThread>

#include <cstring>

namespace dsto {
namespace {

/* CH375DLL 导出函数使用 stdcall（32 位需要；x64 统一调用约定）。 */
#if defined(Q_OS_WIN) && (defined(_M_IX86) || defined(__i386__))
#  define DSTO_CH375_CALL __stdcall
#else
#  define DSTO_CH375_CALL
#endif

using Ch375OpenFn = void *(DSTO_CH375_CALL *)(unsigned long);
using Ch375CloseFn = void (DSTO_CH375_CALL *)(unsigned long);
using Ch375TimeoutFn = unsigned long (DSTO_CH375_CALL *)(unsigned long, unsigned long,
                                                        unsigned long);
using Ch375EndpFn = unsigned long (DSTO_CH375_CALL *)(unsigned long, unsigned long, void *,
                                                      unsigned long *);

constexpr unsigned long kDeviceIndex = 0UL;
constexpr unsigned long kEpData = sbq::kEpData;
constexpr int kReadBufferBytes = 1024; // CH375DLL 端点缓冲按 1024 字节读取
constexpr int kPacketBytes = sbq::kBlockBytes;
constexpr int kMaxLiveBatchSamples = 1048576;

QString invalidHandleText()
{
    return QStringLiteral("CH375OpenDevice(%1) 失败（设备未枚举或 CH372/CH375 驱动未就绪）")
        .arg(kDeviceIndex);
}

} // namespace

SbqAdcClient::SbqAdcClient(QObject *parent)
    : QThread(parent)
{
}

SbqAdcClient::~SbqAdcClient()
{
    requestStop();
    {
        QMutexLocker locker(&m_cmdMutex);
        m_commands.enqueue(Command{CmdType::Close, 0, 0, QString()});
    }
    if (!wait(2500)) {
        requestInterruption();
        wait(500);
    }
}

QString SbqAdcClient::lastSaveDir() const
{
    QMutexLocker locker(&m_dirMutex);
    return m_lastSaveDir;
}

void SbqAdcClient::requestStop()
{
    m_stop.store(true);
}

void SbqAdcClient::openDeviceAsync()
{
    {
        QMutexLocker locker(&m_cmdMutex);
        for (const Command &c : m_commands) {
            if (c.type == CmdType::Open)
                return;
        }
        m_commands.enqueue(Command{CmdType::Open, 0, 0, QString()});
    }
    if (!isRunning())
        start();
}

void SbqAdcClient::closeDeviceAsync()
{
    QMutexLocker locker(&m_cmdMutex);
    m_commands.enqueue(Command{CmdType::Close, 0, 0, QString()});
}

bool SbqAdcClient::closeDeviceSync(int timeoutMs)
{
    if (!isRunning()) {
        if (m_devOpened)
            closeInThread(QStringLiteral("同步断开"));
        return true;
    }
    while (m_closeAck.tryAcquire(1, 0)) {
    }
    {
        QMutexLocker locker(&m_cmdMutex);
        m_commands.enqueue(Command{CmdType::Close, 0, 0, QString()});
    }
    return m_closeAck.tryAcquire(1, timeoutMs);
}

void SbqAdcClient::startCaptureAsync(int durationS, int sampleRateHz, const QString &saveDir)
{
    Command cmd;
    cmd.type = CmdType::Start;
    cmd.durationS = durationS;
    cmd.sampleRateHz = sampleRateHz;
    cmd.saveDir = saveDir;
    {
        QMutexLocker locker(&m_cmdMutex);
        m_commands.enqueue(cmd);
    }
    {
        QMutexLocker locker(&m_dirMutex);
        m_lastSaveDir = saveDir;
    }
    if (!isRunning())
        start();
}

void SbqAdcClient::stopCaptureAsync()
{
    QMutexLocker locker(&m_cmdMutex);
    m_commands.enqueue(Command{CmdType::Stop, 0, 0, QString()});
}

bool SbqAdcClient::openInThread()
{
    if (m_devOpened)
        return true;

    QStringList candidates;
    if (sizeof(void *) == 8)
        candidates << QStringLiteral("CH375DLL64.DLL") << QStringLiteral("CH375DLL.DLL");
    else
        candidates << QStringLiteral("CH375DLL.DLL");

    QLibrary *library = new QLibrary;
    QString loadedName;
    bool loaded = false;
    for (const QString &name : candidates) {
        library->setFileName(name);
        if (library->load()) {
            loadedName = name;
            loaded = true;
            break;
        }
    }
    if (!loaded) {
        delete library;
        emit errorOccurred(QStringLiteral(
            "未找到 CH375DLL64.DLL / CH375DLL.DLL，请确认已安装 CH372/CH375 驱动"));
        return false;
    }

    const auto openFn = reinterpret_cast<Ch375OpenFn>(library->resolve("CH375OpenDevice"));
    const auto closeFn = reinterpret_cast<Ch375CloseFn>(library->resolve("CH375CloseDevice"));
    const auto readFn = reinterpret_cast<Ch375EndpFn>(library->resolve("CH375ReadEndP"));
    const auto writeFn = reinterpret_cast<Ch375EndpFn>(library->resolve("CH375WriteEndP"));
    const auto timeoutFn =
        reinterpret_cast<Ch375TimeoutFn>(library->resolve("CH375SetTimeout"));
    if (!openFn || !closeFn || !readFn || !writeFn) {
        delete library;
        emit errorOccurred(QStringLiteral("CH375DLL 缺少所需的端点读写接口"));
        return false;
    }

    void *handle = openFn(kDeviceIndex);
    const void *invalidHandle = reinterpret_cast<void *>(~quintptr(0));
    if (!handle || handle == invalidHandle) {
        delete library;
        emit errorOccurred(invalidHandleText());
        return false;
    }

    if (timeoutFn)
        timeoutFn(kDeviceIndex, 1000UL, 20UL);

    m_library = library;
    m_handle = handle;
    m_closeEndP = reinterpret_cast<quintptr>(closeFn);
    m_readEndP = reinterpret_cast<quintptr>(readFn);
    m_writeEndP = reinterpret_cast<quintptr>(writeFn);
    m_timeoutEndP = reinterpret_cast<quintptr>(timeoutFn);

    m_devOpened = true;
    m_open.store(true);
    emit opened(QStringLiteral("CH375DLL 设备 #%1").arg(kDeviceIndex),
                QStringLiteral("USB3 CH372/CH375"));
    emit logMessage(QStringLiteral("[USB] 已打开 %1（%2）")
                        .arg(loadedName)
                        .arg(QStringLiteral("CH372/CH375 设备 #%1").arg(kDeviceIndex)));
    return true;
}

void SbqAdcClient::closeInThread(const QString &reason)
{
    if (m_capturing.load())
        stopCaptureInThread(true);

    if (m_handle && m_closeEndP) {
        const auto closeFn = reinterpret_cast<Ch375CloseFn>(m_closeEndP);
        closeFn(kDeviceIndex);
    }
    if (m_library) {
        delete static_cast<QLibrary *>(m_library);
        m_library = nullptr;
    }

    const bool had = m_devOpened;
    m_handle = nullptr;
    m_closeEndP = 0;
    m_readEndP = 0;
    m_writeEndP = 0;
    m_timeoutEndP = 0;
    m_devOpened = false;
    m_open.store(false);
    m_rxBuf.clear();
    if (had) {
        if (!reason.isEmpty())
            emit logMessage(QStringLiteral("[USB] 已断开：%1").arg(reason));
        emit closed();
    }
}

bool SbqAdcClient::sendCommand(quint16 command, quint16 durationS, quint16 rateKHz)
{
    if (!m_devOpened || !m_writeEndP)
        return false;

    sbq::CommandPacket pkt{};
    pkt.magic = sbq::kCommandMagic;
    pkt.command = command;
    pkt.rateKHz = rateKHz;
    pkt.durationS = durationS;
    pkt.reserved = 0;
    pkt.token = static_cast<quint32>(QDateTime::currentMSecsSinceEpoch() & 0xFFFFFFFFLL);

    unsigned long len = static_cast<unsigned long>(sizeof(pkt));
    const auto writeFn = reinterpret_cast<Ch375EndpFn>(m_writeEndP);
    const unsigned long ok = writeFn(kDeviceIndex, kEpData, &pkt, &len);
    return ok != 0UL && len == static_cast<unsigned long>(sizeof(pkt));
}

void SbqAdcClient::drainInputPipe()
{
    if (!m_devOpened || !m_readEndP)
        return;

    QByteArray junk(kReadBufferBytes, Qt::Uninitialized);
    const auto readFn = reinterpret_cast<Ch375EndpFn>(m_readEndP);
    for (int i = 0; i < 256; ++i) {
        unsigned long len = static_cast<unsigned long>(junk.size());
        const unsigned long ok = readFn(kDeviceIndex, kEpData, junk.data(), &len);
        if (ok == 0UL || len == 0UL)
            break;
    }
}

bool SbqAdcClient::startCaptureInThread(const Command &cmd)
{
    if (!m_devOpened && !openInThread())
        return false;
    if (m_capturing.load()) {
        emit errorOccurred(QStringLiteral("上一次采集尚未结束，请先点击“提前停止”。"));
        return false;
    }

    int durationS = cmd.durationS;
    if (durationS < 1 || durationS > 60)
        durationS = 10;
    int sampleRateHz = cmd.sampleRateHz;
    if (sampleRateHz < 1000 || sampleRateHz > 3000000)
        sampleRateHz = 3000000;
    const int rateKHz = qBound(1, (sampleRateHz + 500) / 1000, 3000);
    const int requestedRateHz = rateKHz * 1000;

    (void)sendCommand(sbq::kCmdStop, 0, 0);
    drainInputPipe();
    m_rxBuf.clear();

    const QString dirPath = cmd.saveDir.isEmpty()
                                ? (QCoreApplication::applicationDirPath() + QStringLiteral("/sbq_captures"))
                                : cmd.saveDir;
    QDir dir(dirPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        emit errorOccurred(QStringLiteral("无法创建保存目录：%1").arg(dirPath));
        return false;
    }

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    m_currentFilePath = dir.filePath(QStringLiteral("sbq_daq_%1_%2ksps.bin").arg(stamp).arg(rateKHz));
    m_dataFile.setFileName(m_currentFilePath);
    if (!m_dataFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit errorOccurred(QStringLiteral("无法写入数据文件：%1").arg(m_currentFilePath));
        m_currentFilePath.clear();
        return false;
    }

    m_sampleRateHz = requestedRateHz;
    m_durationS = durationS;
    m_targetPairs = static_cast<qint64>(requestedRateHz) * durationS;
    m_receivedPairs = 0;
    m_expectedSeq = 0;
    m_haveExpectedSeq = false;
    m_expectedPairStart = 0;
    m_haveExpectedPairStart = false;
    m_droppedBlocks = 0;
    m_missingPairsFromGap = 0;
    m_flagDroppedSeen = 0;
    m_rxBuf.clear();
    m_rxBuf.reserve(4096);
    m_stopPending = false;
    m_liveBatch.clear();
    m_liveBatch.reserve(262144);

    if (!sendCommand(sbq::kCmdStart, static_cast<quint16>(durationS),
                     static_cast<quint16>(rateKHz))) {
        m_dataFile.close();
        QFile::remove(m_currentFilePath);
        m_currentFilePath.clear();
        emit errorOccurred(QStringLiteral("EP3 OUT 下发开始命令失败（设备忙或 USB 已断开）"));
        return false;
    }

    m_captureTimer.start();
    m_batchTimer.start();
    m_progressTimer.start();
    m_capturing.store(true);

    emit captureStarted(m_currentFilePath, m_sampleRateHz, m_durationS);
    emit logMessage(QStringLiteral("[采集] 开始采集：%1 SPS，%2 s，保存到 %3")
                        .arg(m_sampleRateHz)
                        .arg(m_durationS)
                        .arg(m_currentFilePath));
    return true;
}

void SbqAdcClient::stopCaptureInThread(bool requestDeviceStop)
{
    if (!m_capturing.load() && !m_dataFile.isOpen())
        return;
    if (requestDeviceStop && m_devOpened)
        (void)sendCommand(sbq::kCmdStop, 0, 0);
    if (m_dataFile.isOpen())
        finishCaptureInThread(false, QStringLiteral("已提前结束采集并保存已接收数据"));
}

void SbqAdcClient::finishCaptureInThread(bool normalEnd, const QString &message)
{
    if (!m_liveBatch.isEmpty()) {
        emit liveSamplesBatch(m_liveBatch, static_cast<double>(m_sampleRateHz));
        m_liveBatch.clear();
    }
    if (m_dataFile.isOpen()) {
        m_dataFile.flush();
        m_dataFile.close();
    }
    m_capturing.store(false);
    m_stopPending = false;
    m_rxBuf.clear();

    writeJsonSidecar(m_currentFilePath, normalEnd);
    const QString saved = m_currentFilePath;
    const qint64 gotPairs = m_receivedPairs;
    const qint64 targetPairs = m_targetPairs;
    const int droppedBlocks = m_droppedBlocks;
    const quint64 missingGap = m_missingPairsFromGap;

    emit captureCompleted(saved, gotPairs, targetPairs, droppedBlocks, missingGap, message);
}

void SbqAdcClient::writeJsonSidecar(const QString &binPath, bool completed)
{
    if (binPath.isEmpty())
        return;
    QString jsonPath = binPath;
    if (jsonPath.endsWith(QStringLiteral(".bin"), Qt::CaseInsensitive))
        jsonPath.chop(4);
    jsonPath += QStringLiteral(".json");

    QJsonObject obj;
    obj.insert(QStringLiteral("format"), QStringLiteral("uint16_le_interleaved"));
    obj.insert(QStringLiteral("channel_0"), QStringLiteral("PC4 (ADC1_CH14)"));
    obj.insert(QStringLiteral("channel_1"), QStringLiteral("PC5 (ADC2_CH15)"));
    obj.insert(QStringLiteral("vref_mv"), 3300);
    obj.insert(QStringLiteral("sample_rate_hz"), static_cast<double>(m_sampleRateHz));
    obj.insert(QStringLiteral("planned_duration_s"), m_durationS);
    obj.insert(QStringLiteral("total_pairs"), static_cast<double>(m_receivedPairs));
    obj.insert(QStringLiteral("target_pairs"), static_cast<double>(m_targetPairs));
    obj.insert(QStringLiteral("completed_flag_end"), completed);
    obj.insert(QStringLiteral("dropped_blocks"), m_droppedBlocks);
    obj.insert(QStringLiteral("dropped_pairs_from_gap"), static_cast<double>(m_missingPairsFromGap));

    QFile f(jsonPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        f.close();
    }
}

bool SbqAdcClient::readPacketOnce(char *buf, int len, int &readBytes)
{
    readBytes = 0;
    if (!m_devOpened || !m_readEndP || !buf || len <= 0)
        return false;

    unsigned long got = static_cast<unsigned long>(len);
    const auto readFn = reinterpret_cast<Ch375EndpFn>(m_readEndP);
    const unsigned long ok = readFn(kDeviceIndex, kEpData, buf, &got);
    if (ok != 0UL && got > 0UL && got <= static_cast<unsigned long>(len))
        readBytes = static_cast<int>(got);
    return true;
}

void SbqAdcClient::parseIncomingBytes()
{
    while (m_rxBuf.size() >= sbq::kBlockBytes) {
        const char *base = m_rxBuf.constData();
        sbq::BlockHeader hdr{};
        std::memcpy(&hdr, base, sizeof(hdr));

        const bool headerOk = hdr.magic == sbq::kBlockMagic
                              && hdr.validPairs <= static_cast<quint32>(sbq::kBlockPairs)
                              && hdr.sampleRateHz >= 1000U
                              && hdr.sampleRateHz <= 10000000U;
        if (!headerOk) {
            int nextIdx = -1;
            const int searchLimit = m_rxBuf.size() - 4;
            for (int i = 1; i <= searchLimit; ++i) {
                quint32 m = 0;
                std::memcpy(&m, base + i, 4);
                if (m == sbq::kBlockMagic) {
                    nextIdx = i;
                    break;
                }
            }
            emit logMessage(QStringLiteral("[协议] 非帧头字节，重新对齐（跳过 %1 字节）")
                                .arg(nextIdx > 0 ? nextIdx : m_rxBuf.size()));
            ++m_droppedBlocks;
            if (nextIdx > 0)
                m_rxBuf.remove(0, nextIdx);
            else
                m_rxBuf.clear();
            continue;
        }

        const quint8 *payload = reinterpret_cast<const quint8 *>(base + sbq::kBlockHeaderBytes);
        if (sbq::payloadChecksum(payload, hdr.validPairs) != hdr.payloadSum32) {
            emit logMessage(QStringLiteral("[协议] 帧 %1 校验失败，丢弃").arg(hdr.blockSeq));
            ++m_droppedBlocks;
            m_rxBuf.remove(0, sbq::kBlockBytes);
            continue;
        }

        if (!m_haveExpectedSeq) {
            m_sampleRateHz = static_cast<int>(hdr.sampleRateHz);
            m_targetPairs = static_cast<qint64>(m_sampleRateHz) * m_durationS;
        }

        if (m_haveExpectedSeq && hdr.blockSeq != m_expectedSeq) {
            if (hdr.blockSeq > m_expectedSeq && (hdr.blockSeq - m_expectedSeq) < 1000000U)
                m_droppedBlocks += static_cast<int>(hdr.blockSeq - m_expectedSeq);
            emit logMessage(QStringLiteral("[协议] 帧序号跳变：期望 %1，收到 %2")
                                .arg(m_expectedSeq)
                                .arg(hdr.blockSeq));
        }
        m_expectedSeq = hdr.blockSeq + 1U;
        m_haveExpectedSeq = true;

        const quint64 pairStart = static_cast<quint64>(hdr.pairStartLo)
                                  | (static_cast<quint64>(hdr.pairStartHi) << 32);
        if (m_haveExpectedPairStart && pairStart > m_expectedPairStart)
            m_missingPairsFromGap += pairStart - m_expectedPairStart;
        m_expectedPairStart = pairStart + hdr.validPairs;
        m_haveExpectedPairStart = true;

        if (hdr.flags & sbq::kFlagDropped)
            m_flagDroppedSeen |= 1U;

        if (hdr.validPairs > 0U && m_dataFile.isOpen()) {
            const qint64 bytes = static_cast<qint64>(hdr.validPairs) * 4;
            m_dataFile.write(reinterpret_cast<const char *>(payload), bytes);

            if (m_liveBatch.size() < kMaxLiveBatchSamples) {
                const qsizetype oldSize = m_liveBatch.size();
                m_liveBatch.resize(oldSize + static_cast<qsizetype>(hdr.validPairs) * 2);
                std::memcpy(m_liveBatch.data() + oldSize, payload, static_cast<size_t>(bytes));
            }
        }

        m_receivedPairs += static_cast<qint64>(hdr.validPairs);
        const bool isEnd = (hdr.flags & sbq::kFlagEnd) != 0;

        if (m_batchTimer.elapsed() >= 30 || isEnd || m_liveBatch.size() >= 524288) {
            if (!m_liveBatch.isEmpty()) {
                emit liveSamplesBatch(m_liveBatch, static_cast<double>(m_sampleRateHz));
                m_liveBatch.clear();
            }
            m_batchTimer.restart();
        }

        if (m_progressTimer.elapsed() >= 80 || isEnd) {
            const double sec = qMax(0.001, m_captureTimer.elapsed() / 1000.0);
            const double mbps = (static_cast<double>(m_receivedPairs) * 4.0 / 1048576.0) / sec;
            emit captureProgress(m_receivedPairs, m_targetPairs, mbps, m_droppedBlocks,
                                 m_missingPairsFromGap);
            m_progressTimer.restart();
        }

        m_rxBuf.remove(0, sbq::kBlockBytes);

        if (isEnd) {
            QString msg;
            if (m_droppedBlocks > 0 || m_flagDroppedSeen || m_missingPairsFromGap > 0)
                msg = QStringLiteral("采集结束（收到 END 帧，但存在丢帧/跳点或覆盖丢点）");
            else
                msg = QStringLiteral("采集完整完成（未检测到丢帧、跳点或覆盖丢点）");
            finishCaptureInThread(true, msg);
            break;
        }
    }
}

void SbqAdcClient::run()
{
    m_stop.store(false);

    QByteArray readBuf(kReadBufferBytes, Qt::Uninitialized);
    bool warnedTimeoutCapture = false;

    while (!m_stop.load() && !isInterruptionRequested()) {
        QVector<Command> cmds;
        {
            QMutexLocker locker(&m_cmdMutex);
            while (!m_commands.isEmpty())
                cmds.push_back(m_commands.dequeue());
        }
        for (const Command &c : cmds) {
            switch (c.type) {
            case CmdType::Open:
                (void)openInThread();
                break;
            case CmdType::Close:
                closeInThread(QStringLiteral("用户主动断开"));
                m_closeAck.release();
                break;
            case CmdType::Start:
                warnedTimeoutCapture = false;
                (void)startCaptureInThread(c);
                break;
            case CmdType::Stop:
                if (m_capturing.load()) {
                    (void)sendCommand(sbq::kCmdStop, 0, 0);
                    m_stopPending = true;
                    m_stopTimer.start();
                    emit logMessage(QStringLiteral("[采集] 已发送提前停止请求，等待尾帧…"));
                }
                break;
            }
        }

        if (m_capturing.load() && m_devOpened) {
            int got = 0;
            const bool ok = readPacketOnce(readBuf.data(), readBuf.size(), got);
            if (!ok) {
                emit errorOccurred(QStringLiteral("CH375 EP3 读取接口不可用，采集中断"));
                finishCaptureInThread(false, QStringLiteral("USB 传输错误中断"));
                continue;
            }

            if (got > 0) {
                m_rxBuf.append(readBuf.constData(), got);
                parseIncomingBytes();
            } else {
                if (m_stopPending) {
                    if (m_stopTimer.elapsed() > 3000) {
                        finishCaptureInThread(false, QStringLiteral("提前停止后等待尾帧超时，已保存已接收数据"));
                        m_stopPending = false;
                        warnedTimeoutCapture = false;
                    }
                } else {
                    const qint64 elapsedMs = m_captureTimer.elapsed();
                    const qint64 limitMs = static_cast<qint64>(m_durationS) * 1000 + 3000;
                    if (elapsedMs > limitMs && !warnedTimeoutCapture) {
                        warnedTimeoutCapture = true;
                        emit logMessage(QStringLiteral("[警告] 未在预期时间内收到 END 帧，主动停止并保存已接收数据"));
                        (void)sendCommand(sbq::kCmdStop, 0, 0);
                        m_stopPending = true;
                        m_stopTimer.start();
                    }
                }
                QThread::msleep(1);
            }
        } else {
            m_rxBuf.clear();
            QThread::msleep(10);
        }
    }

    closeInThread(QString());
}

} // namespace dsto
