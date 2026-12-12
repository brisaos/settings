#ifndef BRISA_SETTINGS_PAGES_STAGE2_PAGES_HPP
#define BRISA_SETTINGS_PAGES_STAGE2_PAGES_HPP

#include "page_registry.hpp"

namespace settings {

/* Registers full Stage 2 pages: System (Hardware/Storage/Services/Power) and Lock Screen. */
void register_stage2_pages(PageRegistry &registry);

} // namespace settings

#endif
