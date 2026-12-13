#include "ui_kit/setting_cards.hpp"

#include "font_manager.hpp"
#include "i18n_local.hpp"
#include "icons.hpp"
#include "widgets.hpp"

#include <linux/input-event-codes.h>
#include <string.h>

namespace settings {

namespace {

bool pt_in_rect(gfx::Rect r, int32_t x, int32_t y) {
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

gfx::Color tone_fg(PillTone tone, const ui::ThemeTokens &th) {
    switch (tone) {
    case PillTone::Accent:
        return th.accent;
    case PillTone::Success:
        return th.success;
    case PillTone::Warning:
        return th.warning;
    case PillTone::Danger:
        return th.danger;
    case PillTone::Neutral:
    default:
        return th.text_secondary;
    }
}

gfx::Color tone_bg(PillTone tone, const ui::ThemeTokens &th) {
    if (th.mode == ui::ThemeMode::HighContrast) {
        return th.ctrl_fill;
    }
    gfx::Color base = tone_fg(tone, th);
    if (tone == PillTone::Neutral) {
        return th.ctrl_hover;
    }
    uint8_t alpha = (th.mode == ui::ThemeMode::Dark) ? 46u : 28u;
    return gfx::Color::rgba(base.r, base.g, base.b, alpha);
}

void paint_icon_badge(ui::PaintContext &ctx, const ui::String &icon, int32_t x, int32_t y,
                      const ui::ThemeTokens &th) {
    if (icon.empty()) {
        return;
    }
    gfx::Rect box{x, y, 34, 34};
    if (th.mode == ui::ThemeMode::HighContrast) {
        ctx.fill_rounded_rect(box, 8, th.ctrl_fill);
        ctx.stroke_rounded_rect(box, 8, 1, th.ctrl_border);
    } else {
        ctx.fill_rounded_rect(box, 8, th.accent_subtle);
    }
    ui::icons().draw(ctx, icon.c_str(), x + 8, y + 8, 18, th.accent);
}

void paint_inline_pill(ui::PaintContext &ctx, gfx::Rect r, const char *text, PillTone tone,
                       bool mono, bool show_dot, const ui::ThemeTokens &th) {
    if (!text || !text[0] || r.w <= 0 || r.h <= 0) {
        return;
    }
    int32_t rad = r.h / 2;
    ctx.fill_rounded_rect(r, rad, tone_bg(tone, th));
    if (th.mode == ui::ThemeMode::HighContrast) {
        ctx.stroke_rounded_rect(r, rad, 1, tone_fg(tone, th));
    } else if (tone == PillTone::Neutral) {
        ctx.stroke_rounded_rect(r, rad, 1, th.divider);
    }
    int32_t tx = r.x + 9;
    gfx::Color fg = tone_fg(tone, th);
    if (show_dot) {
        ctx.fill_rounded_rect(gfx::Rect{tx, r.y + (r.h - 6) / 2, 6, 6}, 3, fg);
        tx += 10;
    }
    ui::FontRole role = mono ? ui::FontRole::Mono : ui::FontRole::Regular;
    uint32_t px = mono ? 11u : 12u;
    const gfx::Font *f = ui::fonts().get(role, px, ctx.scale_120());
    if (f && f->valid()) {
        int32_t lh = ui::phys_to_logical(f->line_height(), ctx.scale_120());
        if (ctx.push_clip(gfx::Rect{tx, r.y, ui::max(0, r.x + r.w - 8 - tx), r.h})) {
            ctx.draw_text(*f, tx, r.y + (r.h - lh) / 2, text, fg);
            ctx.pop_clip();
        }
    }
}

int32_t measure_pill_width(const char *text, bool mono, bool show_dot) {
    if (!text || !text[0]) {
        return 0;
    }
    ui::FontRole role = mono ? ui::FontRole::Mono : ui::FontRole::Regular;
    uint32_t px = mono ? 11u : 12u;
    gfx::TextMetrics m = ui::fonts().measure(role, px, text, strlen(text));
    return m.width + 18 + (show_dot ? 10 : 0);
}

} // namespace

/* ---------------- MicaRoot ---------------- */

MicaRoot::MicaRoot() {
    set_cross_align(ui::Align::Stretch);
}

void MicaRoot::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    gfx::Rect phys = ctx.to_phys_rect(bounds_);
    ui::draw_mica_backdrop(ctx.canvas(), phys, th);
    paint_children(ctx);
}

/* ---------------- ContentStage ---------------- */

ContentStage::ContentStage(int32_t max_content_width) : max_content_w_(max_content_width) {}

ui::Size ContentStage::measure(ui::Size available) {
    int32_t pad_x = (available.w < 620) ? 14 : 24;
    int32_t inner_w = ui::max(0, available.w - pad_x * 2);
    if (inner_w > max_content_w_) {
        inner_w = max_content_w_;
    }
    int32_t total_h = 16;
    for (size_t i = 0; i < children_.size(); i++) {
        ui::Widget *c = children_[i];
        if (!c->visible()) {
            continue;
        }
        ui::Size cs = c->measure(ui::Size{inner_w, available.h});
        total_h += cs.h;
    }
    total_h += 28;
    measured_size_ = apply_constraints(ui::Size{available.w, total_h});
    return measured_size_;
}

void ContentStage::arrange(gfx::Rect bounds) {
    Widget::arrange(bounds);
    int32_t pad_x = (bounds.w < 620) ? 14 : 24;
    int32_t inner_w = ui::max(0, bounds.w - pad_x * 2);
    if (inner_w > max_content_w_) {
        inner_w = max_content_w_;
    }
    int32_t x = bounds.x + (bounds.w - inner_w) / 2;
    int32_t y = bounds.y + 14;
    for (size_t i = 0; i < children_.size(); i++) {
        ui::Widget *c = children_[i];
        if (!c->visible()) {
            continue;
        }
        ui::Size cs = c->measure(ui::Size{inner_w, ui::max(0, bounds.h - 28)});
        c->arrange(gfx::Rect{x, y, inner_w, cs.h});
        y += cs.h;
    }
}

/* ---------------- SectionHeader ---------------- */

SectionHeader::SectionHeader(const char *title, const char *right_note)
    : title_(title ? title : ""), right_note_(right_note ? right_note : "") {}

void SectionHeader::set_title(const char *title) {
    title_ = title ? title : "";
    invalidate();
}

void SectionHeader::set_right_note(const char *note) {
    right_note_ = note ? note : "";
    invalidate();
}

ui::Size SectionHeader::measure(ui::Size available) {
    gfx::TextMetrics m = ui::fonts().measure(ui::FontRole::SemiBold, 14u, title_.c_str(), title_.size());
    int32_t h = ui::max(28, m.height + 12);
    measured_size_ = apply_constraints(ui::Size{available.w, h});
    return measured_size_;
}

void SectionHeader::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    const gfx::Font *f = ui::fonts().get(ui::FontRole::SemiBold, 14u, ctx.scale_120());
    const gfx::Font *fc = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());
    if (f && f->valid() && !title_.empty()) {
        int32_t lh = ui::phys_to_logical(f->line_height(), ctx.scale_120());
        ctx.draw_text(*f, bounds_.x + 2, bounds_.y + bounds_.h - lh - 3, title_.c_str(),
                      th.text_primary);
    }
    if (fc && fc->valid() && !right_note_.empty()) {
        gfx::TextMetrics m =
            ui::fonts().measure(ui::FontRole::Regular, 12u, right_note_.c_str(), right_note_.size());
        int32_t lh = ui::phys_to_logical(fc->line_height(), ctx.scale_120());
        ctx.draw_text(*fc, bounds_.x + bounds_.w - m.width - 2, bounds_.y + bounds_.h - lh - 4,
                      right_note_.c_str(), th.text_secondary);
    }
}

