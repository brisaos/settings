#include "backend/apps_notify.hpp"

#include "i18n_local.hpp"

#include <ctype.h>
#include <dirent.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace settings {

namespace {

void trim_ascii(char *s) {
    if (!s) return;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r' || s[len - 1] == ' ' ||
                       s[len - 1] == '\t')) {
        s[--len] = '\0';
    }
    size_t st = 0;
    while (s[st] == ' ' || s[st] == '\t') st++;
    if (st > 0) memmove(s, s + st, len - st + 1);
}

void split_csv_list(const char *val, ui::Vec<ui::String> &out) {
    out.clear();
    if (!val || !val[0]) return;
    const char *p = val;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == ',' || *p == ';') p++;
        if (!*p) break;
        const char *st = p;
        while (*p && *p != ',' && *p != ';') p++;
        size_t len = static_cast<size_t>(p - st);
        while (len > 0 && (st[len - 1] == ' ' || st[len - 1] == '\t')) len--;
        if (len > 0) out.push_back(ui::String(st, len));
    }
}

bool is_valid_app_id(const char *id) {
    if (!id || !id[0]) return false;
    unsigned char first = static_cast<unsigned char>(id[0]);
    if (!isalnum(first)) return false;
    size_t len = 0;
    for (; id[len]; len++) {
        if (len >= 64) return false;
        unsigned char c = static_cast<unsigned char>(id[len]);
        if (!(isalnum(c) || c == '.' || c == '_' || c == '-')) {
            return false;
        }
        if (c == '.' && id[len + 1] == '.') {
            return false;
        }
    }
    return true;
}

bool parse_app_file(const char *path, AppEntryInfo *out) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    *out = AppEntryInfo();
    out->source_path = path;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        trim_ascii(line);
        if (line[0] == '\0' || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = line;
        char *v = eq + 1;
        trim_ascii(k);
        trim_ascii(v);
        if (strcmp(k, "id") == 0) out->id = v;
        else if (strcmp(k, "name") == 0) out->name = v;
        else if (strcmp(k, "name_es") == 0) out->name_es = v;
        else if (strcmp(k, "icon") == 0) out->icon_name = v;
        else if (strcmp(k, "exec") == 0) out->exec_cmd = v;
        else if (strcmp(k, "app_id") == 0) out->app_id = v;
        else if (strcmp(k, "category") == 0) out->category = v;
        else if (strcmp(k, "mime_types") == 0) split_csv_list(v, out->mime_types);
        else if (strcmp(k, "extensions") == 0) split_csv_list(v, out->extensions);
        else if (strcmp(k, "pinned") == 0) out->pinned = (strcmp(v, "true") == 0 || strcmp(v, "1") == 0);
        else if (strcmp(k, "desktop_icon") == 0) {
            out->desktop_icon = (strcmp(v, "true") == 0 || strcmp(v, "1") == 0);
        } else if (strcmp(k, "no_display") == 0) {
            out->no_display = (strcmp(v, "true") == 0 || strcmp(v, "1") == 0);
        }
    }
    fclose(f);
    if (out->name.empty()) out->name = out->id;
    if (out->app_id.empty()) out->app_id = out->id;
    return is_valid_app_id(out->id.c_str()) && !out->exec_cmd.empty();
}

ui::String resolve_user_apps_dir(const ConfigStore *cfg, const AppsNotifyPaths &paths) {
    if (paths.user_apps_dir && paths.user_apps_dir[0]) return ui::String(paths.user_apps_dir);
    if (cfg && cfg->is_sandboxed()) {
        return cfg->resolve_system_path("/home/user/.local/share/apps");
    }
    const char *home = getenv("HOME");
    if (home && home[0]) return ui::String::format("%s/.local/share/apps", home);
    return ui::String::format("/tmp/brisa-user-apps-%u", static_cast<unsigned>(getuid()));
}

ui::String resolve_pins_path(const ConfigStore *cfg, const AppsNotifyPaths &paths) {
    if (paths.pins_path && paths.pins_path[0]) return ui::String(paths.pins_path);
    if (cfg && !cfg->runtime_dir().empty()) {
        return ui::String::format("%s/desktop-pins.conf", cfg->runtime_dir().c_str());
    }
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0]) return ui::String::format("%s/desktop-pins.conf", rt);
    return ui::String::format("/tmp/brisa-pins-%u.conf", static_cast<unsigned>(getuid()));
}

