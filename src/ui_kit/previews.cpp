#include "ui_kit/previews.hpp"

#include "font_manager.hpp"
#include "i18n_local.hpp"
#include "icons.hpp"
#include "theme.hpp"
#include "ui_kit/setting_cards.hpp"

#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace settings {

namespace {

void paint_bloom_backdrop(gfx::Canvas &canvas, gfx::Rect r, ui::ThemeMode mode, gfx::Color accent) {
    if (r.empty()) return;
    if (mode == ui::ThemeMode::HighContrast) {
        canvas.fill_rect(r, gfx::Color::rgb(0, 0, 0));
        return;
    }
    gfx::Color top = (mode == ui::ThemeMode::Dark) ? gfx::Color::rgb(13, 24, 42)
                                                   : gfx::Color::rgb(218, 234, 252);
    gfx::Color bot = (mode == ui::ThemeMode::Dark) ? gfx::Color::rgb(24, 41, 68)
                                                   : gfx::Color::rgb(239, 246, 255);
    int32_t strips = 12;
    for (int32_t i = 0; i < strips; i++) {
        int32_t y0 = r.y + (i * r.h) / strips;
        int32_t y1 = r.y + ((i + 1) * r.h) / strips;
        float t = static_cast<float>(i) / static_cast<float>(strips - 1);
        uint8_t rr = static_cast<uint8_t>(static_cast<float>(top.r) + t * (bot.r - top.r));
        uint8_t gg = static_cast<uint8_t>(static_cast<float>(top.g) + t * (bot.g - top.g));
        uint8_t bb = static_cast<uint8_t>(static_cast<float>(top.b) + t * (bot.b - top.b));
        canvas.fill_rect(gfx::Rect{r.x, y0, r.w, ui::max(1, y1 - y0)}, gfx::Color::rgb(rr, gg, bb));
    }

    /* Stylized Fluent Bloom petals tinted by active accent color. */
    gfx::Color glow1 = gfx::Color::rgba(accent.r, accent.g, accent.b,
                                        mode == ui::ThemeMode::Dark ? 95 : 70);
    gfx::Color glow2 = gfx::Color::rgba(accent.r, ui::min(255, accent.g + 45),
                                        ui::min(255, accent.b + 60),
                                        mode == ui::ThemeMode::Dark ? 70 : 52);
    canvas.fill_rounded_rect(
        gfx::Rect{r.x + r.w / 10, r.y + r.h / 6, r.w / 2, r.h * 2 / 3}, r.h / 3, glow1);
    canvas.fill_rounded_rect(
        gfx::Rect{r.x + r.w / 4, r.y + r.h / 4, r.w / 2, r.h / 2}, r.h / 4, glow2);
}

gfx::Rect scaled_fit_rect(int32_t img_w, int32_t img_h, gfx::Rect dst, WallpaperMode mode) {
    if (img_w <= 0 || img_h <= 0 || dst.w <= 0 || dst.h <= 0) return dst;
    if (mode == WallpaperMode::Stretch) return dst;
    if (mode == WallpaperMode::Center) {
        int32_t w = ui::min(img_w, dst.w);
        int32_t h = ui::min(img_h, dst.h);
        return gfx::Rect{dst.x + (dst.w - w) / 2, dst.y + (dst.h - h) / 2, w, h};
    }
    float sx = static_cast<float>(dst.w) / static_cast<float>(img_w);
    float sy = static_cast<float>(dst.h) / static_cast<float>(img_h);
    float s = (mode == WallpaperMode::Fit) ? ui::min(sx, sy) : ui::max(sx, sy);
    int32_t rw = ui::max(1, static_cast<int32_t>(static_cast<float>(img_w) * s + 0.5f));
    int32_t rh = ui::max(1, static_cast<int32_t>(static_cast<float>(img_h) * s + 0.5f));
    return gfx::Rect{dst.x + (dst.w - rw) / 2, dst.y + (dst.h - rh) / 2, rw, rh};
}

} // namespace

/* ---------------- DesktopPreviewCard ---------------- */

DesktopPreviewCard::DesktopPreviewCard() = default;

