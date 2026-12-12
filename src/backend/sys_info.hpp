#ifndef BRISA_SETTINGS_BACKEND_SYS_INFO_HPP
#define BRISA_SETTINGS_BACKEND_SYS_INFO_HPP

#include "base.hpp"
#include "config_store.hpp"

#include <stdint.h>

namespace settings {

enum class PowerAction {
    Reboot,
    PowerOff,
};

struct SysInfoPaths {
    const char *proc_root = "/proc";
    const char *sys_root = "/sys";
    const char *hostname_path = "/etc/hostname";
    const char *os_release_path = "/etc/os-release";
};

struct SysInfoSnapshot {
    ui::String hostname;
    ui::String os_name;
    ui::String os_version;
    ui::String kernel_name;
    ui::String kernel_release;
    ui::String arch;
    ui::String cpu_model;
    int32_t cpu_cores = 1;

    uint64_t mem_total_kb = 0;
    uint64_t mem_avail_kb = 0;
    uint64_t swap_total_kb = 0;
    uint64_t swap_free_kb = 0;

    bool zram_present = false;
    uint64_t zram_disk_bytes = 0;
    uint64_t zram_orig_data_bytes = 0;
    uint64_t zram_compr_data_bytes = 0;
    uint64_t zram_mem_used_bytes = 0;

    uint64_t uptime_seconds = 0;
    bool uefi_boot = false;
    ui::String kernel_cmdline;

    bool battery_present = false;
    int32_t battery_pct = 0;
    bool battery_charging = false;
    bool ac_online = false;
    ui::String battery_status;

    bool is_brisa_runtime = false;
    bool is_sandboxed = false;
};

/* Reads hardware, kernel, memory/zram, boot mode, uptime, and battery telemetry. */
SysInfoSnapshot collect_sys_info(const ConfigStore *cfg = nullptr,
                                 const SysInfoPaths &paths = SysInfoPaths());

/* Validates RFC 1123 single-label hostname syntax (1..63 chars, [a-zA-Z0-9-]). */
bool validate_hostname(const char *hostname, ui::String *out_err = nullptr);

/* Persists hostname atomically (respecting ConfigStore sandbox) and calls sethostname when live. */
bool apply_hostname(const char *hostname, ConfigStore *cfg = nullptr,
                    const SysInfoPaths &paths = SysInfoPaths(), ui::String *out_err = nullptr);

/* Requests PID 1 reboot/poweroff cleanly (blocked safely when sandboxed or live_exec=false). */
bool request_power_action(PowerAction action, const ConfigStore *cfg = nullptr,
                          bool live_exec = true, ui::String *out_err = nullptr);

/* Formatting utilities shared by Home & System pages and search values. */
ui::String format_bytes_human(uint64_t bytes);
ui::String format_kib_human(uint64_t kib);
ui::String format_uptime_human(uint64_t seconds, bool spanish);
ui::String format_specs_summary(const SysInfoSnapshot &s, bool spanish);

} // namespace settings

#endif
