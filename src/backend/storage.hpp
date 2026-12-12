#ifndef BRISA_SETTINGS_BACKEND_STORAGE_HPP
#define BRISA_SETTINGS_BACKEND_STORAGE_HPP

#include "base.hpp"
#include "config_store.hpp"

#include <stdint.h>

namespace settings {

struct MountEntry {
    ui::String device;
    ui::String mountpoint;
    ui::String fs_type;
    ui::String label;
    ui::String uuid;
    uint64_t total_bytes = 0;
    uint64_t avail_bytes = 0;
    uint64_t used_bytes = 0;
    bool removable = false;
    bool read_only = false;
    bool has_stats = false;
};

struct StoragePaths {
    const char *mounts_path = "/proc/mounts";
    const char *media_dir = "/media";
    const char *disk_by_label_dir = "/dev/disk/by-label";
    const char *disk_by_uuid_dir = "/dev/disk/by-uuid";
    bool query_statvfs = true;
};

struct StorageSummary {
    ui::Vec<MountEntry> mounts;
    uint64_t total_bytes = 0;
    uint64_t used_bytes = 0;
    int32_t removable_count = 0;
};

/* Unescapes Linux /proc/mounts octal sequences such as \040 -> ' '. */
ui::String unescape_proc_mount_field(const char *raw);

/* Enumerates real mounts, /dev/disk/by-{label,uuid} metadata, and filesystem usage. */
StorageSummary collect_storage_info(const StoragePaths &paths = StoragePaths());

/* Safely syncs and unmounts a removable USB mount under paths.media_dir. */
bool eject_removable_mount(const char *mountpoint, const ConfigStore *cfg = nullptr,
                           const StoragePaths &paths = StoragePaths(),
                           bool live_exec = true, ui::String *out_err = nullptr);

} // namespace settings

#endif
