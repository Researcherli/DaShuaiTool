#pragma once

#include "core/module.h"

namespace dsto {

/// 逻辑时序模块：浏览文件夹中的 TXT/CSV，绘制数字时序并悬停自动测量。
class LogicTimingModule : public Module
{
public:
    QString id() const override { return QStringLiteral("logic-timing"); }
    QString title() const override { return QStringLiteral("逻辑时序"); }
    QString description() const override
    {
        return QStringLiteral("按文件夹快速切换逻辑分析仪 TXT/CSV，绘制数字时序并自动测量脉宽、周期、占空比和频率。");
    }
    QString iconName() const override { return QStringLiteral("activity"); }
    int order() const override { return 74; }
    QColor tint() const override { return QColor(0x38, 0xBD, 0xF8); }
    bool available() const override { return true; }
    QString category() const override { return QStringLiteral("开发调试"); }
    QSize preferredWindowSize() const override { return QSize(1520, 900); }
    QSize minimumWindowSize() const override { return QSize(1180, 720); }

    QWidget *createPage(QWidget *parent) override;
};

} // namespace dsto