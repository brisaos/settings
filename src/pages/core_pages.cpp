#include "pages/core_pages.hpp"

#include "a11y.hpp"
#include "backend/apps_notify.hpp"
#include "backend/auth.hpp"
#include "backend/display.hpp"
#include "backend/input.hpp"
#include "backend/network.hpp"
#include "backend/storage.hpp"
#include "backend/sys_info.hpp"
#include "backend/time_locale.hpp"
#include "font_manager.hpp"
#include "i18n_local.hpp"
#include "icons.hpp"
#include "layout.hpp"
#include "text_edit.hpp"
#include "theme.hpp"
#include "ui_kit/setting_cards.hpp"
#include "widgets.hpp"

#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace settings {

namespace {

const char *theme_label_localized(ui::ThemeMode m) {
    switch (m) {
    case ui::ThemeMode::Dark:
        return loc_str("Dark", "Oscuro");
    case ui::ThemeMode::HighContrast:
        return loc_str("High Contrast", "Alto contraste");
    case ui::ThemeMode::Light:
    default:
        return loc_str("Light", "Claro");
    }
}

/* Live typography sample preview card reacting immediately to ui::a11y().set_text_scale(). */
class TypographyPreviewCard : public ui::Widget {
  public:
    TypographyPreviewCard() = default;

    ui::Size measure(ui::Size available) override {
        float ts = ui::fonts().text_scale();
        int32_t h = ui::max(106, static_cast<int32_t>(112.0f * ts + 0.5f));
        measured_size_ = apply_constraints(ui::Size{available.w, h});
        return measured_size_;
    }

    void paint(ui::PaintContext &ctx) override {
        const ui::ThemeTokens &th = ui::active_theme();
        ctx.fill_rounded_rect(bounds_, th.radius_card, th.card_bg);
        ctx.stroke_rounded_rect(bounds_, th.radius_card, th.border_width, th.ctrl_border);

        const gfx::Font *ft = ui::fonts().get_style(ui::TextStyle::Subtitle, ctx.scale_120());
        const gfx::Font *fb = ui::fonts().get_style(ui::TextStyle::Body, ctx.scale_120());
        const gfx::Font *fc = ui::fonts().get_style(ui::TextStyle::Caption, ctx.scale_120());

        int32_t x = bounds_.x + 16;
        int32_t y = bounds_.y + 14;
        if (ctx.push_clip(gfx::Rect{x, bounds_.y + 8, ui::max(0, bounds_.w - 32),
                                    ui::max(0, bounds_.h - 16)})) {
            if (ft && ft->valid()) {
                ctx.draw_text(*ft, x, y,
                              loc_str("BrisaOS Live Text Preview", "Vista previa de texto BrisaOS"),
                              th.text_primary);
                y += ui::phys_to_logical(ft->line_height(), ctx.scale_120()) + 6;
            }
            if (fb && fb->valid()) {
                ctx.draw_text(*fb, x, y,
                              loc_str("Adjusting Text Scale resizes every control and label live.",
                                      "Cambiar la escala redimensiona todos los textos al instante."),
                              th.text_primary);
                y += ui::phys_to_logical(fb->line_height(), ctx.scale_120()) + 5;
            }
            if (fc && fc->valid()) {
                int32_t pct = static_cast<int32_t>(ui::fonts().text_scale() * 100.0f + 0.5f);
                ui::String cap = ui::String::format(
                    "%s: %d%% · Inter + Cascadia Mono",
                    loc_str("Active text scale", "Escala de texto activa"), pct);
                ctx.draw_text(*fc, x, y, cap.c_str(), th.text_secondary);
            }
            ctx.pop_clip();
        }
    }
};

/* ---------------- 1. HomePage ---------------- */

class HomePage : public SettingsPage {
  public:
    PageMeta meta() const override {
        PageMeta m;
        m.id = "home";
        m.icon = "home";
        m.title_en = "Home";
        m.title_es = "Inicio";
        m.subtitle_en = "Device overview and quick controls";
        m.subtitle_es = "Resumen del equipo y controles rápidos";
        m.order = 10;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        /* Hero device banner card. */
        hero_card_ = new SettingCard("desktop", "BrisaOS", "");
        copy_btn_ = new ui::Button(loc_str("Copy specs", "Copiar datos"), ui::ButtonVariant::Standard);
        copy_btn_->set_icon_name("copy");
        copy_btn_->on_click = [this]() { copy_specs(); };
        hero_card_->set_trailing(copy_btn_);
        col->add_child(hero_card_);

        sec_quick_ = new SectionHeader(loc_str("Quick Controls", "Controles rápidos"),
                                       loc_str("Press Ctrl+K to search anything",
                                               "Presioná Ctrl+K para buscar todo"));
        col->add_child(sec_quick_);

        dark_card_ = new SettingCard("moon", "", "");
        dark_sw_ = new ui::ToggleSwitch("", ui::active_theme_mode() == ui::ThemeMode::Dark);
        dark_sw_->on_change = [this](bool on) {
            if (suppress_) return;
            ui::ThemeMode prev = ui::active_theme_mode();
            ui::ThemeMode next = on ? ui::ThemeMode::Dark : ui::ThemeMode::Light;
            apply_theme_with_undo(prev, next);
        };
        dark_card_->set_trailing(dark_sw_);
        col->add_child(dark_card_);

        hc_card_ = new SettingCard("accessibility", "", "");
        hc_sw_ = new ui::ToggleSwitch("", ui::a11y().high_contrast());
        hc_sw_->on_change = [this](bool on) {
            if (suppress_) return;
            bool prev = ui::a11y().high_contrast();
            ui::a11y().set_high_contrast(on);
            if (ctx_ && ctx_->config) {
                ctx_->config->set_string("appearance.theme",
                                         ConfigStore::theme_mode_name(ui::active_theme_mode()));
                ctx_->config->save();
            }
            if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(
                    on ? loc_str("High Contrast enabled", "Alto contraste activado")
                       : loc_str("High Contrast disabled", "Alto contraste desactivado"),
                    false, [this, prev]() {
                        ui::a11y().set_high_contrast(prev);
                        if (ctx_ && ctx_->config) {
                            ctx_->config->set_string(
                                "appearance.theme",
                                ConfigStore::theme_mode_name(ui::active_theme_mode()));
                            ctx_->config->save();
                        }
                        if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
                    });
            }
        };
        hc_card_->set_trailing(hc_sw_);
        col->add_child(hc_card_);

        sec_explore_ = new SectionHeader(loc_str("Explore Settings", "Explorar configuración"));
        col->add_child(sec_explore_);

        row_pers_ = new ActionRow("star", "", "");
        row_pers_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("personalization", "");
        };
        col->add_child(row_pers_);

