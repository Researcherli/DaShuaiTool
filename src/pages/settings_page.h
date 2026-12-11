#pragma once

#include "core/update_service.h"

#include <QList>
#include <QWidget>

class QLabel;
class QWidget;

namespace dsto {

class GlassCard;
class PillButton;
class ThinProgressBar;
class UpdateService;

/// 设置页：在线更新、外观切换、版本信息。
class SettingsPage : public QWidget
{
    Q_OBJECT

public:
    explicit SettingsPage(QWidget *parent = nullptr);

private:
    enum class State {
        Idle,        ///< 尚未检查
        Checking,
        UpToDate,    ///< 已是最新
        Available,   ///< 发现新版本
        Downloading,
        Ready,       ///< 下载完成，等待安装
        Failed
    };

    void build();
    void refreshTheme();
    void applyState(State state, const QString &message = QString());
    void refreshThemeButtons();
    void handleCheckFinished(const UpdateInfo &info);
    void installUpdate(const QString &filePath);

    UpdateService *m_updater = nullptr;
    UpdateInfo m_info;
    State m_state = State::Idle;

    QLabel *m_updateState = nullptr;
    QLabel *m_updateNotes = nullptr;
    QLabel *m_versionValue = nullptr;
    ThinProgressBar *m_progress = nullptr;
    PillButton *m_checkButton = nullptr;
    PillButton *m_installButton = nullptr;
    QList<PillButton *> m_themeButtons;
};

} // namespace dsto