ui::String resolve_persistent_pins_path(const ConfigStore *cfg, const AppsNotifyPaths &paths) {
    if (paths.pins_path && paths.pins_path[0]) return ui::String();
    if (cfg && cfg->is_sandboxed()) {
        return ui::String::format("%s/config/pins.conf", cfg->sandbox_dir().c_str());
    }
    const char *home = getenv("HOME");
    if (home && home[0] == '/') {
        return ui::String::format("%s/.config/brisa/pins.conf", home);
    }
    return ui::String();
}

ui::String resolve_notify_sock(const AppsNotifyPaths &paths) {
    if (paths.notify_sock && paths.notify_sock[0]) return ui::String(paths.notify_sock);
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0]) return ui::String::format("%s/notify.sock", rt);
    return ui::String::format("/tmp/brisa-notify-%u.sock", static_cast<unsigned>(getuid()));
}

void load_apps_dir(const char *dir_path, ui::Vec<AppEntryInfo> &apps) {
    if (!dir_path || !dir_path[0]) return;
    DIR *d = opendir(dir_path);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        size_t len = strlen(ent->d_name);
        if (len <= 4 || strcmp(ent->d_name + len - 4, ".app") != 0) continue;
        ui::String full = ui::String::format("%s/%s", dir_path, ent->d_name);
        struct stat st {};
        if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        AppEntryInfo parsed;
        if (!parse_app_file(full.c_str(), &parsed)) continue;

        int32_t existing = -1;
        for (size_t i = 0; i < apps.size(); i++) {
            if (apps[i].id == parsed.id) {
                existing = static_cast<int32_t>(i);
                break;
            }
        }
        if (existing >= 0) {
            apps[static_cast<size_t>(existing)] = ui::move(parsed);
        } else {
            apps.push_back(ui::move(parsed));
        }
    }
    closedir(d);
}

bool read_pins_file(const char *path, ui::Vec<ui::String> &out) {
    out.clear();
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        trim_ascii(line);
        if (line[0] == '\0' || line[0] == '#') continue;
        out.push_back(ui::String(line));
    }
    fclose(f);
    return true;
}

bool send_notify_sock_cmd(const char *sock_path, const char *cmd, ui::String *out_resp) {
    if (!sock_path || !sock_path[0] || !cmd || !cmd[0]) return false;
    struct sockaddr_un un;
    memset(&un, 0, sizeof(un));
    if (strlen(sock_path) >= sizeof(un.sun_path)) return false;

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    un.sun_family = AF_UNIX;
    snprintf(un.sun_path, sizeof(un.sun_path), "%s", sock_path);
    if (connect(fd, reinterpret_cast<struct sockaddr *>(&un), sizeof(un)) < 0) {
        close(fd);
        return false;
    }
    size_t len = strlen(cmd);
    if (write(fd, cmd, len) != static_cast<ssize_t>(len)) {
        close(fd);
        return false;
    }
    char buf[256];
    struct pollfd p {
        fd, POLLIN, 0
    };
    if (poll(&p, 1, 250) > 0) {
        ssize_t n = read(fd, buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = '\0';
            if (out_resp) *out_resp = buf;
        }
    }
    close(fd);
    return true;
}

ui::String assoc_config_key(const char *mime_or_ext) {
    ui::String out("assoc.");
    if (!mime_or_ext) return out;
    for (size_t i = 0; mime_or_ext[i]; i++) {
        char c = mime_or_ext[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        out.push_back(ok ? c : '_');
    }
    return out;
}

} // namespace

