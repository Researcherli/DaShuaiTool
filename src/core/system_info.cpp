#include "system_info.h"

#include <QSettings>
#include <QStorageInfo>
#include <QSysInfo>
#include <QThread>

#include <vector>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace dsto {
namespace {

const QString kCpuRegistry =
    QStringLiteral("HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0");
const QString kGpuRegistry =
    QStringLiteral("HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Control\\Class\\"
                   "{4d36e968-e325-11ce-bfc1-08002be10318}\\0000");

QString readRegistryString(const QString &path, const QString &key)
{
    QSettings settings(path, QSettings::NativeFormat);
    return settings.value(key).toString().trimmed();
}

} // namespace

SystemInfoService::SystemInfoService(QObject *parent)
    : QObject(parent)
{
    collectStatic();
    collectDynamic();
}

void SystemInfoService::refresh()
{
    if (!m_staticCollected)
        collectStatic();
    collectDynamic();
}

QString SystemInfoService::formatBytes(quint64 bytes)
{
    constexpr double kGb = 1024.0 * 1024.0 * 1024.0;
    constexpr double kMb = 1024.0 * 1024.0;

    if (bytes >= quint64(kGb)) {
        const double value = double(bytes) / kGb;
        return QStringLiteral("%1 GB").arg(QString::number(value, 'f', value >= 100.0 ? 0 : 1));
    }
    if (bytes >= quint64(kMb)) {
        const double value = double(bytes) / kMb;
        return QStringLiteral("%1 MB").arg(QString::number(value, 'f', 0));
    }
    return QStringLiteral("%1 KB").arg(bytes / 1024);
}

void SystemInfoService::collectStatic()
{
    SystemSnapshot &snap = m_snapshot;

    snap.cpuName = readRegistryString(kCpuRegistry, QStringLiteral("ProcessorNameString"));
    if (snap.cpuName.isEmpty())
        snap.cpuName = QStringLiteral("未知处理器");

    snap.cpuThreads = QThread::idealThreadCount();
    snap.cpuCores = snap.cpuThreads;

#ifdef Q_OS_WIN
    // 物理核心数需要单独查询，线程数不能代替
    DWORD bufferSize = 0;
    ::GetLogicalProcessorInformation(nullptr, &bufferSize);
    if (bufferSize > 0) {
        std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> entries(
            bufferSize / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));
        if (::GetLogicalProcessorInformation(entries.data(), &bufferSize)) {
            int cores = 0;
            for (const auto &entry : entries) {
                if (entry.Relationship == RelationProcessorCore)
                    ++cores;
            }
            if (cores > 0)
                snap.cpuCores = cores;
        }
    }
#endif

    snap.gpuName = readRegistryString(kGpuRegistry, QStringLiteral("DriverDesc"));
    if (snap.gpuName.isEmpty())
        snap.gpuName = QStringLiteral("未识别");

    snap.osName = QSysInfo::prettyProductName();
    snap.hostName = QSysInfo::machineHostName();
    snap.architecture = QSysInfo::currentCpuArchitecture();

    // 启动项：当前用户 + 全局
    QStringList startup;
    const QStringList runKeys = {
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
        QStringLiteral("HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
    };
    for (const QString &path : runKeys) {
        QSettings settings(path, QSettings::NativeFormat);
        for (const QString &key : settings.allKeys()) {
            if (!key.isEmpty() && !startup.contains(key))
                startup.append(key);
        }
    }
    snap.startupItems = startup;

    m_staticCollected = true;
}

void SystemInfoService::collectDynamic()
{
    SystemSnapshot &snap = m_snapshot;

    // 磁盘
    QList<DiskUsage> disks;
    const QList<QStorageInfo> volumes = QStorageInfo::mountedVolumes();
    for (const QStorageInfo &volume : volumes) {
        if (!volume.isValid() || !volume.isReady() || volume.isReadOnly())
            continue;

        const QString root = volume.rootPath();
        if (root.size() != 3 || !root.at(0).isLetter() || root.at(1) != QLatin1Char(':'))
            continue; // 只保留本地盘符
        if (volume.bytesTotal() <= 0)
            continue;

        DiskUsage disk;
        disk.name = root.left(2).toUpper();
        disk.label = volume.displayName();
        if (disk.label.isEmpty())
            disk.label = QStringLiteral("本地磁盘");
        disk.total = quint64(volume.bytesTotal());
        disk.available = quint64(volume.bytesAvailable());
        disks.append(disk);
    }
    snap.disks = disks;

    // 内存
#ifdef Q_OS_WIN
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    if (::GlobalMemoryStatusEx(&status)) {
        snap.memoryTotal = quint64(status.ullTotalPhys);
        snap.memoryUsed = quint64(status.ullTotalPhys - status.ullAvailPhys);
    }

    // CPU：两次采样求差值
    FILETIME idleTime;
    FILETIME kernelTime;
    FILETIME userTime;
    if (::GetSystemTimes(&idleTime, &kernelTime, &userTime)) {
        auto toU64 = [](const FILETIME &ft) -> quint64 {
            return (quint64(ft.dwHighDateTime) << 32) | quint64(ft.dwLowDateTime);
        };
        const quint64 idle = toU64(idleTime);
        const quint64 kernel = toU64(kernelTime);
        const quint64 user = toU64(userTime);

        if (m_cpuPrimed) {
            const quint64 idleDelta = idle - m_prevIdle;
            // kernel 时间包含 idle，因此总时间 = kernel + user 的增量
            const quint64 totalDelta = (kernel - m_prevKernel) + (user - m_prevUser);
            if (totalDelta > 0) {
                const qreal busy = 1.0 - qreal(idleDelta) / qreal(totalDelta);
                snap.cpuUsage = qBound(0.0, busy, 1.0);
            }
        }

        m_prevIdle = idle;
        m_prevKernel = kernel;
        m_prevUser = user;
        m_cpuPrimed = true;
    }
#else
    snap.memoryTotal = 0;
    snap.memoryUsed = 0;
#endif

    snap.valid = true;
}

} // namespace dsto
