#include "modules/charge_protocol_module.h"

#include "pages/charge_protocol_page.h"

namespace dsto {

QWidget *ChargeProtocolModule::createPage(QWidget *parent)
{
    return new ChargeProtocolPage(parent);
}

} // namespace dsto
