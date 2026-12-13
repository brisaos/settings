#include "settings_app.hpp"

#include "a11y.hpp"
#include "app.hpp"
#include "i18n_local.hpp"
#include "pages/core_pages.hpp"
#include "pages/stage2_pages.hpp"
#include "pages/stage3_pages.hpp"
#include "pages/stage4_pages.hpp"
#include "theme.hpp"

#include <linux/input-event-codes.h>
#include <string.h>

namespace settings {

/* ---------------- ContentOverlayHost ---------------- */

ContentOverlayHost::ContentOverlayHost(ui::ScrollView *scroll, ToastBanner *toast)
    : scroll_(scroll), toast_(toast) {
    if (scroll_) {
        add_child(scroll_);
    }
    if (toast_) {
        add_child(toast_);
    }
}

ui::Size ContentOverlayHost::measure(ui::Size available) {
    if (scroll_) {
        scroll_->measure(available);
    }
    if (toast_ && toast_->visible()) {
        toast_->measure(available);
    }
    measured_size_ = apply_constraints(available);
    return measured_size_;
}

void ContentOverlayHost::arrange(gfx::Rect bounds) {
    bounds_ = bounds;
    layout_dirty_ = false;
    if (scroll_) {
        scroll_->arrange(bounds);
    }
    if (toast_ && toast_->visible()) {
        ui::Size ts = toast_->measure(ui::Size{bounds.w, bounds.h});
        int32_t tx = bounds.x + (bounds.w - ts.w) / 2;
        int32_t ty = bounds.y + bounds.h - ts.h - 16;
        toast_->arrange(gfx::Rect{tx, ty, ts.w, ts.h});
    }
}

void ContentOverlayHost::paint(ui::PaintContext &ctx) {
    const ui::ThemeTokens &th = ui::active_theme();
    ctx.fill_rect(bounds_, th.layer_bg);
    if (scroll_ && scroll_->visible()) {
        scroll_->paint(ctx);
    }
    if (toast_ && toast_->visible()) {
        toast_->paint(ctx);
    }
}

ui::Widget *ContentOverlayHost::hit_test(int32_t x, int32_t y) {
    if (!visible_ || bounds_.empty() || x < bounds_.x || y < bounds_.y ||
        x >= bounds_.x + bounds_.w || y >= bounds_.y + bounds_.h) {
        return nullptr;
    }
    if (toast_ && toast_->visible()) {
        if (ui::Widget *h = toast_->hit_test(x, y)) {
            return h;
        }
    }
    if (scroll_ && scroll_->visible()) {
        if (ui::Widget *h = scroll_->hit_test(x, y)) {
            return h;
        }
    }
    return this;
}

/* ---------------- SettingsApp ---------------- */

SettingsApp::SettingsApp()
    : loop_(nullptr),
      root_(nullptr),
      sidebar_(nullptr),
      header_(nullptr),
      scroll_(nullptr),
      stage_(nullptr),
      toast_(nullptr),
      content_host_(nullptr),
      active_page_(nullptr),
      active_view_(nullptr),
      highlight_anim_id_(0),
      highlight_page_(nullptr),
      toast_timer_id_(0),
      user_toggled_compact_(false),
      animations_enabled_(true),
      initialized_(false) {}

SettingsApp::~SettingsApp() {
    shutdown();
}

void SettingsApp::init(ui::EventLoop *loop, const char *initial_page) {
    if (initialized_) {
        return;
    }
    initialized_ = true;
    loop_ = loop;
    if (loop_) {
        animator_.attach_loop(loop_);
    }
    animator_.set_reduced_motion(!animations_enabled_ || ui::a11y().reduced_motion());

    /* Register modular pages (sorted by PageMeta::order). */
    register_stage1_pages(registry_);
    register_stage2_pages(registry_);
    register_stage3_pages(registry_);
    register_stage4_pages(registry_);
    registry_.rebuild_search_index(search_index_, &config_);
    for (size_t i = 0; i < registry_.count(); i++) {
        page_views_.push_back(nullptr);
    }

    /* Wire shared PageContext callbacks. */
    page_ctx_.config = &config_;
    page_ctx_.host = &host_;
    page_ctx_.loop = loop_;
    page_ctx_.navigate_to = [this](const char *pid, const char *sid) { navigate_to(pid, sid); };
    page_ctx_.show_toast = [this](const char *msg, bool err, ui::Callback<void()> undo) {
        show_toast(msg, err, ui::move(undo));
    };
    page_ctx_.on_theme_changed = [this]() { notify_theme_changed(); };
    page_ctx_.on_locale_changed = [this]() { notify_locale_changed(); };
    page_ctx_.on_a11y_changed = [this]() { notify_a11y_changed(); };
    page_ctx_.on_sidebar_changed = [this]() { sync_sidebar(); };

    /* Build root Fluent layout: [NavSidebar | Column(HeaderBar, ContentOverlayHost)]. */
    root_ = new MicaRoot();

    sidebar_ = new NavSidebar();
    sidebar_->set_sandboxed(config_.is_sandboxed());
    sidebar_->on_select_page = [this](const char *pid) { navigate_to(pid); };
    sidebar_->on_open_search = [this]() { open_search(); };
    sidebar_->on_toggle_compact = [this]() {
        user_toggled_compact_ = true;
        sidebar_->set_compact(!sidebar_->is_compact());
    };
    root_->add_child(sidebar_);

    auto *right_col = new ui::Column();
    right_col->set_flex(1.0f);
    right_col->set_cross_align(ui::Align::Stretch);

    header_ = new HeaderBar();
    header_->on_back = [this]() { go_back(); };
    header_->on_forward = [this]() { go_forward(); };
    header_->on_crumb_root = [this]() {
        if (active_page_ && active_page_->clear_subpage()) {
            sync_header();
        }
    };
    header_->on_refresh = [this]() {
        refresh_current_page();
        show_toast(tr("settings.common.refreshed_live_status"), false, nullptr);
    };
    header_->on_toggle_theme = [this]() {
        ui::ThemeMode cur = ui::active_theme_mode();
        ui::ThemeMode next =
            (cur == ui::ThemeMode::Dark) ? ui::ThemeMode::Light : ui::ThemeMode::Dark;
        if (ui::a11y().high_contrast()) {
            ui::a11y().set_high_contrast(false);
        }
        ui::set_theme(next);
        config_.set_string("appearance.theme", ConfigStore::theme_mode_name(next));
        config_.set_string("appearance.last_base_theme", ConfigStore::theme_mode_name(next));
        config_.save();
        notify_theme_changed();
    };
    right_col->add_child(header_);

    scroll_ = new ui::ScrollView();
    scroll_->set_scroll_enabled(false, true);
    stage_ = new ContentStage(840);
    scroll_->add_child(stage_);

    toast_ = new ToastBanner();
    toast_->on_dismissed = [this]() { cancel_toast_timer(); };

    content_host_ = new ContentOverlayHost(scroll_, toast_);
    content_host_->set_flex(1.0f);
    right_col->add_child(content_host_);

    root_->add_child(right_col);
    host_.set_root(root_, true);

    search_palette_.set_index(&search_index_);
    search_palette_.on_select_result = [this](const char *pid, const char *sid) {
        navigate_to(pid, sid);
    };

    sync_sidebar();

    const char *start_id = (initial_page && initial_page[0] && registry_.find(initial_page))
                               ? initial_page
                               : (registry_.count() > 0 ? registry_.at(0)->meta().id : nullptr);
    if (start_id) {
        navigate_to(start_id);
    }
}

void SettingsApp::shutdown() {
    if (!initialized_) {
        return;
    }
    initialized_ = false;
    cancel_highlight_pulse();
    cancel_toast_timer();
    search_palette_.close();

    if (active_page_) {
        active_page_->on_leave();
        active_page_ = nullptr;
    }
    detach_active_view();

    for (size_t i = 0; i < page_views_.size(); i++) {
        delete page_views_[i];
        page_views_[i] = nullptr;
    }
    page_views_.clear();

    host_.attach_window(nullptr);
    host_.set_root(nullptr, false); /* WidgetHost owns and deletes root_. */
    root_ = nullptr;
    sidebar_ = nullptr;
    header_ = nullptr;
    scroll_ = nullptr;
    stage_ = nullptr;
    toast_ = nullptr;
    content_host_ = nullptr;
}

void SettingsApp::detach_active_view() {
    if (stage_ && active_view_) {
        stage_->remove_child(active_view_);
        active_view_ = nullptr;
    }
}

void SettingsApp::cancel_highlight_pulse() {
    if (highlight_anim_id_ != 0) {
        animator_.cancel(highlight_anim_id_);
        highlight_anim_id_ = 0;
    }
    if (highlight_page_ && !highlight_setting_id_.empty()) {
        highlight_page_->set_setting_highlight(highlight_setting_id_.c_str(), 0.0f);
    }
    highlight_page_ = nullptr;
    highlight_setting_id_.clear();
}

void SettingsApp::start_highlight_pulse(SettingsPage *page, const char *setting_id) {
    cancel_highlight_pulse();
    if (!page || !setting_id || !setting_id[0]) {
        return;
    }
    ui::Widget *target = page->find_setting_widget(setting_id);
    if (!target) {
        return;
    }
    target->ensure_child_visible(target->bounds());
    for (ui::Widget *anc = target->parent(); anc; anc = anc->parent()) {
        anc->ensure_child_visible(target->bounds());
    }
    if (host_.root() && !host_.root()->bounds().empty()) {
        host_.layout(host_.root()->bounds().w, host_.root()->bounds().h);
    }
    if (scroll_ && !target->bounds().empty()) {
        scroll_->scroll_into_view(target->bounds());
    }
    highlight_page_ = page;
    highlight_setting_id_ = setting_id;
    page->set_setting_highlight(setting_id, 1.0f);

    if (loop_ && !animator_.reduced_motion()) {
        highlight_anim_id_ = animator_.start(
            1.0f, 0.0f, 1100u, ui::Ease::EaseOutCubic,
            [this](float v) {
                if (highlight_page_ && !highlight_setting_id_.empty()) {
                    highlight_page_->set_setting_highlight(highlight_setting_id_.c_str(), v);
                }
            },
            [this]() {
                highlight_anim_id_ = 0;
                if (highlight_page_ && !highlight_setting_id_.empty()) {
                    highlight_page_->set_setting_highlight(highlight_setting_id_.c_str(), 0.0f);
                }
                highlight_page_ = nullptr;
                highlight_setting_id_.clear();
            });
    }
}

void SettingsApp::cancel_toast_timer() {
    if (loop_ && toast_timer_id_ != 0) {
        loop_->cancel_timer(toast_timer_id_);
        toast_timer_id_ = 0;
    }
}

void SettingsApp::show_toast(const char *message, bool is_error, ui::Callback<void()> undo_cb) {
    if (!toast_) {
        return;
    }
    cancel_toast_timer();
    toast_->show(message, is_error, ui::move(undo_cb));
    if (content_host_) {
        content_host_->invalidate_layout();
    }
    if (loop_ && toast_->is_shown()) {
        toast_timer_id_ = loop_->add_timer(4200u, 0u, [this]() {
            toast_timer_id_ = 0;
            if (toast_) {
                toast_->dismiss();
            }
        });
    }
}

void SettingsApp::sync_sidebar() {
    if (!sidebar_) {
        return;
    }
    ui::Vec<NavItem> items;
    for (size_t i = 0; i < registry_.count(); i++) {
        SettingsPage *p = registry_.at(i);
        PageMeta m = p->meta();
        NavItem it;
        it.id = m.id;
        it.icon = m.icon ? m.icon : "settings";
        it.label = page_title(m);
        it.dot = p->status_dot();
        items.push_back(ui::move(it));
    }
    sidebar_->set_items(items);
    sidebar_->set_active_id(registry_.current_page_id());
    sidebar_->refresh_locale();
}

void SettingsApp::sync_header() {
    if (!header_) {
        return;
    }
    header_->set_nav_enabled(registry_.can_go_back(), registry_.can_go_forward());
    if (active_page_) {
        PageMeta m = active_page_->meta();
        const char *title = page_title(m);
        const char *sub = page_subtitle(m);
        ui::String subpage = active_page_->subpage_title();
        header_->set_breadcrumbs(title, subpage.empty() ? nullptr : subpage.c_str());
        header_->set_subtitle(sub);
    } else {
        header_->set_breadcrumbs(tr("settings.common.settings"));
        header_->set_subtitle("");
    }
}

void SettingsApp::mount_page_for_current(const char *highlight_setting_id) {
    SettingsPage *next = registry_.current_page();
    if (!next) {
        return;
    }
    int32_t idx = registry_.index_of(next->meta().id);
    if (idx < 0 || static_cast<size_t>(idx) >= page_views_.size()) {
        return;
    }

    if (active_page_ != next) {
        cancel_highlight_pulse();
        if (active_page_) {
            active_page_->on_leave();
        }
        detach_active_view();

        ui::Widget *view = page_views_[static_cast<size_t>(idx)];
        if (!view) {
            view = next->build_view(page_ctx_);
            page_views_[static_cast<size_t>(idx)] = view;
        }
        active_page_ = next;
        active_view_ = view;
        if (stage_ && active_view_) {
            stage_->add_child(active_view_);
            stage_->invalidate_layout();
        }
        if (scroll_) {
            scroll_->scroll_to(0, 0);
        }
        active_page_->on_enter();
    } else {
        active_page_->on_refresh();
    }

    if (sidebar_) {
        sidebar_->set_active_id(active_page_->meta().id);
    }
    sync_header();

    if (highlight_setting_id && highlight_setting_id[0]) {
        /* Ensure layout runs before scrolling target into view. */
        if (host_.root() && !host_.root()->bounds().empty()) {
            host_.layout(host_.root()->bounds().w, host_.root()->bounds().h);
        }
        start_highlight_pulse(active_page_, highlight_setting_id);
    }
}

bool SettingsApp::navigate_to(const char *page_id, const char *setting_id) {
    if (!registry_.navigate(page_id, setting_id)) {
        return false;
    }
    mount_page_for_current(setting_id);
    return true;
}

bool SettingsApp::go_back() {
    if (!registry_.go_back()) {
        return false;
    }
    mount_page_for_current(registry_.current_setting_id());
    return true;
}

bool SettingsApp::go_forward() {
    if (!registry_.go_forward()) {
        return false;
    }
    mount_page_for_current(registry_.current_setting_id());
    return true;
}

void SettingsApp::open_search() {
    if (search_palette_.is_open()) {
        search_palette_.close();
        return;
    }
    search_palette_.open(&host_);
}

void SettingsApp::refresh_current_page() {
    if (active_page_) {
        active_page_->on_refresh();
    }
    sync_sidebar();
    sync_header();
    host_.invalidate_all();
}

void SettingsApp::handle_resize(int32_t width, int32_t height) {
    if (sidebar_ && !user_toggled_compact_) {
        sidebar_->set_compact(width < NavSidebar::COMPACT_BREAKPOINT);
    }
    host_.layout(width, height);
}

bool SettingsApp::handle_global_key(const ui::KeyEvent &ev) {
    if (ev.kind != ui::KeyEventKind::Down) {
        return false;
    }
    bool ctrl = (ev.modifiers & ui::MOD_CTRL) != 0;
    bool alt = (ev.modifiers & ui::MOD_ALT) != 0;

    if ((alt && ev.keycode == KEY_F4) || (ctrl && ev.keycode == KEY_Q)) {
        if (on_request_quit) {
            on_request_quit();
        }
        return true;
    }
    if (ctrl && (ev.keycode == KEY_K || ev.keycode == KEY_F)) {
        open_search();
        return true;
    }
    if (search_palette_.is_open()) {
        return false; /* Let modal SearchPalette receive Esc, arrows, and typing. */
    }
    if (alt && ev.keycode == KEY_LEFT) {
        return go_back();
    }
    if (alt && ev.keycode == KEY_RIGHT) {
        return go_forward();
    }
    if ((ctrl && ev.keycode == KEY_R) || ev.keycode == KEY_F5) {
        refresh_current_page();
        show_toast(tr("settings.common.refreshed_live_status"), false, nullptr);
        return true;
    }
    if (ctrl && ev.keycode >= KEY_1 && ev.keycode <= KEY_9) {
        size_t idx = static_cast<size_t>(ev.keycode - KEY_1);
        if (idx < registry_.count()) {
            navigate_to(registry_.at(idx)->meta().id);
            return true;
        }
    }
    if (ctrl && ev.keycode == KEY_Z && toast_ && toast_->has_undo() && !host_.has_modal_overlay()) {
        return toast_->trigger_undo();
    }
    if (ev.keycode == KEY_ESC) {
        if (toast_ && toast_->is_shown()) {
            toast_->dismiss();
            return true;
        }
        if (active_page_ && active_page_->clear_subpage()) {
            sync_header();
            return true;
        }
    }
    return false;
}

void SettingsApp::notify_theme_changed() {
    for (size_t i = 0; i < registry_.count(); i++) {
        if (page_views_[i]) {
            registry_.at(i)->on_refresh();
        }
    }
    sync_sidebar();
    sync_header();
    host_.invalidate_all();
}

void SettingsApp::notify_locale_changed() {
    if (page_ctx_.window) {
        page_ctx_.window->set_title(tr("settings.common.app_title"));
    }
    registry_.rebuild_search_index(search_index_, &config_);
    for (size_t i = 0; i < registry_.count(); i++) {
        if (page_views_[i]) {
            registry_.at(i)->refresh_locale();
        }
    }
    sync_sidebar();
    sync_header();
    host_.invalidate_all();
}

void SettingsApp::notify_a11y_changed() {
    animator_.set_reduced_motion(!animations_enabled_ || ui::a11y().reduced_motion());
    for (size_t i = 0; i < registry_.count(); i++) {
        if (page_views_[i]) {
            registry_.at(i)->on_refresh();
        }
    }
    host_.mark_layout_dirty();
    host_.invalidate_all();
}

void SettingsApp::set_animations_enabled(bool enabled) {
    animations_enabled_ = enabled;
    animator_.set_reduced_motion(!animations_enabled_ || ui::a11y().reduced_motion());
}

} // namespace settings
