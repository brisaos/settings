#pragma once

#include "base.hpp"
#include "config_store.hpp"

#include <stdint.h>

namespace settings {

struct TimeLocalePaths {
    ui::String zoneinfo_dir;
    ui::String localtime_path;
    ui::String timezone_file_path;
    ui::String locale_dir;
};

struct ZoneEntry {
    ui::String id;      /* e.g. "America/Argentina/Buenos_Aires" or "UTC" */
    ui::String region;  /* e.g. "America" or "UTC" */
    ui::String city;    /* Human-readable remainder without underscores */
};

struct LocaleCatalogEntry {
    ui::String code;         /* e.g. "en", "es" */
    ui::String display_name; /* e.g. "English", "Español" */
    int32_t string_count = 0;
};

struct TimeSnapshot {
    ui::String current_zone;
    ui::String tz_abbr;
    ui::String local_time_str;
    ui::String local_date_str;
    ui::String utc_str;
    bool use_24h = true;
};

TimeLocalePaths default_time_locale_paths(const ConfigStore *cfg);

/* Validates an IANA time zone identifier (no traversal or unexpected characters). */
bool is_valid_timezone_id(const char *zone);

/* Scans /usr/share/zoneinfo recursively into a sorted list of time zones. */
ui::Vec<ZoneEntry> scan_timezones(const TimeLocalePaths &paths);

/* Collects distinct region names sorted with UTC first. */
ui::Vec<ui::String> collect_zone_regions(const ui::Vec<ZoneEntry> &zones);

/* Filters zones by optional region ("All" or empty = any) and case-insensitive substring. */
ui::Vec<ZoneEntry> filter_zones(const ui::Vec<ZoneEntry> &zones, const char *region,
                                const char *query);

/* Reads /etc/localtime symlink or /etc/timezone or config fallback to get current IANA zone. */
ui::String detect_current_timezone(const TimeLocalePaths &paths, const ConfigStore *cfg);

/* Atomically switches /etc/localtime + /etc/timezone (sandboxed when previewing) and persists TZ. */
bool apply_timezone(const char *zone, ConfigStore *cfg, const TimeLocalePaths &paths,
                    ui::String *err_out);

/* Validates date/time fields and invokes clock_settime when live_exec && !sandboxed. */
bool apply_manual_datetime(int32_t year, int32_t month, int32_t day, int32_t hour, int32_t minute,
                           int32_t second, const ConfigStore *cfg, bool live_exec,
                           ui::String *err_out);

/* Scans /usr/share/locale/<lang>.lang catalogs (with repo fallback in host preview). */
ui::Vec<LocaleCatalogEntry> scan_locale_catalogs(const TimeLocalePaths &paths);

/* Collects live clock strings and current zone state. */
TimeSnapshot collect_time_snapshot(const TimeLocalePaths &paths, const ConfigStore *cfg);

} // namespace settings
