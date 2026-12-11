#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

namespace dsto {
namespace icons {

/// 取图标资源是否存在
bool has(const QString &name);

/// 渲染指定颜色的图标（带缓存）
QPixmap pixmap(const QString &name, const QColor &color, int size = 20);

/// 渲染成 QIcon，便于直接赋给 Qt 原生控件
QIcon icon(const QString &name, const QColor &color, int size = 20);

} // namespace icons
} // namespace dsto
