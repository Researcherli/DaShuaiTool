#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QStackedWidget;
class QWidget;
class QPropertyAnimation;
class QGraphicsOpacityEffect;

namespace dsto {

/// 页面路由：负责页面懒创建、切换与淡入过渡。
/// 新模块只需要 registerPage(id, factory)，切换逻辑完全复用。
class Router : public QObject
{
    Q_OBJECT

public:
    using Factory = std::function<QWidget *(QWidget *parent)>;

    explicit Router(QStackedWidget *host, QObject *parent = nullptr);

    void registerPage(const QString &id, Factory factory);
    bool hasPage(const QString &id) const;

    /// 切换到指定页面。首次访问时按需创建。
    bool navigate(const QString &id, bool animated = true);

    /// 预先创建页面（不切换），用于启动后空闲时预热
    void preload(const QString &id);

    bool isLoaded(const QString &id) const { return m_pages.contains(id); }

    QString currentId() const { return m_currentId; }
    QWidget *currentPage() const;
    QWidget *page(const QString &id) const { return m_pages.value(id, nullptr); }

signals:
    void pageChanged(const QString &id);

private:
    void cancelPendingAnimation();

    QStackedWidget *m_host = nullptr;
    QHash<QString, Factory> m_factories;
    QHash<QString, QWidget *> m_pages;
    QPointer<QPropertyAnimation> m_animation;
    QPointer<QGraphicsOpacityEffect> m_effect;
    QPointer<QWidget> m_effectPage;
    QString m_currentId;
};

} // namespace dsto
