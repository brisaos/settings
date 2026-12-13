#include "a11y.hpp"
#include "app.hpp"
#include "config_store.hpp"
#include "i18n_local.hpp"
#include "settings_app.hpp"
#include "theme.hpp"

#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

ui::String default_sandbox_dir() {
    const char *xdg = getenv("XDG_CACHE_HOME");
    if (xdg && xdg[0] == '/') {
        return ui::String::format("%s/brisa-settings-sandbox", xdg);
    }
    const char *home = getenv("HOME");
    if (home && home[0] == '/') {
        return ui::String::format("%s/.cache/brisa-settings-sandbox", home);
    }
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0] == '/') {
        return ui::String::format("%s/brisa-settings-sandbox", rt);
    }
    ui::String dir = ui::String::format("/tmp/brisa-settings-sandbox-%u",
                                        static_cast<unsigned>(getuid()));
    mkdir(dir.c_str(), 0700);
    return dir;
}

struct Options {
    bool has_theme = false;
    ui::ThemeMode theme = ui::ThemeMode::Light;
    bool has_accent = false;
    gfx::Color accent = ui::DEFAULT_ACCENT_LIGHT;
    const char *lang = nullptr;
    const char *page = nullptr;
    bool has_text_scale = false;
    float text_scale = 1.0f;
    int32_t width = 960;
    int32_t height = 640;
    bool maximized = false;
    bool no_anim = false;
    const char *sandbox_dir = nullptr;
    bool force_no_sandbox = false;
    bool verbose = false;
};

void usage() {
    printf("Usage: settings [--theme light|dark|hc] [--accent RRGGBB] [--lang en|es]\n"
           "                [--page ID] [--text-scale F] [--width W] [--height H]\n"
           "                [--maximized] [--sandbox DIR | --no-sandbox] [--no-anim] [-v]\n");
}

} // namespace

