#include "core/logic_waveform_data.h"

#include <QFile>
#include <QFileInfo>
#include <QTextCodec>

#include <algorithm>
#include <limits>

namespace dsto {

namespace {

constexpr qint64 kNanosecondsPerSecond = 1000000000LL;

struct DecodedText
{
    QString text;
    QString encoding;
    QString error;
};

QString decodeWithCodec(const QByteArray &bytes,
                        const char *codecName,
                        QString *encoding,
                        bool *ok)
{
    QTextCodec *codec = QTextCodec::codecForName(codecName);
    if (!codec) {
        *ok = false;
        return {};
    }

    QTextCodec::ConverterState state;
    QString text = codec->toUnicode(bytes.constData(), bytes.size(), &state);
    *ok = state.invalidChars == 0;
    if (*ok) {
        *encoding = QString::fromLatin1(codecName);
    }
    return text;
}

DecodedText decodeFileBytes(const QByteArray &bytes)
{
    DecodedText result;
    if (bytes.isEmpty()) {
        result.error = QStringLiteral("文件内容为空。");
        return result;
    }

    if (bytes.startsWith("\xEF\xBB\xBF")) {
        const QByteArray payload = bytes.mid(3);
        bool ok = false;
        result.text = decodeWithCodec(payload, "UTF-8", &result.encoding, &ok);
        if (!ok) {
            result.error = QStringLiteral("UTF-8 BOM 文件解码失败。");
        }
        return result;
    }

    if (bytes.startsWith("\xFF\xFE")) {
        const QByteArray payload = bytes.mid(2);
        bool ok = false;
        QString encoding;
        result.text = decodeWithCodec(payload, "UTF-16LE", &encoding, &ok);
        result.encoding = QStringLiteral("UTF-16 LE");
        if (!ok) {
            result.error = QStringLiteral("UTF-16 LE 文件解码失败。");
        }
        return result;
    }

    if (bytes.startsWith("\xFE\xFF")) {
        const QByteArray payload = bytes.mid(2);
        bool ok = false;
        QString encoding;
        result.text = decodeWithCodec(payload, "UTF-16BE", &encoding, &ok);
        result.encoding = QStringLiteral("UTF-16 BE");
        if (!ok) {
            result.error = QStringLiteral("UTF-16 BE 文件解码失败。");
        }
        return result;
    }

    bool ok = false;
    QString encoding;
    const QString utf8Text = decodeWithCodec(bytes, "UTF-8", &encoding, &ok);
    if (ok) {
        result.text = utf8Text;
        result.encoding = QStringLiteral("UTF-8");
        return result;
    }

    const QString gbText = decodeWithCodec(bytes, "GB18030", &encoding, &ok);
    if (ok) {
        result.text = gbText;
        result.encoding = QStringLiteral("GB18030");
        return result;
    }

    result.error = QStringLiteral("无法识别文本编码，仅支持 UTF-8、UTF-16 和 GB18030。");
    return result;
}

QStringList parseCsvLine(const QString &line, bool *ok)
{
    QStringList fields;
    QString current;
    bool inQuotes = false;

    for (int i = 0; i < line.size(); ++i) {
        const QChar ch = line.at(i);

        if (inQuotes) {
            if (ch == QLatin1Char('"')) {
                if (i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"')) {
                    current.append(QLatin1Char('"'));
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                current.append(ch);
            }
            continue;
        }

        if (ch == QLatin1Char('"') && current.trimmed().isEmpty()) {
            current.clear();
            inQuotes = true;
        } else if (ch == QLatin1Char(',')) {
            fields.append(current.trimmed());
            current.clear();
        } else {
            current.append(ch);
        }
    }

    if (inQuotes) {
        *ok = false;
        return {};
    }

    fields.append(current.trimmed());
    *ok = true;
    return fields;
}

bool parseBinaryState(const QString &text, quint8 *state)
{
    const QString value = text.trimmed();
    if (value == QLatin1String("0")) {
        *state = 0;
        return true;
    }
    if (value == QLatin1String("1")) {
        *state = 1;
        return true;
    }
    return false;
}

QColor channelColor(int index)
{
    static const QVector<QColor> palette = {
        QColor(QStringLiteral("#0ea5e9")),
        QColor(QStringLiteral("#65a30d")),
        QColor(QStringLiteral("#d97706")),
        QColor(QStringLiteral("#9333ea")),
        QColor(QStringLiteral("#e11d48")),
        QColor(QStringLiteral("#0f766e")),
        QColor(QStringLiteral("#ca8a04")),
        QColor(QStringLiteral("#2563eb")),
        QColor(QStringLiteral("#db2777")),
        QColor(QStringLiteral("#059669"))
    };
    return palette.at(index % palette.size());
}

} // namespace

void LogicWaveformData::clear()
{
    m_filePath.clear();
    m_encoding.clear();
    m_startNs = 0;
    m_endNs = 0;
    m_recordCount = 0;
    m_channels.clear();
}

LogicWaveformData::LoadResult LogicWaveformData::loadFile(const QString &filePath, int maxWarnings)
{
    LoadResult result;
    clear();

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = QStringLiteral("无法打开文件：%1\n%2")
                           .arg(QFileInfo(filePath).absoluteFilePath(), file.errorString());
        return result;
    }

