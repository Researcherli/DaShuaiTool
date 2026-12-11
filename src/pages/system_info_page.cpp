#include "system_info_page.h"

#include "app/theme.h"
#include "core/system_info.h"
#include "ui/widgets/arc_progress.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/thin_progress_bar.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QScrollArea>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace dsto {
namespace {

const QColor kCpuColor(0x38, 0xBD, 0xF8);
const QColor kMemoryColor(0x60, 0xA5, 0xFA);
const QColor kDiskColor(0x22, 0xC3, 0xE6);

QString percentText(qreal value)
{
    return QStringLiteral("%1%").arg(int(qRound(value * 100.0)));
}

} // namespace

SystemInfoPage::SystemInfoPage(QWidget *parent)
    : QWidget(parent)
    , m_service(new SystemInfoService(this))
    , m_timer(new QTimer(this))
{
    build();

    m_timer->setInterval(1000);
    connect(m_timer, &QTimer::timeout, this, &SystemInfoPage::refreshUi);

    connect(&Theme::instance(), &Theme::changed, this, &SystemInfoPage::refreshTheme);

    refreshUi();
}

void SystemInfoPage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->viewport()->setAutoFillBackground(false);
    root->addWidget(scroll);

    auto *content = new QWidget(scroll);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(metrics.pagePadding, 6, metrics.pagePadding + 4, 26);
    layout->setSpacing(14);
    scroll->setWidget(content);

    // ------------------------------------------------------------ 实时概览
    auto *overview = new GlassCard(content);
    overview->setRadius(20);
    overview->setContentMargins(QMargins(22, 18, 22, 16));
    overview->setSpacing(8);

    auto *overviewHeader = new QHBoxLayout;
    overviewHeader->setContentsMargins(0, 0, 0, 0);
    overviewHeader->addWidget(makeLabel(QStringLiteral("实时概览"), 15, QFont::Bold, Role::Text));
    overviewHeader->addStretch(1);
    m_updated = makeLabel(QString(), 11, QFont::Normal, Role::Faint);
    overviewHeader->addWidget(m_updated);
    overview->body()->addLayout(overviewHeader);

    auto *arcRow = new QHBoxLayout;
    arcRow->setContentsMargins(0, 4, 0, 0);
    arcRow->setSpacing(10);

    m_cpu = new ArcProgress(QStringLiteral("CPU"), kCpuColor, overview);
    m_memory = new ArcProgress(QStringLiteral("内存"), kMemoryColor, overview);
    m_disk = new ArcProgress(QStringLiteral("系统盘"), kDiskColor, overview);

    arcRow->addWidget(m_cpu, 1);
    arcRow->addWidget(m_memory, 1);
    arcRow->addWidget(m_disk, 1);
    overview->body()->addLayout(arcRow);

    layout->addWidget(overview);

    // ------------------------------------------------------------ 硬件信息
    auto *hardware = new GlassCard(content);
    hardware->setRadius(20);
    hardware->setContentMargins(QMargins(22, 18, 22, 18));
    hardware->setSpacing(10);
    hardware->body()->addWidget(makeLabel(QStringLiteral("硬件与系统"), 15, QFont::Bold, Role::Text));

    auto addInfoRow = [this, hardware](const QString &key, QWidget *value) {
        auto *row = new QWidget(hardware);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(12);
        line->addWidget(makeLabel(key, 12, QFont::Normal, Role::Faint));
        line->addStretch(1);
        line->addWidget(value);
        return row;
    };

    const SystemSnapshot &snap = m_service->snapshot();

    hardware->body()->addWidget(addInfoRow(
        QStringLiteral("处理器"), makeLabel(snap.cpuName, 12, QFont::Medium, Role::Muted)));
    hardware->body()->addWidget(addInfoRow(
        QStringLiteral("线程 / 核心"),
        makeLabel(QStringLiteral("%1 / %2").arg(snap.cpuThreads).arg(snap.cpuCores), 12,
                  QFont::Medium, Role::Muted)));
    hardware->body()->addWidget(addInfoRow(
        QStringLiteral("内存容量"), makeLabel(SystemInfoService::formatBytes(snap.memoryTotal), 12,
                                         QFont::Medium, Role::Muted)));
    hardware->body()->addWidget(addInfoRow(
        QStringLiteral("显卡"), makeLabel(snap.gpuName, 12, QFont::Medium, Role::Muted)));
    hardware->body()->addWidget(addInfoRow(
        QStringLiteral("操作系统"), makeLabel(snap.osName, 12, QFont::Medium, Role::Muted)));
    hardware->body()->addWidget(addInfoRow(
        QStringLiteral("主机名"), makeLabel(snap.hostName, 12, QFont::Medium, Role::Muted)));

    m_startupValue = makeLabel(QStringLiteral("%1 项").arg(snap.startupItems.size()), 12,
                               QFont::Medium, Role::Muted);
    hardware->body()->addWidget(addInfoRow(QStringLiteral("开机启动项"), m_startupValue));

    layout->addWidget(hardware);

    // ------------------------------------------------------------ 磁盘
    auto *diskCard = new GlassCard(content);
    diskCard->setRadius(20);
    diskCard->setContentMargins(QMargins(22, 18, 22, 18));
    diskCard->setSpacing(10);
    diskCard->body()->addWidget(makeLabel(QStringLiteral("磁盘"), 15, QFont::Bold, Role::Text));

    m_diskLayout = new QVBoxLayout;
    m_diskLayout->setContentsMargins(0, 0, 0, 0);
    m_diskLayout->setSpacing(10);
    diskCard->body()->addLayout(m_diskLayout);

    layout->addWidget(diskCard);
    layout->addStretch(1);
}

