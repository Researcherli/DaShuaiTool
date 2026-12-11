#pragma once

#include <QColor>
#include <QFont>
#include <QObject>
#include <QString>

namespace dsto {

/// 设计令牌：颜色。
/// 所有自绘控件只从这里取色，切换主题时整体重绘即可换肤。
struct Palette
{
    QColor window;        ///< 窗口最底层颜色
    QColor windowAlt;     ///< 次级底色（侧栏等）
    QColor surface;       ///< 一级卡片
    QColor surfaceRaised; ///< 悬浮 / 二级卡片
    QColor surfaceSunken; ///< 凹陷区域（搜索框、输入框）
    QColor border;        ///< 常规描边
    QColor borderStrong;  ///< 强调描边
    QColor text;          ///< 主文字
    QColor textMuted;     ///< 次级文字
    QColor textFaint;     ///< 弱化文字
    QColor accent;        ///< 主题强调色
    QColor accentHover;
    QColor accentPressed;
    QColor accentSoft;    ///< 强调色低透明度铺底
    QColor onAccent;      ///< 强调色上的文字
    QColor glowA;         ///< 背景光斑 1
    QColor glowB;         ///< 背景光斑 2
    QColor glowC;         ///< 背景光斑 3
    QColor success;
    QColor warning;
    QColor danger;
    QColor shadow;        ///< 投影颜色
};

/// 设计令牌：尺寸与间距。
struct Metrics
{
    int radiusWindow = 14;
    int radiusCard = 18;
    int radiusControl = 11;
    int radiusSm = 8;
    int sidebarWidth = 238;
    int titleBarHeight = 58;
    int pagePadding = 28;
    int gapXs = 6;
    int gapSm = 10;
    int gap = 16;
    int gapLg = 24;
    int gapXl = 34;
};

/// 全局主题管理：解析明暗、广播变更、生成 QSS。
class Theme : public QObject
{
    Q_OBJECT

public:
    enum class Mode {
        System, ///< 跟随系统
        Light,
        Dark
    };
    Q_ENUM(Mode)

    static Theme &instance();

    void setMode(Mode mode);
    Mode mode() const { return m_mode; }

    /// 当前实际生效的是否为深色
    bool isDark() const { return m_dark; }

    const Palette &palette() const { return m_palette; }
    const Metrics &metrics() const { return m_metrics; }

    /// 字体：空字符串表示使用默认字体链
    QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString &family);

    /// 字号缩放，1.0 为基准
    qreal fontScale() const { return m_fontScale; }
    void setFontScale(qreal scale);

    /// 完整字体链：用户选择的字体优先，其余作为回退
    QStringList fontFamilies() const;

    /// 系统里实际存在、可作为选项的字体
    static QStringList availableFamilies();

    /// 全局 QSS（滚动条、菜单、提示等公共控件）
    QString styleSheet() const;

    /// 主题模式的中文名，用于设置界面
    static QString modeName(Mode mode);

    static QColor withAlpha(const QColor &c, qreal factor);
    static QColor blend(const QColor &a, const QColor &b, qreal t);

signals:
    void changed();
    void fontChanged();

private:
    Theme();
    void resolve();
    void rebuildPalette(bool dark);
    void applyFontToWidgets(bool family, bool scale);
    void loadFontSettings();

    Palette m_palette;
    Metrics m_metrics;
    Mode m_mode = Mode::System;
    bool m_dark = true;

    QString m_fontFamily;
    qreal m_fontScale = 1.0;
    qreal m_appliedScale = 1.0;
};

/// 统一的字体构造：像素字号 + 字重，带回退字体链。
QFont uiFont(int pixelSize, QFont::Weight weight = QFont::Normal);

} // namespace dsto
