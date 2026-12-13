#ifndef BRISA_SETTINGS_CONFIG_STORE_HPP
#define BRISA_SETTINGS_CONFIG_STORE_HPP

#include "base.hpp"
#include "canvas.hpp"
#include "theme.hpp"

#include <stddef.h>
#include <stdint.h>

namespace settings {

/* Persistent INI key=value store (~/.config/brisa/settings.conf) with runtime sync & sandbox mode.
 * Designed as a clean seam for Phase 12.3 unified configuration storage.
 */
class ConfigStore {
  public:
    ConfigStore();

    /* Enables sandbox mode: routes config, runtime, and system path writes under dir. */
    void set_sandbox_dir(const char *dir);
    bool is_sandboxed() const { return !sandbox_dir_.empty(); }
    const ui::String &sandbox_dir() const { return sandbox_dir_; }

    /* Overrides persistent settings file or runtime mirror directory (also used by unit tests). */
    void set_config_path(const char *path) { config_path_ = path ? path : ""; }
    const ui::String &config_path() const { return config_path_; }
    void set_runtime_dir(const char *dir) { runtime_dir_ = dir ? dir : ""; }
    const ui::String &runtime_dir() const { return runtime_dir_; }

    /* Maps an absolute system path (e.g. "/etc/hostname") into the sandbox when sandboxed. */
    ui::String resolve_system_path(const char *abs_path) const;

    /* Creates parent directories for a file path (recursive mkdir -p). */
    static bool ensure_parent_dirs(const char *file_path);

    /* Atomically writes text to path via O_EXCL temp file + fsync + rename. */
    static bool write_file_atomic(const char *path, const char *content, size_t len,
                                  unsigned int mode = 0644);

    /* Returns true when running inside a real BrisaOS environment rather than host Wayland. */
    static bool is_brisa_os_runtime();

    /* Loads key=value entries from config_path_. Returns false if missing or unreadable. */
    bool load();

    /* Saves all entries atomically to config_path_ and mirrors to runtime_dir_. */
    bool save() const;

    void clear();
    size_t count() const { return entries_.size(); }
    bool has_key(const char *key) const;
    bool remove_key(const char *key);

    ui::String get_string(const char *key, const char *fallback = "") const;
    bool set_string(const char *key, const char *value);

    bool get_bool(const char *key, bool fallback = false) const;
    bool set_bool(const char *key, bool value);

    int32_t get_int(const char *key, int32_t fallback = 0) const;
    bool set_int(const char *key, int32_t value);

    float get_float(const char *key, float fallback = 0.0f) const;
    bool set_float(const char *key, float value);

    gfx::Color get_color(const char *key, gfx::Color fallback) const;
    bool set_color(const char *key, gfx::Color color);

    /* Formatting and parsing helpers shared across settings pages and CLI. */
    static bool parse_hex_color(const char *s, gfx::Color *out);
    static ui::String format_hex_color(gfx::Color c);
    static bool parse_theme_mode(const char *s, ui::ThemeMode *out);
    static const char *theme_mode_name(ui::ThemeMode m);

  private:
    struct Entry {
        ui::String key;
        ui::String value;
    };

    void init_default_paths();
    int32_t find_index(const char *key) const;
    static int32_t find_index_in(const ui::Vec<Entry> &vec, const char *key);
    static void set_entry_in(ui::Vec<Entry> &vec, const char *key, const char *value);
    static bool parse_ini_file(const char *path, ui::Vec<Entry> *out);
    static ui::String serialize_entries(const ui::Vec<Entry> &vec);
    void mark_modified(const char *key);
    void mark_removed(const char *key);
    ui::String serialize_ini() const;
    void sync_runtime_compat_files() const;

    ui::String sandbox_dir_;
    ui::String config_path_;
    ui::String runtime_dir_;
    mutable ui::Vec<Entry> entries_;
    mutable ui::Vec<ui::String> modified_keys_;
    mutable ui::Vec<ui::String> removed_keys_;
    mutable bool replace_all_ = false;
    mutable bool dirty_theme_ = false;
    mutable bool dirty_display_ = false;
    mutable bool dirty_audio_ = false;
};

} // namespace settings

#endif
