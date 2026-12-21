#pragma once

#include <QAbstractButton>
#include <QHash>
#include <QString>
#include <QWidget>

class QVBoxLayout;
class QPropertyAnimation;

namespace dsto {

class Module;

/// 侧边栏导航项：选中态为强调色渐变铺底 + 左侧指示条。
class SidebarItem : public QAbstractButton
{
    Q_OBJECT
    Q_PROPERTY(qreal hoverProgress READ hoverProgress WRITE setHoverProgress)

public:
    SidebarItem(const QString &id, const QString &iconName, const QString &text,
                QWidget *parent = nullptr);

    QString id() const { return m_id; }
    void setActive(bool active);
    bool isActive() const { return m_active; }
    void refreshTheme();

    qreal hoverProgress() const { return m_hover; }
    void setHoverProgress(qreal value);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    QString m_id;
    QString m_iconName;
    bool m_active = false;
    qreal m_hover = 0.0;
    QPropertyAnimation *m_animation = nullptr;
};

/// 左侧导航栏：Logo、分类分组、模块列表、底部入口。
class Sidebar : public QWidget
{
    Q_OBJECT

public:
    explicit Sidebar(QWidget *parent = nullptr);

    void populate(const QList<Module *> &modules);
    void setCurrent(const QString &id);

    static constexpr int kWidth = 238;

signals:
    void navigateRequested(const QString &id);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    SidebarItem *createItem(const QString &id, const QString &icon, const QString &text);

    QVBoxLayout *m_toolsLayout = nullptr;
    QHash<QString, SidebarItem *> m_items;
    QString m_current;
};

} // namespace dsto
