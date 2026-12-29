#include "modules/logic_timing_module.h"

#include "pages/logic_timing_page.h"

namespace dsto {

QWidget *LogicTimingModule::createPage(QWidget *parent)
{
    return new LogicTimingPage(parent);
}

} // namespace dsto