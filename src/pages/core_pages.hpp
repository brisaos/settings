#ifndef BRISA_SETTINGS_PAGES_CORE_PAGES_HPP
#define BRISA_SETTINGS_PAGES_CORE_PAGES_HPP

#include "page_registry.hpp"

namespace settings {

/* Registers all Stage 1 modular pages (Home, System, Personalization, Time & Language, A11y). */
void register_stage1_pages(PageRegistry &registry);

} // namespace settings

#endif
