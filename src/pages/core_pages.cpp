#include "pages/core_pages.hpp"

#include "a11y.hpp"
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
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

namespace settings {

namespace {

struct AccentPreset {
    const char *name_en;
    const char *name_es;
    gfx::Color color;
};

constexpr AccentPreset ACCENT_PRESETS[] = {
    {"Brisa Blue", "Azul Brisa", gfx::Color::rgb(0, 103, 192)},
    {"Ocean Teal", "Turquesa", gfx::Color::rgb(0, 131, 143)},
    {"Emerald", "Esmeralda", gfx::Color::rgb(16, 124, 65)},
    {"Amber", "Ámbar", gfx::Color::rgb(202, 80, 16)},
    {"Crimson", "Carmesí", gfx::Color::rgb(196, 43, 28)},
    {"Violet", "Violeta", gfx::Color::rgb(116, 77, 169)},
    {"Indigo", "Índigo", gfx::Color::rgb(79, 107, 237)},
    {"Slate", "Pizarra", gfx::Color::rgb(92, 107, 115)},
};

constexpr size_t ACCENT_PRESET_COUNT = sizeof(ACCENT_PRESETS) / sizeof(ACCENT_PRESETS[0]);

struct QuickSysSnapshot {
    ui::String hostname;
    ui::String kernel;
    ui::String arch;
    int32_t cpu_cores = 1;
    uint64_t mem_total_kb = 0;
    uint64_t mem_avail_kb = 0;
    uint64_t swap_total_kb = 0;
    uint64_t swap_free_kb = 0;
};

QuickSysSnapshot read_quick_sys_snapshot() {
    QuickSysSnapshot s;
    char hbuf[128] = {};
    if (gethostname(hbuf, sizeof(hbuf) - 1) == 0 && hbuf[0]) {
        s.hostname = hbuf;
    } else {
        s.hostname = "brisa";
    }
    struct utsname u;
    memset(&u, 0, sizeof(u));
    if (uname(&u) == 0) {
        s.kernel = ui::String::format("%s %s", u.sysname, u.release);
        s.arch = u.machine;
    } else {
        s.kernel = "Linux";
        s.arch = "x86_64";
    }
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    s.cpu_cores = (cores > 0 && cores < 1024) ? static_cast<int32_t>(cores) : 1;

    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof(line), f)) {
            unsigned long long val = 0;
            if (sscanf(line, "MemTotal: %llu kB", &val) == 1) {
                s.mem_total_kb = val;
            } else if (sscanf(line, "MemAvailable: %llu kB", &val) == 1) {
                s.mem_avail_kb = val;
            } else if (sscanf(line, "SwapTotal: %llu kB", &val) == 1) {
                s.swap_total_kb = val;
            } else if (sscanf(line, "SwapFree: %llu kB", &val) == 1) {
                s.swap_free_kb = val;
            }
        }
        fclose(f);
    }
    return s;
}

ui::String format_mib(uint64_t kb) {
    double mib = static_cast<double>(kb) / 1024.0;
    if (mib >= 1024.0) {
        return ui::String::format("%.1f GiB", mib / 1024.0);
    }
    return ui::String::format("%.0f MiB", mib);
}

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

/* Custom live miniature Fluent preview card showing active theme, accent, and WCAG contrast. */
class AppearancePreviewCard : public ui::Widget {
  public:
    AppearancePreviewCard() = default;

    ui::Size measure(ui::Size available) override {
        measured_size_ = apply_constraints(ui::Size{available.w, 156});
        return measured_size_;
    }

