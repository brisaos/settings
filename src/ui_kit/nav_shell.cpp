#include "ui_kit/nav_shell.hpp"

#include "font_manager.hpp"
#include "i18n_local.hpp"
#include "icons.hpp"
#include "theme.hpp"

#include <linux/input-event-codes.h>
#include <string.h>

namespace settings {

namespace {

bool pt_in_r(gfx::Rect r, int32_t x, int32_t y) {
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

gfx::Color dot_color(NavDot d, const ui::ThemeTokens &th) {
    switch (d) {
    case NavDot::Accent:
        return th.accent;
    case NavDot::Success:
        return th.success;
    case NavDot::Warning:
        return th.warning;
    case NavDot::Danger:
        return th.danger;
    case NavDot::None:
    default:
        return gfx::Color::rgba(0, 0, 0, 0);
    }
}

void draw_chevron_left(ui::PaintContext &ctx, int32_t cx, int32_t cy, gfx::Color c) {
    ctx.draw_line_thick(cx + 2, cy - 5, cx - 3, cy, 2, c);
    ctx.draw_line_thick(cx - 3, cy, cx + 2, cy + 5, 2, c);
}

void draw_chevron_right_small(ui::PaintContext &ctx, int32_t cx, int32_t cy, gfx::Color c) {
    ctx.draw_line_thick(cx - 2, cy - 5, cx + 3, cy, 2, c);
    ctx.draw_line_thick(cx + 3, cy, cx - 2, cy + 5, 2, c);
}

} // namespace

/* ---------------- NavSidebar ---------------- */

NavSidebar::NavSidebar()
    : compact_(false),
      sandboxed_(false),
      collapse_rect_{0, 0, 0, 0},
      search_rect_{0, 0, 0, 0},
      list_rect_{0, 0, 0, 0},
      sandbox_rect_{0, 0, 0, 0},
      hovered_idx_(-1),
      hovered_collapse_(false),
      hovered_search_(false),
      scroll_y_(0),
      content_h_(0) {
    focusable_ = true;
    set_fixed_width(FULL_WIDTH);
    set_accessible_name("Navigation");
}

void NavSidebar::set_items(const ui::Vec<NavItem> &items) {
    items_ = items;
    if (hovered_idx_ >= static_cast<int32_t>(items_.size())) {
        hovered_idx_ = -1;
    }
    layout_rects();
    invalidate();
}

void NavSidebar::set_active_id(const char *id) {
    ui::String next(id ? id : "");
    if (active_id_ != next) {
        active_id_ = ui::move(next);
        ensure_active_visible();
        invalidate();
    }
}

void NavSidebar::set_compact(bool compact) {
    if (compact_ == compact) {
        return;
    }
    compact_ = compact;
    set_fixed_width(compact_ ? COMPACT_WIDTH : FULL_WIDTH);
    layout_rects();
    invalidate_layout();
    invalidate();
}

void NavSidebar::set_sandboxed(bool sandboxed) {
    if (sandboxed_ != sandboxed) {
        sandboxed_ = sandboxed;
        layout_rects();
        invalidate();
    }
}

void NavSidebar::refresh_locale() {
    set_accessible_name(tr("settings.nav.settings_navigation"));
    invalidate();
}

int32_t NavSidebar::active_index() const {
    for (size_t i = 0; i < items_.size(); i++) {
        if (items_[i].id == active_id_) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

int32_t NavSidebar::item_at_point(int32_t x, int32_t y) const {
    if (!pt_in_r(list_rect_, x, y)) {
        return -1;
    }
    for (size_t i = 0; i < item_rects_.size(); i++) {
        if (pt_in_r(item_rects_[i], x, y)) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void NavSidebar::clamp_scroll() {
    int32_t max_s = ui::max(0, content_h_ - list_rect_.h);
    scroll_y_ = ui::clamp(scroll_y_, 0, max_s);
}

void NavSidebar::ensure_active_visible() {
    int32_t idx = active_index();
    if (idx < 0 || list_rect_.h <= 0) {
        return;
    }
    const int32_t row_step = 38 + 3;
    int32_t top = idx * row_step;
    int32_t bot = top + 38;
    int32_t prev = scroll_y_;
    if (top < scroll_y_) {
        scroll_y_ = top;
    } else if (bot > scroll_y_ + list_rect_.h) {
        scroll_y_ = bot - list_rect_.h;
    }
    clamp_scroll();
    if (scroll_y_ != prev) {
        layout_rects();
    }
}

void NavSidebar::layout_rects() {
    int32_t pad = compact_ ? 8 : 12;
    int32_t inner_w = ui::max(0, bounds_.w - pad * 2);

    if (compact_) {
        collapse_rect_ = gfx::Rect{bounds_.x + (bounds_.w - 36) / 2, bounds_.y + 10, 36, 32};
        search_rect_ = gfx::Rect{bounds_.x + (bounds_.w - 36) / 2, bounds_.y + 48, 36, 34};
    } else {
        collapse_rect_ = gfx::Rect{bounds_.x + bounds_.w - 40, bounds_.y + 12, 28, 28};
        search_rect_ = gfx::Rect{bounds_.x + pad, bounds_.y + 52, inner_w, 34};
    }

    int32_t bottom_reserve = sandboxed_ ? 38 : 10;
    int32_t list_top = search_rect_.y + search_rect_.h + 12;
    list_rect_ = gfx::Rect{bounds_.x, list_top, bounds_.w,
                           ui::max(0, bounds_.y + bounds_.h - bottom_reserve - list_top)};

    if (sandboxed_) {
        sandbox_rect_ = gfx::Rect{bounds_.x + pad, bounds_.y + bounds_.h - 32, inner_w, 24};
    } else {
        sandbox_rect_ = gfx::Rect{0, 0, 0, 0};
    }

    item_rects_.clear();
    int32_t row_h = 38;
    int32_t gap = 3;
    int32_t y = list_rect_.y - scroll_y_;
    int32_t total = 0;
    for (size_t i = 0; i < items_.size(); i++) {
        gfx::Rect rr = compact_
                           ? gfx::Rect{bounds_.x + (bounds_.w - 40) / 2, y, 40, row_h}
                           : gfx::Rect{bounds_.x + 10, y, ui::max(0, bounds_.w - 20), row_h};
        item_rects_.push_back(rr);
        y += row_h + gap;
        total += row_h + gap;
    }
    content_h_ = total;
    clamp_scroll();
}

ui::Size NavSidebar::measure(ui::Size available) {
    int32_t w = compact_ ? COMPACT_WIDTH : FULL_WIDTH;
    measured_size_ = apply_constraints(ui::Size{w, ui::max(240, available.h)});
    return measured_size_;
}

void NavSidebar::arrange(gfx::Rect bounds) {
    Widget::arrange(bounds);
    layout_rects();
}

void NavSidebar::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();

    /* Subtle right divider separating navigation rail from content layer. */
    ctx.fill_rect(gfx::Rect{bounds_.x + bounds_.w - 1, bounds_.y, 1, bounds_.h}, th.divider);

    /* Top app identity bar. */
    if (!compact_) {
        gfx::Rect badge{bounds_.x + 12, bounds_.y + 12, 28, 28};
        ctx.fill_rounded_rect(badge, 7, th.accent_subtle);
        ui::icons().draw(ctx, "settings", badge.x + 6, badge.y + 6, 16, th.accent);

        const gfx::Font *ft = ui::fonts().get(ui::FontRole::SemiBold, 14u, ctx.scale_120());
        if (ft && ft->valid()) {
            const char *title = tr("settings.common.settings");
            int32_t lh = ui::phys_to_logical(ft->line_height(), ctx.scale_120());
            int32_t tx = badge.x + badge.w + 9;
            int32_t max_w = ui::max(0, collapse_rect_.x - tx - 4);
            if (ctx.push_clip(gfx::Rect{tx, bounds_.y + 8, max_w, 36})) {
                ctx.draw_text(*ft, tx, badge.y + (badge.h - lh) / 2, title, th.text_primary);
                ctx.pop_clip();
            }
        }
    }

    /* Collapse / expand rail button. */
    if (hovered_collapse_) {
        ctx.fill_rounded_rect(collapse_rect_, th.radius_control, th.ctrl_hover);
    }
    ui::icons().draw(ctx, "menu", collapse_rect_.x + (collapse_rect_.w - 16) / 2,
                     collapse_rect_.y + (collapse_rect_.h - 16) / 2, 16, th.text_secondary);

    /* Search trigger button (opens Ctrl+K SearchPalette). */
    ctx.fill_rounded_rect(search_rect_, th.radius_control,
                          hovered_search_ ? th.ctrl_hover : th.ctrl_input_bg);
    ctx.stroke_rounded_rect(search_rect_, th.radius_control, th.border_width, th.ctrl_border);
    if (compact_) {
        ui::icons().draw(ctx, "search", search_rect_.x + (search_rect_.w - 16) / 2,
                         search_rect_.y + (search_rect_.h - 16) / 2, 16, th.text_secondary);
    } else {
        ui::icons().draw(ctx, "search", search_rect_.x + 10, search_rect_.y + 9, 15,
                         th.text_secondary);
        const gfx::Font *fs = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());
        const gfx::Font *fm = ui::fonts().get(ui::FontRole::Mono, 10u, ctx.scale_120());
        const char *hint = tr("settings.nav.search");
        if (fs && fs->valid()) {
            int32_t lh = ui::phys_to_logical(fs->line_height(), ctx.scale_120());
            ctx.draw_text(*fs, search_rect_.x + 31, search_rect_.y + (search_rect_.h - lh) / 2,
                          hint, th.text_secondary);
        }
        /* Crisp Ctrl+K keycap badge on right of search box. */
        gfx::Rect cap{search_rect_.x + search_rect_.w - 48, search_rect_.y + 7, 42, 20};
        ctx.fill_rounded_rect(cap, 4, th.ctrl_hover);
        ctx.stroke_rounded_rect(cap, 4, 1, th.divider);
        if (fm && fm->valid()) {
            gfx::TextMetrics km = ui::fonts().measure(ui::FontRole::Mono, 10u, "Ctrl+K", 6);
            int32_t lh = ui::phys_to_logical(fm->line_height(), ctx.scale_120());
            ctx.draw_text(*fm, cap.x + (cap.w - km.width) / 2, cap.y + (cap.h - lh) / 2, "Ctrl+K",
                          th.text_secondary);
        }
    }

    /* Scrollable category list. */
    const gfx::Font *fb = ui::fonts().get(ui::FontRole::Regular, 13u, ctx.scale_120());
    const gfx::Font *fb_bold = ui::fonts().get(ui::FontRole::SemiBold, 13u, ctx.scale_120());
    int32_t lh_b = fb ? ui::phys_to_logical(fb->line_height(), ctx.scale_120()) : 16;

    if (ctx.push_clip(list_rect_)) {
        for (size_t i = 0; i < items_.size(); i++) {
            const NavItem &it = items_[i];
            const gfx::Rect &r = item_rects_[i];
            if (r.y + r.h < list_rect_.y || r.y > list_rect_.y + list_rect_.h) {
                continue;
            }
            bool active = (it.id == active_id_);
            bool hov = (static_cast<int32_t>(i) == hovered_idx_);
            if (active || hov) {
                ctx.fill_rounded_rect(r, th.radius_control,
                                      active ? th.ctrl_pressed : th.ctrl_hover);
            }
            if (active) {
                ctx.fill_rounded_rect(gfx::Rect{r.x + 2, r.y + 9, 3, ui::max(14, r.h - 18)}, 2,
                                      th.accent);
            }

            gfx::Color ico_col = active ? th.accent : th.text_primary;
            if (compact_) {
                ui::icons().draw(ctx, it.icon.c_str(), r.x + (r.w - 17) / 2, r.y + (r.h - 17) / 2,
                                 17, ico_col);
                if (it.dot != NavDot::None) {
                    ctx.fill_rounded_rect(gfx::Rect{r.x + r.w - 10, r.y + 6, 6, 6}, 3,
                                          dot_color(it.dot, th));
                }
            } else {
                ui::icons().draw(ctx, it.icon.c_str(), r.x + 12, r.y + (r.h - 17) / 2, 17, ico_col);
                int32_t tx = r.x + 38;
                int32_t right_lim = (it.dot != NavDot::None) ? (r.x + r.w - 20) : (r.x + r.w - 10);
                const gfx::Font *lf = active ? fb_bold : fb;
                if (lf && lf->valid() && right_lim > tx &&
                    ctx.push_clip(gfx::Rect{tx, r.y, right_lim - tx, r.h})) {
                    ctx.draw_text(*lf, tx, r.y + (r.h - lh_b) / 2, it.label.c_str(),
                                  th.text_primary);
                    ctx.pop_clip();
                }
                if (it.dot != NavDot::None) {
                    ctx.fill_rounded_rect(gfx::Rect{r.x + r.w - 14, r.y + (r.h - 6) / 2, 6, 6}, 3,
                                          dot_color(it.dot, th));
                }
            }
        }
        ctx.pop_clip();
    }

    /* Bottom sandbox badge when running isolated on host. */
    if (sandboxed_ && !sandbox_rect_.empty()) {
        gfx::Color bg = (th.mode == ui::ThemeMode::HighContrast)
                            ? th.ctrl_fill
                            : gfx::Color::rgba(th.warning.r, th.warning.g, th.warning.b, 30);
        ctx.fill_rounded_rect(sandbox_rect_, 6, bg);
        ctx.stroke_rounded_rect(sandbox_rect_, 6, 1, th.warning);
        if (compact_) {
            ui::icons().draw(ctx, "info", sandbox_rect_.x + (sandbox_rect_.w - 14) / 2,
                             sandbox_rect_.y + 5, 14, th.warning);
        } else {
            ui::icons().draw(ctx, "info", sandbox_rect_.x + 8, sandbox_rect_.y + 5, 14, th.warning);
            const gfx::Font *fc = ui::fonts().get(ui::FontRole::SemiBold, 11u, ctx.scale_120());
            if (fc && fc->valid()) {
                const char *lbl = tr("settings.nav.sandbox_mode");
                int32_t lh = ui::phys_to_logical(fc->line_height(), ctx.scale_120());
                ctx.draw_text(*fc, sandbox_rect_.x + 26,
                              sandbox_rect_.y + (sandbox_rect_.h - lh) / 2, lbl, th.warning);
            }
        }
    }

    if (focus_visible_) {
        int32_t act = active_index();
        gfx::Rect fr = (act >= 0 && static_cast<size_t>(act) < item_rects_.size())
                           ? item_rects_[static_cast<size_t>(act)]
                           : bounds_;
        ui::draw_focus_indicator(ctx, fr, th.radius_control);
    }
}

bool NavSidebar::on_pointer(const ui::PointerEvent &ev) {
    if (ev.kind == ui::PointerEventKind::Motion || ev.kind == ui::PointerEventKind::Enter) {
        bool hc = pt_in_r(collapse_rect_, ev.x, ev.y);
        bool hs = pt_in_r(search_rect_, ev.x, ev.y);
        int32_t hi = item_at_point(ev.x, ev.y);
        if (hc != hovered_collapse_ || hs != hovered_search_ || hi != hovered_idx_) {
            hovered_collapse_ = hc;
            hovered_search_ = hs;
            hovered_idx_ = hi;
            invalidate();
        }
        return false;
    }
    if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left) {
        if (pt_in_r(collapse_rect_, ev.x, ev.y)) {
            if (on_toggle_compact) {
                on_toggle_compact();
            } else {
                set_compact(!compact_);
            }
            return true;
        }
        if (pt_in_r(search_rect_, ev.x, ev.y)) {
            if (on_open_search) {
                on_open_search();
            }
            return true;
        }
        int32_t idx = item_at_point(ev.x, ev.y);
        if (idx >= 0 && static_cast<size_t>(idx) < items_.size()) {
            const char *id = items_[static_cast<size_t>(idx)].id.c_str();
            set_active_id(id);
            if (on_select_page) {
                on_select_page(id);
            }
            return true;
        }
    }
    return false;
}

bool NavSidebar::on_wheel(const ui::WheelEvent &ev) {
    if (content_h_ <= list_rect_.h) {
        return false;
    }
    int32_t prev = scroll_y_;
    scroll_y_ += (ev.dy > 0 ? 32 : (ev.dy < 0 ? -32 : 0));
    clamp_scroll();
    if (scroll_y_ != prev) {
        layout_rects();
        invalidate();
        return true;
    }
    return false;
}

bool NavSidebar::on_key(const ui::KeyEvent &ev) {
    if (ev.kind != ui::KeyEventKind::Down || items_.empty()) {
        return false;
    }
    int32_t cur = active_index();
    if (cur < 0) {
        cur = 0;
    }
    int32_t next = cur;
    if (ev.keycode == KEY_DOWN) {
        next = (cur + 1) % static_cast<int32_t>(items_.size());
    } else if (ev.keycode == KEY_UP) {
        next = (cur - 1 + static_cast<int32_t>(items_.size())) % static_cast<int32_t>(items_.size());
    } else if (ev.keycode == KEY_HOME) {
        next = 0;
    } else if (ev.keycode == KEY_END) {
        next = static_cast<int32_t>(items_.size()) - 1;
    } else {
        return false;
    }
    if (next != cur) {
        const char *id = items_[static_cast<size_t>(next)].id.c_str();
        set_active_id(id);
        if (on_select_page) {
            on_select_page(id);
        }
    }
    ensure_active_visible();
    invalidate();
    return true;
}

void NavSidebar::on_hover_changed(bool hovered) {
    if (!hovered) {
        hovered_idx_ = -1;
        hovered_collapse_ = false;
        hovered_search_ = false;
        invalidate();
    }
}

/* ---------------- HeaderBar ---------------- */

HeaderBar::HeaderBar()
    : can_back_(false),
      can_forward_(false),
      back_rect_{0, 0, 0, 0},
      fwd_rect_{0, 0, 0, 0},
      crumb_root_rect_{0, 0, 0, 0},
      theme_rect_{0, 0, 0, 0},
      refresh_rect_{0, 0, 0, 0},
      hover_back_(false),
      hover_fwd_(false),
      hover_crumb_(false),
      hover_theme_(false),
      hover_refresh_(false),
      focus_slot_(3) {
    focusable_ = true;
    set_fixed_height(HEIGHT);
    set_accessible_name("Header Actions");
}

void HeaderBar::set_nav_enabled(bool can_back, bool can_forward) {
    if (can_back_ != can_back || can_forward_ != can_forward) {
        can_back_ = can_back;
        can_forward_ = can_forward;
        invalidate();
    }
}

void HeaderBar::set_breadcrumbs(const char *root_title, const char *sub_title) {
    root_title_ = root_title ? root_title : "";
    sub_title_ = sub_title ? sub_title : "";
    layout_rects();
    invalidate();
}

void HeaderBar::set_subtitle(const char *subtitle) {
    subtitle_ = subtitle ? subtitle : "";
    invalidate();
}

void HeaderBar::layout_rects() {
    int32_t cy = bounds_.y + (bounds_.h - 30) / 2;
    back_rect_ = gfx::Rect{bounds_.x + 14, cy, 30, 30};
    fwd_rect_ = gfx::Rect{bounds_.x + 48, cy, 30, 30};

    refresh_rect_ = gfx::Rect{bounds_.x + bounds_.w - 44, cy, 30, 30};
    theme_rect_ = gfx::Rect{bounds_.x + bounds_.w - 80, cy, 30, 30};

    gfx::TextMetrics rm = ui::fonts().measure(ui::FontRole::SemiBold, 18u, root_title_.c_str(),
                                              root_title_.size());
    crumb_root_rect_ = gfx::Rect{bounds_.x + 88, bounds_.y + 8, ui::min(rm.width + 12, 260),
                                 ui::max(0, bounds_.h - 16)};
}

ui::Size HeaderBar::measure(ui::Size available) {
    measured_size_ = apply_constraints(ui::Size{available.w, HEIGHT});
    return measured_size_;
}

void HeaderBar::arrange(gfx::Rect bounds) {
    Widget::arrange(bounds);
    layout_rects();
}

void HeaderBar::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    ctx.fill_rect(bounds_, th.layer_bg);
    ctx.fill_rect(gfx::Rect{bounds_.x, bounds_.y + bounds_.h - 1, bounds_.w, 1}, th.divider);

    /* Back & Forward buttons. */
    if (can_back_ && hover_back_) {
        ctx.fill_rounded_rect(back_rect_, th.radius_control, th.ctrl_hover);
    }
    draw_chevron_left(ctx, back_rect_.x + back_rect_.w / 2, back_rect_.y + back_rect_.h / 2,
                      can_back_ ? th.text_primary : th.text_disabled);

    if (can_forward_ && hover_fwd_) {
        ctx.fill_rounded_rect(fwd_rect_, th.radius_control, th.ctrl_hover);
    }
    draw_chevron_right_small(ctx, fwd_rect_.x + fwd_rect_.w / 2, fwd_rect_.y + fwd_rect_.h / 2,
                             can_forward_ ? th.text_primary : th.text_disabled);

    /* Breadcrumbs & subtitle. */
    const gfx::Font *ft = ui::fonts().get(ui::FontRole::SemiBold, 18u, ctx.scale_120());
    const gfx::Font *fs = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());
    int32_t lh_t = ft ? ui::phys_to_logical(ft->line_height(), ctx.scale_120()) : 22;
    int32_t lh_s = fs ? ui::phys_to_logical(fs->line_height(), ctx.scale_120()) : 14;

