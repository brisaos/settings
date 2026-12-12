# Brisa Settings (`settings`)

Native modular system settings application for BrisaOS, built with `libui.a` and static `musl-gcc`. Designed around a clean Windows 11-inspired Fluent UI (Mica, Acrylic overlays, Light/Dark/High Contrast, HiDPI) with instant `Ctrl+K` search, live previews, keyboard-first navigation, and ~0% idle CPU.

- **Binary:** `/bin/settings`
- **App ID:** `org.brisa.settings` (descriptor: [`share/apps/settings.app`](share/apps/settings.app))
- **Roadmap:** [`ROADMAP.md`](ROADMAP.md)

## Build & test

Requires an already-built BrisaOS repository (`make` in `../../os`, or set `BRISA_OS_DIR=...`). Everything builds inside Linux (WSL/Ubuntu).

```bash
make check                 # compile every source with -Werror
make                       # build/settings (static)
make unit-test             # host unit tests (tests/test_settings.cpp)
make install DESTDIR=...   # installs /bin/settings and the .app descriptor
```

From the BrisaOS repository:

```bash
make run-app APP=settings ARGS="--theme dark --sandbox /tmp/brisa-settings-sandbox"
```
