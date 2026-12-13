#include "backend/auth.hpp"

#include "i18n_local.hpp"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/random.h>
#include <unistd.h>

namespace settings {

namespace {

constexpr uint32_t SHA256_K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
    0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
    0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
    0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
    0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
    0xc67178f2u,
};

void secure_zero(void *ptr, size_t len) {
    volatile uint8_t *vp = static_cast<volatile uint8_t *>(ptr);
    while (len--) {
        *vp++ = 0;
    }
}

uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

void sha256_compress(uint32_t state[8], const uint8_t block[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
               (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
               static_cast<uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + SHA256_K[i] + w[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
    secure_zero(w, sizeof(w));
}

void sha256_bytes(const uint8_t *data, size_t len, uint8_t out[32]) {
    uint32_t state[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
    };
    uint8_t buf[64];
    size_t off = 0;
    while (len - off >= 64) {
        sha256_compress(state, data + off);
        off += 64;
    }
    size_t rem = len - off;
    memset(buf, 0, sizeof(buf));
    if (rem > 0) {
        memcpy(buf, data + off, rem);
    }
    buf[rem] = 0x80u;
    if (rem >= 56) {
        sha256_compress(state, buf);
        memset(buf, 0, sizeof(buf));
    }
    uint64_t bit_len = static_cast<uint64_t>(len) * 8ull;
    for (int i = 0; i < 8; i++) {
        buf[56 + i] = static_cast<uint8_t>((bit_len >> (56 - i * 8)) & 0xffu);
    }
    sha256_compress(state, buf);
    for (int i = 0; i < 8; i++) {
        out[i * 4] = static_cast<uint8_t>((state[i] >> 24) & 0xffu);
        out[i * 4 + 1] = static_cast<uint8_t>((state[i] >> 16) & 0xffu);
        out[i * 4 + 2] = static_cast<uint8_t>((state[i] >> 8) & 0xffu);
        out[i * 4 + 3] = static_cast<uint8_t>(state[i] & 0xffu);
    }
    secure_zero(buf, sizeof(buf));
    secure_zero(state, sizeof(state));
}

bool ct_str_eq(const char *a, const char *b) {
    if (!a || !b) return false;
    size_t la = strlen(a);
    size_t lb = strlen(b);
    if (la != lb) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < la; i++) {
        diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    }
    return diff == 0;
}

bool generate_salt_hex(ui::String *out_salt) {
    if (!out_salt) return false;
    uint8_t raw[8];
    size_t got = 0;
    while (got < sizeof(raw)) {
        ssize_t n = getrandom(raw + got, sizeof(raw) - got, 0);
        if (n > 0) {
            got += static_cast<size_t>(n);
        } else if (errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    if (got < sizeof(raw)) {
        int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            while (got < sizeof(raw)) {
                ssize_t n = read(fd, raw + got, sizeof(raw) - got);
                if (n > 0) {
                    got += static_cast<size_t>(n);
                } else if (n < 0 && errno == EINTR) {
                    continue;
                } else {
                    break;
                }
            }
            close(fd);
        }
    }
    if (got < sizeof(raw)) {
        secure_zero(raw, sizeof(raw));
        return false;
    }
    static constexpr char HEX[] = "0123456789abcdef";
    char hex[17];
    for (size_t i = 0; i < 8; i++) {
        hex[i * 2] = HEX[(raw[i] >> 4) & 0x0fu];
        hex[i * 2 + 1] = HEX[raw[i] & 0x0fu];
    }
    hex[16] = '\0';
    *out_salt = ui::String(hex);
    secure_zero(raw, sizeof(raw));
    secure_zero(hex, sizeof(hex));
    return true;
}

ui::String sanitize_field(const char *s) {
    ui::String out;
    if (!s) return out;
    for (size_t i = 0; s[i]; i++) {
        char c = s[i];
        if (c == ':' || c == '\n' || c == '\r') {
            out.push_back(' ');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

bool parse_auth_file(const char *path, AuthProfile *out) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '#') continue;

        char *c1 = strchr(p, ':');
        if (!c1) continue;
        *c1 = '\0';
        char *disp = c1 + 1;
        char *c2 = strchr(disp, ':');
        if (!c2) continue;
        *c2 = '\0';
        char *salt = c2 + 1;
        char *c3 = strchr(salt, ':');
        if (!c3) continue;
        *c3 = '\0';
        char *hash = c3 + 1;
        if (*p == '\0') continue;

        out->username = p;
        out->display_name = (*disp != '\0') ? disp : p;
        out->salt = salt;
        out->sha256_hex = hash;
        out->password_required = !out->sha256_hex.empty();
        out->using_default = false;
        out->source_path = path;
        found = true;
        break;
    }
    fclose(f);
    return found;
}

} // namespace

ui::String hash_auth_password_hex(const char *salt, const char *password) {
    ui::Vec<uint8_t> msg;
    if (salt && salt[0]) {
        for (size_t i = 0; salt[i]; i++) msg.push_back(static_cast<uint8_t>(salt[i]));
        msg.push_back(static_cast<uint8_t>(':'));
    }
    if (password && password[0]) {
        for (size_t i = 0; password[i]; i++) msg.push_back(static_cast<uint8_t>(password[i]));
    }
    uint8_t digest[32];
    sha256_bytes(msg.empty() ? reinterpret_cast<const uint8_t *>("") : &msg[0], msg.size(), digest);
    if (!msg.empty()) {
        secure_zero(&msg[0], msg.size());
    }
    static constexpr char HEX[] = "0123456789abcdef";
    char hex[65];
    for (int i = 0; i < 32; i++) {
        hex[i * 2] = HEX[(digest[i] >> 4) & 0x0fu];
        hex[i * 2 + 1] = HEX[digest[i] & 0x0fu];
    }
    hex[64] = '\0';
    secure_zero(digest, sizeof(digest));
    return ui::String(hex);
}

AuthProfile load_auth_profile(const ConfigStore *cfg, const char *abs_path) {
    const char *target = (abs_path && abs_path[0]) ? abs_path : "/etc/brisa-auth.conf";
    ui::String resolved = cfg ? cfg->resolve_system_path(target) : ui::String(target);

    AuthProfile p;
    if (parse_auth_file(resolved.c_str(), &p)) {
        return p;
    }
    if (cfg && cfg->is_sandboxed() && parse_auth_file(target, &p)) {
        p.source_path = resolved;
        return p;
    }

    p.username = "brisa";
    p.display_name = "BrisaOS User";
    p.password_required = false;
    p.using_default = true;
    p.source_path = resolved;
    return p;
}

bool verify_lock_password(const AuthProfile &profile, const char *password) {
    if (!profile.password_required) {
        return true;
    }
    ui::String computed = hash_auth_password_hex(profile.salt.c_str(), password ? password : "");
    return ct_str_eq(computed.c_str(), profile.sha256_hex.c_str());
}

bool save_lock_profile(const char *display_name, const char *new_password, bool clear_password,
                       ConfigStore *cfg, const char *abs_path, ui::String *out_err) {
    AuthProfile cur = load_auth_profile(cfg, abs_path);
    const char *target = (abs_path && abs_path[0]) ? abs_path : "/etc/brisa-auth.conf";
    ui::String resolved = cfg ? cfg->resolve_system_path(target) : ui::String(target);

    ui::String clean_user = sanitize_field(cur.username.empty() ? "brisa" : cur.username.c_str());
    ui::String clean_disp =
        sanitize_field((display_name && display_name[0]) ? display_name : cur.display_name.c_str());
    if (clean_disp.empty()) {
        clean_disp = clean_user;
    }

    ui::String salt = cur.salt;
    ui::String hash = cur.sha256_hex;
    if (clear_password) {
        salt.clear();
        hash.clear();
    } else if (new_password && new_password[0]) {
        if (!generate_salt_hex(&salt)) {
            if (out_err) {
                *out_err = loc_str("Cryptographic RNG unavailable for password salt",
                                   "Generador aleatorio criptográfico no disponible");
            }
            return false;
        }
        hash = hash_auth_password_hex(salt.c_str(), new_password);
    }

    ui::String updated_line = ui::String::format("%s:%s:%s:%s\n", clean_user.c_str(),
                                                 clean_disp.c_str(), salt.c_str(), hash.c_str());

    /* Preserve comments and other user records in auth file. */
    ui::String body;
    bool replaced = false;
    FILE *in = fopen(resolved.c_str(), "r");
    if (!in && cfg && cfg->is_sandboxed()) {
        in = fopen(target, "r");
    }
    if (in) {
        char line[512];
        size_t ulen = clean_user.size();
        while (fgets(line, sizeof(line), in)) {
            const char *p = line;
            while (*p == ' ' || *p == '\t') p++;
            if (!replaced && strncmp(p, clean_user.c_str(), ulen) == 0 && p[ulen] == ':') {
                body.append(updated_line);
                replaced = true;
            } else {
                size_t l = strlen(line);
                body.append(line, l);
                if (l > 0 && line[l - 1] != '\n') body.push_back('\n');
            }
        }
        fclose(in);
    }
    if (!replaced) {
        body.append(updated_line);
    }

    if (!ConfigStore::write_file_atomic(resolved.c_str(), body.c_str(), body.size(), 0600)) {
        if (out_err) {
            *out_err = ui::String::format("%s (%s)",
                                          loc_str("Failed to save lock profile",
                                                  "No se pudo guardar el perfil de bloqueo"),
                                          strerror(errno));
        }
        return false;
    }
    return true;
}

} // namespace settings
