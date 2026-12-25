#pragma once

#include <QColor>
#include <QList>
#include <QSize>
#include <QString>

class QWidget;

namespace dsto {

/// 模块页面可选实现的独占资源生命周期接口。
///
/// 路由器缓存页面而不析构，若页面持有串口等独占设备，仅靠隐藏页面不会释放设备。
/// 外壳在离开模块路由（返回主页、切换模块、进入设置、关闭窗口）前调用本接口。
class ModulePageSession
{
public:
    virtual ~ModulePageSession() = default;

    /// 释放本页占用的独占资源。若正在执行不可硬断的任务（如刷机升级），
    /// 填写拒绝原因并返回 false，外壳将取消本次离开操作。
    virtual bool releaseForLeave(QString *reason = nullptr) = 0;
};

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

    /// 侧栏 / 主页卡片上的分类标题
    virtual QString category() const { return QStringLiteral("工具"); }

    /// 功能页建议尺寸与最小尺寸
    virtual QSize preferredWindowSize() const { return QSize(1180, 780); }
    virtual QSize minimumWindowSize() const { return QSize(960, 620); }

    /// 懒创建页面，所有权交给调用方（主窗口路由页面容器）
    virtual QWidget *createPage(QWidget *parent) = 0;
};

} // namespace dsto
