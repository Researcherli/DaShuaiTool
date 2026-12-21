#pragma once

#include "core/module.h"

namespace dsto {

/// 充电协议模块：USB3 EP3 命令行测试与 VBUS / CC / D+D- 实时波形。
class ChargeProtocolModule : public Module
{
public:
    QString id() const override { return QStringLiteral("charge-protocol"); }
    QString title() const override { return QStringLiteral("充电协议"); }
    QString description() const override
    {
        return QStringLiteral("通过 USB3 控制充电协议板，并实时显示 VBUS、CC1/CC2、D+/D- 电压曲线。");
    }
    QString iconName() const override { return QStringLiteral("zap"); }
    int order() const override { return 72; }
    QColor tint() const override { return QColor(0xF5, 0x9E, 0x0B); }
    bool available() const override { return true; }
    QString category() const override { return QStringLiteral("开发调试"); }
    QSize preferredWindowSize() const override { return QSize(1340, 850); }
    QSize minimumWindowSize() const override { return QSize(1160, 720); }

    QWidget *createPage(QWidget *parent) override;
};

} // namespace dsto
