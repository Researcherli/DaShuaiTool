#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QTextCodec>
#include <QtTest>

#include <cmath>

#include "core/logic_waveform_data.h"

using namespace dsto;

namespace {

QString writeTemporaryFile(QTemporaryFile &file, const QByteArray &bytes)
{
    if (!file.open()) {
        return {};
    }
    if (file.write(bytes) != bytes.size()) {
        return {};
    }
    file.close();
    return file.fileName();
}

} // namespace

class LogicLogicWaveformDataTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesGb18030AndNanoseconds();
    void rejectsNonMonotonicTime();
    void measuresAutomaticTiming();
    void matchesProvidedSample();
};

void LogicLogicWaveformDataTest::parsesGb18030AndNanoseconds()
{
    const QString source = QStringLiteral(
        "Time[s], 通道 0, 通道 1\r\n"
        "0.000000000, 0, 0\r\n"
        "0.000000010, 1, 0\r\n"
        "0.000000020, 0, 1\r\n");

    QTextCodec *codec = QTextCodec::codecForName("GB18030");
    QVERIFY(codec);

    QTemporaryFile file(QDir::tempPath()
                        + QStringLiteral("/txt_logic_viewer_test_XXXXXX.txt"));
    const QString path = writeTemporaryFile(file, codec->fromUnicode(source));
    QVERIFY(!path.isEmpty());

    LogicWaveformData data;
    const LogicWaveformData::LoadResult result = data.loadFile(path);
    QVERIFY2(result.ok, qPrintable(result.error));
    QCOMPARE(result.encoding, QStringLiteral("GB18030"));
    QCOMPARE(result.issueCount, 0);
    QCOMPARE(data.channelCount(), 2);
    QCOMPARE(data.recordCount(), 3);
    QCOMPARE(data.channels().at(0).name, QStringLiteral("通道 0"));
    QCOMPARE(data.channels().at(1).name, QStringLiteral("通道 1"));
    QCOMPARE(data.startNs(), qint64(0));
    QCOMPARE(data.endNs(), qint64(20));
    QCOMPARE(data.channels().at(0).edgeCount, qint64(2));
    QCOMPARE(data.channels().at(1).edgeCount, qint64(1));
    QCOMPARE(data.stateAt(0, 9), quint8(0));
    QCOMPARE(data.stateAt(0, 10), quint8(1));
    QCOMPARE(data.stateAt(0, 19), quint8(1));
    QCOMPARE(data.stateAt(0, 20), quint8(0));
    QCOMPARE(data.stateAt(1, 20), quint8(1));

    qint64 parsed = 0;
    QVERIFY(LogicWaveformData::parseTimestampNs(QStringLiteral("4.39883395"), &parsed));
    QCOMPARE(parsed, qint64(4398833950LL));
    QVERIFY(!LogicWaveformData::parseTimestampNs(QStringLiteral("1.0000000001"), &parsed));
    QCOMPARE(LogicWaveformData::formatSecondsNumber(4398833950LL),
             QStringLiteral("4.398833950"));
    QCOMPARE(LogicWaveformData::formatTime(20), QStringLiteral("0.000000020 s"));
    QCOMPARE(LogicWaveformData::formatFrequency(10), QStringLiteral("100.000 MHz"));
    QCOMPARE(LogicWaveformData::formatDurationCompact(1501865), QStringLiteral("1.502 ms"));
    QCOMPARE(LogicWaveformData::formatDurationCompact(2003275), QStringLiteral("2.003 ms"));
    QCOMPARE(LogicWaveformData::formatDurationCompact(123456), QStringLiteral("123.456 µs"));
    QCOMPARE(LogicWaveformData::formatDurationCompact(0), QStringLiteral("0.000 ns"));
}

void LogicLogicWaveformDataTest::rejectsNonMonotonicTime()
{
    const QByteArray content =
        "Time[s], CH0\n"
        "0.000000000, 0\n"
        "0.000000020, 1\n"
        "0.000000010, 0\n";

    QTemporaryFile file(QDir::tempPath()
                        + QStringLiteral("/txt_logic_viewer_order_XXXXXX.txt"));
    const QString path = writeTemporaryFile(file, content);
    QVERIFY(!path.isEmpty());

    LogicWaveformData data;
    const LogicWaveformData::LoadResult result = data.loadFile(path);
    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("单调")));
    QVERIFY(data.isEmpty());
}

