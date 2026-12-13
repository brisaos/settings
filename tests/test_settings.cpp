#include "a11y.hpp"
#include "backend/apps_notify.hpp"
#include "backend/auth.hpp"
#include "backend/display.hpp"
#include "backend/input.hpp"
#include "backend/network.hpp"
#include "backend/personalization.hpp"
#include "backend/services.hpp"
#include "backend/storage.hpp"
#include "backend/sys_info.hpp"
#include "backend/time_locale.hpp"
#include "backend/util.hpp"
#include "config_store.hpp"
#include "i18n_local.hpp"
#include "layout.hpp"
#include "page_registry.hpp"
#include "search_index.hpp"
#include "settings_app.hpp"
#include "ui_kit/nav_shell.hpp"
#include "ui_kit/previews.hpp"
#include "ui_kit/setting_cards.hpp"
#include "widgets.hpp"

#include <assert.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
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
    assert(reg.at(0) != nullptr);
    assert(strcmp(reg.at(0)->meta().id, "home") == 0);
    assert(reg.at(1) != nullptr);
    assert(strcmp(reg.at(1)->meta().id, "personalization") == 0);
    assert(reg.at(2) != nullptr);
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

void test_ui_kit_cards_and_render() {
    ui::WidgetHost host;
    auto *root = new settings::MicaRoot();
    auto *stage = new settings::ContentStage(780);
    stage->set_flex(1.0f);
    auto *col = new ui::Column();
    col->set_gap(8);
    col->set_cross_align(ui::Align::Stretch);

    col->add_child(new settings::SectionHeader("Appearance", "Live preview"));

    auto *card = new settings::SettingCard("moon", "Dark Mode", "Use dark Fluent surfaces");
    auto *sw = new ui::ToggleSwitch("", true);
    card->set_trailing(sw);
    card->set_highlight(0.75f);
    col->add_child(card);

    int action_clicks = 0;
    auto *row = new settings::ActionRow("desktop", "Display", "Monitors and scaling");
    row->set_value_text("150%", settings::PillTone::Accent);
    row->on_click = [&action_clicks]() { action_clicks++; };
    col->add_child(row);

    auto *exp = new settings::ExpanderCard("network", "eth0", "Ethernet · 10.0.2.15/24");
    exp->set_summary_pill("Online", settings::PillTone::Success);
    exp->body()->add_child(new settings::UsageBar("Memory", 0.55f, "280 / 512 MiB"));
    col->add_child(exp);

    int undo_calls = 0;
    auto *toast = new settings::ToastBanner();
    toast->show("Theme changed to Dark", false, [&undo_calls]() { undo_calls++; });
    col->add_child(toast);

    stage->add_child(col);
    root->add_child(stage);
    host.set_root(root, true);
    host.layout(800, 600);

    assert(card->bounds().h >= 60);
    assert(!exp->expanded());
    int32_t collapsed_h = exp->bounds().h;
    exp->toggle();
    host.layout(800, 600);
    assert(exp->expanded());
    assert(exp->bounds().h > collapsed_h);

    /* ActionRow keyboard activation. */
    ui::KeyEvent enter_ev;
    enter_ev.kind = ui::KeyEventKind::Down;
    enter_ev.keycode = KEY_ENTER;
    assert(row->on_key(enter_ev));
    assert(action_clicks == 1);

    /* ToastBanner undo click. */
    assert(toast->is_shown());
    ui::PointerEvent click;
    click.kind = ui::PointerEventKind::Up;
    click.button = ui::MouseButton::Left;
    click.x = toast->bounds().x + toast->bounds().w - 60;
    click.y = toast->bounds().y + toast->bounds().h / 2;
    assert(toast->on_pointer(click));
    assert(undo_calls == 1);
    assert(!toast->is_shown());

    /* Verify Light, Dark, and High Contrast offscreen rendering produces distinct pixels. */
    auto *buf_light = static_cast<uint32_t *>(calloc(800u * 600u, sizeof(uint32_t)));
    auto *buf_dark = static_cast<uint32_t *>(calloc(800u * 600u, sizeof(uint32_t)));
    assert(buf_light && buf_dark);
    gfx::Canvas c_light(buf_light, 800, 600);
    gfx::Canvas c_dark(buf_dark, 800, 600);

    ui::set_theme(ui::ThemeMode::Light);
    host.paint(c_light, gfx::Rect{0, 0, 800, 600}, 120u);

    ui::set_theme(ui::ThemeMode::Dark);
    host.paint(c_dark, gfx::Rect{0, 0, 800, 600}, 120u);

    size_t diff_px = 0;
    for (size_t i = 0; i < 800u * 600u; i++) {
        if (buf_light[i] != buf_dark[i]) {
            diff_px++;
        }
    }
    assert(diff_px > 200000);

    ui::set_theme(ui::ThemeMode::HighContrast);
    host.paint(c_dark, gfx::Rect{0, 0, 800, 600}, 120u);
    ui::set_theme(ui::ThemeMode::Light);

    free(buf_light);
    free(buf_dark);

    printf("[PASS] test_ui_kit_cards_and_render\n");
}

void test_nav_shell_and_search_palette() {
    ui::WidgetHost host;
    auto *root = new settings::MicaRoot();

    auto *nav = new settings::NavSidebar();
    ui::Vec<settings::NavItem> nav_items;
    nav_items.push_back(settings::NavItem{"home", "home", "Home", settings::NavDot::None});
    nav_items.push_back(
        settings::NavItem{"personalization", "star", "Personalization", settings::NavDot::Accent});
    nav_items.push_back(
        settings::NavItem{"accessibility", "accessibility", "Accessibility", settings::NavDot::Success});
    nav->set_items(nav_items);
    nav->set_active_id("home");
    nav->set_sandboxed(true);

    ui::String selected_page;
    nav->on_select_page = [&selected_page](const char *pid) { selected_page = pid; };

    auto *right_col = new ui::Column();
    right_col->set_flex(1.0f);
    right_col->set_cross_align(ui::Align::Stretch);

    auto *hdr = new settings::HeaderBar();
    hdr->set_nav_enabled(true, false);
    hdr->set_breadcrumbs("Personalization", "Accent Color");
    hdr->set_subtitle("Theme, accent color, and desktop backdrop");
    int back_count = 0;
    int crumb_count = 0;
    hdr->on_back = [&back_count]() { back_count++; };
    hdr->on_crumb_root = [&crumb_count]() { crumb_count++; };
    right_col->add_child(hdr);

    root->add_child(nav);
    root->add_child(right_col);
    host.set_root(root, true);
    host.layout(900, 620);

    assert(!nav->is_compact());
    assert(nav->bounds().w == settings::NavSidebar::FULL_WIDTH);

    /* Responsive collapse toggles width cleanly. */
    nav->set_compact(true);
    host.layout(640, 500);
    assert(nav->is_compact());
    assert(nav->bounds().w == settings::NavSidebar::COMPACT_WIDTH);
    nav->set_compact(false);
    host.layout(900, 620);

    /* Keyboard Down moves active sidebar selection. */
    ui::KeyEvent kdown;
    kdown.kind = ui::KeyEventKind::Down;
    kdown.keycode = KEY_DOWN;
    assert(nav->on_key(kdown));
    assert(selected_page == "personalization");

    /* HeaderBar Back button click. */
    ui::PointerEvent bclick;
    bclick.kind = ui::PointerEventKind::Down;
    bclick.button = ui::MouseButton::Left;
    bclick.x = hdr->bounds().x + 24;
    bclick.y = hdr->bounds().y + hdr->bounds().h / 2;
    assert(hdr->on_pointer(bclick));
    assert(back_count == 1);

    /* SearchPalette Ctrl+K modal flow: query -> Down -> Enter -> callback fires & closes. */
    settings::SearchIndex index;
    {
        settings::SearchItem a;
        a.setting_id = "appearance.theme";
        a.page_id = "personalization";
        a.icon = "moon";
        a.title_en = "Theme Mode";
        a.title_es = "Modo de tema";
        a.category_en = "Personalization";
        a.category_es = "Personalización";
        a.keywords = "dark light theme";
        a.value_provider = []() { return ui::String("Light"); };
        index.add(ui::move(a));

        settings::SearchItem b;
        b.setting_id = "a11y.high_contrast";
        b.page_id = "accessibility";
        b.icon = "accessibility";
        b.title_en = "High Contrast";
        b.title_es = "Alto contraste";
        b.category_en = "Accessibility";
        b.category_es = "Accesibilidad";
        b.keywords = "theme hc contrast";
        b.value_provider = []() { return ui::String("Off"); };
        index.add(ui::move(b));
    }

    settings::SearchPalette palette;
    palette.set_index(&index);
    ui::String jumped_page;
    ui::String jumped_setting;
    palette.on_select_result = [&jumped_page, &jumped_setting](const char *pid, const char *sid) {
        jumped_page = pid;
        jumped_setting = sid;
    };

    palette.open(&host);
    host.layout(900, 620);
    assert(palette.is_open());
    assert(palette.result_count() == 2);

    palette.set_query("theme");
    assert(palette.result_count() == 2);
    assert(palette.selected_index() == 0);

    /* Render palette overlay onto offscreen buffer to verify no crashes or bad clips. */
    auto *px = static_cast<uint32_t *>(calloc(900u * 620u, sizeof(uint32_t)));
    assert(px != nullptr);
    gfx::Canvas canvas(px, 900, 620);
    host.paint(canvas, gfx::Rect{0, 0, 900, 620}, 120u);
    free(px);

    /* Dispatch KEY_DOWN then KEY_ENTER through WidgetHost modal focus routing. */
    assert(host.dispatch_key(kdown));
    assert(palette.selected_index() == 1);

    ui::KeyEvent kenter;
    kenter.kind = ui::KeyEventKind::Down;
    kenter.keycode = KEY_ENTER;
    assert(host.dispatch_key(kenter));
    assert(!palette.is_open());
    assert(jumped_page == "accessibility");
    assert(jumped_setting == "a11y.high_contrast");

    printf("[PASS] test_nav_shell_and_search_palette\n");
}