void DesktopPreviewCard::set_wallpaper(const char *path, WallpaperMode mode,
                                       gfx::Color solid_color) {
    ui::String np = path ? path : "";
    if (wallpaper_path_ != np || mode_ != mode || solid_color_.to_argb() != solid_color.to_argb()) {
        wallpaper_path_ = np;
        mode_ = mode;
        solid_color_ = solid_color;
        cache_dirty_ = true;
        invalidate();
    }
}

void DesktopPreviewCard::set_scale_text(const char *scale_badge) {
    ui::String next = scale_badge ? scale_badge : "";
    if (scale_badge_ != next) {
        scale_badge_ = next;
        invalidate();
    }
}

void DesktopPreviewCard::rebuild_wallpaper_cache(ui::ThemeMode mode) {
    cache_dirty_ = false;
    cached_theme_ = mode;
    cached_wp_.reset();
    if (mode_ == WallpaperMode::Solid || wallpaper_path_.empty()) {
        return;
    }
    cached_wp_.load_file(wallpaper_path_.c_str(), 320, 180);
}

ui::Size DesktopPreviewCard::measure(ui::Size available) {
    measured_size_ = apply_constraints(ui::Size{available.w, 152});
    return measured_size_;
}

void DesktopPreviewCard::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    if (cache_dirty_ || cached_theme_ != th.mode) {
        rebuild_wallpaper_cache(th.mode);
    }

    /* Outer Fluent card frame. */
    ctx.fill_rounded_rect(bounds_, th.radius_card, th.card_bg);
    ctx.stroke_rounded_rect(bounds_, th.radius_card, th.border_width, th.ctrl_border);

    /* Desktop monitor viewport (left 258 px, or scaled down cleanly on compact windows). */
    int32_t vp_w = ui::min(256, ui::max(140, bounds_.w - 24));
    gfx::Rect vp{bounds_.x + 12, bounds_.y + 12, vp_w, ui::max(40, bounds_.h - 24)};
    if (ctx.push_clip(vp)) {
        gfx::Rect phys_vp = ctx.to_phys_rect(vp);
        if (mode_ == WallpaperMode::Solid && th.mode != ui::ThemeMode::HighContrast) {
            ctx.fill_rounded_rect(vp, 6, solid_color_);
        } else if (cached_wp_.valid() && th.mode != ui::ThemeMode::HighContrast) {
            ctx.fill_rounded_rect(vp, 6, gfx::Color::rgb(16, 22, 32));
            gfx::Rect fit_r = scaled_fit_rect(cached_wp_.width(), cached_wp_.height(), phys_vp, mode_);
            gfx::blit_image_scaled(ctx.canvas(), fit_r, cached_wp_);
        } else {
            paint_bloom_backdrop(ctx.canvas(), phys_vp, th.mode, th.accent);
        }

        /* Miniature floating BrisaOS window. */
        int32_t mw = ui::max(100, vp.w - 44);
        int32_t mh = ui::max(54, vp.h - 38);
        gfx::Rect mwin{vp.x + (vp.w - mw) / 2, vp.y + 10, mw, mh};
        ctx.fill_rounded_rect(mwin, 6, th.card_bg);
        ctx.stroke_rounded_rect(mwin, 6, 1, th.ctrl_border);

        /* Miniature window titlebar + sidebar strip + accent pill. */
        ctx.fill_rect(gfx::Rect{mwin.x + 1, mwin.y + 1, mwin.w - 2, 16}, th.window_bg);
        ctx.fill_rect(gfx::Rect{mwin.x + 1, mwin.y + 17, 42, mwin.h - 18}, th.layer_bg);
        ctx.fill_rounded_rect(gfx::Rect{mwin.x + 7, mwin.y + 24, 28, 6}, 3, th.accent);
        ctx.fill_rounded_rect(gfx::Rect{mwin.x + 7, mwin.y + 34, 24, 5}, 2, th.divider);
        ctx.fill_rounded_rect(gfx::Rect{mwin.x + 52, mwin.y + 26, ui::max(24, mwin.w - 64), 16},
                              4, th.ctrl_fill);
        ctx.fill_rounded_rect(gfx::Rect{mwin.x + mwin.w - 44, mwin.y + 48, 34, 12}, 4, th.accent);

        /* Miniature Windows 11-style frosted taskbar at bottom of preview. */
        gfx::Rect tb{vp.x, vp.y + vp.h - 22, vp.w, 22};
        gfx::Color tb_bg = (th.mode == ui::ThemeMode::HighContrast)
                               ? gfx::Color::rgb(0, 0, 0)
                               : (th.mode == ui::ThemeMode::Dark
                                      ? gfx::Color::rgba(24, 26, 32, 215)
                                      : gfx::Color::rgba(245, 247, 250, 215));
        ctx.fill_rect(tb, tb_bg);
        ctx.fill_rect(gfx::Rect{tb.x, tb.y, tb.w, 1}, th.divider);
        int32_t dock_x = tb.x + tb.w / 2 - 22;
        ctx.fill_rounded_rect(gfx::Rect{dock_x, tb.y + 5, 11, 11}, 3, th.accent);
        ctx.fill_rounded_rect(gfx::Rect{dock_x + 16, tb.y + 5, 11, 11}, 3, th.text_secondary);
        ctx.fill_rounded_rect(gfx::Rect{dock_x + 32, tb.y + 5, 11, 11}, 3, th.ctrl_border);
        ctx.pop_clip();
    }
    ctx.stroke_rounded_rect(vp, 6, th.border_width, th.ctrl_border);

    /* Right metadata panel when width permits. */
    int32_t tx = vp.x + vp.w + 18;
    int32_t rw = bounds_.x + bounds_.w - tx - 14;
    if (rw >= 110 && ctx.push_clip(gfx::Rect{tx, bounds_.y + 10, rw, bounds_.h - 20})) {
        const gfx::Font *ft = ui::fonts().get(ui::FontRole::SemiBold, 15u, ctx.scale_120());
        const gfx::Font *fs = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());
        if (ft && ft->valid()) {
            ctx.draw_text(*ft, tx, bounds_.y + 20,
                          loc_str("Desktop & Theme Preview", "Vista previa del escritorio"),
                          th.text_primary);
        }
        const char *m_str = (th.mode == ui::ThemeMode::Dark)
                                ? loc_str("Dark Mode", "Modo oscuro")
                                : (th.mode == ui::ThemeMode::HighContrast
                                       ? loc_str("High Contrast", "Alto contraste")
                                       : loc_str("Light Mode", "Modo claro"));
        ui::String acc_hex = ConfigStore::format_hex_color(th.accent);
        ui::String line1 = ui::String::format("%s · %s", m_str, acc_hex.c_str());
        ui::String line2 = ui::String::format(
            "%s: %s", loc_str("Wallpaper", "Fondo"),
            wallpaper_path_.empty() ? loc_str("Brisa Bloom", "Brisa Bloom") : wallpaper_mode_label(mode_));
        if (fs && fs->valid()) {
            ctx.draw_text(*fs, tx, bounds_.y + 46, line1.c_str(), th.text_secondary);
            ctx.draw_text(*fs, tx, bounds_.y + 66, line2.c_str(), th.text_secondary);
            if (!scale_badge_.empty()) {
                ctx.draw_text(*fs, tx, bounds_.y + 86, scale_badge_.c_str(), th.accent);
            }
        }
        ctx.pop_clip();
    }
}

