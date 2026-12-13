#ifndef BRISA_SETTINGS_I18N_LOCAL_HPP
#define BRISA_SETTINGS_I18N_LOCAL_HPP

#include "base.hpp"

namespace settings {

/* Registers an app-specific locale directory (<dir>/<lang>.lang). */
void register_settings_locale_dir(const char *dir);

/* Sets the active settings UI locale ("en", "es", or any installed .lang catalog). */
void set_settings_locale(const char *lang);

/* Returns the active normalized locale code (e.g. "en", "es", "fr"). */
const char *settings_locale();

/* Returns true when the active locale is Spanish ("es"). */
bool is_spanish_locale();

/* Looks up a Settings translation key from loaded .lang catalogs (fallback: en -> key). */
const char *tr(const char *key);

/* Looks up key from loaded .lang catalogs, returning fallback if the key is missing. */
const char *tr_or(const char *key, const char *fallback);

/* Returns active display language name from active catalog (e.g. "English", "Español"). */
const char *settings_language_name();

/* Legacy helper kept for compatibility: selects between English and Spanish UI copy. */
const char *loc_str(const char *en, const char *es);

/* Lowercases ASCII and folds Spanish Latin-1 accented letters (áéíóúüñ) for fuzzy matching. */
ui::String fold_ascii_lower(const char *utf8);

} // namespace settings

#endif
