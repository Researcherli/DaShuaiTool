#pragma once

#include <QWidget>
#include <QString>

#include "core/logic_waveform_data.h"

class QDragEnterEvent;
class QDropEvent;
class QFileSystemModel;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QModelIndex;
class QSortFilterProxyModel;
class QSpinBox;
class QTableView;
class QTreeView;

namespace dsto {

class GlassCard;
class IconButton;
class LogicTransitionTableModel;
class LogicWaveformView;
class PillButton;

/// 逻辑时序页面：左侧文件树与通道，中间波形和事件表，右侧悬停自动测量。
class LogicTimingPage : public QWidget
{
    Q_OBJECT

public:
    explicit LogicTimingPage(QWidget *parent = nullptr);
    ~LogicTimingPage() override;

    /// 从外部打开指定 TXT/CSV 文件，并同步文件夹树到其所在目录。
    void openFile(const QString &filePath);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void build();
    QWidget *buildFilePanel();
    QWidget *buildWaveWorkspace();
    QWidget *buildMeasurePanel();

    void chooseRootFolder();
    void chooseFile();
    void setRootFolder(const QString &path);
    void selectFileInTree(const QString &filePath);
    void handleTreeClick(const QModelIndex &index);
    void openFile(const QString &filePath, bool updateRoot);
    void populateData(const LogicWaveformData::LoadResult &result);
    void updateHoverReadout(bool active, qint64 timeNs, int channel);
    void refreshTheme();

    void exportPng();
    void exportCsv();
    QString suggestedExportPath(const QString &suffix) const;
    static bool isSupportedFile(const QString &filePath);

    LogicWaveformData m_data;
    QString m_rootFolder;
    QString m_currentFile;

    GlassCard *m_fileCard = nullptr;
    QFileSystemModel *m_fileModel = nullptr;
    QSortFilterProxyModel *m_fileProxy = nullptr;
    QTreeView *m_fileTree = nullptr;
    QLabel *m_folderLabel = nullptr;
    QLabel *m_fileEmptyLabel = nullptr;
    IconButton *m_refreshFolderButton = nullptr;
    IconButton *m_openFileButton = nullptr;
    PillButton *m_chooseFolderButton = nullptr;

    QWidget *m_channelBox = nullptr;
    QLabel *m_channelCountLabel = nullptr;
    QListWidget *m_channelList = nullptr;
    QSpinBox *m_channelHeightSpin = nullptr;

    LogicWaveformView *m_view = nullptr;
    QLabel *m_fileTitleLabel = nullptr;
    QLabel *m_fileMetaLabel = nullptr;
    PillButton *m_fitButton = nullptr;
    PillButton *m_zoomInButton = nullptr;
    PillButton *m_zoomOutButton = nullptr;
    PillButton *m_exportPngButton = nullptr;
    PillButton *m_exportCsvButton = nullptr;

    QTableView *m_eventTable = nullptr;
    LogicTransitionTableModel *m_model = nullptr;
    QLabel *m_eventTitle = nullptr;

    GlassCard *m_measureCard = nullptr;
    QLabel *m_hoverTimeLabel = nullptr;
    QLabel *m_hoverRelativeStartLabel = nullptr;
    QListWidget *m_hoverStateList = nullptr;
    QLabel *m_measureChannelLabel = nullptr;
    QLabel *m_measureStateLabel = nullptr;
    QLabel *m_measurePulseLabel = nullptr;
    QLabel *m_measurePeriodLabel = nullptr;
    QLabel *m_measureDutyLabel = nullptr;
    QLabel *m_measureFreqLabel = nullptr;
    QLabel *m_pulseStartLabel = nullptr;
    QLabel *m_pulseEndLabel = nullptr;

    qint64 m_lastHoverTimeNs = 0;
    int m_lastHoverChannel = -1;
    bool m_hasHoverReading = false;
};

} // namespace dsto