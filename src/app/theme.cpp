#include "theme.h"

#include "core/settings_store.h"

#include <QApplication>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QStyleHints>
#include <QWidget>

namespace dsto {

namespace {

QString cssColor(const QColor &c)
{
    if (c.alpha() >= 255)
        return c.name(QColor::HexRgb);
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(c.alpha());
}

const QColor kWhite = QColor(0xFF, 0xFF, 0xFF);
const QColor kInk = QColor(0x0F, 0x17, 0x2A);

} // namespace

Theme::Theme()
{
    m_metrics = Metrics{};
    loadFontSettings();

    // 恢复上次选择的外观
    const QString saved = SettingsStore::instance().string(QStringLiteral("appearance/mode"),
                                                           QStringLiteral("system"));
    if (saved == QStringLiteral("light"))
        m_mode = Mode::Light;
    else if (saved == QStringLiteral("dark"))
        m_mode = Mode::Dark;
    else
        m_mode = Mode::System;

    if (qApp) {
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
                [this](Qt::ColorScheme) {
                    if (m_mode == Mode::System)
                        resolve();
                });
    }

    resolve();
}

Theme &Theme::instance()
{
    static Theme theme;
    return theme;
}

void Theme::setMode(Mode mode)
{
    if (m_mode == mode)
        return;

    m_mode = mode;

    const QString key = mode == Mode::Light ? QStringLiteral("light")
                        : mode == Mode::Dark ? QStringLiteral("dark")
                                             : QStringLiteral("system");
    SettingsStore::instance().setString(QStringLiteral("appearance/mode"), key);

    const bool before = m_dark;
    resolve();

    // 模式变了但实际明暗没变（例如系统模式恰好等于当前配色），仍要通知界面刷新选中态
    if (before == m_dark)
        emit changed();
}

void Theme::resolve()
{
    bool dark = true;
    switch (m_mode) {
    case Mode::Light:
        dark = false;
        break;
    case Mode::Dark:
        dark = true;
        break;
    case Mode::System: {
        const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
        dark = scheme != Qt::ColorScheme::Light;
        break;
    }
    }

    if (dark == m_dark && m_palette.window.isValid())
        return;

    m_dark = dark;
    rebuildPalette(dark);

    if (qApp) {
        if (auto *application = qobject_cast<QApplication *>(QCoreApplication::instance()))
            application->setStyleSheet(styleSheet());
    }

    emit changed();
}

void Theme::rebuildPalette(bool dark)
{
    Palette p;

    if (dark) {
        p.window = QColor(0x0B, 0x0D, 0x12);
        p.windowAlt = QColor(0x0F, 0x12, 0x19);
        p.surface = withAlpha(kWhite, 0.045);
        p.surfaceRaised = withAlpha(kWhite, 0.075);
        p.surfaceSunken = withAlpha(QColor(0, 0, 0), 0.22);
        p.border = withAlpha(kWhite, 0.075);
        p.borderStrong = withAlpha(kWhite, 0.14);
        p.text = QColor(0xEE, 0xF0, 0xF6);
        p.textMuted = QColor(0xB2, 0xBC, 0xCD);
        p.textFaint = QColor(0x93, 0x9E, 0xB0);
        p.accent = QColor(0x38, 0xBD, 0xF8);
        p.accentHover = QColor(0x5F, 0xCE, 0xFB);
        p.accentPressed = QColor(0x0E, 0xA5, 0xE9);
        p.accentSoft = withAlpha(p.accent, 0.16);
        p.onAccent = QColor(0x06, 0x2B, 0x40);
        p.glowA = withAlpha(QColor(0x4F, 0x46, 0xE5), 0.30);
        p.glowB = withAlpha(QColor(0x06, 0xB6, 0xD4), 0.16);
        p.glowC = withAlpha(QColor(0xA8, 0x55, 0xF7), 0.17);
        p.success = QColor(0x3E, 0xD9, 0xA0);
        p.warning = QColor(0xF6, 0xB8, 0x4C);
        p.danger = QColor(0xFF, 0x6B, 0x6B);
        p.shadow = withAlpha(QColor(0, 0, 0), 0.55);
    } else {
        p.window = QColor(0xF7, 0xFA, 0xFF);
        p.windowAlt = QColor(0xEC, 0xF4, 0xFF);
        p.surface = withAlpha(kWhite, 0.80);
        p.surfaceRaised = withAlpha(kWhite, 0.96);
        p.surfaceSunken = withAlpha(kInk, 0.045);
        p.border = withAlpha(kInk, 0.075);
        p.borderStrong = withAlpha(kInk, 0.14);
        p.text = QColor(0x0F, 0x1A, 0x2E);
        p.textMuted = QColor(0x3E, 0x4D, 0x63);
        p.textFaint = QColor(0x63, 0x72, 0x87);
        p.accent = QColor(0x0E, 0xA5, 0xE9);
        p.accentHover = QColor(0x38, 0xBD, 0xF8);
        p.accentPressed = QColor(0x02, 0x84, 0xC7);
        p.accentSoft = withAlpha(p.accent, 0.12);
        p.onAccent = kWhite;
        p.glowA = withAlpha(QColor(0x38, 0xBD, 0xF8), 0.17);
        p.glowB = withAlpha(QColor(0x7D, 0xD3, 0xFC), 0.13);
        p.glowC = withAlpha(QColor(0x93, 0xC5, 0xFD), 0.15);
        p.success = QColor(0x0E, 0x9F, 0x6E);
        p.warning = QColor(0xD9, 0x7A, 0x00);
        p.danger = QColor(0xE1, 0x3D, 0x48);
        p.shadow = withAlpha(QColor(0x64, 0x74, 0x8B), 0.20);
    }

    m_palette = p;
}