/* ---------------- StatusPill ---------------- */

StatusPill::StatusPill(const char *text, PillTone tone, bool mono, bool show_dot)
    : text_(text ? text : ""), tone_(tone), mono_(mono), show_dot_(show_dot) {}

void StatusPill::set_text(const char *text) {
    text_ = text ? text : "";
    invalidate_layout();
    invalidate();
}

void StatusPill::set_tone(PillTone tone) {
    if (tone_ != tone) {
        tone_ = tone;
        invalidate();
    }
}

void StatusPill::set_mono(bool mono) {
    if (mono_ != mono) {
        mono_ = mono;
        invalidate_layout();
        invalidate();
    }
}

void StatusPill::set_show_dot(bool show_dot) {
    if (show_dot_ != show_dot) {
        show_dot_ = show_dot;
        invalidate_layout();
        invalidate();
    }
}

ui::Size StatusPill::measure(ui::Size) {
    int32_t w = measure_pill_width(text_.c_str(), mono_, show_dot_);
    int32_t h = ui::max(22, static_cast<int32_t>(22.0f * ui::fonts().text_scale()));
    measured_size_ = apply_constraints(ui::Size{w, h});
    return measured_size_;
}

void StatusPill::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    paint_inline_pill(ctx, bounds_, text_.c_str(), tone_, mono_, show_dot_, th);
}

/* ---------------- UsageBar ---------------- */

UsageBar::UsageBar(const char *label, float ratio, const char *value_text)
    : label_(label ? label : ""),
      value_text_(value_text ? value_text : ""),
      ratio_(ui::clamp(ratio, 0.0f, 1.0f)),
      has_custom_color_(false),
      custom_color_(ui::DEFAULT_ACCENT_LIGHT) {}

void UsageBar::set_label(const char *label) {
    label_ = label ? label : "";
    invalidate();
}

void UsageBar::set_ratio(float ratio) {
    float next = ui::clamp(ratio, 0.0f, 1.0f);
    if (next != ratio_) {
        ratio_ = next;
        invalidate();
    }
}

void UsageBar::set_value_text(const char *text) {
    value_text_ = text ? text : "";
    invalidate();
}

void UsageBar::set_detail_text(const char *text) {
    detail_text_ = text ? text : "";
    invalidate_layout();
    invalidate();
}

void UsageBar::set_custom_color(gfx::Color c) {
    has_custom_color_ = true;
    custom_color_ = c;
    invalidate();
}

void UsageBar::clear_custom_color() {
    has_custom_color_ = false;
    invalidate();
}

ui::Size UsageBar::measure(ui::Size available) {
    int32_t h = detail_text_.empty() ? 38 : 54;
    measured_size_ = apply_constraints(ui::Size{available.w, h});
    return measured_size_;
}

