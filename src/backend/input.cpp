#include "backend/input.hpp"

#include "backend/display.hpp"
#include "i18n_local.hpp"

#include <dirent.h>
#include <errno.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace settings {

namespace {

bool read_line_trimmed(const char *path, ui::String *out) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char buf[512];
    bool ok = (fgets(buf, sizeof(buf), f) != nullptr);
    fclose(f);
    if (!ok) return false;
    size_t len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ' ||
                       buf[len - 1] == '\t')) {
        buf[--len] = '\0';
    }
    char *p = buf;
    while (*p == ' ' || *p == '\t') p++;
    *out = p;
    return true;
}

/* Checks if bit `bit` is set in Linux sysfs space-separated hex bitmask (lowest word is last). */
bool sysfs_bit_set(const char *hex_words, int bit) {
    if (!hex_words || !hex_words[0] || bit < 0) return false;
    uint64_t words[16] = {};
    size_t wc = 0;
    const char *p = hex_words;
    while (*p && wc < 16) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        char *end = nullptr;
        unsigned long long v = strtoull(p, &end, 16);
        if (end == p) break;
        words[wc++] = static_cast<uint64_t>(v);
        p = end;
    }
    if (wc == 0) return false;
    size_t wi = static_cast<size_t>(bit / 64);
    if (wi >= wc) return false;
    /* sysfs prints highest word first -> word 0 from LSB is at words[wc - 1 - wi]. */
    return ((words[wc - 1 - wi] >> (bit % 64)) & 1ULL) != 0;
}

void scan_keymaps_dir(const char *dir_path, ui::Vec<ui::String> &out) {
    if (!dir_path || !dir_path[0]) return;
    DIR *d = opendir(dir_path);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        size_t len = strlen(ent->d_name);
        if (len <= 4 || strcmp(ent->d_name + len - 4, ".map") != 0) continue;
        ui::String stem(ent->d_name, len - 4);
        bool exists = false;
        for (size_t i = 0; i < out.size(); i++) {
            if (out[i] == stem) {
                exists = true;
                break;
            }
        }
        if (!exists) out.push_back(ui::move(stem));
    }
    closedir(d);
}

bool valid_keymap_name(const char *s) {
    if (!s || !s[0]) return false;
    for (size_t i = 0; s[i]; i++) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) return false;
    }
    return true;
}

} // namespace

ui::Vec<ui::String> scan_keymaps(const InputPaths &paths) {
    ui::Vec<ui::String> out;
    scan_keymaps_dir(paths.keymaps_dir, out);
    if (out.empty() && paths.fallback_keymaps_dir && paths.fallback_keymaps_dir[0]) {
        scan_keymaps_dir(paths.fallback_keymaps_dir, out);
    }
    if (out.empty()) {
        out.push_back(ui::String("us"));
    }
    for (size_t i = 1; i < out.size(); i++) {
        ui::String k = ui::move(out[i]);
        size_t j = i;
        while (j > 0 && strcmp(out[j - 1].c_str(), k.c_str()) > 0) {
            out[j] = ui::move(out[j - 1]);
            j--;
        }
        out[j] = ui::move(k);
    }
    return out;
}

InputSettingsState load_input_state(const ConfigStore *cfg, const InputPaths &paths) {
    InputSettingsState s;
    ui::String target = cfg ? cfg->resolve_system_path(paths.keymap_conf)
                            : ui::String(paths.keymap_conf ? paths.keymap_conf : "/etc/keymap");
    if (!read_line_trimmed(target.c_str(), &s.active_keymap) && cfg && cfg->is_sandboxed()) {
        read_line_trimmed(paths.keymap_conf, &s.active_keymap);
    }
    if (s.active_keymap.empty() && cfg) {
        s.active_keymap = cfg->get_string("input.keymap", "us");
    }
    if (s.active_keymap.empty()) s.active_keymap = "us";

    if (cfg) {
        s.repeat_rate_cps = ui::clamp(cfg->get_int("input.repeat_rate", 25), 10, 60);
        s.repeat_delay_ms = ui::clamp(cfg->get_int("input.repeat_delay", 400), 150, 800);
    }
    return s;
}

bool apply_keymap_and_repeat(const InputSettingsState &state, ConfigStore *cfg,
                             const InputPaths &paths, bool live_exec, ui::String *out_err) {
    if (!valid_keymap_name(state.active_keymap.c_str())) {
        if (out_err) *out_err = loc_str("Invalid keymap name", "Nombre de mapa de teclado inválido");
        return false;
    }
    int32_t rate = ui::clamp(state.repeat_rate_cps, 10, 60);
    int32_t delay = ui::clamp(state.repeat_delay_ms, 150, 800);

    ui::String kpath = cfg ? cfg->resolve_system_path(paths.keymap_conf)
                           : ui::String(paths.keymap_conf ? paths.keymap_conf : "/etc/keymap");
    ui::String body = ui::String::format("%s\n", state.active_keymap.c_str());
    if (!ConfigStore::write_file_atomic(kpath.c_str(), body.c_str(), body.size())) {
        if (out_err) {
            *out_err = ui::String::format("%s (%s)",
                                          loc_str("Failed to write /etc/keymap",
                                                  "No se pudo guardar /etc/keymap"),
                                          strerror(errno));
        }
        return false;
    }

    if (cfg) {
        cfg->set_string("input.keymap", state.active_keymap.c_str());
        cfg->set_int("input.repeat_rate", rate);
        cfg->set_int("input.repeat_delay", delay);
        cfg->save();
        if (!cfg->runtime_dir().empty()) {
            ui::String ic = ui::String::format("keymap=%s\nrepeat_rate=%d\nrepeat_delay=%d\n",
                                               state.active_keymap.c_str(), rate, delay);
            ui::String ip = ui::String::format("%s/input.conf", cfg->runtime_dir().c_str());
            ConfigStore::write_file_atomic(ip.c_str(), ic.c_str(), ic.size());
        }
    }

    if (live_exec && (!cfg || !cfg->is_sandboxed())) {
        if (paths.loadkeys_bin && access(paths.loadkeys_bin, X_OK) == 0) {
            pid_t pid = fork();
            if (pid == 0) {
                const char *argv[] = {paths.loadkeys_bin, state.active_keymap.c_str(), nullptr};
                execv(paths.loadkeys_bin, const_cast<char *const *>(argv));
                _exit(127);
            }
            if (pid > 0) {
                int st = 0;
                waitpid(pid, &st, 0);
            }
        }
        ui::String kcmd = ui::String::format("SET_KEYMAP %s", state.active_keymap.c_str());
        send_compositor_ctl(cfg, kcmd.c_str());
        ui::String rcmd = ui::String::format("SET_REPEAT %d %d", rate, delay);
        send_compositor_ctl(cfg, rcmd.c_str());
    }
    return true;
}

