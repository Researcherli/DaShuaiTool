#include "core/logic_transition_model.h"

#include "app/theme.h"
#include "core/logic_waveform_data.h"

#include <QColor>

#include <algorithm>

namespace dsto {

LogicTransitionTableModel::LogicTransitionTableModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

void LogicTransitionTableModel::setWaveform(const LogicWaveformData *data)
{
    beginResetModel();
    m_events.clear();
    m_channelNames.clear();

    if (data) {
        m_channelNames.reserve(data->channelCount());
        qsizetype totalEdges = 0;
        for (const LogicChannel &channel : data->channels()) {
            m_channelNames.append(channel.name);
            totalEdges += channel.edgeCount;
        }
        m_events.reserve(totalEdges);

        for (int channelIndex = 0; channelIndex < data->channelCount(); ++channelIndex) {
            const QVector<LogicTransition> &transitions =
                data->channels().at(channelIndex).transitions;

            for (int i = 1; i < transitions.size(); ++i) {
                const LogicTransition &previous = transitions.at(i - 1);
                const LogicTransition &current = transitions.at(i);
                m_events.append({
                    current.timeNs,
                    current.timeNs - previous.timeNs,
                    channelIndex,
                    previous.state,
                    current.state
                });
            }
        }

        std::sort(m_events.begin(), m_events.end(),
                  [](const LogicTransitionEvent &left, const LogicTransitionEvent &right) {
                      if (left.timeNs != right.timeNs) {
                          return left.timeNs < right.timeNs;
                      }
                      return left.channel < right.channel;
                  });
    }

    endResetModel();
}

int LogicTransitionTableModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_events.size());
}

int LogicTransitionTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : 4;
}

QVariant LogicTransitionTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_events.size()) {
        return {};
    }

    const LogicTransitionEvent &event = m_events.at(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case 0:
            return LogicWaveformData::formatTime(event.timeNs);
        case 1:
            if (event.channel >= 0 && event.channel < m_channelNames.size()) {
                return m_channelNames.at(event.channel);
            }
            return QStringLiteral("通道 %1").arg(event.channel);
        case 2:
            return QStringLiteral("%1 → %2").arg(static_cast<int>(event.previousState)).arg(static_cast<int>(event.state));
        case 3:
            return LogicWaveformData::formatTime(event.deltaNs);
        default:
            break;
        }
    }

    if (role == Qt::TextAlignmentRole) {
        if (index.column() == 0 || index.column() == 3) {
            return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
        }
        if (index.column() == 2) {
            return static_cast<int>(Qt::AlignCenter);
        }
        return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);
    }

    if (role == Qt::ForegroundRole && index.column() == 2) {
        const Palette &palette = Theme::instance().palette();
        return event.state ? palette.success : palette.textFaint;
    }

    if (role == Qt::ToolTipRole) {
        return QStringLiteral("%1，间隔 %2")
            .arg(LogicWaveformData::formatTime(event.timeNs),
                 LogicWaveformData::formatTime(event.deltaNs));
    }

    return {};
}

QVariant LogicTransitionTableModel::headerData(int section,
                                          Qt::Orientation orientation,
                                          int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return QAbstractTableModel::headerData(section, orientation, role);
    }

    switch (section) {
    case 0:
        return QStringLiteral("时间");
    case 1:
        return QStringLiteral("通道");
    case 2:
        return QStringLiteral("状态变化");
    case 3:
        return QStringLiteral("同通道间隔");
    default:
        return {};
    }
}

} // namespace dsto
