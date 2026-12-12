#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "backend/storage.hpp"

#include "i18n_local.hpp"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace settings {

namespace {

bool is_octal_digit(char c) {
    return c >= '0' && c <= '7';
}

bool is_pseudo_fs(const char *fs, const char *mp) {
    if (mp && strcmp(mp, "/") == 0) {
        return false;
    }
    if (!fs || !fs[0]) return true;
    static const char *PSEUDO[] = {
        "proc",      "sysfs",     "devtmpfs",  "devpts",   "tmpfs",    "cgroup",
        "cgroup2",   "securityfs","efivarfs",  "tracefs",  "debugfs",  "pstore",
        "mqueue",    "hugetlbfs", "bpf",       "configfs", "fusectl",  "autofs",
        "rpc_pipefs","nsfs",      "ramfs",     "rootfs",   "sockfs",   "pipefs",
        "binfmt_misc",
    };
    for (size_t i = 0; i < sizeof(PSEUDO) / sizeof(PSEUDO[0]); i++) {
        if (strcmp(fs, PSEUDO[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool has_mount_option(const char *opts, const char *flag) {
    if (!opts || !flag) return false;
    size_t flen = strlen(flag);
    const char *p = opts;
    while (*p) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? static_cast<size_t>(comma - p) : strlen(p);
        if (len == flen && strncmp(p, flag, flen) == 0) {
            return true;
        }
        if (!comma) break;
        p = comma + 1;
    }
    return false;
}

bool is_strictly_under_dir(const char *path, const char *dir) {
    if (!path || !dir || !dir[0]) return false;
    size_t dlen = strlen(dir);
    while (dlen > 1 && dir[dlen - 1] == '/') dlen--;
    if (strncmp(path, dir, dlen) != 0) return false;
    return path[dlen] == '/' && path[dlen + 1] != '\0';
}

struct DiskLinkMap {
    struct Item {
        ui::String dev_name;
        ui::String tag;
    };
    ui::Vec<Item> items;
};

void scan_disk_links(const char *dir_path, DiskLinkMap *out) {
    if (!dir_path || !dir_path[0] || !out) return;
    DIR *d = opendir(dir_path);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        ui::String full = ui::String::format("%s/%s", dir_path, ent->d_name);
        char target[PATH_MAX];
        ssize_t n = readlink(full.c_str(), target, sizeof(target) - 1);
        if (n <= 0) continue;
        target[n] = '\0';
        const char *base = strrchr(target, '/');
        const char *dev_name = base ? (base + 1) : target;
        if (!dev_name[0]) continue;
        DiskLinkMap::Item it;
        it.dev_name = dev_name;
        it.tag = ent->d_name;
        out->items.push_back(ui::move(it));
    }
    closedir(d);
}

const char *lookup_disk_tag(const DiskLinkMap &map, const char *device) {
    if (!device || !device[0]) return "";
    const char *base = strrchr(device, '/');
    const char *dev_name = base ? (base + 1) : device;
    for (size_t i = 0; i < map.items.size(); i++) {
        if (strcmp(map.items[i].dev_name.c_str(), dev_name) == 0) {
            return map.items[i].tag.c_str();
        }
    }
    return "";
}

} // namespace

ui::String unescape_proc_mount_field(const char *raw) {
    if (!raw) return ui::String();
    ui::String out;
    for (size_t i = 0; raw[i]; i++) {
        if (raw[i] == '\\' && is_octal_digit(raw[i + 1]) && is_octal_digit(raw[i + 2]) &&
            is_octal_digit(raw[i + 3])) {
            unsigned val = static_cast<unsigned>((raw[i + 1] - '0') * 64 +
                                                 (raw[i + 2] - '0') * 8 +
                                                 (raw[i + 3] - '0'));
            out.push_back(static_cast<char>(val & 0xffu));
            i += 3;
        } else {
            out.push_back(raw[i]);
        }
    }
    return out;
}

StorageSummary collect_storage_info(const StoragePaths &paths) {
    StorageSummary sum;
    DiskLinkMap labels;
    DiskLinkMap uuids;
    scan_disk_links(paths.disk_by_label_dir, &labels);
    scan_disk_links(paths.disk_by_uuid_dir, &uuids);

    FILE *f = fopen(paths.mounts_path ? paths.mounts_path : "/proc/mounts", "r");
    if (!f) return sum;

    const char *media_dir = (paths.media_dir && paths.media_dir[0]) ? paths.media_dir : "/media";
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        char f0[256], f1[512], f2[128], f3[512];
        if (sscanf(line, "%255s %511s %127s %511s", f0, f1, f2, f3) != 4) {
            continue;
        }
        ui::String dev = unescape_proc_mount_field(f0);
        ui::String mp = unescape_proc_mount_field(f1);
        ui::String fs = unescape_proc_mount_field(f2);

        if (is_pseudo_fs(fs.c_str(), mp.c_str())) {
            continue;
        }
        /* Keep only the most recent mount entry when / appears twice (e.g., rootfs + ext4). */
        int32_t existing = -1;
        for (size_t i = 0; i < sum.mounts.size(); i++) {
            if (sum.mounts[i].mountpoint == mp) {
                existing = static_cast<int32_t>(i);
                break;
            }
        }

        MountEntry e;
        e.device = dev;
        e.mountpoint = mp;
        e.fs_type = fs;
        e.label = lookup_disk_tag(labels, dev.c_str());
        e.uuid = lookup_disk_tag(uuids, dev.c_str());
        e.removable = is_strictly_under_dir(mp.c_str(), media_dir);
        e.read_only = has_mount_option(f3, "ro");

        if (paths.query_statvfs) {
            struct statvfs sv;
            memset(&sv, 0, sizeof(sv));
            if (statvfs(mp.c_str(), &sv) == 0 && sv.f_blocks > 0) {
                uint64_t fsz = static_cast<uint64_t>(sv.f_frsize > 0 ? sv.f_frsize : sv.f_bsize);
                e.total_bytes = static_cast<uint64_t>(sv.f_blocks) * fsz;
                e.avail_bytes = static_cast<uint64_t>(sv.f_bavail) * fsz;
                uint64_t free_bytes = static_cast<uint64_t>(sv.f_bfree) * fsz;
                e.used_bytes = (e.total_bytes > free_bytes) ? (e.total_bytes - free_bytes) : 0ULL;
                e.has_stats = true;
            }
        }

        if (existing >= 0) {
            sum.mounts[static_cast<size_t>(existing)] = ui::move(e);
        } else {
            sum.mounts.push_back(ui::move(e));
        }
    }
    fclose(f);

    for (size_t i = 0; i < sum.mounts.size(); i++) {
        if (sum.mounts[i].removable) {
            sum.removable_count++;
        }
        if (sum.mounts[i].has_stats) {
            sum.total_bytes += sum.mounts[i].total_bytes;
            sum.used_bytes += sum.mounts[i].used_bytes;
        }
    }
    return sum;
}

bool eject_removable_mount(const char *mountpoint, const ConfigStore *cfg,
                           const StoragePaths &paths, bool live_exec, ui::String *out_err) {
    const char *media_dir = (paths.media_dir && paths.media_dir[0]) ? paths.media_dir : "/media";
    if (!mountpoint || !is_strictly_under_dir(mountpoint, media_dir)) {
        if (out_err) {
            *out_err = loc_str("Only removable USB mounts under /media can be ejected",
                               "Solo se pueden expulsar unidades USB en /media");
        }
        return false;
    }
    if (!live_exec || (cfg && cfg->is_sandboxed())) {
        if (out_err) {
            *out_err = loc_str("Drive eject is disabled in host sandbox mode",
                               "La expulsión está deshabilitada en modo sandbox");
        }
        return false;
    }
    int mfd = open(mountpoint, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (mfd >= 0) {
        syncfs(mfd);
        close(mfd);
    } else {
        sync();
    }
    if (umount2(mountpoint, 0) != 0) {
        if (out_err) {
            *out_err = (errno == EBUSY)
                           ? loc_str("Drive is busy (close open files and try again)",
                                     "La unidad está en uso (cerrá los archivos abiertos)")
                           : ui::String::format("%s: %s",
                                                loc_str("Eject failed", "Error al expulsar"),
                                                strerror(errno));
        }
        return false;
    }
    return true;
}

} // namespace settings