    int32_t bx = bounds_.x + 90;
    int32_t max_right = theme_rect_.x - 12;
    if (max_right > bx && ctx.push_clip(gfx::Rect{bx, bounds_.y, max_right - bx, bounds_.h})) {
        bool has_sub_crumb = !sub_title_.empty();
        int32_t title_y = subtitle_.empty() ? (bounds_.y + (bounds_.h - lh_t) / 2)
                                            : (bounds_.y + (bounds_.h - lh_t - lh_s - 1) / 2);

        if (has_sub_crumb && hover_crumb_) {
            ctx.fill_rounded_rect(gfx::Rect{bx - 4, title_y - 2, crumb_root_rect_.w, lh_t + 4},
                                  th.radius_control, th.ctrl_hover);
        }
        if (ft && ft->valid()) {
            ctx.draw_text(*ft, bx, title_y, root_title_.c_str(),
                          has_sub_crumb ? th.text_secondary : th.text_primary);
            if (has_sub_crumb) {
                gfx::TextMetrics rm = ui::fonts().measure(ui::FontRole::SemiBold, 18u,
                                                          root_title_.c_str(), root_title_.size());
                int32_t sx = bx + rm.width + 8;
                ui::icons().draw(ctx, "chevron-right", sx, title_y + (lh_t - 15) / 2, 15,
                                 th.text_secondary);
                ctx.draw_text(*ft, sx + 20, title_y, sub_title_.c_str(), th.text_primary);
            }
        }
        if (!subtitle_.empty() && fs && fs->valid()) {
            ctx.draw_text(*fs, bx, title_y + lh_t + 1, subtitle_.c_str(), th.text_secondary);
        }
        ctx.pop_clip();
    }

