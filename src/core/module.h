#pragma once

#include <QColor>
#include <QList>
#include <QString>

class QWidget;

namespace dsto {

/// 功能模块契约。
///
/// 这是整个框架的扩展点：以后每新增一个「工具」，只需实现本接口并注册到
/// ModuleRegistry，侧边栏、主页磁贴、路由跳转都会自动出现，无需改动外壳代码。
class Module
{
public:
    virtual ~Module() = default;

    /// 唯一标识，用于路由与持久化
    virtual QString id() const = 0;
    /// 显示名
    virtual QString title() const = 0;
    /// 一句话说明，主页磁贴与占位页会用
    virtual QString description() const = 0;
    /// icons:: 里的图标名
    virtual QString iconName() const = 0;

    /// 排序权重，小的靠前
    virtual int order() const { return 100; }

    /// 磁贴点缀色，无效值时由框架按 id 自动分配
    virtual QColor tint() const { return QColor(); }

    /// 功能是否已经可用。未完成的模块在界面上会打上「规划中」标记
    virtual bool available() const { return false; }

    /// 角标文字，为空则不显示
    virtual QString badge() const { return QString(); }

    /// 是否进入侧边栏
    virtual bool inSidebar() const { return true; }

    /// 是否出现在主页功能磁贴
    virtual bool onHome() const { return true; }

    /// 懒创建页面，所有权交给调用方（通常是路由）
    virtual QWidget *createPage(QWidget *parent) = 0;
};

} // namespace dsto
