#pragma once

#include <QWidget>

class QHBoxLayout;
class QLabel;

namespace dsto {

/// 区块标题：左标题 + 可选说明 + 右侧操作位。
class SectionHeader : public QWidget
{
    Q_OBJECT

public:
    explicit SectionHeader(const QString &title, const QString &subtitle = QString(),
                           QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setSubtitle(const QString &subtitle);

    /// 右侧操作区的布局，往里塞按钮即可
    QHBoxLayout *actions() const { return m_actions; }

private:
    void refreshPalette();

    QLabel *m_title = nullptr;
    QLabel *m_subtitle = nullptr;
    QHBoxLayout *m_actions = nullptr;
};

} // namespace dsto