ui::Vec<AppEntryInfo> collect_registered_apps(const ConfigStore *cfg, const AppsNotifyPaths &paths) {
    ui::Vec<AppEntryInfo> apps;
    load_apps_dir(paths.sys_apps_dir, apps);
    if (apps.empty() && paths.fallback_apps_dir && paths.fallback_apps_dir[0]) {
        load_apps_dir(paths.fallback_apps_dir, apps);
    }
    ui::String udir = resolve_user_apps_dir(cfg, paths);
    load_apps_dir(udir.c_str(), apps);

    ui::Vec<ui::String> pins;
    ui::String pins_p = resolve_pins_path(cfg, paths);
    ui::String persist_p = resolve_persistent_pins_path(cfg, paths);
    bool have_pins = read_pins_file(pins_p.c_str(), pins);
    if (!have_pins && !persist_p.empty()) {
        have_pins = read_pins_file(persist_p.c_str(), pins);
    }
    if (have_pins) {
        for (size_t i = 0; i < apps.size(); i++) {
            apps[i].pinned = false;
            for (size_t j = 0; j < pins.size(); j++) {
                if (apps[i].id == pins[j]) {
                    apps[i].pinned = true;
                    break;
                }
            }
        }
    }

    if (cfg) {
        for (size_t i = 0; i < apps.size(); i++) {
            ui::String dk = ui::String::format("desktop.icon.%s", apps[i].id.c_str());
            if (!cfg->get_string(dk.c_str(), "").empty()) {
                apps[i].desktop_icon = cfg->get_bool(dk.c_str(), apps[i].desktop_icon);
            }
        }
    }

    for (size_t i = 1; i < apps.size(); i++) {
        AppEntryInfo key = ui::move(apps[i]);
        size_t j = i;
        while (j > 0 && strcmp(apps[j - 1].name.c_str(), key.name.c_str()) > 0) {
            apps[j] = ui::move(apps[j - 1]);
            j--;
        }
        apps[j] = ui::move(key);
    }
    return apps;
}

bool set_app_taskbar_pinned(const char *app_id, bool pinned, ConfigStore *cfg,
                            const AppsNotifyPaths &paths) {
    if (!is_valid_app_id(app_id)) return false;
    ui::Vec<AppEntryInfo> apps = collect_registered_apps(cfg, paths);
    ui::String pins_p = resolve_pins_path(cfg, paths);
    ui::String persist_p = resolve_persistent_pins_path(cfg, paths);
    ui::String body("# BrisaOS taskbar pinned apps\n");
    for (size_t i = 0; i < apps.size(); i++) {
        bool is_p = (apps[i].id == app_id) ? pinned : apps[i].pinned;
        if (is_p) {
            body.append(apps[i].id);
            body.push_back('\n');
        }
    }
    bool ok = ConfigStore::write_file_atomic(pins_p.c_str(), body.c_str(), body.size());
    if (!persist_p.empty()) {
        ok = ConfigStore::write_file_atomic(persist_p.c_str(), body.c_str(), body.size()) && ok;
    }
    return ok;
}

bool set_app_desktop_icon(const char *app_id, bool enabled, ConfigStore *cfg,
                          const AppsNotifyPaths &paths) {
    if (!cfg || !is_valid_app_id(app_id)) return false;
    ui::Vec<AppEntryInfo> apps = collect_registered_apps(cfg, paths);
    const AppEntryInfo *target = nullptr;
    for (size_t i = 0; i < apps.size(); i++) {
        if (apps[i].id == app_id) {
            target = &apps[i];
            break;
        }
    }
    if (!target) return false;

    /* Clean up any legacy Brisa Settings .app clone so exec lines never shadow system apps. */
    ui::String udir = resolve_user_apps_dir(cfg, paths);
    ui::String legacy_path = ui::String::format("%s/%s.app", udir.c_str(), target->id.c_str());
    FILE *lf = fopen(legacy_path.c_str(), "r");
    if (lf) {
        char hdr[64] = {};
        if (fgets(hdr, sizeof(hdr), lf) &&
            strncmp(hdr, "# User app override (Brisa Settings)", 36) == 0) {
            fclose(lf);
            unlink(legacy_path.c_str());
        } else {
            fclose(lf);
        }
    }

    ui::String key = ui::String::format("desktop.icon.%s", target->id.c_str());
    cfg->set_bool(key.c_str(), enabled);
    return cfg->save();
}