    void paint(ui::PaintContext &ctx) override {
        const ui::ThemeTokens &th = ui::active_theme();
        ctx.fill_rounded_rect(bounds_, th.radius_card, th.card_bg);
        ctx.stroke_rounded_rect(bounds_, th.radius_card, th.border_width, th.ctrl_border);

        /* Left miniature desktop preview window (230x124). */
        int32_t pw = ui::min(236, ui::max(150, bounds_.w / 2 - 20));
        int32_t ph = 124;
        gfx::Rect desk{bounds_.x + 16, bounds_.y + (bounds_.h - ph) / 2, pw, ph};
        gfx::Color wall = (th.mode == ui::ThemeMode::HighContrast)
                              ? gfx::Color::rgb(0, 0, 0)
                              : (th.mode == ui::ThemeMode::Dark
                                     ? ui::adjust_lightness(th.accent, -0.34f)
                                     : ui::adjust_lightness(th.accent, 0.34f));
        ctx.fill_rounded_rect(desk, 8, wall);
        /* Ambient bloom accent glow inside preview wallpaper. */
        if (th.mode != ui::ThemeMode::HighContrast) {
            ctx.fill_rounded_rect(gfx::Rect{desk.x + pw / 3, desk.y + 10, pw / 2, ph / 2}, 24,
                                  gfx::Color::rgba(th.accent.r, th.accent.g, th.accent.b, 85));
        }

        /* Miniature Fluent window inside preview. */
        gfx::Rect mw{desk.x + 18, desk.y + 14, ui::max(60, pw - 36), ph - 38};
        ctx.fill_rounded_rect(mw, 6, th.card_bg);
        ctx.stroke_rounded_rect(mw, 6, 1, th.ctrl_border_strong);
        ctx.fill_rounded_rect(gfx::Rect{mw.x + 8, mw.y + 8, ui::min(72, mw.w - 24), 7}, 3,
                              th.text_primary);
        ctx.fill_rounded_rect(gfx::Rect{mw.x + 8, mw.y + 20, ui::min(110, mw.w - 24), 5}, 2,
                              th.text_secondary);
        /* Accent primary button & toggle pill inside mini window. */
        ctx.fill_rounded_rect(gfx::Rect{mw.x + 8, mw.y + mw.h - 22, 46, 14}, 4, th.accent);
        ctx.fill_rounded_rect(gfx::Rect{mw.x + 60, mw.y + mw.h - 22, 34, 14}, 4, th.ctrl_hover);

        /* Miniature bottom taskbar strip. */
        gfx::Rect tb{desk.x + 4, desk.y + desk.h - 18, desk.w - 8, 14};
        ctx.fill_rounded_rect(tb, 4, th.flyout_bg);
        int32_t mid = tb.x + tb.w / 2;
        ctx.fill_rounded_rect(gfx::Rect{mid - 20, tb.y + 3, 8, 8}, 2, th.accent);
        ctx.fill_rounded_rect(gfx::Rect{mid - 8, tb.y + 3, 8, 8}, 2, th.text_secondary);
        ctx.fill_rounded_rect(gfx::Rect{mid + 4, tb.y + 3, 8, 8}, 2, th.text_secondary);
        ctx.fill_rounded_rect(gfx::Rect{mid + 16, tb.y + 3, 8, 8}, 2, th.text_secondary);
        ctx.stroke_rounded_rect(desk, 8, 1, th.ctrl_border);

        /* Right-side live theme & WCAG contrast summary. */
        int32_t rx = desk.x + desk.w + 20;
        int32_t rw = ui::max(0, bounds_.x + bounds_.w - 16 - rx);
        if (rw > 40 && ctx.push_clip(gfx::Rect{rx, bounds_.y + 12, rw, bounds_.h - 24})) {
            const gfx::Font *ft = ui::fonts().get(ui::FontRole::SemiBold, 16u, ctx.scale_120());
            const gfx::Font *fb = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());
            const gfx::Font *fm = ui::fonts().get(ui::FontRole::Mono, 11u, ctx.scale_120());

            int32_t y = bounds_.y + 22;
            if (ft && ft->valid()) {
                ui::String heading = ui::String::format(
                    "%s · %s", loc_str("Live Preview", "Vista previa viva"),
                    theme_label_localized(th.mode));
                ctx.draw_text(*ft, rx, y, heading.c_str(), th.text_primary);
                y += 26;
            }
            if (fb && fb->valid()) {
                const char *sub = loc_str("Theme tokens and accent contrast update immediately.",
                                          "Los tokens de tema y contraste se actualizan al instante.");
                ctx.draw_text(*fb, rx, y, sub, th.text_secondary);
                y += 24;
            }
            /* Accent hex + live WCAG 2.1 contrast badge. */
            float cr = ui::contrast_ratio(th.accent, th.text_on_accent);
            const char *grade = (cr >= 7.0f) ? "AAA" : ((cr >= 4.5f) ? "AA" : "Large");
            ui::String hex = ConfigStore::format_hex_color(th.accent);
            ui::String wcag = ui::String::format("%s  ·  WCAG %.1f:1 (%s)", hex.c_str(),
                                                 static_cast<double>(cr), grade);

            gfx::Rect chip{rx, y, ui::min(rw, 210), 26};
            ctx.fill_rounded_rect(chip, 13, th.accent);
            if (fm && fm->valid()) {
                int32_t lh = ui::phys_to_logical(fm->line_height(), ctx.scale_120());
                ctx.draw_text(*fm, chip.x + 12, chip.y + (chip.h - lh) / 2, wcag.c_str(),
                              th.text_on_accent);
            }
            ctx.pop_clip();
        }
    }
};

