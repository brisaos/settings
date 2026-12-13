#include "pages/stage2_pages.hpp"

#include "backend/auth.hpp"
#include "backend/services.hpp"
#include "backend/storage.hpp"
#include "backend/sys_info.hpp"
#include "i18n_local.hpp"
#include "layout.hpp"
#include "text_edit.hpp"
#include "theme.hpp"
#include "ui_kit/setting_cards.hpp"
#include "widgets.hpp"

#include <stdio.h>
#include <string.h>

namespace settings {

namespace {

/* ---------------- 1. Full SystemPage ---------------- */

class SystemPage : public SettingsPage {
  public:
    ~SystemPage() override {
        close_dialogs();
        delete rename_dialog_;
        delete power_dialog_;
    }

    PageMeta meta() const override {
        PageMeta m;
        m.id = "system";
        m.icon = "desktop";
        m.title_en = "System";
        m.title_es = "Sistema";
        m.subtitle_en = "Hardware, memory, storage, services, and power";
        m.subtitle_es = "Hardware, memoria, almacenamiento, servicios y energía";
        m.order = 20;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        /* ---- About & Hostname ---- */
        sec_about_ = new SectionHeader("");
        col->add_child(sec_about_);

        about_card_ = new SettingCard("info", "", "");
        auto *about_actions = new ui::Row();
        about_actions->set_gap(6);
        about_actions->set_cross_align(ui::Align::Center);
        rename_btn_ = new ui::Button("", ui::ButtonVariant::Standard);
        rename_btn_->on_click = [this]() { open_rename_dialog(); };
        copy_btn_ = new ui::Button("", ui::ButtonVariant::Accent);
        copy_btn_->set_icon_name("copy");
        copy_btn_->on_click = [this]() { copy_specs(); };
        about_actions->add_child(rename_btn_);
        about_actions->add_child(copy_btn_);
        about_card_->set_trailing(about_actions);
        col->add_child(about_card_);

        /* ---- Memory, zram & Boot ---- */
        sec_mem_ = new SectionHeader("");
        col->add_child(sec_mem_);

        mem_exp_ = new ExpanderCard("desktop", "", "");
        mem_exp_->set_expanded(true);
        ram_bar_ = new UsageBar("RAM", 0.0f, "");
        swap_bar_ = new UsageBar("Swap / zram", 0.0f, "");
        boot_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        boot_lbl_->set_secondary(true);
        cmdline_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        cmdline_lbl_->set_secondary(true);
        mem_exp_->body()->add_child(ram_bar_);
        mem_exp_->body()->add_child(swap_bar_);
        mem_exp_->body()->add_child(boot_lbl_);
        mem_exp_->body()->add_child(cmdline_lbl_);
        col->add_child(mem_exp_);

        /* ---- Storage & Removable USB ---- */
        sec_storage_ = new SectionHeader("");
        col->add_child(sec_storage_);

        storage_exp_ = new ExpanderCard("folder", "", "");
        storage_exp_->set_expanded(true);
        col->add_child(storage_exp_);

        /* ---- Battery & Power Actions ---- */
        sec_power_ = new SectionHeader("");
        col->add_child(sec_power_);

        battery_card_ = new SettingCard("battery", "", "");
        battery_pill_ = new StatusPill("", PillTone::Success, true, false);
        battery_card_->set_trailing(battery_pill_);
        battery_card_->set_visible(false);
        col->add_child(battery_card_);

        power_card_ = new SettingCard("power", "", "");
        auto *pwr_row = new ui::Row();
        pwr_row->set_gap(6);
        pwr_row->set_cross_align(ui::Align::Center);
        reboot_btn_ = new ui::Button("", ui::ButtonVariant::Standard);
        reboot_btn_->on_click = [this]() { open_power_confirm(PowerAction::Reboot); };
        poweroff_btn_ = new ui::Button("", ui::ButtonVariant::Standard);
        poweroff_btn_->on_click = [this]() { open_power_confirm(PowerAction::PowerOff); };
        pwr_row->add_child(reboot_btn_);
        pwr_row->add_child(poweroff_btn_);
        power_card_->set_trailing(pwr_row);
        col->add_child(power_card_);

        /* ---- Services & Persistent Logs ---- */
        sec_services_ = new SectionHeader("");
        col->add_child(sec_services_);

        svc_exp_ = new ExpanderCard("terminal", "", "");
        col->add_child(svc_exp_);

        log_exp_ = new ExpanderCard("info", "", "");
        auto *log_tabs = new ui::Row();
        log_tabs->set_gap(6);
        log_tabs->set_cross_align(ui::Align::Center);
        init_log_btn_ = new ui::Button("init.log", ui::ButtonVariant::Accent);
        init_log_btn_->on_click = [this]() {
            show_kern_log_ = false;
            sync_log_viewer();
        };
        kern_log_btn_ = new ui::Button("kern.log", ui::ButtonVariant::Standard);
        kern_log_btn_->on_click = [this]() {
            show_kern_log_ = true;
            sync_log_viewer();
        };
        log_tabs->add_child(init_log_btn_);
        log_tabs->add_child(kern_log_btn_);
        log_text_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        log_text_lbl_->set_secondary(true);
        log_exp_->body()->add_child(log_tabs);
        log_exp_->body()->add_child(log_text_lbl_);
        col->add_child(log_exp_);

        /* ---- Settings Config Storage ---- */
        sec_cfg_ = new SectionHeader("");
        col->add_child(sec_cfg_);

        cfg_exp_ = new ExpanderCard("settings", "", "");
        cfg_path_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        cfg_path_lbl_->set_secondary(true);
        rt_path_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        rt_path_lbl_->set_secondary(true);
        cfg_exp_->body()->add_child(cfg_path_lbl_);
        cfg_exp_->body()->add_child(rt_path_lbl_);
        col->add_child(cfg_exp_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_leave() override { close_dialogs(); }

    void on_refresh() override {
        if (!about_card_) return;
        SysInfoSnapshot s = collect_sys_info(ctx_ ? ctx_->config : nullptr);

        ui::String title = ui::String::format("%s · %s %s", s.hostname.c_str(), s.os_name.c_str(),
                                              s.os_version.c_str());
        ui::String up = format_uptime_human(s.uptime_seconds, is_spanish_locale());
        ui::String sub = ui::String::format(
            "%s %s (%s) · %s (%d %s) · %s: %s", s.kernel_name.c_str(), s.kernel_release.c_str(),
            s.arch.c_str(), s.cpu_model.c_str(), s.cpu_cores, loc_str("cores", "núcleos"),
            loc_str("Uptime", "Activo"), up.c_str());
        about_card_->set_title(title.c_str());
        about_card_->set_subtitle(sub.c_str());

        if (s.mem_total_kb > 0) {
            uint64_t used = (s.mem_total_kb > s.mem_avail_kb) ? (s.mem_total_kb - s.mem_avail_kb) : 0;
            float ratio = static_cast<float>(used) / static_cast<float>(s.mem_total_kb);
            ui::String val = ui::String::format("%s / %s", format_kib_human(used).c_str(),
                                                format_kib_human(s.mem_total_kb).c_str());
            ram_bar_->set_ratio(ratio);
            ram_bar_->set_value_text(val.c_str());
            mem_exp_->set_summary_pill(val.c_str(),
                                       ratio > 0.85f ? PillTone::Warning : PillTone::Success);
        }
        if (s.swap_total_kb > 0) {
            uint64_t su = (s.swap_total_kb > s.swap_free_kb) ? (s.swap_total_kb - s.swap_free_kb) : 0;
            float sr = static_cast<float>(su) / static_cast<float>(s.swap_total_kb);
            ui::String sval = ui::String::format("%s / %s", format_kib_human(su).c_str(),
                                                 format_kib_human(s.swap_total_kb).c_str());
            if (s.zram_present) {
                sval.append(ui::String::format(" (zram %s -> %s)",
                                               format_bytes_human(s.zram_orig_data_bytes).c_str(),
                                               format_bytes_human(s.zram_compr_data_bytes).c_str())
                                .c_str());
            }
            swap_bar_->set_ratio(sr);
            swap_bar_->set_value_text(sval.c_str());
            swap_bar_->set_visible(true);
        } else {
            swap_bar_->set_visible(false);
        }

        ui::String boot_s = ui::String::format("%s: %s · %s",
                                               loc_str("Firmware", "Firmware"),
                                               s.uefi_boot ? "UEFI" : "Legacy BIOS",
                                               s.is_brisa_runtime
                                                   ? loc_str("BrisaOS kernel", "Kernel BrisaOS")
                                                   : loc_str("Host preview", "Vista en host"));
        boot_lbl_->set_text(boot_s.c_str());
        if (!s.kernel_cmdline.empty()) {
            ui::String cmd = ui::String::format("cmdline: %s", s.kernel_cmdline.c_str());
            cmdline_lbl_->set_text(cmd.c_str());
            cmdline_lbl_->set_visible(true);
        } else {
            cmdline_lbl_->set_visible(false);
        }

        if (s.battery_present) {
            ui::String bt = ui::String::format("%s · %d%%",
                                               loc_str("Battery", "Batería"), s.battery_pct);
            ui::String bsub = ui::String::format(
                "%s: %s · AC: %s", loc_str("Status", "Estado"),
                s.battery_status.empty() ? "Unknown" : s.battery_status.c_str(),
                s.ac_online ? loc_str("Connected", "Conectado")
                            : loc_str("On battery", "Con batería"));
            ui::String bpill = ui::String::format("%d%%", s.battery_pct);
            battery_card_->set_title(bt.c_str());
            battery_card_->set_subtitle(bsub.c_str());
            battery_pill_->set_text(bpill.c_str());
            battery_pill_->set_tone(
                s.battery_charging ? PillTone::Accent
                                   : (s.battery_pct < 20 ? PillTone::Danger : PillTone::Success));
            battery_card_->set_visible(true);
        } else {
            battery_card_->set_visible(false);
        }

        populate_storage();
        populate_services();
        sync_log_viewer();

        if (ctx_ && ctx_->config) {
            bool sb = ctx_->config->is_sandboxed();
            cfg_exp_->set_summary_pill(
                sb ? loc_str("Sandbox", "Sandbox") : loc_str("Live OS", "Sistema"),
                sb ? PillTone::Warning : PillTone::Success);
            ui::String cp = ui::String::format("%s: %s", loc_str("Config file", "Archivo config"),
                                               ctx_->config->config_path().c_str());
            ui::String rp = ui::String::format("%s: %s", loc_str("Runtime dir", "Dir runtime"),
                                               ctx_->config->runtime_dir().c_str());
            cfg_path_lbl_->set_text(cp.c_str());
            rt_path_lbl_->set_text(rp.c_str());
        }
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "system.about";
            it.page_id = "system";
            it.icon = "info";
            it.title_en = "About This Device & Hostname";
            it.title_es = "Acerca del equipo y nombre";
            it.desc_en = "Hostname, kernel version, CPU, uptime, boot mode, and Copy specs";
            it.desc_es = "Nombre de equipo, kernel, CPU, actividad, arranque y copiar datos";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "about specs kernel hostname rename cpu uname version acerca equipo nombre";
            it.value_provider = [this]() {
                const ConfigStore *cfg = (ctx_ && ctx_->config) ? ctx_->config : search_config();
                return collect_sys_info(cfg).hostname;
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "system.memory";
            it.page_id = "system";
            it.icon = "desktop";
            it.title_en = "Memory & zram Swap";
            it.title_es = "Memoria y swap zram";
            it.desc_en = "Live RAM, compressed zram usage, and boot cmdline";
            it.desc_es = "Uso en vivo de RAM, swap zram comprimido y arranque";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "ram memory swap zram meminfo uefi bios cmdline memoria";
            it.value_provider = []() {
                return format_kib_human(collect_sys_info().mem_total_kb);
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "system.storage";
            it.page_id = "system";
            it.icon = "folder";
            it.title_en = "Storage & USB Drives";
            it.title_es = "Almacenamiento y unidades USB";
            it.desc_en = "Mounted partitions, free space, disk labels, and safe USB eject";
            it.desc_es = "Particiones montadas, espacio libre, etiquetas y expulsión USB";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "storage disk partition mount usb eject media ext4 disco almacenamiento";
            it.value_provider = []() {
                StorageSummary st = collect_storage_info();
                return ui::String::format("%s / %s", format_bytes_human(st.used_bytes).c_str(),
                                          format_bytes_human(st.total_bytes).c_str());
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "system.power";
            it.page_id = "system";
            it.icon = "power";
            it.title_en = "Power & Battery";
            it.title_es = "Energía y batería";
            it.desc_en = "Battery level, AC power state, restart, and shut down";
            it.desc_es = "Nivel de batería, alimentación, reiniciar y apagar";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "power battery restart reboot shutdown energia bateria reiniciar apagar";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "system.services";
            it.page_id = "system";
            it.icon = "terminal";
            it.title_en = "System Services & Logs";
            it.title_es = "Servicios y registros del sistema";
            it.desc_en = "Inspect /etc/services.d daemons, PIDs, init.log, and kern.log";
            it.desc_es = "Inspeccionar servicios de init, PIDs, init.log y kern.log";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "services daemons pid init log kern dmesg servicios registros";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "system.config";
            it.page_id = "system";
            it.icon = "settings";
            it.title_en = "Configuration File & Sandbox";
            it.title_es = "Archivo de configuración y sandbox";
            it.desc_en = "Inspect where Brisa Settings persists configuration";
            it.desc_es = "Ver dónde Brisa Settings guarda la configuración";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "config ini settings.conf sandbox runtime path ruta";
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "system.about") == 0) return about_card_;
        if (strcmp(setting_id, "system.memory") == 0) return mem_exp_;
        if (strcmp(setting_id, "system.storage") == 0) return storage_exp_;
        if (strcmp(setting_id, "system.power") == 0) return power_card_;
        if (strcmp(setting_id, "system.services") == 0) return svc_exp_;
        if (strcmp(setting_id, "system.config") == 0) return cfg_exp_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "system.about") == 0 && about_card_) {
            about_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "system.memory") == 0 && mem_exp_) {
            mem_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "system.storage") == 0 && storage_exp_) {
            storage_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "system.power") == 0 && power_card_) {
            power_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "system.services") == 0 && svc_exp_) {
            svc_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "system.config") == 0 && cfg_exp_) {
            cfg_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_about_) return;
        sec_about_->set_title(loc_str("About This Device", "Acerca de este equipo"));
        if (rename_btn_) rename_btn_->set_label(loc_str("Rename", "Renombrar"));
        if (copy_btn_) copy_btn_->set_label(loc_str("Copy specs", "Copiar datos"));
        sec_mem_->set_title(loc_str("Memory, zram & Boot", "Memoria, zram y arranque"));
        mem_exp_->set_title(loc_str("Memory & Compressed Swap", "Memoria y swap comprimido"));
        mem_exp_->set_subtitle(loc_str("Live telemetry from /proc/meminfo & zram0",
                                       "Telemetría en vivo de /proc/meminfo y zram0"));
        sec_storage_->set_title(loc_str("Storage & Drives", "Almacenamiento y unidades"));
        storage_exp_->set_title(loc_str("Mounted Filesystems", "Sistemas de archivos montados"));
        storage_exp_->set_subtitle(
            loc_str("Disk capacity bars and safe USB ejection",
                    "Uso de disco y expulsión segura de unidades USB"));
        sec_power_->set_title(loc_str("Power & Battery", "Energía y batería"));
        power_card_->set_title(loc_str("Power Actions", "Acciones de energía"));
        power_card_->set_subtitle(
            loc_str("Request clean init shutdown or system restart",
                    "Solicitar apagado o reinicio limpio mediante init"));
        if (reboot_btn_) reboot_btn_->set_label(loc_str("Restart", "Reiniciar"));
        if (poweroff_btn_) poweroff_btn_->set_label(loc_str("Shut down", "Apagar"));
        sec_services_->set_title(loc_str("Services & System Logs", "Servicios y registros"));
        svc_exp_->set_title(loc_str("Supervised Services (/etc/services.d)",
                                    "Servicios supervisados (/etc/services.d)"));
        svc_exp_->set_subtitle(
            loc_str("Unit dependencies, restart policy, and live PIDs",
                    "Dependencias de unidad, política de reinicio y PIDs activos"));
        log_exp_->set_title(loc_str("Persistent Boot & Kernel Logs",
                                    "Registros persistentes de inicio y kernel"));
        log_exp_->set_subtitle(loc_str("Tail of /var/log/init.log and /var/log/kern.log",
                                       "Últimas líneas de /var/log/init.log y /var/log/kern.log"));
        sec_cfg_->set_title(loc_str("Configuration Storage", "Almacenamiento de ajustes"));
        cfg_exp_->set_title(loc_str("Settings Persistence", "Persistencia de ajustes"));
        cfg_exp_->set_subtitle(loc_str("Atomic INI configuration and runtime sync paths",
                                       "Configuración INI atómica y rutas de sincronización"));
        on_refresh();
    }

  private:
    void close_dialogs() {
        if (rename_dialog_ && rename_dialog_->is_open()) {
            rename_dialog_->close(ui::DialogResult::Cancel);
        }
        if (power_dialog_ && power_dialog_->is_open()) {
            power_dialog_->close(ui::DialogResult::Cancel);
        }
    }

    void copy_specs() {
        SysInfoSnapshot s = collect_sys_info(ctx_ ? ctx_->config : nullptr);
        ui::String clip = format_specs_summary(s, is_spanish_locale());
        ui::clipboard().set_text(clip.c_str());
        if (ctx_ && ctx_->show_toast) {
            ctx_->show_toast(
                loc_str("Copied device specifications", "Especificaciones copiadas"), false, nullptr);
        }
    }

    void open_rename_dialog() {
        if (!ctx_ || !ctx_->host) return;
        SysInfoSnapshot cur = collect_sys_info(ctx_->config);
        if (!rename_dialog_) {
            rename_dialog_ = new ui::Dialog();
            auto *body = new ui::Column();
            body->set_gap(8);
            body->set_cross_align(ui::Align::Stretch);

            rename_hint_lbl_ = new ui::Label("", ui::TextStyle::Caption);
            rename_hint_lbl_->set_secondary(true);
            rename_input_ = new ui::TextBox("brisa-desktop");
            rename_err_lbl_ = new ui::Label("", ui::TextStyle::Caption);
            rename_err_lbl_->set_visible(false);

            body->add_child(rename_hint_lbl_);
            body->add_child(rename_input_);
            body->add_child(rename_err_lbl_);
            rename_dialog_->set_content(body);
        }

        rename_dialog_->set_title(loc_str("Rename this device", "Cambiar nombre del equipo"));
        rename_dialog_->set_buttons(loc_str("Save", "Guardar"), loc_str("Cancel", "Cancelar"));
        rename_hint_lbl_->set_text(loc_str(
            "Enter 1–63 characters using letters, numbers, and hyphens (-).",
            "Ingresá 1 a 63 caracteres usando letras, números y guiones (-)."));
        rename_input_->set_text(cur.hostname.c_str());
        rename_err_lbl_->set_visible(false);

        rename_dialog_->on_result = [this](ui::DialogResult res) {
            if (res != ui::DialogResult::Primary) return;
            ui::String err;
            ui::String next = rename_input_->text();
            if (!apply_hostname(next.c_str(), ctx_ ? ctx_->config : nullptr, SysInfoPaths(), &err)) {
                if (ctx_ && ctx_->show_toast) {
                    ctx_->show_toast(err.c_str(), true, nullptr);
                }
                return;
            }
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ui::String msg = ui::String::format("%s: %s",
                                                    loc_str("Hostname updated", "Equipo renombrado"),
                                                    next.c_str());
                ctx_->show_toast(msg.c_str(), false, nullptr);
            }
        };
        rename_dialog_->show(ctx_->host);
        if (rename_input_) {
            ctx_->host->set_focus(rename_input_, true);
        }
    }

    void open_power_confirm(PowerAction action) {
        if (!ctx_ || !ctx_->host) return;
        pending_power_ = action;
        if (!power_dialog_) {
            power_dialog_ = new ui::Dialog();
        }
        if (action == PowerAction::Reboot) {
            power_dialog_->set_title(loc_str("Restart BrisaOS?", "¿Reiniciar BrisaOS?"));
            power_dialog_->set_message(loc_str(
                "Sends SIGUSR2 to PID 1 init for a clean filesystem sync and reboot.",
                "Envía SIGUSR2 a init (PID 1) para sincronizar discos y reiniciar."));
            power_dialog_->set_buttons(loc_str("Restart", "Reiniciar"),
                                       loc_str("Cancel", "Cancelar"));
        } else {
            power_dialog_->set_title(loc_str("Shut down BrisaOS?", "¿Apagar BrisaOS?"));
            power_dialog_->set_message(loc_str(
                "Sends SIGTERM to PID 1 init for a clean unmount and power off.",
                "Envía SIGTERM a init (PID 1) para desmontar discos y apagar."));
            power_dialog_->set_buttons(loc_str("Shut down", "Apagar"),
                                       loc_str("Cancel", "Cancelar"));
        }
        power_dialog_->on_result = [this](ui::DialogResult res) {
            if (res != ui::DialogResult::Primary) return;
            ui::String err;
            if (!request_power_action(pending_power_, ctx_ ? ctx_->config : nullptr, true, &err)) {
                if (ctx_ && ctx_->show_toast) {
                    ctx_->show_toast(err.c_str(), true, nullptr);
                }
            }
        };
        power_dialog_->show(ctx_->host);
    }

    void populate_storage() {
        if (!storage_exp_) return;
        storage_exp_->body()->clear_children();
        StorageSummary st = collect_storage_info();

        if (st.mounts.empty()) {
            auto *empty_lbl = new ui::Label(
                loc_str("No mounted filesystems reported", "Sin sistemas de archivos montados"),
                ui::TextStyle::Caption);
            empty_lbl->set_secondary(true);
            storage_exp_->body()->add_child(empty_lbl);
            storage_exp_->set_summary_pill("0", PillTone::Neutral);
            return;
        }

        ui::String summary = ui::String::format("%zu", st.mounts.size());
        if (st.total_bytes > 0) {
            summary = ui::String::format("%s / %s", format_bytes_human(st.used_bytes).c_str(),
                                         format_bytes_human(st.total_bytes).c_str());
        }
        storage_exp_->set_summary_pill(
            summary.c_str(), st.removable_count > 0 ? PillTone::Accent : PillTone::Neutral);

        size_t shown = st.mounts.size() > 8 ? 8 : st.mounts.size();
        for (size_t i = 0; i < shown; i++) {
            const MountEntry &m = st.mounts[i];
            auto *box = new ui::Column();
            box->set_gap(4);
            box->set_cross_align(ui::Align::Stretch);

            auto *top = new ui::Row();
            top->set_main_align(ui::MainAlign::SpaceBetween);
            top->set_cross_align(ui::Align::Center);
            top->set_gap(8);

            ui::String name = m.label.empty() ? m.mountpoint : ui::String::format("%s (%s)", m.label.c_str(), m.mountpoint.c_str());
            auto *left = new ui::Column();
            left->set_flex(1.0f);
            left->set_gap(1);
            auto *t_lbl = new ui::Label(name.c_str(), ui::TextStyle::Body);
            ui::String meta = ui::String::format("%s · %s%s", m.device.c_str(), m.fs_type.c_str(),
                                                 m.read_only ? " (RO)" : "");
            if (!m.uuid.empty()) {
                meta.append(ui::String::format(" · UUID %s", m.uuid.c_str()).c_str());
            }
            auto *m_lbl = new ui::Label(meta.c_str(), ui::TextStyle::Caption);
            m_lbl->set_secondary(true);
            left->add_child(t_lbl);
            left->add_child(m_lbl);
            top->add_child(left);

            if (m.removable) {
                ui::String mp_copy = m.mountpoint;
                auto *ej = new ui::Button(loc_str("Eject", "Expulsar"), ui::ButtonVariant::Standard);
                ej->on_click = [this, ej, mp_copy]() {
                    ui::String err;
                    if (eject_removable_mount(mp_copy.c_str(), ctx_ ? ctx_->config : nullptr,
                                              StoragePaths(), true, &err)) {
                        ej->set_enabled(false);
                        ej->set_label(loc_str("Ejected", "Expulsado"));
                        if (ctx_ && ctx_->show_toast) {
                            ctx_->show_toast(loc_str("Safe to remove drive",
                                                     "Ya podés retirar la unidad"),
                                             false, nullptr);
                        }
                    } else if (ctx_ && ctx_->show_toast) {
                        ctx_->show_toast(err.c_str(), true, nullptr);
                    }
                };
                top->add_child(ej);
            } else {
                top->add_child(new StatusPill(m.fs_type.c_str(), PillTone::Neutral, true, false));
            }

            box->add_child(top);
            if (m.has_stats && m.total_bytes > 0) {
                float r = static_cast<float>(m.used_bytes) / static_cast<float>(m.total_bytes);
                ui::String cap = ui::String::format("%s / %s", format_bytes_human(m.used_bytes).c_str(),
                                                    format_bytes_human(m.total_bytes).c_str());
                box->add_child(new UsageBar("", r, cap.c_str()));
            }
            storage_exp_->body()->add_child(box);
        }
    }

    void populate_services() {
        if (!svc_exp_) return;
        svc_exp_->body()->clear_children();
        ServiceSummary ss = collect_services();

        if (ss.entries.empty()) {
            auto *empty = new ui::Label(
                loc_str("No /etc/services.d/*.conf units found on host",
                        "No se encontraron unidades en /etc/services.d"),
                ui::TextStyle::Caption);
            empty->set_secondary(true);
            svc_exp_->body()->add_child(empty);
            svc_exp_->set_summary_pill(loc_str("Host", "Host"), PillTone::Neutral);
            return;
        }

        ui::String sp = ui::String::format("%d / %zu %s", ss.running_count, ss.entries.size(),
                                           loc_str("active", "activos"));
        svc_exp_->set_summary_pill(sp.c_str(),
                                   ss.running_count > 0 ? PillTone::Success : PillTone::Neutral);

        for (size_t i = 0; i < ss.entries.size(); i++) {
            const ServiceEntry &e = ss.entries[i];
            auto *row = new ui::Row();
            row->set_main_align(ui::MainAlign::SpaceBetween);
            row->set_cross_align(ui::Align::Center);
            row->set_gap(8);

            auto *info_col = new ui::Column();
            info_col->set_flex(1.0f);
            info_col->set_gap(1);
            info_col->add_child(new ui::Label(e.name.c_str(), ui::TextStyle::Body));
            ui::String sub = ui::String::format("%s%s%s", e.exec.c_str(),
                                                e.after.empty() ? "" : " · after: ",
                                                e.after.c_str());
            auto *sub_lbl = new ui::Label(sub.c_str(), ui::TextStyle::Caption);
            sub_lbl->set_secondary(true);
            info_col->add_child(sub_lbl);
            row->add_child(info_col);

            if (e.running) {
                ui::String ptxt = ui::String::format("PID %d", e.pid);
                row->add_child(new StatusPill(ptxt.c_str(), PillTone::Success, true, false));
            } else if (e.oneshot) {
                row->add_child(new StatusPill(loc_str("Oneshot", "Único"), PillTone::Neutral, true,
                                              false));
            } else {
                row->add_child(new StatusPill(loc_str("Stopped", "Detenido"), PillTone::Warning,
                                              true, false));
            }
            svc_exp_->body()->add_child(row);
        }
    }

    void sync_log_viewer() {
        if (!log_text_lbl_ || !log_exp_) return;
        if (init_log_btn_) {
            init_log_btn_->set_variant(show_kern_log_ ? ui::ButtonVariant::Standard
                                                      : ui::ButtonVariant::Accent);
        }
        if (kern_log_btn_) {
            kern_log_btn_->set_variant(show_kern_log_ ? ui::ButtonVariant::Accent
                                                      : ui::ButtonVariant::Standard);
        }
        const char *path = show_kern_log_ ? "/var/log/kern.log" : "/var/log/init.log";
        ui::String tail = read_log_tail(path, 16, 4096);
        if (tail.empty()) {
            ui::String empty = ui::String::format(
                "%s %s", path,
                loc_str("is not available in host preview (populates on BrisaOS boot).",
                        "no está disponible en vista host (se llena al iniciar BrisaOS)."));
            log_text_lbl_->set_text(empty.c_str());
            log_exp_->set_summary_pill(show_kern_log_ ? "kern.log" : "init.log", PillTone::Neutral);
        } else {
            log_text_lbl_->set_text(tail.c_str());
            log_exp_->set_summary_pill(show_kern_log_ ? "kern.log" : "init.log", PillTone::Success);
        }
    }

    PageContext *ctx_ = nullptr;
    SectionHeader *sec_about_ = nullptr;
    SettingCard *about_card_ = nullptr;
    ui::Button *rename_btn_ = nullptr;
    ui::Button *copy_btn_ = nullptr;

    SectionHeader *sec_mem_ = nullptr;
    ExpanderCard *mem_exp_ = nullptr;
    UsageBar *ram_bar_ = nullptr;
    UsageBar *swap_bar_ = nullptr;
    ui::Label *boot_lbl_ = nullptr;
    ui::Label *cmdline_lbl_ = nullptr;

    SectionHeader *sec_storage_ = nullptr;
    ExpanderCard *storage_exp_ = nullptr;

    SectionHeader *sec_power_ = nullptr;
    SettingCard *battery_card_ = nullptr;
    StatusPill *battery_pill_ = nullptr;
    SettingCard *power_card_ = nullptr;
    ui::Button *reboot_btn_ = nullptr;
    ui::Button *poweroff_btn_ = nullptr;

    SectionHeader *sec_services_ = nullptr;
    ExpanderCard *svc_exp_ = nullptr;
    ExpanderCard *log_exp_ = nullptr;
    ui::Button *init_log_btn_ = nullptr;
    ui::Button *kern_log_btn_ = nullptr;
    ui::Label *log_text_lbl_ = nullptr;
    bool show_kern_log_ = false;

    SectionHeader *sec_cfg_ = nullptr;
    ExpanderCard *cfg_exp_ = nullptr;
    ui::Label *cfg_path_lbl_ = nullptr;
    ui::Label *rt_path_lbl_ = nullptr;

    ui::Dialog *rename_dialog_ = nullptr;
    ui::Label *rename_hint_lbl_ = nullptr;
    ui::TextBox *rename_input_ = nullptr;
    ui::Label *rename_err_lbl_ = nullptr;

    ui::Dialog *power_dialog_ = nullptr;
    PowerAction pending_power_ = PowerAction::Reboot;
};

