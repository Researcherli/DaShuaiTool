#pragma once

#include <QAbstractTableModel>
#include <QStringList>
#include <QVector>

namespace dsto {

class LogicWaveformData;

struct LogicTransitionEvent
{
    qint64 timeNs = 0;
    qint64 deltaNs = 0;
    int channel = 0;
    quint8 previousState = 0;
    quint8 state = 0;
};

class LogicTransitionTableModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    explicit LogicTransitionTableModel(QObject *parent = nullptr);

    void setWaveform(const LogicWaveformData *data);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section,
                        Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    const LogicTransitionEvent &eventAt(int row) const { return m_events.at(row); }

private:
    QVector<LogicTransitionEvent> m_events;
    QStringList m_channelNames;
};

} // namespace dsto
