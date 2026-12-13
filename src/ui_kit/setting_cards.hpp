#ifndef BRISA_SETTINGS_UI_KIT_SETTING_CARDS_HPP
#define BRISA_SETTINGS_UI_KIT_SETTING_CARDS_HPP

#include "base.hpp"
#include "layout.hpp"
#include "theme.hpp"
#include "widget.hpp"

#include <stdint.h>

namespace settings {

/* Horizontal root container painted with the deterministic Windows 11 Mica backdrop. */
class MicaRoot : public ui::Row {
  public:
    MicaRoot();
    void paint(ui::PaintContext &ctx) override;
};

/* Centers a single content column up to max_content_width with responsive horizontal padding. */
class ContentStage : public ui::Widget {
  public:
    explicit ContentStage(int32_t max_content_width = 840);

    void set_max_content_width(int32_t w) {
        max_content_w_ = w > 240 ? w : 240;
        invalidate_layout();
    }

    ui::Size measure(ui::Size available) override;
    void arrange(gfx::Rect bounds) override;

  private:
    int32_t max_content_w_;
};

/* Section heading row above a group of SettingCards. */
class SectionHeader : public ui::Widget {
  public:
    explicit SectionHeader(const char *title = "", const char *right_note = "");

    void set_title(const char *title);
    void set_right_note(const char *note);

    ui::Size measure(ui::Size available) override;
    void paint(ui::PaintContext &ctx) override;

  private:
    ui::String title_;
    ui::String right_note_;
};

enum class PillTone : uint8_t {
    Neutral = 0,
    Accent = 1,
    Success = 2,
    Warning = 3,
    Danger = 4,
};

/* Compact semantic status or monospace telemetry capsule. */
class StatusPill : public ui::Widget {
  public:
    StatusPill(const char *text = "", PillTone tone = PillTone::Neutral, bool mono = false,
               bool show_dot = false);

    void set_text(const char *text);
    const ui::String &text() const { return text_; }
    void set_tone(PillTone tone);
    PillTone tone() const { return tone_; }
    void set_mono(bool mono);
    void set_show_dot(bool show_dot);

    ui::Size measure(ui::Size available) override;
    void paint(ui::PaintContext &ctx) override;

  private:
    ui::String text_;
    PillTone tone_;
    bool mono_;
    bool show_dot_;
};

/* Horizontal capacity / usage bar with title, right value text, and semantic color thresholds. */
class UsageBar : public ui::Widget {
  public:
    UsageBar(const char *label = "", float ratio = 0.0f, const char *value_text = "");

    void set_label(const char *label);
    void set_ratio(float ratio);
    float ratio() const { return ratio_; }
    void set_value_text(const char *text);
    void set_detail_text(const char *text);
    void set_custom_color(gfx::Color c);
    void clear_custom_color();

    ui::Size measure(ui::Size available) override;
    void paint(ui::PaintContext &ctx) override;

  private:
    ui::String label_;
    ui::String value_text_;
    ui::String detail_text_;
    float ratio_;
    bool has_custom_color_;
    gfx::Color custom_color_;
};

/* Interface mixin for settings cards that support search-jump highlight pulse animation. */
class HighlightCard : public ui::Widget {
  public:
    HighlightCard() : highlight_(0.0f) {}

    void set_highlight(float strength);
    float highlight() const { return highlight_; }

  protected:
    void paint_highlight_ring(ui::PaintContext &ctx, gfx::Rect r, int32_t radius) const;

    float highlight_;
};

/* Standard Fluent setting row: optional icon badge, title, subtitle, and right-aligned control. */
class SettingCard : public HighlightCard {
  public:
    SettingCard(const char *icon = "", const char *title = "", const char *subtitle = "");

    void set_icon(const char *icon);
    void set_title(const char *title);
    void set_subtitle(const char *subtitle);
    const ui::String &title() const { return title_; }
    const ui::String &subtitle() const { return subtitle_; }

    /* Sets the right-aligned trailing control widget (transfers ownership). */
    void set_trailing(ui::Widget *control);
    ui::Widget *trailing() const { return trailing_; }

    ui::Size measure(ui::Size available) override;
    void arrange(gfx::Rect bounds) override;
    void paint(ui::PaintContext &ctx) override;