/* Interactive Fluent accent swatch bar with checkmark indicator and keyboard navigation. */
class AccentSwatchBar : public ui::Widget {
  public:
    AccentSwatchBar() : hovered_(-1), focused_idx_(0) {
        focusable_ = true;
        set_accessible_name("Accent color swatches");
    }

    ui::Callback<void(gfx::Color)> on_pick;

    ui::Size measure(ui::Size available) override {
        measured_size_ = apply_constraints(ui::Size{available.w, 46});
        return measured_size_;
    }

    void paint(ui::PaintContext &ctx) override {
        const ui::ThemeTokens &th = ui::active_theme();
        int32_t sz = 30;
        int32_t gap = 10;
        int32_t x = bounds_.x + 2;
        int32_t y = bounds_.y + (bounds_.h - sz) / 2;

        for (size_t i = 0; i < ACCENT_PRESET_COUNT; i++) {
            gfx::Rect r{x, y, sz, sz};
            if (r.x + r.w > bounds_.x + bounds_.w) {
                break;
            }
            gfx::Color c = ACCENT_PRESETS[i].color;
            bool sel = (c.r == th.accent.r && c.g == th.accent.g && c.b == th.accent.b);
            bool hov = (static_cast<int32_t>(i) == hovered_);
            ctx.fill_rounded_rect(r, 15, c);
            if (sel || hov) {
                gfx::Rect ring{r.x - 3, r.y - 3, r.w + 6, r.h + 6};
                ctx.stroke_rounded_rect(ring, 18, 2, sel ? th.text_primary : th.ctrl_border_strong);
            }
            if (sel) {
                float lum = ui::relative_luminance(c);
                gfx::Color chk = (lum > 0.35f) ? gfx::Color::rgb(16, 16, 16)
                                               : gfx::Color::rgb(255, 255, 255);
                ui::icons().draw(ctx, "check", r.x + 8, r.y + 8, 14, chk);
            }
            if (focus_visible_ && static_cast<int32_t>(i) == focused_idx_) {
                ui::draw_focus_indicator(ctx, gfx::Rect{r.x - 3, r.y - 3, r.w + 6, r.h + 6}, 18);
            }
            x += sz + gap;
        }
    }

    bool on_pointer(const ui::PointerEvent &ev) override {
        int32_t idx = index_at(ev.x, ev.y);
        if (ev.kind == ui::PointerEventKind::Motion || ev.kind == ui::PointerEventKind::Enter) {
            if (idx != hovered_) {
                hovered_ = idx;
                invalidate();
            }
            return false;
        }
        if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left && idx >= 0) {
            focused_idx_ = idx;
            if (on_pick) {
                on_pick(ACCENT_PRESETS[static_cast<size_t>(idx)].color);
            }
            return true;
        }
        return false;
    }

    bool on_key(const ui::KeyEvent &ev) override {
        if (ev.kind != ui::KeyEventKind::Down) {
            return false;
        }
        int32_t n = static_cast<int32_t>(ACCENT_PRESET_COUNT);
        if (ev.keycode == KEY_RIGHT) {
            focused_idx_ = (focused_idx_ + 1) % n;
            invalidate();
            return true;
        }
        if (ev.keycode == KEY_LEFT) {
            focused_idx_ = (focused_idx_ - 1 + n) % n;
            invalidate();
            return true;
        }
        if (ev.keycode == KEY_ENTER || ev.keycode == KEY_SPACE) {
            if (on_pick) {
                on_pick(ACCENT_PRESETS[static_cast<size_t>(focused_idx_)].color);
            }
            return true;
        }
        return false;
    }

    void on_hover_changed(bool hovered) override {
        if (!hovered) {
            hovered_ = -1;
            invalidate();
        }
    }

  private:
    int32_t index_at(int32_t px, int32_t py) const {
        int32_t sz = 30;
        int32_t gap = 10;
        int32_t x = bounds_.x + 2;
        int32_t y = bounds_.y + (bounds_.h - sz) / 2;
        for (size_t i = 0; i < ACCENT_PRESET_COUNT; i++) {
            if (px >= x && py >= y && px < x + sz && py < y + sz) {
                return static_cast<int32_t>(i);
            }
            x += sz + gap;
        }
        return -1;
    }

    int32_t hovered_;
    int32_t focused_idx_;
};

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

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!hero_card_) return;
        QuickSysSnapshot s = read_quick_sys_snapshot();
        ui::String title = ui::String::format("%s · BrisaOS", s.hostname.c_str());
        ui::String sub = ui::String::format("%s (%s) · %d %s · %s RAM", s.kernel.c_str(),
                                            s.arch.c_str(), s.cpu_cores,
                                            loc_str("cores", "núcleos"),
                                            format_mib(s.mem_total_kb).c_str());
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
            ui::String mem = format_mib(s.mem_total_kb);
            row_sys_->set_value_text(mem.c_str(), PillTone::Success);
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
        row_pers_->set_subtitle(loc_str("Theme mode, Fluent accent color, and contrast check",
                                        "Modo de tema, color de acento y contraste WCAG"));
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
            loc_str("Hardware summary, memory usage, and configuration paths",
                    "Resumen de hardware, memoria y rutas de configuración"));
        on_refresh();
    }

  private:
    void copy_specs() {
        QuickSysSnapshot s = read_quick_sys_snapshot();
        ui::String clip = ui::String::format(
            "BrisaOS (%s %s)\nHost: %s\nCPU Cores: %d\nRAM: %s\nTheme: %s",
            s.kernel.c_str(), s.arch.c_str(), s.hostname.c_str(), s.cpu_cores,
            format_mib(s.mem_total_kb).c_str(),
            ConfigStore::theme_mode_name(ui::active_theme_mode()));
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
    ActionRow *row_lang_ = nullptr;
    ActionRow *row_a11y_ = nullptr;
    ActionRow *row_sys_ = nullptr;
};

