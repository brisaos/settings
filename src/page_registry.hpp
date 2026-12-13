#ifndef BRISA_SETTINGS_PAGE_REGISTRY_HPP
#define BRISA_SETTINGS_PAGE_REGISTRY_HPP

#include "base.hpp"
#include "config_store.hpp"
#include "search_index.hpp"
#include "widget.hpp"

#include <stddef.h>
#include <stdint.h>

struct wl_display;
namespace ui {
class EventLoop;
class Window;
}

namespace settings {

enum class NavDot : uint8_t {
    None = 0,
    Accent = 1,
    Success = 2,
    Warning = 3,
    Danger = 4,
};

/* Static descriptor for a settings page; is_available gates future-phase or hardware modules. */
struct PageMeta {
    const char *id = "";
    const char *icon = "settings";
    const char *title_en = "";
    const char *title_es = "";
    const char *subtitle_en = "";
    const char *subtitle_es = "";
    int32_t order = 100;
    bool (*is_available)() = nullptr;
};

/* Resolves localized page title/subtitle from .lang catalogs with PageMeta fallback. */
const char *page_title(const PageMeta &m);
const char *page_subtitle(const PageMeta &m);

/* Decoupled shell services injected into every SettingsPage. */
struct PageContext {
    ConfigStore *config = nullptr;
    ui::WidgetHost *host = nullptr;
    ui::EventLoop *loop = nullptr;
    struct wl_display *wl_display = nullptr;
    ui::Window *window = nullptr;
    ui::Callback<void(const char *page_id, const char *setting_id)> navigate_to;
    ui::Callback<void(const char *msg, bool is_error, ui::Callback<void()> undo_cb)> show_toast;
    ui::Callback<void()> on_theme_changed;
    ui::Callback<void()> on_locale_changed;
    ui::Callback<void()> on_a11y_changed;
    ui::Callback<void()> on_sidebar_changed;
};

/* Abstract modular page implemented by each Settings category. */
class SettingsPage {
  public:
    virtual ~SettingsPage() = default;

    virtual PageMeta meta() const = 0;

    /* Lazily builds and returns the page root widget (ownership transferred to caller). */
    virtual ui::Widget *build_view(PageContext &ctx) = 0;

    /* Lifecycle hooks: refresh data on enter, disarm any page timers on leave (~0% idle CPU). */
    virtual void on_enter() {}
    virtual void on_leave() {}
    virtual void on_refresh() {}

    /* Registers all searchable controls on this page into the universal SearchIndex. */
    virtual void register_search(SearchIndex &index) const { (void)index; }

    /* Returns the target widget for a setting_id so search jump can scroll & highlight it. */
    virtual ui::Widget *find_setting_widget(const char *setting_id) {
        (void)setting_id;
        return nullptr;
    }

    /* Updates the animated search-jump highlight strength [0..1] for setting_id (no RTTI). */
    virtual void set_setting_highlight(const char *setting_id, float strength) {
        (void)setting_id;
        (void)strength;
    }

    /* Updates localized labels when the interface language changes live. */
    virtual void refresh_locale() {}

    /* Optional subtle status indicator dot shown on the sidebar row. */
    virtual NavDot status_dot() const { return NavDot::None; }

    /* Optional second breadcrumb level for in-page drill-down views. */
    virtual ui::String subpage_title() const { return ui::String(); }
    virtual bool clear_subpage() { return false; }

    void set_search_config(const ConfigStore *cfg) { search_cfg_ = cfg; }
    const ConfigStore *search_config() const { return search_cfg_; }

  private:
    const ConfigStore *search_cfg_ = nullptr;
};

struct NavHistoryEntry {
    ui::String page_id;
    ui::String setting_id;
};

/* Owns all registered SettingsPages, filters unavailable modules, and manages Back/Forward stack. */
class PageRegistry {
  public:
    static constexpr size_t MAX_HISTORY = 64;

    PageRegistry() : history_pos_(-1) {}
    ~PageRegistry();

    PageRegistry(const PageRegistry &) = delete;
    PageRegistry &operator=(const PageRegistry &) = delete;

    /* Registers a page (takes ownership). Drops pages whose meta().is_available() returns false. */
    bool register_page(SettingsPage *page);

    size_t count() const { return pages_.size(); }
    SettingsPage *at(size_t index) const { return index < pages_.size() ? pages_[index] : nullptr; }
    SettingsPage *find(const char *id) const;
    int32_t index_of(const char *id) const;

    /* Populates index with entries from every registered page. */
    void rebuild_search_index(SearchIndex &index, const ConfigStore *cfg = nullptr) const;

    /* History stack management. */
    bool navigate(const char *page_id, const char *setting_id = nullptr);
    bool can_go_back() const { return history_pos_ > 0; }
    bool can_go_forward() const {
        return history_pos_ >= 0 && static_cast<size_t>(history_pos_ + 1) < history_.size();
    }
    bool go_back();
    bool go_forward();

    const char *current_page_id() const;
    const char *current_setting_id() const;
    SettingsPage *current_page() const;

  private:
    ui::Vec<SettingsPage *> pages_;
    ui::Vec<NavHistoryEntry> history_;
    int32_t history_pos_;
};

} // namespace settings

#endif
