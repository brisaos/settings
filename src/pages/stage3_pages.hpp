#ifndef BRISA_SETTINGS_PAGES_STAGE3_PAGES_HPP
#define BRISA_SETTINGS_PAGES_STAGE3_PAGES_HPP

#include "page_registry.hpp"

namespace settings {

/* Registers full Stage 3 pages: Display (outputs & brightness) and Personalization (theme, accent, wallpaper). */
void register_stage3_pages(PageRegistry &registry);

} // namespace settings

#endif
