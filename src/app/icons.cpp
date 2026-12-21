#include "icons.h"

#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QSvgRenderer>

namespace dsto {
namespace icons {
namespace {

/// 统一的内联图标库：24x24 视图框，描边风格。
const QHash<QString, QString> &table()
{
    static const QHash<QString, QString> kTable = {
        {QStringLiteral("home"), QStringLiteral("<path d=\"M4 10.6 12 4l8 6.6V19a1.6 1.6 0 0 1-1.6 1.6h-3.2v-5.4H8.8v5.4H5.6A1.6 1.6 0 0 1 4 19z\"/>")},
        {QStringLiteral("grid"), QStringLiteral("<rect x=\"3.6\" y=\"3.6\" width=\"7\" height=\"7\" rx=\"2.1\"/><rect x=\"13.4\" y=\"3.6\" width=\"7\" height=\"7\" rx=\"2.1\"/><rect x=\"3.6\" y=\"13.4\" width=\"7\" height=\"7\" rx=\"2.1\"/><rect x=\"13.4\" y=\"13.4\" width=\"7\" height=\"7\" rx=\"2.1\"/>")},
        {QStringLiteral("sliders"), QStringLiteral("<path d=\"M4 7.5h8.4\"/><path d=\"M17.6 7.5H20\"/><circle cx=\"15.1\" cy=\"7.5\" r=\"2.2\"/><path d=\"M4 16.5h3.4\"/><path d=\"M12.6 16.5H20\"/><circle cx=\"10\" cy=\"16.5\" r=\"2.2\"/>")},
        {QStringLiteral("settings"), QStringLiteral("<path d=\"M4 7.5h8.4\"/><path d=\"M17.6 7.5H20\"/><circle cx=\"15.1\" cy=\"7.5\" r=\"2.2\"/><path d=\"M4 16.5h3.4\"/><path d=\"M12.6 16.5H20\"/><circle cx=\"10\" cy=\"16.5\" r=\"2.2\"/>")},
        {QStringLiteral("search"), QStringLiteral("<circle cx=\"11\" cy=\"11\" r=\"6.4\"/><path d=\"m15.8 15.8 4.2 4.2\"/>")},
        {QStringLiteral("sun"), QStringLiteral("<circle cx=\"12\" cy=\"12\" r=\"4.1\"/><path d=\"M12 2.4v2.2M12 19.4v2.2M2.4 12h2.2M19.4 12h2.2M5.2 5.2l1.6 1.6M17.2 17.2l1.6 1.6M18.8 5.2l-1.6 1.6M6.8 17.2l-1.6 1.6\"/>")},
        {QStringLiteral("moon"), QStringLiteral("<path d=\"M20.4 14.3A8.6 8.6 0 0 1 9.7 3.6a8.6 8.6 0 1 0 10.7 10.7z\"/>")},
        {QStringLiteral("monitor"), QStringLiteral("<rect x=\"2.8\" y=\"4.4\" width=\"18.4\" height=\"12.4\" rx=\"2.6\"/><path d=\"M9 20.4h6M12 16.8v3.6\"/>")},
        {QStringLiteral("rocket"), QStringLiteral("<path d=\"M5.5 14.5c-1.1 1.2-1.4 3.4-1.4 5.4 2 0 4.2-.3 5.4-1.4\"/><path d=\"M9 18.5 5.5 15\"/><path d=\"M13 4.2c3.4.4 6.4 3.4 6.8 6.8-2.6 4.4-7.3 7.3-10.6 7.3l-3.5-3.5C5.7 11.5 8.6 6.8 13 4.2z\"/><circle cx=\"14.9\" cy=\"9.1\" r=\"1.7\"/>")},
        {QStringLiteral("folder"), QStringLiteral("<path d=\"M3.4 7.4A2.2 2.2 0 0 1 5.6 5.2h3.5l1.9 2.4h7.4a2.2 2.2 0 0 1 2.2 2.2v7.6a2.2 2.2 0 0 1-2.2 2.2H5.6a2.2 2.2 0 0 1-2.2-2.2z\"/>")},
        {QStringLiteral("file-text"), QStringLiteral("<path d=\"M6.2 3.6h7.3L19 9.1v10.3a1.6 1.6 0 0 1-1.6 1.6H6.2a1.6 1.6 0 0 1-1.6-1.6V5.2a1.6 1.6 0 0 1 1.6-1.6z\"/><path d=\"M13.4 3.6V9.2H19\"/><path d=\"M8.6 13.2h6.4M8.6 16.6h4.4\"/>")},
        {QStringLiteral("camera"), QStringLiteral("<path d=\"M4.6 8.6a2.2 2.2 0 0 1 2.2-2.2h1.9l1.3-2.1h4l1.3 2.1h1.7a2.2 2.2 0 0 1 2.2 2.2v8.8a2.2 2.2 0 0 1-2.2 2.2H6.8a2.2 2.2 0 0 1-2.2-2.2z\"/><circle cx=\"12\" cy=\"12.6\" r=\"3.5\"/>")},
        {QStringLiteral("clipboard"), QStringLiteral("<rect x=\"5.2\" y=\"4.8\" width=\"13.6\" height=\"16\" rx=\"2.4\"/><path d=\"M9.4 4.8V3.6h5.2v1.2\"/><path d=\"M9 11.4h6M9 15h3.8\"/>")},
        {QStringLiteral("cpu"), QStringLiteral("<rect x=\"7.2\" y=\"7.2\" width=\"9.6\" height=\"9.6\" rx=\"2.2\"/><path d=\"M10 2.6v4.6M14 2.6v4.6M10 16.8v4.6M14 16.8v4.6M2.6 10h4.6M2.6 14h4.6M16.8 10h4.6M16.8 14h4.6\"/>")},
        {QStringLiteral("sparkles"), QStringLiteral("<path d=\"M12 3.4l2 5.1 5.1 2-5.1 2-2 5.1-2-5.1-5.1-2 5.1-2z\"/><path d=\"M18.6 15.2l.85 2.15 2.15.85-2.15.85-.85 2.15-.85-2.15-2.15-.85 2.15-.85z\"/>")},
        {QStringLiteral("chevron-right"), QStringLiteral("<path d=\"m9.6 5.8 6.2 6.2-6.2 6.2\"/>")},
        {QStringLiteral("chevron-left"), QStringLiteral("<path d=\"m14.4 5.8-6.2 6.2 6.2 6.2\"/>")},
        {QStringLiteral("hash"), QStringLiteral("<path d=\"M9.5 3.5 7.5 20.5M16.5 3.5l-2 17M4 9h16M3 15h16\"/>")},
        {QStringLiteral("copy"), QStringLiteral("<rect x=\"9\" y=\"9\" width=\"11\" height=\"11\" rx=\"2.5\"/><path d=\"M15.5 9V6.5A2.5 2.5 0 0 0 13 4H6.5A2.5 2.5 0 0 0 4 6.5V13a2.5 2.5 0 0 0 2.5 2.5H9\"/>")},
        {QStringLiteral("arrow-up-right"), QStringLiteral("<path d=\"M7 17 17 7\"/><path d=\"M8.6 7H17v8.4\"/>")},
        {QStringLiteral("bell"), QStringLiteral("<path d=\"M6.2 16.6c1.35-1.35 1.55-2.6 1.55-4.6a4.25 4.25 0 0 1 8.5 0c0 2 .2 3.25 1.55 4.6z\"/><path d=\"M10.1 19.4a2.2 2.2 0 0 0 3.8 0\"/>")},
        {QStringLiteral("layers"), QStringLiteral("<path d=\"m12 3.4 8.6 4.6-8.6 4.6L3.4 8z\"/><path d=\"m3.4 12.4 8.6 4.6 8.6-4.6\"/><path d=\"m3.4 16.4 8.6 4.6 8.6-4.6\"/>")},
        {QStringLiteral("palette"), QStringLiteral("<path d=\"M12 3.4a8.6 8.6 0 1 0 0 17.2c1.5 0 2.1-1 2.1-2 0-.9-.6-1.5-.6-2.3 0-.9.8-1.6 1.8-1.6h1.4a3.1 3.1 0 0 0 3.1-3.1c0-4.8-3.6-8.2-7.8-8.2z\"/><circle cx=\"8.2\" cy=\"9.6\" r=\"1.25\"/><circle cx=\"11.9\" cy=\"7.4\" r=\"1.25\"/><circle cx=\"15.7\" cy=\"9.6\" r=\"1.25\"/>")},
        {QStringLiteral("shield"), QStringLiteral("<path d=\"M12 3.4 19 6.4v5.3c0 4.4-3 7.7-7 9-4-1.3-7-4.6-7-9V6.4z\"/><path d=\"m8.9 12 2.2 2.2 4.2-4.2\"/>")},
        {QStringLiteral("terminal"), QStringLiteral("<rect x=\"3.4\" y=\"4.6\" width=\"17.2\" height=\"14.8\" rx=\"2.6\"/><path d=\"m7.4 10 2.6 2.6-2.6 2.6\"/><path d=\"M12.8 15.2h4\"/>")},
        {QStringLiteral("image"), QStringLiteral("<rect x=\"3.4\" y=\"4.6\" width=\"17.2\" height=\"14.8\" rx=\"2.6\"/><circle cx=\"9\" cy=\"10\" r=\"1.65\"/><path d=\"m4.6 17.4 4.1-4.1a1.7 1.7 0 0 1 2.4 0l2.5 2.5 2-2a1.7 1.7 0 0 1 2.4 0l1.5 1.5\"/>")},
        {QStringLiteral("close"), QStringLiteral("<path d=\"M6.6 6.6 17.4 17.4M17.4 6.6 6.6 17.4\"/>")},
        {QStringLiteral("minimize"), QStringLiteral("<path d=\"M5.4 12h13.2\"/>")},
        {QStringLiteral("maximize"), QStringLiteral("<rect x=\"5.6\" y=\"5.6\" width=\"12.8\" height=\"12.8\" rx=\"2.4\"/>")},
        {QStringLiteral("restore"), QStringLiteral("<rect x=\"4.6\" y=\"7.6\" width=\"11.2\" height=\"11.2\" rx=\"2.1\"/><path d=\"M8.3 7.6V6.1A1.7 1.7 0 0 1 10 4.4h7.9a1.7 1.7 0 0 1 1.7 1.7v7.9a1.7 1.7 0 0 1-1.7 1.7h-1.5\"/>")},
        {QStringLiteral("check"), QStringLiteral("<path d=\"m5.2 12.4 4.6 4.6L18.8 7.6\"/>")},
        {QStringLiteral("plus"), QStringLiteral("<path d=\"M12 5.2v13.6M5.2 12h13.6\"/>")},
        {QStringLiteral("globe"), QStringLiteral("<circle cx=\"12\" cy=\"12\" r=\"8.2\"/><path d=\"M3.8 12h16.4\"/><path d=\"M12 3.8c2.6 2.3 3.9 5.1 3.9 8.2s-1.3 5.9-3.9 8.2c-2.6-2.3-3.9-5.1-3.9-8.2S9.4 6.1 12 3.8z\"/>")},
        {QStringLiteral("clock"), QStringLiteral("<circle cx=\"12\" cy=\"12\" r=\"8.2\"/><path d=\"M12 7.2V12l3.2 2\"/>")},
        {QStringLiteral("zap"), QStringLiteral("<path d=\"M13.4 3.2 5.8 13.4h5.3l-1.5 7.4 7.6-10.2h-5.3z\"/>")},
        {QStringLiteral("activity"), QStringLiteral("<path d=\"M3 12h4l2.6-6.5 4.8 13L17 12h4\"/>")},
        {QStringLiteral("stop"), QStringLiteral("<rect x=\"6.5\" y=\"6.5\" width=\"11\" height=\"11\" rx=\"2\"/>")},
        {QStringLiteral("plug"), QStringLiteral("<path d=\"M9 3.6v4.2M15 3.6v4.2\"/><path d=\"M6.4 7.8h11.2v3.4a5.6 5.6 0 0 1-11.2 0z\"/><path d=\"M12 16.8v3.6\"/>")},
        {QStringLiteral("refresh"), QStringLiteral("<path d=\"M4.6 12a7.4 7.4 0 0 1 12.6-5.2\"/><path d=\"M17.6 3.4v3.8h-3.8\"/><path d=\"M19.4 12a7.4 7.4 0 0 1-12.6 5.2\"/><path d=\"M6.4 20.6v-3.8h3.8\"/>")},
        {QStringLiteral("download"), QStringLiteral("<path d=\"M12 3.8v10.6\"/><path d=\"m7.6 10.2 4.4 4.4 4.4-4.4\"/><path d=\"M5 20h14\"/>")},
        {QStringLiteral("external"), QStringLiteral("<path d=\"M14 4h6v6\"/><path d=\"M20 4 11 13\"/><path d=\"M18 14v5a1.5 1.5 0 0 1-1.5 1.5h-11A1.5 1.5 0 0 1 4 19V8a1.5 1.5 0 0 1 1.5-1.5H10\"/>")},
        {QStringLiteral("box"), QStringLiteral("<path d=\"m12 3.4 8.4 4.4v8.4L12 20.6 3.6 16.2V7.8z\"/><path d=\"m3.6 7.8 8.4 4.4 8.4-4.4\"/><path d=\"M12 12.2v8.4\"/>")},
        {QStringLiteral("wand"), QStringLiteral("<path d=\"m4.4 19.6 12.2-12.2\"/><path d=\"m14.8 3.6 1.1 2.6 2.6 1.1-2.6 1.1-1.1 2.6-1.1-2.6-2.6-1.1 2.6-1.1z\"/>")},
        {QStringLiteral("logo"), QStringLiteral("<path d=\"M12 3.2c4.6 0 8.4 3.6 8.4 8.1 0 5.3-4.3 9.5-9.5 9.5\"/><path d=\"M12 3.2c-4.6 0-8.4 3.6-8.4 8.1 0 5.3 4.3 9.5 9.5 9.5\"/><circle cx=\"12\" cy=\"11.3\" r=\"3.1\"/>")},
    };
    return kTable;
}

QHash<QString, QIcon> &cache()
{
    static QHash<QString, QIcon> c;
    return c;
}

QByteArray document(const QString &body, const QColor &color)
{
    const QString svg = QStringLiteral(
                            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" "
                            "viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"%1\" stroke-width=\"1.7\" "
                            "stroke-linecap=\"round\" stroke-linejoin=\"round\">%2</svg>")
                            .arg(color.name(QColor::HexRgb), body);
    return svg.toUtf8();
}

} // namespace

bool has(const QString &name)
{
    return table().contains(name);
}

QPixmap pixmap(const QString &name, const QColor &color, int size)
{
    const QString key = name + QLatin1Char('|') + color.name(QColor::HexArgb) + QLatin1Char('|')
                        + QString::number(size);

    if (const QIcon cached = cache().value(key); !cached.isNull()) {
        const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
        return cached.pixmap(QSize(qRound(size * dpr), qRound(size * dpr)));
    }

    const QString body = table().value(name);
    if (body.isEmpty())
        return {};

    QSvgRenderer renderer(document(body, color));
    if (!renderer.isValid())
        return {};

    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
    const int px = qMax(1, qRound(size * dpr));

    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(dpr);

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&painter, QRectF(0, 0, size, size));
    painter.end();

    cache().insert(key, QIcon(pm));
    return pm;
}

QIcon icon(const QString &name, const QColor &color, int size)
{
    const QString key = name + QLatin1Char('|') + color.name(QColor::HexArgb) + QLatin1Char('|')
                        + QString::number(size);
    if (const QIcon cached = cache().value(key); !cached.isNull())
        return cached;

    const QString body = table().value(name);
    if (body.isEmpty())
        return {};

    QSvgRenderer renderer(document(body, color));
    if (!renderer.isValid())
        return {};

    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
    const int px = qMax(1, qRound(size * dpr));

    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(dpr);

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&painter, QRectF(0, 0, size, size));
    painter.end();

    const QIcon result(pm);
    cache().insert(key, result);
    return result;
}

} // namespace icons
} // namespace dsto
