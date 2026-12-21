#include "modules/device_upgrade_module.h"

#include "pages/device_upgrade_page.h"

namespace dsto {

QWidget *DeviceUpgradeModule::createPage(QWidget *parent)
{
    return new DeviceUpgradePage(parent);
}

} // namespace dsto