void UsageBar::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    const gfx::Font *fb = ui::fonts().get(ui::FontRole::SemiBold, 13u, ctx.scale_120());
    const gfx::Font *fc = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());

    int32_t y = bounds_.y + 2;
    if (fb && fb->valid() && !label_.empty()) {
        ctx.draw_text(*fb, bounds_.x, y, label_.c_str(), th.text_primary);
    }
    if (fc && fc->valid() && !value_text_.empty()) {
        gfx::TextMetrics vm = ui::fonts().measure(ui::FontRole::Regular, 12u, value_text_.c_str(),
                                                  value_text_.size());
        ctx.draw_text(*fc, bounds_.x + bounds_.w - vm.width, y + 1, value_text_.c_str(),
                      th.text_secondary);
    }

    gfx::Rect track{bounds_.x, y + 22, ui::max(0, bounds_.w), 7};
    ctx.fill_rounded_rect(track, 3, th.divider);
    int32_t fill_w = static_cast<int32_t>(static_cast<float>(track.w) * ratio_ + 0.5f);
    if (fill_w > 0) {
        gfx::Color col = has_custom_color_
                             ? custom_color_
                             : (ratio_ > 0.90f ? th.danger
                                               : (ratio_ > 0.75f ? th.warning : th.accent));
        ctx.fill_rounded_rect(gfx::Rect{track.x, track.y, ui::min(track.w, fill_w), track.h}, 3,
                              col);
    }
    if (fc && fc->valid() && !detail_text_.empty()) {
        ctx.draw_text(*fc, bounds_.x, track.y + 12, detail_text_.c_str(), th.text_secondary);
    }
}

/* ---------------- HighlightCard ---------------- */

void HighlightCard::set_highlight(float strength) {
    float next = ui::clamp(strength, 0.0f, 1.0f);
    if (next != highlight_) {
        highlight_ = next;
        invalidate();
    }
}

void HighlightCard::paint_highlight_ring(ui::PaintContext &ctx, gfx::Rect r, int32_t radius) const {
    if (highlight_ <= 0.01f) {
        return;
    }
    const ui::ThemeTokens &th = ui::active_theme();
    uint8_t fill_a = static_cast<uint8_t>(highlight_ * 42.0f + 0.5f);
    uint8_t stroke_a = static_cast<uint8_t>(highlight_ * 235.0f + 0.5f);
    ctx.fill_rounded_rect(r, radius, gfx::Color::rgba(th.accent.r, th.accent.g, th.accent.b, fill_a));
    ctx.stroke_rounded_rect(r, radius, 2,
                            gfx::Color::rgba(th.accent.r, th.accent.g, th.accent.b, stroke_a));
}

/* ---------------- SettingCard ---------------- */

SettingCard::SettingCard(const char *icon, const char *title, const char *subtitle)
    : icon_(icon ? icon : ""),
      title_(title ? title : ""),
      subtitle_(subtitle ? subtitle : ""),
      trailing_(nullptr) {}

void SettingCard::set_icon(const char *icon) {
    icon_ = icon ? icon : "";
    invalidate();
}

void SettingCard::set_title(const char *title) {
    title_ = title ? title : "";
    invalidate();
}

void SettingCard::set_subtitle(const char *subtitle) {
    subtitle_ = subtitle ? subtitle : "";
    invalidate_layout();
    invalidate();
}

void SettingCard::set_trailing(ui::Widget *control) {
    if (trailing_) {
        remove_child(trailing_);
        delete trailing_;
        trailing_ = nullptr;
    }
    trailing_ = control;
    if (trailing_) {
        add_child(trailing_);
    }
    invalidate_layout();
    invalidate();
}

ui::Size SettingCard::measure(ui::Size available) {
    int32_t ctrl_h = 0;
    if (trailing_ && trailing_->visible()) {
        ui::Size cs = trailing_->measure(ui::Size{ui::max(0, available.w / 2), available.h});
        ctrl_h = cs.h;
    }
    int32_t text_h = subtitle_.empty() ? 22 : 40;
    float ts = ui::fonts().text_scale();
    text_h = static_cast<int32_t>(static_cast<float>(text_h) * ts + 0.5f);
    int32_t min_h = subtitle_.empty() ? 54 : 64;
    int32_t h = ui::max(min_h, ui::max(text_h + 22, ctrl_h + 20));
    measured_size_ = apply_constraints(ui::Size{available.w, h});
    return measured_size_;
}

void SettingCard::arrange(gfx::Rect bounds) {
    Widget::arrange(bounds);
    if (trailing_ && trailing_->visible()) {
        int32_t max_w = ui::max(40, bounds.w / 2);
        ui::Size cs = trailing_->measure(ui::Size{max_w, ui::max(0, bounds.h - 16)});
        int32_t cw = ui::min(cs.w, max_w);
        int32_t ch = ui::min(cs.h, ui::max(0, bounds.h - 12));
        int32_t cx = bounds.x + bounds.w - 16 - cw;
        int32_t cy = bounds.y + (bounds.h - ch) / 2;
        trailing_->arrange(gfx::Rect{cx, cy, cw, ch});
    }
}