void LogicLogicWaveformDataTest::measuresAutomaticTiming()
{
    const QByteArray content =
        "Time[s], CH0\n"
        "0.000000000, 0\n"
        "0.000000010, 1\n"
        "0.000000020, 0\n"
        "0.000000050, 1\n"
        "0.000000060, 0\n";

    QTemporaryFile file(QDir::tempPath()
                        + QStringLiteral("/txt_logic_viewer_measure_XXXXXX.txt"));
    const QString path = writeTemporaryFile(file, content);
    QVERIFY(!path.isEmpty());

    LogicWaveformData data;
    const LogicWaveformData::LoadResult result = data.loadFile(path);
    QVERIFY2(result.ok, qPrintable(result.error));

    const LogicMeasurement firstHigh = data.measureAt(0, 15);
    QCOMPARE(firstHigh.state, quint8(1));
    QVERIFY(firstHigh.hasPulseWidth);
    QCOMPARE(firstHigh.pulseWidthNs, qint64(10));
    QCOMPARE(firstHigh.segmentStartNs, qint64(10));
    QCOMPARE(firstHigh.segmentEndNs, qint64(20));
    QVERIFY(!firstHigh.hasPeriod);
    QVERIFY(!firstHigh.hasDutyCycle);

    const LogicMeasurement lowSegment = data.measureAt(0, 35);
    QCOMPARE(lowSegment.state, quint8(0));
    QVERIFY(lowSegment.hasPulseWidth);
    QCOMPARE(lowSegment.pulseWidthNs, qint64(30));
    QCOMPARE(lowSegment.segmentStartNs, qint64(20));
    QCOMPARE(lowSegment.segmentEndNs, qint64(50));
    QVERIFY(lowSegment.hasPeriod);
    QCOMPARE(lowSegment.periodNs, qint64(40));
    QVERIFY(lowSegment.hasDutyCycle);
    QVERIFY(std::fabs(lowSegment.dutyCyclePercent - 25.0) < 1e-9);

    const LogicMeasurement nextHigh = data.measureAt(0, 55);
    QCOMPARE(nextHigh.state, quint8(1));
    QVERIFY(nextHigh.hasPulseWidth);
    QCOMPARE(nextHigh.pulseWidthNs, qint64(10));
    QCOMPARE(nextHigh.segmentStartNs, qint64(50));
    QCOMPARE(nextHigh.segmentEndNs, qint64(60));
    QVERIFY(nextHigh.hasPeriod);
    QCOMPARE(nextHigh.periodNs, qint64(40));
    QVERIFY(nextHigh.hasDutyCycle);
    QVERIFY(std::fabs(nextHigh.dutyCyclePercent - 25.0) < 1e-9);

    const LogicMeasurement invalid = data.measureAt(9, 15);
    QVERIFY(!invalid.hasPulseWidth);
    QVERIFY(!invalid.hasPeriod);
}
void LogicLogicWaveformDataTest::matchesProvidedSample()
{
    const QString samplePath = QStringLiteral(
        "D:/BBB-device-data/11_chargedevice/VOOC/2026-12-24_09-29-14.txt");
    if (!QFileInfo::exists(samplePath)) {
        QSKIP("本机不存在用户提供的 VOOC 样本文件。");
    }

    LogicWaveformData data;
    const LogicWaveformData::LoadResult result = data.loadFile(samplePath);
    QVERIFY2(result.ok, qPrintable(result.error));
    QCOMPARE(result.encoding, QStringLiteral("GB18030"));
    QCOMPARE(result.issueCount, 0);
    QVERIFY(result.warnings.isEmpty());
    QCOMPARE(data.channelCount(), 2);
    QCOMPARE(data.recordCount(), 1807);
    QCOMPARE(data.startNs(), qint64(0));
    QCOMPARE(data.endNs(), qint64(4398833950LL));
    QCOMPARE(data.durationNs(), qint64(4398833950LL));
    QCOMPARE(data.channels().at(0).name, QStringLiteral("通道 0"));
    QCOMPARE(data.channels().at(1).name, QStringLiteral("通道 1"));
    QCOMPARE(data.channels().at(0).edgeCount, qint64(490));
    QCOMPARE(data.channels().at(1).edgeCount, qint64(1317));
    QCOMPARE(data.stateAt(0, 2059134834LL), quint8(0));
    QCOMPARE(data.stateAt(0, 2059134835LL), quint8(1));
    QCOMPARE(data.stateAt(1, 2059134564LL), quint8(0));
    QCOMPARE(data.stateAt(1, 2059134565LL), quint8(1));
}

QTEST_GUILESS_MAIN(LogicLogicWaveformDataTest)

#include "test_logic_waveform_data.moc"