        row_display_ = new ActionRow("desktop", "", "");
        row_display_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("display", "");
        };
        col->add_child(row_display_);

        row_network_ = new ActionRow("globe", "", "");
        row_network_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("network", "");
        };
        col->add_child(row_network_);

        row_devices_ = new ActionRow("sliders", "", "");
        row_devices_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("devices", "");
        };
        col->add_child(row_devices_);

        row_apps_ = new ActionRow("apps", "", "");
        row_apps_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("apps", "");
        };
        col->add_child(row_apps_);

        row_lang_ = new ActionRow("globe", "", "");
        row_lang_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("time_lang", "");
        };
        col->add_child(row_lang_);

        row_a11y_ = new ActionRow("accessibility", "", "");
        row_a11y_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("accessibility", "");
        };
        col->add_child(row_a11y_);

        row_sys_ = new ActionRow("info", "", "");
        row_sys_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("system", "");
        };
        col->add_child(row_sys_);

        row_storage_ = new ActionRow("folder", "", "");
        row_storage_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("system", "system.storage");
        };
        col->add_child(row_storage_);

        row_lock_ = new ActionRow("lock", "", "");
        row_lock_->on_click = [this]() {
            if (ctx_ && ctx_->navigate_to) ctx_->navigate_to("lock", "");
        };
        col->add_child(row_lock_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!hero_card_) return;
        SysInfoSnapshot s = collect_sys_info(ctx_ ? ctx_->config : nullptr);
        ui::String title = ui::String::format("%s · %s %s", s.hostname.c_str(), s.os_name.c_str(),
                                              s.os_version.c_str());
        ui::String up = format_uptime_human(s.uptime_seconds, is_spanish_locale());
        ui::String sub = ui::String::format("%s %s (%s) · %d %s · %s RAM · %s %s",
                                            s.kernel_name.c_str(), s.kernel_release.c_str(),
                                            s.arch.c_str(), s.cpu_cores,
                                            loc_str("cores", "núcleos"),
                                            format_kib_human(s.mem_total_kb).c_str(),
                                            loc_str("Up", "Activo"), up.c_str());
        hero_card_->set_title(title.c_str());
        hero_card_->set_subtitle(sub.c_str());

        suppress_ = true;
        if (dark_sw_) dark_sw_->set_on(ui::active_theme_mode() == ui::ThemeMode::Dark);
        if (hc_sw_) hc_sw_->set_on(ui::a11y().high_contrast());
        suppress_ = false;

        if (row_pers_) {
            row_pers_->set_value_text(theme_label_localized(ui::active_theme_mode()),
                                      PillTone::Accent);
        }
        if (row_display_) {
            BacklightState bl = collect_backlight_state(ctx_ ? ctx_->config : nullptr);
            ui::String br = ui::String::format("%d%%", bl.percent);
            row_display_->set_value_text(br.c_str(), PillTone::Neutral);
        }
        if (row_network_) {
            NetworkSnapshot net = collect_network_info(ctx_ ? ctx_->config : nullptr,
                                                       NetworkPaths(), false);
            row_network_->set_value_text(
                net.online ? loc_str("Online", "Conectado") : loc_str("Offline", "Sin red"),
                net.online ? PillTone::Success : PillTone::Neutral);
        }
        if (row_devices_) {
            ui::Vec<InputDeviceInfo> devs = collect_input_devices();
            InputSettingsState is = load_input_state(ctx_ ? ctx_->config : nullptr);
            ui::String dv = ui::String::format("%zu · %s", devs.size(), is.active_keymap.c_str());
            row_devices_->set_value_text(dv.c_str(), PillTone::Neutral);
        }
        if (row_apps_) {
            ui::Vec<AppEntryInfo> apps = collect_registered_apps(ctx_ ? ctx_->config : nullptr);
            ui::String ap = ui::String::format("%zu %s", apps.size(), loc_str("apps", "apps"));
            row_apps_->set_value_text(ap.c_str(), PillTone::Neutral);
        }
        if (row_lang_) {
            row_lang_->set_value_text(is_spanish_locale() ? "Español" : "English",
                                      PillTone::Neutral);
        }
        if (row_a11y_) {
            int32_t pct = static_cast<int32_t>(ui::fonts().text_scale() * 100.0f + 0.5f);
            ui::String sc = ui::String::format("%d%%", pct);
            row_a11y_->set_value_text(sc.c_str(),
                                      pct == 100 ? PillTone::Neutral : PillTone::Accent);
        }
        if (row_sys_) {
            ui::String mem = format_kib_human(s.mem_total_kb);
            row_sys_->set_value_text(mem.c_str(), PillTone::Success);
        }
        if (row_storage_) {
            StorageSummary st = collect_storage_info();
            if (st.total_bytes > 0) {
                ui::String su = ui::String::format("%s / %s", format_bytes_human(st.used_bytes).c_str(),
                                                   format_bytes_human(st.total_bytes).c_str());
                row_storage_->set_value_text(su.c_str(), PillTone::Neutral);
            }
        }
        if (row_lock_) {
            AuthProfile ap = load_auth_profile(ctx_ ? ctx_->config : nullptr);
            row_lock_->set_value_text(
                ap.password_required ? loc_str("Protected", "Protegido")
                                     : loc_str("No password", "Sin clave"),
                ap.password_required ? PillTone::Success : PillTone::Neutral);
        }
    }

    void refresh_locale() override {
        if (!sec_quick_) return;
        if (copy_btn_) copy_btn_->set_label(loc_str("Copy specs", "Copiar datos"));
        sec_quick_->set_title(loc_str("Quick Controls", "Controles rápidos"));
        sec_quick_->set_right_note(
            loc_str("Press Ctrl+K to search anything", "Presioná Ctrl+K para buscar todo"));
        dark_card_->set_title(loc_str("Dark Mode", "Modo oscuro"));
        dark_card_->set_subtitle(
            loc_str("Switch between Light and Dark Fluent surfaces",
                    "Alternar entre superficies Fluent claras y oscuras"));
        hc_card_->set_title(loc_str("High Contrast", "Alto contraste"));
        hc_card_->set_subtitle(
            loc_str("WCAG AAA pure-black theme with bold outlines",
                    "Tema WCAG AAA negro puro con bordes destacados"));
        sec_explore_->set_title(loc_str("Explore Settings", "Explorar configuración"));
        row_pers_->set_title(loc_str("Personalization", "Personalización"));
        row_pers_->set_subtitle(
            loc_str("Live desktop preview, theme, accent colors, and wallpapers",
                    "Vista previa, tema, colores de acento y fondos de pantalla"));
        row_display_->set_title(loc_str("Display", "Pantalla"));
        row_display_->set_subtitle(
            loc_str("Connected monitors, HiDPI scaling, and screen brightness",
                    "Monitores conectados, escala HiDPI y brillo de pantalla"));
        row_network_->set_title(loc_str("Network & Firewall", "Red y firewall"));
        row_network_->set_subtitle(
            loc_str("Interfaces, DHCP leases, DNS resolvers, and fwctl rules",
                    "Interfaces, concesiones DHCP, DNS y reglas de fwctl"));
        row_devices_->set_title(loc_str("Devices & Input", "Dispositivos y entrada"));
        row_devices_->set_subtitle(
            loc_str("Keyboards, keymaps, repeat rate, USB drives, and modules",
                    "Teclados, distribución, repetición, unidades USB y módulos"));
        row_apps_->set_title(loc_str("Apps & Notifications", "Apps y notificaciones"));
        row_apps_->set_subtitle(
            loc_str("Installed apps, pins, file associations, and Do Not Disturb",
                    "Apps instaladas, anclados, asociaciones y No molestar"));
        row_lang_->set_title(loc_str("Time & Language", "Hora e idioma"));
        row_lang_->set_subtitle(
            loc_str("Interface language (English / Spanish) and system clock",
                    "Idioma de la interfaz (Inglés / Español) y reloj del sistema"));
        row_a11y_->set_title(loc_str("Accessibility", "Accesibilidad"));
        row_a11y_->set_subtitle(
            loc_str("Text scaling, reduced motion, focus rings, and shortcuts",
                    "Escala de texto, movimiento reducido, foco y atajos"));
        row_sys_->set_title(loc_str("System", "Sistema"));
        row_sys_->set_subtitle(
            loc_str("Hardware, memory, zram, storage, services, and power",
                    "Hardware, memoria, zram, almacenamiento, servicios y energía"));
        row_storage_->set_title(loc_str("Storage & Drives", "Almacenamiento y unidades"));
        row_storage_->set_subtitle(
            loc_str("Mounted partitions, disk space, and USB ejection",
                    "Particiones montadas, espacio en disco y expulsión USB"));
        row_lock_->set_title(loc_str("Lock Screen", "Pantalla de bloqueo"));
        row_lock_->set_subtitle(
            loc_str("Display name and Win+L lock password",
                    "Nombre visible y contraseña de bloqueo Win+L"));
        on_refresh();
    }

  private:
    void copy_specs() {
        SysInfoSnapshot s = collect_sys_info(ctx_ ? ctx_->config : nullptr);
        ui::String clip = format_specs_summary(s, is_spanish_locale());
        ui::clipboard().set_text(clip.c_str());
        if (ctx_ && ctx_->show_toast) {
            ctx_->show_toast(
                loc_str("System specs copied to clipboard", "Datos del sistema copiados"), false,
                nullptr);
        }
    }

    void apply_theme_with_undo(ui::ThemeMode prev, ui::ThemeMode next) {
        if (ui::a11y().high_contrast()) {
            ui::a11y().set_high_contrast(false);
        }
        ui::set_theme(next);
        if (ctx_ && ctx_->config) {
            ctx_->config->set_string("appearance.theme", ConfigStore::theme_mode_name(next));
            ctx_->config->set_string("appearance.last_base_theme", ConfigStore::theme_mode_name(next));
            ctx_->config->save();
        }
        if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
        if (ctx_ && ctx_->show_toast) {
            ui::String msg = ui::String::format(
                "%s: %s", loc_str("Theme changed to", "Tema cambiado a"),
                theme_label_localized(next));
            ctx_->show_toast(msg.c_str(), false, [this, prev]() {
                if (prev == ui::ThemeMode::HighContrast) {
                    ui::a11y().set_high_contrast(true);
                } else {
                    ui::a11y().set_high_contrast(false);
                    ui::set_theme(prev);
                }
                if (ctx_ && ctx_->config) {
                    ctx_->config->set_string("appearance.theme", ConfigStore::theme_mode_name(prev));
                    if (prev != ui::ThemeMode::HighContrast) {
                        ctx_->config->set_string("appearance.last_base_theme",
                                                 ConfigStore::theme_mode_name(prev));
                    }
                    ctx_->config->save();
                }
                if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
            });
        }
    }

    PageContext *ctx_ = nullptr;
    bool suppress_ = false;
    SettingCard *hero_card_ = nullptr;
    ui::Button *copy_btn_ = nullptr;
    SectionHeader *sec_quick_ = nullptr;
    SettingCard *dark_card_ = nullptr;
    ui::ToggleSwitch *dark_sw_ = nullptr;
    SettingCard *hc_card_ = nullptr;
    ui::ToggleSwitch *hc_sw_ = nullptr;
    SectionHeader *sec_explore_ = nullptr;
    ActionRow *row_pers_ = nullptr;
    ActionRow *row_display_ = nullptr;
    ActionRow *row_network_ = nullptr;
    ActionRow *row_devices_ = nullptr;
    ActionRow *row_apps_ = nullptr;
    ActionRow *row_lang_ = nullptr;
    ActionRow *row_a11y_ = nullptr;
    ActionRow *row_sys_ = nullptr;
    ActionRow *row_storage_ = nullptr;
    ActionRow *row_lock_ = nullptr;
};

