#pragma once

#include "ui/widgets/glass_card.h"

class QLabel;

namespace dsto {

class Module;

/// 主页模块卡片：图标徽章 + 标题 + 分类 + 说明，点击进入对应功能视图。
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
    QLabel *m_category = nullptr;
    QLabel *m_arrow = nullptr;
};

} // namespace dsto
