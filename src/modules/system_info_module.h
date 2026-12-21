#pragma once

#include "core/module.h"

namespace dsto {

/// 系统信息模块：读取 CPU / 内存 / 磁盘 / 硬件与启动项。
class SystemInfoModule : public Module
{
public:
    QString id() const override { return QStringLiteral("system-info"); }
    QString title() const override { return QStringLiteral("系统信息"); }
    QString description() const override
    {
        return QStringLiteral("实时查看 CPU 与内存占用、磁盘空间、硬件配置与开机启动项。");
    }
    QString iconName() const override { return QStringLiteral("cpu"); }
    int order() const override { return 60; }
    QColor tint() const override { return QColor(0x38, 0xBD, 0xF8); }
    bool available() const override { return true; }
    QString category() const override { return QStringLiteral("系统工具"); }
    QSize preferredWindowSize() const override { return QSize(1140, 780); }
    QSize minimumWindowSize() const override { return QSize(920, 620); }

    QWidget *createPage(QWidget *parent) override;
};

} // namespace dsto
