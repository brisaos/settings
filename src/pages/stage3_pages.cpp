#include "pages/stage3_pages.hpp"

#include "a11y.hpp"
#include "app.hpp"
#include "backend/display.hpp"
#include "backend/personalization.hpp"
#include "i18n_local.hpp"
#include "layout.hpp"
#include "theme.hpp"
#include "ui_kit/previews.hpp"
#include "ui_kit/setting_cards.hpp"
#include "widgets.hpp"

#include <stdio.h>
#include <string.h>

namespace settings {

namespace {

const char *theme_mode_label(ui::ThemeMode m) {
    switch (m) {
    case ui::ThemeMode::Dark:
        return tr("settings.core.dark");
    case ui::ThemeMode::HighContrast:
        return tr("settings.core.high_contrast");
    case ui::ThemeMode::Light:
    default:
        return tr("settings.core.light");
    }
}

/* ---------------- 1. DisplayPage ---------------- */

class DisplayPage : public SettingsPage {
  public:
    PageMeta meta() const override {
        PageMeta m;
        m.id = "display";
        m.icon = "desktop";
        m.title_en = "Display";
        m.title_es = "Pantalla";
        m.subtitle_en = "Connected monitors, scale, and brightness";
        m.subtitle_es = "Monitores conectados, escala y brillo";
        m.order = 25;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        sec_outputs_ = new SectionHeader("");
        col->add_child(sec_outputs_);

        map_ = new MonitorMapWidget();
        map_->on_select = [this](int32_t idx) {
            selected_mon_ = idx;
            sync_selected_monitor();
        };
        col->add_child(map_);

        output_card_ = new SettingCard("desktop", "", "");
        detect_btn_ = new ui::Button("", ui::ButtonVariant::Standard);
        detect_btn_->on_click = [this]() {
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(
                    tr("settings.pers.display_topology_refreshed"), false,
                    nullptr);
            }
        };
        output_card_->set_trailing(detect_btn_);
        col->add_child(output_card_);

        scale_card_ = new SettingCard("desktop", "", "");
        scale_combo_ = new ui::ComboBox();
        scale_combo_->set_fixed_width(136);
        scale_combo_->add_item("100%");
        scale_combo_->add_item("125%");
        scale_combo_->add_item("150%");
        scale_combo_->add_item("175%");
        scale_combo_->add_item("200%");
        scale_combo_->on_change = [this](int32_t idx) {
            if (suppress_) return;
            static constexpr int32_t SCALES[] = {100, 125, 150, 175, 200};
            if (idx < 0 || idx >= 5) return;
            int32_t pct = SCALES[idx];
            const char *oname = (selected_mon_ >= 0 &&
                                 static_cast<size_t>(selected_mon_) < monitors_.size())
                                    ? monitors_[static_cast<size_t>(selected_mon_)].name.c_str()
                                    : "";
            if (ctx_ && ctx_->config) {
                save_display_scale_preference(ctx_->config, oname, pct);
            }
            if (ctx_ && ctx_->show_toast) {
                ui::String msg = ui::String::format(
                    "%s %d%%",
                    tr("settings.pers.preferred_scale_saved"), pct);
                ctx_->show_toast(msg.c_str(), false, nullptr);
            }
        };
        scale_card_->set_trailing(scale_combo_);
        col->add_child(scale_card_);

        sec_bright_ = new SectionHeader("");
        col->add_child(sec_bright_);

