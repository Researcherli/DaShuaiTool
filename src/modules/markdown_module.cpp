#include "markdown_module.h"

#include "pages/markdown_page.h"

namespace dsto {

QWidget *MarkdownModule::createPage(QWidget *parent)
{
    return new MarkdownPage(parent);
}

} // namespace dsto