    /* Quick Theme toggle button (sun in Dark/HC, moon in Light). */
    if (hover_theme_) {
        ctx.fill_rounded_rect(theme_rect_, th.radius_control, th.ctrl_hover);
    }
    const char *theme_ico = (th.mode == ui::ThemeMode::Light) ? "moon" : "sun";
    ui::icons().draw(ctx, theme_ico, theme_rect_.x + 7, theme_rect_.y + 7, 16, th.text_primary);

    /* Refresh live state button. */
    if (hover_refresh_) {
        ctx.fill_rounded_rect(refresh_rect_, th.radius_control, th.ctrl_hover);
    }
    ui::icons().draw(ctx, "redo", refresh_rect_.x + 7, refresh_rect_.y + 7, 16, th.text_secondary);

    if (focus_visible_) {
        gfx::Rect fr = slot_rect(focus_slot_);
        if (!fr.empty()) {
            ui::draw_focus_indicator(ctx, fr, th.radius_control);
        }
    }
}

bool HeaderBar::slot_enabled(int32_t slot) const {
    switch (slot) {
    case 0:
        return can_back_;
    case 1:
        return can_forward_;
    case 2:
        return !sub_title_.empty();
    case 3:
    case 4:
        return true;
    default:
        return false;
    }
}

gfx::Rect HeaderBar::slot_rect(int32_t slot) const {
    switch (slot) {
    case 0:
        return back_rect_;
    case 1:
        return fwd_rect_;
    case 2:
        return crumb_root_rect_;
    case 3:
        return theme_rect_;
    case 4:
        return refresh_rect_;
    default:
        return gfx::Rect{0, 0, 0, 0};
    }
}

void HeaderBar::move_focus_slot(int32_t delta) {
    int32_t s = focus_slot_;
    for (int i = 0; i < 5; i++) {
        s = (s + delta + 5) % 5;
        if (slot_enabled(s)) {
            focus_slot_ = s;
            invalidate();
            return;
        }
    }
}

void HeaderBar::activate_focused_slot() {
    if (!slot_enabled(focus_slot_)) return;
    switch (focus_slot_) {
    case 0:
        if (on_back) on_back();
        break;
    case 1:
        if (on_forward) on_forward();
        break;
    case 2:
        if (on_crumb_root) on_crumb_root();
        break;
    case 3:
        if (on_toggle_theme) on_toggle_theme();
        break;
    case 4:
        if (on_refresh) on_refresh();
        break;
    default:
        break;
    }
}

bool HeaderBar::on_key(const ui::KeyEvent &ev) {
    if (ev.kind != ui::KeyEventKind::Down) {
        return false;
    }
    if (ev.keycode == KEY_RIGHT) {
        move_focus_slot(1);
        return true;
    }
    if (ev.keycode == KEY_LEFT) {
        move_focus_slot(-1);
        return true;
    }
    if (ev.keycode == KEY_HOME) {
        for (int32_t s = 0; s < 5; s++) {
            if (slot_enabled(s)) {
                focus_slot_ = s;
                invalidate();
                break;
            }
        }
        return true;
    }
    if (ev.keycode == KEY_END) {
        focus_slot_ = 4;
        invalidate();
        return true;
    }
    if (ev.keycode == KEY_ENTER || ev.keycode == KEY_KPENTER || ev.keycode == KEY_SPACE) {
        activate_focused_slot();
        return true;
    }
    return false;
}

void HeaderBar::on_focus_changed(bool focused) {
    if (focused && !slot_enabled(focus_slot_)) {
        for (int32_t s = 0; s < 5; s++) {
            if (slot_enabled(s)) {
                focus_slot_ = s;
                break;
            }
        }
    }
    invalidate();
}

bool HeaderBar::on_pointer(const ui::PointerEvent &ev) {
    if (ev.kind == ui::PointerEventKind::Motion || ev.kind == ui::PointerEventKind::Enter) {
        bool hb = can_back_ && pt_in_r(back_rect_, ev.x, ev.y);
        bool hf = can_forward_ && pt_in_r(fwd_rect_, ev.x, ev.y);
        bool hc = !sub_title_.empty() && pt_in_r(crumb_root_rect_, ev.x, ev.y);
        bool ht = pt_in_r(theme_rect_, ev.x, ev.y);
        bool hr = pt_in_r(refresh_rect_, ev.x, ev.y);
        if (hb != hover_back_ || hf != hover_fwd_ || hc != hover_crumb_ || ht != hover_theme_ ||
            hr != hover_refresh_) {
            hover_back_ = hb;
            hover_fwd_ = hf;
            hover_crumb_ = hc;
            hover_theme_ = ht;
            hover_refresh_ = hr;
            invalidate();
        }
        return false;
    }
    if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left) {
        if (can_back_ && pt_in_r(back_rect_, ev.x, ev.y)) {
            if (on_back) on_back();
            return true;
        }
        if (can_forward_ && pt_in_r(fwd_rect_, ev.x, ev.y)) {
            if (on_forward) on_forward();
            return true;
        }
        if (!sub_title_.empty() && pt_in_r(crumb_root_rect_, ev.x, ev.y)) {
            if (on_crumb_root) on_crumb_root();
            return true;
        }
        if (pt_in_r(theme_rect_, ev.x, ev.y)) {
            if (on_toggle_theme) on_toggle_theme();
            return true;
        }
        if (pt_in_r(refresh_rect_, ev.x, ev.y)) {
            if (on_refresh) on_refresh();
            return true;
        }
    }
    return false;
}

