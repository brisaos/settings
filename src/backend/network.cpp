#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "backend/network.hpp"

#include "backend/util.hpp"
#include "i18n_local.hpp"

#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace settings {

namespace {

bool send_unix_ctl_cmd(const char *sock_path, const char *cmd, ui::String *out) {
    return unix_sock_exchange(sock_path, cmd, out, 250, true);
}

void parse_lease_file(const char *run_dir, NetIfaceInfo *info) {
    if (!run_dir || !run_dir[0] || !info || info->name.empty()) return;
    ui::String lp = ui::String::format("%s/dhcp-%s.lease", run_dir, info->name.c_str());
    FILE *f = fopen(lp.c_str(), "r");
    if (!f) return;
    info->has_lease = true;
    char line[256];
    ui::String ip, prefix;
    while (fgets(line, sizeof(line), f)) {
        char *p = trim_ascii_inplace(line);
        if (strncmp(p, "ip=", 3) == 0) {
            ip = p + 3;
        } else if (strncmp(p, "prefix=", 7) == 0) {
            prefix = p + 7;
        } else if (strncmp(p, "server=", 7) == 0) {
            info->lease_server = p + 7;
        } else if (strncmp(p, "lease=", 6) == 0) {
            info->lease_secs = static_cast<uint32_t>(strtoul(p + 6, nullptr, 10));
        } else if (strncmp(p, "gateway=", 8) == 0 && info->gateway.empty()) {
            info->gateway = p + 8;
        } else if (strncmp(p, "dns=", 4) == 0 && info->dns.empty()) {
            info->dns = p + 4;
        }
    }
    fclose(f);
    if (info->ip_cidr.empty() && !ip.empty()) {
        info->ip_cidr = prefix.empty() ? ip : ui::String::format("%s/%s", ip.c_str(), prefix.c_str());
    }
}

void load_run_net_ifaces(const NetworkPaths &paths, ui::Vec<NetIfaceInfo> &ifaces) {
    if (!paths.run_net_dir || !paths.run_net_dir[0]) return;
    DIR *d = opendir(paths.run_net_dir);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.' || strcmp(ent->d_name, "ctl") == 0) continue;
        ui::String fp = ui::String::format("%s/%s", paths.run_net_dir, ent->d_name);
        FILE *f = fopen(fp.c_str(), "r");
        if (!f) continue;
        NetIfaceInfo info;
        info.name = ent->d_name;
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            char *p = trim_ascii_inplace(line);
            if (strncmp(p, "iface=", 6) == 0 && p[6]) info.name = p + 6;
            else if (strncmp(p, "type=", 5) == 0) {
                info.type = p + 5;
                info.is_loopback = (strcmp(p + 5, "loopback") == 0);
            } else if (strncmp(p, "state=", 6) == 0) {
                info.state = p + 6;
                info.online = (strcmp(p + 6, "online") == 0);
            } else if (strncmp(p, "link=", 5) == 0) info.admin_up = (strcmp(p + 5, "up") == 0);
            else if (strncmp(p, "carrier=", 8) == 0) info.carrier = (strcmp(p + 8, "up") == 0);
            else if (strncmp(p, "mtu=", 4) == 0) info.mtu = static_cast<uint32_t>(atoi(p + 4));
            else if (strncmp(p, "mac=", 4) == 0) info.mac = p + 4;
            else if (strncmp(p, "ip=", 3) == 0 && strcmp(p + 3, "-") != 0) info.ip_cidr = p + 3;
            else if (strncmp(p, "gateway=", 8) == 0 && strcmp(p + 8, "-") != 0) info.gateway = p + 8;
            else if (strncmp(p, "dns=", 4) == 0 && strcmp(p + 4, "-") != 0) info.dns = p + 4;
        }
        fclose(f);
        parse_lease_file(paths.run_dir, &info);
        ifaces.push_back(ui::move(info));
    }
    closedir(d);
}