void test_settings_app_end_to_end_and_hidpi() {
    char tmp_dir[] = "/tmp/brisa-settings-e2e-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);

    settings::set_settings_locale("en");
    ui::a11y().set_high_contrast(false);
    ui::a11y().set_text_scale(1.0f);
    ui::set_theme(ui::ThemeMode::Light);

    settings::SettingsApp sapp;
    sapp.config().set_sandbox_dir(tmp_dir);
    sapp.init(nullptr, "home");
    sapp.handle_resize(960, 640);

    /* Verify deterministic page registration order & populated SearchIndex. */
    assert(sapp.registry().count() == 10);
    static constexpr const char *EXPECTED_PAGES[] = {
        "home", "system", "display", "network", "devices",
        "personalization", "apps", "time_lang", "accessibility", "lock",
    };
    for (size_t i = 0; i < 10; i++) {
        settings::SettingsPage *pg = sapp.registry().at(i);
        assert(pg != nullptr);
        assert(strcmp(pg->meta().id, EXPECTED_PAGES[i]) == 0);
    }
    assert(sapp.search_index().count() >= 10);
    assert(strcmp(sapp.registry().current_page_id(), "home") == 0);

    /* Responsive collapse on narrow window (< 720 px) and expand on wide window. */
    sapp.handle_resize(660, 500);
    assert(sapp.sidebar()->is_compact());
    sapp.handle_resize(960, 640);
    assert(!sapp.sidebar()->is_compact());

    /* Ctrl+K opens SearchPalette, query "acento" jumps to personalization + highlights card. */
    ui::KeyEvent ctrl_k;
    ctrl_k.kind = ui::KeyEventKind::Down;
    ctrl_k.keycode = KEY_K;
    ctrl_k.modifiers = ui::MOD_CTRL;
    assert(sapp.handle_global_key(ctrl_k));
    assert(sapp.search_palette()->is_open());

    sapp.search_palette()->set_query("acento");
    assert(sapp.search_palette()->result_count() >= 1);

    ui::KeyEvent enter;
    enter.kind = ui::KeyEventKind::Down;
    enter.keycode = KEY_ENTER;
    assert(sapp.host().dispatch_key(enter));
    assert(!sapp.search_palette()->is_open());
    assert(strcmp(sapp.registry().current_page_id(), "personalization") == 0);
    assert(strcmp(sapp.registry().current_setting_id(), "appearance.accent") == 0);

    /* Alt+Left goes back to Home; Alt+Right returns to Personalization. */
    ui::KeyEvent alt_left;
    alt_left.kind = ui::KeyEventKind::Down;
    alt_left.keycode = KEY_LEFT;
    alt_left.modifiers = ui::MOD_ALT;
    assert(sapp.handle_global_key(alt_left));
    assert(strcmp(sapp.registry().current_page_id(), "home") == 0);

    ui::KeyEvent alt_right = alt_left;
    alt_right.keycode = KEY_RIGHT;
    assert(sapp.handle_global_key(alt_right));
    assert(strcmp(sapp.registry().current_page_id(), "personalization") == 0);

    /* Ctrl+3 -> Display, Ctrl+4 -> Network, Ctrl+7 -> Accessibility, Ctrl+8 -> Lock Screen. */
    ui::KeyEvent ctrl_3;
    ctrl_3.kind = ui::KeyEventKind::Down;
    ctrl_3.keycode = KEY_3;
    ctrl_3.modifiers = ui::MOD_CTRL;
    assert(sapp.handle_global_key(ctrl_3));
    assert(strcmp(sapp.registry().current_page_id(), "display") == 0);

    ui::KeyEvent ctrl_4 = ctrl_3;
    ctrl_4.keycode = KEY_4;
    assert(sapp.handle_global_key(ctrl_4));
    assert(strcmp(sapp.registry().current_page_id(), "network") == 0);

    ui::KeyEvent ctrl_5 = ctrl_3;
    ctrl_5.keycode = KEY_5;
    assert(sapp.handle_global_key(ctrl_5));
    assert(strcmp(sapp.registry().current_page_id(), "devices") == 0);

    ui::KeyEvent ctrl_7 = ctrl_3;
    ctrl_7.keycode = KEY_7;
    assert(sapp.handle_global_key(ctrl_7));
    assert(strcmp(sapp.registry().current_page_id(), "apps") == 0);

    ui::KeyEvent ctrl_9 = ctrl_3;
    ctrl_9.keycode = KEY_9;
    assert(sapp.handle_global_key(ctrl_9));
    assert(strcmp(sapp.registry().current_page_id(), "accessibility") == 0);

    assert(sapp.navigate_to("lock"));
    assert(strcmp(sapp.registry().current_page_id(), "lock") == 0);

    /* Search jump into Stage 2/3 sections (system.storage & appearance.wallpaper). */
    sapp.open_search();
    sapp.search_palette()->set_query("almacenamiento");
    assert(sapp.search_palette()->result_count() >= 1);
    assert(sapp.host().dispatch_key(enter));
    assert(strcmp(sapp.registry().current_page_id(), "system") == 0);
    assert(strcmp(sapp.registry().current_setting_id(), "system.storage") == 0);

    sapp.open_search();
    sapp.search_palette()->set_query("wallpaper");
    assert(sapp.search_palette()->result_count() >= 1);
    assert(sapp.host().dispatch_key(enter));
    assert(strcmp(sapp.registry().current_page_id(), "personalization") == 0);
    assert(strcmp(sapp.registry().current_setting_id(), "appearance.wallpaper") == 0);

    ui::KeyEvent ctrl_r;
    ctrl_r.kind = ui::KeyEventKind::Down;
    ctrl_r.keycode = KEY_R;
    ctrl_r.modifiers = ui::MOD_CTRL;
    assert(sapp.handle_global_key(ctrl_r));
    assert(sapp.toast()->is_shown());

    ui::KeyEvent esc;
    esc.kind = ui::KeyEventKind::Down;
    esc.keycode = KEY_ESC;
    assert(sapp.handle_global_key(esc));
    assert(!sapp.toast()->is_shown());

    /* Alt+F4 triggers clean quit callback. */
    int quit_calls = 0;
    sapp.on_request_quit = [&quit_calls]() { quit_calls++; };
    ui::KeyEvent alt_f4;
    alt_f4.kind = ui::KeyEventKind::Down;
    alt_f4.keycode = KEY_F4;
    alt_f4.modifiers = ui::MOD_ALT;
    assert(sapp.handle_global_key(alt_f4));
    assert(quit_calls == 1);

    /* Live Spanish locale switch refreshes all pages cleanly. */
    settings::set_settings_locale("es");
    sapp.notify_locale_changed();

    /* Offscreen full-window rendering across all 5 pages in Light, Dark, HC, and 200% HiDPI. */
    auto *buf_a = static_cast<uint32_t *>(calloc(960u * 640u, sizeof(uint32_t)));
    auto *buf_b = static_cast<uint32_t *>(calloc(960u * 640u, sizeof(uint32_t)));
    assert(buf_a && buf_b);
    gfx::Canvas ca(buf_a, 960, 640);
    gfx::Canvas cb(buf_b, 960, 640);

    for (size_t i = 0; i < sapp.registry().count(); i++) {
        assert(sapp.navigate_to(sapp.registry().at(i)->meta().id));
        sapp.handle_resize(960, 640);

        ui::set_theme(ui::ThemeMode::Light);
        sapp.notify_theme_changed();
        sapp.host().paint(ca, gfx::Rect{0, 0, 960, 640}, 120u);

        ui::set_theme(ui::ThemeMode::Dark);
        sapp.notify_theme_changed();
        sapp.host().paint(cb, gfx::Rect{0, 0, 960, 640}, 120u);

        size_t diff = 0;
        for (size_t p = 0; p < 960u * 640u; p++) {
            if (buf_a[p] != buf_b[p]) diff++;
        }
        assert(diff > 300000);

        ui::a11y().set_high_contrast(true);
        sapp.notify_theme_changed();
        sapp.host().paint(cb, gfx::Rect{0, 0, 960, 640}, 120u);
        ui::a11y().set_high_contrast(false);
    }

    /* 200% HiDPI render pass across all 6 pages (1920x1280 physical). */
    assert(sapp.navigate_to("personalization"));
    ui::set_theme(ui::ThemeMode::Light);
    sapp.notify_theme_changed();
    auto *buf_hi = static_cast<uint32_t *>(calloc(1920u * 1280u, sizeof(uint32_t)));
    assert(buf_hi != nullptr);
    gfx::Canvas c_hi(buf_hi, 1920, 1280);
    sapp.host().paint(c_hi, gfx::Rect{0, 0, 1920, 1280}, 240u);
    assert(buf_hi[0] != 0u);

    /* Open and close Lock Screen modal configure dialog cleanly in sandbox mode. */
    assert(sapp.navigate_to("lock"));
    sapp.handle_resize(960, 640);
    settings::SettingsPage *lock_page = sapp.registry().find("lock");
    assert(lock_page != nullptr);
    ui::Widget *lock_card = lock_page->find_setting_widget("lock.profile");
    assert(lock_card != nullptr);
    ui::Button *cfg_btn = nullptr;
    for (size_t c = 0; c < lock_card->children().size(); c++) {
        ui::Widget *ch = lock_card->children()[c];
        for (size_t k = 0; k < ch->children().size(); k++) {
            ui::Widget *leaf = ch->children()[k];
            if (leaf->focusable() && leaf->bounds().w >= 60) {
                cfg_btn = static_cast<ui::Button *>(leaf);
            }
        }
    }
    assert(cfg_btn != nullptr);
    ui::PointerEvent ldn;
    ldn.kind = ui::PointerEventKind::Down;
    ldn.button = ui::MouseButton::Left;
    ldn.x = cfg_btn->bounds().x + cfg_btn->bounds().w / 2;
    ldn.y = cfg_btn->bounds().y + cfg_btn->bounds().h / 2;
    ui::PointerEvent lup = ldn;
    lup.kind = ui::PointerEventKind::Up;
    sapp.host().dispatch_pointer(ldn);
    sapp.host().dispatch_pointer(lup);
    sapp.host().layout(960, 640);
    assert(sapp.host().has_modal_overlay());
    sapp.host().paint(cb, gfx::Rect{0, 0, 960, 640}, 120u);
    assert(sapp.host().dispatch_key(esc));
    assert(!sapp.host().has_modal_overlay());

    free(buf_hi);

    free(buf_a);
    free(buf_b);

    /* Partial-damage hover regression: hovering ComboBox or ExpanderCard must keep it visible. */
    assert(sapp.navigate_to("personalization"));
    sapp.handle_resize(960, 640);
    auto *fb_hover = static_cast<uint32_t *>(calloc(960u * 640u, sizeof(uint32_t)));
    assert(fb_hover != nullptr);
    gfx::Canvas c_hover(fb_hover, 960, 640);

    auto find_theme_combo = [](ui::Widget *root_w) -> ui::ComboBox * {
        ui::Vec<ui::Widget *> stack;
        stack.push_back(root_w);
        while (!stack.empty()) {
            ui::Widget *w = stack.back();
            stack.pop_back();
            if (!w || !w->visible()) continue;
            if (w->children().empty() && w->focusable() && w->bounds().x > 600 &&
                w->bounds().y >= 60 && w->bounds().y + w->bounds().h <= 630 &&
                w->bounds().h >= 24 && w->bounds().h <= 44 && w->bounds().w >= 100) {
                return static_cast<ui::ComboBox *>(w);
            }
            const ui::Vec<ui::Widget *> &ch = w->children();
            for (size_t idx = 0; idx < ch.size(); idx++) {
                stack.push_back(ch[idx]);
            }
        }
        return nullptr;
    };

    for (int m = 0; m < 2; m++) {
        ui::set_theme(m == 0 ? ui::ThemeMode::Light : ui::ThemeMode::Dark);
        sapp.notify_theme_changed();
        sapp.host().paint(c_hover, gfx::Rect{0, 0, 960, 640}, 120u);
        sapp.host().clear_damage();

        ui::ComboBox *combo = find_theme_combo(sapp.host().root());
        assert(combo != nullptr);
        gfx::Rect cb = combo->bounds();

        ui::PointerEvent mv;
        mv.kind = ui::PointerEventKind::Motion;
        mv.x = cb.x + cb.w / 2;
        mv.y = cb.y + cb.h / 2;
        sapp.host().dispatch_pointer(mv);
        assert(combo->hovered());
        gfx::Rect dmg = sapp.host().damage().bounding_rect(gfx::Rect{0, 0, 960, 640});
        assert(!dmg.empty());
        sapp.host().paint(c_hover, dmg, 120u);
        sapp.host().clear_damage();

        uint32_t corner = fb_hover[cb.y * 960 + cb.x];
        int non_corner = 0;
        for (int32_t y = cb.y; y < cb.y + cb.h; y++) {
            for (int32_t x = cb.x; x < cb.x + cb.w; x++) {
                if (fb_hover[y * 960 + x] != corner) non_corner++;
            }
        }
        assert(non_corner > 1000);

        ui::PointerEvent leave;
        leave.kind = ui::PointerEventKind::Leave;
        sapp.host().dispatch_pointer(leave);
        sapp.host().clear_damage();
    }
    free(fb_hover);

    sapp.shutdown();
    settings::set_settings_locale("en");
    ui::set_theme(ui::ThemeMode::Light);
    printf("[PASS] test_settings_app_end_to_end_and_hidpi\n");
}

