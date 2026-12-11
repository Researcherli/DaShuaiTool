#pragma once

#include <QList>
#include <QString>

#include <memory>
#include <vector>

namespace dsto {

class Module;

/// 模块注册表。启动时登记，运行时按 order 排序读取。
class ModuleRegistry
{
public:
    static ModuleRegistry &instance();

    void add(std::unique_ptr<Module> module);

    /// 按 order 升序排列的全部模块
    const QList<Module *> &all() const { return m_sorted; }

    /// 仅侧边栏模块
    QList<Module *> sidebarModules() const;

    /// 仅主页磁贴模块
    QList<Module *> homeModules() const;

    Module *find(const QString &id) const;

    int count() const { return m_sorted.size(); }
    int availableCount() const;

    void clear();

private:
    ModuleRegistry() = default;
    void rebuild();

    std::vector<std::unique_ptr<Module>> m_owned;
    QList<Module *> m_sorted;
};

} // namespace dsto
