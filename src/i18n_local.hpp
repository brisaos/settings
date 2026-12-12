#ifndef BRISA_SETTINGS_I18N_LOCAL_HPP
#define BRISA_SETTINGS_I18N_LOCAL_HPP

#include "base.hpp"

namespace settings {

/* Sets the active settings UI locale ("en" or "es") and synchronizes ui::i18n(). */
void set_settings_locale(const char *lang);

/* Returns the active normalized locale code ("en" or "es"). */
const char *settings_locale();

/* Returns true when the active locale is Spanish ("es"). */
bool is_spanish_locale();

/* Selects between English and Spanish UI copy based on the active locale. */
const char *loc_str(const char *en, const char *es);

/* Lowercases ASCII and folds Spanish Latin-1 accented letters (áéíóúüñ) for fuzzy matching. */
ui::String fold_ascii_lower(const char *utf8);

} // namespace settings

#endif
