#include "config_store.hpp"

#include "backend/util.hpp"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace settings {

namespace {

bool mkdir_recursive(const char *dir) {
    if (!dir || !dir[0]) {
        return false;
    }
    char buf[512];
    size_t len = strlen(dir);
    if (len >= sizeof(buf)) {
        return false;
    }
    memcpy(buf, dir, len + 1);
    while (len > 1 && buf[len - 1] == '/') {
        buf[--len] = '\0';
    }
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(buf, 0755) < 0 && errno != EEXIST) {
                return false;
            }
            *p = '/';
        }
    }
    if (mkdir(buf, 0755) < 0 && errno != EEXIST) {
        return false;
    }
    return true;
}

bool is_valid_key(const char *k) {
    if (!k || !k[0]) {
        return false;
    }
    for (const char *p = k; *p; p++) {
        char c = *p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

ui::String escape_value(const char *v) {
    ui::String out;
    if (!v) {
        return out;
    }
    out.reserve(strlen(v) + 8);
    for (const char *p = v; *p; p++) {
        if (*p == '\\') {
            out.append("\\\\");
        } else if (*p == '\n') {
            out.append("\\n");
        } else if (*p == '\r') {
            continue;
        } else {
            out.push_back(*p);
        }
    }
    return out;
}

ui::String unescape_value(const char *v) {
    ui::String out;
    if (!v) {
        return out;
    }
    out.reserve(strlen(v) + 1);
    for (const char *p = v; *p; p++) {
        if (*p == '\\' && p[1] != '\0') {
            p++;
            if (*p == 'n') {
                out.push_back('\n');
            } else if (*p == 't') {
                out.push_back('\t');
            } else {
                out.push_back(*p);
            }
        } else {
            out.push_back(*p);
        }
    }
    return out;
}

uint64_t next_temp_nonce() {
    uint64_t r = 0;
    if (getrandom(&r, sizeof(r), 0) == static_cast<ssize_t>(sizeof(r)) && r != 0) {
        return r;
    }
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (static_cast<uint64_t>(ts.tv_nsec) << 16) ^
           static_cast<uint64_t>(ts.tv_sec) ^
           static_cast<uint64_t>(getpid());
}

int acquire_config_lock(const char *config_path, bool exclusive) {
    if (!config_path || !config_path[0]) return -1;
    ui::String lock_path = ui::String::format("%s.lock", config_path);
    int fd = open(lock_path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    while (flock(fd, exclusive ? LOCK_EX : LOCK_SH) != 0) {
        if (errno == EINTR) continue;
        close(fd);
        return -1;
    }
    return fd;
}

void release_config_lock(int fd) {
    if (fd >= 0) {
        flock(fd, LOCK_UN);
        close(fd);
    }
}

} // namespace

ConfigStore::ConfigStore() {
    init_default_paths();
}

void ConfigStore::init_default_paths() {
    const char *home = getenv("HOME");
    if (home && home[0] == '/') {
        config_path_ = ui::String::format("%s/.config/brisa/settings.conf", home);
    } else {
        config_path_ = "/etc/brisa/settings.conf";
    }
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0] == '/') {
        runtime_dir_ = rt;
    } else {
        runtime_dir_ = ui::String::format("/tmp/brisa-runtime-%u", static_cast<unsigned>(getuid()));
    }
}

void ConfigStore::set_sandbox_dir(const char *dir) {
    if (!dir || !dir[0]) {
        sandbox_dir_.clear();
        init_default_paths();
        return;
    }
    sandbox_dir_ = dir;
    while (sandbox_dir_.size() > 1 && sandbox_dir_[sandbox_dir_.size() - 1] == '/') {
        sandbox_dir_.erase(sandbox_dir_.size() - 1, 1);
    }
    config_path_ = ui::String::format("%s/config/settings.conf", sandbox_dir_.c_str());
    runtime_dir_ = ui::String::format("%s/run", sandbox_dir_.c_str());
}

ui::String ConfigStore::resolve_system_path(const char *abs_path) const {
    if (!abs_path || !abs_path[0]) {
        return ui::String();
    }
    if (sandbox_dir_.empty()) {
        return ui::String(abs_path);
    }
    const char *rel = abs_path;
    while (*rel == '/') {
        rel++;
    }
    if (*rel == '\0') {
        return sandbox_dir_;
    }
    return ui::String::format("%s/%s", sandbox_dir_.c_str(), rel);
}

bool ConfigStore::ensure_parent_dirs(const char *file_path) {
    if (!file_path || !file_path[0]) {
        return false;
    }
    const char *slash = strrchr(file_path, '/');
    if (!slash || slash == file_path) {
        return true;
    }
    ui::String dir(file_path, static_cast<size_t>(slash - file_path));
    return mkdir_recursive(dir.c_str());
}