/* ---------------- 2. TimeLangPage ---------------- */

class TimeLangPage : public SettingsPage {
  public:
    ~TimeLangPage() override {
        if (time_dlg_) {
            if (time_dlg_->is_open()) time_dlg_->close();
            delete time_dlg_;
            time_dlg_ = nullptr;
        }
    }

    PageMeta meta() const override {
        PageMeta m;
        m.id = "time_lang";
        m.icon = "globe";
        m.title_en = "Time & Language";
        m.title_es = "Hora e idioma";
        m.subtitle_en = "Clock, IANA time zones, and language catalogs";
        m.subtitle_es = "Reloj, zonas horarias IANA y catálogos de idioma";
        m.order = 80;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        sec_clock_ = new SectionHeader(loc_str("Date & Time", "Fecha y hora"));
        col->add_child(sec_clock_);

        clock_card_ = new SettingCard("info", "", "");
        auto *clock_trail = new ui::Row();
        clock_trail->set_gap(8);
        clock_trail->set_cross_align(ui::Align::Center);
        tz_pill_ = new StatusPill("UTC", PillTone::Accent, true, false);
        set_time_btn_ = new ui::Button(loc_str("Set time...", "Fijar hora..."),
                                       ui::ButtonVariant::Standard);
        set_time_btn_->on_click = [this]() { open_set_time_dialog(); };
        clock_trail->add_child(tz_pill_);
        clock_trail->add_child(set_time_btn_);
        clock_card_->set_trailing(clock_trail);
        col->add_child(clock_card_);

        format24_card_ = new SettingCard("sliders", "", "");
        format24_sw_ = new ui::ToggleSwitch(
            "", ctx_ && ctx_->config ? ctx_->config->get_bool("time.use_24h", true) : true);
        format24_sw_->on_change = [this](bool on) {
            if (suppress_) return;
            if (ctx_ && ctx_->config) {
                ctx_->config->set_bool("time.use_24h", on);
                ctx_->config->save();
            }
            on_refresh();
        };
        format24_card_->set_trailing(format24_sw_);
        col->add_child(format24_card_);

        tz_exp_ = new ExpanderCard("globe", "", "");
        tz_exp_->set_expanded(true);
        auto *tz_body = tz_exp_->body();
        tz_body->set_gap(8);

        auto *filter_row = new ui::Row();
        filter_row->set_gap(8);
        filter_row->set_cross_align(ui::Align::Center);
        tz_region_combo_ = new ui::ComboBox();
        tz_region_combo_->set_fixed_width(156);
        tz_region_combo_->on_change = [this](int32_t) {
            if (suppress_) return;
            rebuild_filtered_zones();
        };
        tz_search_box_ = new ui::TextBox(
            loc_str("Search city or region...", "Buscar ciudad o región..."));
        tz_search_box_->set_flex(1.0f);
        tz_search_box_->on_change = [this](const ui::String &) {
            if (suppress_) return;
            rebuild_filtered_zones();
        };
        filter_row->add_child(tz_region_combo_);
        filter_row->add_child(tz_search_box_);
        tz_body->add_child(filter_row);

        auto *pick_row = new ui::Row();
        pick_row->set_gap(8);
        pick_row->set_cross_align(ui::Align::Center);
        tz_zone_combo_ = new ui::ComboBox();
        tz_zone_combo_->set_flex(1.0f);
        tz_count_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        tz_count_lbl_->set_secondary(true);
        apply_tz_btn_ = new ui::Button(loc_str("Apply zone", "Aplicar zona"),
                                       ui::ButtonVariant::Accent);
        apply_tz_btn_->on_click = [this]() { apply_selected_zone(); };
        pick_row->add_child(tz_zone_combo_);
        pick_row->add_child(tz_count_lbl_);
        pick_row->add_child(apply_tz_btn_);
        tz_body->add_child(pick_row);

        auto *quick_row = new ui::Row();
        quick_row->set_gap(6);
        quick_row->set_cross_align(ui::Align::Center);
        tz_quick_lbl_ = new ui::Label(loc_str("Quick:", "Rápidas:"), ui::TextStyle::Caption);
        tz_quick_lbl_->set_secondary(true);
        quick_row->add_child(tz_quick_lbl_);
        static constexpr const char *QUICK_ZONES[] = {
            "UTC", "America/Argentina/Buenos_Aires", "America/New_York", "Europe/Madrid",
        };
        for (size_t i = 0; i < sizeof(QUICK_ZONES) / sizeof(QUICK_ZONES[0]); i++) {
            const char *z = QUICK_ZONES[i];
            const char *short_lbl = strrchr(z, '/');
            ui::String lbl(short_lbl ? (short_lbl + 1) : z);
            auto *btn = new ui::Button(lbl.c_str(), ui::ButtonVariant::Subtle);
            ui::String zone_str(z);
            btn->on_click = [this, zone_str]() { apply_zone_id(zone_str.c_str()); };
            quick_row->add_child(btn);
        }
        tz_body->add_child(quick_row);

        col->add_child(tz_exp_);

        sec_lang_ = new SectionHeader(loc_str("Language & Catalogs", "Idioma y catálogos"));
        col->add_child(sec_lang_);

        lang_card_ = new SettingCard("globe", "", "");
        lang_combo_ = new ui::ComboBox();
        lang_combo_->set_fixed_width(196);
        lang_combo_->on_change = [this](int32_t idx) {
            if (suppress_ || idx < 0 || static_cast<size_t>(idx) >= catalogs_.size()) return;
            const char *code = catalogs_[static_cast<size_t>(idx)].code.c_str();
            if (strcmp(code, "en") != 0 && strcmp(code, "es") != 0) {
                if (ctx_ && ctx_->show_toast) {
                    ctx_->show_toast(
                        loc_str("Built-in UI strings currently support English and Español",
                                "La interfaz integrada actualmente soporta Inglés y Español"),
                        true, nullptr);
                }
                return;
            }
            ui::String prev(settings_locale());
            set_settings_locale(code);
            if (ctx_ && ctx_->config) {
                ctx_->config->set_string("locale.lang", code);
                ctx_->config->save();
            }
            if (ctx_ && ctx_->on_locale_changed) ctx_->on_locale_changed();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(
                    strcmp(code, "es") == 0 ? "Idioma cambiado a Español"
                                            : "Display language set to English",
                    false, [this, prev]() {
                        set_settings_locale(prev.c_str());
                        if (ctx_ && ctx_->config) {
                            ctx_->config->set_string("locale.lang", prev.c_str());
                            ctx_->config->save();
                        }
                        if (ctx_ && ctx_->on_locale_changed) ctx_->on_locale_changed();
                    });
            }
        };
        lang_card_->set_trailing(lang_combo_);
        col->add_child(lang_card_);

