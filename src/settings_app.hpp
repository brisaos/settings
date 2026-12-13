#ifndef BRISA_SETTINGS_APP_HPP
#define BRISA_SETTINGS_APP_HPP

#include "animation.hpp"
#include "base.hpp"
#include "config_store.hpp"
#include "layout.hpp"
#include "page_registry.hpp"
#include "search_index.hpp"
#include "ui_kit/nav_shell.hpp"
#include "ui_kit/setting_cards.hpp"
#include "widget.hpp"

#include <stdint.h>

namespace settings {

/* Hosts the full-bleed ScrollView and floats ToastBanner cleanly at bottom-center. */
class ContentOverlayHost : public ui::Widget {
  public:
    ContentOverlayHost(ui::ScrollView *scroll, ToastBanner *toast);

    ui::Size measure(ui::Size available) override;
    void arrange(gfx::Rect bounds) override;
    void paint(ui::PaintContext &ctx) override;
    ui::Widget *hit_test(int32_t x, int32_t y) override;

  private:
    ui::ScrollView *scroll_;
    ToastBanner *toast_;
};

/* Core headless-testable Brisa Settings application controller. */
class SettingsApp {
  public:
    SettingsApp();
    ~SettingsApp();

    SettingsApp(const SettingsApp &) = delete;
    SettingsApp &operator=(const SettingsApp &) = delete;

    /* Initializes config, pages, widget tree, and attaches optional EventLoop for animations. */
    void init(ui::EventLoop *loop = nullptr, const char *initial_page = nullptr);
    void shutdown();

    ConfigStore &config() { return config_; }
    const ConfigStore &config() const { return config_; }
    PageRegistry &registry() { return registry_; }
    const PageRegistry &registry() const { return registry_; }
    SearchIndex &search_index() { return search_index_; }
    ui::WidgetHost &host() { return host_; }
    ui::Animator &animator() { return animator_; }

    NavSidebar *sidebar() const { return sidebar_; }
    HeaderBar *header() const { return header_; }
    SearchPalette *search_palette() { return &search_palette_; }
    ToastBanner *toast() const { return toast_; }

    /* Navigation & search actions. */
    bool navigate_to(const char *page_id, const char *setting_id = nullptr);
    bool go_back();
    bool go_forward();
    void open_search();
    void refresh_current_page();

    /* Feedback toast with optional Undo callback and auto-dismiss timer. */
    void show_toast(const char *message, bool is_error = false,
                    ui::Callback<void()> undo_cb = nullptr);

    /* Updates responsive sidebar width on window resize. */
    void handle_resize(int32_t width, int32_t height);

    /* Handles global Settings keyboard shortcuts (Ctrl+K, Alt+Left/Right, Ctrl+1..9, etc.). */
    bool handle_global_key(const ui::KeyEvent &ev);

    /* Re-syncs theme, locale, or accessibility state across all pages and chrome. */
    void notify_theme_changed();
    void notify_locale_changed();
    void notify_a11y_changed();
    void sync_sidebar();

    void set_animations_enabled(bool enabled);
    void set_wayland_context(struct wl_display *dpy, ui::Window *win) {
        page_ctx_.wl_display = dpy;
        page_ctx_.window = win;
    }

    ui::Callback<void()> on_request_quit;

  private:
    void mount_page_for_current(const char *highlight_setting_id);
    void detach_active_view();
    void start_highlight_pulse(SettingsPage *page, const char *setting_id);
    void cancel_highlight_pulse();
    void cancel_toast_timer();
    void sync_header();

    ConfigStore config_;
    PageRegistry registry_;
    SearchIndex search_index_;
    PageContext page_ctx_;

    ui::EventLoop *loop_;
    ui::WidgetHost host_;
    ui::Animator animator_;

    MicaRoot *root_;
    NavSidebar *sidebar_;
    HeaderBar *header_;
    ui::ScrollView *scroll_;
    ContentStage *stage_;
    ToastBanner *toast_;
    ContentOverlayHost *content_host_;
    SearchPalette search_palette_;

    ui::Vec<ui::Widget *> page_views_;
    SettingsPage *active_page_;
    ui::Widget *active_view_;

    uint64_t highlight_anim_id_;
    SettingsPage *highlight_page_;
    ui::String highlight_setting_id_;

    uint64_t toast_timer_id_;
    bool user_toggled_compact_;
    bool animations_enabled_;
    bool initialized_;
};

} // namespace settings

#endif