        bright_card_ = new SettingCard("sun", "", "");
        auto *bright_row = new ui::Row();
        bright_row->set_gap(10);
        bright_row->set_cross_align(ui::Align::Center);
        bright_pill_ = new StatusPill("80%", PillTone::Accent, true, false);
        bright_slider_ = new ui::Slider(5.0f, 100.0f, 80.0f);
        bright_slider_->set_fixed_width(180);
        bright_slider_->set_step(5.0f);
        bright_slider_->on_change = [this](float v) {
            if (suppress_) return;
            int32_t pct = static_cast<int32_t>(v + 0.5f);
            apply_brightness_percent(pct, ctx_ ? ctx_->config : nullptr, &backlight_);
            if (bright_pill_) {
                ui::String txt = ui::String::format("%d%%", backlight_.percent);
                bright_pill_->set_text(txt.c_str());
            }
        };
        bright_row->add_child(bright_pill_);
        bright_row->add_child(bright_slider_);
        bright_card_->set_trailing(bright_row);
        col->add_child(bright_card_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!map_) return;
        if (ctx_ && ctx_->wl_display) {
            monitors_ = collect_monitors_from_wayland(ctx_->wl_display);
        }
        if (monitors_.empty()) {
            int32_t w = (ctx_ && ctx_->window && ctx_->window->width() > 0)
                            ? ctx_->window->width()
                            : 1280;
            int32_t h = (ctx_ && ctx_->window && ctx_->window->height() > 0)
                            ? ctx_->window->height()
                            : 720;
            uint32_t sc = (ctx_ && ctx_->window) ? ctx_->window->scale_120() : 120u;
            monitors_ = fallback_monitors_for_window(w, h, sc);
        }
        if (selected_mon_ < 0 || static_cast<size_t>(selected_mon_) >= monitors_.size()) {
            selected_mon_ = 0;
        }
        map_->set_monitors(monitors_);
        map_->set_selected_index(selected_mon_);
        sync_selected_monitor();