void SettingCard::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    ctx.fill_rounded_rect(bounds_, th.radius_card, th.card_bg);
    ctx.stroke_rounded_rect(bounds_, th.radius_card, th.border_width, th.ctrl_border);

    int32_t tx = bounds_.x + 16;
    if (!icon_.empty()) {
        paint_icon_badge(ctx, icon_, tx, bounds_.y + (bounds_.h - 34) / 2, th);
        tx += 46;
    }

    int32_t right_limit = (trailing_ && trailing_->visible())
                              ? (trailing_->bounds().x - 14)
                              : (bounds_.x + bounds_.w - 16);
    int32_t text_w = ui::max(0, right_limit - tx);

    const gfx::Font *ft = ui::fonts().get(ui::FontRole::SemiBold, 14u, ctx.scale_120());
    const gfx::Font *fs = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());
    int32_t lh_t = ft ? ui::phys_to_logical(ft->line_height(), ctx.scale_120()) : 18;
    int32_t lh_s = fs ? ui::phys_to_logical(fs->line_height(), ctx.scale_120()) : 15;

    if (text_w > 0 && ctx.push_clip(gfx::Rect{tx, bounds_.y + 4, text_w, ui::max(0, bounds_.h - 8)})) {
        if (subtitle_.empty()) {
            if (ft && ft->valid()) {
                ctx.draw_text(*ft, tx, bounds_.y + (bounds_.h - lh_t) / 2, title_.c_str(),
                              th.text_primary);
            }
        } else {
            int32_t block_h = lh_t + 3 + lh_s;
            int32_t top_y = bounds_.y + (bounds_.h - block_h) / 2;
            if (ft && ft->valid()) {
                ctx.draw_text(*ft, tx, top_y, title_.c_str(), th.text_primary);
            }
            if (fs && fs->valid()) {
                ctx.draw_text(*fs, tx, top_y + lh_t + 3, subtitle_.c_str(), th.text_secondary);
            }
        }
        ctx.pop_clip();
    }

    paint_children(ctx);
    paint_highlight_ring(ctx, bounds_, th.radius_card);
}

/* ---------------- ActionRow ---------------- */

ActionRow::ActionRow(const char *icon, const char *title, const char *subtitle)
    : icon_(icon ? icon : ""),
      title_(title ? title : ""),
      subtitle_(subtitle ? subtitle : ""),
      value_tone_(PillTone::Neutral),
      show_chevron_(true),
      pressed_(false) {
    focusable_ = true;
}

void ActionRow::set_icon(const char *icon) {
    icon_ = icon ? icon : "";
    invalidate();
}

void ActionRow::set_title(const char *title) {
    title_ = title ? title : "";
    set_accessible_name(title_.c_str());
    invalidate();
}

void ActionRow::set_subtitle(const char *subtitle) {
    subtitle_ = subtitle ? subtitle : "";
    invalidate_layout();
    invalidate();
}

void ActionRow::set_value_text(const char *text, PillTone tone) {
    value_text_ = text ? text : "";
    value_tone_ = tone;
    invalidate();
}

void ActionRow::set_show_chevron(bool show) {
    show_chevron_ = show;
    invalidate();
}

void ActionRow::activate() {
    if (effectively_enabled() && on_click) {
        on_click();
    }
}

ui::Size ActionRow::measure(ui::Size available) {
    float ts = ui::fonts().text_scale();
    int32_t base_h = subtitle_.empty() ? 54 : 64;
    int32_t h = ui::max(base_h, static_cast<int32_t>(static_cast<float>(base_h) * ts + 0.5f));
    measured_size_ = apply_constraints(ui::Size{available.w, h});
    return measured_size_;
}

void ActionRow::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    gfx::Color bg = th.card_bg;
    if (!effectively_enabled()) {
        bg = th.ctrl_disabled;
    } else if (pressed_) {
        bg = th.ctrl_pressed;
    } else if (hovered_) {
        bg = th.ctrl_hover;
    }
    ctx.fill_rounded_rect(bounds_, th.radius_card, bg);
    ctx.stroke_rounded_rect(bounds_, th.radius_card, th.border_width, th.ctrl_border);

    int32_t tx = bounds_.x + 16;
    if (!icon_.empty()) {
        paint_icon_badge(ctx, icon_, tx, bounds_.y + (bounds_.h - 34) / 2, th);
        tx += 46;
    }

    int32_t right_x = bounds_.x + bounds_.w - 16;
    if (show_chevron_) {
        ui::icons().draw(ctx, "chevron-right", right_x - 16, bounds_.y + (bounds_.h - 16) / 2, 16,
                         th.text_secondary);
        right_x -= 24;
    }

    if (!value_text_.empty()) {
        int32_t pw = measure_pill_width(value_text_.c_str(), false, false);
        int32_t ph = 22;
        gfx::Rect pr{right_x - pw, bounds_.y + (bounds_.h - ph) / 2, pw, ph};
        paint_inline_pill(ctx, pr, value_text_.c_str(), value_tone_, false, false, th);
        right_x = pr.x - 10;
    }

    const gfx::Font *ft = ui::fonts().get(ui::FontRole::SemiBold, 14u, ctx.scale_120());
    const gfx::Font *fs = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());
    int32_t lh_t = ft ? ui::phys_to_logical(ft->line_height(), ctx.scale_120()) : 18;
    int32_t lh_s = fs ? ui::phys_to_logical(fs->line_height(), ctx.scale_120()) : 15;
    int32_t text_w = ui::max(0, right_x - tx);

    if (text_w > 0 && ctx.push_clip(gfx::Rect{tx, bounds_.y + 4, text_w, ui::max(0, bounds_.h - 8)})) {
        if (subtitle_.empty()) {
            if (ft && ft->valid()) {
                ctx.draw_text(*ft, tx, bounds_.y + (bounds_.h - lh_t) / 2, title_.c_str(),
                              th.text_primary);
            }
        } else {
            int32_t block_h = lh_t + 3 + lh_s;
            int32_t top_y = bounds_.y + (bounds_.h - block_h) / 2;
            if (ft && ft->valid()) {
                ctx.draw_text(*ft, tx, top_y, title_.c_str(), th.text_primary);
            }
            if (fs && fs->valid()) {
                ctx.draw_text(*fs, tx, top_y + lh_t + 3, subtitle_.c_str(), th.text_secondary);
            }
        }
        ctx.pop_clip();
    }

    paint_highlight_ring(ctx, bounds_, th.radius_card);
    if (focus_visible_) {
        ui::draw_focus_indicator(ctx, bounds_, th.radius_card);
    }
}