    const QByteArray bytes = file.readAll();
    file.close();

    const DecodedText decoded = decodeFileBytes(bytes);
    if (!decoded.error.isEmpty()) {
        result.error = decoded.error;
        return result;
    }

    result.encoding = decoded.encoding;
    m_encoding = decoded.encoding;
    m_filePath = QFileInfo(filePath).absoluteFilePath();

    maxWarnings = qMax(0, maxWarnings);
    const auto addIssue = [&](qint64 line, const QString &message) {
        ++result.issueCount;
        if (result.warnings.size() < maxWarnings) {
            result.warnings.append({line, message});
        }
    };

    const auto fail = [&](const QString &message) {
        clear();
        result.ok = false;
        result.error = message;
        return result;
    };

    QString text = decoded.text;
    if (!text.isEmpty() && text.front() == QChar(0xFEFF)) {
        text.remove(0, 1);
    }

    bool headerRead = false;
    bool firstRowRead = false;
    int channelCount = 0;
    QVector<quint8> currentStates;
    QVector<bool> hasState;

    int position = 0;
    qint64 lineNumber = 0;
    while (position <= text.size()) {
        const int newline = text.indexOf(QLatin1Char('\n'), position);
        const int lineLength = (newline < 0 ? text.size() : newline) - position;
        QString line = text.mid(position, lineLength);
        if (line.endsWith(QLatin1Char('\r'))) {
            line.chop(1);
        }
        ++lineNumber;

        if (!line.trimmed().isEmpty()) {
            bool csvOk = false;
            const QStringList fields = parseCsvLine(line, &csvOk);
            if (!csvOk) {
                return fail(QStringLiteral("第 %1 行 CSV 引号未闭合。").arg(lineNumber));
            }

            if (!headerRead) {
                if (fields.size() < 2) {
                    return fail(QStringLiteral("第 %1 行表头至少应包含时间列和一个通道列。")
                                    .arg(lineNumber));
                }

                const QString firstHeader = fields.first().trimmed();
                const QString normalizedHeader = firstHeader.toLower();
                if (!normalizedHeader.contains(QStringLiteral("time"))
                    && !normalizedHeader.contains(QStringLiteral("时间"))) {
                    return fail(QStringLiteral("首列表头应为 Time[s] 或包含“时间”，实际为“%1”。")
                                    .arg(firstHeader));
                }

                channelCount = fields.size() - 1;
                m_channels.resize(channelCount);
                currentStates.resize(channelCount);
                hasState.fill(false, channelCount);

                for (int channel = 0; channel < channelCount; ++channel) {
                    QString name = fields.at(channel + 1).trimmed();
                    if (name.isEmpty()) {
                        name = QStringLiteral("通道 %1").arg(channel);
                    }
                    m_channels[channel].name = name;
                    m_channels[channel].color = channelColor(channel);
                }

                headerRead = true;
            } else {
                if (fields.size() != channelCount + 1) {
                    addIssue(lineNumber,
                             QStringLiteral("列数为 %1，预期为 %2，已跳过该行。")
                                 .arg(fields.size())
                                 .arg(channelCount + 1));
                } else {
                    qint64 timeNs = 0;
                    if (!parseTimestampNs(fields.first(), &timeNs)) {
                        addIssue(lineNumber,
                                 QStringLiteral("时间戳“%1”无效或超过 9 位小数，已跳过该行。")
                                     .arg(fields.first()));
                    } else {
                        QVector<quint8> rowStates(channelCount);
                        bool statesOk = true;
                        for (int channel = 0; channel < channelCount; ++channel) {
                            if (!parseBinaryState(fields.at(channel + 1), &rowStates[channel])) {
                                addIssue(lineNumber,
                                         QStringLiteral("通道 %1 的状态值“%2”不是 0 或 1，已跳过该行。")
                                             .arg(channel)
                                             .arg(fields.at(channel + 1)));
                                statesOk = false;
                                break;
                            }
                        }

                        if (statesOk) {
                            if (firstRowRead && timeNs < m_endNs) {
                                return fail(QStringLiteral("第 %1 行时间戳 %2 s 小于上一行 %3 s，时间必须单调不减。")
                                                .arg(lineNumber)
                                                .arg(formatSecondsNumber(timeNs),
                                                     formatSecondsNumber(m_endNs)));
                            }

                            if (!firstRowRead) {
                                m_startNs = timeNs;
                                m_endNs = timeNs;
                                firstRowRead = true;
                            } else {
                                m_endNs = timeNs;
                            }

                            ++m_recordCount;

                            for (int channel = 0; channel < channelCount; ++channel) {
                                if (!hasState.at(channel)) {
                                    m_channels[channel].transitions.append({timeNs, rowStates.at(channel)});
                                    currentStates[channel] = rowStates.at(channel);
                                    hasState[channel] = true;
                                } else if (currentStates.at(channel) != rowStates.at(channel)) {
                                    m_channels[channel].transitions.append({timeNs, rowStates.at(channel)});
                                    m_channels[channel].edgeCount += 1;
                                    currentStates[channel] = rowStates.at(channel);
                                }
                            }
                        }
                    }
                }
            }
        }

        if (newline < 0) {
            break;
        }
        position = newline + 1;
    }