        backlight_ = collect_backlight_state(ctx_ ? ctx_->config : nullptr);
        suppress_ = true;
        if (bright_slider_) bright_slider_->set_value(static_cast<float>(backlight_.percent));
        if (bright_pill_) {
            ui::String pt = ui::String::format("%d%%", backlight_.percent);
            bright_pill_->set_text(pt.c_str());
            bright_pill_->set_tone(backlight_.available ? PillTone::Success : PillTone::Accent);
        }
        if (bright_card_) {
            if (backlight_.available) {
                ui::String sub = ui::String::format("%s: /sys/class/backlight/%s",
                                                    tr("settings.pers.hardware_backlight"),
                                                    backlight_.device_name.c_str());
                bright_card_->set_subtitle(sub.c_str());
            } else {
                bright_card_->set_subtitle(
                    tr("settings.pers.persisted_to_display_conf_no_sysfs_b"));
            }
        }
        suppress_ = false;
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "display.outputs";
            it.page_id = "display";
            it.icon = "desktop";
            it.title_en = "Connected Displays & Arrangement";
            it.title_es = "Pantallas conectadas y disposición";
            it.desc_en = "Live Wayland monitors, resolution, refresh rate, and geometry";
            it.desc_es = "Monitores Wayland activos, resolución, frecuencia y geometría";
            it.category_en = "Display";
            it.category_es = "Pantalla";
            it.keywords = "display monitor resolution refresh hz output wayland pantalla resolucion";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "display.scale";
            it.page_id = "display";
            it.icon = "desktop";
            it.title_en = "Display Scale";
            it.title_es = "Escala de pantalla";
            it.desc_en = "Preferred HiDPI scaling factor per output (100%–200%)";
            it.desc_es = "Factor de escala HiDPI preferido por monitor (100%–200%)";
            it.category_en = "Display";
            it.category_es = "Pantalla";
            it.keywords = "scale hidpi fractional dpi zoom pantalla escala";
            it.value_provider = [this]() {
                const ConfigStore *cfg = (ctx_ && ctx_->config) ? ctx_->config : search_config();
                int32_t scale = cfg ? ui::clamp(cfg->get_int("display.scale_pct", 100), 100, 200)
                                    : 100;
                return ui::String::format("%d%%", scale);
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "display.brightness";
            it.page_id = "display";
            it.icon = "sun";
            it.title_en = "Screen Brightness";
            it.title_es = "Brillo de pantalla";
            it.desc_en = "Adjust hardware /sys/class/backlight or display.conf brightness";
            it.desc_es = "Ajustar brillo en /sys/class/backlight o display.conf";
            it.category_en = "Display";
            it.category_es = "Pantalla";
            it.keywords = "brightness backlight dimmer sun brillo pantalla luz";
            it.value_provider = [this]() {
                const ConfigStore *cfg = (ctx_ && ctx_->config) ? ctx_->config : search_config();
                BacklightState b = collect_backlight_state(cfg);
                return ui::String::format("%d%%", b.percent);
            };
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "display.outputs") == 0) return output_card_;
        if (strcmp(setting_id, "display.scale") == 0) return scale_card_;
        if (strcmp(setting_id, "display.brightness") == 0) return bright_card_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "display.outputs") == 0 && output_card_) {
            output_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "display.scale") == 0 && scale_card_) {
            scale_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "display.brightness") == 0 && bright_card_) {
            bright_card_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_outputs_) return;
        sec_outputs_->set_title(tr("settings.pers.displays_topology"));
        if (detect_btn_) detect_btn_->set_label(tr("settings.pers.detect"));
        scale_card_->set_title(tr("settings.pers.preferred_scale"));
        scale_card_->set_subtitle(tr("settings.pers.saved_in_display_conf_for_compositor"));
        sec_bright_->set_title(tr("settings.pers.brightness"));
        bright_card_->set_title(tr("settings.pers.screen_brightness"));
        on_refresh();
    }

  private:
    void sync_selected_monitor() {
        if (!output_card_ || selected_mon_ < 0 ||
            static_cast<size_t>(selected_mon_) >= monitors_.size()) {
            return;
        }
        const MonitorInfo &m = monitors_[static_cast<size_t>(selected_mon_)];
        int32_t hz = (m.refresh_mhz + 500) / 1000;
        ui::String prim_tag =
            m.primary ? ui::String::format(" (%s)", tr("settings.display.primary"))
                      : ui::String("");
        ui::String title = ui::String::format(
            "%s · %dx%d @ %d Hz%s", m.name.c_str(),
            m.mode_w > 0 ? m.mode_w : m.logical_w, m.mode_h > 0 ? m.mode_h : m.logical_h, hz,
            prim_tag.c_str());
        ui::String sub = ui::String::format(
            "%s %s · %s: (%d,%d) %dx%d · %dx", m.make.c_str(), m.model.c_str(),
            tr("settings.pers.logical"), m.logical_x, m.logical_y, m.logical_w, m.logical_h,
            m.scale);
        if (m.phys_w_mm > 0 && m.phys_h_mm > 0) {
            sub.append(ui::String::format(" · %dx%d mm", m.phys_w_mm, m.phys_h_mm).c_str());
        }
        output_card_->set_title(title.c_str());
        output_card_->set_subtitle(sub.c_str());

        if (scale_combo_ && ctx_ && ctx_->config) {
            ui::String k = ui::String::format("display.scale_%s", m.name.c_str());
            int32_t saved = ctx_->config->get_int(
                k.c_str(), ctx_->config->get_int("display.scale_pct", m.scale * 100));
            suppress_ = true;
            int32_t idx = (saved >= 190) ? 4 : (saved >= 165 ? 3 : (saved >= 140 ? 2 : (saved >= 115 ? 1 : 0)));
            scale_combo_->set_selected_index(idx);
            suppress_ = false;
        }
    }

    PageContext *ctx_ = nullptr;
    bool suppress_ = false;
    ui::Vec<MonitorInfo> monitors_;
    int32_t selected_mon_ = 0;
    BacklightState backlight_;

    SectionHeader *sec_outputs_ = nullptr;
    MonitorMapWidget *map_ = nullptr;
    SettingCard *output_card_ = nullptr;
    ui::Button *detect_btn_ = nullptr;
    SettingCard *scale_card_ = nullptr;
    ui::ComboBox *scale_combo_ = nullptr;
    SectionHeader *sec_bright_ = nullptr;
    SettingCard *bright_card_ = nullptr;
    StatusPill *bright_pill_ = nullptr;
    ui::Slider *bright_slider_ = nullptr;
};

/* ---------------- 2. Full PersonalizationPage ---------------- */