/* ---------------- 2. SystemPage ---------------- */

class SystemPage : public SettingsPage {
  public:
    PageMeta meta() const override {
        PageMeta m;
        m.id = "system";
        m.icon = "desktop";
        m.title_en = "System";
        m.title_es = "Sistema";
        m.subtitle_en = "About this device, memory, and configuration";
        m.subtitle_es = "Acerca del equipo, memoria y configuración";
        m.order = 20;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        sec_about_ = new SectionHeader(loc_str("About This Device", "Acerca de este equipo"));
        col->add_child(sec_about_);

        about_card_ = new SettingCard("info", "", "");
        copy_btn_ = new ui::Button(loc_str("Copy specs", "Copiar datos"), ui::ButtonVariant::Accent);
        copy_btn_->set_icon_name("copy");
        copy_btn_->on_click = [this]() {
            QuickSysSnapshot s = read_quick_sys_snapshot();
            ui::String clip = ui::String::format(
                "BrisaOS\nHost: %s\nKernel: %s (%s)\nCPUs: %d\nMemory: %s", s.hostname.c_str(),
                s.kernel.c_str(), s.arch.c_str(), s.cpu_cores, format_mib(s.mem_total_kb).c_str());
            ui::clipboard().set_text(clip.c_str());
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(
                    loc_str("Copied device specifications", "Especificaciones copiadas"), false,
                    nullptr);
            }
        };
        about_card_->set_trailing(copy_btn_);
        col->add_child(about_card_);

        sec_mem_ = new SectionHeader(loc_str("Memory & Swap", "Memoria y swap"));
        col->add_child(sec_mem_);

        mem_exp_ = new ExpanderCard("desktop", "", "");
        mem_exp_->set_expanded(true);
        ram_bar_ = new UsageBar("RAM", 0.0f, "");
        swap_bar_ = new UsageBar("Swap / zram", 0.0f, "");
        mem_exp_->body()->add_child(ram_bar_);
        mem_exp_->body()->add_child(swap_bar_);
        col->add_child(mem_exp_);

        sec_cfg_ = new SectionHeader(loc_str("Configuration Storage", "Almacenamiento de ajustes"));
        col->add_child(sec_cfg_);

        cfg_exp_ = new ExpanderCard("settings", "", "");
        cfg_path_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        cfg_path_lbl_->set_secondary(true);
        rt_path_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        rt_path_lbl_->set_secondary(true);
        cfg_exp_->body()->add_child(cfg_path_lbl_);
        cfg_exp_->body()->add_child(rt_path_lbl_);
        col->add_child(cfg_exp_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!about_card_) return;
        QuickSysSnapshot s = read_quick_sys_snapshot();
        ui::String title = ui::String::format("%s · %s", s.hostname.c_str(), s.kernel.c_str());
        ui::String sub = ui::String::format("%s: %s · %d %s", loc_str("Architecture", "Arquitectura"),
                                            s.arch.c_str(), s.cpu_cores,
                                            loc_str("logical CPUs", "CPUs lógicas"));
        about_card_->set_title(title.c_str());
        about_card_->set_subtitle(sub.c_str());