bool ActionRow::on_pointer(const ui::PointerEvent &ev) {
    if (!effectively_enabled()) {
        return false;
    }
    if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left) {
        pressed_ = true;
        invalidate();
        return true;
    }
    if (ev.kind == ui::PointerEventKind::Up && ev.button == ui::MouseButton::Left) {
        bool was = pressed_;
        pressed_ = false;
        invalidate();
        if (was && pt_in_rect(bounds_, ev.x, ev.y)) {
            activate();
        }
        return true;
    }
    return false;
}

bool ActionRow::on_key(const ui::KeyEvent &ev) {
    if (!effectively_enabled() || ev.kind != ui::KeyEventKind::Down) {
        return false;
    }
    if (ev.keycode == KEY_ENTER || ev.keycode == KEY_KPENTER || ev.keycode == KEY_SPACE) {
        activate();
        return true;
    }
    return false;
}

void ActionRow::on_hover_changed(bool hovered) {
    if (!hovered) {
        pressed_ = false;
    }
    invalidate();
}

/* ---------------- ExpanderCard ---------------- */

ExpanderCard::ExpanderCard(const char *icon, const char *title, const char *subtitle)
    : icon_(icon ? icon : ""),
      title_(title ? title : ""),
      subtitle_(subtitle ? subtitle : ""),
      summary_tone_(PillTone::Neutral),
      expanded_(false),
      header_hovered_(false),
      header_pressed_(false),
      header_ctrl_(nullptr),
      body_(new ui::Column()) {
    focusable_ = true;
    body_->set_padding(ui::Insets{12, 16, 14, 16});
    body_->set_gap(8);
    body_->set_cross_align(ui::Align::Stretch);
    body_->set_visible(false);
    add_child(body_);
}

void ExpanderCard::set_icon(const char *icon) {
    icon_ = icon ? icon : "";
    invalidate();
}

void ExpanderCard::set_title(const char *title) {
    title_ = title ? title : "";
    set_accessible_name(title_.c_str());
    invalidate();
}

void ExpanderCard::set_subtitle(const char *subtitle) {
    subtitle_ = subtitle ? subtitle : "";
    invalidate_layout();
    invalidate();
}

void ExpanderCard::set_summary_pill(const char *text, PillTone tone) {
    summary_text_ = text ? text : "";
    summary_tone_ = tone;
    invalidate();
}

void ExpanderCard::set_expanded(bool expanded) {
    if (expanded_ == expanded) {
        return;
    }
    expanded_ = expanded;
    body_->set_visible(expanded_);
    invalidate_layout();
    invalidate();
    if (on_toggle) {
        on_toggle(expanded_);
    }
}

void ExpanderCard::set_header_control(ui::Widget *ctrl) {
    if (header_ctrl_) {
        remove_child(header_ctrl_);
        delete header_ctrl_;
        header_ctrl_ = nullptr;
    }
    header_ctrl_ = ctrl;
    if (header_ctrl_) {
        add_child(header_ctrl_);
    }
    invalidate_layout();
    invalidate();
}

int32_t ExpanderCard::header_height() const {
    float ts = ui::fonts().text_scale();
    int32_t base = subtitle_.empty() ? 54 : HEADER_MIN_H;
    return ui::max(base, static_cast<int32_t>(static_cast<float>(base) * ts + 0.5f));
}

ui::Size ExpanderCard::measure(ui::Size available) {
    int32_t hh = header_height();
    if (header_ctrl_ && header_ctrl_->visible()) {
        ui::Size cs = header_ctrl_->measure(ui::Size{ui::max(0, available.w / 2), hh});
        hh = ui::max(hh, cs.h + 18);
    }
    int32_t total_h = hh;
    if (expanded_ && body_) {
        ui::Size bs = body_->measure(ui::Size{available.w, ui::max(0, available.h - hh)});
        total_h += 1 + bs.h;
    }
    measured_size_ = apply_constraints(ui::Size{available.w, total_h});
    return measured_size_;
}