/* ---------------- AccentSwatchGrid ---------------- */

AccentSwatchGrid::AccentSwatchGrid() : accent_(ui::DEFAULT_ACCENT_LIGHT) {
    set_focusable(true);
    set_accessible_name("Accent colors");
}

void AccentSwatchGrid::set_accent(gfx::Color accent) {
    accent_ = accent;
    size_t n = 0;
    const AccentPresetInfo *p = accent_presets(&n);
    for (size_t i = 0; i < n; i++) {
        if (p[i].color.r == accent.r && p[i].color.g == accent.g && p[i].color.b == accent.b) {
            focused_idx_ = static_cast<int32_t>(i);
            break;
        }
    }
    invalidate();
}

void AccentSwatchGrid::refresh_labels() {
    invalidate();
}

gfx::Rect AccentSwatchGrid::swatch_rect(size_t index) const {
    const int32_t sz = 36;
    const int32_t gap = 10;
    int32_t per_row = ui::max(1, (bounds_.w + gap) / (sz + gap));
    int32_t row = static_cast<int32_t>(index) / per_row;
    int32_t col = static_cast<int32_t>(index) % per_row;
    return gfx::Rect{bounds_.x + col * (sz + gap), bounds_.y + row * (sz + gap), sz, sz};
}

int32_t AccentSwatchGrid::swatch_at(int32_t x, int32_t y) const {
    size_t n = 0;
    accent_presets(&n);
    for (size_t i = 0; i < n; i++) {
        gfx::Rect r = swatch_rect(i);
        if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void AccentSwatchGrid::set_hovered_idx(int32_t idx) {
    if (hovered_idx_ != idx) {
        hovered_idx_ = idx;
        invalidate();
    }
}

ui::Size AccentSwatchGrid::measure(ui::Size available) {
    size_t n = 0;
    accent_presets(&n);
    const int32_t sz = 36;
    const int32_t gap = 10;
    int32_t w = available.w > 0 ? available.w : 400;
    int32_t per_row = ui::max(1, (w + gap) / (sz + gap));
    int32_t rows = (static_cast<int32_t>(n) + per_row - 1) / per_row;
    int32_t h = rows * sz + ui::max(0, rows - 1) * gap + 30; /* +30 px for WCAG readout bar */
    measured_size_ = apply_constraints(ui::Size{w, h});
    return measured_size_;
}

void AccentSwatchGrid::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    size_t n = 0;
    const AccentPresetInfo *p = accent_presets(&n);

    int32_t max_bottom = bounds_.y;
    for (size_t i = 0; i < n; i++) {
        gfx::Rect r = swatch_rect(i);
        if (r.y + r.h > max_bottom) max_bottom = r.y + r.h;
        bool sel = (p[i].color.r == accent_.r && p[i].color.g == accent_.g &&
                    p[i].color.b == accent_.b);
        bool hov = (hovered_idx_ == static_cast<int32_t>(i));

        if (sel || (focus_visible_ && focused_idx_ == static_cast<int32_t>(i))) {
            gfx::Rect outer{r.x - 2, r.y - 2, r.w + 4, r.h + 4};
            ctx.stroke_rounded_rect(outer, 10, 2, sel ? th.accent : th.focus_outer);
        }
        if (hov && !sel) {
            gfx::Rect hring{r.x - 1, r.y - 1, r.w + 2, r.h + 2};
            ctx.stroke_rounded_rect(hring, 9, 1, th.text_secondary);
        }
        gfx::Rect inner{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        ctx.fill_rounded_rect(inner, 7, p[i].color);
        if (sel) {
            ui::ThemeTokens tok = ui::make_theme(th.mode, p[i].color);
            ui::icons().draw(ctx, "check", r.x + (r.w - 16) / 2, r.y + (r.h - 16) / 2, 16,
                             tok.text_on_accent);
        }
    }

    /* Live WCAG 2.1 contrast telemetry row. */
    ContrastReport rep = evaluate_accent_contrast(accent_, th.mode);
    const gfx::Font *fc = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());
    if (fc && fc->valid()) {
        ui::String info = ui::String::format(
            "WCAG 2.1 · %s %.1f:1 · %s %.1f:1 · %s",
            loc_str("Surface", "Superficie"), static_cast<double>(rep.surface_ratio),
            loc_str("Text", "Texto"), static_cast<double>(rep.on_accent_ratio),
            rep.aaa ? "AAA" : (rep.aa ? "AA" : loc_str("Low contrast", "Bajo contraste")));
        gfx::Color col = rep.aa ? th.success : th.warning;
        ctx.draw_text(*fc, bounds_.x, max_bottom + 10, info.c_str(), col);
    }
}

bool AccentSwatchGrid::on_pointer(const ui::PointerEvent &ev) {
    if (ev.kind == ui::PointerEventKind::Motion || ev.kind == ui::PointerEventKind::Enter) {
        set_hovered_idx(swatch_at(ev.x, ev.y));
        return true;
    }
    if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left) {
        int32_t idx = swatch_at(ev.x, ev.y);
        if (idx >= 0) {
            size_t n = 0;
            const AccentPresetInfo *p = accent_presets(&n);
            if (static_cast<size_t>(idx) < n) {
                focused_idx_ = idx;
                accent_ = p[idx].color;
                invalidate();
                if (on_select) on_select(accent_);
            }
            return true;
        }
    }
    return false;
}