  private:
    ui::String icon_;
    ui::String title_;
    ui::String subtitle_;
    ui::Widget *trailing_;
};

/* Clickable navigation / drill-down Fluent card with optional value pill and chevron. */
class ActionRow : public HighlightCard {
  public:
    ActionRow(const char *icon = "", const char *title = "", const char *subtitle = "");

    void set_icon(const char *icon);
    void set_title(const char *title);
    void set_subtitle(const char *subtitle);
    void set_value_text(const char *text, PillTone tone = PillTone::Neutral);
    void set_show_chevron(bool show);

    void activate();

    ui::Size measure(ui::Size available) override;
    void paint(ui::PaintContext &ctx) override;
    bool on_pointer(const ui::PointerEvent &ev) override;
    bool on_key(const ui::KeyEvent &ev) override;
    void on_hover_changed(bool hovered) override;

    ui::Callback<void()> on_click;

  private:
    ui::String icon_;
    ui::String title_;
    ui::String subtitle_;
    ui::String value_text_;
    PillTone value_tone_;
    bool show_chevron_;
    bool pressed_;
};

/* Collapsible Fluent card revealing an owned detail body in-place (zero hidden legacy dialogs). */
class ExpanderCard : public HighlightCard {
  public:
    ExpanderCard(const char *icon = "", const char *title = "", const char *subtitle = "");

    void set_icon(const char *icon);
    void set_title(const char *title);
    void set_subtitle(const char *subtitle);
    void set_summary_pill(const char *text, PillTone tone = PillTone::Neutral);

    void set_expanded(bool expanded);
    bool expanded() const { return expanded_; }
    void toggle() { set_expanded(!expanded_); }

    /* Optional control placed on the right side of the header (before chevron). */
    void set_header_control(ui::Widget *ctrl);
    ui::Widget *header_control() const { return header_ctrl_; }

    /* Returns the expandable body column where callers add detail rows/controls. */
    ui::Column *body() const { return body_; }

    ui::Size measure(ui::Size available) override;
    void arrange(gfx::Rect bounds) override;
    void paint(ui::PaintContext &ctx) override;
    ui::Widget *hit_test(int32_t x, int32_t y) override;
    bool on_pointer(const ui::PointerEvent &ev) override;
    bool on_key(const ui::KeyEvent &ev) override;
    void on_hover_changed(bool hovered) override;
    void ensure_child_visible(gfx::Rect child_rect) override;

    ui::Callback<void(bool expanded)> on_toggle;

  private:
    static constexpr int32_t HEADER_MIN_H = 60;

    int32_t header_height() const;

    ui::String icon_;
    ui::String title_;
    ui::String subtitle_;
    ui::String summary_text_;
    PillTone summary_tone_;
    bool expanded_;
    bool header_hovered_;
    bool header_pressed_;
    ui::Widget *header_ctrl_;
    ui::Column *body_;
};

/* Floating Acrylic feedback toast with semantic icon, optional Undo action, and dismiss button. */
class ToastBanner : public ui::Widget {
  public:
    ToastBanner();

    void show(const char *message, bool is_error = false, ui::Callback<void()> undo_cb = nullptr);
    void dismiss();
    bool is_shown() const { return shown_; }
    bool has_undo() const { return shown_ && static_cast<bool>(undo_cb_); }
    bool trigger_undo();
    const ui::String &message() const { return message_; }
    bool is_error() const { return is_error_; }

    ui::Size measure(ui::Size available) override;
    void arrange(gfx::Rect bounds) override;
    void paint(ui::PaintContext &ctx) override;
    bool on_pointer(const ui::PointerEvent &ev) override;
    bool on_key(const ui::KeyEvent &ev) override;
    void on_focus_changed(bool focused) override;
    void on_hover_changed(bool hovered) override;

    ui::Callback<void()> on_dismissed;

  private:
    void compute_button_rects();

    bool shown_;
    bool is_error_;
    ui::String message_;
    ui::Callback<void()> undo_cb_;
    gfx::Rect undo_rect_;
    gfx::Rect close_rect_;
    bool hover_undo_;
    bool hover_close_;
    int32_t focus_slot_;
};

} // namespace settings

#endif
