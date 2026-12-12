#ifndef BRISA_SETTINGS_BACKEND_AUTH_HPP
#define BRISA_SETTINGS_BACKEND_AUTH_HPP

#include "base.hpp"
#include "config_store.hpp"

namespace settings {

struct AuthProfile {
    ui::String username;
    ui::String display_name;
    ui::String salt;
    ui::String sha256_hex;
    ui::String source_path;
    bool password_required = false;
    bool using_default = false;
};

/* Computes sha256("salt:password") lowercase hex matching os/src/desktop/auth.cpp. */
ui::String hash_auth_password_hex(const char *salt, const char *password);

/* Loads lock profile from /etc/brisa-auth.conf (sandbox-aware), falling back to single-user default. */
AuthProfile load_auth_profile(const ConfigStore *cfg = nullptr,
                              const char *abs_path = "/etc/brisa-auth.conf");

/* Constant-time verification of password against profile. */
bool verify_lock_password(const AuthProfile &profile, const char *password);

/* Atomically updates display name and optionally sets or clears the lock screen password. */
bool save_lock_profile(const char *display_name, const char *new_password, bool clear_password,
                       ConfigStore *cfg = nullptr, const char *abs_path = "/etc/brisa-auth.conf",
                       ui::String *out_err = nullptr);

} // namespace settings

#endif
