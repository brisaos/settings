#include "config_store.hpp"
#include "i18n_local.hpp"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace {

ui::String read_whole_file(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        return ui::String();
    }
    ui::String out;
    char buf[256];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
    }
    fclose(f);
    return out;
}

void test_i18n_local() {
    settings::set_settings_locale("en");
    assert(!settings::is_spanish_locale());
    assert(strcmp(settings::settings_locale(), "en") == 0);
    assert(strcmp(settings::loc_str("Display", "Pantalla"), "Display") == 0);

    settings::set_settings_locale("es_AR.UTF-8");
    assert(settings::is_spanish_locale());
    assert(strcmp(settings::settings_locale(), "es") == 0);
    assert(strcmp(settings::loc_str("Display", "Pantalla"), "Pantalla") == 0);

    assert(settings::fold_ascii_lower("Configuración Pública Ñandú") ==
           "configuracion publica nandu");
    assert(settings::fold_ascii_lower("ÁÉÍÓÚÜÑ") == "aeiouun");

    settings::set_settings_locale("en");
    printf("[PASS] test_i18n_local\n");
}

void test_config_store_and_sandbox() {
    char tmp_dir[] = "/tmp/brisa-settings-test-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);

    settings::ConfigStore store;
    store.set_sandbox_dir(tmp_dir);
    assert(store.is_sandboxed());
    assert(store.resolve_system_path("/etc/hostname") ==
           ui::String::format("%s/etc/hostname", tmp_dir));
    assert(store.resolve_system_path("/etc/localtime") ==
           ui::String::format("%s/etc/localtime", tmp_dir));

    assert(store.set_string("appearance.theme", "dark"));
    assert(store.set_color("appearance.accent", gfx::Color::rgb(0x10, 0x7c, 0x41)));
    assert(store.set_bool("a11y.reduced_motion", true));
    assert(store.set_int("display.brightness", 65));
    assert(store.set_int("audio.volume", 42));
    assert(store.set_bool("audio.muted", true));
    assert(store.set_float("a11y.text_scale", 1.25f));
    assert(store.set_string("personalization.note", "line1\nline2\\end"));
    assert(!store.set_string("bad key with spaces", "x"));

    assert(store.save());

    /* Reload into fresh ConfigStore and verify all typed fields round-trip cleanly. */
    settings::ConfigStore reloaded;
    reloaded.set_sandbox_dir(tmp_dir);
    assert(reloaded.load());
    assert(reloaded.get_string("appearance.theme") == "dark");
    gfx::Color acc = reloaded.get_color("appearance.accent", ui::DEFAULT_ACCENT_LIGHT);
    assert(acc.r == 0x10 && acc.g == 0x7c && acc.b == 0x41);
    assert(reloaded.get_bool("a11y.reduced_motion", false) == true);
    assert(reloaded.get_int("display.brightness", 0) == 65);
    assert(reloaded.get_int("audio.volume", 0) == 42);
    assert(reloaded.get_bool("audio.muted", false) == true);
    float sc = reloaded.get_float("a11y.text_scale", 1.0f);
    assert(sc > 1.24f && sc < 1.26f);
    assert(reloaded.get_string("personalization.note") == "line1\nline2\\end");

    /* Verify Quick Settings runtime compatibility mirrors inside sandbox/run. */
    ui::String theme_compat = read_whole_file(ui::String::format("%s/run/theme.conf", tmp_dir).c_str());
    assert(theme_compat == "dark\n");
    ui::String disp_compat =
        read_whole_file(ui::String::format("%s/run/display.conf", tmp_dir).c_str());
    assert(disp_compat == "brightness=65\n");
    ui::String audio_compat =
        read_whole_file(ui::String::format("%s/run/audio.conf", tmp_dir).c_str());
    assert(audio_compat == "volume=42\nmuted=1\n");

    /* Verify key removal and color/theme parsing helpers. */
    assert(reloaded.remove_key("personalization.note"));
    assert(!reloaded.has_key("personalization.note"));
    gfx::Color parsed;
    assert(settings::ConfigStore::parse_hex_color("#0067c0", &parsed));
    assert(parsed.r == 0x00 && parsed.g == 0x67 && parsed.b == 0xc0);
    assert(!settings::ConfigStore::parse_hex_color("xyz", &parsed));
    ui::ThemeMode mode = ui::ThemeMode::Light;
    assert(settings::ConfigStore::parse_theme_mode("hc", &mode) &&
           mode == ui::ThemeMode::HighContrast);

    printf("[PASS] test_config_store_and_sandbox\n");
}

} // namespace

int main() {
    test_i18n_local();
    test_config_store_and_sandbox();
    printf("[OK] all settings unit tests passed\n");
    return 0;
}
