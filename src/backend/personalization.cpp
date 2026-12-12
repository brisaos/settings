#include "backend/personalization.hpp"

#include "i18n_local.hpp"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

namespace settings {

namespace {

constexpr AccentPresetInfo PRESETS[] = {
    {"Brisa Blue", "Azul Brisa", gfx::Color::rgb(0, 103, 192)},
    {"Ocean Teal", "Turquesa", gfx::Color::rgb(0, 131, 143)},
    {"Emerald", "Esmeralda", gfx::Color::rgb(16, 124, 65)},
    {"Amber", "Ámbar", gfx::Color::rgb(202, 80, 16)},
    {"Crimson", "Carmesí", gfx::Color::rgb(196, 43, 28)},
    {"Violet", "Violeta", gfx::Color::rgb(116, 77, 169)},
    {"Indigo", "Índigo", gfx::Color::rgb(79, 107, 237)},
    {"Slate", "Pizarra", gfx::Color::rgb(92, 107, 115)},
};

bool ends_with_ci(const char *s, const char *ext) {
    if (!s || !ext) return false;
    size_t sl = strlen(s);
    size_t el = strlen(ext);
    if (sl < el) return false;
    for (size_t i = 0; i < el; i++) {
        char a = static_cast<char>(tolower(static_cast<unsigned char>(s[sl - el + i])));
        char b = static_cast<char>(tolower(static_cast<unsigned char>(ext[i])));
        if (a != b) return false;
    }
    return true;
}

ui::String pretty_wallpaper_name(const char *filename) {
    if (!filename || !filename[0]) return ui::String();
    const char *dot = strrchr(filename, '.');
    size_t len = dot ? static_cast<size_t>(dot - filename) : strlen(filename);
    ui::String out;
    bool cap = true;
    for (size_t i = 0; i < len; i++) {
        char c = filename[i];
        if (c == '-' || c == '_') {
            out.push_back(' ');
            cap = true;
        } else {
            if (cap && c >= 'a' && c <= 'z') {
                out.push_back(static_cast<char>(c - 'a' + 'A'));
            } else {
                out.push_back(c);
            }
            cap = false;
        }
    }
    return out;
}

void scan_dir_into(const char *dir_path, ui::Vec<WallpaperEntry> &out) {
    if (!dir_path || !dir_path[0]) return;
    DIR *d = opendir(dir_path);
    if (!d) return;

    struct dirent *ent;
    ui::Vec<WallpaperEntry> found;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        bool is_svg = ends_with_ci(ent->d_name, ".svg");
        bool is_img = is_svg || ends_with_ci(ent->d_name, ".png") ||
                      ends_with_ci(ent->d_name, ".jpg") || ends_with_ci(ent->d_name, ".jpeg");
        if (!is_img) continue;

        ui::String full = ui::String::format("%s/%s", dir_path, ent->d_name);
        struct stat st {};
        if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;

        /* Skip duplicate filename if already collected from primary dir. */
        bool dup = false;
        for (size_t i = 0; i < out.size(); i++) {
            if (out[i].id == ent->d_name) {
                dup = true;
                break;
            }
        }
        if (dup) continue;

        WallpaperEntry e;
        e.id = ent->d_name;
        e.name = pretty_wallpaper_name(ent->d_name);
        e.path = full;
        e.is_builtin = false;
        e.is_svg = is_svg;
        found.push_back(ui::move(e));
    }
    closedir(d);

    for (size_t i = 1; i < found.size(); i++) {
        WallpaperEntry key = ui::move(found[i]);
        size_t j = i;
        while (j > 0 && strcmp(found[j - 1].name.c_str(), key.name.c_str()) > 0) {
            found[j] = ui::move(found[j - 1]);
            j--;
        }
        found[j] = ui::move(key);
    }
    for (size_t i = 0; i < found.size(); i++) {
        out.push_back(ui::move(found[i]));
    }
}

} // namespace

const AccentPresetInfo *accent_presets(size_t *out_count) {
    if (out_count) *out_count = sizeof(PRESETS) / sizeof(PRESETS[0]);
    return PRESETS;
}

ContrastReport evaluate_accent_contrast(gfx::Color accent, ui::ThemeMode mode) {
    ui::ThemeTokens tok = ui::make_theme(mode, accent);
    ContrastReport r;
    r.surface_ratio = ui::contrast_ratio(tok.accent, tok.card_bg);
    r.on_accent_ratio = ui::contrast_ratio(tok.text_on_accent, tok.accent);
    r.aa = (r.surface_ratio >= 3.0f && r.on_accent_ratio >= 4.5f);
    r.aaa = (r.surface_ratio >= 4.5f && r.on_accent_ratio >= 7.0f);
    return r;
}

