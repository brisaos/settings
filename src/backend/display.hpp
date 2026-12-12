#ifndef BRISA_SETTINGS_BACKEND_DISPLAY_HPP
#define BRISA_SETTINGS_BACKEND_DISPLAY_HPP

#include "base.hpp"
#include "config_store.hpp"

#include <stdint.h>

struct wl_display;

namespace settings {

struct MonitorInfo {
    uint32_t global_name = 0;
    ui::String name;
    ui::String description;
    ui::String make;
    ui::String model;

    int32_t logical_x = 0;
    int32_t logical_y = 0;
    int32_t logical_w = 0;
    int32_t logical_h = 0;

    int32_t mode_w = 0;
    int32_t mode_h = 0;
    int32_t refresh_mhz = 60000;
    int32_t phys_w_mm = 0;
    int32_t phys_h_mm = 0;
    int32_t scale = 1;
    int32_t transform = 0;
    bool primary = false;
};

struct DisplayPaths {
    const char *backlight_dir = "/sys/class/backlight";
};

struct BacklightState {
    bool available = false;
    bool writable = false;
    int32_t percent = 80;
    int32_t max_raw = 100;
    ui::String device_name;
    ui::String device_path;
};

/* Discovers live monitors via Wayland wl_output v4 + zxdg_output_manager_v1 v3. */
ui::Vec<MonitorInfo> collect_monitors_from_wayland(struct wl_display *display);

/* Builds a clean single-monitor fallback when no Wayland display is attached (e.g., tests). */
ui::Vec<MonitorInfo> fallback_monitors_for_window(int32_t logical_w, int32_t logical_h,
                                                  uint32_t scale_120);

/* Reads /sys/class/backlight or saved display.brightness (matching sys_controls.cpp). */
BacklightState collect_backlight_state(const ConfigStore *cfg = nullptr,
                                       const DisplayPaths &paths = DisplayPaths());

/* Applies brightness [5..100] to sysfs backlight (when live/writable) + ConfigStore/display.conf. */
bool apply_brightness_percent(int32_t percent, ConfigStore *cfg, BacklightState *state,
                              const DisplayPaths &paths = DisplayPaths());

/* Saves per-output preferred scale factor (%) into ConfigStore + runtime display.conf. */
bool save_display_scale_preference(ConfigStore *cfg, const char *output_name, int32_t scale_pct);

/* Sends a single-line control command to $XDG_RUNTIME_DIR/compositor-ctl.sock when not sandboxed. */
bool send_compositor_ctl(const ConfigStore *cfg, const char *cmd, ui::String *out_resp = nullptr,
                         const char *sock_override = nullptr);

} // namespace settings

#endif
