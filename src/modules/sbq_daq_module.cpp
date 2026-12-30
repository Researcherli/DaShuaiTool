#include "modules/sbq_daq_module.h"

#include "pages/sbq_daq_page.h"

namespace dsto {

QWidget *SbqDaqModule::createPage(QWidget *parent)
{
    return new SbqDaqPage(parent);
}

} // namespace dsto