        load_zones_and_catalogs();
        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override {
        load_zones_and_catalogs();
        on_refresh();
    }

    void on_refresh() override {
        if (!clock_card_) return;
        TimeLocalePaths paths = default_time_locale_paths(ctx_ ? ctx_->config : nullptr);
        TimeSnapshot ts = collect_time_snapshot(paths, ctx_ ? ctx_->config : nullptr);

        ui::String title =
            ui::String::format("%s  ·  %s", ts.local_time_str.c_str(), ts.local_date_str.c_str());
        ui::String sub = ui::String::format("%s: %s  ·  %s: %s",
                                            loc_str("Universal time", "Hora universal"),
                                            ts.utc_str.c_str(),
                                            loc_str("Zone", "Zona"), ts.current_zone.c_str());
        clock_card_->set_title(title.c_str());
        clock_card_->set_subtitle(sub.c_str());
        if (tz_pill_) tz_pill_->set_text(ts.tz_abbr.c_str());
        if (tz_exp_) tz_exp_->set_summary_pill(ts.current_zone.c_str(), PillTone::Accent);

        suppress_ = true;
        if (format24_sw_) format24_sw_->set_on(ts.use_24h);
        if (lang_combo_) {
            int32_t sel = 0;
            for (size_t i = 0; i < catalogs_.size(); i++) {
                if (strcmp(catalogs_[i].code.c_str(), settings_locale()) == 0) {
                    sel = static_cast<int32_t>(i);
                    break;
                }
            }
            lang_combo_->set_selected_index(sel);
        }
        suppress_ = false;
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "time.clock";
            it.page_id = "time_lang";
            it.icon = "globe";
            it.title_en = "System Clock & Manual Date/Time";
            it.title_es = "Reloj del sistema y fecha/hora manual";
            it.desc_en = "View local time, UTC offset, or set system date and clock";
            it.desc_es = "Ver hora local, desfase UTC o ajustar fecha y reloj";
            it.category_en = "Time & Language";
            it.category_es = "Hora e idioma";
            it.keywords = "clock time date utc set clock_settime hora fecha reloj";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "time.format_24h";
            it.page_id = "time_lang";
            it.icon = "sliders";
            it.title_en = "24-Hour Clock Format";
            it.title_es = "Formato de reloj de 24 horas";
            it.desc_en = "Switch between 24-hour military time and 12-hour AM/PM";
            it.desc_es = "Alternar entre formato de 24 horas y 12 horas AM/PM";
            it.category_en = "Time & Language";
            it.category_es = "Hora e idioma";
            it.keywords = "24h 12h am pm format clock reloj formato";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "time.zone";
            it.page_id = "time_lang";
            it.icon = "globe";
            it.title_en = "Time Zone Picker (/usr/share/zoneinfo)";
            it.title_es = "Selector de zona horaria (/usr/share/zoneinfo)";
            it.desc_en = "Search regions and update /etc/localtime atomically";
            it.desc_es = "Buscar regiones y actualizar /etc/localtime de forma atómica";
            it.category_en = "Time & Language";
            it.category_es = "Hora e idioma";
            it.keywords = "timezone zoneinfo localtime region city zona horaria";
            it.value_provider = [this]() {
                const ConfigStore *cfg = (ctx_ && ctx_->config) ? ctx_->config : search_config();
                TimeLocalePaths p = default_time_locale_paths(cfg);
                return detect_current_timezone(p, cfg);
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "locale.lang";
            it.page_id = "time_lang";
            it.icon = "globe";
            it.title_en = "Display Language & Catalogs";
            it.title_es = "Idioma de la interfaz y catálogos";
            it.desc_en = "Switch BrisaOS UI between scanned /usr/share/locale catalogs";
            it.desc_es = "Cambiar la interfaz entre catálogos de /usr/share/locale";
            it.category_en = "Time & Language";
            it.category_es = "Hora e idioma";
            it.keywords = "language locale english spanish catalog idioma espanol ingles i18n";
            it.value_provider = []() {
                return ui::String(is_spanish_locale() ? "Español" : "English");
            };
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "time.clock") == 0) return clock_card_;
        if (strcmp(setting_id, "time.format_24h") == 0) return format24_card_;
        if (strcmp(setting_id, "time.zone") == 0) return tz_exp_;
        if (strcmp(setting_id, "locale.lang") == 0) return lang_card_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "time.clock") == 0 && clock_card_) {
            clock_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "time.format_24h") == 0 && format24_card_) {
            format24_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "time.zone") == 0 && tz_exp_) {
            tz_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "locale.lang") == 0 && lang_card_) {
            lang_card_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_clock_) return;
        sec_clock_->set_title(loc_str("Date & Time", "Fecha y hora"));
        if (set_time_btn_) set_time_btn_->set_label(loc_str("Set time...", "Fijar hora..."));
        format24_card_->set_title(loc_str("Use 24-Hour Clock", "Usar reloj de 24 horas"));
        format24_card_->set_subtitle(
            loc_str("Display hours 00-23 instead of 12-hour AM/PM",
                    "Mostrar horas 00-23 en lugar de 12 horas AM/PM"));
        tz_exp_->set_title(loc_str("Time Zone", "Zona horaria"));
        tz_exp_->set_subtitle(
            loc_str("Browse /usr/share/zoneinfo by region and apply atomically",
                    "Explorar /usr/share/zoneinfo por región y aplicar atómicamente"));
        if (tz_search_box_) {
            tz_search_box_->set_placeholder(
                loc_str("Search city or region...", "Buscar ciudad o región..."));
        }
        if (apply_tz_btn_) apply_tz_btn_->set_label(loc_str("Apply zone", "Aplicar zona"));
        if (tz_quick_lbl_) tz_quick_lbl_->set_text(loc_str("Quick:", "Rápidas:"));
        sec_lang_->set_title(loc_str("Language & Catalogs", "Idioma y catálogos"));
        lang_card_->set_title(loc_str("Display Language", "Idioma de la interfaz"));

        int32_t active_strings = 0;
        for (size_t i = 0; i < catalogs_.size(); i++) {
            if (strcmp(catalogs_[i].code.c_str(), settings_locale()) == 0) {
                active_strings = catalogs_[i].string_count;
                break;
            }
        }
        ui::String lang_sub =
            active_strings > 0
                ? ui::String::format("%zu %s · %d %s", catalogs_.size(),
                                     loc_str("catalogs scanned", "catálogos detectados"),
                                     active_strings, loc_str("strings", "cadenas"))
                : ui::String(loc_str("Applies immediately across Brisa Settings and catalogs",
                                     "Se aplica al instante en Brisa Settings y catálogos"));
        lang_card_->set_subtitle(lang_sub.c_str());

        suppress_ = true;
        if (tz_region_combo_ && !regions_.empty()) {
            int32_t sel = tz_region_combo_->selected_index();
            tz_region_combo_->clear_items();
            tz_region_combo_->add_item(loc_str("All regions", "Todas las regiones"));
            for (size_t i = 0; i < regions_.size(); i++) {
                tz_region_combo_->add_item(regions_[i].c_str());
            }
            if (sel >= 0 && static_cast<size_t>(sel) <= regions_.size()) {
                tz_region_combo_->set_selected_index(sel);
            } else {
                tz_region_combo_->set_selected_index(0);
            }
        }
        suppress_ = false;
        on_refresh();
    }

  private:
    void load_zones_and_catalogs() {
        TimeLocalePaths paths = default_time_locale_paths(ctx_ ? ctx_->config : nullptr);
        all_zones_ = scan_timezones(paths);
        regions_ = collect_zone_regions(all_zones_);

        suppress_ = true;
        if (tz_region_combo_) {
            tz_region_combo_->clear_items();
            tz_region_combo_->add_item(loc_str("All regions", "Todas las regiones"));
            for (size_t i = 0; i < regions_.size(); i++) {
                tz_region_combo_->add_item(regions_[i].c_str());
            }
            tz_region_combo_->set_selected_index(0);
        }

        catalogs_ = scan_locale_catalogs(paths);
        if (lang_combo_) {
            lang_combo_->clear_items();
            for (size_t i = 0; i < catalogs_.size(); i++) {
                lang_combo_->add_item(catalogs_[i].display_name.c_str());
            }
        }
        suppress_ = false;
        rebuild_filtered_zones();
    }

    void rebuild_filtered_zones() {
        if (!tz_zone_combo_) return;
        ui::String region_filter("All");
        if (tz_region_combo_ && tz_region_combo_->selected_index() > 0) {
            region_filter = tz_region_combo_->selected_text();
        }
        const char *q = tz_search_box_ ? tz_search_box_->text().c_str() : "";
        filtered_zones_ = filter_zones(all_zones_, region_filter.c_str(), q);

        TimeLocalePaths paths = default_time_locale_paths(ctx_ ? ctx_->config : nullptr);
        ui::String current = detect_current_timezone(paths, ctx_ ? ctx_->config : nullptr);

        suppress_ = true;
        tz_zone_combo_->clear_items();
        size_t limit = filtered_zones_.size() > 80 ? 80 : filtered_zones_.size();
        int32_t match_idx = 0;
        for (size_t i = 0; i < limit; i++) {
            ui::String label = strcmp(filtered_zones_[i].id.c_str(), "UTC") == 0
                                   ? ui::String("UTC (Universal Coordinated Time)")
                                   : ui::String::format("%s — %s", filtered_zones_[i].id.c_str(),
                                                        filtered_zones_[i].city.c_str());
            tz_zone_combo_->add_item(label.c_str());
            if (strcmp(filtered_zones_[i].id.c_str(), current.c_str()) == 0) {
                match_idx = static_cast<int32_t>(i);
            }
        }
        if (limit > 0) tz_zone_combo_->set_selected_index(match_idx);
        suppress_ = false;

        if (tz_count_lbl_) {
            ui::String c =
                filtered_zones_.size() > limit
                    ? ui::String::format("%zu/%zu", limit, filtered_zones_.size())
                    : ui::String::format("%zu", filtered_zones_.size());
            tz_count_lbl_->set_text(c.c_str());
        }
    }

    void apply_selected_zone() {
        if (!tz_zone_combo_ || filtered_zones_.empty()) return;
        int32_t idx = tz_zone_combo_->selected_index();
        if (idx < 0 || static_cast<size_t>(idx) >= filtered_zones_.size()) return;
        apply_zone_id(filtered_zones_[static_cast<size_t>(idx)].id.c_str());
    }

    void apply_zone_id(const char *zone_id) {
        if (!zone_id) return;
        TimeLocalePaths paths = default_time_locale_paths(ctx_ ? ctx_->config : nullptr);
        ui::String prev = detect_current_timezone(paths, ctx_ ? ctx_->config : nullptr);
        ui::String err;
        if (!apply_timezone(zone_id, ctx_ ? ctx_->config : nullptr, paths, &err)) {
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(err.empty() ? loc_str("Failed to update time zone",
                                                       "No se pudo cambiar la zona horaria")
                                             : err.c_str(),
                                 true, nullptr);
            }
            return;
        }
        on_refresh();
        if (ctx_ && ctx_->show_toast) {
            ui::String msg =
                ui::String::format("%s: %s", loc_str("Time zone set to", "Zona horaria"), zone_id);
            ctx_->show_toast(msg.c_str(), false, [this, prev]() {
                TimeLocalePaths p = default_time_locale_paths(ctx_ ? ctx_->config : nullptr);
                apply_timezone(prev.c_str(), ctx_ ? ctx_->config : nullptr, p, nullptr);
                on_refresh();
            });
        }
    }

    void open_set_time_dialog() {
        if (!ctx_ || !ctx_->host) return;
        time_t now = time(nullptr);
        struct tm cur;
        localtime_r(&now, &cur);
        char d_buf[64], t_buf[64];
        snprintf(d_buf, sizeof(d_buf), "%04d-%02d-%02d", cur.tm_year + 1900, cur.tm_mon + 1,
                 cur.tm_mday);
        snprintf(t_buf, sizeof(t_buf), "%02d:%02d:%02d", cur.tm_hour, cur.tm_min, cur.tm_sec);

        if (time_dlg_) {
            if (time_dlg_->is_open()) time_dlg_->close();
            delete time_dlg_;
            time_dlg_ = nullptr;
        }
        time_dlg_ = new ui::Dialog(
            loc_str("Set System Date & Time", "Ajustar fecha y hora del sistema"));

        auto *body = new ui::Column();
        body->set_gap(8);
        body->set_cross_align(ui::Align::Stretch);
        body->set_fixed_width(340);

        auto *d_lbl = new ui::Label(loc_str("Date (YYYY-MM-DD)", "Fecha (AAAA-MM-DD)"),
                                    ui::TextStyle::Caption);
        auto *d_box = new ui::TextBox("YYYY-MM-DD");
        d_box->set_text(d_buf);

        auto *t_lbl = new ui::Label(loc_str("Time (HH:MM:SS)", "Hora (HH:MM:SS)"),
                                    ui::TextStyle::Caption);
        auto *t_box = new ui::TextBox("HH:MM:SS");
        t_box->set_text(t_buf);

        auto *hint = new ui::Label(
            loc_str("Uses clock_settime(CLOCK_REALTIME) on live BrisaOS",
                    "Usa clock_settime(CLOCK_REALTIME) en BrisaOS real"),
            ui::TextStyle::Caption);
        hint->set_secondary(true);

        body->add_child(d_lbl);
        body->add_child(d_box);
        body->add_child(t_lbl);
        body->add_child(t_box);
        body->add_child(hint);
        time_dlg_->set_content(body);
        time_dlg_->set_buttons(loc_str("Apply", "Aplicar"), loc_str("Cancel", "Cancelar"));

        time_dlg_->on_result = [this, d_box, t_box](ui::DialogResult res) {
            if (res != ui::DialogResult::Primary) return;
            int y = 0, m = 0, d = 0, hh = 0, mm = 0, ss = 0;
            if (sscanf(d_box->text().c_str(), "%d-%d-%d", &y, &m, &d) != 3 ||
                sscanf(t_box->text().c_str(), "%d:%d:%d", &hh, &mm, &ss) < 2) {
                if (ctx_ && ctx_->show_toast) {
                    ctx_->show_toast(
                        loc_str("Use YYYY-MM-DD and HH:MM:SS", "Use AAAA-MM-DD y HH:MM:SS"), true,
                        nullptr);
                }
                return;
            }
            ui::String err;
            bool ok = apply_manual_datetime(y, m, d, hh, mm, ss, ctx_ ? ctx_->config : nullptr,
                                            true, &err);
            if (ctx_ && ctx_->show_toast) {
                if (ok) {
                    ctx_->show_toast(loc_str("System clock updated", "Reloj del sistema actualizado"),
                                     false, nullptr);
                } else {
                    ctx_->show_toast(err.c_str(), true, nullptr);
                }
            }
            on_refresh();
        };
        time_dlg_->show(ctx_->host);
    }

    PageContext *ctx_ = nullptr;
    bool suppress_ = false;
    SectionHeader *sec_clock_ = nullptr;
    SettingCard *clock_card_ = nullptr;
    StatusPill *tz_pill_ = nullptr;
    ui::Button *set_time_btn_ = nullptr;
    SettingCard *format24_card_ = nullptr;
    ui::ToggleSwitch *format24_sw_ = nullptr;
    ExpanderCard *tz_exp_ = nullptr;
    ui::ComboBox *tz_region_combo_ = nullptr;
    ui::TextBox *tz_search_box_ = nullptr;
    ui::ComboBox *tz_zone_combo_ = nullptr;
    ui::Label *tz_count_lbl_ = nullptr;
    ui::Button *apply_tz_btn_ = nullptr;
    ui::Label *tz_quick_lbl_ = nullptr;
    SectionHeader *sec_lang_ = nullptr;
    SettingCard *lang_card_ = nullptr;
    ui::ComboBox *lang_combo_ = nullptr;
    ui::Dialog *time_dlg_ = nullptr;
    ui::Vec<ui::String> regions_;
    ui::Vec<ZoneEntry> all_zones_;
    ui::Vec<ZoneEntry> filtered_zones_;
    ui::Vec<LocaleCatalogEntry> catalogs_;
};