bool AccentSwatchGrid::on_key(const ui::KeyEvent &ev) {
    if (ev.kind != ui::KeyEventKind::Down) return false;
    size_t n = 0;
    const AccentPresetInfo *p = accent_presets(&n);
    if (n == 0) return false;

    if (ev.keycode == KEY_RIGHT || ev.keycode == KEY_DOWN) {
        focused_idx_ = (focused_idx_ + 1) % static_cast<int32_t>(n);
        invalidate();
        return true;
    }
    if (ev.keycode == KEY_LEFT || ev.keycode == KEY_UP) {
        focused_idx_ = (focused_idx_ + static_cast<int32_t>(n) - 1) % static_cast<int32_t>(n);
        invalidate();
        return true;
    }
    if (ev.keycode == KEY_ENTER || ev.keycode == KEY_SPACE) {
        if (focused_idx_ >= 0 && static_cast<size_t>(focused_idx_) < n) {
            accent_ = p[focused_idx_].color;
            invalidate();
            if (on_select) on_select(accent_);
            return true;
        }
    }
    return false;
}

void AccentSwatchGrid::on_hover_changed(bool hovered) {
    if (!hovered) {
        set_hovered_idx(-1);
    }
}

/* ---------------- WallpaperGallery ---------------- */

WallpaperGallery::WallpaperGallery() {
    set_focusable(true);
    set_accessible_name("Wallpapers");
}

