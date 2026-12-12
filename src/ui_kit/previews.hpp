#ifndef BRISA_SETTINGS_UI_KIT_PREVIEWS_HPP
#define BRISA_SETTINGS_UI_KIT_PREVIEWS_HPP

#include "backend/display.hpp"
#include "backend/personalization.hpp"
#include "base.hpp"
#include "image.hpp"
#include "widget.hpp"

#include <stdint.h>

namespace settings {

/* Miniature live desktop preview showing active wallpaper, theme, accent, taskbar, and window. */
class DesktopPreviewCard : public ui::Widget {
  public:
    DesktopPreviewCard();

    void set_wallpaper(const char *path, WallpaperMode mode, gfx::Color solid_color);
    void set_scale_text(const char *scale_badge);

    ui::Size measure(ui::Size available) override;
    void paint(ui::PaintContext &ctx) override;

  private:
    void rebuild_wallpaper_cache(ui::ThemeMode mode);

    ui::String wallpaper_path_;
    WallpaperMode mode_ = WallpaperMode::Fill;
    gfx::Color solid_color_ = gfx::Color::rgb(28, 72, 118);
    ui::String scale_badge_;

    gfx::Image cached_wp_;
    ui::ThemeMode cached_theme_ = ui::ThemeMode::Light;
    bool cache_dirty_ = true;
};

/* Curated Fluent accent swatches with keyboard navigation and live WCAG 2.1 AA/AAA readout. */
class AccentSwatchGrid : public ui::Widget {
  public:
    AccentSwatchGrid();

    void set_accent(gfx::Color accent);
    gfx::Color accent() const { return accent_; }
    void refresh_labels();

    ui::Size measure(ui::Size available) override;
    void paint(ui::PaintContext &ctx) override;
    bool on_pointer(const ui::PointerEvent &ev) override;
    bool on_key(const ui::KeyEvent &ev) override;
    void on_hover_changed(bool hovered) override;

    ui::Callback<void(gfx::Color)> on_select;

  private:
    int32_t swatch_at(int32_t x, int32_t y) const;
    gfx::Rect swatch_rect(size_t index) const;
    void set_hovered_idx(int32_t idx);

    gfx::Color accent_;
    int32_t hovered_idx_ = -1;
    int32_t focused_idx_ = 0;
};

/* Selectable gallery of installed & built-in wallpapers with cached SVG/PNG thumbnails. */
class WallpaperGallery : public ui::Widget {
  public:
    WallpaperGallery();

    void set_entries(const ui::Vec<WallpaperEntry> &entries);
    void set_selected_path(const char *path);
    size_t count() const { return items_.size(); }
    int32_t selected_index() const { return selected_idx_; }

    ui::Size measure(ui::Size available) override;
    void paint(ui::PaintContext &ctx) override;
    bool on_pointer(const ui::PointerEvent &ev) override;
    bool on_key(const ui::KeyEvent &ev) override;
    void on_hover_changed(bool hovered) override;

    ui::Callback<void(const WallpaperEntry &)> on_select;

  private:
    struct ItemSlot {
        WallpaperEntry entry;
        gfx::Image thumb;
        bool thumb_attempted = false;
    };

    int32_t cols_for_width(int32_t w) const;
    gfx::Rect tile_rect(size_t index, int32_t cols) const;
    int32_t hit_tile(int32_t x, int32_t y) const;
    void ensure_thumb(size_t index, ui::ThemeMode mode);

    ui::Vec<ItemSlot> items_;
    ui::String selected_path_;
    int32_t selected_idx_ = 0;
    int32_t hovered_idx_ = -1;
    ui::ThemeMode last_thumb_theme_ = ui::ThemeMode::Light;
};

/* Interactive scaled display arrangement map showing connected Wayland outputs. */
class MonitorMapWidget : public ui::Widget {
  public:
    MonitorMapWidget();

    void set_monitors(const ui::Vec<MonitorInfo> &monitors);
    void set_selected_index(int32_t index);
    int32_t selected_index() const { return selected_idx_; }
    size_t monitor_count() const { return monitors_.size(); }

    ui::Size measure(ui::Size available) override;
    void paint(ui::PaintContext &ctx) override;
    bool on_pointer(const ui::PointerEvent &ev) override;
    bool on_key(const ui::KeyEvent &ev) override;
    void on_hover_changed(bool hovered) override;

    ui::Callback<void(int32_t)> on_select;

  private:
    gfx::Rect monitor_rect(size_t index) const;
    int32_t hit_monitor(int32_t x, int32_t y) const;

    ui::Vec<MonitorInfo> monitors_;
    int32_t selected_idx_ = 0;
    int32_t hovered_idx_ = -1;
};

} // namespace settings

#endif
