#include "backend/time_locale.hpp"

#include "i18n_local.hpp"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/rtc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace settings {

namespace {

void trim_ascii_inplace(char *s) {
    if (!s) return;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r' || s[len - 1] == ' ' ||
                       s[len - 1] == '\t')) {
        s[--len] = '\0';
    }
    size_t start = 0;
    while (s[start] == ' ' || s[start] == '\t') start++;
    if (start > 0) memmove(s, s + start, len - start + 1);
}

bool should_skip_zone_entry(const char *name) {
    if (!name || name[0] == '\0' || name[0] == '.') return true;
    if (strcmp(name, "posix") == 0 || strcmp(name, "right") == 0 ||
        strcmp(name, "posixrules") == 0 || strcmp(name, "localtime") == 0 ||
        strcmp(name, "leapseconds") == 0 || strcmp(name, "tzdata.zi") == 0 ||
        strcmp(name, "SECURITY") == 0) {
        return true;
    }
    size_t len = strlen(name);
    if (len > 4 && strcmp(name + len - 4, ".tab") == 0) return true;
    if (len > 5 && strcmp(name + len - 5, ".list") == 0) return true;
    return false;
}

ui::String format_city_label(const char *raw_rest) {
    if (!raw_rest || !raw_rest[0]) return ui::String("UTC");
    ui::String out;
    for (const char *p = raw_rest; *p; p++) {
        if (*p == '_') {
            out.push_back(' ');
        } else if (*p == '/') {
            out.append(" / ");
        } else {
            out.push_back(*p);
        }
    }
    return out;
}

