#pragma once

#include <QColor>
#include <QString>
#include <QVector>
#include <QtGlobal>

namespace dsto {

struct LogicTransition
{
    qint64 timeNs = 0;
    quint8 state = 0;
};

struct LogicMeasurement
{
    quint8 state = 0;
    bool hasPulseWidth = false;
    qint64 pulseWidthNs = 0;
    qint64 segmentStartNs = 0;
    qint64 segmentEndNs = 0;
    bool hasPeriod = false;
    qint64 periodNs = 0;
    bool hasDutyCycle = false;
    double dutyCyclePercent = 0.0;
};

struct LogicChannel
{
    QString name;
    QColor color;
    QVector<LogicTransition> transitions;
    qint64 edgeCount = 0;
};

class LogicWaveformData
{
public:
    struct LoadIssue
    {
        qint64 line = 0;
        QString message;
    };

    struct LoadResult
    {
        bool ok = false;
        QString error;
        QString encoding;
        int issueCount = 0;
        QVector<LoadIssue> warnings;
    };

    void clear();
    LoadResult loadFile(const QString &filePath, int maxWarnings = 200);

    static bool parseTimestampNs(const QString &text, qint64 *timeNs);
    static QString formatSecondsNumber(qint64 nanoseconds);
    static QString formatTime(qint64 nanoseconds);
    static QString formatSignedDuration(qint64 nanoseconds);
    static QString formatDurationCompact(qint64 nanoseconds);
    static QString formatFrequency(qint64 deltaNs);

    bool isEmpty() const { return m_channels.isEmpty(); }
    const QString &filePath() const { return m_filePath; }
    const QString &encoding() const { return m_encoding; }
    qint64 startNs() const { return m_startNs; }
    qint64 endNs() const { return m_endNs; }
    qint64 durationNs() const { return m_endNs - m_startNs; }
    int recordCount() const { return m_recordCount; }
    int channelCount() const { return m_channels.size(); }
    const QVector<LogicChannel> &channels() const { return m_channels; }

    quint8 stateAt(int channel, qint64 timeNs) const;
    LogicMeasurement measureAt(int channel, qint64 timeNs) const;

private:
    QString m_filePath;
    QString m_encoding;
    qint64 m_startNs = 0;
    qint64 m_endNs = 0;
    int m_recordCount = 0;
    QVector<LogicChannel> m_channels;
};

} // namespace dsto