void load_sysfs_net_fallback(const NetworkPaths &paths, ui::Vec<NetIfaceInfo> &ifaces) {
    if (!paths.sys_net_dir || !paths.sys_net_dir[0]) return;
    DIR *d = opendir(paths.sys_net_dir);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        NetIfaceInfo info;
        info.name = ent->d_name;
        info.is_loopback = (strcmp(ent->d_name, "lo") == 0);
        info.type = info.is_loopback ? "loopback" : "ethernet";
        ui::String base = ui::String::format("%s/%s", paths.sys_net_dir, ent->d_name);
        ui::String oper, car, mtu_s, mac_s;
        read_first_line_trimmed(ui::String::format("%s/operstate", base.c_str()).c_str(), &oper);
        read_first_line_trimmed(ui::String::format("%s/carrier", base.c_str()).c_str(), &car);
        read_first_line_trimmed(ui::String::format("%s/mtu", base.c_str()).c_str(), &mtu_s);
        read_first_line_trimmed(ui::String::format("%s/address", base.c_str()).c_str(), &mac_s);
        info.admin_up = (oper == "up" || oper == "unknown");
        info.carrier = (car == "1" || info.is_loopback);
        if (!mtu_s.empty()) info.mtu = static_cast<uint32_t>(atoi(mtu_s.c_str()));
        info.mac = mac_s;
        info.online = (!info.is_loopback && info.admin_up && info.carrier);
        info.state = info.online ? "online" : (info.admin_up ? "down" : "down");
        if (info.is_loopback && info.ip_cidr.empty()) info.ip_cidr = "127.0.0.1/8";
        parse_lease_file(paths.run_dir, &info);
        ifaces.push_back(ui::move(info));
    }
    closedir(d);
}

void parse_resolv_conf(const char *path, ui::Vec<ui::String> &out) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *p = trim_ascii_inplace(line);
        if (p[0] == '\0' || p[0] == '#') continue;
        char ns[128];
        if (sscanf(p, "nameserver %127s", ns) == 1) {
            out.push_back(ui::String(ns));
        }
    }
    fclose(f);
}

bool parse_hosts_line(char *line, HostEntry *out) {
    char *p = trim_ascii_inplace(line);
    if (p[0] == '\0' || p[0] == '#') return false;
    char *hash = strchr(p, '#');
    if (hash) {
        *hash = '\0';
        p = trim_ascii_inplace(p);
    }
    char *sp = p;
    while (*sp && !isspace(static_cast<unsigned char>(*sp))) sp++;
    if (!*sp) return false;
    *sp++ = '\0';
    while (*sp && isspace(static_cast<unsigned char>(*sp))) sp++;
    if (!*sp) return false;
    if (out) {
        out->ip = p;
        /* Collapse whitespace runs in names so comparisons match normalized names. */
        ui::String norm;
        const char *q = sp;
        while (*q) {
            while (*q && isspace(static_cast<unsigned char>(*q))) q++;
            if (!*q) break;
            if (!norm.empty()) norm.push_back(' ');
            while (*q && !isspace(static_cast<unsigned char>(*q))) norm.push_back(*q++);
        }
        out->names = ui::move(norm);
    }
    return true;
}

void parse_hosts_file(const char *path, ui::Vec<HostEntry> &out) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        HostEntry e;
        if (parse_hosts_line(line, &e)) {
            out.push_back(ui::move(e));
        }
    }
    fclose(f);
}

