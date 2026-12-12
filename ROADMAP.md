# Brisa Settings (`settings`) — Roadmap

Native modular system settings application for **BrisaOS** (Roadmap task **11.3**), built with `libui.a` and static `musl-gcc`.

- **Display name:** `Brisa Settings` (`Configuración`)
- **Binary / App ID:** `/bin/settings` (`org.brisa.settings`)
- **Design goals:** Surpass Windows 11 Settings in both aesthetics and utility—instant navigation, ~0% idle CPU, zero clutter, universal `Ctrl+K` search with live values and jump-to-highlight, live previews, full keyboard accessibility, and a modular `PageRegistry` ready to grow cleanly across OS Phases 12–15.

---

## Architecture & Extensibility Principles

1. **100% real, zero fake controls:** Every exposed setting maps to an actually implemented BrisaOS subsystem. Future-phase sections (PipeWire audio, multi-user `/etc/shadow`, ACPI policies, UAC/sandboxing, A/B updates, Wi-Fi/Bluetooth) plug cleanly into `PageRegistry` with `is_available()` gating as each OS phase lands.
2. **Three-layer separation:** Injectable system backends (`src/backend/`), reusable Fluent settings UI kit (`src/ui_kit/`), and self-registering pages (`src/pages/`).
3. **~0% idle CPU:** No background polling timers; pages refresh lazily on `on_enter()` or `Ctrl+R`, and any active animation (`ui::Animator`) or clock timer disarms immediately when idle or navigating away.
4. **Safe host preview (`--sandbox`):** Running on host Wayland (WSLg/Linux) via `make run-app APP=settings` isolates system writes inside a sandbox directory so host `/etc` files are never touched.

---

## Milestones

### Stage 1 — Foundations, Modular Core, Fluent UI Kit & Navigation Shell
- [x] **1.1** Repository scaffold: local Git repo, `Makefile`, `.gitignore`, `.gitattributes`, `share/apps/settings.app`, `README.md`, and `ROADMAP.md`.
- [x] **1.2** Bilingual `en`/`es` helper (`src/i18n_local.*`), atomic INI `ConfigStore` (`src/config_store.*`) with `$XDG_RUNTIME_DIR` compatibility mirror and `--sandbox` path isolation, plus initial host unit tests.
- [x] **1.3** Modular `PageRegistry` (`src/page_registry.*`) with `is_available()` feature gating and Back/Forward history stack, plus universal bilingual `SearchIndex` (`src/search_index.*`) with accent-folding, technical synonyms, relevance ranking, and live value providers.
- [x] **1.4** Reusable Fluent Settings UI Kit (`src/ui_kit/setting_cards.*`): `MicaRoot`, `SectionHeader`, `StatusPill`, `UsageBar`, `SettingCard` (with animated search highlight pulse), `ActionRow`, `ExpanderCard`, and `ToastBanner` (with Undo).
- [x] **1.5** Responsive `NavSidebar` (236 px full rail <-> 56 px compact rail), `HeaderBar` (Back/Forward, clickable Breadcrumbs, Refresh, quick theme toggle), and `SearchPalette` (`Ctrl+K` Acrylic command overlay) (`src/ui_kit/nav_shell.*`).
- [ ] **1.6** Application shell (`src/main.cpp`): CLI options (`--theme`, `--accent`, `--lang`, `--page`, `--text-scale`, `--width`, `--height`, `--maximized`, `--sandbox`, `--no-anim`, `-v`), keyboard shortcuts (`Ctrl+K`/`Ctrl+F`, `Alt+Left`/`Alt+Right`, `Ctrl+1..9`, `Ctrl+R`/`F5`, `Esc`, `Alt+F4`/`Ctrl+Q`), `[READY]` telemetry line, and live Stage 1 pages (`Home`, `Personalization`, `Time & Language`, `Accessibility`, `System`).
- [ ] **1.7** Stage 1 verification: comprehensive host unit + offscreen Light/Dark/HC/200% HiDPI render tests (`tests/test_settings.cpp`), `os/scripts/build-apps.sh` discovery check, and updated `README.md` / `ROADMAP.md`.

