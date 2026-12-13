#ifndef BRISA_SETTINGS_BACKEND_PERSONALIZATION_HPP
#define BRISA_SETTINGS_BACKEND_PERSONALIZATION_HPP

#include "base.hpp"
#include "canvas.hpp"
#include "config_store.hpp"
#include "theme.hpp"

#include <stddef.h>
#include <stdint.h>

namespace settings {

enum class WallpaperMode : uint8_t {
    Fill = 0,
    Fit = 1,
    Stretch = 2,
    Center = 3,
    Solid = 4,
};

struct AccentPresetInfo {
    const char *name_en;
    const char *name_es;
    gfx::Color color;
};

struct ContrastReport {
    float surface_ratio = 1.0f;
    float on_accent_ratio = 1.0f;
    bool aa = false;
    bool aaa = false;
};

struct WallpaperEntry {
    ui::String id;
    ui::String name;
    ui::String path; /* Empty for built-in theme Bloom default. */
    bool is_builtin = false;
    bool is_svg = false;
};

struct PersonalizationPaths {
    const char *primary_dir = "/usr/share/wallpapers";
    const char *fallback_dir = ""; /* Optional override; empty resolves via BRISA_OS_DIR/exe dir. */
};

struct PersonalizationState {
    ui::ThemeMode theme = ui::ThemeMode::Light;
    gfx::Color accent = ui::DEFAULT_ACCENT_LIGHT;
    ui::String wallpaper_path;
    WallpaperMode wallpaper_mode = WallpaperMode::Fill;
    gfx::Color solid_color = gfx::Color::rgb(28, 72, 118);
};

/* Returns curated Windows 11-inspired Fluent accent presets. */
const AccentPresetInfo *accent_presets(size_t *out_count);

/* Evaluates WCAG 2.1 contrast ratios for accent against active surface and text_on_accent. */
ContrastReport evaluate_accent_contrast(gfx::Color accent, ui::ThemeMode mode);

/* Wallpaper mode string parsing and localization helpers. */
bool parse_wallpaper_mode(const char *s, WallpaperMode *out);
const char *wallpaper_mode_key(WallpaperMode m);
const char *wallpaper_mode_label(WallpaperMode m);

/* Scans built-in + installed wallpapers under /usr/share/wallpapers (with repo fallback). */
ui::Vec<WallpaperEntry> scan_wallpapers(const PersonalizationPaths &paths = PersonalizationPaths());

/* Loads, saves, and mirrors runtime wallpaper/theme compatibility files cleanly. */
PersonalizationState load_personalization_state(const ConfigStore *cfg);
bool save_personalization_state(ConfigStore *cfg, const PersonalizationState &state);

} // namespace settings

#endif