QString Theme::styleSheet() const
{
    const Palette &p = m_palette;
    const Metrics &m = m_metrics;

    QString s;
    s.reserve(2600);

    // 不设置全局 QWidget 的 color，避免覆盖各控件自己维护的调色板
    s += QStringLiteral(
             "QToolTip { background-color: %2; color: %1; border: 1px solid %3;"
             " border-radius: 8px; padding: 6px 10px; }\n")
             .arg(cssColor(p.text), cssColor(p.surfaceRaised), cssColor(p.border));

    // 滚动条：细、圆角、悬浮加深
    s += QStringLiteral(
             "QScrollBar:vertical { background: transparent; width: 10px; margin: 2px 2px 2px 0; }"
             "QScrollBar::handle:vertical { background: %1; border-radius: 3px; min-height: 40px;"
             " margin: 0 2px; }"
             "QScrollBar::handle:vertical:hover { background: %2; }"
             "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
             "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
             "QScrollBar:horizontal { background: transparent; height: 10px; margin: 0 2px 2px 2px; }"
             "QScrollBar::handle:horizontal { background: %1; border-radius: 3px; min-width: 40px;"
             " margin: 2px 0; }"
             "QScrollBar::handle:horizontal:hover { background: %2; }"
             "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
             "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }\n")
             .arg(cssColor(p.borderStrong), cssColor(p.textFaint));

    // 滚动容器保持透传，让背景光斑透出来
    s += QStringLiteral(
             "QScrollArea, QScrollArea > QWidget, QScrollArea > QWidget > QWidget {"
             " background: transparent; border: none; }\n");

    // 菜单
    s += QStringLiteral(
             "QMenu { background-color: %1; border: 1px solid %2; border-radius: %3px; padding: 6px; }\n"
             "QMenu::item { padding: 7px 18px 7px 14px; border-radius: 7px; color: %4; }\n"
             "QMenu::item:selected { background-color: %5; color: %4; }\n"
             "QMenu::separator { height: 1px; background: %2; margin: 5px 8px; }\n")
             .arg(cssColor(p.surfaceRaised),
                  cssColor(p.border),
                  QString::number(m.radiusControl),
                  cssColor(p.text),
                  cssColor(p.accentSoft));

    return s;
}

QStringList Theme::fontFamilies() const
{
    QStringList families;
    if (!m_fontFamily.isEmpty())
        families << m_fontFamily;

    static const QStringList fallbacks = {
        QStringLiteral("JetBrains Mono"),
        QStringLiteral("Sarasa Mono SC"),
        QStringLiteral("Cascadia Mono"),
        QStringLiteral("Consolas"),
        QStringLiteral("Microsoft YaHei UI"),
    };

    for (const QString &fallback : fallbacks) {
        if (!families.contains(fallback, Qt::CaseInsensitive))
            families << fallback;
    }
    return families;
}