void WallpaperGallery::set_entries(const ui::Vec<WallpaperEntry> &entries) {
    items_.clear();
    selected_idx_ = 0;
    for (size_t i = 0; i < entries.size(); i++) {
        ItemSlot s;
        s.entry = entries[i];
        if (!selected_path_.empty() && s.entry.path == selected_path_) {
            selected_idx_ = static_cast<int32_t>(i);
        }
        items_.push_back(ui::move(s));
    }
    invalidate_layout();
    invalidate();
}

void WallpaperGallery::set_selected_path(const char *path) {
    selected_path_ = path ? path : "";
    selected_idx_ = 0;
    for (size_t i = 0; i < items_.size(); i++) {
        if (items_[i].entry.path == selected_path_) {
            selected_idx_ = static_cast<int32_t>(i);
            break;
        }
    }
    invalidate();
}

int32_t WallpaperGallery::cols_for_width(int32_t w) const {
    const int32_t tile_w = 154;
    const int32_t gap = 10;
    return ui::max(1, (w + gap) / (tile_w + gap));
}

gfx::Rect WallpaperGallery::tile_rect(size_t index, int32_t cols) const {
    const int32_t tile_w = 154;
    const int32_t tile_h = 108;
    const int32_t gap = 10;
    int32_t row = static_cast<int32_t>(index) / cols;
    int32_t col = static_cast<int32_t>(index) % cols;
    return gfx::Rect{bounds_.x + col * (tile_w + gap), bounds_.y + row * (tile_h + gap), tile_w,
                     tile_h};
}