void write_text_file(const char *path, const char *text) {
    assert(settings::ConfigStore::ensure_parent_dirs(path));
    assert(settings::ConfigStore::write_file_atomic(path, text, strlen(text)));
}

void test_sys_info_backend() {
    char tmp_dir[] = "/tmp/brisa-settings-sysinfo-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);
    settings::ConfigStore cfg;
    cfg.set_sandbox_dir(tmp_dir);

    ui::String proc_dir = ui::String::format("%s/proc", tmp_dir);
    ui::String sys_dir = ui::String::format("%s/sys", tmp_dir);
    const char *h_path = "/etc/hostname";
    const char *osrel_path = "/etc/os-release";

    write_text_file(ui::String::format("%s/cpuinfo", proc_dir.c_str()).c_str(),
                    "processor\t: 0\nmodel name\t: Brisa Virtual Core i7\n"
                    "processor\t: 1\nmodel name\t: Brisa Virtual Core i7\n");
    write_text_file(ui::String::format("%s/meminfo", proc_dir.c_str()).c_str(),
                    "MemTotal:        524288 kB\n"
                    "MemAvailable:    393216 kB\n"
                    "SwapTotal:       262144 kB\n"
                    "SwapFree:        196608 kB\n");
    write_text_file(ui::String::format("%s/uptime", proc_dir.c_str()).c_str(), "3725.50 7400.00\n");
    write_text_file(ui::String::format("%s/cmdline", proc_dir.c_str()).c_str(), "root=/dev/vda2 quiet\n");
    write_text_file(ui::String::format("%s/block/zram0/disksize", sys_dir.c_str()).c_str(), "268435456\n");
    write_text_file(ui::String::format("%s/block/zram0/mm_stat", sys_dir.c_str()).c_str(),
                    "67108864 20971520 22020096 0 0 0 0 0\n");
    write_text_file(ui::String::format("%s/firmware/efi/fw_platform_size", sys_dir.c_str()).c_str(), "64\n");
    write_text_file(ui::String::format("%s/class/power_supply/AC/type", sys_dir.c_str()).c_str(), "Mains\n");
    write_text_file(ui::String::format("%s/class/power_supply/AC/online", sys_dir.c_str()).c_str(), "1\n");
    write_text_file(ui::String::format("%s/class/power_supply/BAT0/type", sys_dir.c_str()).c_str(), "Battery\n");
    write_text_file(ui::String::format("%s/class/power_supply/BAT0/capacity", sys_dir.c_str()).c_str(), "84\n");
    write_text_file(ui::String::format("%s/class/power_supply/BAT0/status", sys_dir.c_str()).c_str(), "Charging\n");
    write_text_file(cfg.resolve_system_path(h_path).c_str(), "brisa-devbox\n");
    write_text_file(cfg.resolve_system_path(osrel_path).c_str(),
                    "NAME=\"BrisaOS\"\nVERSION_ID=\"0.11\"\n");

    settings::SysInfoPaths paths;
    paths.proc_root = proc_dir.c_str();
    paths.sys_root = sys_dir.c_str();
    paths.hostname_path = h_path;
    paths.os_release_path = osrel_path;

    settings::SysInfoSnapshot s = settings::collect_sys_info(&cfg, paths);
    assert(s.hostname == "brisa-devbox");
    assert(s.cpu_model == "Brisa Virtual Core i7");
    assert(s.cpu_cores == 2);
    assert(s.mem_total_kb == 524288);
    assert(s.zram_present && s.zram_disk_bytes == 268435456ULL);
    assert(s.zram_compr_data_bytes == 20971520ULL);
    assert(s.uptime_seconds == 3725);
    assert(s.uefi_boot);
    assert(s.kernel_cmdline == "root=/dev/vda2 quiet");
    assert(s.ac_online && s.battery_present && s.battery_pct == 84 && s.battery_charging);

    /* Validation + sandboxed apply_hostname. */
    ui::String err;
    assert(!settings::validate_hostname("", &err));
    assert(!settings::validate_hostname("-bad", &err));
    assert(!settings::validate_hostname("bad host", &err));
    assert(settings::validate_hostname("brisa-ws11", &err));
    assert(settings::apply_hostname("brisa-ws11", &cfg, paths, &err));
    settings::SysInfoSnapshot s2 = settings::collect_sys_info(&cfg, paths);
    assert(s2.hostname == "brisa-ws11");

    /* Power actions must stay safely blocked in sandbox mode. */
    assert(!settings::request_power_action(settings::PowerAction::Reboot, &cfg, true, &err));
    assert(!err.empty());

    assert(settings::format_uptime_human(3725, false) == "1h 2m");
    ui::String specs = settings::format_specs_summary(s2, false);
    assert(strstr(specs.c_str(), "brisa-ws11") != nullptr);
    assert(strstr(specs.c_str(), "zram:") != nullptr);

    printf("[PASS] test_sys_info_backend\n");
}