bool ConfigStore::write_file_atomic(const char *path, const char *content, size_t len,
                                  unsigned int mode) {
    if (!path || !path[0] || !content) {
        return false;
    }
    if (!ensure_parent_dirs(path)) {
        return false;
    }
    ui::String tmp;
    int fd = -1;
    for (int attempt = 0; attempt < 16; attempt++) {
        tmp = ui::String::format("%s.tmp.%d.%08llx", path, static_cast<int>(getpid()),
                                 static_cast<unsigned long long>(next_temp_nonce()));
        fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                  static_cast<mode_t>(mode));
        if (fd >= 0) {
            break;
        }
        if (errno != EEXIST) {
            return false;
        }
    }
    if (fd < 0) {
        return false;
    }
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, content + written, len - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            close(fd);
            unlink(tmp.c_str());
            return false;
        }
        written += static_cast<size_t>(n);
    }
    fsync(fd);
    if (close(fd) != 0) {
        unlink(tmp.c_str());
        return false;
    }
    if (rename(tmp.c_str(), path) != 0) {
        unlink(tmp.c_str());
        return false;
    }
    return true;
}

bool ConfigStore::is_brisa_os_runtime() {
    return access("/etc/services.d/desktop.conf", F_OK) == 0 ||
           access("/etc/services.d/compositor.conf", F_OK) == 0 ||
           access("/run/net/ctl", F_OK) == 0;
}