bool run_tool_capture(const char *bin_path, const char *const argv[], ui::String *out_text,
                      int timeout_ms = 3000) {
    if (!bin_path || access(bin_path, X_OK) != 0) {
        return false;
    }
    int pfd[2];
    if (pipe(pfd) != 0) return false;
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return false;
    }
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);
        execv(bin_path, const_cast<char *const *>(argv));
        _exit(127);
    }
    close(pfd[1]);
    ui::String cap;
    char buf[512];
    int elapsed = 0;
    for (;;) {
        struct pollfd p {
            pfd[0], POLLIN, 0
        };
        int r = poll(&p, 1, 200);
        if (r > 0) {
            ssize_t n = read(pfd[0], buf, sizeof(buf) - 1);
            if (n <= 0) break;
            buf[n] = '\0';
            if (cap.size() < 8192) cap.append(buf, static_cast<size_t>(n));
        } else if (r == 0) {
            elapsed += 200;
            if (elapsed >= timeout_ms) {
                kill(pid, SIGKILL);
                break;
            }
        } else {
            break;
        }
    }
    close(pfd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    if (out_text) *out_text = ui::move(cap);
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

bool is_valid_hosts_token(const char *tok, size_t len) {
    if (!tok || len == 0 || len > 253) return false;
    size_t label_start = 0;
    for (size_t i = 0; i <= len; i++) {
        if (i == len || tok[i] == '.') {
            size_t llen = i - label_start;
            if (llen == 0 || llen > 63) return false;
            if (tok[label_start] == '-' || tok[i - 1] == '-') return false;
            label_start = i + 1;
        } else {
            unsigned char c = static_cast<unsigned char>(tok[i]);
            if (!(isalnum(c) || c == '-')) return false;
        }
    }
    return true;
}

bool normalize_hosts_names(const char *names, ui::String *out_clean, ui::String *out_err) {
    if (!names || !names[0]) {
        if (out_err) *out_err = tr("settings.net.ip_and_hostname_are_required");
        return false;
    }
    ui::String clean;
    size_t i = 0;
    while (names[i]) {
        unsigned char c = static_cast<unsigned char>(names[i]);
        if (c == ' ' || c == '\t') {
            i++;
            continue;
        }
        if (c == '\n' || c == '\r' || c == '#' || c < 0x20) {
            if (out_err) {
                *out_err = tr("settings.net.invalid_characters_in_hostname");
            }
            return false;
        }
        size_t start = i;
        while (names[i] && names[i] != ' ' && names[i] != '\t') {
            unsigned char tc = static_cast<unsigned char>(names[i]);
            if (tc == '\n' || tc == '\r' || tc == '#' || tc < 0x20) {
                if (out_err) {
                    *out_err = tr("settings.net.invalid_characters_in_hostname");
                }
                return false;
            }
            i++;
        }
        size_t tlen = i - start;
        if (!is_valid_hosts_token(names + start, tlen)) {
            if (out_err) {
                *out_err = tr("settings.net.invalid_hostname_format");
            }
            return false;
        }
        if (!clean.empty()) clean.push_back(' ');
        clean.append(names + start, tlen);
        if (clean.size() > 253) {
            if (out_err) {
                *out_err = tr("settings.net.hostname_list_too_long");
            }
            return false;
        }
    }
    if (clean.empty()) {
        if (out_err) *out_err = tr("settings.net.ip_and_hostname_are_required");
        return false;
    }
    if (out_clean) *out_clean = ui::move(clean);
    return true;
}

bool is_valid_diag_target(const char *target, ui::String *err_out) {
    if (!target || !target[0]) {
        if (err_out) *err_out = tr("settings.net.enter_a_host_or_ip_target");
        return false;
    }
    for (size_t i = 0; target[i]; i++) {
        unsigned char c = static_cast<unsigned char>(target[i]);
        if (!(isalnum(c) || c == '.' || c == '-' || c == ':')) {
            if (err_out) *err_out = tr("settings.net.invalid_target_characters");
            return false;
        }
    }
    return true;
}

bool resolve_dns_getaddrinfo(const char *target, ui::String *out_text) {
    struct addrinfo hints {};
    hints.ai_family = AF_UNSPEC;
    struct addrinfo *res = nullptr;
    int rc = getaddrinfo(target, nullptr, &hints, &res);
    if (rc != 0 || !res) {
        if (out_text) *out_text = ui::String::format("DNS error: %s", gai_strerror(rc));
        return false;
    }
    ui::String resolved;
    for (struct addrinfo *it = res; it; it = it->ai_next) {
        char buf[INET6_ADDRSTRLEN] = {};
        if (it->ai_family == AF_INET) {
            inet_ntop(AF_INET, &reinterpret_cast<struct sockaddr_in *>(it->ai_addr)->sin_addr, buf,
                      sizeof(buf));
        } else if (it->ai_family == AF_INET6) {
            inet_ntop(AF_INET6, &reinterpret_cast<struct sockaddr_in6 *>(it->ai_addr)->sin6_addr,
                      buf, sizeof(buf));
        }
        if (buf[0]) {
            if (!resolved.empty()) resolved.append(", ");
            resolved.append(buf);
        }
    }
    freeaddrinfo(res);
    if (out_text) {
        *out_text = ui::String::format("%s -> %s", target, resolved.c_str());
    }
    return !resolved.empty();
}

void finish_async_diag(AsyncNetworkDiagTask *task, bool timed_out) {
    if (!task) return;
    if (task->loop) {
        if (task->fd_watch != 0) {
            task->loop->remove_fd(task->fd_watch);
            task->fd_watch = 0;
        }
        if (task->timeout_id != 0) {
            task->loop->cancel_timer(task->timeout_id);
            task->timeout_id = 0;
        }
    }
    if (task->pipe_fd >= 0) {
        close(task->pipe_fd);
        task->pipe_fd = -1;
    }
    bool ok = false;
    if (task->pid > 0) {
        if (timed_out) {
            kill(task->pid, SIGKILL);
        }
        int st = 0;
        while (waitpid(task->pid, &st, 0) < 0 && errno == EINTR) {
        }
        task->pid = -1;
        if (!timed_out && WIFEXITED(st) && WEXITSTATUS(st) == 0) {
            ok = true;
        }
    }
    ui::String out = ui::move(task->output);
    task->output.clear();
    if (timed_out && out.empty()) {
        out = tr("settings.net.diagnostic_timed_out");
    } else if (!ok && out.empty() && task->kind == DiagnosticKind::Ping) {
        out = "Ping failed or unavailable";
    }
    ui::Callback<void(bool, const ui::String &)> cb = ui::move(task->on_done);
    task->on_done = nullptr;
    task->loop = nullptr;
    if (cb) {
        cb(ok, out);
    }
}

} // namespace

