#include "i18n_local.hpp"

#include "i18n.hpp"

#include <string.h>

namespace settings {

namespace {

char g_locale[8] = "en";
bool g_locale_set = false;

void normalize_code(const char *raw, char out[8]) {
    if (!raw || !raw[0]) {
        strcpy(out, "en");
        return;
    }
    if ((raw[0] == 'e' || raw[0] == 'E') && (raw[1] == 's' || raw[1] == 'S')) {
        strcpy(out, "es");
        return;
    }
    strcpy(out, "en");
}

void ensure_locale_init() {
    if (g_locale_set) {
        return;
    }
    g_locale_set = true;
    const char *cur = ui::i18n().current_locale();
    if (cur && cur[0]) {
        normalize_code(cur, g_locale);
    } else {
        ui::String detected = ui::I18nManager::detect_system_locale();
        normalize_code(detected.c_str(), g_locale);
    }
}

} // namespace

void set_settings_locale(const char *lang) {
    g_locale_set = true;
    normalize_code(lang, g_locale);
    ui::i18n().set_locale(g_locale);
}

const char *settings_locale() {
    ensure_locale_init();
    return g_locale;
}

bool is_spanish_locale() {
    return strcmp(settings_locale(), "es") == 0;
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
