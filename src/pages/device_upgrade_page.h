#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QFont>
#include <QString>
#include <QVector>
#include <QWidget>

#include "core/device_upgrade_controller.h"
#include "core/firmware_image.h"
#include "core/upgrade_protocol.h"

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QStackedWidget;

namespace dsto {

class PillButton;
class SidebarItem;
class StatusPill;
class ThinProgressBar;

/// 设备升级页：连接 JCID 设备、管理固件库、执行串口 OTA 升级并查看通信日志。
class DeviceUpgradePage : public QWidget
{
    Q_OBJECT

public:
    explicit DeviceUpgradePage(QWidget *parent = nullptr);
    ~DeviceUpgradePage() override;

private:
    enum class Role { Text, Muted, Faint, Accent, Success, Warning, Danger };
    enum class TaskStatus { Idle, Running, Success, Error, Cancelled };
    enum class Tab { Library = 0, Task = 1, Log = 2 };

    struct LabelRef
    {
        QLabel *label = nullptr;
        Role role = Role::Text;
    };

    struct LibraryEntry
    {
        FirmwareImage image;
        QString filePath;
        QString fileName;
        QDateTime addedTime;
    };

    void build();
    void selectTab(int index);
    QWidget *buildConnectionCard(QWidget *parent);
    QWidget *buildNavigation(QWidget *parent);
    QWidget *buildLibraryPage();
    QWidget *buildLibraryCard(QWidget *parent);
    QWidget *buildFirmwareDetailCard(QWidget *parent);
    QWidget *buildEmptyLibraryState(QWidget *parent);
    QWidget *buildTaskPage();
    QWidget *buildGuidanceCard(QWidget *parent);
    QWidget *buildLogPage();
    QLabel *makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role,
                      QWidget *parent);

    void refreshTheme();
    void applyUiState();
    void updateTopStatus();
    void updateTaskStatusVisuals();
    void updateDeviceWidgets();
    void updateTargetFirmwareWidgets();
    void updateProgressWidgets(qint64 written, qint64 total, int blocks, int totalBlocks);
    void setTaskStatus(TaskStatus status, const QString &text);

    void refreshSerialPorts();
    void toggleShowAllPorts(bool checked);
    void onBaudChanged();
    void onConnectClicked();

    void scanLibrary();
    void populateDeviceFilter();
    void populateFirmwareList();
    void updateFirmwareGroupMarkers();
    void selectLibraryRow(int libraryIndex);
    void updateSelectedEntry();
    void addFirmwareFiles();
    void removeSelectedFirmware();
    void openLibraryDirectory();
    void ensureLibraryDirectory();

    void onDeviceChanged(const upgrade::DeviceVersion &version, upgrade::Identity identity);
    void onOpenedChanged(bool open);
    void onPhaseChanged(DeviceUpgradeController::Phase phase);
    void onUpgradingChanged(bool upgrading);
    void onProgressChanged(qint64 written, qint64 total, int blocks, int totalBlocks);
    void onUpgradeFinished(bool success, const QString &message);
    void onLogMessage(const QString &text);
    void onTraffic(bool tx, const QByteArray &data, const QString &summary);

    void appendLogLine(const QString &line);
    void appendLog(const QString &text);
    void appendTraffic(bool tx, const QByteArray &data, const QString &summary);
    QString timestamp() const;
    void onStartUpgradeClicked();
    void onCancelUpgradeClicked();
    void copyLog();
    void clearLog();
    void exportLog();

    DeviceUpgradeController *m_controller = nullptr;
    QVector<LabelRef> m_labels;
    QVector<LibraryEntry> m_library;

    QString m_libraryDir;
    int m_selectedRow = -1;
    bool m_selectedValid = false;

    QStackedWidget *m_stack = nullptr;
    int m_currentTab = 0;
    QVector<SidebarItem *> m_pageNav;

    QLabel *m_deviceBadge = nullptr;
    QLabel *m_titleLabel = nullptr;
    StatusPill *m_topStatusLabel = nullptr;
    QFrame *m_topDivider = nullptr;
    QComboBox *m_portCombo = nullptr;
    QComboBox *m_baudCombo = nullptr;
    QCheckBox *m_showAllPortsCheck = nullptr;
    PillButton *m_refreshButton = nullptr;
    PillButton *m_connectButton = nullptr;

    QStackedWidget *m_libraryStack = nullptr;
    QListWidget *m_firmwareList = nullptr;
    QComboBox *m_deviceFilterCombo = nullptr;
    QLabel *m_libraryEmptyIcon = nullptr;
    QLabel *m_libraryHintLabel = nullptr;
    QString m_deviceFilterKey;
    PillButton *m_addButton = nullptr;
    PillButton *m_removeButton = nullptr;
    PillButton *m_openDirButton = nullptr;

    QLabel *m_detailIconBadge = nullptr;
    QLabel *m_detailNameLabel = nullptr;
    QLabel *m_detailSubLabel = nullptr;
    QLabel *m_detailDeviceValue = nullptr;
    QLabel *m_detailVersionValue = nullptr;
    QLabel *m_detailSizeValue = nullptr;
    QLabel *m_detailPayloadValue = nullptr;
    QLabel *m_detailScopeValue = nullptr;
    QLabel *m_detailCrcValue = nullptr;
    QLabel *m_detailTimeValue = nullptr;
    QLabel *m_detailExtraLabel = nullptr;
    QLabel *m_detailErrorLabel = nullptr;

    QLabel *m_identityValue = nullptr;
    QLabel *m_modelValue = nullptr;
    QLabel *m_versionValue = nullptr;
    QLabel *m_fwIconBadge = nullptr;
    QLabel *m_fwNameLabel = nullptr;
    QLabel *m_fwInfoLabel = nullptr;
    QLabel *m_fwExtraLabel = nullptr;
    QLabel *m_fwErrorLabel = nullptr;
    ThinProgressBar *m_progressBar = nullptr;
    QLabel *m_progressLabel = nullptr;
    QLabel *m_progressDetailLabel = nullptr;
    QLabel *m_taskStatusLabel = nullptr;
    PillButton *m_startButton = nullptr;
    PillButton *m_cancelButton = nullptr;

    QPlainTextEdit *m_logView = nullptr;
    QCheckBox *m_hexCheck = nullptr;
    QCheckBox *m_autoScrollCheck = nullptr;
    PillButton *m_copyLogButton = nullptr;
    PillButton *m_clearLogButton = nullptr;
    PillButton *m_exportLogButton = nullptr;

    bool m_portOpen = false;
    bool m_upgrading = false;
    DeviceUpgradeController::Phase m_phase = DeviceUpgradeController::Phase::Idle;
    upgrade::DeviceVersion m_device;
    upgrade::Identity m_identity = upgrade::Identity::Unknown;
    TaskStatus m_taskStatus = TaskStatus::Idle;
    QString m_taskText = QStringLiteral("就绪：连接设备并选择固件包");
    qint64 m_progressWritten = 0;
    qint64 m_progressTotal = 0;
    int m_progressBlocks = 0;
    int m_progressTotalBlocks = 0;
};

} // namespace dsto
