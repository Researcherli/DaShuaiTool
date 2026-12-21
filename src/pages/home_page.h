#pragma once

#include <QPair>
#include <QVector>
#include <QWidget>

class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace dsto {

/// 主页：欢迎区 + 模块卡片网格 + 最近使用与系统概览。
/// 模块磁贴完全由 ModuleRegistry 驱动，新增模块无需改本文件。
class HomePage : public QWidget
{
    Q_OBJECT

public:
    explicit HomePage(QWidget *parent = nullptr);

    /// 重新读取最近打开记录
    void refreshRecent();

signals:
    void navigateRequested(const QString &id);

private:
    enum class Role { Text, Muted, Faint, Accent };

    void build();
    void refreshTheme();
    void scrollToModules();

    QLabel *makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role);

    QScrollArea *m_scroll = nullptr;
    QWidget *m_content = nullptr;
    QVBoxLayout *m_contentLayout = nullptr;
    QWidget *m_moduleSection = nullptr;
    QWidget *m_recentHost = nullptr;
    QVBoxLayout *m_recentLayout = nullptr;
    QLabel *m_themeValue = nullptr;
    QVector<QPair<QLabel *, Role>> m_labels;
};

} // namespace dsto
