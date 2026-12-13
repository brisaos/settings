#include "backend/display.hpp"

#include "xdg-output-unstable-v1-client-protocol.h"

#include <ctype.h>
#include <dirent.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>

namespace settings {

namespace {

int32_t clamp_brightness(int32_t v) {
    if (v < 5) return 5;
    if (v > 100) return 100;
    return v;
}

bool is_safe_output_token(const char *s) {
    if (!s || !s[0]) return false;
    size_t len = 0;
    for (; s[len]; len++) {
        if (len >= 64) return false;
        unsigned char c = static_cast<unsigned char>(s[len]);
        if (!(isalnum(c) || c == '.' || c == '_' || c == '-' || c == ':')) {
            return false;
        }
    }
    return true;
}

bool is_single_line_ctl_cmd(const char *cmd) {
    if (!cmd || !cmd[0]) return false;
    for (size_t i = 0; cmd[i]; i++) {
        unsigned char c = static_cast<unsigned char>(cmd[i]);
        if (c == '\r' || (c == '\n' && cmd[i + 1] != '\0') || (c < 0x20 && c != '\n')) {
            return false;
        }
    }
    return true;
}

bool read_first_line_trim(const char *path, char *buf, size_t sz) {
    if (!path || !buf || sz == 0) return false;
    FILE *f = fopen(path, "r");
    if (!f) return false;
    bool ok = (fgets(buf, static_cast<int>(sz), f) != nullptr);
    fclose(f);
    if (!ok) {
        buf[0] = '\0';
        return false;
    }
    size_t len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ')) {
        buf[--len] = '\0';
    }
    return true;
}

struct WaylandOutputProbe {
    struct Node {
        MonitorInfo info;
        struct wl_output *wl_out = nullptr;
        uint32_t wl_ver = 1;
        struct zxdg_output_v1 *xdg_out = nullptr;
    };
    struct wl_registry *reg = nullptr;
    struct zxdg_output_manager_v1 *xdg_mgr = nullptr;
    uint32_t xdg_mgr_ver = 0;
    ui::Vec<Node *> nodes;