QLabel *SystemInfoPage::makeLabel(const QString &text, int pixelSize, QFont::Weight weight,
                                  Role role)
{
    auto *label = new QLabel(text);
    label->setFont(uiFont(pixelSize, weight));
    m_labels.append({label, role});
    return label;
}

void SystemInfoPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshUi();
    if (m_timer)
        m_timer->start();
}

void SystemInfoPage::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    if (m_timer)
        m_timer->stop();
}

void SystemInfoPage::refreshUi()
{
    m_service->refresh();
    const SystemSnapshot &snap = m_service->snapshot();

    if (m_cpu) {
        m_cpu->setValue(snap.cpuUsage);
        m_cpu->setDetail(QStringLiteral("%1 线程").arg(snap.cpuThreads));
    }

    if (m_memory) {
        const qreal ratio = snap.memoryTotal > 0 ? qreal(snap.memoryUsed) / qreal(snap.memoryTotal) : 0.0;
        m_memory->setValue(ratio);
        m_memory->setDetail(QStringLiteral("%1 / %2")
                                .arg(SystemInfoService::formatBytes(snap.memoryUsed),
                                     SystemInfoService::formatBytes(snap.memoryTotal)));
    }

    if (m_disk) {
        if (!snap.disks.isEmpty()) {
            const DiskUsage &primary = snap.disks.first();
            const qreal ratio = primary.total > 0
                                    ? qreal(primary.total - primary.available) / qreal(primary.total)
                                    : 0.0;
            m_disk->setValue(ratio);
            m_disk->setDetail(QStringLiteral("%1 可用").arg(
                SystemInfoService::formatBytes(primary.available)));
            m_disk->setLabel(primary.name + QStringLiteral(" 盘"));
        }
    }

    if (m_updated) {
        m_updated->setText(QStringLiteral("更新于 %1").arg(QTime::currentTime().toString(
            QStringLiteral("HH:mm:ss"))));
    }

    if (m_startupValue) {
        m_startupValue->setText(QStringLiteral("%1 项").arg(snap.startupItems.size()));
    }

    if (m_diskRowCount != snap.disks.size())
        rebuildDiskRows();
    else {
        // 行数不变时只更新数值
        for (int i = 0; i < m_diskLayout->count(); ++i) {
            QWidget *row = m_diskLayout->itemAt(i)->widget();
            if (!row || i >= snap.disks.size())
                continue;
            const DiskUsage &disk = snap.disks.at(i);
            const auto bars = row->findChildren<ThinProgressBar *>();
            const auto labels = row->findChildren<QLabel *>();
            if (!bars.isEmpty()) {
                const qreal ratio = disk.total > 0
                                        ? qreal(disk.total - disk.available) / qreal(disk.total)
                                        : 0.0;
                bars.first()->setValue(ratio);
            }
            for (QLabel *label : labels) {
                if (label->objectName() == QLatin1String("diskCapacity")) {
                    label->setText(QStringLiteral("%1 可用 / %2")
                                       .arg(SystemInfoService::formatBytes(disk.available),
                                            SystemInfoService::formatBytes(disk.total)));
                }
            }
        }
    }
}

void SystemInfoPage::rebuildDiskRows()
{
    if (!m_diskLayout)
        return;

    while (QLayoutItem *item = m_diskLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            m_labels.erase(std::remove_if(m_labels.begin(), m_labels.end(),
                                          [widget](const QPair<QLabel *, Role> &entry) {
                                              return entry.first->parentWidget() == widget;
                                          }),
                           m_labels.end());
            widget->deleteLater();
        }
        delete item;
    }

    const SystemSnapshot &snap = m_service->snapshot();
    m_diskRowCount = snap.disks.size();

    for (const DiskUsage &disk : snap.disks) {
        auto *row = new QWidget;
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(12);

        auto *name = makeLabel(disk.name, 12, QFont::Bold, Role::Text);
        name->setFixedWidth(30);
        line->addWidget(name);

        auto *label = makeLabel(disk.label, 12, QFont::Normal, Role::Faint);
        label->setFixedWidth(70);
        line->addWidget(label);

        auto *bar = new ThinProgressBar(row);
        bar->setValue(disk.total > 0 ? qreal(disk.total - disk.available) / qreal(disk.total) : 0.0);
        bar->setColor(kDiskColor);
        line->addWidget(bar, 1);

        auto *capacity = makeLabel(QStringLiteral("%1 可用 / %2")
                                       .arg(SystemInfoService::formatBytes(disk.available),
                                            SystemInfoService::formatBytes(disk.total)),
                                   11, QFont::Normal, Role::Muted);
        capacity->setObjectName(QStringLiteral("diskCapacity"));
        line->addWidget(capacity);

        m_diskLayout->addWidget(row);
    }

    refreshTheme();
}

void SystemInfoPage::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();

    for (const auto &entry : std::as_const(m_labels)) {
        QColor color;
        switch (entry.second) {
        case Role::Text:
            color = palette.text;
            break;
        case Role::Muted:
            color = palette.textMuted;
            break;
        case Role::Faint:
            color = palette.textFaint;
            break;
        case Role::Accent:
            color = palette.accent;
            break;
        }
        QPalette labelPalette = entry.first->palette();
        labelPalette.setColor(QPalette::WindowText, color);
        entry.first->setPalette(labelPalette);
    }
}

} // namespace dsto
