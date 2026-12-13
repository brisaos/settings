#include "i18n_local.hpp"

#include "backend/util.hpp"
#include "i18n.hpp"

#include <string.h>

namespace settings {

namespace {

bool g_app_catalogs_registered = false;
bool g_init_done = false;

void ensure_app_catalogs() {
    if (g_app_catalogs_registered) {
        return;
    }
    g_app_catalogs_registered = true;
    ui::String dir = resolve_app_share_dir("locale");
    if (!dir.empty()) {
        ui::i18n().add_catalog_dir(dir.c_str());
    }
}

} // namespace

void register_settings_locale_dir(const char *dir) {
    if (dir && dir[0]) {
        ensure_app_catalogs();
        ui::i18n().add_catalog_dir(dir);
    }
}

void set_settings_locale(const char *lang) {
    ensure_app_catalogs();
    g_init_done = true;
    ui::String norm = ui::I18nManager::normalize_locale(lang);
    if (!ui::i18n().set_locale(norm.c_str())) {
        ui::i18n().set_locale("en");
    }
}

const char *settings_locale() {
    ensure_app_catalogs();
    if (!g_init_done) {
        g_init_done = true;
        ui::i18n().tr("common.ok");
    }
    return ui::i18n().current_locale();
}

bool is_spanish_locale() {
    return strcmp(settings_locale(), "es") == 0;
}

const char *tr(const char *key) {
    if (!key) {
        return "";
    }
    ensure_app_catalogs();
    g_init_done = true;
    return ui::i18n().tr(key);
}

const char *tr_or(const char *key, const char *fallback) {
    if (!key || !key[0]) {
        return fallback ? fallback : "";
    }
    const char *v = tr(key);
    if (v && strcmp(v, key) != 0) {
        return v;
    }
    return fallback ? fallback : key;
}

const char *settings_language_name() {
    const char *loc = settings_locale();
    if (strcmp(loc, "en") != 0) {
        const char *hit = ui::i18n().active_table().find("settings.lang.display_name");
        if (hit && hit[0]) {
            return hit;
        }
        return loc;
    }
    return tr_or("settings.lang.display_name", "English");
}

const char *loc_str(const char *en, const char *es) {
    if (is_spanish_locale()) {
        return (es && es[0]) ? es : (en ? en : "");
    }
    return en ? en : "";
}

ui::String fold_ascii_lower(const char *utf8) {
    ui::String out;
    if (!utf8 || !utf8[0]) {
        return out;
    }
    out.reserve(strlen(utf8) + 1);
    const unsigned char *p = reinterpret_cast<const unsigned char *>(utf8);
    while (*p) {
        unsigned char c = *p;
        if (c < 0x80u) {
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<unsigned char>(c - 'A' + 'a');
            }
            out.push_back(static_cast<char>(c));
            p++;
            continue;
        }
        /* Decode 2-byte UTF-8 Latin-1 Supplement (U+00C0..U+00FF -> 0xC3 0x80..0xBF). */
        if (c == 0xC3u && p[1] >= 0x80u && p[1] <= 0xBFu) {
            uint32_t cp = 0xC0u + (static_cast<uint32_t>(p[1]) - 0x80u);
            char folded = '\0';
            switch (cp) {
            case 0xC0: case 0xC1: case 0xC2: case 0xC3: case 0xC4: case 0xC5:
            case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE4: case 0xE5:
                folded = 'a';
                break;
            case 0xC7: case 0xE7:
                folded = 'c';
                break;
            case 0xC8: case 0xC9: case 0xCA: case 0xCB:
            case 0xE8: case 0xE9: case 0xEA: case 0xEB:
                folded = 'e';
                break;
            case 0xCC: case 0xCD: case 0xCE: case 0xCF:
            case 0xEC: case 0xED: case 0xEE: case 0xEF:
                folded = 'i';
                break;
            case 0xD1: case 0xF1:
                folded = 'n';
                break;
            case 0xD2: case 0xD3: case 0xD4: case 0xD5: case 0xD6:
            case 0xF2: case 0xF3: case 0xF4: case 0xF5: case 0xF6:
                folded = 'o';
                break;
            case 0xD9: case 0xDA: case 0xDB: case 0xDC:
            case 0xF9: case 0xFA: case 0xFB: case 0xFC:
                folded = 'u';
                break;
            case 0xDD: case 0xFD: case 0xFF:
                folded = 'y';
                break;
            default:
                break;
            }
            if (folded != '\0') {
                out.push_back(folded);
            } else {
                out.push_back(static_cast<char>(p[0]));
                out.push_back(static_cast<char>(p[1]));
            }
            p += 2;
            continue;
        }
        out.push_back(static_cast<char>(c));
        p++;
    }
    return out;
}

} // namespace settings