int32_t WallpaperGallery::hit_tile(int32_t x, int32_t y) const {
    int32_t cols = cols_for_width(bounds_.w);
    for (size_t i = 0; i < items_.size(); i++) {
        gfx::Rect r = tile_rect(i, cols);
        if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void WallpaperGallery::ensure_thumb(size_t index, ui::ThemeMode mode) {
    if (index >= items_.size()) return;
    ItemSlot &slot = items_[index];
    if (slot.thumb_attempted && (slot.entry.is_builtin ? last_thumb_theme_ == mode : true)) {
        return;
    }
    slot.thumb_attempted = true;
    slot.thumb.reset();
    if (!slot.entry.is_builtin && !slot.entry.path.empty()) {
        slot.thumb.load_file(slot.entry.path.c_str(), 150, 82);
    }
}

ui::Size WallpaperGallery::measure(ui::Size available) {
    int32_t w = available.w > 0 ? available.w : 480;
    int32_t cols = cols_for_width(w);
    int32_t rows = items_.empty() ? 1 : (static_cast<int32_t>(items_.size()) + cols - 1) / cols;
    int32_t h = rows * 108 + ui::max(0, rows - 1) * 10;
    measured_size_ = apply_constraints(ui::Size{w, h});
    return measured_size_;
}

void WallpaperGallery::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    int32_t cols = cols_for_width(bounds_.w);
    const gfx::Font *fc = ui::fonts().get(ui::FontRole::Regular, 11u, ctx.scale_120());

    for (size_t i = 0; i < items_.size(); i++) {
        ensure_thumb(i, th.mode);
        gfx::Rect r = tile_rect(i, cols);
        bool sel = (selected_idx_ == static_cast<int32_t>(i));
        bool hov = (hovered_idx_ == static_cast<int32_t>(i));

        ctx.fill_rounded_rect(r, 8, hov ? th.ctrl_hover : th.ctrl_fill);
        ctx.stroke_rounded_rect(r, 8, sel ? 2 : 1, sel ? th.accent : th.ctrl_border);

        gfx::Rect img_r{r.x + 4, r.y + 4, r.w - 8, 78};
        if (ctx.push_clip(img_r)) {
            gfx::Rect pimg = ctx.to_phys_rect(img_r);
            if (items_[i].thumb.valid()) {
                gfx::blit_image_scaled(ctx.canvas(), pimg, items_[i].thumb);
            } else {
                paint_bloom_backdrop(ctx.canvas(), pimg, th.mode, th.accent);
            }
            ctx.pop_clip();
        }
        ctx.stroke_rounded_rect(img_r, 5, 1, th.divider);

        if (sel) {
            gfx::Rect badge{img_r.x + img_r.w - 22, img_r.y + 5, 18, 18};
            ctx.fill_rounded_rect(badge, 9, th.accent);
            ui::icons().draw(ctx, "check", badge.x + 3, badge.y + 3, 12, th.text_on_accent);
        }

        if (fc && fc->valid() && ctx.push_clip(gfx::Rect{r.x + 6, r.y + 84, r.w - 12, 20})) {
            ctx.draw_text(*fc, r.x + 6, r.y + 86, items_[i].entry.name.c_str(), th.text_primary);
            ctx.pop_clip();
        }
    }
    last_thumb_theme_ = th.mode;
}

bool WallpaperGallery::on_pointer(const ui::PointerEvent &ev) {
    if (ev.kind == ui::PointerEventKind::Motion || ev.kind == ui::PointerEventKind::Enter) {
        int32_t h = hit_tile(ev.x, ev.y);
        if (hovered_idx_ != h) {
            hovered_idx_ = h;
            invalidate();
        }
        return true;
    }
    if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left) {
        int32_t idx = hit_tile(ev.x, ev.y);
        if (idx >= 0 && static_cast<size_t>(idx) < items_.size()) {
            selected_idx_ = idx;
            selected_path_ = items_[static_cast<size_t>(idx)].entry.path;
            invalidate();
            if (on_select) on_select(items_[static_cast<size_t>(idx)].entry);
            return true;
        }
    }
    return false;
}

bool WallpaperGallery::on_key(const ui::KeyEvent &ev) {
    if (ev.kind != ui::KeyEventKind::Down || items_.empty()) return false;
    int32_t n = static_cast<int32_t>(items_.size());
    if (ev.keycode == KEY_RIGHT || ev.keycode == KEY_DOWN) {
        selected_idx_ = (selected_idx_ + 1) % n;
    } else if (ev.keycode == KEY_LEFT || ev.keycode == KEY_UP) {
        selected_idx_ = (selected_idx_ + n - 1) % n;
    } else if (ev.keycode == KEY_ENTER || ev.keycode == KEY_SPACE) {
        if (on_select) on_select(items_[static_cast<size_t>(selected_idx_)].entry);
        return true;
    } else {
        return false;
    }
    selected_path_ = items_[static_cast<size_t>(selected_idx_)].entry.path;
    invalidate();
    if (on_select) on_select(items_[static_cast<size_t>(selected_idx_)].entry);
    return true;
}

void WallpaperGallery::on_hover_changed(bool hovered) {
    if (!hovered && hovered_idx_ != -1) {
        hovered_idx_ = -1;
        invalidate();
    }
}

/* ---------------- MonitorMapWidget ---------------- */

MonitorMapWidget::MonitorMapWidget() {
    set_focusable(true);
    set_accessible_name("Connected displays");
}