NetworkSnapshot collect_network_info(const ConfigStore *cfg, const NetworkPaths &paths,
                                     bool query_fw) {
    NetworkSnapshot snap;
    ui::String ctl_resp;
    if (send_unix_ctl_cmd(paths.ctl_sock, "STATUS\n", &ctl_resp)) {
        snap.daemon_reachable = true;
        if (strstr(ctl_resp.c_str(), "connectivity=online") != nullptr) {
            snap.online = true;
        }
    }

    load_run_net_ifaces(paths, snap.ifaces);
    if (snap.ifaces.empty()) {
        load_sysfs_net_fallback(paths, snap.ifaces);
    }
    for (size_t i = 0; i < snap.ifaces.size(); i++) {
        if (!snap.ifaces[i].is_loopback && snap.ifaces[i].online) {
            snap.online = true;
        }
    }

    ui::String rpath = cfg ? cfg->resolve_system_path(paths.resolv_path)
                           : ui::String(paths.resolv_path ? paths.resolv_path : "");
    parse_resolv_conf(rpath.c_str(), snap.nameservers);
    if (snap.nameservers.empty() && cfg && cfg->is_sandboxed()) {
        parse_resolv_conf(paths.resolv_path, snap.nameservers);
    }
    if (snap.nameservers.empty() && paths.run_resolv_path) {
        parse_resolv_conf(paths.run_resolv_path, snap.nameservers);
    }

    ui::String hpath = cfg ? cfg->resolve_system_path(paths.hosts_path)
                           : ui::String(paths.hosts_path ? paths.hosts_path : "");
    parse_hosts_file(hpath.c_str(), snap.hosts);
    if (snap.hosts.empty() && cfg && cfg->is_sandboxed()) {
        parse_hosts_file(paths.hosts_path, snap.hosts);
    }

    if (query_fw) {
        ui::String fw_out;
        const char *const argv[] = {paths.fwctl_bin, "status", nullptr};
        if (run_tool_capture(paths.fwctl_bin, argv, &fw_out, 1500)) {
            snap.firewall_status = ui::move(fw_out);
            snap.firewall_active =
                !snap.firewall_status.empty() &&
                strstr(snap.firewall_status.c_str(), "empty") == nullptr;
        }
    }
    return snap;
}