### Stage 2 — System, Hardware, Storage, Services & Lock Profile
- [ ] **2.1** `sys_info` backend: live hostname (`/etc/hostname` + `sethostname`), `uname`, CPU, RAM + zram, uptime, boot mode, battery, and power actions.
- [ ] **2.2** `storage` backend: `/proc/mounts`, `statvfs` bars, `/dev/disk/by-*`, and USB `/media/*` safe eject (`umount2`).
- [ ] **2.3** `services` & `auth` backends: `/etc/services.d/*.conf` + `/run/*.pid` + persistent logs (`/var/log/{init,kern}.log`) and `/etc/brisa-auth.conf` lock profile/password management.
- [ ] **2.4** Full **Home**, **System**, and **Lock Screen** pages with Copy Specs, Hostname rename, Storage bars, Services inspector, and Lock password dialog.

### Stage 3 — Personalization, Display & Live Visual Previews
- [ ] **3.1** `personalization` & `display` backends: wallpaper scanner (`/usr/share/wallpapers/`), theme/accent/wallpaper mode persistence, live Wayland `wl_output` v4 + `zxdg_output_manager_v1` v3 monitor discovery, `/sys/class/backlight` + `display.conf` brightness.
- [ ] **3.2** Rich preview widgets (`src/ui_kit/previews.*`): `DesktopPreviewCard` (live miniature desktop), `AccentSwatchGrid` (with WCAG AA/AAA contrast readout), `WallpaperGallery`, and `MonitorMapWidget`.
- [ ] **3.3** Full **Personalization** and **Display** pages.

### Stage 4 — Network & Firewall, Devices & Input, Apps & Notifications, Time & Language, Accessibility
- [ ] **4.1** `network` backend & **Network & Firewall** page: `/run/net/ctl`, leases, `/etc/resolv.conf`, `/etc/hosts`, `fwctl` policies + live counters, 1-click Ping/DNS diagnostics.
- [ ] **4.2** `input` backend & **Devices & Input** page: `/dev/input/event*` classification, `/usr/share/keymaps/*.map` + `loadkeys`, key repeat sliders, live typing test box, USB drives, `/proc/modules` viewer.
- [ ] **4.3** `apps_notify` backend & **Apps & Notifications** page: `.app` registry, taskbar/Start pins, desktop icon overrides, file associations, `notify.sock` status/clear/test toast, DND toggle.
- [ ] **4.4** `time_locale` backend & full **Time & Language** and **Accessibility** pages: grouped searchable `/usr/share/zoneinfo` picker, atomic `/etc/localtime`, manual date/time, language catalogs, live typography preview, and BrisaOS keyboard shortcuts cheat sheet.

### Stage 5 — OS Live-Sync Hooks & Headless QEMU Verification
- [ ] **5.1** Optional surgical live-reload hooks in `os/`: `desktop-shell` `inotify` config reload and `compositor` runtime output scale/position/keymap/repeat requests (with ADR).
- [ ] **5.2** `os/scripts/run-app.sh` automatic sandbox for `settings`, headless QEMU integration + screenshot test (`scripts/test-settings.sh`), and `docs/16-apps.md` + `os/ROADMAP.md` update.

---

## Future OS Phase Extension Slots (Phases 12–15)

- **Phase 12.1 (Users & Login):** Upgrade `Lock Screen` -> full `Accounts` page over `/etc/passwd` + `/etc/shadow`.
- **Phase 12.3 (Config Storage):** Swap `ConfigStore` file backend for unified OS config service.
- **Phase 12.4 (Audio):** Register dedicated `Sound` page with PipeWire/ALSA device routing and per-app mixer.
- **Phase 12.5 (ACPI Power):** Register dedicated `Power & Battery` page (lid/idle policies, CPU governors).
- **Phase 12.8 / 12.7 (NTP & Notifications):** Add NTP toggle to `Time & Language` and per-app notification rules.
- **Phase 13 (Security):** Register `Security & Privacy` page (UAC elevation, app sandboxing, per-port firewall rules).
- **Phase 14 (Updates & Packaging):** Register `Updates & Recovery` page (A/B signed updates, rollback).
- **Phase 15 (Real Hardware):** Add Wi-Fi (`iwd`) to `Network`, register `Bluetooth` page (hardware-gated via `is_available()`), add touchpad gesture settings to `Devices & Input`.
