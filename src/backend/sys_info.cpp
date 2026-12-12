#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "backend/sys_info.hpp"

#include "i18n_local.hpp"

#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

namespace settings {

namespace {

bool read_trimmed_line(const char *path, ui::String *out) {
    if (!path || !out) return false;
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

bool read_uint64_file(const char *path, uint64_t *out) {
    ui::String s;
    if (!read_trimmed_line(path, &s) || s.empty()) return false;
    unsigned long long val = 0;
    if (sscanf(s.c_str(), "%llu", &val) != 1) return false;
    *out = static_cast<uint64_t>(val);
    return true;
}

ui::String join_path(const char *dir, const char *rel) {
    if (!dir || !dir[0]) return ui::String(rel ? rel : "");
    ui::String p(dir);
    if (!rel || !rel[0]) return p;
    bool dir_slash = !p.empty() && p[p.size() - 1] == '/';
    bool rel_slash = (rel[0] == '/');
    if (!dir_slash && !rel_slash) {
        p.push_back('/');
        p.append(rel);
    } else if (dir_slash && rel_slash) {
        p.append(rel + 1);
    } else {
        p.append(rel);
    }
    return p;
}

ui::String resolve_cfg_path(const ConfigStore *cfg, const char *abs_path) {
    if (cfg) return cfg->resolve_system_path(abs_path);
    return ui::String(abs_path ? abs_path : "");
}

void parse_cpuinfo(const char *path, ui::String *out_model, int32_t *out_cores) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[512];
    int32_t count = 0;
    ui::String model;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "processor", 9) == 0) {
            count++;
        } else if (model.empty() && strncmp(line, "model name", 10) == 0) {
            const char *colon = strchr(line, ':');
            if (colon) {
                colon++;
                while (*colon == ' ' || *colon == '\t') colon++;
                size_t len = strlen(colon);
                while (len > 0 && (colon[len - 1] == '\n' || colon[len - 1] == '\r' ||
                                   colon[len - 1] == ' ')) {
                    len--;
                }
                model = ui::String(colon, len);
            }
        }
    }
    fclose(f);
    if (!model.empty() && out_model) {
        *out_model = model;
    }
    if (count > 0 && out_cores) {
        *out_cores = count;
    }
}

void parse_meminfo(const char *path, SysInfoSnapshot *s) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        unsigned long long val = 0;
        if (sscanf(line, "MemTotal: %llu kB", &val) == 1) {
            s->mem_total_kb = val;
        } else if (sscanf(line, "MemAvailable: %llu kB", &val) == 1) {
            s->mem_avail_kb = val;
        } else if (sscanf(line, "SwapTotal: %llu kB", &val) == 1) {
            s->swap_total_kb = val;
        } else if (sscanf(line, "SwapFree: %llu kB", &val) == 1) {
            s->swap_free_kb = val;
        }
    }
    fclose(f);
}

void parse_os_release(const char *path, SysInfoSnapshot *s) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        const char *eq = strchr(line, '=');
        if (!eq) continue;
        ui::String val(eq + 1);
        if (val.size() >= 2 && val[0] == '"' && val[val.size() - 1] == '"') {
            val = ui::String(val.c_str() + 1, val.size() - 2);
        }
        if (strncmp(line, "NAME=", 5) == 0 && !val.empty()) {
            s->os_name = val;
        } else if (strncmp(line, "VERSION_ID=", 11) == 0 && !val.empty()) {
            s->os_version = val;
        } else if (s->os_version.empty() && strncmp(line, "VERSION=", 8) == 0 && !val.empty()) {
            s->os_version = val;
        }
    }
    fclose(f);
}

void parse_power_supplies(const char *sys_root, SysInfoSnapshot *s) {
    ui::String dir_path = join_path(sys_root, "class/power_supply");
    DIR *d = opendir(dir_path.c_str());
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        ui::String base = join_path(dir_path.c_str(), ent->d_name);
        ui::String type;
        if (!read_trimmed_line(join_path(base.c_str(), "type").c_str(), &type)) continue;
        if (strcmp(type.c_str(), "Mains") == 0) {
            uint64_t online = 0;
            if (read_uint64_file(join_path(base.c_str(), "online").c_str(), &online)) {
                s->ac_online = (online != 0);
            }
        } else if (strcmp(type.c_str(), "Battery") == 0 && !s->battery_present) {
            uint64_t cap = 0;
            if (read_uint64_file(join_path(base.c_str(), "capacity").c_str(), &cap)) {
                s->battery_present = true;
                s->battery_pct = cap > 100 ? 100 : static_cast<int32_t>(cap);
                ui::String st;
                if (read_trimmed_line(join_path(base.c_str(), "status").c_str(), &st)) {
                    s->battery_status = st;
                    s->battery_charging = (strcmp(st.c_str(), "Charging") == 0);
                }
            }
        }
    }
    closedir(d);
}

} // namespace