void HeaderBar::on_hover_changed(bool hovered) {
    if (!hovered) {
        hover_back_ = false;
        hover_fwd_ = false;
        hover_crumb_ = false;
        hover_theme_ = false;
        hover_refresh_ = false;
        invalidate();
    }
}

/* ---------------- SearchPalette ---------------- */

SearchPalette::SearchPalette()
    : index_(nullptr),
      open_host_(nullptr),
      input_(new ui::TextBox("Search any setting...", false)),
      open_(false),
      suppress_change_(false),
      selected_idx_(0),
      hovered_idx_(-1),
      scroll_offset_(0),
      hover_esc_(false),
      panel_rect_{0, 0, 0, 0},
      esc_rect_{0, 0, 0, 0},
      list_rect_{0, 0, 0, 0} {
    set_visible(false);
    input_->on_change = [this](const ui::String &text) {
        if (!suppress_change_) {
            run_query(text.c_str());
        }
    };
    input_->on_submit = [this](const ui::String &) { commit_selected(); };
    add_child(input_);
}

SearchPalette::~SearchPalette() {
    close();
}

void SearchPalette::open(ui::WidgetHost *host) {
    if (!host || open_) {
        return;
    }
    open_host_ = host;
    open_ = true;
    hovered_idx_ = -1;
    input_->set_placeholder(
        tr("settings.nav.search_settings_keywords_or_shortcut"));
    suppress_change_ = true;
    input_->set_text("");
    suppress_change_ = false;
    run_query("");

    set_visible(true);
    open_host_->push_overlay(this, true);
    open_host_->set_focus(input_, true);
}