/* ---------------- 2. LockScreenPage ---------------- */

class LockScreenPage : public SettingsPage {
  public:
    ~LockScreenPage() override {
        if (lock_dialog_ && lock_dialog_->is_open()) {
            lock_dialog_->close(ui::DialogResult::Cancel);
        }
        delete lock_dialog_;
    }

    PageMeta meta() const override {
        PageMeta m;
        m.id = "lock";
        m.icon = "lock";
        m.title_en = "Lock Screen";
        m.title_es = "Pantalla de bloqueo";
        m.subtitle_en = "Sign-in profile and lock screen password";
        m.subtitle_es = "Perfil de acceso y contraseña de bloqueo";
        m.order = 90;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        sec_profile_ = new SectionHeader("");
        col->add_child(sec_profile_);

        profile_card_ = new SettingCard("user", "", "");
        auto *trailing = new ui::Row();
        trailing->set_gap(8);
        trailing->set_cross_align(ui::Align::Center);
        pw_status_pill_ = new StatusPill("", PillTone::Neutral, true, false);
        edit_btn_ = new ui::Button("", ui::ButtonVariant::Accent);
        edit_btn_->set_icon_name("lock");
        edit_btn_->on_click = [this]() { open_profile_dialog(); };
        trailing->add_child(pw_status_pill_);
        trailing->add_child(edit_btn_);
        profile_card_->set_trailing(trailing);
        col->add_child(profile_card_);

        sec_details_ = new SectionHeader("");
        col->add_child(sec_details_);

        auth_exp_ = new ExpanderCard("lock", "", "");
        auth_exp_->set_expanded(true);
        auth_path_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        auth_path_lbl_->set_secondary(true);
        auth_note_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        auth_note_lbl_->set_secondary(true);
        auth_exp_->body()->add_child(auth_path_lbl_);
        auth_exp_->body()->add_child(auth_note_lbl_);
        col->add_child(auth_exp_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_leave() override {
        if (cur_pw_input_) cur_pw_input_->set_text("");
        if (new_pw_input_) new_pw_input_->set_text("");
        if (conf_pw_input_) conf_pw_input_->set_text("");
        if (lock_dialog_ && lock_dialog_->is_open()) {
            lock_dialog_->close(ui::DialogResult::Cancel);
        }
    }

    void on_refresh() override {
        if (!profile_card_) return;
        AuthProfile p = load_auth_profile(ctx_ ? ctx_->config : nullptr);
        ui::String title = ui::String::format("%s (@%s)", p.display_name.c_str(), p.username.c_str());
        ui::String sub = p.password_required
                             ? loc_str("Password protected (SHA-256 salted hash)",
                                       "Protegido con contraseña (hash SHA-256 con sal)")
                             : loc_str("Unlocked on click — set a password to require sign-in",
                                       "Desbloqueo directo — definí una contraseña para proteger");
        profile_card_->set_title(title.c_str());
        profile_card_->set_subtitle(sub.c_str());

        if (pw_status_pill_) {
            pw_status_pill_->set_text(p.password_required ? loc_str("Protected", "Protegido")
                                                          : loc_str("No password", "Sin clave"));
            pw_status_pill_->set_tone(p.password_required ? PillTone::Success : PillTone::Neutral);
        }
        if (auth_exp_) {
            bool sb = ctx_ && ctx_->config && ctx_->config->is_sandboxed();
            auth_exp_->set_summary_pill(
                sb ? loc_str("Sandbox", "Sandbox") : loc_str("Active", "Activo"),
                sb ? PillTone::Warning : PillTone::Success);
        }
        if (auth_path_lbl_) {
            ui::String sp = ui::String::format("%s: %s", loc_str("Auth file", "Archivo auth"),
                                               p.source_path.c_str());
            auth_path_lbl_->set_text(sp.c_str());
        }
        if (auth_note_lbl_) {
            auth_note_lbl_->set_text(loc_str(
                "Used directly by BrisaOS desktop-shell (Win+L). Multi-user accounts arrive in Phase 12.1.",
                "Usado directamente por desktop-shell (Win+L). Las cuentas multiusuario llegan en la Fase 12.1."));
        }
    }

    void register_search(SearchIndex &index) const override {
        SearchItem it;
        it.setting_id = "lock.profile";
        it.page_id = "lock";
        it.icon = "lock";
        it.title_en = "Lock Screen Password & Profile";
        it.title_es = "Contraseña y perfil de bloqueo";
        it.desc_en = "Change display name, set or remove /etc/brisa-auth.conf password";
        it.desc_es = "Cambiar nombre visible, definir o quitar contraseña de bloqueo";
        it.category_en = "Lock Screen";
        it.category_es = "Pantalla de bloqueo";
        it.keywords = "lock screen password user account auth brisa-auth win+l bloqueo contrasena perfil";
        it.value_provider = [this]() {
            const ConfigStore *cfg = (ctx_ && ctx_->config) ? ctx_->config : search_config();
            return load_auth_profile(cfg).password_required ? loc_str("Protected", "Protegido")
                                                            : loc_str("No password", "Sin clave");
        };
        index.add(ui::move(it));
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (setting_id && strcmp(setting_id, "lock.profile") == 0) return profile_card_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (setting_id && strcmp(setting_id, "lock.profile") == 0 && profile_card_) {
            profile_card_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_profile_) return;
        sec_profile_->set_title(loc_str("Sign-in & Lock Profile", "Perfil de acceso y bloqueo"));
        if (edit_btn_) edit_btn_->set_label(loc_str("Configure", "Configurar"));
        sec_details_->set_title(loc_str("Authentication Backend", "Almacenamiento de acceso"));
        auth_exp_->set_title(loc_str("BrisaOS Lock Storage (/etc/brisa-auth.conf)",
                                     "Almacenamiento de bloqueo (/etc/brisa-auth.conf)"));
        auth_exp_->set_subtitle(
            loc_str("Read by desktop-shell lock screen on Win+L",
                    "Leído por la pantalla de bloqueo al pulsar Win+L"));
        on_refresh();
    }

  private:
    void open_profile_dialog() {
        if (!ctx_ || !ctx_->host) return;
        AuthProfile cur = load_auth_profile(ctx_->config);
        if (!lock_dialog_) {
            lock_dialog_ = new ui::Dialog();
            auto *body = new ui::Column();
            body->set_gap(8);
            body->set_cross_align(ui::Align::Stretch);

            disp_input_ = new ui::TextBox("Display Name");
            cur_pw_input_ = new ui::TextBox("Current password");
            cur_pw_input_->set_password(true);
            new_pw_input_ = new ui::TextBox("New password (leave empty to keep)");
            new_pw_input_->set_password(true);
            conf_pw_input_ = new ui::TextBox("Confirm new password");
            conf_pw_input_->set_password(true);
            clear_pw_cb_ = new ui::CheckBox("Remove password", ui::CheckState::Unchecked);

            body->add_child(disp_input_);
            body->add_child(cur_pw_input_);
            body->add_child(new_pw_input_);
            body->add_child(conf_pw_input_);
            body->add_child(clear_pw_cb_);
            lock_dialog_->set_content(body);
        }

        lock_dialog_->set_title(loc_str("Lock Profile & Password", "Perfil y contraseña de bloqueo"));
        lock_dialog_->set_buttons(loc_str("Save", "Guardar"), loc_str("Cancel", "Cancelar"));
        disp_input_->set_text(cur.display_name.c_str());
        disp_input_->set_placeholder(loc_str("Display name", "Nombre visible"));
        cur_pw_input_->set_text("");
        cur_pw_input_->set_placeholder(loc_str("Current password", "Contraseña actual"));
        cur_pw_input_->set_visible(cur.password_required);
        new_pw_input_->set_text("");
        new_pw_input_->set_placeholder(
            loc_str("New password (blank keeps current)", "Nueva contraseña (vacío la mantiene)"));
        conf_pw_input_->set_text("");
        conf_pw_input_->set_placeholder(loc_str("Confirm new password", "Confirmar nueva contraseña"));
        clear_pw_cb_->set_checked(false);
        clear_pw_cb_->set_label(loc_str("Remove lock screen password",
                                        "Quitar contraseña de bloqueo"));
        clear_pw_cb_->set_visible(cur.password_required);

        lock_dialog_->on_result = [this](ui::DialogResult res) {
            auto clear_inputs = [this]() {
                if (cur_pw_input_) cur_pw_input_->set_text("");
                if (new_pw_input_) new_pw_input_->set_text("");
                if (conf_pw_input_) conf_pw_input_->set_text("");
            };
            if (res != ui::DialogResult::Primary) {
                clear_inputs();
                return;
            }
            AuthProfile check = load_auth_profile(ctx_ ? ctx_->config : nullptr);
            if (check.password_required &&
                !verify_lock_password(check, cur_pw_input_->text().c_str())) {
                clear_inputs();
                if (ctx_ && ctx_->show_toast) {
                    ctx_->show_toast(loc_str("Current password is incorrect",
                                             "La contraseña actual es incorrecta"),
                                     true, nullptr);
                }
                return;
            }
            bool remove_pw = clear_pw_cb_->checked();
            ui::String np = new_pw_input_->text();
            ui::String cp = conf_pw_input_->text();
            clear_inputs();
            if (!remove_pw && np != cp) {
                if (ctx_ && ctx_->show_toast) {
                    ctx_->show_toast(loc_str("New passwords do not match",
                                             "Las nuevas contraseñas no coinciden"),
                                     true, nullptr);
                }
                return;
            }
            ui::String err;
            if (!save_lock_profile(disp_input_->text().c_str(),
                                   (!remove_pw && !np.empty()) ? np.c_str() : nullptr,
                                   remove_pw, ctx_ ? ctx_->config : nullptr,
                                   "/etc/brisa-auth.conf", &err)) {
                if (ctx_ && ctx_->show_toast) {
                    ctx_->show_toast(err.c_str(), true, nullptr);
                }
                return;
            }
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(loc_str("Lock profile updated", "Perfil de bloqueo actualizado"),
                                 false, nullptr);
            }
        };
        lock_dialog_->show(ctx_->host);
        ctx_->host->set_focus(disp_input_, true);
    }

    PageContext *ctx_ = nullptr;
    SectionHeader *sec_profile_ = nullptr;
    SettingCard *profile_card_ = nullptr;
    StatusPill *pw_status_pill_ = nullptr;
    ui::Button *edit_btn_ = nullptr;
    SectionHeader *sec_details_ = nullptr;
    ExpanderCard *auth_exp_ = nullptr;
    ui::Label *auth_path_lbl_ = nullptr;
    ui::Label *auth_note_lbl_ = nullptr;

    ui::Dialog *lock_dialog_ = nullptr;
    ui::TextBox *disp_input_ = nullptr;
    ui::TextBox *cur_pw_input_ = nullptr;
    ui::TextBox *new_pw_input_ = nullptr;
    ui::TextBox *conf_pw_input_ = nullptr;
    ui::CheckBox *clear_pw_cb_ = nullptr;
};

} // namespace

void register_stage2_pages(PageRegistry &registry) {
    registry.register_page(new SystemPage());
    registry.register_page(new LockScreenPage());
}

} // namespace settings