SysInfoSnapshot collect_sys_info(const ConfigStore *cfg, const SysInfoPaths &paths) {
    SysInfoSnapshot s;
    s.is_brisa_runtime = ConfigStore::is_brisa_os_runtime();
    s.is_sandboxed = (cfg != nullptr && cfg->is_sandboxed());
    s.os_name = "BrisaOS";
    s.os_version = "0.11";

    /* Hostname: check sandboxed/system /etc/hostname first, then kernel gethostname(). */
    ui::String hpath = resolve_cfg_path(cfg, paths.hostname_path);
    ui::String hfile;
    if (read_trimmed_line(hpath.c_str(), &hfile) && !hfile.empty()) {
        s.hostname = hfile;
    } else if (cfg && cfg->is_sandboxed() &&
               read_trimmed_line(paths.hostname_path, &hfile) && !hfile.empty()) {
        s.hostname = hfile;
    } else {
        char hbuf[128] = {};
        if (gethostname(hbuf, sizeof(hbuf) - 1) == 0 && hbuf[0]) {
            s.hostname = hbuf;
        } else {
            s.hostname = "brisa";
        }
    }

    ui::String osrel = resolve_cfg_path(cfg, paths.os_release_path);
    parse_os_release(osrel.c_str(), &s);

    struct utsname u;
    memset(&u, 0, sizeof(u));
    if (uname(&u) == 0) {
        s.kernel_name = u.sysname;
        s.kernel_release = u.release;
        s.arch = u.machine;
    } else {
        s.kernel_name = "Linux";
        s.kernel_release = "6.18";
        s.arch = "x86_64";
    }

    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    s.cpu_cores = (ncpu > 0 && ncpu < 4096) ? static_cast<int32_t>(ncpu) : 1;
    s.cpu_model = s.arch;
    parse_cpuinfo(join_path(paths.proc_root, "cpuinfo").c_str(), &s.cpu_model, &s.cpu_cores);

    parse_meminfo(join_path(paths.proc_root, "meminfo").c_str(), &s);

    /* zram0 stats from /sys/block/zram0/{disksize,mm_stat}. */
    ui::String zram_dir = join_path(paths.sys_root, "block/zram0");
    uint64_t disk_sz = 0;
    if (read_uint64_file(join_path(zram_dir.c_str(), "disksize").c_str(), &disk_sz) &&
        disk_sz > 0) {
        s.zram_present = true;
        s.zram_disk_bytes = disk_sz;
        ui::String mm;
        if (read_trimmed_line(join_path(zram_dir.c_str(), "mm_stat").c_str(), &mm)) {
            unsigned long long orig = 0, compr = 0, mem_used = 0;
            if (sscanf(mm.c_str(), "%llu %llu %llu", &orig, &compr, &mem_used) >= 2) {
                s.zram_orig_data_bytes = orig;
                s.zram_compr_data_bytes = compr;
                s.zram_mem_used_bytes = mem_used;
            }
        }
    }

    /* Uptime from /proc/uptime. */
    ui::String up_line;
    if (read_trimmed_line(join_path(paths.proc_root, "uptime").c_str(), &up_line)) {
        double secs = 0.0;
        if (sscanf(up_line.c_str(), "%lf", &secs) == 1 && secs >= 0.0) {
            s.uptime_seconds = static_cast<uint64_t>(secs);
        }
    } else {
        struct timespec ts {};
        if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0 && ts.tv_sec > 0) {
            s.uptime_seconds = static_cast<uint64_t>(ts.tv_sec);
        }
    }

    /* Boot mode (/sys/firmware/efi presence) & /proc/cmdline. */
    struct stat efi_st {};
    ui::String efi_path = join_path(paths.sys_root, "firmware/efi");
    s.uefi_boot = (stat(efi_path.c_str(), &efi_st) == 0);
    read_trimmed_line(join_path(paths.proc_root, "cmdline").c_str(), &s.kernel_cmdline);

    parse_power_supplies(paths.sys_root, &s);
    return s;
}

bool validate_hostname(const char *hostname, ui::String *out_err) {
    if (!hostname || !hostname[0]) {
        if (out_err) {
            *out_err = loc_str("Hostname cannot be empty", "El nombre de equipo no puede estar vacío");
        }
        return false;
    }
    size_t len = strlen(hostname);
    if (len > 63) {
        if (out_err) {
            *out_err = loc_str("Hostname must be 63 characters or fewer",
                               "El nombre debe tener como máximo 63 caracteres");
        }
        return false;
    }
    if (hostname[0] == '-' || hostname[len - 1] == '-') {
        if (out_err) {
            *out_err = loc_str("Hostname cannot start or end with a hyphen",
                               "El nombre no puede empezar ni terminar con guion");
        }
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = static_cast<unsigned char>(hostname[i]);
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-';
        if (!ok) {
            if (out_err) {
                *out_err = loc_str("Only letters, numbers, and '-' are allowed",
                                   "Solo se permiten letras, números y '-'");
            }
            return false;
        }
    }
    return true;
}

