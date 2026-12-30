#pragma once

#include <QString>
#include <QVector>
#include <QWidget>

#include "core/module.h"

class QCheckBox;
class QLabel;
class QProgressBar;

namespace dsto {

class ChevronComboBox;
class GlassCard;
class PillButton;
class SbqAdcClient;
class SbqScopePlot;
class StatusPill;

/// 双路电压采集工作台：CH32H417 PC4/PC5 同步高速采样。
/// 页面只保留采集控制、波形主区和按需出现的状态信息。
class SbqDaqPage : public QWidget, public ModulePageSession
{
    Q_OBJECT

public:
    explicit SbqDaqPage(QWidget *parent = nullptr);
    ~SbqDaqPage() override;

    bool releaseForLeave(QString *reason = nullptr) override;

private:
    enum class StatusTone {
        Neutral,
        Warning,
        Error
    };

    void build();
    void refreshTheme();
    void refreshButtons();
    void setStatusMessage(const QString &text, StatusTone tone = StatusTone::Neutral);
    void applyStatusTone();
    void updateLatestReadout(const QVector<quint16> &interleaved);
    void onHoverInfoChanged(const QString &info);
    void selectWindowSeconds(double span);
    void showMoreMenu();
    void openSaveDirectory();

    void onConnectionClicked();
    void onRunClicked();
    void onLoadBinClicked();
    void onExportPngClicked();
    void onExportCsvClicked();

    GlassCard *m_topCard = nullptr;
    GlassCard *m_plotCard = nullptr;
    StatusPill *m_connPill = nullptr;
    PillButton *m_connBtn = nullptr;
    ChevronComboBox *m_rateCombo = nullptr;
    ChevronComboBox *m_durationCombo = nullptr;
    PillButton *m_runBtn = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QLabel *m_progressLabel = nullptr;

    QCheckBox *m_ch1Check = nullptr;
    QCheckBox *m_ch2Check = nullptr;
    QCheckBox *m_followCheck = nullptr;
    ChevronComboBox *m_windowCombo = nullptr;
    PillButton *m_fitBtn = nullptr;
    QLabel *m_cursorLabel = nullptr;
    PillButton *m_moreBtn = nullptr;
    QLabel *m_statusLabel = nullptr;

    SbqScopePlot *m_plot = nullptr;
    SbqAdcClient *m_client = nullptr;

    QString m_defaultSaveDir;
    QString m_lastFilePath;
    QString m_latestReadout;
    int m_plannedDurationS = 10;
    double m_liveSpanS = 0.05;
    bool m_offlineView = false;
    bool m_hoveringPlot = false;
    StatusTone m_statusTone = StatusTone::Neutral;
};

} // namespace dsto