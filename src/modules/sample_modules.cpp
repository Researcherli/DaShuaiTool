#include "sample_modules.h"

#include "core/module.h"
#include "core/module_registry.h"

#include <QColor>
#include <QString>
#include <QWidget>

#include <memory>
#include <utility>

namespace dsto {
namespace {

/// 只提供元数据的占位模块：createPage 返回空，由外壳回退到统一占位页。
class MetadataModule : public Module
{
public:
    MetadataModule(QString id, QString title, QString description, QString iconName, int order,
                   QColor tint)
        : m_id(std::move(id))
        , m_title(std::move(title))
        , m_description(std::move(description))
        , m_iconName(std::move(iconName))
        , m_order(order)
        , m_tint(std::move(tint))
    {
    }

    QString id() const override { return m_id; }
    QString title() const override { return m_title; }
    QString description() const override { return m_description; }
    QString iconName() const override { return m_iconName; }
    int order() const override { return m_order; }
    QColor tint() const override { return m_tint; }
    bool available() const override { return false; }
    QString badge() const override { return QStringLiteral("规划中"); }

    QWidget *createPage(QWidget *) override { return nullptr; }

private:
    QString m_id;
    QString m_title;
    QString m_description;
    QString m_iconName;
    int m_order = 100;
    QColor m_tint;
};

} // namespace

void registerSampleModules()
{
    ModuleRegistry &registry = ModuleRegistry::instance();

    registry.add(std::make_unique<MetadataModule>(
        QStringLiteral("quick-launch"), QStringLiteral("快捷启动"),
        QStringLiteral("把常用的程序、脚本和网址收进一个入口，随手唤起。"),
        QStringLiteral("rocket"), 10, QColor(0x25, 0x63, 0xEB)));

    registry.add(std::make_unique<MetadataModule>(
        QStringLiteral("file-organizer"), QStringLiteral("文件整理"),
        QStringLiteral("按规则批量归类下载目录与桌面文件，清理重复与残留。"),
        QStringLiteral("folder"), 20, QColor(0x3B, 0x82, 0xF6)));

    registry.add(std::make_unique<MetadataModule>(
        QStringLiteral("text-tools"), QStringLiteral("文本处理"),
        QStringLiteral("批量替换、去重、大小写转换与编码修复，一次处理多份文本。"),
        QStringLiteral("file-text"), 30, QColor(0x4F, 0x9C, 0xF9)));

    registry.add(std::make_unique<MetadataModule>(
        QStringLiteral("screenshot"), QStringLiteral("截图标注"),
        QStringLiteral("区域截图、滚动长图与即时标注，完成后直接复制到剪贴板。"),
        QStringLiteral("camera"), 40, QColor(0x0E, 0xA5, 0xE9)));

    registry.add(std::make_unique<MetadataModule>(
        QStringLiteral("clipboard"), QStringLiteral("剪贴板历史"),
        QStringLiteral("记录最近复制的内容，支持搜索、收藏与一键回填。"),
        QStringLiteral("clipboard"), 50, QColor(0x22, 0xC3, 0xE6)));

    registry.add(std::make_unique<MetadataModule>(
        QStringLiteral("system-info"), QStringLiteral("系统信息"),
        QStringLiteral("查看硬件占用、磁盘空间与开机启动项，快速定位卡顿来源。"),
        QStringLiteral("cpu"), 60, QColor(0x38, 0xBD, 0xF8)));
}

} // namespace dsto
