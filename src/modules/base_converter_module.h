#pragma once

#include "core/module.h"

namespace dsto {

/// 进制与位域计算器：进制定制互转、位编辑、位域提取与位运算。
class BaseConverterModule : public Module
{
public:
    QString id() const override { return QStringLiteral("base-converter"); }
    QString title() const override { return QStringLiteral("进制转换"); }
    QString description() const override
    {
        return QStringLiteral("HEX / DEC / OCT / BIN 互转，按位编辑、位域提取与位运算。");
    }
    QString iconName() const override { return QStringLiteral("hash"); }
    int order() const override { return 61; }
    QColor tint() const override { return QColor(0x8B, 0x5C, 0xF6); }
    bool available() const override { return true; }
    QString category() const override { return QStringLiteral("系统工具"); }
    QSize preferredWindowSize() const override { return QSize(1120, 780); }
    QSize minimumWindowSize() const override { return QSize(920, 640); }

    QWidget *createPage(QWidget *parent) override;
};

} // namespace dsto