        if (s.mem_total_kb > 0) {
            uint64_t used = (s.mem_total_kb > s.mem_avail_kb) ? (s.mem_total_kb - s.mem_avail_kb) : 0;
            float ratio = static_cast<float>(used) / static_cast<float>(s.mem_total_kb);
            ui::String used_s = format_mib(used);
            ui::String tot_s = format_mib(s.mem_total_kb);
            ui::String val = ui::String::format("%s / %s", used_s.c_str(), tot_s.c_str());
            ram_bar_->set_ratio(ratio);
            ram_bar_->set_value_text(val.c_str());
            mem_exp_->set_summary_pill(val.c_str(),
                                       ratio > 0.85f ? PillTone::Warning : PillTone::Success);
        }
        if (s.swap_total_kb > 0) {
            uint64_t su = (s.swap_total_kb > s.swap_free_kb) ? (s.swap_total_kb - s.swap_free_kb) : 0;
            float sr = static_cast<float>(su) / static_cast<float>(s.swap_total_kb);
            ui::String su_s = format_mib(su);
            ui::String st_s = format_mib(s.swap_total_kb);
            ui::String sval = ui::String::format("%s / %s", su_s.c_str(), st_s.c_str());
            swap_bar_->set_ratio(sr);
            swap_bar_->set_value_text(sval.c_str());
            swap_bar_->set_visible(true);
        } else {
            swap_bar_->set_visible(false);
        }

        if (ctx_ && ctx_->config) {
            bool sb = ctx_->config->is_sandboxed();
            cfg_exp_->set_summary_pill(
                sb ? loc_str("Sandbox", "Sandbox") : loc_str("Live OS", "Sistema"),
                sb ? PillTone::Warning : PillTone::Success);
            ui::String cp = ui::String::format("%s: %s", loc_str("Config file", "Archivo config"),
                                               ctx_->config->config_path().c_str());
            ui::String rp = ui::String::format("%s: %s", loc_str("Runtime dir", "Dir runtime"),
                                               ctx_->config->runtime_dir().c_str());
            cfg_path_lbl_->set_text(cp.c_str());
            rt_path_lbl_->set_text(rp.c_str());
        }
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "system.about";
            it.page_id = "system";
            it.icon = "info";
            it.title_en = "About This Device";
            it.title_es = "Acerca de este equipo";
            it.desc_en = "Hostname, Linux kernel version, architecture, and CPU cores";
            it.desc_es = "Nombre de equipo, versión del kernel Linux, arquitectura y CPUs";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "about specs kernel hostname cpu uname version acerca equipo";
            it.value_provider = []() { return read_quick_sys_snapshot().hostname; };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "system.memory";
            it.page_id = "system";
            it.icon = "desktop";
            it.title_en = "Memory & zram Swap";
            it.title_es = "Memoria y swap zram";
            it.desc_en = "Live RAM and compressed zram usage";
            it.desc_es = "Uso en vivo de RAM y swap comprimido zram";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "ram memory swap zram meminfo memoria";
            it.value_provider = []() { return format_mib(read_quick_sys_snapshot().mem_total_kb); };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "system.config";
            it.page_id = "system";
            it.icon = "settings";
            it.title_en = "Configuration File & Sandbox";
            it.title_es = "Archivo de configuración y sandbox";
            it.desc_en = "Inspect where Brisa Settings persists configuration";
            it.desc_es = "Ver dónde Brisa Settings guarda la configuración";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "config ini settings.conf sandbox runtime path ruta";
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "system.about") == 0) return about_card_;
        if (strcmp(setting_id, "system.memory") == 0) return mem_exp_;
        if (strcmp(setting_id, "system.config") == 0) return cfg_exp_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "system.about") == 0 && about_card_) {
            about_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "system.memory") == 0 && mem_exp_) {
            mem_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "system.config") == 0 && cfg_exp_) {
            cfg_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_about_) return;
        sec_about_->set_title(loc_str("About This Device", "Acerca de este equipo"));
        if (copy_btn_) copy_btn_->set_label(loc_str("Copy specs", "Copiar datos"));
        sec_mem_->set_title(loc_str("Memory & Swap", "Memoria y swap"));
        mem_exp_->set_title(loc_str("Memory Usage", "Uso de memoria"));
        mem_exp_->set_subtitle(loc_str("Live readout from /proc/meminfo",
                                       "Lectura en vivo desde /proc/meminfo"));
        sec_cfg_->set_title(loc_str("Configuration Storage", "Almacenamiento de ajustes"));
        cfg_exp_->set_title(loc_str("Settings Persistence", "Persistencia de ajustes"));
        cfg_exp_->set_subtitle(loc_str("Atomic INI configuration and runtime sync paths",
                                       "Configuración INI atómica y rutas de sincronización"));
        on_refresh();
    }

  private:
    PageContext *ctx_ = nullptr;
    SectionHeader *sec_about_ = nullptr;
    SettingCard *about_card_ = nullptr;
    ui::Button *copy_btn_ = nullptr;
    SectionHeader *sec_mem_ = nullptr;
    ExpanderCard *mem_exp_ = nullptr;
    UsageBar *ram_bar_ = nullptr;
    UsageBar *swap_bar_ = nullptr;
    SectionHeader *sec_cfg_ = nullptr;
    ExpanderCard *cfg_exp_ = nullptr;
    ui::Label *cfg_path_lbl_ = nullptr;
    ui::Label *rt_path_lbl_ = nullptr;
};

