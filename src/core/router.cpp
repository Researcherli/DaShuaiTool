#include "router.h"

#include <QAbstractAnimation>
#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QStackedWidget>
#include <QWidget>

namespace dsto {

Router::Router(QStackedWidget *host, QObject *parent)
    : QObject(parent)
    , m_host(host)
{
}

void Router::registerPage(const QString &id, Factory factory)
{
    if (id.isEmpty() || !factory)
        return;
    m_factories.insert(id, std::move(factory));
}

bool Router::hasPage(const QString &id) const
{
    return m_factories.contains(id) || m_pages.contains(id);
}

void Router::cancelPendingAnimation()
{
    if (m_animation) {
        m_animation->stop();
        m_animation->deleteLater();
        m_animation = nullptr;
    }

    if (m_effectPage)
        m_effectPage->setGraphicsEffect(nullptr);
    m_effect = nullptr;
    m_effectPage = nullptr;
}

void Router::preload(const QString &id)
{
    if (!m_host || m_pages.contains(id))
        return;

    const auto it = m_factories.constFind(id);
    if (it == m_factories.constEnd())
        return;

    QWidget *page = it.value()(m_host);
    if (!page)
        return;

    m_host->addWidget(page);
    m_pages.insert(id, page);
}

bool Router::navigate(const QString &id, bool animated)
{
    if (!m_host)
        return false;

    if (id == m_currentId)
        return true;

    QWidget *page = m_pages.value(id, nullptr);
    if (!page) {
        const auto it = m_factories.constFind(id);
        if (it == m_factories.constEnd())
            return false;

        page = it.value()(m_host);
        if (!page)
            return false;

        m_host->addWidget(page);
        m_pages.insert(id, page);
    }

    cancelPendingAnimation();

    m_host->setCurrentWidget(page);
    m_currentId = id;

    if (animated) {
        // 含原生子窗口（WebView2）或明确不需要淡入的页面：离屏合成会与原生窗口
        // 的显隐不同步，出现空白帧 / 旧帧，这里直接跳过淡入。
        const bool skipFade = page->property("dsto_noFade").toBool()
                              || page->property("dsto_nativeChild").toBool();
        if (skipFade)
            animated = false;
    }

    if (animated) {
        auto *effect = new QGraphicsOpacityEffect(page);
        effect->setOpacity(0.0);
        page->setGraphicsEffect(effect);

        auto *animation = new QPropertyAnimation(effect, QByteArrayLiteral("opacity"), this);
        animation->setDuration(200);
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        animation->setEasingCurve(QEasingCurve::OutCubic);

        const QPointer<QWidget> guard(page);
        connect(animation, &QPropertyAnimation::finished, this, [this, guard]() {
            if (guard && guard->graphicsEffect())
                guard->setGraphicsEffect(nullptr);
            m_effect = nullptr;
            m_effectPage = nullptr;
            // animation 是 DeleteWhenStopped，这里必须同步清空，否则下次
            // cancelPendingAnimation() 会操作已释放的对象。
            m_animation = nullptr;
        });

        m_effect = effect;
        m_effectPage = page;
        m_animation = animation;
        animation->start(QAbstractAnimation::DeleteWhenStopped);
    }

    emit pageChanged(id);
    return true;
}

QWidget *Router::currentPage() const
{
    return m_host ? m_host->currentWidget() : nullptr;
}

} // namespace dsto
