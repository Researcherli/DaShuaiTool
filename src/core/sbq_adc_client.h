#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QMutex>
#include <QQueue>
#include <QSemaphore>
#include <QString>
#include <QThread>
#include <QVector>
#include <QtGlobal>

#include <atomic>

namespace dsto {

/// CH32H417 双 ADC 电压采集客户端：通过 CH375DLL 走 CH372/CH375 USB3 EP3。
///
/// 下行命令走 EP3 OUT，上行每次接收 1020 字节原始波形短包并写入 .bin。
class SbqAdcClient : public QThread
{
    Q_OBJECT

public:
    explicit SbqAdcClient(QObject *parent = nullptr);
    ~SbqAdcClient() override;

    void openDeviceAsync();
    void closeDeviceAsync();
    bool closeDeviceSync(int timeoutMs = 1500);
    void startCaptureAsync(int durationS, int sampleRateHz, const QString &saveDir);
    void stopCaptureAsync();

    bool isOpen() const { return m_open.load(); }
    bool isCapturing() const { return m_capturing.load(); }

    void requestStop();
    QString lastSaveDir() const;

signals:
    void opened(const QString &devicePath, const QString &linkHint);
    void closed();
    void captureStarted(const QString &filePath, int sampleRateHz, int durationS);
    void liveSamplesBatch(const QVector<quint16> &interleavedRaw, double sampleRateHz);
    void captureProgress(qint64 pairsReceived, qint64 targetPairs, double mbPerSecond,
                         int droppedBlocks, quint64 missingPairsFromGap);
    void captureCompleted(const QString &filePath, qint64 receivedPairs, qint64 targetPairs,
                          int droppedBlocks, quint64 missingPairsFromGap, const QString &message);
    void errorOccurred(const QString &message);
    void logMessage(const QString &message);

protected:
    void run() override;

private:
    enum class CmdType { Open, Close, Start, Stop };

    struct Command
    {
        CmdType type;
        int durationS = 10;
        int sampleRateHz = 3000000;
        QString saveDir;
    };

    bool openInThread();
    void closeInThread(const QString &reason);
    bool sendCommand(quint16 command, quint16 durationS, quint16 rateKHz);
    bool startCaptureInThread(const Command &cmd);
    void stopCaptureInThread(bool requestDeviceStop);
    void drainInputPipe();

    bool readPacketOnce(char *buf, int len, int &readBytes);
    void parseIncomingBytes();
    void finishCaptureInThread(bool normalEnd, const QString &message);
    void writeJsonSidecar(const QString &binPath, bool completed);

    void *m_library = nullptr;
    void *m_handle = nullptr;
    quintptr m_closeEndP = 0;
    quintptr m_readEndP = 0;
    quintptr m_writeEndP = 0;
    quintptr m_timeoutEndP = 0;

    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_open{false};
    std::atomic<bool> m_capturing{false};

    mutable QMutex m_cmdMutex;
    QQueue<Command> m_commands;
    QSemaphore m_closeAck;
    mutable QMutex m_dirMutex;
    QString m_lastSaveDir;

    // 以下状态仅在 run() 线程内部访问
    QByteArray m_rxBuf;
    QFile m_dataFile;
    QString m_currentFilePath;
    int m_sampleRateHz = 3000000;
    int m_durationS = 10;
    quint32 m_expectedSeq = 0;
    bool m_haveExpectedSeq = false;
    quint64 m_expectedPairStart = 0;
    bool m_haveExpectedPairStart = false;
    qint64 m_receivedPairs = 0;
    qint64 m_targetPairs = 0;
    int m_droppedBlocks = 0;
    quint64 m_missingPairsFromGap = 0;
    quint32 m_flagDroppedSeen = 0;
    QElapsedTimer m_captureTimer;
    QElapsedTimer m_stopTimer;
    bool m_stopPending = false;
    QElapsedTimer m_batchTimer;
    QElapsedTimer m_progressTimer;
    QVector<quint16> m_liveBatch;

    bool m_devOpened = false;
};

} // namespace dsto