    ~WaylandOutputProbe() {
        for (size_t i = 0; i < nodes.size(); i++) {
            if (!nodes[i]) continue;
            if (nodes[i]->xdg_out) zxdg_output_v1_destroy(nodes[i]->xdg_out);
            if (nodes[i]->wl_out) {
                if (nodes[i]->wl_ver >= WL_OUTPUT_RELEASE_SINCE_VERSION) {
                    wl_output_release(nodes[i]->wl_out);
                } else {
                    wl_output_destroy(nodes[i]->wl_out);
                }
            }
            delete nodes[i];
        }
        nodes.clear();
        if (xdg_mgr) zxdg_output_manager_v1_destroy(xdg_mgr);
        if (reg) wl_registry_destroy(reg);
    }
};

void cb_wl_geometry(void *data, struct wl_output *, int32_t x, int32_t y, int32_t phys_w,
                    int32_t phys_h, int32_t, const char *make, const char *model,
                    int32_t transform) {
    auto *node = static_cast<WaylandOutputProbe::Node *>(data);
    if (!node) return;
    if (node->info.logical_w == 0) {
        node->info.logical_x = x;
        node->info.logical_y = y;
    }
    node->info.phys_w_mm = phys_w;
    node->info.phys_h_mm = phys_h;
    node->info.make = make ? make : "";
    node->info.model = model ? model : "";
    node->info.transform = transform;
}

void cb_wl_mode(void *data, struct wl_output *, uint32_t flags, int32_t width, int32_t height,
                int32_t refresh) {
    auto *node = static_cast<WaylandOutputProbe::Node *>(data);
    if (!node) return;
    if ((flags & WL_OUTPUT_MODE_CURRENT) || node->info.mode_w == 0) {
        node->info.mode_w = width;
        node->info.mode_h = height;
        if (refresh > 0) {
            node->info.refresh_mhz = refresh;
        }
    }
}

void cb_wl_done(void *, struct wl_output *) {}

void cb_wl_scale(void *data, struct wl_output *, int32_t factor) {
    auto *node = static_cast<WaylandOutputProbe::Node *>(data);
    if (node && factor > 0) {
        node->info.scale = factor;
    }
}

void cb_wl_name(void *data, struct wl_output *, const char *name) {
    auto *node = static_cast<WaylandOutputProbe::Node *>(data);
    if (node && name && name[0]) {
        node->info.name = name;
    }
}

void cb_wl_desc(void *data, struct wl_output *, const char *desc) {
    auto *node = static_cast<WaylandOutputProbe::Node *>(data);
    if (node && desc && desc[0]) {
        node->info.description = desc;
    }
}

void cb_xdg_pos(void *data, struct zxdg_output_v1 *, int32_t x, int32_t y) {
    auto *node = static_cast<WaylandOutputProbe::Node *>(data);
    if (node) {
        node->info.logical_x = x;
        node->info.logical_y = y;
    }
}

void cb_xdg_size(void *data, struct zxdg_output_v1 *, int32_t w, int32_t h) {
    auto *node = static_cast<WaylandOutputProbe::Node *>(data);
    if (node && w > 0 && h > 0) {
        node->info.logical_w = w;
        node->info.logical_h = h;
    }
}

void cb_xdg_done(void *, struct zxdg_output_v1 *) {}

void cb_xdg_name(void *data, struct zxdg_output_v1 *, const char *name) {
    auto *node = static_cast<WaylandOutputProbe::Node *>(data);
    if (node && node->info.name.empty() && name && name[0]) {
        node->info.name = name;
    }
}

void cb_xdg_desc(void *data, struct zxdg_output_v1 *, const char *desc) {
    auto *node = static_cast<WaylandOutputProbe::Node *>(data);
    if (node && node->info.description.empty() && desc && desc[0]) {
        node->info.description = desc;
    }
}

const struct wl_output_listener *wl_output_cb() {
    static struct wl_output_listener l;
    l.geometry = cb_wl_geometry;
    l.mode = cb_wl_mode;
    l.done = cb_wl_done;
    l.scale = cb_wl_scale;
    l.name = cb_wl_name;
    l.description = cb_wl_desc;
    return &l;
}

const struct zxdg_output_v1_listener *xdg_output_cb() {
    static struct zxdg_output_v1_listener l;
    l.logical_position = cb_xdg_pos;
    l.logical_size = cb_xdg_size;
    l.done = cb_xdg_done;
    l.name = cb_xdg_name;
    l.description = cb_xdg_desc;
    return &l;
}

void cb_reg_global(void *data, struct wl_registry *reg, uint32_t name, const char *iface,
                   uint32_t version) {
    auto *probe = static_cast<WaylandOutputProbe *>(data);
    if (!probe || !iface) return;
    if (strcmp(iface, wl_output_interface.name) == 0) {
        uint32_t ver = ui::min(version, 4u);
        auto *wl_out = static_cast<struct wl_output *>(
            wl_registry_bind(reg, name, &wl_output_interface, ver));
        if (!wl_out) return;
        auto *node = new WaylandOutputProbe::Node();
        node->info.global_name = name;
        node->wl_out = wl_out;
        node->wl_ver = ver;
        wl_output_add_listener(wl_out, wl_output_cb(), node);
        probe->nodes.push_back(node);
    } else if (strcmp(iface, zxdg_output_manager_v1_interface.name) == 0 && !probe->xdg_mgr) {
        uint32_t ver = ui::min(version, 3u);
        probe->xdg_mgr = static_cast<struct zxdg_output_manager_v1 *>(
            wl_registry_bind(reg, name, &zxdg_output_manager_v1_interface, ver));
        probe->xdg_mgr_ver = ver;
    }
}

void cb_reg_remove(void *, struct wl_registry *, uint32_t) {}

} // namespace