bool send_net_control(const char *cmd, const char *iface, const ConfigStore *cfg,
                      const NetworkPaths &paths, bool live_exec, ui::String *out_msg) {
    if (!cmd || !iface || !iface[0]) return false;
    bool valid_cmd = (strcmp(cmd, "UP") == 0 || strcmp(cmd, "DOWN") == 0 ||
                      strcmp(cmd, "RENEW") == 0 || strcmp(cmd, "DHCP") == 0);
    if (!valid_cmd) return false;
    size_t ilen = 0;
    for (; iface[ilen]; ilen++) {
        unsigned char c = static_cast<unsigned char>(iface[ilen]);
        if (ilen >= 15 || !(isalnum(c) || c == '.' || c == '_' || c == '-' || c == ':')) {
            return false;
        }
    }
    if (!live_exec || (cfg && cfg->is_sandboxed())) {
        if (out_msg) {
            *out_msg = tr("settings.net.interface_control_disabled_in_host_s");
        }
        return false;
    }
    ui::String req = ui::String::format("%s %s\n", cmd, iface);
    ui::String resp;
    if (!send_unix_ctl_cmd(paths.ctl_sock, req.c_str(), &resp)) {
        if (out_msg) {
            *out_msg = tr("settings.net.cannot_reach_run_net_ctl_netd_inacti");
        }
        return false;
    }
    if (out_msg) *out_msg = resp;
    return strncmp(resp.c_str(), "ERR ", 4) != 0;
}

bool add_hosts_entry(const char *ip, const char *names, ConfigStore *cfg,
                     const NetworkPaths &paths, ui::String *out_err) {
    if (!ip || !ip[0] || !names || !names[0]) {
        if (out_err) *out_err = tr("settings.net.ip_and_hostname_are_required");
        return false;
    }
    struct in_addr a4;
    struct in6_addr a6;
    if (inet_pton(AF_INET, ip, &a4) != 1 && inet_pton(AF_INET6, ip, &a6) != 1) {
        if (out_err) *out_err = tr("settings.net.invalid_ip_address");
        return false;
    }
    ui::String clean_names;
    if (!normalize_hosts_names(names, &clean_names, out_err)) {
        return false;
    }
    ui::String target = cfg ? cfg->resolve_system_path(paths.hosts_path)
                            : ui::String(paths.hosts_path);
    ui::String body;
    FILE *f = fopen(target.c_str(), "r");
    if (!f && cfg && cfg->is_sandboxed()) {
        f = fopen(paths.hosts_path, "r");
    }
    if (f) {
        char buf[512];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
            body.append(buf, n);
        }
        fclose(f);
    }
    if (!body.empty() && body[body.size() - 1] != '\n') body.push_back('\n');
    body.append(ui::String::format("%s %s\n", ip, clean_names.c_str()).c_str());

    if (!ConfigStore::write_file_atomic(target.c_str(), body.c_str(), body.size())) {
        if (out_err) {
            *out_err = format_priv_error(
                tr("settings.net.failed_to_write_hosts"), errno);
        }
        return false;
    }
    return true;
}