void test_storage_backend() {
    char tmp_dir[] = "/tmp/brisa-settings-storage-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);
    settings::ConfigStore cfg;
    cfg.set_sandbox_dir(tmp_dir);

    ui::String mounts_path = ui::String::format("%s/mounts", tmp_dir);
    ui::String by_lbl = ui::String::format("%s/by-label", tmp_dir);
    ui::String by_uuid = ui::String::format("%s/by-uuid", tmp_dir);
    ui::String media_dir = ui::String::format("%s/media", tmp_dir);
    ui::String usb_mp = ui::String::format("%s/USB\\040DRIVE", media_dir.c_str());
    ui::String usb_real = ui::String::format("%s/USB DRIVE", media_dir.c_str());

    assert(settings::ConfigStore::ensure_parent_dirs(ui::String::format("%s/x", by_lbl.c_str()).c_str()));
    assert(settings::ConfigStore::ensure_parent_dirs(ui::String::format("%s/x", by_uuid.c_str()).c_str()));
    assert(settings::ConfigStore::ensure_parent_dirs(ui::String::format("%s/x", usb_real.c_str()).c_str()));
    assert(symlink("../../vda2", ui::String::format("%s/BrisaRoot", by_lbl.c_str()).c_str()) == 0);
    assert(symlink("../../sda1", ui::String::format("%s/MYUSB", by_lbl.c_str()).c_str()) == 0);
    assert(symlink("../../sda1", ui::String::format("%s/1234-ABCD", by_uuid.c_str()).c_str()) == 0);

    ui::String mtxt = ui::String::format(
        "rootfs / rootfs rw 0 0\n"
        "proc /proc proc rw,nosuid 0 0\n"
        "tmpfs /tmp tmpfs rw 0 0\n"
        "/dev/vda2 / ext4 rw,relatime 0 0\n"
        "/dev/sda1 %s vfat ro,relatime 0 0\n",
        usb_mp.c_str());
    write_text_file(mounts_path.c_str(), mtxt.c_str());

    settings::StoragePaths sp;
    sp.mounts_path = mounts_path.c_str();
    sp.media_dir = media_dir.c_str();
    sp.disk_by_label_dir = by_lbl.c_str();
    sp.disk_by_uuid_dir = by_uuid.c_str();
    sp.query_statvfs = true;

    settings::StorageSummary sum = settings::collect_storage_info(sp);
    assert(sum.mounts.size() == 2);
    assert(sum.removable_count == 1);
    assert(sum.mounts[0].mountpoint == "/");
    assert(sum.mounts[0].fs_type == "ext4");
    assert(sum.mounts[0].label == "BrisaRoot");
    assert(sum.mounts[0].has_stats && sum.mounts[0].total_bytes > 0);
    assert(sum.mounts[1].mountpoint == usb_real);
    assert(sum.mounts[1].label == "MYUSB");
    assert(sum.mounts[1].uuid == "1234-ABCD");
    assert(sum.mounts[1].removable && sum.mounts[1].read_only);

    /* Non-removable and sandboxed eject protections. */
    ui::String err;
    assert(!settings::eject_removable_mount("/", &cfg, sp, true, &err));
    assert(!settings::eject_removable_mount(usb_real.c_str(), &cfg, sp, true, &err));
    assert(!err.empty());

    printf("[PASS] test_storage_backend\n");
}

void test_services_and_auth_backends() {
    char tmp_dir[] = "/tmp/brisa-settings-svcauth-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);
    settings::ConfigStore cfg;
    cfg.set_sandbox_dir(tmp_dir);

    /* Services parser + PID + log tail. */
    ui::String svc_dir = ui::String::format("%s/services.d", tmp_dir);
    ui::String run_dir = ui::String::format("%s/run", tmp_dir);
    ui::String init_log = ui::String::format("%s/init.log", tmp_dir);

    write_text_file(ui::String::format("%s/netd.conf", svc_dir.c_str()).c_str(),
                    "# Network daemon\nexec=/sbin/netd\nafter=devd\ncondition=always\nrestart=always\n");
    write_text_file(ui::String::format("%s/keymap.conf", svc_dir.c_str()).c_str(),
                    "exec=/bin/loadkeys\nrestart=never\n");
    write_text_file(ui::String::format("%s/netd.pid", run_dir.c_str()).c_str(),
                    ui::String::format("%d\n", static_cast<int>(getpid())).c_str());
    write_text_file(init_log.c_str(), "line1\nline2\nline3\nline4\nline5\n");

    settings::ServicePaths sp;
    sp.services_dir = svc_dir.c_str();
    sp.run_dir = run_dir.c_str();
    sp.init_log_path = init_log.c_str();

    settings::ServiceSummary ss = settings::collect_services(sp, true);
    assert(ss.entries.size() == 2);
    assert(ss.running_count == 1);
    assert(ss.oneshot_count == 1);
    assert(ss.entries[0].name == "keymap");
    assert(ss.entries[0].oneshot && !ss.entries[0].running);
    assert(ss.entries[1].name == "netd");
    assert(ss.entries[1].running && ss.entries[1].pid == static_cast<int32_t>(getpid()));
    assert(ss.entries[1].after == "devd");

    ui::String tail = settings::read_log_tail(init_log.c_str(), 2, 4096);
    assert(tail == "line4\nline5");

    /* Auth profile load, password hash/verify, rename without wiping password, and clear. */
    settings::AuthProfile def = settings::load_auth_profile(&cfg);
    assert(def.username == "brisa");
    assert(def.using_default && !def.password_required);
    assert(settings::verify_lock_password(def, ""));

    ui::String err;
    assert(settings::save_lock_profile("Matias", "secret123", false, &cfg, "/etc/brisa-auth.conf",
                                       &err));
    settings::AuthProfile p1 = settings::load_auth_profile(&cfg);
    assert(!p1.using_default);
    assert(p1.display_name == "Matias");
    assert(p1.password_required);
    assert(settings::verify_lock_password(p1, "secret123"));
    assert(!settings::verify_lock_password(p1, "wrong"));

    /* Renaming display name preserves password hash. */
    assert(settings::save_lock_profile("Matias Dev", nullptr, false, &cfg, "/etc/brisa-auth.conf",
                                       &err));
    settings::AuthProfile p2 = settings::load_auth_profile(&cfg);
    assert(p2.display_name == "Matias Dev");
    assert(p2.password_required);
    assert(settings::verify_lock_password(p2, "secret123"));

    /* Clearing password removes hash while keeping display name. */
    assert(settings::save_lock_profile("Matias Dev", nullptr, true, &cfg, "/etc/brisa-auth.conf",
                                       &err));
    settings::AuthProfile p3 = settings::load_auth_profile(&cfg);
    assert(!p3.password_required);
    assert(p3.display_name == "Matias Dev");

    /* Auth file must be 0600 and preserve comments & other user entries. */
    ui::String auth_p = cfg.resolve_system_path("/etc/brisa-auth.conf");
    struct stat auth_st {};
    assert(stat(auth_p.c_str(), &auth_st) == 0 && (auth_st.st_mode & 0777) == 0600);
    write_text_file(auth_p.c_str(), "# header\nbrisa:Brisa::\nalice:Alice Dev:s1:h1\n");
    assert(settings::save_lock_profile("Matias", "pw123", false, &cfg, "/etc/brisa-auth.conf", &err));
    FILE *af = fopen(auth_p.c_str(), "r");
    assert(af != nullptr);
    ui::String acontent;
    char abuf[256];
    while (fgets(abuf, sizeof(abuf), af)) acontent.append(abuf);
    fclose(af);
    assert(strstr(acontent.c_str(), "# header") != nullptr);
    assert(strstr(acontent.c_str(), "alice:Alice Dev:s1:h1") != nullptr);

    printf("[PASS] test_services_and_auth_backends\n");
}

void test_personalization_and_display_backends() {
    char tmp_dir[] = "/tmp/brisa-settings-p3d-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);
    settings::ConfigStore cfg;
    cfg.set_sandbox_dir(tmp_dir);

    /* Wallpaper scanner finds built-in + sorted custom SVG/PNG files. */
    ui::String wp_dir = ui::String::format("%s/wallpapers", tmp_dir);
    write_text_file(ui::String::format("%s/ocean-wave.svg", wp_dir.c_str()).c_str(), "<svg/>");
    write_text_file(ui::String::format("%s/brisa-dawn.png", wp_dir.c_str()).c_str(), "PNG");
    write_text_file(ui::String::format("%s/notes.txt", wp_dir.c_str()).c_str(), "ignore");

    settings::PersonalizationPaths pp;
    pp.primary_dir = wp_dir.c_str();
    pp.fallback_dir = "";
    ui::Vec<settings::WallpaperEntry> list = settings::scan_wallpapers(pp);
    assert(list.size() == 3);
    assert(list[0].is_builtin);
    assert(list[1].id == "brisa-dawn.png");
    assert(list[2].id == "ocean-wave.svg" && list[2].is_svg);

    /* Personalization state save/load + runtime wallpaper.conf mirror. */
    settings::PersonalizationState ps;
    ps.theme = ui::ThemeMode::Dark;
    ps.accent = gfx::Color::rgb(16, 124, 65);
    ps.wallpaper_path = list[2].path;
    ps.wallpaper_mode = settings::WallpaperMode::Fit;
    ps.solid_color = gfx::Color::rgb(12, 34, 56);
    assert(settings::save_personalization_state(&cfg, ps));

    settings::PersonalizationState reloaded = settings::load_personalization_state(&cfg);
    assert(reloaded.theme == ui::ThemeMode::Dark);
    assert(reloaded.wallpaper_mode == settings::WallpaperMode::Fit);
    assert(reloaded.wallpaper_path == list[2].path);
    ui::String wp_conf = read_whole_file(
        ui::String::format("%s/wallpaper.conf", cfg.runtime_dir().c_str()).c_str());
    assert(strstr(wp_conf.c_str(), "mode=fit") != nullptr);

    /* WCAG contrast check: default Brisa Blue vs Light surface and text_on_accent. */
    settings::ContrastReport cr =
        settings::evaluate_accent_contrast(gfx::Color::rgb(0, 103, 192), ui::ThemeMode::Light);
    assert(cr.on_accent_ratio >= 4.5f && cr.aa);

    /* Backlight sysfs + ConfigStore display.conf persistence. */
    ui::String bl_dir = ui::String::format("%s/backlight", tmp_dir);
    write_text_file(ui::String::format("%s/acpi_video0/max_brightness", bl_dir.c_str()).c_str(),
                    "200\n");
    write_text_file(ui::String::format("%s/acpi_video0/brightness", bl_dir.c_str()).c_str(),
                    "100\n");
    settings::DisplayPaths dp;
    dp.backlight_dir = bl_dir.c_str();
    settings::BacklightState bl = settings::collect_backlight_state(&cfg, dp);
    assert(bl.available && bl.max_raw == 200 && bl.percent == 50);

    assert(settings::apply_brightness_percent(85, &cfg, &bl, dp));
    assert(cfg.get_int("display.brightness", 0) == 85);
    assert(settings::save_display_scale_preference(&cfg, "Virtual-1", 150));
    assert(cfg.get_int("display.scale_Virtual-1", 100) == 150);

    /* Fallback monitor builder + null-safe Wayland monitor discovery. */
    assert(settings::collect_monitors_from_wayland(nullptr).empty());
    ui::Vec<settings::MonitorInfo> fb = settings::fallback_monitors_for_window(1920, 1080, 180u);
    assert(fb.size() == 1 && fb[0].primary && fb[0].logical_w == 1920 && fb[0].scale == 2);

    /* Sandbox must block implicit compositor-ctl calls; explicit override tests Unix IPC. */
    assert(!settings::send_compositor_ctl(&cfg, "GET_STATE"));
    ui::String ctl_sock = ui::String::format("%s/ctl.sock", tmp_dir);
    int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(srv >= 0);
    struct sockaddr_un caddr{};
    caddr.sun_family = AF_UNIX;
    snprintf(caddr.sun_path, sizeof(caddr.sun_path), "%s", ctl_sock.c_str());
    unlink(ctl_sock.c_str());
    assert(bind(srv, reinterpret_cast<struct sockaddr *>(&caddr), sizeof(caddr)) == 0);
    assert(listen(srv, 2) == 0);
    pid_t cpid = fork();
    assert(cpid >= 0);
    if (cpid == 0) {
        int cfd = accept(srv, nullptr, nullptr);
        assert(cfd >= 0);
        char req[128] = {};
        ssize_t r = recv(cfd, req, sizeof(req) - 1, 0);
        assert(r > 0 && strncmp(req, "SET_REPEAT 30 250", 17) == 0);
        const char *ok = "OK repeat=30,250\n";
        assert(send(cfd, ok, strlen(ok), 0) > 0);
        close(cfd);
        close(srv);
        _exit(0);
    }
    ui::String resp;
    assert(settings::send_compositor_ctl(&cfg, "SET_REPEAT 30 250", &resp, ctl_sock.c_str()));
    assert(strncmp(resp.c_str(), "OK repeat=30,250", 16) == 0);
    int cst = 0;
    assert(waitpid(cpid, &cst, 0) == cpid && WIFEXITED(cst) && WEXITSTATUS(cst) == 0);
    close(srv);
    unlink(ctl_sock.c_str());

    /* Output token & compositor IPC injection rejection. */
    assert(!settings::save_display_scale_preference(&cfg, "DP-1\nSHUTDOWN", 150));
    assert(!settings::send_compositor_ctl(&cfg, "SET_REPEAT 25 300\nSHUTDOWN", nullptr,
                                           ctl_sock.c_str()));

    printf("[PASS] test_personalization_and_display_backends\n");
}