void ExpanderCard::arrange(gfx::Rect bounds) {
    Widget::arrange(bounds);
    int32_t hh = header_height();
    if (header_ctrl_ && header_ctrl_->visible()) {
        int32_t max_w = ui::max(40, bounds.w / 2);
        ui::Size cs = header_ctrl_->measure(ui::Size{max_w, ui::max(0, hh - 14)});
        int32_t cw = ui::min(cs.w, max_w);
        int32_t ch = ui::min(cs.h, ui::max(0, hh - 10));
        int32_t cx = bounds.x + bounds.w - 42 - cw;
        int32_t cy = bounds.y + (hh - ch) / 2;
        header_ctrl_->arrange(gfx::Rect{cx, cy, cw, ch});
    }
    if (expanded_ && body_) {
        body_->arrange(gfx::Rect{bounds.x, bounds.y + hh + 1, bounds.w,
                                 ui::max(0, bounds.h - hh - 1)});
    }
}

void ExpanderCard::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    int32_t hh = header_height();

    ctx.fill_rounded_rect(bounds_, th.radius_card, th.card_bg);

    /* Subtle hover/press highlight on header area only. */
    gfx::Rect hdr{bounds_.x + 1, bounds_.y + 1, ui::max(0, bounds_.w - 2),
                  ui::max(0, hh - 1)};
    if (header_pressed_) {
        ctx.fill_rounded_rect(hdr, ui::max(0, th.radius_card - 1), th.ctrl_pressed);
    } else if (header_hovered_) {
        ctx.fill_rounded_rect(hdr, ui::max(0, th.radius_card - 1), th.ctrl_hover);
    }

    if (expanded_) {
        gfx::Rect body_bg{bounds_.x + 1, bounds_.y + hh + 1, ui::max(0, bounds_.w - 2),
                          ui::max(0, bounds_.h - hh - 2)};
        if (body_bg.h > 0) {
            ctx.fill_rounded_rect(body_bg, ui::max(0, th.radius_card - 1), th.card_bg_secondary);
        }
        ctx.fill_rect(gfx::Rect{bounds_.x + 1, bounds_.y + hh, ui::max(0, bounds_.w - 2), 1},
                      th.divider);
    }

    ctx.stroke_rounded_rect(bounds_, th.radius_card, th.border_width, th.ctrl_border);

    int32_t tx = bounds_.x + 16;
    if (!icon_.empty()) {
        paint_icon_badge(ctx, icon_, tx, bounds_.y + (hh - 34) / 2, th);
        tx += 46;
    }

    /* Expand/collapse chevron on far right of header. */
    int32_t right_x = bounds_.x + bounds_.w - 16;
    ui::icons().draw(ctx, expanded_ ? "chevron-down" : "chevron-right", right_x - 16,
                     bounds_.y + (hh - 16) / 2, 16, th.text_secondary);
    right_x -= 26;

    if (header_ctrl_ && header_ctrl_->visible()) {
        right_x = header_ctrl_->bounds().x - 10;
    }

    if (!summary_text_.empty()) {
        int32_t pw = measure_pill_width(summary_text_.c_str(), false, false);
        int32_t ph = 22;
        gfx::Rect pr{right_x - pw, bounds_.y + (hh - ph) / 2, pw, ph};
        paint_inline_pill(ctx, pr, summary_text_.c_str(), summary_tone_, false, false, th);
        right_x = pr.x - 10;
    }

    const gfx::Font *ft = ui::fonts().get(ui::FontRole::SemiBold, 14u, ctx.scale_120());
    const gfx::Font *fs = ui::fonts().get(ui::FontRole::Regular, 12u, ctx.scale_120());
    int32_t lh_t = ft ? ui::phys_to_logical(ft->line_height(), ctx.scale_120()) : 18;
    int32_t lh_s = fs ? ui::phys_to_logical(fs->line_height(), ctx.scale_120()) : 15;
    int32_t text_w = ui::max(0, right_x - tx);

    if (text_w > 0 && ctx.push_clip(gfx::Rect{tx, bounds_.y + 4, text_w, ui::max(0, hh - 8)})) {
        if (subtitle_.empty()) {
            if (ft && ft->valid()) {
                ctx.draw_text(*ft, tx, bounds_.y + (hh - lh_t) / 2, title_.c_str(),
                              th.text_primary);
            }
        } else {
            int32_t block_h = lh_t + 3 + lh_s;
            int32_t top_y = bounds_.y + (hh - block_h) / 2;
            if (ft && ft->valid()) {
                ctx.draw_text(*ft, tx, top_y, title_.c_str(), th.text_primary);
            }
            if (fs && fs->valid()) {
                ctx.draw_text(*fs, tx, top_y + lh_t + 3, subtitle_.c_str(), th.text_secondary);
            }
        }
        ctx.pop_clip();
    }

    paint_children(ctx);
    paint_highlight_ring(ctx, bounds_, th.radius_card);
    if (focus_visible_) {
        ui::draw_focus_indicator(ctx, gfx::Rect{bounds_.x, bounds_.y, bounds_.w, hh},
                                 th.radius_card);
    }
}

ui::Widget *ExpanderCard::hit_test(int32_t x, int32_t y) {
    if (!visible_ || !pt_in_rect(bounds_, x, y)) {
        return nullptr;
    }
    /* Let interactive header control or expanded body children receive events directly. */
    if (header_ctrl_ && header_ctrl_->visible()) {
        if (ui::Widget *hit = header_ctrl_->hit_test(x, y)) {
            return hit;
        }
    }
    if (expanded_ && body_ && body_->visible()) {
        if (ui::Widget *hit = body_->hit_test(x, y)) {
            return hit;
        }
    }
    return this;
}