bool remove_hosts_entry(const char *ip, const char *names, ConfigStore *cfg,
                        const NetworkPaths &paths, ui::String *out_err) {
    if (!ip || !ip[0] || !names || !names[0]) {
        if (out_err) *out_err = tr("settings.net.invalid_hosts_entry");
        return false;
    }
    ui::String target = cfg ? cfg->resolve_system_path(paths.hosts_path)
                            : ui::String(paths.hosts_path);
    FILE *f = fopen(target.c_str(), "r");
    if (!f && cfg && cfg->is_sandboxed()) {
        f = fopen(paths.hosts_path, "r");
    }
    if (!f) {
        if (out_err) {
            *out_err = format_priv_error(
                tr("settings.net.failed_to_read_hosts"), errno);
        }
        return false;
    }

    ui::String body;
    ui::String raw_line;
    bool removed = false;
    while (read_line_dynamic(f, &raw_line)) {
        if (!removed) {
            ui::String copy(raw_line);
            HostEntry e;
            if (parse_hosts_line(const_cast<char *>(copy.c_str()), &e) &&
                e.ip == ip && e.names == names) {
                removed = true;
                continue;
            }
        }
        body.append(raw_line);
        if (!raw_line.empty() && raw_line[raw_line.size() - 1] != '\n') {
            body.push_back('\n');
        }
    }
    fclose(f);
    if (!removed) {
        if (out_err) *out_err = tr("settings.net.hosts_entry_not_found");
        return false;
    }
    if (!ConfigStore::write_file_atomic(target.c_str(), body.c_str(), body.size())) {
        if (out_err) {
            *out_err = format_priv_error(
                tr("settings.net.failed_to_write_hosts"), errno);
        }
        return false;
    }
    return true;
}

bool save_resolv_nameservers(const ui::Vec<ui::String> &servers, ConfigStore *cfg,
                             const NetworkPaths &paths, ui::String *out_err) {
    if (servers.empty()) {
        if (out_err) {
            *out_err = tr("settings.net.enter_at_least_one_dns_address");
        }
        return false;
    }
    ui::String body("# Generated by Brisa Settings (manual DNS)\n");
    ui::String joined;
    for (size_t i = 0; i < servers.size(); i++) {
        struct in_addr a4;
        struct in6_addr a6;
        if (inet_pton(AF_INET, servers[i].c_str(), &a4) != 1 &&
            inet_pton(AF_INET6, servers[i].c_str(), &a6) != 1) {
            if (out_err) {
                *out_err = tr("settings.net.invalid_dns_ipv4_ipv6_address");
            }
            return false;
        }
        body.append(ui::String::format("nameserver %s\n", servers[i].c_str()).c_str());
        if (!joined.empty()) joined.push_back(',');
        joined.append(servers[i]);
    }
    ui::String target = cfg ? cfg->resolve_system_path(paths.resolv_path)
                            : ui::String(paths.resolv_path);
    if (!ConfigStore::write_file_atomic(target.c_str(), body.c_str(), body.size())) {
        if (out_err) {
            *out_err = format_priv_error(
                tr("settings.net.failed_to_save_resolv_conf"), errno);
        }
        return false;
    }
    if (cfg) {
        cfg->set_string("net.dns_mode", "manual");
        cfg->set_string("net.dns_servers", joined.c_str());
        cfg->save();
    }
    return true;
}

bool restore_dhcp_dns(ConfigStore *cfg, const NetworkPaths &paths, ui::String *out_err) {
    ui::String target = cfg ? cfg->resolve_system_path(paths.resolv_path)
                            : ui::String(paths.resolv_path);
    if (cfg && cfg->is_sandboxed()) {
        unlink(target.c_str());
        if (paths.run_resolv_path && paths.run_resolv_path[0]) {
            ui::Vec<ui::String> run_ns;
            parse_resolv_conf(paths.run_resolv_path, run_ns);
            if (!run_ns.empty()) {
                ui::String body("# Restored from DHCP\n");
                for (size_t i = 0; i < run_ns.size(); i++) {
                    body.append(ui::String::format("nameserver %s\n", run_ns[i].c_str()).c_str());
                }
                ConfigStore::write_file_atomic(target.c_str(), body.c_str(), body.size());
            }
        }
    } else {
        const char *run_target = (paths.run_resolv_path && paths.run_resolv_path[0])
                                     ? paths.run_resolv_path
                                     : "/run/resolv.conf";
        if (!ConfigStore::ensure_parent_dirs(target.c_str())) {
            if (out_err) {
                *out_err = format_priv_error(
                    tr("settings.net.failed_to_restore_dhcp_dns"), errno);
            }
            return false;
        }
        ui::String tmp_link = ui::String::format("%s.tmp.%d", target.c_str(), static_cast<int>(getpid()));
        unlink(tmp_link.c_str());
        if (symlink(run_target, tmp_link.c_str()) != 0 ||
            rename(tmp_link.c_str(), target.c_str()) != 0) {
            int err = errno;
            unlink(tmp_link.c_str());
            if (out_err) {
                *out_err = format_priv_error(
                    tr("settings.net.failed_to_restore_dhcp_dns"), err);
            }
            return false;
        }
    }
    if (cfg) {
        cfg->set_string("net.dns_mode", "dhcp");
        cfg->remove_key("net.dns_servers");
        cfg->save();
    }
    return true;
}