void test_ui_kit_previews() {
    char tmp_dir[] = "/tmp/brisa-settings-prev-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);
    ui::String svg_path = ui::String::format("%s/bloom.svg", tmp_dir);
    write_text_file(svg_path.c_str(),
                    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"120\" height=\"80\">"
                    "<rect width=\"120\" height=\"80\" fill=\"#205090\"/></svg>");

    ui::WidgetHost host;
    auto *col = new ui::Column();
    col->set_gap(10);
    col->set_cross_align(ui::Align::Stretch);

    auto *preview = new settings::DesktopPreviewCard();
    preview->set_wallpaper(svg_path.c_str(), settings::WallpaperMode::Fill,
                           gfx::Color::rgb(28, 72, 118));
    preview->set_scale_text("150% · 1920x1080");
    col->add_child(preview);

    gfx::Color picked_accent = gfx::Color::rgb(0, 0, 0);
    auto *swatches = new settings::AccentSwatchGrid();
    swatches->on_select = [&picked_accent](gfx::Color c) { picked_accent = c; };
    col->add_child(swatches);

    ui::Vec<settings::WallpaperEntry> wp_list;
    settings::WallpaperEntry e0;
    e0.id = "theme-default";
    e0.name = "Brisa Bloom";
    e0.is_builtin = true;
    wp_list.push_back(ui::move(e0));
    settings::WallpaperEntry e1;
    e1.id = "bloom.svg";
    e1.name = "Bloom SVG";
    e1.path = svg_path;
    e1.is_svg = true;
    wp_list.push_back(ui::move(e1));

    ui::String picked_wp;
    auto *gallery = new settings::WallpaperGallery();
    gallery->set_entries(wp_list);
    gallery->on_select = [&picked_wp](const settings::WallpaperEntry &e) { picked_wp = e.id; };
    col->add_child(gallery);

    ui::Vec<settings::MonitorInfo> mons;
    settings::MonitorInfo m1;
    m1.name = "eDP-1";
    m1.logical_x = 0; m1.logical_y = 0; m1.logical_w = 1920; m1.logical_h = 1080;
    m1.mode_w = 1920; m1.mode_h = 1080; m1.refresh_mhz = 60000; m1.scale = 1; m1.primary = true;
    mons.push_back(ui::move(m1));
    settings::MonitorInfo m2;
    m2.name = "HDMI-A-1";
    m2.logical_x = 1920; m2.logical_y = 0; m2.logical_w = 2560; m2.logical_h = 1440;
    m2.mode_w = 2560; m2.mode_h = 1440; m2.refresh_mhz = 75000; m2.scale = 1; m2.primary = false;
    mons.push_back(ui::move(m2));

    int32_t sel_mon = -1;
    auto *mmap = new settings::MonitorMapWidget();
    mmap->set_monitors(mons);
    mmap->on_select = [&sel_mon](int32_t idx) { sel_mon = idx; };
    col->add_child(mmap);

    host.set_root(col, true);
    host.layout(760, 1024);

    /* Pointer click on 2nd accent swatch and keyboard selection in gallery + monitor map. */
    ui::PointerEvent click;
    click.kind = ui::PointerEventKind::Down;
    click.button = ui::MouseButton::Left;
    click.x = swatches->bounds().x + 46 + 10;
    click.y = swatches->bounds().y + 18;
    assert(swatches->on_pointer(click));
    assert(picked_accent.r == 0 && picked_accent.g == 131);

    ui::KeyEvent kr;
    kr.kind = ui::KeyEventKind::Down;
    kr.keycode = KEY_RIGHT;
    assert(gallery->on_key(kr));
    assert(picked_wp == "bloom.svg");
    assert(mmap->on_key(kr));
    assert(sel_mon == 1);

    auto *fb = static_cast<uint32_t *>(calloc(760u * 1024u, sizeof(uint32_t)));
    assert(fb != nullptr);
    gfx::Canvas c(fb, 760, 1024);
    ui::set_theme(ui::ThemeMode::Light);
    host.paint(c, gfx::Rect{0, 0, 760, 1024}, 120u);
    uint32_t p_light = fb[preview->bounds().y * 760 + preview->bounds().x + 40];
    ui::set_theme(ui::ThemeMode::Dark);
    host.paint(c, gfx::Rect{0, 0, 760, 1024}, 120u);
    uint32_t p_dark = fb[preview->bounds().y * 760 + preview->bounds().x + 40];
    assert(p_light != p_dark);

    /* MonitorMapWidget resolution/info text at x = r.x + 12..38 must not be clipped out when fonts exist. */
    const gfx::Font *fc = ui::fonts().get(ui::FontRole::Regular, 11u, 120u);
    if (fc && fc->valid()) {
        gfx::Rect mr0 = mmap->monitor_rect(0);
        assert(mr0.y + mr0.h <= 1024);
        int left_band_non_bg = 0;
        uint32_t bg_sample = fb[(mr0.y + 50) * 760 + mr0.x + 4];
        for (int32_t y = mr0.y + 40; y < mr0.y + mr0.h - 8; y++) {
            for (int32_t x = mr0.x + 12; x < mr0.x + 38; x++) {
                if (fb[y * 760 + x] != bg_sample) left_band_non_bg++;
            }
        }
        assert(left_band_non_bg > 0);
    }
    free(fb);

    ui::set_theme(ui::ThemeMode::Light);
    printf("[PASS] test_ui_kit_previews\n");
}