ui::Vec<MonitorInfo> collect_monitors_from_wayland(struct wl_display *display) {
    ui::Vec<MonitorInfo> out;
    if (!display) return out;

    WaylandOutputProbe probe;
    probe.reg = wl_display_get_registry(display);
    if (!probe.reg) return out;

    static struct wl_registry_listener rlist;
    rlist.global = cb_reg_global;
    rlist.global_remove = cb_reg_remove;
    wl_registry_add_listener(probe.reg, &rlist, &probe);

    if (wl_display_roundtrip(display) < 0) {
        return out;
    }

    if (probe.xdg_mgr) {
        for (size_t i = 0; i < probe.nodes.size(); i++) {
            WaylandOutputProbe::Node *n = probe.nodes[i];
            if (n && n->wl_out) {
                n->xdg_out = zxdg_output_manager_v1_get_xdg_output(probe.xdg_mgr, n->wl_out);
                if (n->xdg_out) {
                    zxdg_output_v1_add_listener(n->xdg_out, xdg_output_cb(), n);
                }
            }
        }
        wl_display_roundtrip(display);
    }

    for (size_t i = 0; i < probe.nodes.size(); i++) {
        MonitorInfo m = probe.nodes[i]->info;
        if (m.name.empty()) {
            m.name = ui::String::format("Display-%zu", i + 1);
        }
        if (m.logical_w <= 0 && m.mode_w > 0) {
            int32_t sc = m.scale > 0 ? m.scale : 1;
            m.logical_w = ui::max(1, m.mode_w / sc);
            m.logical_h = ui::max(1, m.mode_h / sc);
        }
        m.primary = (m.logical_x == 0 && m.logical_y == 0) || (i == 0);
        out.push_back(ui::move(m));
    }
    return out;
}

ui::Vec<MonitorInfo> fallback_monitors_for_window(int32_t logical_w, int32_t logical_h,
                                                  uint32_t scale_120) {
    ui::Vec<MonitorInfo> out;
    MonitorInfo m;
    m.name = "Virtual-1";
    m.description = "Headless Preview Display";
    m.make = "BrisaOS";
    m.model = "Virtual Output";
    m.logical_x = 0;
    m.logical_y = 0;
    m.logical_w = logical_w > 0 ? logical_w : 1280;
    m.logical_h = logical_h > 0 ? logical_h : 720;
    uint32_t sc120 = scale_120 > 0 ? scale_120 : 120u;
    m.scale = ui::max(1, static_cast<int32_t>((sc120 + 60u) / 120u));
    m.mode_w = static_cast<int32_t>((static_cast<uint64_t>(m.logical_w) * sc120 + 60u) / 120u);
    m.mode_h = static_cast<int32_t>((static_cast<uint64_t>(m.logical_h) * sc120 + 60u) / 120u);
    m.refresh_mhz = 60000;
    m.primary = true;
    out.push_back(ui::move(m));
    return out;
}

BacklightState collect_backlight_state(const ConfigStore *cfg, const DisplayPaths &paths) {
    BacklightState st;
    st.percent = cfg ? clamp_brightness(cfg->get_int("display.brightness", 80)) : 80;

    if (cfg && !cfg->runtime_dir().empty()) {
        ui::String dconf = ui::String::format("%s/display.conf", cfg->runtime_dir().c_str());
        FILE *f = fopen(dconf.c_str(), "r");
        if (f) {
            char line[128];
            while (fgets(line, sizeof(line), f)) {
                int val = 0;
                if (sscanf(line, "brightness=%d", &val) == 1) {
                    st.percent = clamp_brightness(val);
                    break;
                }
            }
            fclose(f);
        }
    }

    if (paths.backlight_dir && paths.backlight_dir[0]) {
        DIR *d = opendir(paths.backlight_dir);
        if (d) {
            struct dirent *ent;
            while ((ent = readdir(d)) != nullptr) {
                if (ent->d_name[0] == '.') continue;
                ui::String dev = ui::String::format("%s/%s", paths.backlight_dir, ent->d_name);
                ui::String max_p = ui::String::format("%s/max_brightness", dev.c_str());
                ui::String cur_p = ui::String::format("%s/brightness", dev.c_str());
                char mbuf[32] = {}, cbuf[32] = {};
                if (read_first_line_trim(max_p.c_str(), mbuf, sizeof(mbuf)) &&
                    read_first_line_trim(cur_p.c_str(), cbuf, sizeof(cbuf))) {
                    int32_t mv = atoi(mbuf);
                    int32_t cv = atoi(cbuf);
                    if (mv > 0) {
                        st.available = true;
                        st.max_raw = mv;
                        st.device_name = ent->d_name;
                        st.device_path = dev;
                        st.writable = (access(cur_p.c_str(), W_OK) == 0);
                        st.percent = clamp_brightness((cv * 100 + mv / 2) / mv);
                        break;
                    }
                }
            }
            closedir(d);
        }
    }
    return st;
}