QStringList Theme::availableFamilies()
{
    static const QStringList candidates = {
        QStringLiteral("Microsoft YaHei UI"),
        QStringLiteral("JetBrains Mono"),
        QStringLiteral("Sarasa Mono SC"),
        QStringLiteral("Cascadia Code"),
        QStringLiteral("Consolas"),
        QStringLiteral("Segoe UI"),
    };

    const QStringList installed = QFontDatabase::families();
    QStringList result;
    for (const QString &family : candidates) {
        if (installed.contains(family, Qt::CaseInsensitive))
            result << family;
    }
    return result;
}

void Theme::loadFontSettings()
{
    m_fontFamily = SettingsStore::instance().string(QStringLiteral("appearance/fontFamily"));
    m_fontScale = SettingsStore::instance()
                      .string(QStringLiteral("appearance/fontScale"), QStringLiteral("1.0"))
                      .toDouble();
    if (m_fontScale < 0.85 || m_fontScale > 1.30)
        m_fontScale = 1.0;
    m_appliedScale = m_fontScale;
}

void Theme::setFontFamily(const QString &family)
{
    if (m_fontFamily == family)
        return;

    m_fontFamily = family;
    SettingsStore::instance().setString(QStringLiteral("appearance/fontFamily"), family);
    applyFontToWidgets(true, false);
    emit fontChanged();
}

void Theme::setFontScale(qreal scale)
{
    const qreal next = qBound(0.85, scale, 1.30);
    if (qFuzzyCompare(m_fontScale, next))
        return;

    m_fontScale = next;
    SettingsStore::instance().setString(QStringLiteral("appearance/fontScale"),
                                        QString::number(m_fontScale, 'f', 2));
    applyFontToWidgets(false, true);
    emit fontChanged();
}

void Theme::applyFontToWidgets(bool family, bool scale)
{
    if (!qApp)
        return;

    if (family) {
        const QStringList families = fontFamilies();
        const QList<QWidget *> widgets = QApplication::allWidgets();
        for (QWidget *widget : widgets) {
            QFont font = widget->font();
            font.setFamilies(families);
            widget->setFont(font);
        }
    }

    if (scale) {
        const qreal ratio = m_fontScale / m_appliedScale;
        if (!qFuzzyCompare(ratio, 1.0)) {
            const QList<QWidget *> widgets = QApplication::allWidgets();
            for (QWidget *widget : widgets) {
                QFont font = widget->font();
                const int pixelSize = font.pixelSize();
                if (pixelSize > 0)
                    font.setPixelSize(qMax(9, qRound(pixelSize * ratio)));
                widget->setFont(font);
            }
        }
        m_appliedScale = m_fontScale;
    }

    qApp->setFont(uiFont(13));
}

QString Theme::modeName(Mode mode)
{
    switch (mode) {
    case Mode::Light:
        return QStringLiteral("浅色");
    case Mode::Dark:
        return QStringLiteral("深色");
    case Mode::System:
    default:
        return QStringLiteral("跟随系统");
    }
}

QColor Theme::withAlpha(const QColor &c, qreal factor)
{
    QColor out = c;
    out.setAlphaF(qBound(0.0, factor, 1.0));
    return out;
}

QColor Theme::blend(const QColor &a, const QColor &b, qreal t)
{
    const qreal k = qBound(0.0, t, 1.0);
    return QColor(qRound(a.red() + (b.red() - a.red()) * k),
                  qRound(a.green() + (b.green() - a.green()) * k),
                  qRound(a.blue() + (b.blue() - a.blue()) * k),
                  qRound(a.alpha() + (b.alpha() - a.alpha()) * k));
}

QFont uiFont(int pixelSize, QFont::Weight weight)
{
    // 系统只保留 Regular / Bold 两个字重，所有半粗统一走 Bold，避免合成伪粗体
    if (weight > QFont::Normal)
        weight = QFont::Bold;

    const Theme &theme = Theme::instance();

    QFont f;
    f.setFamilies(theme.fontFamilies());
    f.setPixelSize(qMax(9, qRound(pixelSize * theme.fontScale())));
    f.setWeight(weight);
    f.setStyleStrategy(QFont::PreferAntialias);
    return f;
}

} // namespace dsto