int main(int argc, char **argv) {
    Options opts;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage();
            return 0;
        } else if (strcmp(argv[i], "--theme") == 0 && i + 1 < argc) {
            if (!settings::ConfigStore::parse_theme_mode(argv[++i], &opts.theme)) {
                fprintf(stderr, "[ERR] settings: invalid theme '%s'\n", argv[i]);
                return 1;
            }
            opts.has_theme = true;
        } else if (strcmp(argv[i], "--accent") == 0 && i + 1 < argc) {
            if (!settings::ConfigStore::parse_hex_color(argv[++i], &opts.accent)) {
                fprintf(stderr, "[ERR] settings: invalid accent color '%s'\n", argv[i]);
                return 1;
            }
            opts.has_accent = true;
        } else if (strcmp(argv[i], "--lang") == 0 && i + 1 < argc) {
            opts.lang = argv[++i];
        } else if (strcmp(argv[i], "--page") == 0 && i + 1 < argc) {
            opts.page = argv[++i];
        } else if (strcmp(argv[i], "--text-scale") == 0 && i + 1 < argc) {
            opts.text_scale = strtof(argv[++i], nullptr);
            opts.has_text_scale = true;
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            opts.width = ui::clamp(atoi(argv[++i]), 640, 3840);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            opts.height = ui::clamp(atoi(argv[++i]), 460, 2160);
        } else if (strcmp(argv[i], "--maximized") == 0) {
            opts.maximized = true;
        } else if (strcmp(argv[i], "--no-anim") == 0) {
            opts.no_anim = true;
        } else if (strcmp(argv[i], "--sandbox") == 0 && i + 1 < argc) {
            opts.sandbox_dir = argv[++i];
        } else if (strcmp(argv[i], "--no-sandbox") == 0) {
            opts.force_no_sandbox = true;
        } else if (strcmp(argv[i], "-v") == 0) {
            opts.verbose = true;
        } else {
            fprintf(stderr, "[ERR] settings: unknown option '%s'\n", argv[i]);
            usage();
            return 1;
        }
    }

    settings::SettingsApp sapp;

    /* Protect host Linux/WSLg desktops automatically unless running inside real BrisaOS. */
    if (opts.sandbox_dir && opts.sandbox_dir[0]) {
        sapp.config().set_sandbox_dir(opts.sandbox_dir);
    } else if (!opts.force_no_sandbox && !settings::ConfigStore::is_brisa_os_runtime()) {
        ui::String sb = default_sandbox_dir();
        sapp.config().set_sandbox_dir(sb.c_str());
        if (opts.verbose) {
            printf("[INIT] settings: host runtime detected, sandboxing writes to %s\n",
                   sapp.config().sandbox_dir().c_str());
        }
    }

    /* Load saved settings first, then let explicit CLI flags override. */
    sapp.config().load();

    ui::ThemeMode start_theme = ui::ThemeMode::Light;
    if (opts.has_theme) {
        start_theme = opts.theme;
    } else {
        ui::String saved_t = sapp.config().get_string("appearance.theme", "light");
        settings::ConfigStore::parse_theme_mode(saved_t.c_str(), &start_theme);
    }
    ui::ThemeMode base_theme = ui::ThemeMode::Light;
    {
        ui::String saved_base = sapp.config().get_string("appearance.last_base_theme", "light");
        settings::ConfigStore::parse_theme_mode(saved_base.c_str(), &base_theme);
        if (base_theme == ui::ThemeMode::HighContrast) base_theme = ui::ThemeMode::Light;
    }
    if (start_theme == ui::ThemeMode::HighContrast) {
        ui::set_theme(base_theme);
        if (opts.has_accent) {
            ui::set_accent_color(opts.accent);
        } else if (sapp.config().has_key("appearance.accent")) {
            ui::set_accent_color(
                sapp.config().get_color("appearance.accent", ui::active_theme().accent));
        }
        ui::a11y().set_high_contrast(true);
    } else {
        ui::set_theme(start_theme);
        if (opts.has_accent) {
            ui::set_accent_color(opts.accent);
        } else if (sapp.config().has_key("appearance.accent")) {
            ui::set_accent_color(
                sapp.config().get_color("appearance.accent", ui::active_theme().accent));
        }
    }

    if (opts.lang && opts.lang[0]) {
        settings::set_settings_locale(opts.lang);
    } else if (sapp.config().has_key("locale.lang")) {
        settings::set_settings_locale(sapp.config().get_string("locale.lang", "en").c_str());
    }

    if (opts.has_text_scale) {
        ui::a11y().set_text_scale(opts.text_scale);
    } else if (sapp.config().has_key("a11y.text_scale")) {
        ui::a11y().set_text_scale(sapp.config().get_float("a11y.text_scale", 1.0f));
    }
    if (sapp.config().has_key("a11y.reduced_motion")) {
        ui::a11y().set_reduced_motion(sapp.config().get_bool("a11y.reduced_motion", false));
    }
    if (sapp.config().has_key("a11y.always_focus_ring")) {
        ui::a11y().set_always_show_focus_ring(
            sapp.config().get_bool("a11y.always_focus_ring", false));
    }
    if (opts.no_anim) {
        sapp.set_animations_enabled(false);
    }

    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    sigprocmask(SIG_BLOCK, &mask, nullptr);
    int sig_fd = signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);

    ui::App app;
    if (!app.connect()) {
        fprintf(stderr, "[ERR] settings: failed to connect to Wayland compositor\n");
        if (sig_fd >= 0) close(sig_fd);
        return 1;
    }

    uint64_t sig_watch = 0;
    if (sig_fd >= 0) {
        sig_watch = app.loop().add_fd(sig_fd, POLLIN, [&app, sig_fd](short) {
            struct signalfd_siginfo info;
            while (read(sig_fd, &info, sizeof(info)) == static_cast<ssize_t>(sizeof(info))) {
                if (info.ssi_signo == SIGINT || info.ssi_signo == SIGTERM) {
                    app.quit(0);
                }
            }
        });
    }

    ui::WindowOptions wopts;
    wopts.title = settings::loc_str("Brisa Settings", "Configuración de Brisa");
    wopts.app_id = "org.brisa.settings";
    wopts.width = opts.width;
    wopts.height = opts.height;
    wopts.min_width = 640;
    wopts.min_height = 460;

    ui::Window *win = app.create_window(wopts);
    if (!win) {
        fprintf(stderr, "[ERR] settings: failed to create window\n");
        if (sig_watch != 0) app.loop().remove_fd(sig_watch);
        if (sig_fd >= 0) close(sig_fd);
        return 1;
    }
    if (opts.maximized) {
        win->set_maximized(true);
    }

    sapp.set_wayland_context(app.wl_display(), win);
    sapp.init(&app.loop(), opts.page);
    sapp.host().attach_window(win);
    sapp.on_request_quit = [&app]() { app.quit(0); };

    win->on_resize = [&sapp](const ui::ResizeEvent &ev) {
        sapp.handle_resize(ev.width, ev.height);
        sapp.host().invalidate_all();
    };
    win->on_key = [&sapp](const ui::KeyEvent &ev) {
        if (sapp.handle_global_key(ev)) {
            return;
        }
        sapp.host().dispatch_key(ev);
    };
    win->on_close = [&app]() { app.quit(0); };

    bool ready_printed = false;
    win->on_frame = [win, &sapp, &ready_printed]() {
        if (!ready_printed && win->configured()) {
            ready_printed = true;
            uint32_t sc = (win->scale_120() * 100u + 60u) / 120u;
            printf("[READY] settings theme=%s lang=%s page=%s size=%dx%d phys=%dx%d scale=%u%% "
                   "sandbox=%d\n",
                   settings::ConfigStore::theme_mode_name(ui::active_theme_mode()),
                   settings::settings_locale(), sapp.registry().current_page_id(), win->width(),
                   win->height(), win->phys_width(), win->phys_height(), static_cast<unsigned>(sc),
                   sapp.config().is_sandboxed() ? 1 : 0);
            fflush(stdout);
        }
    };

    if (opts.verbose) {
        printf("[OK] settings: started (pid=%d)\n", static_cast<int>(getpid()));
        fflush(stdout);
    }

    int rc = app.run();

    if (sig_watch != 0) {
        app.loop().remove_fd(sig_watch);
    }
    if (sig_fd >= 0) {
        close(sig_fd);
    }
    sapp.shutdown();
    app.destroy_window(win);

    if (opts.verbose) {
        printf("[OK] settings: exiting (rc=%d)\n", rc);
        fflush(stdout);
    }
    return rc;
}