bool is_manual_dns_active(const ConfigStore *cfg, const NetworkPaths &paths) {
    if (cfg && cfg->get_string("net.dns_mode", "") == "manual") {
        return true;
    }
    ui::String target = cfg ? cfg->resolve_system_path(paths.resolv_path)
                            : ui::String(paths.resolv_path);
    struct stat st {};
    if (lstat(target.c_str(), &st) == 0 && !S_ISLNK(st.st_mode)) {
        return true;
    }
    return false;
}

bool run_firewall_action(const char *action, const ConfigStore *cfg, const NetworkPaths &paths,
                         bool live_exec, ui::String *out_text) {
    if (!action || !action[0]) return false;
    if (strcmp(action, "status") != 0 && (!live_exec || (cfg && cfg->is_sandboxed()))) {
        if (out_text) {
            *out_text = tr("settings.net.firewall_changes_disabled_in_host_sa");
        }
        return false;
    }
    const char *const argv[] = {paths.fwctl_bin, action, nullptr};
    ui::String cap;
    bool ok = run_tool_capture(paths.fwctl_bin, argv, &cap, 2500);
    if (out_text) {
        if (cap.empty() && !ok) {
            *out_text = tr("settings.net.fwctl_unavailable_in_current_runtime");
        } else {
            *out_text = ui::move(cap);
        }
    }
    return ok;
}

bool run_network_diagnostic(DiagnosticKind kind, const char *target, const NetworkPaths &paths,
                            ui::String *out_text) {
    if (!is_valid_diag_target(target, out_text)) {
        return false;
    }
    if (kind == DiagnosticKind::Ping) {
        const char *const argv[] = {paths.ping_bin, "-c", "1", "-W", "2", target, nullptr};
        ui::String cap;
        if (run_tool_capture(paths.ping_bin, argv, &cap, 3000)) {
            if (out_text) *out_text = ui::move(cap);
            return true;
        }
        if (strcmp(paths.ping_bin, "/bin/ping") != 0 && access("/bin/ping", X_OK) == 0) {
            const char *const host_ping[] = {"/bin/ping", "-c", "1", "-W", "2", target, nullptr};
            if (run_tool_capture("/bin/ping", host_ping, &cap, 3000)) {
                if (out_text) *out_text = ui::move(cap);
                return true;
            }
        }
        if (out_text) *out_text = cap.empty() ? ui::String("Ping failed or unavailable") : cap;
        return false;
    }

    /* DNS lookup: try nslookup binary, or direct POSIX getaddrinfo fallback. */
    const char *const argv[] = {paths.nslookup_bin, target, nullptr};
    ui::String cap;
    if (run_tool_capture(paths.nslookup_bin, argv, &cap, 3000) && !cap.empty()) {
        if (out_text) *out_text = ui::move(cap);
        return true;
    }
    return resolve_dns_getaddrinfo(target, out_text);
}