int32_t ConfigStore::find_index_in(const ui::Vec<Entry> &vec, const char *key) {
    if (!key || !key[0]) {
        return -1;
    }
    for (size_t i = 0; i < vec.size(); i++) {
        if (vec[i].key == key) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void ConfigStore::set_entry_in(ui::Vec<Entry> &vec, const char *key, const char *value) {
    int32_t idx = find_index_in(vec, key);
    if (idx >= 0) {
        vec[static_cast<size_t>(idx)].value = value ? value : "";
        return;
    }
    Entry e;
    e.key = key;
    e.value = value ? value : "";
    vec.push_back(ui::move(e));
}

int32_t ConfigStore::find_index(const char *key) const {
    return find_index_in(entries_, key);
}

bool ConfigStore::parse_ini_file(const char *path, ui::Vec<Entry> *out) {
    if (!path || !path[0] || !out) {
        return false;
    }
    FILE *f = fopen(path, "r");
    if (!f) {
        return false;
    }
    out->clear();
    ui::String line;
    while (read_line_dynamic(f, &line)) {
        char *buf = const_cast<char *>(line.c_str());
        char *p = trim_ascii_inplace(buf);
        if (*p == '\0' || *p == '#' || *p == ';') {
            continue;
        }
        char *eq = strchr(p, '=');
        if (!eq) {
            continue;
        }
        *eq = '\0';
        char *k = trim_ascii_inplace(p);
        char *v = trim_ascii_inplace(eq + 1);
        if (!is_valid_key(k)) {
            continue;
        }
        ui::String decoded = unescape_value(v);
        set_entry_in(*out, k, decoded.c_str());
    }
    fclose(f);
    return true;
}

bool ConfigStore::load() {
    if (config_path_.empty() || access(config_path_.c_str(), F_OK) != 0) {
        return false;
    }
    int lock_fd = acquire_config_lock(config_path_.c_str(), false);
    ui::Vec<Entry> loaded;
    bool ok = parse_ini_file(config_path_.c_str(), &loaded);
    release_config_lock(lock_fd);
    if (!ok) {
        return false;
    }
    entries_ = ui::move(loaded);
    modified_keys_.clear();
    removed_keys_.clear();
    replace_all_ = false;
    return true;
}

ui::String ConfigStore::serialize_entries(const ui::Vec<Entry> &vec) {
    ui::String out("# BrisaOS Settings Configuration\n");
    for (size_t i = 0; i < vec.size(); i++) {
        ui::String esc = escape_value(vec[i].value.c_str());
        out.append(vec[i].key);
        out.append(" = ");
        out.append(esc);
        out.push_back('\n');
    }
    return out;
}

ui::String ConfigStore::serialize_ini() const {
    return serialize_entries(entries_);
}

void ConfigStore::sync_runtime_compat_files() const {
    if (runtime_dir_.empty()) {
        return;
    }
    ui::String ini = serialize_ini();
    ui::String rt_conf = ui::String::format("%s/brisa-settings.conf", runtime_dir_.c_str());
    write_file_atomic(rt_conf.c_str(), ini.c_str(), ini.size());

    if (dirty_theme_ && has_key("appearance.theme")) {
        ui::ThemeMode mode = ui::ThemeMode::Light;
        ui::String raw = get_string("appearance.theme", "light");
        if (parse_theme_mode(raw.c_str(), &mode)) {
            ui::String body = ui::String::format("%s\n", theme_mode_name(mode));
            ui::String p = ui::String::format("%s/theme.conf", runtime_dir_.c_str());
            write_file_atomic(p.c_str(), body.c_str(), body.size());
        }
        dirty_theme_ = false;
    }
    if (dirty_display_ && has_key("display.brightness")) {
        int32_t br = ui::clamp(get_int("display.brightness", 80), 0, 100);
        ui::String body = ui::String::format("brightness=%d\n", br);
        ui::String p = ui::String::format("%s/display.conf", runtime_dir_.c_str());
        write_file_atomic(p.c_str(), body.c_str(), body.size());
        dirty_display_ = false;
    }
    if (dirty_audio_ && (has_key("audio.volume") || has_key("audio.muted"))) {
        int32_t vol = ui::clamp(get_int("audio.volume", 70), 0, 100);
        bool muted = get_bool("audio.muted", false);
        ui::String body = ui::String::format("volume=%d\nmuted=%d\n", vol, muted ? 1 : 0);
        ui::String p = ui::String::format("%s/audio.conf", runtime_dir_.c_str());
        write_file_atomic(p.c_str(), body.c_str(), body.size());
        dirty_audio_ = false;
    }
}

void ConfigStore::clear() {
    entries_.clear();
    modified_keys_.clear();
    removed_keys_.clear();
    replace_all_ = true;
}

void ConfigStore::mark_modified(const char *key) {
    if (!key || !key[0]) return;
    for (size_t i = 0; i < removed_keys_.size(); i++) {
        if (removed_keys_[i] == key) {
            removed_keys_.erase(i);
            break;
        }
    }
    for (size_t i = 0; i < modified_keys_.size(); i++) {
        if (modified_keys_[i] == key) {
            return;
        }
    }
    modified_keys_.push_back(ui::String(key));
}

void ConfigStore::mark_removed(const char *key) {
    if (!key || !key[0]) return;
    for (size_t i = 0; i < modified_keys_.size(); i++) {
        if (modified_keys_[i] == key) {
            modified_keys_.erase(i);
            break;
        }
    }
    for (size_t i = 0; i < removed_keys_.size(); i++) {
        if (removed_keys_[i] == key) {
            return;
        }
    }
    removed_keys_.push_back(ui::String(key));
}

bool ConfigStore::save() const {
    if (config_path_.empty()) {
        return false;
    }
    if (!ensure_parent_dirs(config_path_.c_str())) {
        return false;
    }
    int lock_fd = acquire_config_lock(config_path_.c_str(), true);
    ui::Vec<Entry> merged;
    if (!replace_all_ && parse_ini_file(config_path_.c_str(), &merged)) {
        for (size_t i = 0; i < removed_keys_.size(); i++) {
            int32_t ridx = find_index_in(merged, removed_keys_[i].c_str());
            if (ridx >= 0) {
                merged.erase(static_cast<size_t>(ridx));
            }
        }
        for (size_t i = 0; i < modified_keys_.size(); i++) {
            int32_t eidx = find_index(modified_keys_[i].c_str());
            if (eidx >= 0) {
                set_entry_in(merged, modified_keys_[i].c_str(),
                             entries_[static_cast<size_t>(eidx)].value.c_str());
            }
        }
    } else {
        merged = entries_;
    }

    ui::String ini = serialize_entries(merged);
    bool wrote = write_file_atomic(config_path_.c_str(), ini.c_str(), ini.size());
    release_config_lock(lock_fd);
    if (!wrote) {
        return false;
    }
    entries_ = ui::move(merged);
    modified_keys_.clear();
    removed_keys_.clear();
    replace_all_ = false;
    sync_runtime_compat_files();
    return true;
}

bool ConfigStore::has_key(const char *key) const {
    return find_index(key) >= 0;
}

bool ConfigStore::remove_key(const char *key) {
    int32_t idx = find_index(key);
    if (idx < 0) {
        return false;
    }
    entries_.erase(static_cast<size_t>(idx));
    mark_removed(key);
    return true;
}

ui::String ConfigStore::get_string(const char *key, const char *fallback) const {
    int32_t idx = find_index(key);
    if (idx < 0) {
        return ui::String(fallback ? fallback : "");
    }
    return entries_[static_cast<size_t>(idx)].value;
}

bool ConfigStore::set_string(const char *key, const char *value) {
    if (!is_valid_key(key)) {
        return false;
    }
    if (strcmp(key, "appearance.theme") == 0) {
        dirty_theme_ = true;
    } else if (strcmp(key, "display.brightness") == 0) {
        dirty_display_ = true;
    } else if (strcmp(key, "audio.volume") == 0 || strcmp(key, "audio.muted") == 0) {
        dirty_audio_ = true;
    }
    set_entry_in(entries_, key, value);
    mark_modified(key);
    return true;
}

bool ConfigStore::get_bool(const char *key, bool fallback) const {
    int32_t idx = find_index(key);
    if (idx < 0) {
        return fallback;
    }
    const char *v = entries_[static_cast<size_t>(idx)].value.c_str();
    if (strcmp(v, "true") == 0 || strcmp(v, "1") == 0 || strcmp(v, "yes") == 0 ||
        strcmp(v, "on") == 0) {
        return true;
    }
    if (strcmp(v, "false") == 0 || strcmp(v, "0") == 0 || strcmp(v, "no") == 0 ||
        strcmp(v, "off") == 0) {
        return false;
    }
    return fallback;
}

bool ConfigStore::set_bool(const char *key, bool value) {
    return set_string(key, value ? "true" : "false");
}

int32_t ConfigStore::get_int(const char *key, int32_t fallback) const {
    int32_t idx = find_index(key);
    if (idx < 0) {
        return fallback;
    }
    const char *v = entries_[static_cast<size_t>(idx)].value.c_str();
    char *end = nullptr;
    long n = strtol(v, &end, 10);
    if (!end || end == v || *end != '\0') {
        return fallback;
    }
    return static_cast<int32_t>(n);
}

bool ConfigStore::set_int(const char *key, int32_t value) {
    ui::String s = ui::String::format("%d", value);
    return set_string(key, s.c_str());
}

float ConfigStore::get_float(const char *key, float fallback) const {
    int32_t idx = find_index(key);
    if (idx < 0) {
        return fallback;
    }
    const char *v = entries_[static_cast<size_t>(idx)].value.c_str();
    char *end = nullptr;
    float f = strtof(v, &end);
    if (!end || end == v || *end != '\0') {
        return fallback;
    }
    return f;
}

bool ConfigStore::set_float(const char *key, float value) {
    ui::String s = ui::String::format("%.2f", static_cast<double>(value));
    return set_string(key, s.c_str());
}

gfx::Color ConfigStore::get_color(const char *key, gfx::Color fallback) const {
    int32_t idx = find_index(key);
    if (idx < 0) {
        return fallback;
    }
    gfx::Color parsed = fallback;
    if (!parse_hex_color(entries_[static_cast<size_t>(idx)].value.c_str(), &parsed)) {
        return fallback;
    }
    return parsed;
}

bool ConfigStore::set_color(const char *key, gfx::Color color) {
    ui::String hex = format_hex_color(color);
    return set_string(key, hex.c_str());
}

bool ConfigStore::parse_hex_color(const char *s, gfx::Color *out) {
    if (!s || !out) {
        return false;
    }
    if (s[0] == '#') {
        s++;
    }
    if (strlen(s) != 6) {
        return false;
    }
    char *end = nullptr;
    unsigned long v = strtoul(s, &end, 16);
    if (!end || *end != '\0') {
        return false;
    }
    *out = gfx::Color::rgb(static_cast<uint8_t>((v >> 16) & 0xffu),
                           static_cast<uint8_t>((v >> 8) & 0xffu),
                           static_cast<uint8_t>(v & 0xffu));
    return true;
}

ui::String ConfigStore::format_hex_color(gfx::Color c) {
    return ui::String::format("#%02x%02x%02x", c.r, c.g, c.b);
}

bool ConfigStore::parse_theme_mode(const char *s, ui::ThemeMode *out) {
    if (!s || !out) {
        return false;
    }
    if (strcmp(s, "light") == 0) {
        *out = ui::ThemeMode::Light;
        return true;
    }
    if (strcmp(s, "dark") == 0) {
        *out = ui::ThemeMode::Dark;
        return true;
    }
    if (strcmp(s, "hc") == 0 || strcmp(s, "high-contrast") == 0) {
        *out = ui::ThemeMode::HighContrast;
        return true;
    }
    return false;
}

const char *ConfigStore::theme_mode_name(ui::ThemeMode m) {
    switch (m) {
    case ui::ThemeMode::Dark:
        return "dark";
    case ui::ThemeMode::HighContrast:
        return "hc";
    case ui::ThemeMode::Light:
    default:
        return "light";
    }
}

uint64_t next_temp_nonce() {
    uint64_t r = 0;
    if (getrandom(&r, sizeof(r), 0) == static_cast<ssize_t>(sizeof(r)) && r != 0) {
        return r;
    }
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (static_cast<uint64_t>(ts.tv_nsec) << 16) ^
           static_cast<uint64_t>(ts.tv_sec) ^
           static_cast<uint64_t>(getpid());
}

} // namespace settings
