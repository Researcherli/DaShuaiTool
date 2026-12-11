#include "system_info_module.h"

#include "pages/system_info_page.h"

namespace dsto {

QWidget *SystemInfoModule::createPage(QWidget *parent)
{
    return new SystemInfoPage(parent);
}

} // namespace dsto