bool parse_wallpaper_mode(const char *s, WallpaperMode *out) {
    if (!s || !out) return false;
    if (strcmp(s, "fill") == 0) {
        *out = WallpaperMode::Fill;
        return true;
    }
    if (strcmp(s, "fit") == 0) {
        *out = WallpaperMode::Fit;
        return true;
    }
    if (strcmp(s, "stretch") == 0) {
        *out = WallpaperMode::Stretch;
        return true;
    }
    if (strcmp(s, "center") == 0) {
        *out = WallpaperMode::Center;
        return true;
    }
    if (strcmp(s, "solid") == 0) {
        *out = WallpaperMode::Solid;
        return true;
    }
    return false;
}

const char *wallpaper_mode_key(WallpaperMode m) {
    switch (m) {
    case WallpaperMode::Fit:
        return "fit";
    case WallpaperMode::Stretch:
        return "stretch";
    case WallpaperMode::Center:
        return "center";
    case WallpaperMode::Solid:
        return "solid";
    case WallpaperMode::Fill:
    default:
        return "fill";
    }
}

const char *wallpaper_mode_label(WallpaperMode m) {
    switch (m) {
    case WallpaperMode::Fit:
        return loc_str("Fit", "Ajustar");
    case WallpaperMode::Stretch:
        return loc_str("Stretch", "Estirar");
    case WallpaperMode::Center:
        return loc_str("Center", "Centrar");
    case WallpaperMode::Solid:
        return loc_str("Solid color", "Color sólido");
    case WallpaperMode::Fill:
    default:
        return loc_str("Fill", "Rellenar");
    }
}

ui::Vec<WallpaperEntry> scan_wallpapers(const PersonalizationPaths &paths) {
    ui::Vec<WallpaperEntry> list;
    WallpaperEntry def;
    def.id = "theme-default";
    def.name = loc_str("Brisa Bloom (Theme Default)", "Brisa Bloom (Por defecto)");
    def.path = "";
    def.is_builtin = true;
    def.is_svg = true;
    list.push_back(ui::move(def));

    scan_dir_into(paths.primary_dir, list);
    if (list.size() <= 1 && paths.fallback_dir && paths.fallback_dir[0]) {
        scan_dir_into(paths.fallback_dir, list);
    }
    return list;
}

PersonalizationState load_personalization_state(const ConfigStore *cfg) {
    PersonalizationState s;
    s.theme = ui::active_theme_mode();
    s.accent = ui::active_theme().accent;
    if (!cfg) return s;

    ui::String ts = cfg->get_string("appearance.theme", "");
    if (!ts.empty()) {
        ConfigStore::parse_theme_mode(ts.c_str(), &s.theme);
    }
    s.accent = cfg->get_color("appearance.accent", s.accent);
    s.wallpaper_path = cfg->get_string("appearance.wallpaper_path", "");
    ui::String ms = cfg->get_string("appearance.wallpaper_mode", "fill");
    parse_wallpaper_mode(ms.c_str(), &s.wallpaper_mode);
    s.solid_color = cfg->get_color("appearance.wallpaper_color", s.solid_color);
    return s;
}

bool save_personalization_state(ConfigStore *cfg, const PersonalizationState &state) {
    if (!cfg) return false;
    cfg->set_string("appearance.theme", ConfigStore::theme_mode_name(state.theme));
    cfg->set_color("appearance.accent", state.accent);
    cfg->set_string("appearance.wallpaper_path", state.wallpaper_path.c_str());
    cfg->set_string("appearance.wallpaper_mode", wallpaper_mode_key(state.wallpaper_mode));
    cfg->set_color("appearance.wallpaper_color", state.solid_color);
    bool ok = cfg->save();

    if (!cfg->runtime_dir().empty()) {
        ui::String hex = ConfigStore::format_hex_color(state.solid_color);
        ui::String acc = ConfigStore::format_hex_color(state.accent);
        ui::String wp = ui::String::format(
            "mode=%s\npath=%s\ncolor=%s\naccent=%s\n", wallpaper_mode_key(state.wallpaper_mode),
            state.wallpaper_path.c_str(), hex.c_str(), acc.c_str());
        ui::String wpath = ui::String::format("%s/wallpaper.conf", cfg->runtime_dir().c_str());
        ConfigStore::write_file_atomic(wpath.c_str(), wp.c_str(), wp.size());
    }
    return ok;
}

} // namespace settings
