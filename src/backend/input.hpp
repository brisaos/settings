#ifndef BRISA_SETTINGS_BACKEND_INPUT_HPP
#define BRISA_SETTINGS_BACKEND_INPUT_HPP

#include "base.hpp"
#include "config_store.hpp"

#include <stdint.h>

namespace settings {

enum class InputDeviceKind : uint8_t {
    Other = 0,
    Keyboard = 1,
    Mouse = 2,
    Touchpad = 3,
    Touchscreen = 4,
};

struct InputDeviceInfo {
    ui::String event_node;
    ui::String name;
    InputDeviceKind kind = InputDeviceKind::Other;
};

struct KernelModuleInfo {
    ui::String name;
    uint64_t size_bytes = 0;
    int32_t ref_count = 0;
    ui::String state;
};

struct InputPaths {
    const char *sys_input_dir = "/sys/class/input";
    const char *keymaps_dir = "/usr/share/keymaps";
    const char *fallback_keymaps_dir = ""; /* Empty resolves via BRISA_OS_DIR/exe dir. */
    const char *keymap_conf = "/etc/keymap";
    const char *loadkeys_bin = "/bin/loadkeys";
    const char *proc_modules_path = "/proc/modules";
};

struct InputSettingsState {
    ui::String active_keymap;
    int32_t repeat_rate_cps = 25;
    int32_t repeat_delay_ms = 400;
};

/* Scans available *.map keymap names under /usr/share/keymaps (with repo fallback). */
ui::Vec<ui::String> scan_keymaps(const InputPaths &paths = InputPaths());

/* Reads active keymap (/etc/keymap + ConfigStore) and key repeat parameters. */
InputSettingsState load_input_state(const ConfigStore *cfg = nullptr,
                                    const InputPaths &paths = InputPaths());

/* Atomically writes /etc/keymap (sandbox-aware), saves ConfigStore + input.conf, runs loadkeys when live. */
bool apply_keymap_and_repeat(const InputSettingsState &state, ConfigStore *cfg = nullptr,
                             const InputPaths &paths = InputPaths(), bool live_exec = true,
                             ui::String *out_err = nullptr);

/* Enumerates and classifies /sys/class/input/event* hardware devices. */
ui::Vec<InputDeviceInfo> collect_input_devices(const InputPaths &paths = InputPaths());
const char *input_device_kind_label(InputDeviceKind k);

/* Lists loaded Linux kernel modules from /proc/modules. */
ui::Vec<KernelModuleInfo> collect_kernel_modules(const InputPaths &paths = InputPaths());

} // namespace settings

#endif
