# Brisa Settings (`settings`)

[![CI](https://github.com/brisaos/settings/actions/workflows/ci.yml/badge.svg)](https://github.com/brisaos/settings/actions/workflows/ci.yml) [![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

Native modular system settings application for BrisaOS, built with `libui.a` and static `musl-gcc`. It pairs a clean Windows 11-inspired Fluent UI (Mica window backdrop, Acrylic command overlays, Light/Dark/High Contrast, HiDPI) with instant `Ctrl+K` bilingual search, live previews, keyboard-first navigation, and ~0% idle CPU.

- **Binary:** `/bin/settings` (~2.5 MiB static unstripped)
- **App ID:** `org.brisa.settings` (descriptor: [`share/apps/settings.app`](share/apps/settings.app))
- **Roadmap:** [`ROADMAP.md`](ROADMAP.md)

## Features (Stages 1–5)

- **Modular `PageRegistry`:** Self-registering settings pages with `is_available()` runtime/hardware gating so future BrisaOS phases (audio, multi-user accounts, power, security, updates, Wi-Fi/Bluetooth) plug in cleanly without rewriting the shell.
- **Universal `Ctrl+K` Search Palette:** Instant bilingual (`en`/`es`) search with Spanish accent-folding, technical synonyms, live current-value badges, and jump-to-setting scroll + animated accent highlight pulse.
- **Responsive Fluent Chrome:** Mica navigation rail (`236 px` full <-> `56 px` compact icon rail below `720 px`), sticky `HeaderBar` with Back/Forward history, clickable breadcrumbs, quick theme toggle, Refresh, and floating Acrylic `ToastBanner` with Undo.
- **Live Pages:**
  - **Home:** Live device overview card (`uname`, hostname, CPU/cores, RAM, uptime, Copy specs), quick Light/Dark/High Contrast toggles, and jump cards with live status pills across all major pages (Personalization, Display, Network, Devices, Apps, Time & Language, Accessibility, System, Storage, Lock Screen).
  - **System:** Full hardware summary, **Rename device** dialog (`/etc/hostname` + `sethostname`), memory + compressed **zram0** usage, firmware/UEFI & boot `cmdline`, **Storage & Drives** (`/proc/mounts` + `statvfs` + `/dev/disk/by-*` + safe USB `/media/*` **Eject**), Battery/AC + init **Restart / Shut down** confirmation dialogs, `/etc/services.d/*.conf` + `/run/*.pid` **Services** inspector, `/var/log/{init,kern}.log` viewer, and Settings persistence paths.
  - **Display:** Interactive `MonitorMapWidget` fed by live Wayland `wl_output` v4 + `zxdg_output_manager_v1` v3 outputs, resolution/refresh/physical dimensions readout, per-output preferred scale (`100%–200%`), and `/sys/class/backlight` + `display.conf` brightness slider.
  - **Network & Firewall:** Interface status cards from `/run/net/ctl` & `/sys/class/net` with Enable/Disable (`UP`/`DOWN`), Renew DHCP, and Release actions, inline `/etc/resolv.conf` (IPv4/IPv6 + Restore DHCP) and `/etc/hosts` list/add/remove controls, `fwctl` policy + live counter inspection, and async Ping / DNS diagnostics.
  - **Devices & Input:** `/sys/class/input/event*` hardware classification, `/usr/share/keymaps/*.map` + `/etc/keymap` + `loadkeys` persistence, key repeat rate/delay sliders, live typing test box, USB drive eject summary, and `/proc/modules` kernel module viewer.
  - **Personalization:** Live `DesktopPreviewCard` (miniature wallpaper + floating window + taskbar), Theme Mode (`Light` / `Dark` / `High Contrast`), `AccentSwatchGrid` with custom `#RRGGBB` input and live WCAG 2.1 `AA`/`AAA` contrast ratios, plus `WallpaperGallery` (`/usr/share/wallpapers/` SVG/PNG/JPEG + `Brisa Bloom`), solid color picker, and wallpaper fit mode persistence (`wallpaper.conf`).
  - **Apps & Notifications:** `/usr/share/apps` + `~/.config/brisa/apps` `.app` registry manager with Start/taskbar pin and desktop icon toggles, interactive MIME/extension default handler selectors, Do Not Disturb persistence, and `notify.sock` daemon status, Clear all, and Test notification triggers.
  - **Time & Language:** Live local/UTC clock with 12h/24h toggle, manual Date & Time modal (`clock_settime`), grouped searchable `/usr/share/zoneinfo` region/city picker with atomic `/etc/localtime` + `/etc/timezone` updates, and `/usr/share/locale/*.lang` catalog scanner.
  - **Accessibility:** Live typography preview, Text Scale (`75%–200%`), High Contrast, Reduced Motion, Always Show Focus Rings, and an expandable BrisaOS keyboard shortcuts cheat sheet.
  - **Lock Screen:** Sign-in profile (`display_name`, username) and SHA-256 salted password management backed by `/etc/brisa-auth.conf` (with live modal configure/set/remove password dialog).
- **Atomic `ConfigStore` & Host `--sandbox` Safety:** Persists preferences atomically to `~/.config/brisa/settings.conf` (mirroring runtime compatibility files to `$XDG_RUNTIME_DIR/`), and automatically sandboxes writes under `/tmp/brisa-settings-sandbox` (or `os/build/app-sandbox-settings` via `make run-app APP=settings`) when previewed on a non-BrisaOS Linux/WSLg host.
- **Live OS Sync ([ADR 0020](https://github.com/brisaos/brisaos/blob/main/docs/decisions/0020-settings-live-sync.md)):** `desktop-shell` watches `$XDG_RUNTIME_DIR` + `/etc/brisa-auth.conf` + `$HOME/.local/share/apps` via non-blocking `inotify`, while `compositor` handles live output scale/position, keymap (`SET_KEYMAP`), and key-repeat (`SET_REPEAT`) commands over `$XDG_RUNTIME_DIR/compositor-ctl.sock`.
- **~0% idle CPU:** No background polling; animations disarm their timer immediately upon completion.

## Keyboard shortcuts

| Key | Action |
| :--- | :--- |
| `Ctrl+K` / `Ctrl+F` | Open universal Settings search palette |
| `Alt+Left` / `Alt+Right` | Navigate history Back / Forward |
| `Ctrl+1`..`Ctrl+9` | Jump directly to a sidebar category |
| `Ctrl+R` / `F5` | Refresh live status on the active page |
| `Tab` / `Shift+Tab` | Move keyboard focus across controls |
| `Ctrl+Z` | Undo the active toast change (when an Undo action is shown) |
| `Esc` | Close search palette, dismiss toast, or leave subpage |
| `Alt+F4` / `Ctrl+Q` | Exit |

## Usage

```
settings [options]
```

| Option | Description |
| :--- | :--- |
| `--theme light\|dark\|hc` | Initial theme (`hc` = High Contrast) |
| `--accent RRGGBB` | Accent color hex override |
| `--lang en\|es` | Interface language |
| `--page ID` | Initial page (`home`, `system`, `display`, `network`, `devices`, `personalization`, `apps`, `time_lang`, `accessibility`, `lock`) |
| `--text-scale N` | Text scale factor (`0.75`–`2.50`) |
| `--width N` / `--height N` | Initial window size (default `960x640`, min `640x460`) |
| `--maximized` | Start maximized |
| `--sandbox DIR` | Isolate config and system path writes inside `DIR` |
| `--no-sandbox` | Disable automatic host sandbox protection |
| `--no-anim` | Disable UI animations |
| `-v` | Verbose lifecycle output |
| `-h`, `--help` | Show help |

## Build & test

Requires Linux x86_64 or WSL2 (Ubuntu 24.04 is the reference) and a checkout of [BrisaOS](https://github.com/brisaos/brisaos), which provides the UI toolkit (`libui.a`) and the graphics libraries. The `Makefile` expects it at `../../os`; set `BRISA_OS_DIR=...` to use another path.

```bash
sudo apt-get install -y build-essential musl-tools linux-libc-dev bison bzip2 meson ninja-build pkg-config python3-mako curl git

git clone https://github.com/brisaos/brisaos.git os
git clone https://github.com/brisaos/settings.git brisa-apps/settings
make -C os build-app APP=settings   # builds libui.a, its dependencies and this app
cd brisa-apps/settings
```

Then, inside this repository:

```bash
make check                 # compile every source with -fanalyzer and -Werror
make                       # build/settings (static)
make unit-test             # host unit + offscreen render tests (tests/test_settings.cpp)
make install DESTDIR=...   # installs /bin/settings, .app descriptor, and share/locale/*.lang
```

From the BrisaOS repository:

```bash
make list-apps                                  # confirms settings is discovered
make build-app APP=settings                     # incremental build of libui.a + settings
make run-app APP=settings ARGS="--theme dark"   # run directly on host Wayland (WSLg/Linux, auto-sandboxed)
bash scripts/test-settings.sh                   # headless QEMU screenshot + live-sync integration test
```

## Source layout

| File | Contents |
| :--- | :--- |
| `src/i18n_local.*` | App `.lang` catalog registration (`share/locale/` + `ui::i18n()`) and Spanish accent-folding |
| `src/config_store.*` | `flock`-synchronized atomic INI persistence with reload-merge, `$XDG_RUNTIME_DIR` mirrors, and `--sandbox` isolation |
| `src/search_index.*` | Global bilingual search engine with synonym scoring and live value providers |
| `src/page_registry.*` | `SettingsPage` interface, `PageRegistry`, `is_available()` gating, and history stack |
| `src/backend/sys_info.*` | Hostname, hardware, `/proc/meminfo` + `zram0`, uptime, UEFI/cmdline, battery, and PID 1 power actions |
| `src/backend/storage.*` | `/proc/mounts` parser, `statvfs` usage, `/dev/disk/by-*` labels/UUIDs, and safe `/media/*` `umount2` eject |
| `src/backend/services.*` | `/etc/services.d/*.conf` + `/run/*.pid` inspector and `/var/log/{init,kern}.log` tail reader |
| `src/backend/auth.*` | `/etc/brisa-auth.conf` SHA-256 salted password & display name backend |
| `src/backend/personalization.*` | Wallpaper scanner, theme/accent/wallpaper persistence (`wallpaper.conf`), and WCAG contrast evaluator |
| `src/backend/display.*` | Live Wayland `wl_output` v4 + `zxdg_output_manager_v1` v3 monitor discovery and `/sys/class/backlight` + `display.conf` |
| `src/backend/network.*` | `/run/net/ctl`, DHCP leases, `/etc/resolv.conf`, `/etc/hosts`, `fwctl`, and Ping/DNS diagnostics |
| `src/backend/input.*` | `/sys/class/input/event*` classification, `/usr/share/keymaps`, `loadkeys`, repeat rates, and `/proc/modules` |
| `src/backend/apps_notify.*` | `.app` manifest scanner, Start/taskbar/desktop pins, MIME associations, DND, and `notify.sock` client |
| `src/backend/time_locale.*` | `/usr/share/zoneinfo` grouped search, atomic `/etc/localtime`, `clock_settime`, and `.lang` catalog scanner |
| `src/ui_kit/setting_cards.*` | `MicaRoot`, `ContentStage`, `SectionHeader`, `StatusPill`, `UsageBar`, `SettingCard`, `ActionRow`, `ExpanderCard`, `ToastBanner` |
| `src/ui_kit/previews.*` | `DesktopPreviewCard`, `AccentSwatchGrid`, `WallpaperGallery`, and `MonitorMapWidget` |
| `src/ui_kit/nav_shell.*` | Responsive `NavSidebar`, `HeaderBar`, and `Ctrl+K` `SearchPalette` |
| `src/pages/core_pages.*` | Live `Home`, `Time & Language` (zone picker + manual time), and `Accessibility` pages |
| `src/pages/stage2_pages.*` | Full `System` and `Lock Screen` pages with rename, power, and lock password dialogs |
| `src/pages/stage3_pages.*` | Full `Display` and `Personalization` pages with live previews and monitor topology |
| `src/pages/stage4_pages.*` | Full `Network & Firewall`, `Devices & Input`, and `Apps & Notifications` pages |
| `src/settings_app.*` | Headless-testable application controller (`SettingsApp`) |
| `src/main.cpp` | Wayland window, CLI options, `signalfd`, and `[READY]` telemetry |
| `tests/test_settings.cpp` | Host unit, interaction, and Light/Dark/HC/200% HiDPI render tests |

## Contributing

See [`CONTRIBUTING.md`](CONTRIBUTING.md). Report security issues privately, as described in [`SECURITY.md`](SECURITY.md).

## License

[MIT](LICENSE). The binary links statically against third-party libraries listed in the BrisaOS [third-party licenses](https://github.com/brisaos/brisaos/blob/main/THIRD_PARTY_LICENSES.md). BrisaOS is an independent project, not affiliated with Microsoft.
