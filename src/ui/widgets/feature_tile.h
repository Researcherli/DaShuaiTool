#pragma once

#include "ui/widgets/glass_card.h"

class QLabel;

namespace dsto {

class Module;
class IconButton;

/// 主页功能磁贴：横向紧凑布局，只保留「图标 + 名称 + 状态」。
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
    QLabel *m_status = nullptr;
    IconButton *m_arrow = nullptr;
};

} // namespace dsto
