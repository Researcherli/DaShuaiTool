#pragma once

#include "ui/widgets/glass_card.h"

class QLabel;

namespace dsto {

class Module;

/// 主页功能方块：正方形卡片，上方图标、下方名称。
/// 由 Module 数据驱动，新增模块会自动出现在主页。
class FeatureTile : public GlassCard
{
    Q_OBJECT

public:
    explicit FeatureTile(Module *module, QWidget *parent = nullptr);

    Module *module() const { return m_module; }

signals:
    void activated(const QString &moduleId);

private:
    void refreshTheme();

    Module *m_module = nullptr;
    QWidget *m_iconTile = nullptr;
    QLabel *m_title = nullptr;
};

} // namespace dsto
