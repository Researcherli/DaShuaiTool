#pragma once

#include "core/module.h"

namespace dsto {

/// 串口助手：参数条 + 接收区 + 发送区，支持 HEX 与时间戳。
class SerialModule : public Module
{
public:
    QString id() const override { return QStringLiteral("serial"); }
    QString title() const override { return QStringLiteral("串口助手"); }
    QString description() const override
    {
        return QStringLiteral("串口收发、HEX 显示与时间戳，一个页面完成设备调试。");
    }
    QString iconName() const override { return QStringLiteral("terminal"); }
    int order() const override { return 71; }
    QColor tint() const override { return QColor(0x0E, 0xA5, 0xE9); }
    bool available() const override { return true; }
    QString category() const override { return QStringLiteral("开发调试"); }
    QSize preferredWindowSize() const override { return QSize(1240, 800); }
    QSize minimumWindowSize() const override { return QSize(960, 630); }

    QWidget *createPage(QWidget *parent) override;
};

} // namespace dsto