void scan_zone_dir(const char *base_dir, const char *rel_prefix, int depth,
                   ui::Vec<ZoneEntry> &out) {
    if (depth > 4 || out.size() >= 1024) return;
    ui::String dir_path =
        (rel_prefix && rel_prefix[0]) ? ui::String::format("%s/%s", base_dir, rel_prefix)
                                      : ui::String(base_dir);
    DIR *d = opendir(dir_path.c_str());
    if (!d) return;

    struct dirent *de = nullptr;
    while ((de = readdir(d)) != nullptr) {
        if (should_skip_zone_entry(de->d_name)) continue;
        ui::String rel =
            (rel_prefix && rel_prefix[0])
                ? ui::String::format("%s/%s", rel_prefix, de->d_name)
                : ui::String(de->d_name);
        ui::String full = ui::String::format("%s/%s", base_dir, rel.c_str());

        struct stat st;
        if (lstat(full.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            scan_zone_dir(base_dir, rel.c_str(), depth + 1, out);
        } else if (S_ISREG(st.st_mode) || S_ISLNK(st.st_mode)) {
            /* Keep standard IANA Region/City entries plus UTC. */
            const char *slash = strchr(rel.c_str(), '/');
            if (!slash && strcmp(rel.c_str(), "UTC") != 0) continue;
            ZoneEntry ze;
            ze.id = rel;
            if (!slash) {
                ze.region = "UTC";
                ze.city = "Universal Coordinated Time";
            } else {
                ze.region = ui::String(rel.c_str(), static_cast<size_t>(slash - rel.c_str()));
                ze.city = format_city_label(slash + 1);
            }
            out.push_back(ui::move(ze));
        }
    }
    closedir(d);
}

int32_t zone_sort_cmp(const ZoneEntry &a, const ZoneEntry &b) {
    bool a_utc = (strcmp(a.id.c_str(), "UTC") == 0);
    bool b_utc = (strcmp(b.id.c_str(), "UTC") == 0);
    if (a_utc != b_utc) return a_utc ? -1 : 1;
    return strcmp(a.id.c_str(), b.id.c_str());
}

void sort_zones(ui::Vec<ZoneEntry> &zones) {
    for (size_t i = 1; i < zones.size(); i++) {
        ZoneEntry key = ui::move(zones[i]);
        size_t j = i;
        while (j > 0 && zone_sort_cmp(zones[j - 1], key) > 0) {
            zones[j] = ui::move(zones[j - 1]);
            j--;
        }
        zones[j] = ui::move(key);
    }
}

bool contains_folded(const char *haystack, const ui::String &folded_needle) {
    if (folded_needle.empty()) return true;
    if (!haystack) return false;
    ui::String folded_h = fold_ascii_lower(haystack);
    return strstr(folded_h.c_str(), folded_needle.c_str()) != nullptr;
}

bool is_leap_year(int32_t y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

int32_t days_in_month(int32_t y, int32_t m) {
    static constexpr int32_t DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 0;
    if (m == 2 && is_leap_year(y)) return 29;
    return DAYS[m - 1];
}

int32_t count_lang_entries(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[512];
    int32_t count = 0;
    while (fgets(line, sizeof(line), f)) {
        trim_ascii_inplace(line);
        if (line[0] == '\0' || line[0] == '#') continue;
        if (strchr(line, '=') != nullptr) count++;
    }
    fclose(f);
    return count;
}

const char *friendly_locale_name(const char *code) {
    if (!code) return "";
    if (strcmp(code, "en") == 0) return "English";
    if (strcmp(code, "es") == 0) return "Español";
    if (strcmp(code, "pt") == 0) return "Português";
    if (strcmp(code, "fr") == 0) return "Français";
    if (strcmp(code, "de") == 0) return "Deutsch";
    return code;
}

void scan_lang_dir_into(const char *dir_path, ui::Vec<LocaleCatalogEntry> &out) {
    DIR *d = opendir(dir_path);
    if (!d) return;
    struct dirent *de = nullptr;
    while ((de = readdir(d)) != nullptr) {
        size_t len = strlen(de->d_name);
        if (len <= 5 || strcmp(de->d_name + len - 5, ".lang") != 0) continue;
        ui::String code(de->d_name, len - 5);
        ui::String full = ui::String::format("%s/%s", dir_path, de->d_name);
        int32_t cnt = count_lang_entries(full.c_str());

        bool dup = false;
        for (size_t i = 0; i < out.size(); i++) {
            if (strcmp(out[i].code.c_str(), code.c_str()) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) continue;

        LocaleCatalogEntry e;
        e.code = ui::move(code);
        e.display_name = ui::String::format("%s (%s)", friendly_locale_name(e.code.c_str()),
                                            e.code.c_str());
        e.string_count = cnt;
        out.push_back(ui::move(e));
    }
    closedir(d);
}

bool copy_file_atomic(const char *src_path, const char *dst_path, ui::String *err_out) {
    FILE *src = fopen(src_path, "rb");
    if (!src) {
        if (err_out) {
            *err_out = ui::String::format("Failed to open zone file %s: %s", src_path,
                                          strerror(errno));
        }
        return false;
    }
    ui::String tmp;
    int fd = -1;
    for (int attempt = 0; attempt < 16; attempt++) {
        uint64_t nonce = 0;
        if (getrandom(&nonce, sizeof(nonce), 0) != static_cast<ssize_t>(sizeof(nonce))) {
            nonce = static_cast<uint64_t>(time(nullptr)) ^ static_cast<uint64_t>(getpid()) ^
                    static_cast<uint64_t>(attempt);
        }
        tmp = ui::String::format("%s.tmp.%d.%08llx", dst_path, static_cast<int>(getpid()),
                                 static_cast<unsigned long long>(nonce));
        fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (fd >= 0 || errno != EEXIST) {
            break;
        }
    }
    if (fd < 0) {
        fclose(src);
        if (err_out) {
            *err_out = ui::String::format("Failed to create temp file %s: %s", tmp.c_str(),
                                          strerror(errno));
        }
        return false;
    }
    char buf[4096];
    bool ok = true;
    while (true) {
        size_t n = fread(buf, 1, sizeof(buf), src);
        if (n > 0) {
            size_t off = 0;
            while (off < n) {
                ssize_t w = write(fd, buf + off, n - off);
                if (w <= 0) {
                    ok = false;
                    break;
                }
                off += static_cast<size_t>(w);
            }
            if (!ok) break;
        }
        if (n < sizeof(buf)) {
            if (ferror(src)) ok = false;
            break;
        }
    }
    fsync(fd);
    close(fd);
    fclose(src);
    if (!ok || rename(tmp.c_str(), dst_path) != 0) {
        unlink(tmp.c_str());
        if (err_out) {
            *err_out = ui::String::format("Failed to write %s: %s", dst_path, strerror(errno));
        }
        return false;
    }
    return true;
}

} // namespace

TimeLocalePaths default_time_locale_paths(const ConfigStore *cfg) {
    TimeLocalePaths p;
    p.zoneinfo_dir = "/usr/share/zoneinfo";
    p.localtime_path =
        cfg ? cfg->resolve_system_path("/etc/localtime") : ui::String("/etc/localtime");
    p.timezone_file_path =
        cfg ? cfg->resolve_system_path("/etc/timezone") : ui::String("/etc/timezone");
    p.locale_dir = "/usr/share/locale";
    return p;
}

bool is_valid_timezone_id(const char *zone) {
    if (!zone || !zone[0]) return false;
    size_t len = strlen(zone);
    if (len > 96 || zone[0] == '/' || zone[len - 1] == '/') return false;
    if (strstr(zone, "..") != nullptr || strstr(zone, "//") != nullptr) return false;
    for (size_t i = 0; i < len; i++) {
        char c = zone[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '/' || c == '_' || c == '+' || c == '-' || c == '.';
        if (!ok) return false;
    }
    return true;
}

ui::Vec<ZoneEntry> scan_timezones(const TimeLocalePaths &paths) {
    ui::Vec<ZoneEntry> out;
    if (!paths.zoneinfo_dir.empty()) {
        scan_zone_dir(paths.zoneinfo_dir.c_str(), "", 0, out);
    }
    sort_zones(out);
    if (out.empty()) {
        ZoneEntry utc;
        utc.id = "UTC";
        utc.region = "UTC";
        utc.city = "Universal Coordinated Time";
        out.push_back(ui::move(utc));
    }
    return out;
}

ui::Vec<ui::String> collect_zone_regions(const ui::Vec<ZoneEntry> &zones) {
    ui::Vec<ui::String> regions;
    for (size_t i = 0; i < zones.size(); i++) {
        bool exists = false;
        for (size_t j = 0; j < regions.size(); j++) {
            if (strcmp(regions[j].c_str(), zones[i].region.c_str()) == 0) {
                exists = true;
                break;
            }
        }
        if (!exists) regions.push_back(zones[i].region);
    }
    return regions;
}

ui::Vec<ZoneEntry> filter_zones(const ui::Vec<ZoneEntry> &zones, const char *region,
                                const char *query) {
    ui::Vec<ZoneEntry> filtered;
    bool all_regions = (!region || !region[0] || strcmp(region, "All") == 0);
    ui::String folded_q = (query && query[0]) ? fold_ascii_lower(query) : ui::String("");

    for (size_t i = 0; i < zones.size(); i++) {
        if (!all_regions && strcmp(zones[i].region.c_str(), region) != 0) continue;
        if (!folded_q.empty() && !contains_folded(zones[i].id.c_str(), folded_q) &&
            !contains_folded(zones[i].city.c_str(), folded_q)) {
            continue;
        }
        filtered.push_back(zones[i]);
    }
    return filtered;
}

ui::String detect_current_timezone(const TimeLocalePaths &paths, const ConfigStore *cfg) {
    if (!paths.localtime_path.empty()) {
        char link_buf[512];
        ssize_t n = readlink(paths.localtime_path.c_str(), link_buf, sizeof(link_buf) - 1);
        if (n > 0) {
            link_buf[n] = '\0';
            const char *marker = "zoneinfo/";
            const char *hit = strstr(link_buf, marker);
            if (hit) {
                const char *cand = hit + strlen(marker);
                if (is_valid_timezone_id(cand)) return ui::String(cand);
            }
        }
    }

    if (!paths.timezone_file_path.empty()) {
        FILE *f = fopen(paths.timezone_file_path.c_str(), "r");
        if (f) {
            char buf[128] = "";
            if (fgets(buf, sizeof(buf), f)) {
                trim_ascii_inplace(buf);
                if (is_valid_timezone_id(buf)) {
                    fclose(f);
                    return ui::String(buf);
                }
            }
            fclose(f);
        }
    }

    if (cfg) {
        ui::String saved = cfg->get_string("time.zone", "");
        if (is_valid_timezone_id(saved.c_str())) return saved;
    }
    return ui::String("UTC");
}

bool apply_timezone(const char *zone, ConfigStore *cfg, const TimeLocalePaths &paths,
                    ui::String *err_out) {
    if (!is_valid_timezone_id(zone)) {
        if (err_out) *err_out = "Invalid time zone identifier";
        return false;
    }

    ui::String src = ui::String::format("%s/%s", paths.zoneinfo_dir.c_str(), zone);
    struct stat st;
    if (stat(src.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        if (err_out) {
            *err_out = ui::String::format("Time zone file not found: %s", src.c_str());
        }
        return false;
    }

    if (!paths.localtime_path.empty()) {
        if (!ConfigStore::ensure_parent_dirs(paths.localtime_path.c_str())) {
            if (err_out) *err_out = "Failed to prepare parent directory for /etc/localtime";
            return false;
        }
        ui::String tmp_link = ui::String::format("%s.tmp.%d", paths.localtime_path.c_str(),
                                               static_cast<int>(getpid()));
        unlink(tmp_link.c_str());

        bool linked = false;
        if (strcmp(paths.zoneinfo_dir.c_str(), "/usr/share/zoneinfo") == 0) {
            ui::String target =
                ui::String::format("/usr/share/zoneinfo/%s", zone);
            if (symlink(target.c_str(), tmp_link.c_str()) == 0) {
                if (rename(tmp_link.c_str(), paths.localtime_path.c_str()) == 0) {
                    linked = true;
                } else {
                    unlink(tmp_link.c_str());
                }
            }
        }
        if (!linked && !copy_file_atomic(src.c_str(), paths.localtime_path.c_str(), err_out)) {
            return false;
        }
    }

    if (!paths.timezone_file_path.empty()) {
        ui::String tz_txt = ui::String::format("%s\n", zone);
        if (!ConfigStore::write_file_atomic(paths.timezone_file_path.c_str(), tz_txt.c_str(),
                                            tz_txt.size())) {
            if (err_out) *err_out = "Failed to update /etc/timezone";
            return false;
        }
    }

    /* Update process TZ so localtime_r() reflects the selection immediately without mutating host. */
    ui::String tz_env = ui::String::format(":%s", src.c_str());
    setenv("TZ", tz_env.c_str(), 1);
    tzset();

    if (cfg) {
        cfg->set_string("time.zone", zone);
        cfg->save();
    }
    return true;
}

bool apply_manual_datetime(int32_t year, int32_t month, int32_t day, int32_t hour, int32_t minute,
                           int32_t second, const ConfigStore *cfg, bool live_exec,
                           ui::String *err_out) {
    if (year < 1970 || year > 2099 || month < 1 || month > 12) {
        if (err_out) *err_out = "Year must be 1970-2099 and month 1-12";
        return false;
    }
    int32_t max_d = days_in_month(year, month);
    if (day < 1 || day > max_d) {
        if (err_out) {
            *err_out = ui::String::format("Day must be between 1 and %d for %04d-%02d", max_d,
                                          year, month);
        }
        return false;
    }
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
        if (err_out) *err_out = "Time fields out of range (00:00:00 - 23:59:59)";
        return false;
    }

    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_sec = second;
    t.tm_isdst = -1;

    time_t epoch = mktime(&t);
    if (epoch == static_cast<time_t>(-1)) {
        if (err_out) *err_out = "Calendar timestamp could not be converted";
        return false;
    }

    if (!live_exec || (cfg && cfg->is_sandboxed())) {
        if (err_out) {
            *err_out = "Simulated only in preview sandbox; live clock_settime requires BrisaOS";
        }
        return false;
    }

    struct timespec ts;
    ts.tv_sec = epoch;
    ts.tv_nsec = 0;
    if (clock_settime(CLOCK_REALTIME, &ts) != 0) {
        if (err_out) {
            *err_out = ui::String::format("clock_settime failed: %s", strerror(errno));
        }
        return false;
    }

    /* Best-effort sync to hardware RTC in UTC so time persists across reboots (see init/rtc.c). */
    struct tm utc;
    if (gmtime_r(&epoch, &utc)) {
        int rtc_fd = open("/dev/rtc0", O_WRONLY | O_CLOEXEC);
        if (rtc_fd < 0) {
            rtc_fd = open("/dev/rtc", O_WRONLY | O_CLOEXEC);
        }
        if (rtc_fd >= 0) {
            struct rtc_time rt{};
            rt.tm_sec = utc.tm_sec;
            rt.tm_min = utc.tm_min;
            rt.tm_hour = utc.tm_hour;
            rt.tm_mday = utc.tm_mday;
            rt.tm_mon = utc.tm_mon;
            rt.tm_year = utc.tm_year;
            ioctl(rtc_fd, RTC_SET_TIME, &rt);
            close(rtc_fd);
        }
    }
    return true;
}

ui::Vec<LocaleCatalogEntry> scan_locale_catalogs(const TimeLocalePaths &paths) {
    ui::Vec<LocaleCatalogEntry> out;
    if (!paths.locale_dir.empty()) {
        scan_lang_dir_into(paths.locale_dir.c_str(), out);
    }
    if (out.empty() && strcmp(paths.locale_dir.c_str(), "/usr/share/locale") == 0) {
        scan_lang_dir_into("../../os/share/locale", out);
        scan_lang_dir_into("../os/share/locale", out);
    }
    if (out.empty()) {
        LocaleCatalogEntry en;
        en.code = "en";
        en.display_name = "English (en)";
        en.string_count = 0;
        out.push_back(ui::move(en));

        LocaleCatalogEntry es;
        es.code = "es";
        es.display_name = "Español (es)";
        es.string_count = 0;
        out.push_back(ui::move(es));
    }
    /* Keep English and Spanish ordered cleanly first. */
    for (size_t i = 1; i < out.size(); i++) {
        LocaleCatalogEntry key = ui::move(out[i]);
        size_t j = i;
        while (j > 0 && strcmp(out[j - 1].code.c_str(), key.code.c_str()) > 0) {
            out[j] = ui::move(out[j - 1]);
            j--;
        }
        out[j] = ui::move(key);
    }
    return out;
}

TimeSnapshot collect_time_snapshot(const TimeLocalePaths &paths, const ConfigStore *cfg) {
    TimeSnapshot s;
    s.use_24h = cfg ? cfg->get_bool("time.use_24h", true) : true;
    s.current_zone = detect_current_timezone(paths, cfg);

    /* Ensure process TZ matches saved/detected zone if valid under zoneinfo_dir. */
    ui::String zone_file =
        ui::String::format("%s/%s", paths.zoneinfo_dir.c_str(), s.current_zone.c_str());
    struct stat st;
    if (stat(zone_file.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
        ui::String tz_env = ui::String::format(":%s", zone_file.c_str());
        setenv("TZ", tz_env.c_str(), 1);
        tzset();
    }

    time_t now = time(nullptr);
    struct tm loc_tm, utc_tm;
    char loc_buf[64] = "00:00:00";
    char date_buf[64] = "";
    char tz_buf[32] = "UTC";
    char utc_buf[32] = "00:00 UTC";

    if (localtime_r(&now, &loc_tm)) {
        strftime(loc_buf, sizeof(loc_buf), s.use_24h ? "%H:%M:%S" : "%I:%M:%S %p", &loc_tm);
        strftime(date_buf, sizeof(date_buf), "%Y-%m-%d", &loc_tm);
        strftime(tz_buf, sizeof(tz_buf), "%Z", &loc_tm);
    }
    if (gmtime_r(&now, &utc_tm)) {
        strftime(utc_buf, sizeof(utc_buf), "%H:%M UTC", &utc_tm);
    }
    s.local_time_str = loc_buf;
    s.local_date_str = date_buf;
    s.tz_abbr = tz_buf[0] ? tz_buf : "UTC";
    s.utc_str = utc_buf;
    return s;
}

} // namespace settings
