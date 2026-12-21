#pragma once

#include "core/module.h"

namespace dsto {

/// 设备升级模块：按 code18 协议通过串口升级 JCID 设备固件。
class DeviceUpgradeModule : public Module
{
public:
    QString id() const override { return QStringLiteral("device-upgrade"); }
    QString title() const override { return QStringLiteral("设备升级"); }
    QString description() const override
    {
        return QStringLiteral("通过串口升级 JCID/CH32H417 设备固件，支持双核 OTA 包与升级后版本校验。");
    }
    QString iconName() const override { return QStringLiteral("rocket"); }
    int order() const override { return 73; }
    QColor tint() const override { return QColor(0x10, 0xB9, 0x81); }
    bool available() const override { return true; }
    QString category() const override { return QStringLiteral("开发调试"); }
    QSize preferredWindowSize() const override { return QSize(1240, 830); }
    QSize minimumWindowSize() const override { return QSize(1080, 740); }

    QWidget *createPage(QWidget *parent) override;
};

} // namespace dsto
