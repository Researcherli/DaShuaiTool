#include "serial_module.h"

#include "pages/serial_page.h"

namespace dsto {

QWidget *SerialModule::createPage(QWidget *parent)
{
    return new SerialPage(parent);
}

} // namespace dsto