void cancel_network_diagnostic(AsyncNetworkDiagTask *task) {
    if (!task) return;
    if (task->loop) {
        if (task->fd_watch != 0) {
            task->loop->remove_fd(task->fd_watch);
            task->fd_watch = 0;
        }
        if (task->timeout_id != 0) {
            task->loop->cancel_timer(task->timeout_id);
            task->timeout_id = 0;
        }
    }
    if (task->pipe_fd >= 0) {
        close(task->pipe_fd);
        task->pipe_fd = -1;
    }
    if (task->pid > 0) {
        kill(task->pid, SIGKILL);
        int st = 0;
        while (waitpid(task->pid, &st, 0) < 0 && errno == EINTR) {
        }
        task->pid = -1;
    }
    task->output.clear();
    task->on_done = nullptr;
    task->loop = nullptr;
}

bool start_network_diagnostic_async(DiagnosticKind kind, const char *target, ui::EventLoop *loop,
                                    AsyncNetworkDiagTask *task,
                                    ui::Callback<void(bool ok, const ui::String &output)> on_done,
                                    const NetworkPaths &paths) {
    if (!task) return false;
    cancel_network_diagnostic(task);

    ui::String err;
    if (!is_valid_diag_target(target, &err)) {
        if (on_done) on_done(false, err);
        return false;
    }
    if (!loop) {
        ui::String out;
        bool ok = run_network_diagnostic(kind, target, paths, &out);
        if (on_done) on_done(ok, out);
        return true;
    }

    const char *exec_bin = nullptr;
    if (kind == DiagnosticKind::Ping) {
        if (paths.ping_bin && access(paths.ping_bin, X_OK) == 0) {
            exec_bin = paths.ping_bin;
        } else if (access("/bin/ping", X_OK) == 0) {
            exec_bin = "/bin/ping";
        } else {
            if (on_done) on_done(false, ui::String("Ping failed or unavailable"));
            return false;
        }
    } else if (paths.nslookup_bin && access(paths.nslookup_bin, X_OK) == 0) {
        exec_bin = paths.nslookup_bin;
    }

    int pfd[2];
    if (pipe2(pfd, O_NONBLOCK | O_CLOEXEC) != 0) {
        ui::String out;
        bool ok = run_network_diagnostic(kind, target, paths, &out);
        if (on_done) on_done(ok, out);
        return true;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        if (on_done) on_done(false, ui::String("fork() failed for diagnostic"));
        return false;
    }
    if (pid == 0) {
        close(pfd[0]);
        int fl = fcntl(pfd[1], F_GETFL, 0);
        if (fl >= 0) fcntl(pfd[1], F_SETFL, fl & ~O_NONBLOCK);
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);
        if (kind == DiagnosticKind::Ping) {
            const char *const argv[] = {exec_bin, "-c", "1", "-W", "2", target, nullptr};
            execv(exec_bin, const_cast<char *const *>(argv));
            _exit(127);
        }
        if (exec_bin) {
            const char *const argv[] = {exec_bin, target, nullptr};
            execv(exec_bin, const_cast<char *const *>(argv));
        }
        ui::String res;
        bool dns_ok = resolve_dns_getaddrinfo(target, &res);
        if (!res.empty()) {
            ssize_t wr = write(STDOUT_FILENO, res.c_str(), res.size());
            (void)wr;
        }
        _exit(dns_ok ? 0 : 1);
    }

    close(pfd[1]);
    task->pid = pid;
    task->pipe_fd = pfd[0];
    task->kind = kind;
    task->target = target;
    task->output.clear();
    task->loop = loop;
    task->on_done = ui::move(on_done);

    task->fd_watch = loop->add_fd(task->pipe_fd, POLLIN | POLLHUP, [task](short) {
        char buf[512];
        bool eof = false;
        while (task->pipe_fd >= 0) {
            ssize_t n = read(task->pipe_fd, buf, sizeof(buf) - 1);
            if (n > 0) {
                if (task->output.size() < 8192) {
                    task->output.append(buf, static_cast<size_t>(n));
                }
            } else if (n == 0) {
                eof = true;
                break;
            } else {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                    break;
                }
                eof = true;
                break;
            }
        }
        if (eof) {
            finish_async_diag(task, false);
        }
    });

    task->timeout_id = loop->add_timer(3000, 0, [task]() { finish_async_diag(task, true); });
    return true;
}

} // namespace settings
