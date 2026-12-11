#pragma once

#include <QList>
#include <QPair>
#include <QWidget>

class QLabel;
class QTimer;
class QVBoxLayout;

namespace dsto {

class ArcProgress;
class SystemInfoService;
class ThinProgressBar;

/// 系统信息页：实时概览（CPU / 内存 / 磁盘）+ 硬件信息 + 磁盘明细。
class SystemInfoPage : public QWidget
{
    Q_OBJECT

public:
    explicit SystemInfoPage(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    enum class Role { Text, Muted, Faint, Accent };

    void build();
    void refreshUi();
    void refreshTheme();
    void rebuildDiskRows();

    QLabel *makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role);

    SystemInfoService *m_service = nullptr;
    QTimer *m_timer = nullptr;

    ArcProgress *m_cpu = nullptr;
    ArcProgress *m_memory = nullptr;
    ArcProgress *m_disk = nullptr;

    QLabel *m_updated = nullptr;
    QLabel *m_startupValue = nullptr;
    QVBoxLayout *m_diskLayout = nullptr;
    int m_diskRowCount = -1;

    QList<QPair<QLabel *, Role>> m_labels;
};

} // namespace dsto