/* ---------------- 3. PersonalizationPage ---------------- */

class PersonalizationPage : public SettingsPage {
  public:
    PageMeta meta() const override {
        PageMeta m;
        m.id = "personalization";
        m.icon = "star";
        m.title_en = "Personalization";
        m.title_es = "Personalización";
        m.subtitle_en = "Theme mode, accent colors, and Fluent surfaces";
        m.subtitle_es = "Modo de tema, colores de acento y superficies Fluent";
        m.order = 40;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        preview_ = new AppearancePreviewCard();
        col->add_child(preview_);

        sec_theme_ = new SectionHeader(loc_str("Theme & Colors", "Tema y colores"));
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
        swatches_ = new AccentSwatchBar();
        swatches_->on_pick = [this](gfx::Color c) { apply_accent(c); };
        accent_exp_->body()->add_child(swatches_);

        auto *hex_row = new ui::Row();
        hex_row->set_gap(8);
        hex_row->set_cross_align(ui::Align::Center);
        hex_box_ = new ui::TextBox("#0067c0", false);
        hex_box_->set_fixed_width(120);
        hex_box_->on_submit = [this](const ui::String &) { apply_hex_input(); };
        hex_apply_btn_ = new ui::Button(loc_str("Apply", "Aplicar"), ui::ButtonVariant::Accent);
        hex_apply_btn_->on_click = [this]() { apply_hex_input(); };
        hex_row->add_child(hex_box_);
        hex_row->add_child(hex_apply_btn_);
        accent_exp_->body()->add_child(hex_row);
        col->add_child(accent_exp_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!theme_combo_) return;
        suppress_ = true;
        ui::ThemeMode m = ui::active_theme_mode();
        theme_combo_->set_selected_index(
            m == ui::ThemeMode::Dark ? 1 : (m == ui::ThemeMode::HighContrast ? 2 : 0));
        ui::String hex = ConfigStore::format_hex_color(ui::active_theme().accent);
        if (hex_box_) hex_box_->set_text(hex.c_str());
        if (accent_exp_) accent_exp_->set_summary_pill(hex.c_str(), PillTone::Accent);
        suppress_ = false;
        if (preview_) preview_->invalidate();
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
            it.value_provider = []() {
                return ui::String(theme_label_localized(ui::active_theme_mode()));
            };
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
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "appearance.theme") == 0) return theme_card_;
        if (strcmp(setting_id, "appearance.accent") == 0) return accent_exp_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "appearance.theme") == 0 && theme_card_) {
            theme_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "appearance.accent") == 0 && accent_exp_) {
            accent_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_theme_) return;
        sec_theme_->set_title(loc_str("Theme & Colors", "Tema y colores"));
        theme_card_->set_title(loc_str("Theme Mode", "Modo de tema"));
        theme_card_->set_subtitle(
            loc_str("Choose Light, Dark, or WCAG AAA High Contrast",
                    "Elegí Claro, Oscuro o Alto contraste WCAG AAA"));
        suppress_ = true;
        theme_combo_->clear_items();
        theme_combo_->add_item(loc_str("Light", "Claro"));
        theme_combo_->add_item(loc_str("Dark", "Oscuro"));
        theme_combo_->add_item(loc_str("High Contrast", "Alto contraste"));
        suppress_ = false;

        accent_exp_->set_title(loc_str("Accent Color", "Color de acento"));
        accent_exp_->set_subtitle(
            loc_str("Curated Fluent swatches or custom hex color",
                    "Paleta Fluent curada o color hexadecimal personalizado"));
        if (hex_apply_btn_) hex_apply_btn_->set_label(loc_str("Apply", "Aplicar"));
        on_refresh();
    }

  private:
    void apply_theme(ui::ThemeMode prev, ui::ThemeMode next) {
        if (next == ui::ThemeMode::HighContrast) {
            ui::a11y().set_high_contrast(true);
        } else {
            ui::a11y().set_high_contrast(false);
            ui::set_theme(next);
        }
        if (ctx_ && ctx_->config) {
            ctx_->config->set_string("appearance.theme", ConfigStore::theme_mode_name(next));
            ctx_->config->save();
        }
        if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
        if (ctx_ && ctx_->show_toast) {
            ui::String msg = ui::String::format("%s: %s", loc_str("Theme set to", "Tema aplicado"),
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
                    ctx_->config->save();
                }
                if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
            });
        }
    }

    void apply_accent(gfx::Color next) {
        gfx::Color prev = ui::active_theme().accent;
        ui::set_accent_color(next);
        if (ctx_ && ctx_->config) {
            ctx_->config->set_color("appearance.accent", next);
            ctx_->config->save();
        }
        on_refresh();
        if (ctx_ && ctx_->on_theme_changed) ctx_->on_theme_changed();
        if (ctx_ && ctx_->show_toast) {
            ui::String hex = ConfigStore::format_hex_color(next);
            ui::String msg = ui::String::format("%s %s",
                                                loc_str("Accent color updated to",
                                                        "Color de acento cambiado a"),
                                                hex.c_str());
            ctx_->show_toast(msg.c_str(), false, [this, prev]() {
                ui::set_accent_color(prev);
                if (ctx_ && ctx_->config) {
                    ctx_->config->set_color("appearance.accent", prev);
                    ctx_->config->save();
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
                    loc_str("Invalid hex color (use #RRGGBB)", "Color inválido (usá #RRGGBB)"),
                    true, nullptr);
            }
            return;
        }
        apply_accent(c);
    }

    PageContext *ctx_ = nullptr;
    bool suppress_ = false;
    AppearancePreviewCard *preview_ = nullptr;
    SectionHeader *sec_theme_ = nullptr;
    SettingCard *theme_card_ = nullptr;
    ui::ComboBox *theme_combo_ = nullptr;
    ExpanderCard *accent_exp_ = nullptr;
    AccentSwatchBar *swatches_ = nullptr;
    ui::TextBox *hex_box_ = nullptr;
    ui::Button *hex_apply_btn_ = nullptr;
};

