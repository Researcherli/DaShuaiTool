#include "search_field.h"

#include "app/icons.h"
#include "app/theme.h"

#include <QEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>

namespace dsto {

SearchField::SearchField(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(38);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    m_edit = new QLineEdit(this);
    m_edit->setFrame(false);
    m_edit->setStyleSheet(QStringLiteral("QLineEdit { background: transparent; border: none; padding: 0; }"));
    m_edit->setFont(uiFont(13));
    m_edit->installEventFilter(this);

    connect(m_edit, &QLineEdit::textChanged, this, &SearchField::textChanged);
    connect(m_edit, &QLineEdit::returnPressed, this, [this]() { emit submitted(m_edit->text()); });
    connect(&Theme::instance(), &Theme::changed, this, [this]() {
        refreshPalette();
        update();
    });

    refreshPalette();
}

void SearchField::setPlaceholder(const QString &text)
{
    m_edit->setPlaceholderText(text);
}

QString SearchField::text() const
{
    return m_edit->text();
}

QSize SearchField::sizeHint() const
{
    return {260, 38};
}

void SearchField::refreshPalette()
{
    const Palette &palette = Theme::instance().palette();
    QPalette editPalette = m_edit->palette();
    editPalette.setColor(QPalette::Text, palette.text);
    editPalette.setColor(QPalette::Highlight, palette.accent);
    editPalette.setColor(QPalette::HighlightedText, palette.onAccent);
    editPalette.setColor(QPalette::PlaceholderText, palette.textFaint);
    m_edit->setPalette(editPalette);
}

void SearchField::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    m_edit->setGeometry(38, 0, qMax(0, width() - 38 - 12), height());
}

void SearchField::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = box.height() / 2.0;

    QPainterPath path;
    path.addRoundedRect(box, radius, radius);

    QColor background = palette.surface;
    if (m_focused)
        background = palette.surfaceRaised;

    painter.fillPath(path, background);

    const QColor borderColor =
        m_focused ? Theme::withAlpha(palette.accent, 0.55) : palette.border;
    painter.setPen(QPen(borderColor, 1.0));
    painter.drawPath(path);

    const QPixmap magnifier =
        icons::pixmap(QStringLiteral("search"), m_focused ? palette.accent : palette.textFaint, 16);
    if (!magnifier.isNull()) {
        const QSize logical = magnifier.deviceIndependentSize().toSize();
        painter.drawPixmap(QPoint(14, (height() - logical.height()) / 2), magnifier);
    }
}

bool SearchField::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit) {
        if (event->type() == QEvent::FocusIn) {
            m_focused = true;
            update();
        } else if (event->type() == QEvent::FocusOut) {
            m_focused = false;
            update();
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace dsto
