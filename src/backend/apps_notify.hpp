#ifndef BRISA_SETTINGS_BACKEND_APPS_NOTIFY_HPP
#define BRISA_SETTINGS_BACKEND_APPS_NOTIFY_HPP

#include "base.hpp"
#include "config_store.hpp"

#include <stdint.h>

namespace settings {

struct AppEntryInfo {
    ui::String id;
    ui::String name;
    ui::String name_es;
    ui::String icon_name;
    ui::String exec_cmd;
    ui::String app_id;
    ui::String category;
    ui::Vec<ui::String> mime_types;
    ui::Vec<ui::String> extensions;
    ui::String source_path;
    bool pinned = false;
    bool desktop_icon = false;
    bool no_display = false;
};

struct FileAssocInfo {
    ui::String target; /* MIME type or extension */
    ui::String app_id;
    ui::String app_name;
};

struct NotifyStatus {
    bool reachable = false;
    int32_t total_count = 0;
    int32_t unread_count = 0;
    bool dnd_enabled = false;
};

struct AppsNotifyPaths {
    const char *sys_apps_dir = "/usr/share/apps";
    const char *fallback_apps_dir = ""; /* Empty resolves via BRISA_OS_DIR/exe dir. */
    const char *user_apps_dir = ""; /* Optional override; defaults to sandbox or ~/.local/share/apps */
    const char *pins_path = "";     /* Optional override; defaults to runtime_dir/desktop-pins.conf */
    const char *notify_sock = "";   /* Optional override; defaults to $XDG_RUNTIME_DIR/notify.sock */
};

/* Scans .app descriptors and merges taskbar pins from desktop-pins.conf. */
ui::Vec<AppEntryInfo> collect_registered_apps(const ConfigStore *cfg = nullptr,
                                              const AppsNotifyPaths &paths = AppsNotifyPaths());

/* Updates taskbar pin state in desktop-pins.conf (and ConfigStore). */
bool set_app_taskbar_pinned(const char *app_id, bool pinned, ConfigStore *cfg = nullptr,
                            const AppsNotifyPaths &paths = AppsNotifyPaths());

/* Persists user .app override enabling or disabling desktop_icon. */
bool set_app_desktop_icon(const char *app_id, bool enabled, ConfigStore *cfg = nullptr,
                          const AppsNotifyPaths &paths = AppsNotifyPaths());

/* Builds MIME/extension associations across installed apps + ConfigStore overrides. */
ui::Vec<FileAssocInfo> collect_file_associations(const ui::Vec<AppEntryInfo> &apps,
                                                 const ConfigStore *cfg = nullptr);
bool set_mime_default_app(const char *mime_or_ext, const char *app_id, ConfigStore *cfg = nullptr);

/* Queries notify.sock COUNT/CLEAR/NOTIFY and persists notifications.dnd. */
NotifyStatus collect_notify_status(const ConfigStore *cfg = nullptr,
                                   const AppsNotifyPaths &paths = AppsNotifyPaths());
bool set_dnd_enabled(bool enabled, ConfigStore *cfg = nullptr);
bool send_test_notification(const char *summary, const char *body, const ConfigStore *cfg = nullptr,
                            const AppsNotifyPaths &paths = AppsNotifyPaths(),
                            ui::String *out_resp = nullptr);
bool clear_desktop_notifications(const ConfigStore *cfg = nullptr,
                                 const AppsNotifyPaths &paths = AppsNotifyPaths(),
                                 ui::String *out_resp = nullptr);

} // namespace settings

#endif