void SearchPalette::close() {
    if (!open_) {
        return;
    }
    open_ = false;
    hovered_idx_ = -1;
    set_visible(false);
    if (open_host_) {
        ui::WidgetHost *h = open_host_;
        open_host_ = nullptr;
        h->remove_overlay(this);
    }
    if (on_closed) {
        on_closed();
    }
}

void SearchPalette::set_query(const char *text) {
    suppress_change_ = true;
    input_->set_text(text ? text : "");
    suppress_change_ = false;
    run_query(text ? text : "");
}

void SearchPalette::run_query(const char *text) {
    hits_.clear();
    if (index_) {
        index_->query(text, hits_, MAX_QUERY_RESULTS);
    }
    selected_idx_ = hits_.empty() ? -1 : 0;
    hovered_idx_ = -1;
    scroll_offset_ = 0;
    layout_panel();
    invalidate();
}

void SearchPalette::ensure_selection_visible() {
    if (selected_idx_ < 0 || hits_.empty()) {
        scroll_offset_ = 0;
        return;
    }
    int32_t vis = static_cast<int32_t>(MAX_VISIBLE_RESULTS);
    int32_t row_h = 50;
    if (list_rect_.h > 0) {
        vis = ui::max(1, (list_rect_.h - 10) / row_h);
    }
    if (selected_idx_ < scroll_offset_) {
        scroll_offset_ = selected_idx_;
    } else if (selected_idx_ >= scroll_offset_ + vis) {
        scroll_offset_ = selected_idx_ - vis + 1;
    }
    int32_t max_off = ui::max(0, static_cast<int32_t>(hits_.size()) - vis);
    scroll_offset_ = ui::clamp(scroll_offset_, 0, max_off);
}

