#pragma once

#include "core/module.h"

namespace dsto {

/// 双路电压采集模块（CH32H417 PC4/PC5 高速同步采集 + USB3.0 示波器显示）
class SbqDaqModule : public Module
{
public:
    QString id() const override { return QStringLiteral("sbq-daq"); }
    QString title() const override { return QStringLiteral("双路电压采集"); }
    QString description() const override
    {
        return QStringLiteral("CH32H417 PC4/PC5 双通道同步采样，确认开始后连续检测（默认 10 秒），USB3.0 上传实时波形并自动保存原始数据。");
    }
    QString iconName() const override { return QStringLiteral("activity"); }
    int order() const override { return 73; }
    QColor tint() const override { return QColor(0x1E, 0x88, 0xFF); }
    bool available() const override { return true; }
    QString category() const override { return QStringLiteral("开发调试"); }
    QSize preferredWindowSize() const override { return QSize(1480, 920); }
    QSize minimumWindowSize() const override { return QSize(900, 580); }

    QWidget *createPage(QWidget *parent) override;
};

} // namespace dsto