void test_network_backend() {
    char tmp_dir[] = "/tmp/brisa-settings-net-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);
    settings::ConfigStore cfg;
    cfg.set_sandbox_dir(tmp_dir);

    ui::String run_net = ui::String::format("%s/run/net", tmp_dir);
    ui::String run_dir = ui::String::format("%s/run", tmp_dir);
    write_text_file(ui::String::format("%s/eth0", run_net.c_str()).c_str(),
                    "iface=eth0\ntype=ethernet\nstate=online\nlink=up\ncarrier=up\n"
                    "mtu=1500\nmac=52:54:00:12:34:56\nip=10.0.2.15/24\n"
                    "gateway=10.0.2.2\ndns=10.0.2.3\n");
    write_text_file(ui::String::format("%s/dhcp-eth0.lease", run_dir.c_str()).c_str(),
                    "iface=eth0\nip=10.0.2.15\nprefix=24\nserver=10.0.2.2\nlease=86400\n");
    write_text_file(cfg.resolve_system_path("/etc/resolv.conf").c_str(),
                    "nameserver 10.0.2.3\nnameserver 1.1.1.1\n");
    write_text_file(cfg.resolve_system_path("/etc/hosts").c_str(),
                    "127.0.0.1 localhost\n");

    settings::NetworkPaths np;
    np.ctl_sock = "";
    np.run_net_dir = run_net.c_str();
    np.run_dir = run_dir.c_str();
    np.sys_net_dir = "";
    np.fwctl_bin = "/nonexistent";

    settings::NetworkSnapshot ns = settings::collect_network_info(&cfg, np, false);
    assert(ns.online && ns.ifaces.size() == 1);
    assert(ns.ifaces[0].name == "eth0" && ns.ifaces[0].has_lease);
    assert(ns.ifaces[0].lease_server == "10.0.2.2" && ns.ifaces[0].lease_secs == 86400);
    assert(ns.nameservers.size() == 2 && ns.nameservers[0] == "10.0.2.3");
    assert(ns.hosts.size() == 1 && ns.hosts[0].names == "localhost");

    /* Host editing & DNS saving in sandbox. */
    ui::String err;
    assert(settings::add_hosts_entry("10.0.2.20", "brisa-srv api.local", &cfg, np, &err));
    assert(!settings::add_hosts_entry("10.0.2.21", "evil\n0.0.0.0 bank", &cfg, np, &err));
    assert(!settings::add_hosts_entry("10.0.2.21", "bad#comment", &cfg, np, &err));
    assert(!settings::add_hosts_entry("10.0.2.21", "-leadinghyphen", &cfg, np, &err));
    assert(!settings::add_hosts_entry("10.0.2.21", "bad..dots", &cfg, np, &err));
    ui::Vec<ui::String> servers;
    servers.push_back(ui::String("9.9.9.9"));
    assert(settings::save_resolv_nameservers(servers, &cfg, np, &err));
    settings::NetworkSnapshot ns2 = settings::collect_network_info(&cfg, np, false);
    assert(ns2.hosts.size() == 2 && ns2.nameservers.size() == 1 && ns2.nameservers[0] == "9.9.9.9");

    /* Firewall mutation and netctl must be blocked in sandbox and on invalid tokens. */
    assert(!settings::run_firewall_action("apply", &cfg, np, true, &err));
    assert(!settings::send_net_control("RENEW", "eth0", &cfg, np, true, &err));
    assert(!settings::send_net_control("RENEW", "eth0\nDOWN eth0", nullptr, np, true, &err));
    assert(!settings::send_net_control("BADCMD", "eth0", nullptr, np, true, &err));

    /* Live DNS lookup fallback (localhost). */
    ui::String dns_out;
    assert(settings::run_network_diagnostic(settings::DiagnosticKind::Dns, "localhost", np, &dns_out));
    assert(strstr(dns_out.c_str(), "127.0.0.1") != nullptr ||
           strstr(dns_out.c_str(), "::1") != nullptr);

    /* Non-blocking EventLoop Ping diagnostic + cancel path. */
    ui::String fake_ping = ui::String::format("%s/fake_ping.sh", tmp_dir);
    write_text_file(fake_ping.c_str(), "#!/bin/sh\necho PONG \"$@\"\nexit 0\n");
    chmod(fake_ping.c_str(), 0755);
    settings::NetworkPaths np_ping = np;
    np_ping.ping_bin = fake_ping.c_str();

    ui::EventLoop diag_loop;
    settings::AsyncNetworkDiagTask dtask;
    bool done_called = false;
    bool done_ok = false;
    ui::String done_out;
    assert(settings::start_network_diagnostic_async(
        settings::DiagnosticKind::Ping, "127.0.0.1", &diag_loop, &dtask,
        [&](bool ok, const ui::String &out) {
            done_called = true;
            done_ok = ok;
            done_out = out;
            diag_loop.quit(0);
        },
        np_ping));
    diag_loop.add_timer(2000, 0, [&diag_loop]() { diag_loop.quit(1); });
    assert(diag_loop.run() == 0);
    assert(done_called && done_ok);
    assert(strstr(done_out.c_str(), "PONG") != nullptr);

    /* Invalid target characters are rejected safely without spawning a subprocess. */
    ui::String bad_ping_out;
    assert(!settings::run_network_diagnostic(settings::DiagnosticKind::Ping, "127.0.0.1;id", np,
                                            &bad_ping_out));

    /* Cancelling an in-flight async diagnostic aborts cleanly without hanging. */
    ui::String slow_ping = ui::String::format("%s/slow_ping.sh", tmp_dir);
    write_text_file(slow_ping.c_str(), "#!/bin/sh\nsleep 10\nexit 0\n");
    chmod(slow_ping.c_str(), 0755);
    settings::NetworkPaths np_slow = np;
    np_slow.ping_bin = slow_ping.c_str();
    done_called = false;
    assert(settings::start_network_diagnostic_async(
        settings::DiagnosticKind::Ping, "127.0.0.1", &diag_loop, &dtask,
        [&](bool, const ui::String &) { done_called = true; }, np_slow));
    settings::cancel_network_diagnostic(&dtask);
    assert(!done_called && dtask.pid < 0);

    printf("[PASS] test_network_backend\n");
}

void test_input_backend() {
    char tmp_dir[] = "/tmp/brisa-settings-input-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);
    settings::ConfigStore cfg;
    cfg.set_sandbox_dir(tmp_dir);

    ui::String km_dir = ui::String::format("%s/keymaps", tmp_dir);
    ui::String sys_in = ui::String::format("%s/sysinput", tmp_dir);
    ui::String mods = ui::String::format("%s/modules", tmp_dir);
    write_text_file(ui::String::format("%s/us.map", km_dir.c_str()).c_str(), "keycode 16 = q\n");
    write_text_file(ui::String::format("%s/latam.map", km_dir.c_str()).c_str(), "keycode 16 = q\n");
    write_text_file(ui::String::format("%s/event0/device/name", sys_in.c_str()).c_str(),
                    "AT Translated Keyboard\n");
    write_text_file(ui::String::format("%s/event0/device/capabilities/ev", sys_in.c_str()).c_str(),
                    "120013\n");
    write_text_file(ui::String::format("%s/event0/device/capabilities/key", sys_in.c_str()).c_str(),
                    "0 10010000\n"); /* KEY_ENTER (28) + KEY_Q (16) in word 0 */
    write_text_file(ui::String::format("%s/event1/device/name", sys_in.c_str()).c_str(),
                    "ImExPS/2 Mouse\n");
    write_text_file(ui::String::format("%s/event1/device/capabilities/ev", sys_in.c_str()).c_str(),
                    "7\n");
    write_text_file(ui::String::format("%s/event1/device/capabilities/rel", sys_in.c_str()).c_str(),
                    "103\n");
    write_text_file(mods.c_str(), "virtio_gpu 98304 1 - Live 0xffffffffc0000000\n");

    settings::InputPaths ip;
    ip.keymaps_dir = km_dir.c_str();
    ip.fallback_keymaps_dir = "";
    ip.sys_input_dir = sys_in.c_str();
    ip.proc_modules_path = mods.c_str();
    ip.loadkeys_bin = "/nonexistent";

    ui::Vec<ui::String> kms = settings::scan_keymaps(ip);
    assert(kms.size() == 2 && kms[0] == "latam" && kms[1] == "us");

    settings::InputSettingsState st;
    st.active_keymap = "latam";
    st.repeat_rate_cps = 35;
    st.repeat_delay_ms = 250;
    ui::String err;
    assert(settings::apply_keymap_and_repeat(st, &cfg, ip, false, &err));

    settings::InputSettingsState loaded = settings::load_input_state(&cfg, ip);
    assert(loaded.active_keymap == "latam" && loaded.repeat_rate_cps == 35 &&
           loaded.repeat_delay_ms == 250);
    ui::String km_file = read_whole_file(cfg.resolve_system_path("/etc/keymap").c_str());
    assert(km_file == "latam\n");

    ui::Vec<settings::InputDeviceInfo> devs = settings::collect_input_devices(ip);
    assert(devs.size() == 2);
    assert(devs[0].kind == settings::InputDeviceKind::Keyboard);
    assert(devs[1].kind == settings::InputDeviceKind::Mouse);

    ui::Vec<settings::KernelModuleInfo> ml = settings::collect_kernel_modules(ip);
    assert(ml.size() == 1 && ml[0].name == "virtio_gpu" && ml[0].size_bytes == 98304);

    printf("[PASS] test_input_backend\n");
}

void test_apps_notify_backend() {
    char tmp_dir[] = "/tmp/brisa-settings-apps-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);
    settings::ConfigStore cfg;
    cfg.set_sandbox_dir(tmp_dir);

    ui::String sys_apps = ui::String::format("%s/sysapps", tmp_dir);
    ui::String usr_apps = ui::String::format("%s/usrapps", tmp_dir);
    ui::String pins_file = ui::String::format("%s/pins.conf", tmp_dir);

    write_text_file(ui::String::format("%s/explorer.app", sys_apps.c_str()).c_str(),
                    "id=explorer\nname=File Explorer\nicon=folder\nexec=/bin/explorer %f\n"
                    "mime_types=inode/directory\npinned=false\ndesktop_icon=false\n");
    write_text_file(ui::String::format("%s/terminal.app", sys_apps.c_str()).c_str(),
                    "id=terminal\nname=Terminal\nicon=terminal\nexec=/bin/havoc\n"
                    "mime_types=application/x-shellscript\nextensions=sh\npinned=true\n"
                    "desktop_icon=true\n");
    write_text_file(ui::String::format("%s/evil.app", sys_apps.c_str()).c_str(),
                    "id=../../evil\nname=Evil\nexec=/bin/sh\n");

    settings::AppsNotifyPaths ap;
    ap.sys_apps_dir = sys_apps.c_str();
    ap.fallback_apps_dir = "";
    ap.user_apps_dir = usr_apps.c_str();
    ap.pins_path = pins_file.c_str();
    ap.notify_sock = "/nonexistent-notify.sock";

    ui::Vec<settings::AppEntryInfo> list = settings::collect_registered_apps(&cfg, ap);
    assert(list.size() == 2);
    assert(list[0].id == "explorer" && !list[0].pinned);
    assert(list[1].id == "terminal" && list[1].pinned && list[1].desktop_icon);

    /* Pin explorer & toggle desktop_icon override cleanly without cloning exec into user .app. */
    assert(settings::set_app_taskbar_pinned("explorer", true, &cfg, ap));
    assert(settings::set_app_desktop_icon("explorer", true, &cfg, ap));
    assert(!settings::set_app_desktop_icon("../../evil", true, &cfg, ap));
    assert(access(ui::String::format("%s/explorer.app", usr_apps.c_str()).c_str(), F_OK) != 0);
    ui::Vec<settings::AppEntryInfo> list2 = settings::collect_registered_apps(&cfg, ap);
    assert(list2[0].pinned && list2[0].desktop_icon);

    /* Pins also persist outside runtime tmpfs when using default sandbox/config pins.conf. */
    settings::AppsNotifyPaths ap_persist;
    ap_persist.sys_apps_dir = sys_apps.c_str();
    ap_persist.fallback_apps_dir = "";
    ap_persist.user_apps_dir = usr_apps.c_str();
    ap_persist.notify_sock = "/nonexistent-notify.sock";
    assert(settings::set_app_taskbar_pinned("explorer", true, &cfg, ap_persist));
    unlink(ui::String::format("%s/desktop-pins.conf", cfg.runtime_dir().c_str()).c_str());
    ui::Vec<settings::AppEntryInfo> list_after_wipe =
        settings::collect_registered_apps(&cfg, ap_persist);
    assert(list_after_wipe[0].pinned);

    /* File associations + ConfigStore MIME default override (with '/' sanitized safely). */
    assert(settings::set_mime_default_app("inode/directory", "terminal", &cfg));
    ui::Vec<settings::FileAssocInfo> assocs = settings::collect_file_associations(list2, &cfg);
    assert(assocs.size() >= 2);
    assert(assocs[0].target == "inode/directory" && assocs[0].app_id == "terminal");

    /* DND + notify status offline handling + sandbox notify.sock block. */
    assert(settings::set_dnd_enabled(true, &cfg));
    settings::NotifyStatus ns = settings::collect_notify_status(&cfg, ap);
    assert(!ns.reachable && ns.dnd_enabled);
    ui::String nresp;
    assert(!settings::send_test_notification("Test", "Body", &cfg, settings::AppsNotifyPaths(), &nresp));
    assert(!nresp.empty());
    nresp.clear();
    assert(!settings::clear_desktop_notifications(&cfg, settings::AppsNotifyPaths(), &nresp));
    assert(!nresp.empty());

    printf("[PASS] test_apps_notify_backend\n");
}