bool apply_hostname(const char *hostname, ConfigStore *cfg, const SysInfoPaths &paths,
                    ui::String *out_err) {
    if (!validate_hostname(hostname, out_err)) {
        return false;
    }
    ui::String target = resolve_cfg_path(cfg, paths.hostname_path);
    ui::String body = ui::String::format("%s\n", hostname);
    if (!ConfigStore::write_file_atomic(target.c_str(), body.c_str(), body.size())) {
        if (out_err) {
            *out_err = ui::String::format("%s (%s)",
                                          loc_str("Failed to write hostname",
                                                  "No se pudo guardar el nombre de equipo"),
                                          strerror(errno));
        }
        return false;
    }
    /* Only update the live kernel UTS hostname when running outside sandbox mode. */
    if (!cfg || !cfg->is_sandboxed()) {
        if (sethostname(hostname, strlen(hostname)) != 0) {
            if (out_err) {
                *out_err = ui::String::format("%s (%s)",
                                              loc_str("Saved /etc/hostname but sethostname failed",
                                                      "Guardado en archivo, falló sethostname"),
                                              strerror(errno));
            }
            return false;
        }
    }
    return true;
}

bool request_power_action(PowerAction action, const ConfigStore *cfg, bool live_exec,
                          ui::String *out_err) {
    if (!live_exec || (cfg && cfg->is_sandboxed())) {
        if (out_err) {
            *out_err = loc_str("Power actions are disabled in host sandbox mode",
                               "Las acciones de energía están deshabilitadas en modo sandbox");
        }
        return false;
    }
    int sig = (action == PowerAction::Reboot) ? SIGUSR2 : SIGTERM;
    if (kill(1, sig) != 0) {
        if (out_err) {
            *out_err = ui::String::format("%s: %s",
                                          loc_str("Failed to signal init",
                                                  "Error al enviar señal a init"),
                                          strerror(errno));
        }
        return false;
    }
    return true;
}

ui::String format_bytes_human(uint64_t bytes) {
    const double gib = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    if (gib >= 1.0) {
        return ui::String::format("%.1f GiB", gib);
    }
    const double mib = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (mib >= 1.0) {
        return ui::String::format("%.0f MiB", mib);
    }
    const double kib = static_cast<double>(bytes) / 1024.0;
    return ui::String::format("%.0f KiB", kib);
}

ui::String format_kib_human(uint64_t kib) {
    return format_bytes_human(kib * 1024ULL);
}

ui::String format_uptime_human(uint64_t seconds, bool spanish) {
    uint64_t days = seconds / 86400ULL;
    uint64_t hours = (seconds % 86400ULL) / 3600ULL;
    uint64_t mins = (seconds % 3600ULL) / 60ULL;
    uint64_t secs = seconds % 60ULL;
    if (days > 0) {
        return spanish ? ui::String::format("%llud %lluh %llum",
                                            static_cast<unsigned long long>(days),
                                            static_cast<unsigned long long>(hours),
                                            static_cast<unsigned long long>(mins))
                       : ui::String::format("%llud %lluh %llum",
                                            static_cast<unsigned long long>(days),
                                            static_cast<unsigned long long>(hours),
                                            static_cast<unsigned long long>(mins));
    }
    if (hours > 0) {
        return ui::String::format("%lluh %llum", static_cast<unsigned long long>(hours),
                                  static_cast<unsigned long long>(mins));
    }
    if (mins > 0) {
        return ui::String::format("%llum %llus", static_cast<unsigned long long>(mins),
                                  static_cast<unsigned long long>(secs));
    }
    return ui::String::format("%llus", static_cast<unsigned long long>(secs));
}

ui::String format_specs_summary(const SysInfoSnapshot &s, bool spanish) {
    ui::String ram = format_kib_human(s.mem_total_kb);
    ui::String up = format_uptime_human(s.uptime_seconds, spanish);
    ui::String out = ui::String::format(
        "%s %s\n%s: %s\nKernel: %s %s (%s)\nCPU: %s (%d cores)\nRAM: %s\n%s: %s\n%s: %s",
        s.os_name.c_str(), s.os_version.c_str(),
        spanish ? "Equipo" : "Host", s.hostname.c_str(),
        s.kernel_name.c_str(), s.kernel_release.c_str(), s.arch.c_str(),
        s.cpu_model.c_str(), s.cpu_cores, ram.c_str(),
        spanish ? "Arranque" : "Boot", s.uefi_boot ? "UEFI" : "BIOS",
        spanish ? "Actividad" : "Uptime", up.c_str());
    if (s.zram_present) {
        out.append(ui::String::format("\nzram: %s (%s -> %s)",
                                      format_bytes_human(s.zram_disk_bytes).c_str(),
                                      format_bytes_human(s.zram_orig_data_bytes).c_str(),
                                      format_bytes_human(s.zram_compr_data_bytes).c_str())
                       .c_str());
    }
    return out;
}

} // namespace settings