void SearchPalette::move_selection(int32_t delta) {
    if (hits_.empty()) {
        selected_idx_ = -1;
        return;
    }
    int32_t n = static_cast<int32_t>(hits_.size());
    if (selected_idx_ < 0) {
        selected_idx_ = 0;
    } else {
        selected_idx_ = (selected_idx_ + delta % n + n) % n;
    }
    ensure_selection_visible();
    layout_panel();
    invalidate();
}

void SearchPalette::commit_selected() {
    if (selected_idx_ < 0 || static_cast<size_t>(selected_idx_) >= hits_.size()) {
        return;
    }
    const SearchItem *it = hits_[static_cast<size_t>(selected_idx_)].item;
    if (!it) {
        return;
    }
    ui::String page_id = it->page_id;
    ui::String setting_id = it->setting_id;
    close();
    if (on_select_result) {
        on_select_result(page_id.c_str(), setting_id.c_str());
    }
}

int32_t SearchPalette::row_at_point(int32_t x, int32_t y) const {
    if (!pt_in_r(list_rect_, x, y)) {
        return -1;
    }
    for (size_t i = 0; i < row_rects_.size(); i++) {
        if (pt_in_r(row_rects_[i], x, y)) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void SearchPalette::layout_panel() {
    if (bounds_.w <= 0 || bounds_.h <= 0) {
        return;
    }
    int32_t pw = ui::clamp(bounds_.w - 48, 320, 580);
    int32_t top_bar_h = 54;
    int32_t footer_h = 28;
    int32_t row_h = 50;
    size_t vis_count = ui::min(hits_.size(), MAX_VISIBLE_RESULTS);
    int32_t list_h = hits_.empty() ? 76 : static_cast<int32_t>(vis_count) * row_h + 10;
    int32_t max_list_h = ui::max(76, bounds_.h - 140 - top_bar_h - footer_h);
    if (list_h > max_list_h) {
        list_h = max_list_h;
    }
    int32_t ph = top_bar_h + 1 + list_h + 1 + footer_h;
    int32_t px = bounds_.x + (bounds_.w - pw) / 2;
    int32_t py = bounds_.y + ui::clamp(bounds_.h / 8, 22, 68);
    if (py + ph > bounds_.y + bounds_.h - 16) {
        py = ui::max(bounds_.y + 12, bounds_.y + bounds_.h - ph - 16);
    }

    panel_rect_ = gfx::Rect{px, py, pw, ph};
    esc_rect_ = gfx::Rect{panel_rect_.x + panel_rect_.w - 44, panel_rect_.y + 17, 32, 20};
    if (input_) {
        input_->arrange(gfx::Rect{px + 40, py + 11, ui::max(80, pw - 96), 32});
    }
    list_rect_ = gfx::Rect{px + 6, py + top_bar_h + 1, ui::max(0, pw - 12), list_h};

    int32_t max_vis = ui::max(1, (list_h - 10) / row_h);
    int32_t max_off = ui::max(0, static_cast<int32_t>(hits_.size()) - max_vis);
    scroll_offset_ = ui::clamp(scroll_offset_, 0, max_off);

    row_rects_.clear();
    int32_t ry = list_rect_.y + 5 - scroll_offset_ * row_h;
    for (size_t i = 0; i < hits_.size(); i++) {
        row_rects_.push_back(gfx::Rect{list_rect_.x, ry, list_rect_.w, row_h - 2});
        ry += row_h;
    }
}

ui::Size SearchPalette::measure(ui::Size available) {
    measured_size_ = available;
    return measured_size_;
}

void SearchPalette::arrange(gfx::Rect bounds) {
    bounds_ = bounds;
    layout_dirty_ = false;
    layout_panel();
}

void SearchPalette::paint(ui::PaintContext &ctx) {
    if (!open_) {
        return;
    }
    const ui::ThemeTokens &th = ui::active_theme();

    /* Backdrop scrim behind floating command palette. */
    ctx.fill_rect(bounds_, th.dialog_scrim);

    gfx::Rect phys = ctx.to_phys_rect(panel_rect_);
    ui::draw_elevation_shadow(ctx.canvas(), phys, ctx.to_phys(th.radius_overlay), ctx.to_phys(14));
    ui::draw_acrylic_surface(ctx.canvas(), phys, ctx.to_phys(th.radius_overlay), th);
    ctx.stroke_rounded_rect(panel_rect_, th.radius_overlay, th.border_width, th.ctrl_border_strong);

    /* Top search icon and Esc keycap badge. */
    ui::icons().draw(ctx, "search", panel_rect_.x + 15, panel_rect_.y + 19, 16, th.accent);

    gfx::Rect esc_cap = esc_rect_;
    ctx.fill_rounded_rect(esc_cap, 4, hover_esc_ ? th.ctrl_pressed : th.ctrl_hover);
    ctx.stroke_rounded_rect(esc_cap, 4, 1, th.divider);
    const gfx::Font *fm = ui::fonts().get(ui::FontRole::Mono, 10u, ctx.scale_120());
    if (fm && fm->valid()) {
        gfx::TextMetrics em = ui::fonts().measure(ui::FontRole::Mono, 10u, "Esc", 3);
        int32_t lh = ui::phys_to_logical(fm->line_height(), ctx.scale_120());
        ctx.draw_text(*fm, esc_cap.x + (esc_cap.w - em.width) / 2,
                      esc_cap.y + (esc_cap.h - lh) / 2, "Esc", th.text_secondary);
    }

    /* Paint embedded TextBox. */
    paint_children(ctx);

    /* Divider below search bar. */
    ctx.fill_rect(gfx::Rect{panel_rect_.x + 1, list_rect_.y - 1, panel_rect_.w - 2, 1}, th.divider);

    /* Results list or empty hint. */
    const gfx::Font *ft = ui::fonts().get(ui::FontRole::SemiBold, 13u, ctx.scale_120());
    const gfx::Font *fc = ui::fonts().get(ui::FontRole::Regular, 11u, ctx.scale_120());
    int32_t lh_t = ft ? ui::phys_to_logical(ft->line_height(), ctx.scale_120()) : 16;
    int32_t lh_c = fc ? ui::phys_to_logical(fc->line_height(), ctx.scale_120()) : 14;
    bool es = is_spanish_locale();

    if (ctx.push_clip(list_rect_)) {
        if (hits_.empty()) {
            if (fc && fc->valid()) {
                const char *msg =
                    tr("settings.nav.no_matching_settings_found_try_anoth");
                gfx::TextMetrics mm = ui::fonts().measure(ui::FontRole::Regular, 11u, msg, strlen(msg));
                ctx.draw_text(*fc, list_rect_.x + (list_rect_.w - mm.width) / 2,
                              list_rect_.y + (list_rect_.h - lh_c) / 2, msg, th.text_secondary);
            }
        } else {
            for (size_t i = 0; i < hits_.size() && i < row_rects_.size(); i++) {
                const SearchHit &hit = hits_[i];
                const SearchItem *it = hit.item;
                if (!it) {
                    continue;
                }
                const gfx::Rect &r = row_rects_[i];
                if (r.y + r.h <= list_rect_.y || r.y >= list_rect_.y + list_rect_.h) {
                    continue;
                }
                bool sel = (static_cast<int32_t>(i) == selected_idx_);
                bool hov = (static_cast<int32_t>(i) == hovered_idx_);
                if (sel || hov) {
                    ctx.fill_rounded_rect(r, th.radius_control,
                                          sel ? th.ctrl_pressed : th.ctrl_hover);
                }
                if (sel) {
                    ctx.fill_rounded_rect(gfx::Rect{r.x + 2, r.y + 10, 3, ui::max(14, r.h - 20)},
                                          2, th.accent);
                }

                /* Left icon badge. */
                gfx::Rect ib{r.x + 12, r.y + (r.h - 30) / 2, 30, 30};
                ctx.fill_rounded_rect(ib, 7, th.accent_subtle);
                ui::icons().draw(ctx, it->icon.empty() ? "settings" : it->icon.c_str(),
                                 ib.x + 7, ib.y + 7, 16, th.accent);

                /* Right live current value pill. */
                int32_t right_lim = r.x + r.w - 12;
                if (!hit.live_value.empty()) {
                    gfx::TextMetrics vm = ui::fonts().measure(ui::FontRole::Mono, 10u,
                                                              hit.live_value.c_str(),
                                                              hit.live_value.size());
                    int32_t pw = ui::min(vm.width + 16, 130);
                    int32_t ph = 20;
                    gfx::Rect vr{right_lim - pw, r.y + (r.h - ph) / 2, pw, ph};
                    ctx.fill_rounded_rect(vr, ph / 2, th.accent_subtle);
                    if (th.mode == ui::ThemeMode::HighContrast) {
                        ctx.stroke_rounded_rect(vr, ph / 2, 1, th.accent);
                    }
                    if (fm && fm->valid() && ctx.push_clip(gfx::Rect{vr.x + 6, vr.y, vr.w - 12, vr.h})) {
                        int32_t lhm = ui::phys_to_logical(fm->line_height(), ctx.scale_120());
                        ctx.draw_text(*fm, vr.x + 8, vr.y + (vr.h - lhm) / 2,
                                      hit.live_value.c_str(), th.accent);
                        ctx.pop_clip();
                    }
                    right_lim = vr.x - 10;
                }

                int32_t tx = ib.x + ib.w + 10;
                const char *title_fb = es ? it->title_es.c_str() : it->title_en.c_str();
                const char *cat_fb = es ? it->category_es.c_str() : it->category_en.c_str();
                const char *desc_fb = es ? it->desc_es.c_str() : it->desc_en.c_str();
                const char *title = title_fb;
                const char *cat = cat_fb;
                const char *desc = desc_fb;
                if (!it->setting_id.empty()) {
                    ui::String tk = ui::String::format("settings.search.%s.title", it->setting_id.c_str());
                    ui::String ck = ui::String::format("settings.search.%s.cat", it->setting_id.c_str());
                    ui::String dk = ui::String::format("settings.search.%s.desc", it->setting_id.c_str());
                    title = tr_or(tk.c_str(), title_fb);
                    cat = tr_or(ck.c_str(), cat_fb);
                    desc = tr_or(dk.c_str(), desc_fb);
                }
                ui::String sub = (cat[0] && desc[0])
                                     ? ui::String::format("%s · %s", cat, desc)
                                     : ui::String(cat[0] ? cat : desc);
                if (right_lim > tx && ctx.push_clip(gfx::Rect{tx, r.y + 4, right_lim - tx, r.h - 8})) {
                    int32_t top_y = r.y + (r.h - lh_t - lh_c - 2) / 2;
                    if (ft && ft->valid()) {
                        ctx.draw_text(*ft, tx, top_y, title, th.text_primary);
                    }
                    if (fc && fc->valid() && !sub.empty()) {
                        ctx.draw_text(*fc, tx, top_y + lh_t + 2, sub.c_str(), th.text_secondary);
                    }
                    ctx.pop_clip();
                }
            }
        }
        ctx.pop_clip();
    }

    /* Footer keyboard hint bar. */
    int32_t fy = list_rect_.y + list_rect_.h;
    ctx.fill_rect(gfx::Rect{panel_rect_.x + 1, fy, panel_rect_.w - 2, 1}, th.divider);
    if (fc && fc->valid()) {
        const char *fmsg =
            tr("settings.nav.up_down_navigate_enter_jump_to_setti");
        ctx.draw_text(*fc, panel_rect_.x + 14, fy + (28 - lh_c) / 2, fmsg, th.text_secondary);
    }
}

ui::Widget *SearchPalette::hit_test(int32_t x, int32_t y) {
    if (!open_ || !visible_) {
        return nullptr;
    }
    if (input_ && input_->visible() && pt_in_r(input_->bounds(), x, y)) {
        return input_;
    }
    return this;
}

bool SearchPalette::on_pointer(const ui::PointerEvent &ev) {
    if (!open_) {
        return false;
    }
    if (ev.kind == ui::PointerEventKind::Motion || ev.kind == ui::PointerEventKind::Enter) {
        int32_t r = row_at_point(ev.x, ev.y);
        bool he = pt_in_r(esc_rect_, ev.x, ev.y);
        if (r != hovered_idx_ || he != hover_esc_) {
            hovered_idx_ = r;
            hover_esc_ = he;
            if (r >= 0) {
                selected_idx_ = r;
            }
            invalidate();
        }
        return true;
    }
    if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left) {
        if (!pt_in_r(panel_rect_, ev.x, ev.y) || pt_in_r(esc_rect_, ev.x, ev.y)) {
            close();
            return true;
        }
        int32_t r = row_at_point(ev.x, ev.y);
        if (r >= 0) {
            selected_idx_ = r;
            commit_selected();
            return true;
        }
        return true;
    }
    return true;
}

bool SearchPalette::on_wheel(const ui::WheelEvent &ev) {
    if (!open_) {
        return false;
    }
    if (ev.dy > 0) {
        move_selection(1);
    } else if (ev.dy < 0) {
        move_selection(-1);
    }
    return true;
}

bool SearchPalette::on_key(const ui::KeyEvent &ev) {
    if (!open_ || ev.kind != ui::KeyEventKind::Down) {
        return false;
    }
    if (ev.keycode == KEY_ESC) {
        close();
        return true;
    }
    if (ev.keycode == KEY_DOWN) {
        move_selection(1);
        return true;
    }
    if (ev.keycode == KEY_UP) {
        move_selection(-1);
        return true;
    }
    if (ev.keycode == KEY_ENTER || ev.keycode == KEY_KPENTER) {
        commit_selected();
        return true;
    }
    return false;
}

} // namespace settings