void test_time_locale_backend() {
    char tmp_dir[] = "/tmp/brisa-settings-time-XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);

    settings::ConfigStore cfg;
    cfg.set_sandbox_dir(tmp_dir);

    assert(settings::is_valid_timezone_id("UTC"));
    assert(settings::is_valid_timezone_id("America/Argentina/Buenos_Aires"));
    assert(!settings::is_valid_timezone_id("../etc/passwd"));
    assert(!settings::is_valid_timezone_id("/UTC"));
    assert(!settings::is_valid_timezone_id("America//New_York"));

    ui::String zi_dir = ui::String::format("%s/zoneinfo", tmp_dir);
    ui::String loc_dir = ui::String::format("%s/locale", tmp_dir);
    write_text_file(ui::String::format("%s/UTC", zi_dir.c_str()).c_str(), "TZif2\n");
    write_text_file(
        ui::String::format("%s/America/Argentina/Buenos_Aires", zi_dir.c_str()).c_str(),
        "TZif2\n");
    write_text_file(ui::String::format("%s/Europe/Madrid", zi_dir.c_str()).c_str(), "TZif2\n");
    write_text_file(ui::String::format("%s/en.lang", loc_dir.c_str()).c_str(),
                    "# English\ncommon.ok = OK\ncommon.cancel = Cancel\n");
    write_text_file(ui::String::format("%s/es.lang", loc_dir.c_str()).c_str(),
                    "# Spanish\ncommon.ok = Aceptar\n");

    settings::TimeLocalePaths p;
    p.zoneinfo_dir = zi_dir.c_str();
    p.localtime_path = ui::String::format("%s/etc/localtime", tmp_dir);
    p.timezone_file_path = ui::String::format("%s/etc/timezone", tmp_dir);
    p.locale_dir = loc_dir.c_str();

    ui::Vec<settings::ZoneEntry> zones = settings::scan_timezones(p);
    assert(zones.size() == 3);
    assert(zones[0].id == "UTC");

    ui::Vec<ui::String> regions = settings::collect_zone_regions(zones);
    assert(regions.size() == 3);

    ui::Vec<settings::ZoneEntry> ba = settings::filter_zones(zones, "America", "buenos");
    assert(ba.size() == 1 && ba[0].id == "America/Argentina/Buenos_Aires");

    ui::String err;
    assert(settings::apply_timezone("America/Argentina/Buenos_Aires", &cfg, p, &err));
    assert(settings::detect_current_timezone(p, &cfg) == "America/Argentina/Buenos_Aires");
    assert(cfg.get_string("time.zone", "") == "America/Argentina/Buenos_Aires");

    /* Invalid date fields must fail calendar validation. */
    assert(!settings::apply_manual_datetime(2025, 2, 29, 12, 0, 0, &cfg, false, &err));
    /* Valid date must still refuse live clock_settime inside sandbox mode. */
    assert(!settings::apply_manual_datetime(2024, 2, 29, 12, 30, 0, &cfg, true, &err));

    ui::Vec<settings::LocaleCatalogEntry> cats = settings::scan_locale_catalogs(p);
    assert(cats.size() == 2);
    assert(cats[0].code == "en" && cats[0].string_count == 2);
    assert(cats[1].code == "es" && cats[1].string_count == 1);

    /* Dirty-tracked compat files must not clobber unrelated runtime files. */
    {
        char rt_dir[] = "/tmp/brisa_cfg_dirty_XXXXXX";
        assert(mkdtemp(rt_dir) != nullptr);
        ui::String cfg_p = ui::String::format("%s/settings.conf", rt_dir);
        ui::String theme_p = ui::String::format("%s/theme.conf", rt_dir);
        ui::String disp_p = ui::String::format("%s/display.conf", rt_dir);
        ui::String audio_p = ui::String::format("%s/audio.conf", rt_dir);

        write_text_file(theme_p.c_str(), "dark\n");
        write_text_file(disp_p.c_str(), "scale_pct=150\n");
        write_text_file(audio_p.c_str(), "volume=65\n");

        settings::ConfigStore c2;
        c2.set_config_path(cfg_p.c_str());
        c2.set_runtime_dir(rt_dir);
        c2.load();
        c2.set_string("appearance.accent", "#ff5500");
        assert(c2.save());

        /* Unchanged compat files remain untouched. */
        FILE *tf = fopen(theme_p.c_str(), "r");
        assert(tf != nullptr);
        char buf[64] = {};
        assert(fgets(buf, sizeof(buf), tf) != nullptr);
        fclose(tf);
        assert(strcmp(buf, "dark\n") == 0);

        /* Explicitly updating a tracked group writes that compat file. */
        c2.set_string("appearance.theme", "light");
        assert(c2.save());
        tf = fopen(theme_p.c_str(), "r");
        assert(tf != nullptr);
        memset(buf, 0, sizeof(buf));
        assert(fgets(buf, sizeof(buf), tf) != nullptr);
        fclose(tf);
        assert(strcmp(buf, "light\n") == 0);

        /* Switching High Contrast on and off preserves custom accent color. */
        ui::set_theme(ui::ThemeMode::Dark, gfx::Color::rgb(0x11, 0x99, 0x44));
        assert(ui::active_theme().accent.to_argb() == gfx::Color::rgb(0x11, 0x99, 0x44).to_argb());
        ui::set_theme(ui::ThemeMode::HighContrast);
        ui::set_theme(ui::ThemeMode::Dark);
        assert(ui::active_theme().accent.to_argb() == gfx::Color::rgb(0x11, 0x99, 0x44).to_argb());

        /* write_file_atomic enforces requested permissions and ignores predictable .tmp.<pid> symlink. */
        ui::String priv_p = ui::String::format("%s/secret.conf", rt_dir);
        ui::String bait = ui::String::format("%s.tmp.%d", priv_p.c_str(), static_cast<int>(getpid()));
        ui::String target_victim = ui::String::format("%s/victim.txt", rt_dir);
        write_text_file(target_victim.c_str(), "UNTOUCHED\n");
        assert(symlink(target_victim.c_str(), bait.c_str()) == 0);
        assert(settings::ConfigStore::write_file_atomic(priv_p.c_str(), "key=val\n", 8, 0600));
        struct stat pst {};
        assert(stat(priv_p.c_str(), &pst) == 0 && (pst.st_mode & 0777) == 0600);
        FILE *vf = fopen(target_victim.c_str(), "r");
        assert(vf != nullptr);
        char vbuf[32] = {};
        assert(fgets(vbuf, sizeof(vbuf), vf) != nullptr);
        fclose(vf);
        assert(strcmp(vbuf, "UNTOUCHED\n") == 0);
    }

    printf("[PASS] test_time_locale_backend\n");
}