bool ExpanderCard::on_pointer(const ui::PointerEvent &ev) {
    if (!effectively_enabled()) {
        return false;
    }
    int32_t hh = header_height();
    bool in_hdr = pt_in_rect(gfx::Rect{bounds_.x, bounds_.y, bounds_.w, hh}, ev.x, ev.y);
    if (ev.kind == ui::PointerEventKind::Motion || ev.kind == ui::PointerEventKind::Enter) {
        if (header_hovered_ != in_hdr) {
            header_hovered_ = in_hdr;
            invalidate();
        }
        return false;
    }
    if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left && in_hdr) {
        header_pressed_ = true;
        invalidate();
        return true;
    }
    if (ev.kind == ui::PointerEventKind::Up && ev.button == ui::MouseButton::Left) {
        bool was = header_pressed_;
        header_pressed_ = false;
        invalidate();
        if (was && in_hdr) {
            toggle();
        }
        return was;
    }
    return false;
}

bool ExpanderCard::on_key(const ui::KeyEvent &ev) {
    if (!effectively_enabled() || ev.kind != ui::KeyEventKind::Down) {
        return false;
    }
    if (ev.keycode == KEY_ENTER || ev.keycode == KEY_KPENTER || ev.keycode == KEY_SPACE) {
        toggle();
        return true;
    }
    return false;
}

void ExpanderCard::on_hover_changed(bool hovered) {
    if (!hovered) {
        header_hovered_ = false;
        header_pressed_ = false;
        invalidate();
    }
}

void ExpanderCard::ensure_child_visible(gfx::Rect) {
    if (!expanded_) {
        set_expanded(true);
    }
}

/* ---------------- ToastBanner ---------------- */

ToastBanner::ToastBanner()
    : shown_(false),
      is_error_(false),
      undo_rect_{0, 0, 0, 0},
      close_rect_{0, 0, 0, 0},
      hover_undo_(false),
      hover_close_(false),
      focus_slot_(1) {
    set_visible(false);
    set_focusable(false);
}

void ToastBanner::show(const char *message, bool is_error, ui::Callback<void()> undo_cb) {
    message_ = message ? message : "";
    is_error_ = is_error;
    undo_cb_ = ui::move(undo_cb);
    shown_ = !message_.empty();
    hover_undo_ = false;
    hover_close_ = false;
    focus_slot_ = undo_cb_ ? 0 : 1;
    set_visible(shown_);
    set_focusable(shown_);
    set_accessible_name(message_.c_str());
    compute_button_rects();
    invalidate_layout();
    invalidate();
}

void ToastBanner::dismiss() {
    if (!shown_) {
        return;
    }
    shown_ = false;
    undo_cb_ = nullptr;
    hover_undo_ = false;
    hover_close_ = false;
    set_focusable(false);
    set_visible(false);
    invalidate_layout();
    if (on_dismissed) {
        on_dismissed();
    }
}

bool ToastBanner::trigger_undo() {
    if (!shown_ || !undo_cb_) {
        return false;
    }
    ui::Callback<void()> cb = ui::move(undo_cb_);
    dismiss();
    if (cb) {
        cb();
    }
    return true;
}

void ToastBanner::compute_button_rects() {
    if (!shown_ || bounds_.w <= 0 || bounds_.h <= 0) {
        undo_rect_ = gfx::Rect{0, 0, 0, 0};
        close_rect_ = gfx::Rect{0, 0, 0, 0};
        return;
    }
    close_rect_ = gfx::Rect{bounds_.x + bounds_.w - 34, bounds_.y + (bounds_.h - 24) / 2, 24, 24};
    if (undo_cb_) {
        const char *ul = tr("settings.card.undo");
        gfx::TextMetrics um = ui::fonts().measure(ui::FontRole::SemiBold, 12u, ul, strlen(ul));
        int32_t uw = ui::max(54, um.width + 18);
        undo_rect_ = gfx::Rect{close_rect_.x - uw - 6, bounds_.y + (bounds_.h - 26) / 2, uw, 26};
    } else {
        undo_rect_ = gfx::Rect{0, 0, 0, 0};
    }
}

ui::Size ToastBanner::measure(ui::Size available) {
    if (!shown_) {
        measured_size_ = ui::Size{0, 0};
        return measured_size_;
    }
    gfx::TextMetrics mm =
        ui::fonts().measure(ui::FontRole::Regular, 13u, message_.c_str(), message_.size());
    int32_t w = 14 + 18 + 10 + mm.width + 14 + 28;
    if (undo_cb_) {
        const char *ul = tr("settings.card.undo");
        gfx::TextMetrics um = ui::fonts().measure(ui::FontRole::SemiBold, 12u, ul, strlen(ul));
        w += ui::max(54, um.width + 18) + 8;
    }
    w = ui::clamp(w, 220, ui::max(220, available.w - 32));
    measured_size_ = apply_constraints(ui::Size{w, 42});
    return measured_size_;
}

void ToastBanner::arrange(gfx::Rect bounds) {
    Widget::arrange(bounds);
    compute_button_rects();
}

