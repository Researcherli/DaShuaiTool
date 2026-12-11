#include "base_converter_module.h"

#include "pages/base_converter_page.h"

namespace dsto {

QWidget *BaseConverterModule::createPage(QWidget *parent)
{
    return new BaseConverterPage(parent);
}

} // namespace dsto
