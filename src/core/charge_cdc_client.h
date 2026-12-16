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

class QSerialPort;

namespace dsto {

/// CDC 虚拟串口充电协议客户端：独立线程收发标准 COM 口字节流并解析波形帧。
///
/// 与 USB3 客户端完全解耦：下行命令按行写入串口，上行同时包含文本日志与
/// 0xA5 0x5A 开头的二进制波形帧，两类数据在同一字节流中按 magic 分流。
class ChargeCdcClient : public QThread
{
    Q_OBJECT

public:
    explicit ChargeCdcClient(const QString &portName, QObject *parent = nullptr);
    ~ChargeCdcClient() override;

    QString portName() const { return m_portName; }
    void requestStop();
    bool isOpen() const { return m_open.load(); }
    bool sendCommand(const QByteArray &data);

signals:
    void deviceOpened(const QString &portName);
    void logText(const QString &text);
    /// 波形帧按约 30ms 聚合成批：values 为按帧交错排列的 mV 值（帧数 = seqs.size()）
    void waveBatch(quint8 group, quint8 channels, quint16 periodMs,
                   const QVector<quint32> &timestampsMs, const QVector<quint16> &seqs,
                   const QVector<quint16> &values);
    void errorOccurred(const QString &message);

protected:
    void run() override;

private:
    bool flushCommands();
    void consumeBytes(const char *data, int len);
    void resetParser();
    void queueWaveFrame(quint8 group, quint8 channels, quint16 seq, quint16 periodMs,
                        quint32 timestampMs, const quint16 *mvValues);
    void flushWaveBatch(bool force);

    QString m_portName;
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

    QSerialPort *m_port = nullptr;
};

} // namespace dsto