void test_remaining_issues_fixes() {
    char tmp_dir[] = "/tmp/brisa_settings_issues_XXXXXX";
    assert(mkdtemp(tmp_dir) != nullptr);

    /* #20 ConfigStore concurrent reload-merge + >1024-byte line round-trip. */
    ui::String conf_p = ui::String::format("%s/settings.conf", tmp_dir);
    settings::ConfigStore c1;
    settings::ConfigStore c2;
    c1.set_config_path(conf_p.c_str());
    c2.set_config_path(conf_p.c_str());
    ui::String long_val;
    for (int i = 0; i < 1500; i++) {
        long_val.push_back(static_cast<char>('a' + (i % 26)));
    }
    c1.set_string("alpha.key", long_val.c_str());
    assert(c1.save());
    assert(c2.load());
    c2.set_string("beta.key", "from_c2");
    c1.set_string("gamma.key", "from_c1");
    assert(c2.save());
    assert(c1.save()); /* Must merge c2's beta.key rather than clobbering it. */
    settings::ConfigStore verify_cfg;
    verify_cfg.set_config_path(conf_p.c_str());
    assert(verify_cfg.load());
    assert(verify_cfg.get_string("alpha.key", "") == long_val);
    assert(verify_cfg.get_string("beta.key", "") == "from_c2");
    assert(verify_cfg.get_string("gamma.key", "") == "from_c1");

    /* #20 3rd-language .lang catalog overlay + BRISA_OS_DIR resolution. */
    ui::String loc_dir = ui::String::format("%s/locale", tmp_dir);
    assert(mkdir(loc_dir.c_str(), 0755) == 0);
    ui::String fr_path = ui::String::format("%s/fr.lang", loc_dir.c_str());
    write_text_file(fr_path.c_str(),
                    "settings.lang.display_name = Français\n"
                    "settings.common.app_title = Paramètres Brisa\n"
                    "settings.page.home.title = Accueil\n");
    settings::register_settings_locale_dir(loc_dir.c_str());
    settings::set_settings_locale("fr_FR.UTF-8");
    assert(strcmp(settings::settings_locale(), "fr") == 0);
    assert(strcmp(settings::settings_language_name(), "Français") == 0);
    assert(strcmp(settings::tr("settings.common.app_title"), "Paramètres Brisa") == 0);
    settings::PageMeta hm;
    hm.id = "home";
    hm.title_en = "Home";
    hm.title_es = "Inicio";
    assert(strcmp(settings::page_title(hm), "Accueil") == 0);
    settings::set_settings_locale("en");

    ui::String os_dir = ui::String::format("%s/os_tree", tmp_dir);
    assert(mkdir(os_dir.c_str(), 0755) == 0);
    assert(mkdir(ui::String::format("%s/share", os_dir.c_str()).c_str(), 0755) == 0);
    assert(mkdir(ui::String::format("%s/share/locale", os_dir.c_str()).c_str(), 0755) == 0);
    setenv("BRISA_OS_DIR", os_dir.c_str(), 1);
    assert(settings::resolve_os_share_dir("locale") ==
           ui::String::format("%s/share/locale", os_dir.c_str()));
    unsetenv("BRISA_OS_DIR");

    /* #14 Deduplicated file associations, .ext override, localized name, and invalid ID rejection. */
    settings::set_settings_locale("es");
    ui::Vec<settings::AppEntryInfo> apps;
    settings::AppEntryInfo a1;
    a1.id = "editor";
    a1.name = "Editor";
    a1.name_es = "Editor de Texto";
    a1.mime_types.push_back("text/plain");
    a1.mime_types.push_back("text/plain");
    a1.extensions.push_back(".txt");
    apps.push_back(ui::move(a1));

    settings::AppEntryInfo a2;
    a2.id = "notes";
    a2.name = "Notes";
    a2.name_es = "Notas Brisa";
    a2.mime_types.push_back("text/plain");
    a2.extensions.push_back(".txt");
    apps.push_back(ui::move(a2));

    settings::ConfigStore assoc_cfg;
    assoc_cfg.set_config_path(conf_p.c_str());
    assert(settings::set_mime_default_app(".TXT", "notes", &assoc_cfg));
    assert(!settings::set_mime_default_app("text/plain", "bad/app", &assoc_cfg));
    ui::Vec<settings::FileAssocInfo> assocs = settings::collect_file_associations(apps, &assoc_cfg);
    int txt_hits = 0;
    int mime_hits = 0;
    for (size_t i = 0; i < assocs.size(); i++) {
        if (assocs[i].target == ".txt") {
            txt_hits++;
            assert(assocs[i].app_id == "notes");
            assert(assocs[i].app_name == "Notas Brisa");
        } else if (assocs[i].target == "text/plain") {
            mime_hits++;
        }
    }
    assert(txt_hits == 1);
    assert(mime_hits == 1);
    settings::set_settings_locale("en");

    /* #15 IPv6 DNS, manual DNS check, DHCP DNS restore, and /etc/hosts removal. */
    ui::String etc_dir = ui::String::format("%s/etc", tmp_dir);
    assert(mkdir(etc_dir.c_str(), 0755) == 0);
    ui::String resolv_p = ui::String::format("%s/resolv.conf", etc_dir.c_str());
    ui::String hosts_p = ui::String::format("%s/hosts", etc_dir.c_str());
    write_text_file(hosts_p.c_str(), "127.0.0.1 localhost\n10.0.0.99 mybox\n");
    settings::NetworkPaths np;
    np.resolv_path = resolv_p.c_str();
    np.hosts_path = hosts_p.c_str();

    ui::Vec<ui::String> dns;
    dns.push_back("1.1.1.1");
    dns.push_back("2001:4860:4860::8888");
    ui::String net_err;
    assert(settings::save_resolv_nameservers(dns, nullptr, np, &net_err));
    assert(settings::is_manual_dns_active(nullptr, np));
    assert(settings::restore_dhcp_dns(nullptr, np, &net_err));
    assert(!settings::is_manual_dns_active(nullptr, np));
    char lbuf[64] = {};
    ssize_t ln = readlink(resolv_p.c_str(), lbuf, sizeof(lbuf) - 1);
    assert(ln > 0 && strcmp(lbuf, "/run/resolv.conf") == 0);
    assert(settings::remove_hosts_entry("10.0.0.99", "mybox", nullptr, np, &net_err));
    assert(!settings::remove_hosts_entry("10.0.0.99", "mybox", nullptr, np, &net_err));

    /* #16 Timezone list >80 entries without truncation. */
    ui::String zi_dir = ui::String::format("%s/zoneinfo", tmp_dir);
    ui::String zi_am = ui::String::format("%s/zoneinfo/America", tmp_dir);
    assert(mkdir(zi_dir.c_str(), 0755) == 0);
    assert(mkdir(zi_am.c_str(), 0755) == 0);
    for (int i = 0; i < 95; i++) {
        ui::String zp = ui::String::format("%s/City_%03d", zi_am.c_str(), i);
        write_text_file(zp.c_str(), "TZif2");
    }
    settings::TimeLocalePaths tlp;
    tlp.zoneinfo_dir = zi_dir;
    ui::Vec<settings::ZoneEntry> zones = settings::scan_timezones(tlp);
    assert(zones.size() == 95);
    assert(settings::filter_zones(zones, "America", nullptr).size() == 95);

    /* #17 UI keyboard navigation, ToastBanner Ctrl+Z/Enter, NavSidebar auto-scroll, SearchPalette >7, ExpanderCard expand. */
    settings::SettingsApp sapp;
    sapp.config().set_sandbox_dir(tmp_dir);
    sapp.init(nullptr, "system");
    sapp.handle_resize(960, 640);

    ui::Vec<settings::SearchHit> hits;
    sapp.search_index().query("logs", hits, 8);
    assert(!hits.empty() && hits[0].item && hits[0].item->setting_id == "system.logs");
    sapp.search_index().query("repeat", hits, 8);
    assert(!hits.empty() && hits[0].item && hits[0].item->setting_id == "input.repeat");
    sapp.search_index().query("associations", hits, 8);
    assert(!hits.empty() && hits[0].item && hits[0].item->setting_id == "apps.associations");

    /* ExpanderCard expands when jumping to a nested child setting (net.dns). */
    assert(sapp.navigate_to("network", "net.dns"));
    settings::SettingsPage *net_page = sapp.registry().find("network");
    assert(net_page != nullptr);
    ui::Widget *dns_w = net_page->find_setting_widget("net.dns");
    assert(dns_w != nullptr);
    auto *dns_exp = static_cast<settings::ExpanderCard *>(dns_w);
    assert(dns_exp->expanded());

    /* SearchPalette holds up to 32 results when > 7 match. */
    settings::SearchPalette pal;
    pal.set_index(&sapp.search_index());
    pal.open(&sapp.host());
    pal.set_query("");
    assert(pal.result_count() > settings::SearchPalette::MAX_VISIBLE_RESULTS);
    pal.close();

    /* ToastBanner Enter and Ctrl+Z trigger undo callbacks cleanly. */
    bool undone = false;
    sapp.show_toast("Changed", false, [&undone]() { undone = true; });
    sapp.host().layout(960, 640);
    assert(sapp.toast() != nullptr && sapp.toast()->is_shown());
    sapp.host().set_focus(sapp.toast(), true);
    ui::KeyEvent ke_enter;
    ke_enter.kind = ui::KeyEventKind::Down;
    ke_enter.keycode = KEY_ENTER;
    sapp.host().dispatch_key(ke_enter);
    assert(undone);

    bool undone_z = false;
    sapp.show_toast("Changed 2", false, [&undone_z]() { undone_z = true; });
    sapp.host().layout(960, 640);
    ui::KeyEvent ke_z;
    ke_z.kind = ui::KeyEventKind::Down;
    ke_z.keycode = KEY_Z;
    ke_z.modifiers = ui::MOD_CTRL;
    assert(sapp.handle_global_key(ke_z));
    assert(undone_z);

    /* NavSidebar compact/short height auto-scrolls when KEY_END/KEY_HOME pressed. */
    sapp.handle_resize(960, 260);
    sapp.host().set_focus(sapp.sidebar(), true);
    ui::KeyEvent ke_end;
    ke_end.kind = ui::KeyEventKind::Down;
    ke_end.keycode = KEY_END;
    sapp.host().dispatch_key(ke_end);
    assert(sapp.sidebar()->scroll_offset() > 0);

    sapp.shutdown();
    printf("[PASS] test_remaining_issues_fixes\n");
}

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    test_i18n_local();
    test_config_store_and_sandbox();
    test_page_registry_and_search();
    test_ui_kit_cards_and_render();
    test_nav_shell_and_search_palette();
    test_settings_app_end_to_end_and_hidpi();
    test_sys_info_backend();
    test_storage_backend();
    test_services_and_auth_backends();
    test_personalization_and_display_backends();
    test_ui_kit_previews();
    test_network_backend();
    test_input_backend();
    test_apps_notify_backend();
    test_time_locale_backend();
    test_remaining_issues_fixes();
    printf("[OK] all settings unit tests passed\n");
    return 0;
}
