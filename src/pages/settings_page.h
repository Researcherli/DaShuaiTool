#pragma once

#include "core/update_service.h"

#include <QList>
#include <QPair>
#include <QWidget>

class QComboBox;
class QLabel;
class QStackedWidget;
class QVBoxLayout;

namespace dsto {

class PillButton;
class SidebarItem;
class ThinProgressBar;
class UpdateService;

/// 设置页：左侧二级导航 + 右侧内容。
/// 外观（主题 / 字体 / 字号）、在线更新、关于各自独立成页。
class SettingsPage : public QWidget
{
    Q_OBJECT

public:
    explicit SettingsPage(QWidget *parent = nullptr);

private:
    enum class Section { Appearance, Update, About };
    enum class State { Idle, Checking, UpToDate, Available, Downloading, Ready, Failed };
    enum class Role { Text, Muted, Faint, Accent };

    void build();
    QWidget *buildAppearance();
    QWidget *buildUpdate();
    QWidget *buildAbout();

    void selectSection(Section section);
    void refreshTheme();
    void refreshThemeButtons();
    void refreshSizeButtons();
    void refreshFontControls();
    void applyState(State state, const QString &message = QString());
    void handleCheckFinished(const UpdateInfo &info);
    void installUpdate(const QString &filePath);
    void updateFontPreview();

    QLabel *makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role,
                      QWidget *parent = nullptr);

    // 二级导航
    QList<SidebarItem *> m_navItems;
    QStackedWidget *m_content = nullptr;
    Section m_section = Section::Appearance;

    // 外观
    QList<PillButton *> m_themeButtons;
    QComboBox *m_fontCombo = nullptr;
    QList<PillButton *> m_sizeButtons;
    QLabel *m_previewTitle = nullptr;
    QLabel *m_previewBody = nullptr;

    // 更新
    UpdateService *m_updater = nullptr;
    UpdateInfo m_info;
    State m_state = State::Idle;
    QLabel *m_updateState = nullptr;
    QLabel *m_updateNotes = nullptr;
    ThinProgressBar *m_progress = nullptr;
    PillButton *m_checkButton = nullptr;
    PillButton *m_installButton = nullptr;

    // Markdown 关联
    PillButton *m_defaultAppButton = nullptr;

    void refreshDefaultAppButton();

    QList<QPair<QLabel *, Role>> m_labels;
};

} // namespace dsto