    if (!headerRead) {
        return fail(QStringLiteral("文件中没有表头。"));
    }
    if (!firstRowRead) {
        return fail(QStringLiteral("文件中没有有效的数据行。"));
    }

    result.ok = true;
    return result;
}

bool LogicWaveformData::parseTimestampNs(const QString &text, qint64 *timeNs)
{
    if (!timeNs) {
        return false;
    }

    const QString value = text.trimmed();
    if (value.isEmpty() || value.startsWith(QLatin1Char('-'))) {
        return false;
    }

    int start = 0;
    if (value.startsWith(QLatin1Char('+'))) {
        start = 1;
    }
    if (start >= value.size()) {
        return false;
    }

    const int dot = value.indexOf(QLatin1Char('.'), start);
    const QString whole = dot < 0 ? value.mid(start) : value.mid(start, dot - start);
    const QString fraction = dot < 0 ? QString() : value.mid(dot + 1);

    if (whole.isEmpty() && fraction.isEmpty()) {
        return false;
    }
    if (fraction.size() > 9) {
        return false;
    }

    for (const QChar ch : whole) {
        if (!ch.isDigit()) {
            return false;
        }
    }
    for (const QChar ch : fraction) {
        if (!ch.isDigit()) {
            return false;
        }
    }

    qint64 wholePart = 0;
    if (!whole.isEmpty()) {
        bool ok = false;
        wholePart = whole.toLongLong(&ok);
        if (!ok) {
            return false;
        }
    }

    QString paddedFraction = fraction;
    while (paddedFraction.size() < 9) {
        paddedFraction.append(QLatin1Char('0'));
    }

    qint64 fractionPart = 0;
    if (!paddedFraction.isEmpty()) {
        bool ok = false;
        fractionPart = paddedFraction.toLongLong(&ok);
        if (!ok) {
            return false;
        }
    }

    const qint64 maxValue = std::numeric_limits<qint64>::max();
    if (wholePart > (maxValue - fractionPart) / kNanosecondsPerSecond) {
        return false;
    }

    *timeNs = wholePart * kNanosecondsPerSecond + fractionPart;
    return true;
}

QString LogicWaveformData::formatSecondsNumber(qint64 nanoseconds)
{
    const bool negative = nanoseconds < 0;
    quint64 magnitude = 0;
    if (negative) {
        magnitude = static_cast<quint64>(-(nanoseconds + 1)) + 1ULL;
    } else {
        magnitude = static_cast<quint64>(nanoseconds);
    }

    const quint64 whole = magnitude / static_cast<quint64>(kNanosecondsPerSecond);
    const quint64 fraction = magnitude % static_cast<quint64>(kNanosecondsPerSecond);
    const QString prefix = negative ? QStringLiteral("-") : QString();
    return QStringLiteral("%1%2.%3")
        .arg(prefix, QString::number(whole), QStringLiteral("%1").arg(fraction, 9, 10, QLatin1Char('0')));
}

QString LogicWaveformData::formatTime(qint64 nanoseconds)
{
    return formatSecondsNumber(nanoseconds) + QStringLiteral(" s");
}

QString LogicWaveformData::formatSignedDuration(qint64 nanoseconds)
{
    return formatSecondsNumber(nanoseconds) + QStringLiteral(" s");
}

QString LogicWaveformData::formatFrequency(qint64 deltaNs)
{
    if (deltaNs <= 0) {
        return QStringLiteral("—");
    }

    const long double hz = 1000000000.0L / static_cast<long double>(deltaNs);
    long double value = hz;
    const char *unit = "Hz";

    if (hz >= 1000000000.0L) {
        value = hz / 1000000000.0L;
        unit = "GHz";
    } else if (hz >= 1000000.0L) {
        value = hz / 1000000.0L;
        unit = "MHz";
    } else if (hz >= 1000.0L) {
        value = hz / 1000.0L;
        unit = "kHz";
    }

    return QStringLiteral("%1 %2")
        .arg(QString::number(static_cast<double>(value), 'f', 3),
             QString::fromUtf8(unit));
}

quint8 LogicWaveformData::stateAt(int channel, qint64 timeNs) const
{
    if (channel < 0 || channel >= m_channels.size()) {
        return 0;
    }

    const QVector<LogicTransition> &transitions = m_channels.at(channel).transitions;
    if (transitions.isEmpty()) {
        return 0;
    }

    const auto it = std::upper_bound(
        transitions.cbegin(),
        transitions.cend(),
        timeNs,
        [](qint64 value, const LogicTransition &transition) {
            return value < transition.timeNs;
        });

    if (it == transitions.cbegin()) {
        return 0;
    }

    return std::prev(it)->state;
}

LogicMeasurement LogicWaveformData::measureAt(int channel, qint64 timeNs) const
{
    LogicMeasurement result;
    if (channel < 0 || channel >= m_channels.size()) {
        return result;
    }

    const QVector<LogicTransition> &transitions = m_channels.at(channel).transitions;
    if (transitions.isEmpty()) {
        return result;
    }

    const auto nextIt = std::upper_bound(
        transitions.cbegin(),
        transitions.cend(),
        timeNs,
        [](qint64 value, const LogicTransition &transition) {
            return value < transition.timeNs;
        });

    if (nextIt == transitions.cbegin()) {
        return result;
    }

    const qsizetype index = static_cast<qsizetype>(nextIt - transitions.cbegin()) - 1;
    const LogicTransition &current = transitions.at(index);
    result.state = current.state;

    // 只有被真实跳变包围的完整电平段才作为脉冲宽度。
    if (index >= 1 && index + 1 < transitions.size()) {
        result.hasPulseWidth = true;
        result.segmentStartNs = current.timeNs;
        result.segmentEndNs = transitions.at(index + 1).timeNs;
        result.pulseWidthNs = result.segmentEndNs - result.segmentStartNs;
    }

    // 至少需要前后各一个真实跳变，才能构成一个完整周期。
    if (index >= 2 && index + 1 < transitions.size()) {
        const qint64 currentDuration =
            transitions.at(index + 1).timeNs - transitions.at(index).timeNs;
        const qint64 previousDuration =
            transitions.at(index).timeNs - transitions.at(index - 1).timeNs;
        const qint64 periodNs = currentDuration + previousDuration;

        if (periodNs > 0) {
            result.hasPeriod = true;
            result.periodNs = periodNs;
            const qint64 highDuration = current.state ? currentDuration : previousDuration;
            result.hasDutyCycle = true;
            result.dutyCyclePercent =
                100.0 * static_cast<double>(highDuration)
                / static_cast<double>(periodNs);
        }
    }

    return result;
}

QString LogicWaveformData::formatDurationCompact(qint64 nanoseconds)
{
    const bool negative = nanoseconds < 0;
    quint64 magnitude = 0;
    if (negative) {
        magnitude = static_cast<quint64>(-(nanoseconds + 1)) + 1ULL;
    } else {
        magnitude = static_cast<quint64>(nanoseconds);
    }

    long double value = static_cast<long double>(magnitude);
    const char *unit = "ns";
    if (magnitude >= 1000000000ULL) {
        value /= 1000000000.0L;
        unit = "s";
    } else if (magnitude >= 1000000ULL) {
        value /= 1000000.0L;
        unit = "ms";
    } else if (magnitude >= 1000ULL) {
        value /= 1000.0L;
        unit = "µs";
    }

    if (negative) {
        value = -value;
    }
    return QStringLiteral("%1 %2")
        .arg(QString::number(static_cast<double>(value), 'f', 3),
             QString::fromUtf8(unit));
}
} // namespace dsto
