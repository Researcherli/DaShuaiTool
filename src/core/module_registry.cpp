#include "module_registry.h"

#include "module.h"

#include <algorithm>

namespace dsto {

ModuleRegistry &ModuleRegistry::instance()
{
    static ModuleRegistry registry;
    return registry;
}

void ModuleRegistry::add(std::unique_ptr<Module> module)
{
    if (!module)
        return;

    const QString id = module->id();
    if (id.isEmpty())
        return;

    for (const auto &existing : m_owned) {
        if (existing->id() == id)
            return; // 重复注册直接忽略，保证幂等
    }

    m_owned.push_back(std::move(module));
    rebuild();
}

void ModuleRegistry::rebuild()
{
    m_sorted.clear();
    m_sorted.reserve(m_owned.size());
    for (const auto &module : m_owned)
        m_sorted.append(module.get());

    std::stable_sort(m_sorted.begin(), m_sorted.end(), [](const Module *a, const Module *b) {
        if (a->order() != b->order())
            return a->order() < b->order();
        return a->title().localeAwareCompare(b->title()) < 0;
    });
}

QList<Module *> ModuleRegistry::sidebarModules() const
{
    QList<Module *> out;
    for (Module *module : m_sorted) {
        if (module->inSidebar())
            out.append(module);
    }
    return out;
}

QList<Module *> ModuleRegistry::homeModules() const
{
    QList<Module *> out;
    for (Module *module : m_sorted) {
        if (module->onHome())
            out.append(module);
    }
    return out;
}

Module *ModuleRegistry::find(const QString &id) const
{
    for (Module *module : m_sorted) {
        if (module->id() == id)
            return module;
    }
    return nullptr;
}

int ModuleRegistry::availableCount() const
{
    int n = 0;
    for (Module *module : m_sorted) {
        if (module->available())
            ++n;
    }
    return n;
}

void ModuleRegistry::clear()
{
    m_sorted.clear();
    m_owned.clear();
}

} // namespace dsto
