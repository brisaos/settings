#ifndef BRISA_SETTINGS_BACKEND_UTIL_HPP
#define BRISA_SETTINGS_BACKEND_UTIL_HPP

#include "base.hpp"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace settings {

/* Trims leading and trailing ASCII whitespace in place and returns the trimmed start pointer. */
inline char *trim_ascii_inplace(char *s) {
    if (!s) return s;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
        s++;
    }
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' ||
                       s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

/* Reads an arbitrarily long line from f without truncating; returns false only at EOF. */
inline bool read_line_dynamic(FILE *f, ui::String *out) {
    if (!f || !out) return false;
    out->clear();
    char buf[512];
    bool got_any = false;
    while (fgets(buf, sizeof(buf), f) != nullptr) {
        got_any = true;
        size_t len = strlen(buf);
        out->append(buf, len);
        if (len > 0 && buf[len - 1] == '\n') {
            break;
        }
    }
    return got_any;
}

/* Reads the first line of a text file and trims surrounding ASCII whitespace. */
inline bool read_first_line_trimmed(const char *path, ui::String *out) {
    if (!path || !path[0] || !out) return false;
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char buf[512];
    bool ok = (fgets(buf, sizeof(buf), f) != nullptr);
    fclose(f);
    if (!ok) {
        out->clear();
        return false;
    }
    *out = trim_ascii_inplace(buf);
    return true;
}

/* Sends a single request string over a Unix domain stream socket and reads the reply. */
inline bool unix_sock_exchange(const char *sock_path, const char *req, ui::String *out_resp,
                               int timeout_ms = 250, bool read_until_eof = false) {
    if (!sock_path || !sock_path[0] || !req || !req[0]) return false;
    struct sockaddr_un addr {};
    if (strlen(sock_path) >= sizeof(addr.sun_path)) return false;

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);
    if (connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0) {
        close(fd);
        return false;
    }

    size_t req_len = strlen(req);
    size_t off = 0;
    while (off < req_len) {
        struct pollfd wp {
            fd, POLLOUT, 0
        };
        if (poll(&wp, 1, timeout_ms) <= 0) {
            close(fd);
            return false;
        }
        ssize_t w = write(fd, req + off, req_len - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return false;
        }
        if (w == 0) {
            close(fd);
            return false;
        }
        off += static_cast<size_t>(w);
    }

    if (out_resp) out_resp->clear();
    char buf[512];
    for (;;) {
        struct pollfd rp {
            fd, POLLIN, 0
        };
        if (poll(&rp, 1, timeout_ms) <= 0) break;
        ssize_t n = read(fd, buf, sizeof(buf) - 1);
        if (n <= 0) break;
        buf[n] = '\0';
        if (out_resp) out_resp->append(buf, static_cast<size_t>(n));
        if (!read_until_eof) break;
    }
    close(fd);
    return true;
}

/* In-place stable insertion sort for ui::Vec<T> without std::sort. */
template <typename T, typename Cmp>
inline void insertion_sort(ui::Vec<T> &vec, Cmp cmp) {
    for (size_t i = 1; i < vec.size(); i++) {
        T key = ui::move(vec[i]);
        size_t j = i;
        while (j > 0 && cmp(vec[j - 1], key) > 0) {
            vec[j] = ui::move(vec[j - 1]);
            j--;
        }
        vec[j] = ui::move(key);
    }
}

inline bool is_existing_dir(const char *path) {
    if (!path || !path[0]) return false;
    struct stat st {};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

inline ui::String executable_dir() {
    char exe[1024];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return ui::String();
    exe[n] = '\0';
    char *slash = strrchr(exe, '/');
    if (!slash) return ui::String();
    if (slash == exe) return ui::String("/");
    *slash = '\0';
    return ui::String(exe);
}

/* Resolves BrisaOS shared data directory (BRISA_OS_DIR or executable-relative dev tree). */
inline ui::String resolve_os_share_dir(const char *subdir) {
    if (!subdir || !subdir[0]) return ui::String();
    const char *os_env = getenv("BRISA_OS_DIR");
    if (os_env && os_env[0]) {
        ui::String p = ui::String::format("%s/share/%s", os_env, subdir);
        if (is_existing_dir(p.c_str())) return p;
    }
    ui::String exe = executable_dir();
    if (!exe.empty()) {
        const char *rels[] = {"../share", "../../os/share", "../../../os/share", "../../../../os/share"};
        for (size_t i = 0; i < sizeof(rels) / sizeof(rels[0]); i++) {
            ui::String p = ui::String::format("%s/%s/%s", exe.c_str(), rels[i], subdir);
            if (is_existing_dir(p.c_str())) return p;
        }
    }
    return ui::String();
}

/* Resolves Settings' own shared data directory (installed /usr/share/settings or dev tree). */
inline ui::String resolve_app_share_dir(const char *subdir) {
    if (!subdir || !subdir[0]) return ui::String();
    ui::String sys_p = ui::String::format("/usr/share/settings/%s", subdir);
    if (is_existing_dir(sys_p.c_str())) return sys_p;
    const char *env_dir = getenv("BRISA_SETTINGS_DIR");
    if (env_dir && env_dir[0]) {
        ui::String p = ui::String::format("%s/share/%s", env_dir, subdir);
        if (is_existing_dir(p.c_str())) return p;
    }
    ui::String exe = executable_dir();
    if (!exe.empty()) {
        const char *rels[] = {"../share", "../../share", "../../../brisa-apps/settings/share",
                              "../../../../brisa-apps/settings/share"};
        for (size_t i = 0; i < sizeof(rels) / sizeof(rels[0]); i++) {
            ui::String p = ui::String::format("%s/%s/%s", exe.c_str(), rels[i], subdir);
            if (is_existing_dir(p.c_str())) return p;
        }
    }
    ui::String local_p = ui::String::format("share/%s", subdir);
    if (is_existing_dir(local_p.c_str())) return local_p;
    return ui::String();
}

/* Formats system-mutation failures with clear non-root privilege boundary context (#13 seam). */
inline ui::String format_priv_error(const char *action_msg, int err_no) {
    if (err_no == EPERM || err_no == EACCES) {
        return ui::String::format("%s (requires administrator privileges: %s)",
                                  action_msg ? action_msg : "Operation failed",
                                  strerror(err_no));
    }
    return ui::String::format("%s (%s)", action_msg ? action_msg : "Operation failed",
                              strerror(err_no));
}

} // namespace settings

#endif
