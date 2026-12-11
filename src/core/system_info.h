#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace dsto {

struct DiskUsage
{
    QString name;      ///< 盘符，例如 C:
    QString label;     ///< 卷标，例如 系统
    quint64 total = 0; ///< 总容量（字节）
    quint64 available = 0;
};

struct SystemSnapshot
{
    bool valid = false;

    // 实时指标
    qreal cpuUsage = 0.0; ///< 0..1
    quint64 memoryUsed = 0;
    quint64 memoryTotal = 0;

    // 静态信息
    QString cpuName;
    int cpuCores = 0;
    int cpuThreads = 0;
    QString gpuName;
    QString osName;
    QString hostName;
    QString architecture;

    QList<DiskUsage> disks;
    QStringList startupItems;
};

/// 系统信息采集：CPU 占用、内存、磁盘、硬件与开机启动项。
class SystemInfoService : public QObject
{
    Q_OBJECT

public:
    explicit SystemInfoService(QObject *parent = nullptr);

    /// 采集一次快照（静态信息只采一次）
    void refresh();

    const SystemSnapshot &snapshot() const { return m_snapshot; }

    static QString formatBytes(quint64 bytes);

private:
    void collectStatic();
    void collectDynamic();

    SystemSnapshot m_snapshot;
    bool m_staticCollected = false;

    quint64 m_prevIdle = 0;
    quint64 m_prevKernel = 0;
    quint64 m_prevUser = 0;
    bool m_cpuPrimed = false;
};

} // namespace dsto