/* ---------------- 4. TimeLangPage ---------------- */

class TimeLangPage : public SettingsPage {
  public:
    PageMeta meta() const override {
        PageMeta m;
        m.id = "time_lang";
        m.icon = "globe";
        m.title_en = "Time & Language";
        m.title_es = "Hora e idioma";
        m.subtitle_en = "System clock and display language";
        m.subtitle_es = "Reloj del sistema e idioma de la interfaz";
        m.order = 80;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        sec_clock_ = new SectionHeader(loc_str("System Clock", "Reloj del sistema"));
        col->add_child(sec_clock_);

        clock_card_ = new SettingCard("info", "", "");
        tz_pill_ = new StatusPill("UTC", PillTone::Accent, true, false);
        clock_card_->set_trailing(tz_pill_);
        col->add_child(clock_card_);

        sec_lang_ = new SectionHeader(loc_str("Language", "Idioma"));
        col->add_child(sec_lang_);

        lang_card_ = new SettingCard("globe", "", "");
        lang_combo_ = new ui::ComboBox();
        lang_combo_->set_fixed_width(176);
        lang_combo_->add_item("English (en)");
        lang_combo_->add_item("Español (es)");
        lang_combo_->on_change = [this](int32_t idx) {
            if (suppress_) return;
            ui::String prev(settings_locale());
            const char *next = (idx == 1) ? "es" : "en";
            set_settings_locale(next);
            if (ctx_ && ctx_->config) {
                ctx_->config->set_string("locale.lang", next);
                ctx_->config->save();
            }
            if (ctx_ && ctx_->on_locale_changed) ctx_->on_locale_changed();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(
                    idx == 1 ? "Idioma cambiado a Español" : "Display language set to English",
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

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!clock_card_) return;
        time_t now = time(nullptr);
        struct tm loc_tm, utc_tm;
        char loc_buf[64] = "00:00";
        char date_buf[64] = "";
        char tz_buf[32] = "UTC";
        char utc_buf[32] = "00:00";
        if (localtime_r(&now, &loc_tm)) {
            strftime(loc_buf, sizeof(loc_buf), "%H:%M:%S", &loc_tm);
            strftime(date_buf, sizeof(date_buf), "%Y-%m-%d", &loc_tm);
            strftime(tz_buf, sizeof(tz_buf), "%Z", &loc_tm);
        }
        if (gmtime_r(&now, &utc_tm)) {
            strftime(utc_buf, sizeof(utc_buf), "%H:%M UTC", &utc_tm);
        }
        ui::String title = ui::String::format("%s  ·  %s", loc_buf, date_buf);
        ui::String sub = ui::String::format("%s: %s", loc_str("Universal time", "Hora universal"),
                                            utc_buf);
        clock_card_->set_title(title.c_str());
        clock_card_->set_subtitle(sub.c_str());
        if (tz_pill_) tz_pill_->set_text(tz_buf[0] ? tz_buf : "UTC");

        suppress_ = true;
        if (lang_combo_) lang_combo_->set_selected_index(is_spanish_locale() ? 1 : 0);
        suppress_ = false;
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "time.clock";
            it.page_id = "time_lang";
            it.icon = "globe";
            it.title_en = "System Clock & Time Zone";
            it.title_es = "Reloj del sistema y zona horaria";
            it.desc_en = "View local time, date, and UTC offset";
            it.desc_es = "Ver hora local, fecha y desfase UTC";
            it.category_en = "Time & Language";
            it.category_es = "Hora e idioma";
            it.keywords = "clock time date utc timezone hora fecha reloj zona";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "locale.lang";
            it.page_id = "time_lang";
            it.icon = "globe";
            it.title_en = "Display Language";
            it.title_es = "Idioma de la interfaz";
            it.desc_en = "Switch BrisaOS UI between English and Spanish";
            it.desc_es = "Cambiar la interfaz de BrisaOS entre Inglés y Español";
            it.category_en = "Time & Language";
            it.category_es = "Hora e idioma";
            it.keywords = "language locale english spanish idioma espanol ingles i18n";
            it.value_provider = []() {
                return ui::String(is_spanish_locale() ? "Español" : "English");
            };
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "time.clock") == 0) return clock_card_;
        if (strcmp(setting_id, "locale.lang") == 0) return lang_card_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "time.clock") == 0 && clock_card_) {
            clock_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "locale.lang") == 0 && lang_card_) {
            lang_card_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_clock_) return;
        sec_clock_->set_title(loc_str("System Clock", "Reloj del sistema"));
        sec_lang_->set_title(loc_str("Language", "Idioma"));
        lang_card_->set_title(loc_str("Display Language", "Idioma de la interfaz"));
        lang_card_->set_subtitle(
            loc_str("Applies immediately across Brisa Settings and catalogs",
                    "Se aplica al instante en Brisa Settings y catálogos"));
        on_refresh();
    }

  private:
    PageContext *ctx_ = nullptr;
    bool suppress_ = false;
    SectionHeader *sec_clock_ = nullptr;
    SettingCard *clock_card_ = nullptr;
    StatusPill *tz_pill_ = nullptr;
    SectionHeader *sec_lang_ = nullptr;
    SettingCard *lang_card_ = nullptr;
    ui::ComboBox *lang_combo_ = nullptr;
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
                ctx_->config->set_string("appearance.theme",
                                         ConfigStore::theme_mode_name(ui::active_theme_mode()));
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
        shortcuts_exp_->set_summary_pill("11", PillTone::Neutral);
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
            {"Win+Arrows", "Snap active window to half / quadrant", "Acoplar ventana activa"},
            {"Ctrl+Alt+F1..F3", "Switch between graphical desktop and TTYs", "Cambiar entre escritorio y TTY"},
        };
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
    registry.register_page(new SystemPage());
    registry.register_page(new PersonalizationPage());
    registry.register_page(new TimeLangPage());
    registry.register_page(new AccessibilityPage());
}

} // namespace settings