void MonitorMapWidget::set_monitors(const ui::Vec<MonitorInfo> &monitors) {
    monitors_ = monitors;
    if (monitors_.empty()) {
        selected_idx_ = -1;
    } else if (selected_idx_ < 0 || static_cast<size_t>(selected_idx_) >= monitors_.size()) {
        selected_idx_ = 0;
    }
    invalidate();
}

void MonitorMapWidget::set_selected_index(int32_t index) {
    if (index >= 0 && static_cast<size_t>(index) < monitors_.size() && selected_idx_ != index) {
        selected_idx_ = index;
        invalidate();
    }
}

gfx::Rect MonitorMapWidget::monitor_rect(size_t index) const {
    if (index >= monitors_.size() || bounds_.w <= 40 || bounds_.h <= 40) {
        return gfx::Rect{0, 0, 0, 0};
    }
    int32_t min_x = monitors_[0].logical_x, min_y = monitors_[0].logical_y;
    int32_t max_x = min_x + ui::max(640, monitors_[0].logical_w);
    int32_t max_y = min_y + ui::max(360, monitors_[0].logical_h);
    for (size_t i = 1; i < monitors_.size(); i++) {
        int32_t mw = ui::max(640, monitors_[i].logical_w);
        int32_t mh = ui::max(360, monitors_[i].logical_h);
        if (monitors_[i].logical_x < min_x) min_x = monitors_[i].logical_x;
        if (monitors_[i].logical_y < min_y) min_y = monitors_[i].logical_y;
        if (monitors_[i].logical_x + mw > max_x) max_x = monitors_[i].logical_x + mw;
        if (monitors_[i].logical_y + mh > max_y) max_y = monitors_[i].logical_y + mh;
    }

    int32_t span_w = ui::max(1, max_x - min_x);
    int32_t span_h = ui::max(1, max_y - min_y);
    int32_t pad_x = 24;
    int32_t pad_y = 20;
    int32_t avail_w = ui::max(80, bounds_.w - pad_x * 2);
    int32_t avail_h = ui::max(60, bounds_.h - pad_y * 2);

    float sx = static_cast<float>(avail_w) / static_cast<float>(span_w);
    float sy = static_cast<float>(avail_h) / static_cast<float>(span_h);
    float s = ui::min(sx, sy);

    int32_t total_px_w = static_cast<int32_t>(static_cast<float>(span_w) * s + 0.5f);
    int32_t total_px_h = static_cast<int32_t>(static_cast<float>(span_h) * s + 0.5f);
    int32_t off_x = bounds_.x + (bounds_.w - total_px_w) / 2;
    int32_t off_y = bounds_.y + (bounds_.h - total_px_h) / 2;

    const MonitorInfo &m = monitors_[index];
    int32_t mw = ui::max(640, m.logical_w);
    int32_t mh = ui::max(360, m.logical_h);
    int32_t rx = off_x + static_cast<int32_t>(static_cast<float>(m.logical_x - min_x) * s + 0.5f);
    int32_t ry = off_y + static_cast<int32_t>(static_cast<float>(m.logical_y - min_y) * s + 0.5f);
    int32_t rw = ui::max(96, static_cast<int32_t>(static_cast<float>(mw) * s + 0.5f) - 4);
    int32_t rh = ui::max(68, static_cast<int32_t>(static_cast<float>(mh) * s + 0.5f) - 4);
    return gfx::Rect{rx + 2, ry + 2, rw, rh};
}

