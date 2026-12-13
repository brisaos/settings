#ifndef BRISA_SETTINGS_UI_KIT_NAV_SHELL_HPP
#define BRISA_SETTINGS_UI_KIT_NAV_SHELL_HPP

#include "base.hpp"
#include "page_registry.hpp"
#include "search_index.hpp"
#include "widget.hpp"
#include "widgets.hpp"

#include <stdint.h>

namespace settings {

struct NavItem {
    ui::String id;
    ui::String icon;
    ui::String label;
    NavDot dot = NavDot::None;
};

/* Responsive Mica navigation rail (236 px full <-> 56 px compact icon rail). */
class NavSidebar : public ui::Widget {
  public:
    static constexpr int32_t FULL_WIDTH = 236;
    static constexpr int32_t COMPACT_WIDTH = 56;
    static constexpr int32_t COMPACT_BREAKPOINT = 720;

    NavSidebar();

    void set_items(const ui::Vec<NavItem> &items);
    void set_active_id(const char *id);
    const ui::String &active_id() const { return active_id_; }

    void set_compact(bool compact);
    bool is_compact() const { return compact_; }

    void set_sandboxed(bool sandboxed);
    bool is_sandboxed() const { return sandboxed_; }
    int32_t scroll_offset() const { return scroll_y_; }

    void refresh_locale();

    ui::Size measure(ui::Size available) override;
    void arrange(gfx::Rect bounds) override;
    void paint(ui::PaintContext &ctx) override;
    bool on_pointer(const ui::PointerEvent &ev) override;
    bool on_wheel(const ui::WheelEvent &ev) override;
    bool on_key(const ui::KeyEvent &ev) override;
    void on_hover_changed(bool hovered) override;

    ui::Callback<void(const char *page_id)> on_select_page;
    ui::Callback<void()> on_open_search;
    ui::Callback<void()> on_toggle_compact;

  private:
    void layout_rects();
    void clamp_scroll();
    void ensure_active_visible();
    int32_t active_index() const;
    int32_t item_at_point(int32_t x, int32_t y) const;

    ui::Vec<NavItem> items_;
    ui::Vec<gfx::Rect> item_rects_;
    ui::String active_id_;
    bool compact_;
    bool sandboxed_;

    gfx::Rect collapse_rect_;
    gfx::Rect search_rect_;
    gfx::Rect list_rect_;
    gfx::Rect sandbox_rect_;

    int32_t hovered_idx_;
    bool hovered_collapse_;
    bool hovered_search_;
    int32_t scroll_y_;
    int32_t content_h_;
};

/* Sticky top content bar: Back/Forward history, clickable Breadcrumbs, quick Theme & Refresh. */
class HeaderBar : public ui::Widget {
  public:
    static constexpr int32_t HEIGHT = 56;

    HeaderBar();

    void set_nav_enabled(bool can_back, bool can_forward);
    void set_breadcrumbs(const char *root_title, const char *sub_title = nullptr);
    void set_subtitle(const char *subtitle);

    ui::Size measure(ui::Size available) override;
    void arrange(gfx::Rect bounds) override;
    void paint(ui::PaintContext &ctx) override;
    bool on_pointer(const ui::PointerEvent &ev) override;
    bool on_key(const ui::KeyEvent &ev) override;
    void on_focus_changed(bool focused) override;
    void on_hover_changed(bool hovered) override;

    ui::Callback<void()> on_back;
    ui::Callback<void()> on_forward;
    ui::Callback<void()> on_crumb_root;
    ui::Callback<void()> on_refresh;
    ui::Callback<void()> on_toggle_theme;
    ui::Callback<void()> on_open_search;

  private:
    void layout_rects();
    bool slot_enabled(int32_t slot) const;
    void move_focus_slot(int32_t delta);
    void activate_focused_slot();
    gfx::Rect slot_rect(int32_t slot) const;

    bool can_back_;
    bool can_forward_;
    ui::String root_title_;
    ui::String sub_title_;
    ui::String subtitle_;

    gfx::Rect back_rect_;
    gfx::Rect fwd_rect_;
    gfx::Rect crumb_root_rect_;
    gfx::Rect theme_rect_;
    gfx::Rect refresh_rect_;

    bool hover_back_;
    bool hover_fwd_;
    bool hover_crumb_;
    bool hover_theme_;
    bool hover_refresh_;
    int32_t focus_slot_;
};

/* Modal Acrylic Ctrl+K universal search palette with live values and instant jump-to-setting. */
class SearchPalette : public ui::Widget {
  public:
    static constexpr size_t MAX_VISIBLE_RESULTS = 7;
    static constexpr size_t MAX_QUERY_RESULTS = 32;

    SearchPalette();
    ~SearchPalette() override;

    void set_index(const SearchIndex *index) { index_ = index; }

    void open(ui::WidgetHost *host);
    void close();
    bool is_open() const { return open_; }

    void set_query(const char *text);
    size_t result_count() const { return hits_.size(); }
    int32_t selected_index() const { return selected_idx_; }

    ui::Size measure(ui::Size available) override;
    void arrange(gfx::Rect bounds) override;
    void paint(ui::PaintContext &ctx) override;
    ui::Widget *hit_test(int32_t x, int32_t y) override;
    bool on_pointer(const ui::PointerEvent &ev) override;
    bool on_wheel(const ui::WheelEvent &ev) override;
    bool on_key(const ui::KeyEvent &ev) override;

    ui::Callback<void(const char *page_id, const char *setting_id)> on_select_result;
    ui::Callback<void()> on_closed;

  private:
    void run_query(const char *text);
    void move_selection(int32_t delta);
    void ensure_selection_visible();
    void commit_selected();
    void layout_panel();
    int32_t row_at_point(int32_t x, int32_t y) const;

    const SearchIndex *index_;
    ui::WidgetHost *open_host_;
    ui::TextBox *input_;
    bool open_;
    bool suppress_change_;

    ui::Vec<SearchHit> hits_;
    int32_t selected_idx_;
    int32_t hovered_idx_;
    int32_t scroll_offset_;
    bool hover_esc_;

    gfx::Rect panel_rect_;
    gfx::Rect esc_rect_;
    gfx::Rect list_rect_;
    ui::Vec<gfx::Rect> row_rects_;
};

} // namespace settings

#endif