class PersonalizationPage : public SettingsPage {
  public:
    PageMeta meta() const override {
        PageMeta m;
        m.id = "personalization";
        m.icon = "star";
        m.title_en = "Personalization";
        m.title_es = "Personalización";
        m.subtitle_en = "Desktop preview, theme, accent colors, and wallpaper";
        m.subtitle_es = "Vista previa, tema, acento y fondo de pantalla";
        m.order = 40;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        preview_ = new DesktopPreviewCard();
        col->add_child(preview_);

        /* ---- Theme & Accent ---- */
        sec_theme_ = new SectionHeader("");
        col->add_child(sec_theme_);

        theme_card_ = new SettingCard("moon", "", "");
        theme_combo_ = new ui::ComboBox();
        theme_combo_->set_fixed_width(168);
        theme_combo_->on_change = [this](int32_t idx) {
            if (suppress_) return;
            ui::ThemeMode prev = ui::active_theme_mode();
            ui::ThemeMode next = (idx == 1)
                                     ? ui::ThemeMode::Dark
                                     : (idx == 2 ? ui::ThemeMode::HighContrast
                                                 : ui::ThemeMode::Light);
            apply_theme(prev, next);
        };
        theme_card_->set_trailing(theme_combo_);
        col->add_child(theme_card_);

        accent_exp_ = new ExpanderCard("star", "", "");
        accent_exp_->set_expanded(true);
        swatches_ = new AccentSwatchGrid();
        swatches_->on_select = [this](gfx::Color c) { apply_accent(c); };
        accent_exp_->body()->add_child(swatches_);

        auto *hex_row = new ui::Row();
        hex_row->set_gap(8);
        hex_row->set_cross_align(ui::Align::Center);
        hex_box_ = new ui::TextBox("#0067c0", false);
        hex_box_->set_fixed_width(120);
        hex_box_->on_submit = [this](const ui::String &) { apply_hex_input(); };
        hex_apply_btn_ = new ui::Button("", ui::ButtonVariant::Accent);
        hex_apply_btn_->on_click = [this]() { apply_hex_input(); };
        hex_row->add_child(hex_box_);
        hex_row->add_child(hex_apply_btn_);
        accent_exp_->body()->add_child(hex_row);
        col->add_child(accent_exp_);

        /* ---- Wallpaper & Fit Mode ---- */
        sec_wp_ = new SectionHeader("");
        col->add_child(sec_wp_);

        wp_exp_ = new ExpanderCard("folder", "", "");
        wp_exp_->set_expanded(true);
        wp_gallery_ = new WallpaperGallery();
        wp_gallery_->on_select = [this](const WallpaperEntry &e) {
            state_.wallpaper_path = e.path;
            if (state_.wallpaper_mode == WallpaperMode::Solid) {
                state_.wallpaper_mode = WallpaperMode::Fill;
            }
            persist_wallpaper();
            sync_preview();
            if (ctx_ && ctx_->show_toast) {
                ui::String msg = ui::String::format("%s: %s",
                                                    tr("settings.pers.wallpaper"),
                                                    e.name.c_str());
                ctx_->show_toast(msg.c_str(), false, nullptr);
            }
        };
        wp_exp_->body()->add_child(wp_gallery_);

        auto *mode_row = new ui::Row();
        mode_row->set_main_align(ui::MainAlign::SpaceBetween);
        mode_row->set_cross_align(ui::Align::Center);
        mode_row->set_gap(8);
        wp_mode_lbl_ = new ui::Label("", ui::TextStyle::Body);
        wp_mode_combo_ = new ui::ComboBox();
        wp_mode_combo_->set_fixed_width(168);
        wp_mode_combo_->on_change = [this](int32_t idx) {
            if (suppress_) return;
            static constexpr WallpaperMode MODES[] = {
                WallpaperMode::Fill, WallpaperMode::Fit, WallpaperMode::Stretch,
                WallpaperMode::Center, WallpaperMode::Solid,
            };
            if (idx < 0 || idx >= 5) return;
            state_.wallpaper_mode = MODES[idx];
            if (solid_row_) {
                solid_row_->set_visible(state_.wallpaper_mode == WallpaperMode::Solid);
                solid_row_->invalidate_layout();
            }
            persist_wallpaper();
            sync_preview();
        };
        mode_row->add_child(wp_mode_lbl_);
        mode_row->add_child(wp_mode_combo_);
        wp_exp_->body()->add_child(mode_row);

        solid_row_ = new ui::Row();
        solid_row_->set_main_align(ui::MainAlign::SpaceBetween);
        solid_row_->set_cross_align(ui::Align::Center);
        solid_row_->set_gap(8);
        solid_color_lbl_ = new ui::Label("", ui::TextStyle::Body);
        auto *solid_ctrls = new ui::Row();
        solid_ctrls->set_gap(6);
        solid_ctrls->set_cross_align(ui::Align::Center);
        static constexpr const char *SOLID_HEXES[] = {
            "#1c4876", "#121826", "#164234", "#3c214b", "#262626",
        };
        for (size_t i = 0; i < sizeof(SOLID_HEXES) / sizeof(SOLID_HEXES[0]); i++) {
            const char *hx = SOLID_HEXES[i];
            auto *sb = new ui::Button(hx, ui::ButtonVariant::Subtle);
            sb->on_click = [this, hx]() { apply_solid_color_hex(hx); };
            solid_ctrls->add_child(sb);
        }
        solid_hex_box_ = new ui::TextBox("#1c4876", false);
        solid_hex_box_->set_fixed_width(104);
        solid_hex_box_->on_submit = [this](const ui::String &t) { apply_solid_color_hex(t.c_str()); };
        solid_apply_btn_ = new ui::Button("", ui::ButtonVariant::Accent);
        solid_apply_btn_->on_click = [this]() {
            if (solid_hex_box_) apply_solid_color_hex(solid_hex_box_->text().c_str());
        };
        solid_ctrls->add_child(solid_hex_box_);
        solid_ctrls->add_child(solid_apply_btn_);
        solid_row_->add_child(solid_color_lbl_);
        solid_row_->add_child(solid_ctrls);
        solid_row_->set_visible(false);
        wp_exp_->body()->add_child(solid_row_);
        col->add_child(wp_exp_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!theme_combo_) return;
        state_ = load_personalization_state(ctx_ ? ctx_->config : nullptr);
        state_.theme = ui::active_theme_mode();
        if (state_.theme != ui::ThemeMode::HighContrast) {
            state_.accent = ui::active_theme().accent;
        } else if (ctx_ && ctx_->config && ctx_->config->has_key("appearance.accent")) {
            state_.accent = ctx_->config->get_color("appearance.accent", ui::DEFAULT_ACCENT_LIGHT);
        }

        suppress_ = true;
        theme_combo_->set_selected_index(
            state_.theme == ui::ThemeMode::Dark
                ? 1
                : (state_.theme == ui::ThemeMode::HighContrast ? 2 : 0));

        ui::String hex = ConfigStore::format_hex_color(state_.accent);
        if (hex_box_) hex_box_->set_text(hex.c_str());
        if (accent_exp_) accent_exp_->set_summary_pill(hex.c_str(), PillTone::Accent);
        if (swatches_) swatches_->set_accent(state_.accent);

        if (wp_gallery_) {
            wp_gallery_->set_entries(scan_wallpapers());
            wp_gallery_->set_selected_path(state_.wallpaper_path.c_str());
        }
        if (wp_mode_combo_) {
            wp_mode_combo_->set_selected_index(static_cast<int32_t>(state_.wallpaper_mode));
        }
        if (solid_hex_box_) {
            solid_hex_box_->set_text(ConfigStore::format_hex_color(state_.solid_color).c_str());
        }
        if (solid_row_) {
            solid_row_->set_visible(state_.wallpaper_mode == WallpaperMode::Solid);
        }
        if (wp_exp_) {
            wp_exp_->set_summary_pill(wallpaper_mode_label(state_.wallpaper_mode), PillTone::Neutral);
        }
        suppress_ = false;
        sync_preview();
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "appearance.theme";
            it.page_id = "personalization";
            it.icon = "moon";
            it.title_en = "Theme Mode";
            it.title_es = "Modo de tema";
            it.desc_en = "Switch between Light, Dark, and High Contrast modes";
            it.desc_es = "Cambiar entre Claro, Oscuro y Alto contraste";
            it.category_en = "Personalization";
            it.category_es = "Personalización";
            it.keywords = "light dark hc high contrast theme claro oscuro mica apariencia";
            it.value_provider = []() { return ui::String(theme_mode_label(ui::active_theme_mode())); };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "appearance.accent";
            it.page_id = "personalization";
            it.icon = "star";
            it.title_en = "Accent Color";
            it.title_es = "Color de acento";
            it.desc_en = "Pick a Fluent accent preset or custom #RRGGBB hex with WCAG contrast";
            it.desc_es = "Elegí un color Fluent o código #RRGGBB con contraste WCAG";
            it.category_en = "Personalization";
            it.category_es = "Personalización";
            it.keywords = "accent color colour hex rgb swatch wcag acento colores";
            it.value_provider = []() {
                return ConfigStore::format_hex_color(ui::active_theme().accent);
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "appearance.wallpaper";
            it.page_id = "personalization";
            it.icon = "folder";
            it.title_en = "Background & Wallpaper";
            it.title_es = "Fondo de pantalla";
            it.desc_en = "Choose Brisa Bloom or /usr/share/wallpapers image and fit mode";
            it.desc_es = "Elegí Brisa Bloom o una imagen de /usr/share/wallpapers";
            it.category_en = "Personalization";
            it.category_es = "Personalización";
            it.keywords = "wallpaper background desktop image svg png fit fill fondo pantalla";
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "appearance.theme") == 0) return theme_card_;
        if (strcmp(setting_id, "appearance.accent") == 0) return accent_exp_;
        if (strcmp(setting_id, "appearance.wallpaper") == 0) return wp_exp_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "appearance.theme") == 0 && theme_card_) {
            theme_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "appearance.accent") == 0 && accent_exp_) {
            accent_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "appearance.wallpaper") == 0 && wp_exp_) {
            wp_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_theme_) return;
        sec_theme_->set_title(tr("settings.pers.theme_colors"));
        theme_card_->set_title(tr("settings.pers.theme_mode"));
        theme_card_->set_subtitle(tr("settings.pers.choose_light_dark_or_wcag_aaa_high_c"));
        accent_exp_->set_title(tr("settings.pers.accent_color"));
        accent_exp_->set_subtitle(
            tr("settings.pers.curated_fluent_swatches_custom_rrggb"));
        if (hex_apply_btn_) hex_apply_btn_->set_label(tr("settings.core.apply"));
        if (swatches_) swatches_->refresh_labels();

        sec_wp_->set_title(tr("settings.pers.background_wallpaper"));
        wp_exp_->set_title(tr("settings.pers.desktop_wallpaper"));
        wp_exp_->set_subtitle(
            tr("settings.pers.pick_a_wallpaper_from_usr_share_wall"));
        if (wp_mode_lbl_) wp_mode_lbl_->set_text(tr("settings.pers.fit_mode"));
        if (solid_color_lbl_) solid_color_lbl_->set_text(tr("settings.pers.solid_color"));
        if (solid_apply_btn_) solid_apply_btn_->set_label(tr("settings.core.apply"));

        suppress_ = true;
        theme_combo_->clear_items();
        theme_combo_->add_item(tr("settings.core.light"));
        theme_combo_->add_item(tr("settings.core.dark"));
        theme_combo_->add_item(tr("settings.core.high_contrast"));

        wp_mode_combo_->clear_items();
        wp_mode_combo_->add_item(wallpaper_mode_label(WallpaperMode::Fill));
        wp_mode_combo_->add_item(wallpaper_mode_label(WallpaperMode::Fit));
        wp_mode_combo_->add_item(wallpaper_mode_label(WallpaperMode::Stretch));
        wp_mode_combo_->add_item(wallpaper_mode_label(WallpaperMode::Center));
        wp_mode_combo_->add_item(wallpaper_mode_label(WallpaperMode::Solid));
        suppress_ = false;
        on_refresh();
    }

  private:
    void sync_preview() {
        if (!preview_) return;
        preview_->set_wallpaper(state_.wallpaper_path.c_str(), state_.wallpaper_mode,
                                state_.solid_color);
        if (wp_exp_) {
            wp_exp_->set_summary_pill(wallpaper_mode_label(state_.wallpaper_mode), PillTone::Neutral);
        }
    }

    void persist_wallpaper() {
        state_.theme = ui::active_theme_mode();
        if (state_.theme != ui::ThemeMode::HighContrast) {
            state_.accent = ui::active_theme().accent;
        }
        if (ctx_ && ctx_->config) {
            save_personalization_state(ctx_->config, state_);
        }
    }

    void apply_theme(ui::ThemeMode prev, ui::ThemeMode next) {
        if (next == ui::ThemeMode::HighContrast) {
            ui::a11y().set_high_contrast(true);
        } else {
            ui::a11y().set_high_contrast(false);
            ui::set_theme(next);
            state_.accent = ui::active_theme().accent;
        }
        state_.theme = next;
        if (ctx_ && ctx_->config) {
            if (next != ui::ThemeMode::HighContrast) {
                ctx_->config->set_string("appearance.last_base_theme",
                                         ConfigStore::theme_mode_name(next));
            }
            save_personalization_state(ctx_->config, state_);
        }
        if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
        if (ctx_ && ctx_->show_toast) {
            ui::String msg = ui::String::format("%s: %s", tr("settings.pers.theme_set_to"),
                                                theme_mode_label(next));
            ctx_->show_toast(msg.c_str(), false, [this, prev]() {
                if (prev == ui::ThemeMode::HighContrast) {
                    ui::a11y().set_high_contrast(true);
                } else {
                    ui::a11y().set_high_contrast(false);
                    ui::set_theme(prev);
                    state_.accent = ui::active_theme().accent;
                }
                state_.theme = prev;
                if (ctx_ && ctx_->config) {
                    if (prev != ui::ThemeMode::HighContrast) {
                        ctx_->config->set_string("appearance.last_base_theme",
                                                 ConfigStore::theme_mode_name(prev));
                    }
                    save_personalization_state(ctx_->config, state_);
                }
                if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
            });
        }
    }

    void apply_accent(gfx::Color next) {
        gfx::Color prev = ui::active_theme().accent;
        ui::set_accent_color(next);
        state_.accent = next;
        if (ctx_ && ctx_->config) {
            save_personalization_state(ctx_->config, state_);
        }
        on_refresh();
        if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
        if (ctx_ && ctx_->show_toast) {
            ui::String hex = ConfigStore::format_hex_color(next);
            ui::String msg = ui::String::format("%s %s",
                                                tr("settings.pers.accent_color_updated_to"),
                                                hex.c_str());
            ctx_->show_toast(msg.c_str(), false, [this, prev]() {
                ui::set_accent_color(prev);
                state_.accent = prev;
                if (ctx_ && ctx_->config) {
                    save_personalization_state(ctx_->config, state_);
                }
                on_refresh();
                if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
            });
        }
    }

    void apply_hex_input() {
        if (!hex_box_) return;
        gfx::Color c;
        if (!ConfigStore::parse_hex_color(hex_box_->text().c_str(), &c)) {
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(
                    tr("settings.pers.invalid_hex_color_use_rrggbb"),
                    true, nullptr);
            }
            return;
        }
        apply_accent(c);
    }

    void apply_solid_color_hex(const char *raw) {
        gfx::Color c;
        if (!ConfigStore::parse_hex_color(raw, &c)) {
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(
                    tr("settings.pers.invalid_hex_color_use_rrggbb"),
                    true, nullptr);
            }
            return;
        }
        state_.solid_color = c;
        state_.wallpaper_mode = WallpaperMode::Solid;
        if (solid_hex_box_) {
            solid_hex_box_->set_text(ConfigStore::format_hex_color(c).c_str());
        }
        persist_wallpaper();
        sync_preview();
        if (ctx_ && ctx_->show_toast) {
            ui::String hex = ConfigStore::format_hex_color(c);
            ui::String msg = ui::String::format("%s %s",
                                                tr("settings.pers.solid_wallpaper_color_set_to"),
                                                hex.c_str());
            ctx_->show_toast(msg.c_str(), false, nullptr);
        }
    }

    PageContext *ctx_ = nullptr;
    bool suppress_ = false;
    PersonalizationState state_;

    DesktopPreviewCard *preview_ = nullptr;
    SectionHeader *sec_theme_ = nullptr;
    SettingCard *theme_card_ = nullptr;
    ui::ComboBox *theme_combo_ = nullptr;
    ExpanderCard *accent_exp_ = nullptr;
    AccentSwatchGrid *swatches_ = nullptr;
    ui::TextBox *hex_box_ = nullptr;
    ui::Button *hex_apply_btn_ = nullptr;

    SectionHeader *sec_wp_ = nullptr;
    ExpanderCard *wp_exp_ = nullptr;
    WallpaperGallery *wp_gallery_ = nullptr;
    ui::Label *wp_mode_lbl_ = nullptr;
    ui::ComboBox *wp_mode_combo_ = nullptr;
    ui::Row *solid_row_ = nullptr;
    ui::Label *solid_color_lbl_ = nullptr;
    ui::TextBox *solid_hex_box_ = nullptr;
    ui::Button *solid_apply_btn_ = nullptr;
};

} // namespace

void register_stage3_pages(PageRegistry &registry) {
    registry.register_page(new DisplayPage());
    registry.register_page(new PersonalizationPage());
}

} // namespace settings
