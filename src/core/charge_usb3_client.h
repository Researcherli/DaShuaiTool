#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QMutex>
#include <QQueue>
#include <QString>
#include <QThread>
#include <QVector>
#include <QtGlobal>

#include <atomic>

namespace dsto {

/// USB3 EP3 充电协议设备客户端：在独立线程加载 CH375DLL，收发 EP3 数据并解析波形帧。
///
/// 下行命令走 EP3 OUT（文本行，\n 结尾），上行同时包含 V3F 文本日志与二进制波形帧。
/// 波形帧以 0xA5 0x5A 开头，日志为 ASCII，因此可在同一字节流中按 magic 分流。
class ChargeUsb3Client : public QThread
{
    Q_OBJECT

public:
    explicit ChargeUsb3Client(int deviceIndex, QObject *parent = nullptr);
    ~ChargeUsb3Client() override;

    void requestStop();
    bool isOpen() const { return m_open.load(); }
    bool sendCommand(const QByteArray &data);

signals:
    void deviceOpened(const QString &libraryName);
    void logText(const QString &text);
    /// 波形帧按约 30ms 聚合成批：values 为按帧交错排列的 mV 值（帧数 = seqs.size()）
    void waveBatch(quint8 group, quint8 channels, quint16 periodMs,
                   const QVector<quint32> &timestampsMs, const QVector<quint16> &seqs,
                   const QVector<quint16> &values);
    void errorOccurred(const QString &message);

protected:
    void run() override;

private:
    void flushCommands();
    void consumeBytes(const char *data, int len);
    void resetParser();
    void queueWaveFrame(quint8 group, quint8 channels, quint16 seq, quint16 periodMs,
                        quint32 timestampMs, const quint16 *mvValues);
    void flushWaveBatch(bool force);

    int m_index = 0;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_open{false};

    QMutex m_cmdMutex;
    QQueue<QByteArray> m_cmdQueue;
    QByteArray m_rxBuffer;

    QVector<quint32> m_pendingTimestamps;
    QVector<quint16> m_pendingSeqs;
    QVector<quint16> m_pendingValues;
    quint8 m_pendingGroup = 0;
    quint8 m_pendingChannels = 0;
    quint16 m_pendingPeriodMs = 0;
    QElapsedTimer m_batchTimer;

    quintptr m_writeEndP = 0;
    void *m_handle = nullptr;
};

} // namespace dsto