ui::Vec<FileAssocInfo> collect_file_associations(const ui::Vec<AppEntryInfo> &apps,
                                                 const ConfigStore *cfg) {
    ui::Vec<FileAssocInfo> out;
    for (size_t i = 0; i < apps.size(); i++) {
        const AppEntryInfo &a = apps[i];
        for (size_t m = 0; m < a.mime_types.size(); m++) {
            FileAssocInfo fa;
            fa.target = a.mime_types[m];
            ui::String key = assoc_config_key(fa.target.c_str());
            ui::String ov = cfg ? cfg->get_string(key.c_str(), "") : ui::String();
            fa.app_id = ov.empty() ? a.id : ov;
            fa.app_name = (fa.app_id == a.id) ? a.name : fa.app_id;
            out.push_back(ui::move(fa));
        }
        for (size_t e = 0; e < a.extensions.size(); e++) {
            FileAssocInfo fa;
            fa.target = ui::String::format(".%s", a.extensions[e].c_str());
            fa.app_id = a.id;
            fa.app_name = a.name;
            out.push_back(ui::move(fa));
        }
    }
    return out;
}

bool set_mime_default_app(const char *mime_or_ext, const char *app_id, ConfigStore *cfg) {
    if (!mime_or_ext || !mime_or_ext[0] || !app_id || !app_id[0] || !cfg) return false;
    ui::String key = assoc_config_key(mime_or_ext);
    if (!cfg->set_string(key.c_str(), app_id)) return false;
    return cfg->save();
}

NotifyStatus collect_notify_status(const ConfigStore *cfg, const AppsNotifyPaths &paths) {
    NotifyStatus st;
    st.dnd_enabled = cfg ? cfg->get_bool("notifications.dnd", false) : false;
    if (cfg && cfg->is_sandboxed() && (!paths.notify_sock || !paths.notify_sock[0])) {
        return st;
    }
    ui::String sock = resolve_notify_sock(paths);
    ui::String resp;
    if (send_notify_sock_cmd(sock.c_str(), "COUNT\n", &resp)) {
        st.reachable = true;
        int tot = 0, unread = 0;
        if (sscanf(resp.c_str(), "OK %d %d", &tot, &unread) >= 1) {
            st.total_count = tot;
            st.unread_count = unread;
        }
    }
    return st;
}

bool set_dnd_enabled(bool enabled, ConfigStore *cfg) {
    if (!cfg) return false;
    cfg->set_bool("notifications.dnd", enabled);
    return cfg->save();
}

bool send_test_notification(const char *summary, const char *body, const ConfigStore *cfg,
                            const AppsNotifyPaths &paths, ui::String *out_resp) {
    if (cfg && cfg->is_sandboxed() && (!paths.notify_sock || !paths.notify_sock[0])) {
        if (out_resp) {
            *out_resp = loc_str("Notification IPC disabled in sandbox mode",
                                "IPC de notificaciones deshabilitado en sandbox");
        }
        return false;
    }
    ui::String sock = resolve_notify_sock(paths);
    auto sanitize_wire = [](const char *s, const char *fallback) {
        const char *src = (s && s[0]) ? s : fallback;
        ui::String clean;
        for (size_t i = 0; src && src[i] && i < 256; i++) {
            unsigned char c = static_cast<unsigned char>(src[i]);
            clean.push_back((c < 0x20 || c == '\t') ? ' ' : static_cast<char>(c));
        }
        return clean;
    };
    ui::String sum = sanitize_wire(summary, "Brisa Settings");
    ui::String bd = sanitize_wire(body, "");
    ui::String cmd = ui::String::format("NOTIFY normal 4000 Brisa Settings\tbell\t%s\t%s\n",
                                        sum.c_str(), bd.c_str());
    return send_notify_sock_cmd(sock.c_str(), cmd.c_str(), out_resp);
}

bool clear_desktop_notifications(const ConfigStore *cfg, const AppsNotifyPaths &paths,
                                 ui::String *out_resp) {
    if (cfg && cfg->is_sandboxed() && (!paths.notify_sock || !paths.notify_sock[0])) {
        if (out_resp) {
            *out_resp = loc_str("Notification IPC disabled in sandbox mode",
                                "IPC de notificaciones deshabilitado en sandbox");
        }
        return false;
    }
    ui::String sock = resolve_notify_sock(paths);
    return send_notify_sock_cmd(sock.c_str(), "CLEAR\n", out_resp);
}

} // namespace settings