void ToastBanner::paint(ui::PaintContext &ctx) {
    if (!shown_) {
        return;
    }
    const ui::ThemeTokens &th = ui::active_theme();
    gfx::Rect phys = ctx.to_phys_rect(bounds_);
    int32_t rad = th.radius_overlay;
    ui::draw_elevation_shadow(ctx.canvas(), phys, ctx.to_phys(rad), ctx.to_phys(8));
    ui::draw_acrylic_surface(ctx.canvas(), phys, ctx.to_phys(rad), th);
    ctx.stroke_rounded_rect(bounds_, rad, th.border_width,
                            is_error_ ? th.danger : th.ctrl_border_strong);

    const char *ico = is_error_ ? "warning" : "check";
    gfx::Color ico_col = is_error_ ? th.danger : th.success;
    ui::icons().draw(ctx, ico, bounds_.x + 12, bounds_.y + (bounds_.h - 16) / 2, 16, ico_col);

    int32_t text_x = bounds_.x + 36;
    int32_t right_lim = (undo_rect_.w > 0 ? undo_rect_.x : close_rect_.x) - 8;
    const gfx::Font *f = ui::fonts().get(ui::FontRole::Regular, 13u, ctx.scale_120());
    if (f && f->valid() && right_lim > text_x) {
        int32_t lh = ui::phys_to_logical(f->line_height(), ctx.scale_120());
        if (ctx.push_clip(gfx::Rect{text_x, bounds_.y, right_lim - text_x, bounds_.h})) {
            ctx.draw_text(*f, text_x, bounds_.y + (bounds_.h - lh) / 2, message_.c_str(),
                          th.text_primary);
            ctx.pop_clip();
        }
    }

    if (undo_rect_.w > 0) {
        ctx.fill_rounded_rect(undo_rect_, th.radius_control,
                              hover_undo_ ? th.accent_hover : th.accent_subtle);
        const gfx::Font *fu = ui::fonts().get(ui::FontRole::SemiBold, 12u, ctx.scale_120());
        if (fu && fu->valid()) {
            const char *ul = tr("settings.card.undo");
            gfx::TextMetrics um = ui::fonts().measure(ui::FontRole::SemiBold, 12u, ul, strlen(ul));
            int32_t lh = ui::phys_to_logical(fu->line_height(), ctx.scale_120());
            ctx.draw_text(*fu, undo_rect_.x + (undo_rect_.w - um.width) / 2,
                          undo_rect_.y + (undo_rect_.h - lh) / 2, ul,
                          hover_undo_ ? th.text_on_accent : th.accent);
        }
    }

    if (hover_close_) {
        ctx.fill_rounded_rect(close_rect_, th.radius_control, th.ctrl_hover);
    }
    ui::icons().draw(ctx, "close", close_rect_.x + 5, close_rect_.y + 5, 14, th.text_secondary);

    if (focus_visible_) {
        gfx::Rect fr = (focus_slot_ == 0 && undo_rect_.w > 0) ? undo_rect_ : close_rect_;
        if (!fr.empty()) {
            ui::draw_focus_indicator(ctx, fr, th.radius_control);
        }
    }
}

bool ToastBanner::on_pointer(const ui::PointerEvent &ev) {
    if (!shown_) {
        return false;
    }
    if (ev.kind == ui::PointerEventKind::Motion || ev.kind == ui::PointerEventKind::Enter) {
        bool hu = undo_rect_.w > 0 && pt_in_rect(undo_rect_, ev.x, ev.y);
        bool hc = pt_in_rect(close_rect_, ev.x, ev.y);
        if (hu != hover_undo_ || hc != hover_close_) {
            hover_undo_ = hu;
            hover_close_ = hc;
            invalidate();
        }
        return true;
    }
    if (ev.kind == ui::PointerEventKind::Down && ev.button == ui::MouseButton::Left) {
        return true;
    }
    if (ev.kind == ui::PointerEventKind::Up && ev.button == ui::MouseButton::Left) {
        if (undo_rect_.w > 0 && pt_in_rect(undo_rect_, ev.x, ev.y)) {
            trigger_undo();
            return true;
        }
        if (pt_in_rect(close_rect_, ev.x, ev.y)) {
            dismiss();
            return true;
        }
        return true;
    }
    return false;
}

bool ToastBanner::on_key(const ui::KeyEvent &ev) {
    if (!shown_ || ev.kind != ui::KeyEventKind::Down) {
        return false;
    }
    if (ev.keycode == KEY_ESC) {
        dismiss();
        return true;
    }
    if ((ev.keycode == KEY_LEFT || ev.keycode == KEY_RIGHT) && undo_cb_) {
        focus_slot_ = (focus_slot_ == 0) ? 1 : 0;
        invalidate();
        return true;
    }
    if (ev.keycode == KEY_ENTER || ev.keycode == KEY_KPENTER || ev.keycode == KEY_SPACE) {
        if (focus_slot_ == 0 && undo_cb_) {
            trigger_undo();
        } else {
            dismiss();
        }
        return true;
    }
    return false;
}

void ToastBanner::on_focus_changed(bool focused) {
    if (focused) {
        focus_slot_ = undo_cb_ ? 0 : 1;
    }
    invalidate();
}

void ToastBanner::on_hover_changed(bool hovered) {
    if (!hovered) {
        hover_undo_ = false;
        hover_close_ = false;
        invalidate();
    }
}

} // namespace settings