ui::Vec<InputDeviceInfo> collect_input_devices(const InputPaths &paths) {
    ui::Vec<InputDeviceInfo> out;
    if (!paths.sys_input_dir || !paths.sys_input_dir[0]) return out;
    DIR *d = opendir(paths.sys_input_dir);
    if (!d) return out;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        ui::String dev_dir = ui::String::format("%s/%s/device", paths.sys_input_dir, ent->d_name);
        ui::String name, ev_hex, key_hex, rel_hex, abs_hex;
        read_line_trimmed(ui::String::format("%s/name", dev_dir.c_str()).c_str(), &name);
        read_line_trimmed(ui::String::format("%s/capabilities/ev", dev_dir.c_str()).c_str(), &ev_hex);
        read_line_trimmed(ui::String::format("%s/capabilities/key", dev_dir.c_str()).c_str(), &key_hex);
        read_line_trimmed(ui::String::format("%s/capabilities/rel", dev_dir.c_str()).c_str(), &rel_hex);
        read_line_trimmed(ui::String::format("%s/capabilities/abs", dev_dir.c_str()).c_str(), &abs_hex);

        InputDeviceInfo info;
        info.event_node = ent->d_name;
        info.name = name.empty() ? ent->d_name : name;

        bool has_key = sysfs_bit_set(ev_hex.c_str(), EV_KEY);
        bool has_rel = sysfs_bit_set(ev_hex.c_str(), EV_REL);
        bool has_abs = sysfs_bit_set(ev_hex.c_str(), EV_ABS);
        if (has_key && sysfs_bit_set(key_hex.c_str(), KEY_Q) &&
            sysfs_bit_set(key_hex.c_str(), KEY_ENTER)) {
            info.kind = InputDeviceKind::Keyboard;
        } else if (has_key && sysfs_bit_set(key_hex.c_str(), BTN_TOOL_FINGER) && has_abs) {
            info.kind = InputDeviceKind::Touchpad;
        } else if (has_key && sysfs_bit_set(key_hex.c_str(), BTN_TOUCH) && has_abs) {
            info.kind = InputDeviceKind::Touchscreen;
        } else if ((has_rel && sysfs_bit_set(rel_hex.c_str(), REL_X)) ||
                   sysfs_bit_set(key_hex.c_str(), BTN_LEFT)) {
            info.kind = InputDeviceKind::Mouse;
        } else {
            info.kind = InputDeviceKind::Other;
        }
        out.push_back(ui::move(info));
    }
    closedir(d);

    for (size_t i = 1; i < out.size(); i++) {
        InputDeviceInfo key = ui::move(out[i]);
        size_t j = i;
        while (j > 0 && strcmp(out[j - 1].event_node.c_str(), key.event_node.c_str()) > 0) {
            out[j] = ui::move(out[j - 1]);
            j--;
        }
        out[j] = ui::move(key);
    }
    return out;
}

const char *input_device_kind_label(InputDeviceKind k) {
    switch (k) {
    case InputDeviceKind::Keyboard:
        return loc_str("Keyboard", "Teclado");
    case InputDeviceKind::Mouse:
        return loc_str("Mouse", "Ratón");
    case InputDeviceKind::Touchpad:
        return loc_str("Touchpad", "Panel táctil");
    case InputDeviceKind::Touchscreen:
        return loc_str("Touchscreen", "Pantalla táctil");
    case InputDeviceKind::Other:
    default:
        return loc_str("Device", "Dispositivo");
    }
}

ui::Vec<KernelModuleInfo> collect_kernel_modules(const InputPaths &paths) {
    ui::Vec<KernelModuleInfo> out;
    const char *p = (paths.proc_modules_path && paths.proc_modules_path[0])
                        ? paths.proc_modules_path
                        : "/proc/modules";
    FILE *f = fopen(p, "r");
    if (!f) return out;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char name[128] = {}, deps[128] = {}, state[64] = {};
        unsigned long long sz = 0;
        int refs = 0;
        if (sscanf(line, "%127s %llu %d %127s %63s", name, &sz, &refs, deps, state) >= 3) {
            KernelModuleInfo m;
            m.name = name;
            m.size_bytes = static_cast<uint64_t>(sz);
            m.ref_count = refs;
            m.state = state[0] ? state : "Live";
            out.push_back(ui::move(m));
        }
    }
    fclose(f);
    return out;
}

} // namespace settings
