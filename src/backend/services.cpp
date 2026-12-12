#include "backend/services.hpp"

#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace settings {

namespace {

void trim_ascii_inplace(char *s) {
    if (!s) return;
    size_t len = strlen(s);
    size_t start = 0;
    while (start < len && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        start++;
    }
    if (start > 0) {
        memmove(s, s + start, len - start + 1);
        len -= start;
    }
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
}

bool ends_with(const char *s, const char *suffix) {
    if (!s || !suffix) return false;
    size_t sl = strlen(s);
    size_t su = strlen(suffix);
    return sl >= su && strcmp(s + sl - su, suffix) == 0;
}

bool parse_service_conf(const char *path, const char *filename, ServiceEntry *out) {
    FILE *f = fopen(path, "r");
    if (!f) return false;

    *out = ServiceEntry();
    size_t flen = strlen(filename);
    if (flen > 5 && strcmp(filename + flen - 5, ".conf") == 0) {
        out->name = ui::String(filename, flen - 5);
    } else {
        out->name = filename;
    }
    out->condition = "always";
    out->restart = "always";

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        trim_ascii_inplace(line);
        if (line[0] == '\0' || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = line;
        char *val = eq + 1;
        trim_ascii_inplace(key);
        trim_ascii_inplace(val);
        if (strcmp(key, "name") == 0 && val[0]) {
            out->name = val;
        } else if (strcmp(key, "exec") == 0) {
            out->exec = val;
        } else if (strcmp(key, "tty") == 0) {
            out->tty = val;
        } else if (strcmp(key, "after") == 0) {
            out->after = val;
        } else if (strcmp(key, "condition") == 0 && val[0]) {
            out->condition = val;
        } else if (strcmp(key, "restart") == 0 && val[0]) {
            out->restart = val;
        }
    }
    fclose(f);
    out->oneshot = (out->restart == "never");
    return !out->exec.empty();
}

int32_t read_service_pid(const char *run_dir, const char *name, bool verify_pid, bool *out_running) {
    if (out_running) *out_running = false;
    if (!run_dir || !run_dir[0] || !name || !name[0]) return -1;
    ui::String pid_path = ui::String::format("%s/%s.pid", run_dir, name);
    FILE *f = fopen(pid_path.c_str(), "r");
    if (!f) return -1;
    long pid_val = -1;
    int scanned = fscanf(f, "%ld", &pid_val);
    fclose(f);
    if (scanned != 1 || pid_val <= 1) return -1;

    int32_t pid = static_cast<int32_t>(pid_val);
    if (!verify_pid) {
        if (out_running) *out_running = true;
        return pid;
    }
    if (kill(pid, 0) == 0 || errno == EPERM) {
        if (out_running) *out_running = true;
        return pid;
    }
    return -1;
}

} // namespace

ServiceSummary collect_services(const ServicePaths &paths, bool verify_pid) {
    ServiceSummary sum;
    const char *svc_dir =
        (paths.services_dir && paths.services_dir[0]) ? paths.services_dir : "/etc/services.d";
    const char *run_dir = (paths.run_dir && paths.run_dir[0]) ? paths.run_dir : "/run";

    DIR *d = opendir(svc_dir);
    if (!d) return sum;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.' || !ends_with(ent->d_name, ".conf")) {
            continue;
        }
        ui::String full = ui::String::format("%s/%s", svc_dir, ent->d_name);
        struct stat st {};
        if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
            continue;
        }
        ServiceEntry entry;
        if (!parse_service_conf(full.c_str(), ent->d_name, &entry)) {
            continue;
        }
        entry.pid = read_service_pid(run_dir, entry.name.c_str(), verify_pid, &entry.running);
        if (entry.running) {
            sum.running_count++;
        }
        if (entry.oneshot) {
            sum.oneshot_count++;
        }
        sum.entries.push_back(ui::move(entry));
    }
    closedir(d);

    /* Sort alphabetically by unit name so order is deterministic across filesystems. */
    for (size_t i = 1; i < sum.entries.size(); i++) {
        ServiceEntry key = ui::move(sum.entries[i]);
        size_t j = i;
        while (j > 0 && strcmp(sum.entries[j - 1].name.c_str(), key.name.c_str()) > 0) {
            sum.entries[j] = ui::move(sum.entries[j - 1]);
            j--;
        }
        sum.entries[j] = ui::move(key);
    }
    return sum;
}

ui::String read_log_tail(const char *path, size_t max_lines, size_t max_bytes) {
    if (!path || !path[0] || max_lines == 0 || max_bytes == 0) {
        return ui::String();
    }
    FILE *f = fopen(path, "rb");
    if (!f) return ui::String();

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return ui::String();
    }
    long sz_l = ftell(f);
    if (sz_l <= 0) {
        fclose(f);
        return ui::String();
    }
    size_t sz = static_cast<size_t>(sz_l);
    size_t offset = (sz > max_bytes) ? (sz - max_bytes) : 0;
    size_t read_len = sz - offset;
    if (fseek(f, static_cast<long>(offset), SEEK_SET) != 0) {
        fclose(f);
        return ui::String();
    }

    char *buf = static_cast<char *>(malloc(read_len + 1));
    if (!buf) {
        fclose(f);
        return ui::String();
    }
    size_t got = fread(buf, 1, read_len, f);
    fclose(f);
    buf[got] = '\0';

    /* If we started mid-file, skip the truncated partial first line. */
    size_t start = 0;
    if (offset > 0) {
        const char *nl = strchr(buf, '\n');
        if (nl && static_cast<size_t>((nl + 1) - buf) < got) {
            start = static_cast<size_t>((nl + 1) - buf);
        }
    }

    /* Trim trailing newlines before counting trailing line boundaries. */
    while (got > start && (buf[got - 1] == '\n' || buf[got - 1] == '\r')) {
        got--;
    }
    size_t lines = 0;
    size_t tail_start = got;
    while (tail_start > start) {
        if (buf[tail_start - 1] == '\n') {
            lines++;
            if (lines >= max_lines) {
                break;
            }
        }
        tail_start--;
    }

    ui::String out(buf + tail_start, got - tail_start);
    free(buf);
    return out;
}

} // namespace settings