bool apply_brightness_percent(int32_t percent, ConfigStore *cfg, BacklightState *state,
                              const DisplayPaths &paths) {
    (void)paths;
    int32_t pct = clamp_brightness(percent);
    if (state) {
        state->percent = pct;
        if (state->available && !state->device_path.empty() && state->max_raw > 0 &&
            (!cfg || !cfg->is_sandboxed())) {
            int32_t raw = (pct * state->max_raw + 50) / 100;
            if (raw < 1 && pct > 0) raw = 1;
            ui::String cur_p = ui::String::format("%s/brightness", state->device_path.c_str());
            FILE *f = fopen(cur_p.c_str(), "w");
            if (f) {
                fprintf(f, "%d\n", raw);
                fclose(f);
            }
        }
    }
    if (cfg) {
        cfg->set_int("display.brightness", pct);
        return cfg->save();
    }
    return true;
}

bool send_compositor_ctl(const ConfigStore *cfg, const char *cmd, ui::String *out_resp,
                         const char *sock_override) {
    if (!cmd || !cmd[0]) return false;
    if (!sock_override && cfg && cfg->is_sandboxed()) return false;

    if (!is_single_line_ctl_cmd(cmd)) return false;
    ui::String sock_path;
    if (sock_override && sock_override[0]) {
        sock_path = sock_override;
    } else if (cfg && !cfg->runtime_dir().empty()) {
        sock_path = ui::String::format("%s/compositor-ctl.sock", cfg->runtime_dir().c_str());
    } else {
        const char *rt = getenv("XDG_RUNTIME_DIR");
        sock_path = ui::String::format("%s/compositor-ctl.sock", (rt && rt[0]) ? rt : "/run/user/0");
    }

    struct sockaddr_un addr{};
    if (sock_path.size() >= sizeof(addr.sun_path)) return false;

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path.c_str());
    if (connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0) {
        close(fd);
        return false;
    }

    ui::String wire(cmd);
    if (wire[wire.size() - 1] != '\n') wire.push_back('\n');
    size_t off = 0;
    while (off < wire.size()) {
        struct pollfd wp {
            fd, POLLOUT, 0
        };
        if (poll(&wp, 1, 500) <= 0) {
            close(fd);
            return false;
        }
        ssize_t w = send(fd, wire.c_str() + off, wire.size() - off, 0);
        if (w <= 0) {
            close(fd);
            return false;
        }
        off += static_cast<size_t>(w);
    }

    char resp[256] = {};
    struct pollfd rp {
        fd, POLLIN, 0
    };
    if (poll(&rp, 1, 500) <= 0) {
        close(fd);
        return false;
    }
    ssize_t n = recv(fd, resp, sizeof(resp) - 1, 0);
    close(fd);
    if (n <= 0) return false;
    resp[n] = '\0';
    if (out_resp) *out_resp = resp;
    return strncmp(resp, "OK", 2) == 0;
}

bool save_display_scale_preference(ConfigStore *cfg, const char *output_name, int32_t scale_pct) {
    if (!cfg) return false;
    if (output_name && output_name[0] && !is_safe_output_token(output_name)) {
        return false;
    }
    int32_t clamped = ui::clamp(scale_pct, 100, 200);
    cfg->set_int("display.scale_pct", clamped);
    if (output_name && output_name[0]) {
        ui::String k = ui::String::format("display.scale_%s", output_name);
        cfg->set_int(k.c_str(), clamped);
    }
    bool ok = cfg->save();
    ui::String cmd = ui::String::format("SET_OUTPUT_SCALE %s %d",
                                        (output_name && output_name[0]) ? output_name : "0",
                                        clamped);
    send_compositor_ctl(cfg, cmd.c_str());
    return ok;
}

} // namespace settings
