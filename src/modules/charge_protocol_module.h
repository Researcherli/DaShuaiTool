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
        return QStringLiteral("支持 TFCP / VOOC / SVOOC 等快充诱骗、参数调节、自定义命令与实时电压波形。");
    }
    QString iconName() const override { return QStringLiteral("zap"); }
    int order() const override { return 72; }
    QColor tint() const override { return QColor(0xF5, 0x9E, 0x0B); }
    bool available() const override { return true; }
    QString category() const override { return QStringLiteral("开发调试"); }
    QSize preferredWindowSize() const override { return QSize(1340, 850); }
    QSize minimumWindowSize() const override { return QSize(1100, 720); }

    QWidget *createPage(QWidget *parent) override;
};

} // namespace dsto
