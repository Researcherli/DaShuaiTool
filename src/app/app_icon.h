#pragma once

#include <QPixmap>

namespace dsto {

/// 渲染应用图标：圆角渐变底 + 白色环形 + 中心圆点。
/// 桌面快捷方式、exe 图标、安装器都用同一套视觉。
QPixmap renderAppIcon(int size);

} // namespace dsto
