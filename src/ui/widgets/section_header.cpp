#include "section_header.h"

#include "app/theme.h"

#include <QHBoxLayout>
#include <QLabel>

namespace dsto {

SectionHeader::SectionHeader(const QString &title, const QString &subtitle, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(2, 0, 2, 0);
    layout->setSpacing(10);

    m_title = new QLabel(title, this);
    m_title->setFont(uiFont(15, QFont::DemiBold));
    layout->addWidget(m_title);

    if (!subtitle.isEmpty()) {
        m_subtitle = new QLabel(subtitle, this);
        m_subtitle->setFont(uiFont(12));
        layout->addWidget(m_subtitle);
    }

    layout->addStretch(1);

    m_actions = new QHBoxLayout;
    m_actions->setContentsMargins(0, 0, 0, 0);
    m_actions->setSpacing(8);
    layout->addLayout(m_actions);

    connect(&Theme::instance(), &Theme::changed, this, &SectionHeader::refreshPalette);
    refreshPalette();
}

void SectionHeader::setTitle(const QString &title)
{
    m_title->setText(title);
}

void SectionHeader::setSubtitle(const QString &subtitle)
{
    if (!m_subtitle) {
        if (subtitle.isEmpty())
            return;
        m_subtitle = new QLabel(this);
        m_subtitle->setFont(uiFont(12));
        auto *layout = qobject_cast<QHBoxLayout *>(this->layout());
        if (layout)
            layout->insertWidget(1, m_subtitle);
    }

    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
}

void SectionHeader::refreshPalette()
{
    const Palette &palette = Theme::instance().palette();

    QPalette titlePalette = m_title->palette();
    titlePalette.setColor(QPalette::WindowText, palette.text);
    m_title->setPalette(titlePalette);

    if (m_subtitle) {
        QPalette subtitlePalette = m_subtitle->palette();
        subtitlePalette.setColor(QPalette::WindowText, palette.textFaint);
        m_subtitle->setPalette(subtitlePalette);
    }
}

} // namespace dsto