/* ---------------- 5. AccessibilityPage ---------------- */

class AccessibilityPage : public SettingsPage {
  public:
    PageMeta meta() const override {
        PageMeta m;
        m.id = "accessibility";
        m.icon = "accessibility";
        m.title_en = "Accessibility";
        m.title_es = "Accesibilidad";
        m.subtitle_en = "Text scaling, contrast, motion, and keyboard focus";
        m.subtitle_es = "Escala de texto, contraste, movimiento y foco de teclado";
        m.order = 90;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        typo_preview_ = new TypographyPreviewCard();
        col->add_child(typo_preview_);

        sec_vision_ = new SectionHeader(loc_str("Vision & Motion", "Visión y movimiento"));
        col->add_child(sec_vision_);

        scale_card_ = new SettingCard("accessibility", "", "");
        auto *scale_row = new ui::Row();
        scale_row->set_gap(10);
        scale_row->set_cross_align(ui::Align::Center);
        scale_slider_ = new ui::Slider(75.0f, 200.0f, ui::a11y().text_scale() * 100.0f);
        scale_slider_->set_step(5.0f);
        scale_slider_->set_fixed_width(156);
        scale_pill_ = new StatusPill("100%", PillTone::Accent, true, false);
        scale_slider_->on_change = [this](float pct) {
            if (suppress_) return;
            float factor = ui::clamp(pct / 100.0f, 0.75f, 2.0f);
            ui::a11y().set_text_scale(factor);
            if (ctx_ && ctx_->config) {
                ctx_->config->set_float("a11y.text_scale", factor);
                ctx_->config->save();
            }
            on_refresh();
            if (ctx_ && ctx_->on_a11y_changed) ctx_->on_a11y_changed();
        };
        scale_row->add_child(scale_slider_);
        scale_row->add_child(scale_pill_);
        scale_card_->set_trailing(scale_row);
        col->add_child(scale_card_);

        hc_card_ = new SettingCard("sun", "", "");
        hc_sw_ = new ui::ToggleSwitch("", ui::a11y().high_contrast());
        hc_sw_->on_change = [this](bool on) {
            if (suppress_) return;
            ui::a11y().set_high_contrast(on);
            if (ctx_ && ctx_->config) {
                ui::ThemeMode cur = ui::active_theme_mode();
                ctx_->config->set_string("appearance.theme", ConfigStore::theme_mode_name(cur));
                if (cur != ui::ThemeMode::HighContrast) {
                    ctx_->config->set_string("appearance.last_base_theme",
                                             ConfigStore::theme_mode_name(cur));
                }
                ctx_->config->save();
            }
            if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
        };
        hc_card_->set_trailing(hc_sw_);
        col->add_child(hc_card_);

        motion_card_ = new SettingCard("star", "", "");
        motion_sw_ = new ui::ToggleSwitch("", ui::a11y().reduced_motion());
        motion_sw_->on_change = [this](bool on) {
            if (suppress_) return;
            ui::a11y().set_reduced_motion(on);
            if (ctx_ && ctx_->config) {
                ctx_->config->set_bool("a11y.reduced_motion", on);
                ctx_->config->save();
            }
            if (ctx_ && ctx_->on_a11y_changed) ctx_->on_a11y_changed();
        };
        motion_card_->set_trailing(motion_sw_);
        col->add_child(motion_card_);

        focus_card_ = new SettingCard("check", "", "");
        focus_sw_ = new ui::ToggleSwitch("", ui::a11y().always_show_focus_ring());
        focus_sw_->on_change = [this](bool on) {
            if (suppress_) return;
            ui::a11y().set_always_show_focus_ring(on);
            if (ctx_ && ctx_->config) {
                ctx_->config->set_bool("a11y.always_focus_ring", on);
                ctx_->config->save();
            }
            if (ctx_ && ctx_->on_a11y_changed) ctx_->on_a11y_changed();
        };
        focus_card_->set_trailing(focus_sw_);
        col->add_child(focus_card_);

        sec_keys_ = new SectionHeader(loc_str("Keyboard Reference", "Referencia de teclado"));
        col->add_child(sec_keys_);

        shortcuts_exp_ = new ExpanderCard("terminal", "", "");
        populate_shortcuts();
        col->add_child(shortcuts_exp_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!scale_slider_) return;
        suppress_ = true;
        int32_t pct = static_cast<int32_t>(ui::a11y().text_scale() * 100.0f + 0.5f);
        scale_slider_->set_value(static_cast<float>(pct));
        ui::String ptxt = ui::String::format("%d%%", pct);
        if (scale_pill_) scale_pill_->set_text(ptxt.c_str());
        if (hc_sw_) hc_sw_->set_on(ui::a11y().high_contrast());
        if (motion_sw_) motion_sw_->set_on(ui::a11y().reduced_motion());
        if (focus_sw_) focus_sw_->set_on(ui::a11y().always_show_focus_ring());
        suppress_ = false;
        if (typo_preview_) typo_preview_->invalidate_layout();
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "a11y.text_scale";
            it.page_id = "accessibility";
            it.icon = "accessibility";
            it.title_en = "Text Scale";
            it.title_es = "Escala de texto";
            it.desc_en = "Scale typography globally from 75% to 200%";
            it.desc_es = "Escalar la tipografía globalmente entre 75% y 200%";
            it.category_en = "Accessibility";
            it.category_es = "Accesibilidad";
            it.keywords = "text font size scale dpi zoom texto fuente tamano letra";
            it.value_provider = []() {
                int32_t p = static_cast<int32_t>(ui::a11y().text_scale() * 100.0f + 0.5f);
                return ui::String::format("%d%%", p);
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "a11y.high_contrast";
            it.page_id = "accessibility";
            it.icon = "sun";
            it.title_en = "High Contrast Mode";
            it.title_es = "Modo de alto contraste";
            it.desc_en = "WCAG AAA >= 7:1 contrast on pure black";
            it.desc_es = "Contraste WCAG AAA >= 7:1 sobre negro puro";
            it.category_en = "Accessibility";
            it.category_es = "Accesibilidad";
            it.keywords = "high contrast hc wcag vision alto contraste";
            it.value_provider = []() {
                return ui::String(ui::a11y().high_contrast() ? loc_str("On", "Sí")
                                                             : loc_str("Off", "No"));
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "a11y.reduced_motion";
            it.page_id = "accessibility";
            it.icon = "star";
            it.title_en = "Reduced Motion";
            it.title_es = "Movimiento reducido";
            it.desc_en = "Disable UI animations and finish transitions immediately";
            it.desc_es = "Desactivar animaciones y completar transiciones al instante";
            it.category_en = "Accessibility";
            it.category_es = "Accesibilidad";
            it.keywords = "motion animation animaciones movimiento reducido";
            it.value_provider = []() {
                return ui::String(ui::a11y().reduced_motion() ? loc_str("On", "Sí")
                                                              : loc_str("Off", "No"));
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "a11y.focus_ring";
            it.page_id = "accessibility";
            it.icon = "check";
            it.title_en = "Always Show Focus Rings";
            it.title_es = "Mostrar siempre anillos de foco";
            it.desc_en = "Keep dual-ring keyboard focus indicators visible";
            it.desc_es = "Mantener visibles los indicadores de foco por teclado";
            it.category_en = "Accessibility";
            it.category_es = "Accesibilidad";
            it.keywords = "focus ring keyboard tab outline foco teclado";
            it.value_provider = []() {
                return ui::String(ui::a11y().always_show_focus_ring() ? loc_str("On", "Sí")
                                                                      : loc_str("Off", "No"));
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "a11y.shortcuts";
            it.page_id = "accessibility";
            it.icon = "terminal";
            it.title_en = "Keyboard Shortcuts";
            it.title_es = "Atajos de teclado";
            it.desc_en = "Reference sheet for BrisaOS desktop and Settings hotkeys";
            it.desc_es = "Hoja de referencia de atajos del escritorio y Configuración";
            it.category_en = "Accessibility";
            it.category_es = "Accesibilidad";
            it.keywords = "shortcuts hotkeys keys win alt ctrl atajos teclado";
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "a11y.text_scale") == 0) return scale_card_;
        if (strcmp(setting_id, "a11y.high_contrast") == 0) return hc_card_;
        if (strcmp(setting_id, "a11y.reduced_motion") == 0) return motion_card_;
        if (strcmp(setting_id, "a11y.focus_ring") == 0) return focus_card_;
        if (strcmp(setting_id, "a11y.shortcuts") == 0) return shortcuts_exp_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "a11y.text_scale") == 0 && scale_card_) {
            scale_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "a11y.high_contrast") == 0 && hc_card_) {
            hc_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "a11y.reduced_motion") == 0 && motion_card_) {
            motion_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "a11y.focus_ring") == 0 && focus_card_) {
            focus_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "a11y.shortcuts") == 0 && shortcuts_exp_) {
            shortcuts_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_vision_) return;
        sec_vision_->set_title(loc_str("Vision & Motion", "Visión y movimiento"));
        scale_card_->set_title(loc_str("Text Scale", "Escala de texto"));
        scale_card_->set_subtitle(
            loc_str("Resize UI labels and headings globally (75%–200%)",
                    "Redimensionar etiquetas y títulos globalmente (75%–200%)"));
        hc_card_->set_title(loc_str("High Contrast Mode", "Modo de alto contraste"));
        hc_card_->set_subtitle(
            loc_str("Restores your previous Light/Dark theme when turned off",
                    "Restaura el tema Claro/Oscuro anterior al desactivarlo"));
        motion_card_->set_title(loc_str("Reduced Motion", "Movimiento reducido"));
        motion_card_->set_subtitle(
            loc_str("Complete animations immediately to reduce visual movement",
                    "Completa las animaciones al instante para reducir movimiento"));
        focus_card_->set_title(loc_str("Always Show Focus Rings", "Mostrar siempre anillos de foco"));
        focus_card_->set_subtitle(
            loc_str("Show keyboard focus outlines even after pointer clicks",
                    "Mostrar bordes de foco incluso al hacer clic con el mouse"));
        sec_keys_->set_title(loc_str("Keyboard Reference", "Referencia de teclado"));
        shortcuts_exp_->set_title(loc_str("BrisaOS Keyboard Shortcuts",
                                          "Atajos de teclado de BrisaOS"));
        shortcuts_exp_->set_subtitle(
            loc_str("Global desktop, window snapping, and Settings shortcuts",
                    "Atajos globales del escritorio, ajuste de ventanas y Configuración"));
        populate_shortcuts();
        on_refresh();
    }

  private:
    void populate_shortcuts() {
        if (!shortcuts_exp_) return;
        shortcuts_exp_->body()->clear_children();
        struct KeyRef {
            const char *keys;
            const char *en;
            const char *es;
        };
        static constexpr KeyRef REFS[] = {
            {"Ctrl+K / Ctrl+F", "Open universal Settings search", "Abrir búsqueda universal"},
            {"Alt+Left / Right", "Navigate Settings history Back / Forward", "Ir atrás / adelante"},
            {"Ctrl+1..9", "Jump directly to a Settings section", "Saltar a una sección"},
            {"Ctrl+R / F5", "Refresh live system status", "Refrescar estado en vivo"},
            {"Win", "Toggle Start menu", "Abrir / cerrar menú Inicio"},
            {"Win+E", "Launch Brisa Files (Explorer)", "Abrir Explorador de archivos"},
            {"Win+D", "Toggle Show Desktop", "Mostrar / restaurar escritorio"},
            {"Win+L", "Lock session immediately", "Bloquear sesión"},
            {"Win+Tab", "Open Task View (virtual desktops)", "Vista de tareas (escritorios)"},
            {"Alt+Tab", "Cycle open windows", "Cambiar entre ventanas"},
            {"Win+Arrows", "Snap active window to half / quadrant", "Acoplar ventana activa"},
            {"Ctrl+Alt+F1..F3", "Switch between graphical desktop and TTYs", "Cambiar entre escritorio y TTY"},
        };
        ui::String count_pill = ui::String::format("%zu", sizeof(REFS) / sizeof(REFS[0]));
        shortcuts_exp_->set_summary_pill(count_pill.c_str(), PillTone::Neutral);
        for (size_t i = 0; i < sizeof(REFS) / sizeof(REFS[0]); i++) {
            auto *row = new ui::Row();
            row->set_main_align(ui::MainAlign::SpaceBetween);
            row->set_cross_align(ui::Align::Center);
            row->set_gap(12);
            auto *lbl = new ui::Label(loc_str(REFS[i].en, REFS[i].es), ui::TextStyle::Body);
            auto *cap = new StatusPill(REFS[i].keys, PillTone::Neutral, true, false);
            row->add_child(lbl);
            row->add_child(cap);
            shortcuts_exp_->body()->add_child(row);
        }
    }

    PageContext *ctx_ = nullptr;
    bool suppress_ = false;
    TypographyPreviewCard *typo_preview_ = nullptr;
    SectionHeader *sec_vision_ = nullptr;
    SettingCard *scale_card_ = nullptr;
    ui::Slider *scale_slider_ = nullptr;
    StatusPill *scale_pill_ = nullptr;
    SettingCard *hc_card_ = nullptr;
    ui::ToggleSwitch *hc_sw_ = nullptr;
    SettingCard *motion_card_ = nullptr;
    ui::ToggleSwitch *motion_sw_ = nullptr;
    SettingCard *focus_card_ = nullptr;
    ui::ToggleSwitch *focus_sw_ = nullptr;
    SectionHeader *sec_keys_ = nullptr;
    ExpanderCard *shortcuts_exp_ = nullptr;
};

} // namespace

void register_stage1_pages(PageRegistry &registry) {
    registry.register_page(new HomePage());
    registry.register_page(new TimeLangPage());
    registry.register_page(new AccessibilityPage());
}

} // namespace settings
