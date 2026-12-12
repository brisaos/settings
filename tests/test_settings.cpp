#include "config_store.hpp"
#include "i18n_local.hpp"
#include "layout.hpp"
#include "page_registry.hpp"
#include "search_index.hpp"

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

bool always_false_gate() {
    return false;
}

class DummyPage : public settings::SettingsPage {
  public:
    DummyPage(const char *id, const char *en, const char *es, int32_t order,
              bool (*avail)() = nullptr)
        : id_(id), en_(en), es_(es), order_(order), avail_(avail) {}

    settings::PageMeta meta() const override {
        settings::PageMeta m;
        m.id = id_;
        m.icon = "settings";
        m.title_en = en_;
        m.title_es = es_;
        m.order = order_;
        m.is_available = avail_;
        return m;
    }

    ui::Widget *build_view(settings::PageContext &) override { return new ui::Column(); }

    void register_search(settings::SearchIndex &idx) const override {
        if (strcmp(id_, "personalization") == 0) {
            settings::SearchItem s;
            s.setting_id = "appearance.theme";
            s.page_id = "personalization";
            s.icon = "moon";
            s.title_en = "Theme Mode";
            s.title_es = "Modo de tema";
            s.desc_en = "Switch between Light, Dark, and High Contrast";
            s.desc_es = "Cambia entre Claro, Oscuro y Alto contraste";
            s.category_en = "Personalization";
            s.category_es = "Personalización";
            s.keywords = "dark light oscuro claro mica theme";
            s.value_provider = []() { return ui::String("Dark"); };
            idx.add(ui::move(s));
        } else if (strcmp(id_, "accessibility") == 0) {
            settings::SearchItem s;
            s.setting_id = "a11y.text_scale";
            s.page_id = "accessibility";
            s.icon = "accessibility";
            s.title_en = "Text Scale";
            s.title_es = "Escala de texto";
            s.desc_en = "Resize interface typography globally";
            s.desc_es = "Cambia el tamaño de la tipografía";
            s.category_en = "Accessibility";
            s.category_es = "Accesibilidad";
            s.keywords = "font dpi zoom tamaño fuente letra";
            s.value_provider = []() { return ui::String("125%"); };
            idx.add(ui::move(s));
        }
    }

  private:
    const char *id_;
    const char *en_;
    const char *es_;
    int32_t order_;
    bool (*avail_)();
};

void test_page_registry_and_search() {
    settings::PageRegistry reg;
    assert(reg.register_page(new DummyPage("accessibility", "Accessibility", "Accesibilidad", 90)));
    assert(reg.register_page(new DummyPage("home", "Home", "Inicio", 10)));
    assert(reg.register_page(
        new DummyPage("personalization", "Personalization", "Personalización", 40)));
    /* Feature-gated future-phase page must be dropped cleanly. */
    assert(!reg.register_page(
        new DummyPage("bluetooth", "Bluetooth", "Bluetooth", 55, &always_false_gate)));
    /* Duplicate ID rejected. */
    assert(!reg.register_page(new DummyPage("home", "Dup", "Dup", 1)));

    assert(reg.count() == 3);
    assert(strcmp(reg.at(0)->meta().id, "home") == 0);
    assert(strcmp(reg.at(1)->meta().id, "personalization") == 0);
    assert(strcmp(reg.at(2)->meta().id, "accessibility") == 0);

    /* History navigation: Back/Forward and branch truncation. */
    assert(!reg.can_go_back());
    assert(!reg.can_go_forward());
    assert(reg.navigate("home"));
    assert(reg.navigate("personalization", "appearance.theme"));
    assert(reg.navigate("accessibility"));
    assert(reg.can_go_back());
    assert(!reg.can_go_forward());
    assert(strcmp(reg.current_page_id(), "accessibility") == 0);

    assert(reg.go_back());
    assert(strcmp(reg.current_page_id(), "personalization") == 0);
    assert(strcmp(reg.current_setting_id(), "appearance.theme") == 0);
    assert(reg.can_go_forward());

    assert(reg.go_back());
    assert(strcmp(reg.current_page_id(), "home") == 0);
    assert(reg.go_forward());
    assert(strcmp(reg.current_page_id(), "personalization") == 0);

    /* Navigating to a new page drops forward history. */
    assert(reg.navigate("home"));
    assert(!reg.can_go_forward());

    /* Bilingual & accent-folded search with live value badges. */
    settings::SearchIndex index;
    reg.rebuild_search_index(index);
    assert(index.count() == 2);

    ui::Vec<settings::SearchHit> hits;
    index.query("oscuro", hits);
    assert(hits.size() == 1);
    assert(hits[0].item->setting_id == "appearance.theme");
    assert(hits[0].live_value == "Dark");

    /* Accent-folded Spanish query without accent finds accented keyword/desc. */
    index.query("tamano fuente", hits);
    assert(hits.size() == 1);
    assert(hits[0].item->setting_id == "a11y.text_scale");
    assert(hits[0].live_value == "125%");

    /* Empty query returns featured items. */
    index.query("", hits);
    assert(hits.size() == 2);

    /* Non-matching token returns empty. */
    index.query("oscuro nonexistent", hits);
    assert(hits.empty());

    printf("[PASS] test_page_registry_and_search\n");
}

} // namespace

int main() {
    test_i18n_local();
    test_config_store_and_sandbox();
    test_page_registry_and_search();
    printf("[OK] all settings unit tests passed\n");
    return 0;
}