int32_t MonitorMapWidget::hit_monitor(int32_t x, int32_t y) const {
    for (size_t i = 0; i < monitors_.size(); i++) {
        gfx::Rect r = monitor_rect(i);
        if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

ui::Size MonitorMapWidget::measure(ui::Size available) {
    measured_size_ = apply_constraints(ui::Size{available.w, 176});
    return measured_size_;
}

void MonitorMapWidget::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    ctx.fill_rounded_rect(bounds_, th.radius_card, th.window_bg);
    ctx.stroke_rounded_rect(bounds_, th.radius_card, th.border_width, th.ctrl_border);

    const gfx::Font *ft = ui::fonts().get(ui::FontRole::SemiBold, 14u, ctx.scale_120());
    const gfx::Font *fc = ui::fonts().get(ui::FontRole::Regular, 11u, ctx.scale_120());
    if (monitors_.empty()) {
        if (fc && fc->valid()) {
            ctx.draw_text(*fc, bounds_.x + 20, bounds_.y + bounds_.h / 2 - 8,
                          loc_str("No active Wayland outputs detected",
                                  "No se detectaron salidas Wayland activas"),
                          th.text_secondary);
        }
        return;
    }

    for (size_t i = 0; i < monitors_.size(); i++) {
        gfx::Rect r = monitor_rect(i);
        bool sel = (selected_idx_ == static_cast<int32_t>(i));
        bool hov = (hovered_idx_ == static_cast<int32_t>(i));

        gfx::Color bg = sel ? th.accent_subtle : (hov ? th.ctrl_hover : th.card_bg);
        ctx.fill_rounded_rect(r, 8, bg);
        ctx.stroke_rounded_rect(r, 8, sel ? 2 : 1, sel ? th.accent : th.ctrl_border);

        gfx::Rect badge{r.x + 10, r.y + 10, 24, 24};
        ctx.fill_rounded_rect(badge, 12, sel ? th.accent : th.ctrl_border);
        ui::String num = ui::String::format("%zu", i + 1);
        if (ft && ft->valid()) {
            ctx.draw_text(*ft, badge.x + 8, badge.y + 3, num.c_str(),
                          sel ? th.text_on_accent : th.text_primary);
        }

        const MonitorInfo &m = monitors_[i];
        if (ft && ft->valid()) {
            if (ctx.push_clip(gfx::Rect{r.x + 40, r.y + 8, ui::max(0, r.w - 48), 28})) {
                ctx.draw_text(*ft, r.x + 42, r.y + 12, m.name.c_str(), th.text_primary);
                ctx.pop_clip();
            }
        }
        if (fc && fc->valid()) {
            if (ctx.push_clip(gfx::Rect{r.x + 8, r.y + 38, ui::max(0, r.w - 16),
                                        ui::max(0, r.h - 44)})) {
                int32_t hz = (m.refresh_mhz + 500) / 1000;
                ui::String res = ui::String::format("%dx%d · %d Hz", m.mode_w > 0 ? m.mode_w : m.logical_w,
                                                    m.mode_h > 0 ? m.mode_h : m.logical_h, hz);
                ctx.draw_text(*fc, r.x + 12, r.y + 42, res.c_str(), th.text_secondary);
                ui::String info = ui::String::format(
                    "%s%dx", m.primary ? loc_str("Primary · ", "Principal · ") : "", m.scale);
                ctx.draw_text(*fc, r.x + 12, r.y + 58, info.c_str(),
                              sel ? th.accent : th.text_secondary);
                ctx.pop_clip();
            }
        }
    }
}

bool MonitorMapWidget::on_pointer(const ui::PointerEvent &ev) {
    if (ev.kind == ui::PointerEventKind::Motion || ev.kind == ui::PointerEventKind::Enter) {
        int32_t h = hit_monitor(ev.x, ev.y);
        if (hovered_idx_ != h) {
            hovered_idx_ = h;
            invalidate();
        }
        return true;
    }
    if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left) {
        int32_t idx = hit_monitor(ev.x, ev.y);
        if (idx >= 0) {
            selected_idx_ = idx;
            invalidate();
            if (on_select) on_select(idx);
            return true;
        }
    }
    return false;
}

bool MonitorMapWidget::on_key(const ui::KeyEvent &ev) {
    if (ev.kind != ui::KeyEventKind::Down || monitors_.empty()) return false;
    int32_t n = static_cast<int32_t>(monitors_.size());
    if (ev.keycode == KEY_RIGHT || ev.keycode == KEY_DOWN) {
        selected_idx_ = (selected_idx_ + 1) % n;
    } else if (ev.keycode == KEY_LEFT || ev.keycode == KEY_UP) {
        selected_idx_ = (selected_idx_ + n - 1) % n;
    } else {
        return false;
    }
    invalidate();
    if (on_select) on_select(selected_idx_);
    return true;
}

void MonitorMapWidget::on_hover_changed(bool hovered) {
    if (!hovered && hovered_idx_ != -1) {
        hovered_idx_ = -1;
        invalidate();
    }
}

} // namespace settings
