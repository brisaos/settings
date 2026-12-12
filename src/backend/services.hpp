#ifndef BRISA_SETTINGS_BACKEND_SERVICES_HPP
#define BRISA_SETTINGS_BACKEND_SERVICES_HPP

#include "base.hpp"

#include <stddef.h>
#include <stdint.h>

namespace settings {

struct ServicePaths {
    const char *services_dir = "/etc/services.d";
    const char *run_dir = "/run";
    const char *init_log_path = "/var/log/init.log";
    const char *kern_log_path = "/var/log/kern.log";
};

struct ServiceEntry {
    ui::String name;
    ui::String exec;
    ui::String tty;
    ui::String after;
    ui::String condition;
    ui::String restart;
    int32_t pid = -1;
    bool running = false;
    bool oneshot = false;
};

struct ServiceSummary {
    ui::Vec<ServiceEntry> entries;
    int32_t running_count = 0;
    int32_t oneshot_count = 0;
};

/* Parses /etc/services.d unit configs and checks /run/<name>.pid runtime status. */
ServiceSummary collect_services(const ServicePaths &paths = ServicePaths(),
                                bool verify_pid = true);

/* Reads up to max_lines trailing lines (bounded to max_bytes) from a persistent log file. */
ui::String read_log_tail(const char *path, size_t max_lines = 40, size_t max_bytes = 8192);

} // namespace settings

#endif
