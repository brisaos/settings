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
            s.arch.c_str(), s.cpu_model.c_str(), s.cpu_cores, tr("settings.core.cores"),
            tr("settings.sys.uptime"), up.c_str());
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
                                               tr("settings.sys.firmware"),
                                               s.uefi_boot ? "UEFI" : "Legacy BIOS",
                                               s.is_brisa_runtime
                                                   ? tr("settings.sys.brisaos_kernel")
                                                   : tr("settings.sys.host_preview"));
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
                                               tr("settings.sys.battery"), s.battery_pct);
            ui::String bsub = ui::String::format(
                "%s: %s · AC: %s", tr("settings.sys.status"),
                s.battery_status.empty() ? "Unknown" : s.battery_status.c_str(),
                s.ac_online ? tr("settings.sys.connected")
                            : tr("settings.sys.on_battery"));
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
                sb ? tr("settings.sys.sandbox") : tr("settings.sys.live_os"),
                sb ? PillTone::Warning : PillTone::Success);
            ui::String cp = ui::String::format("%s: %s", tr("settings.sys.config_file"),
                                               ctx_->config->config_path().c_str());
            ui::String rp = ui::String::format("%s: %s", tr("settings.sys.runtime_dir"),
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
            it.title_en = "System Services (/etc/services.d)";
            it.title_es = "Servicios del sistema (/etc/services.d)";
            it.desc_en = "Inspect /etc/services.d daemons, dependencies, and live PIDs";
            it.desc_es = "Inspeccionar servicios de init, dependencias y PIDs activos";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "services daemons pid init servicios demonios";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "system.logs";
            it.page_id = "system";
            it.icon = "info";
            it.title_en = "Boot & Kernel Logs";
            it.title_es = "Registros de inicio y kernel";
            it.desc_en = "View persistent /var/log/init.log and /var/log/kern.log";
            it.desc_es = "Ver registros persistentes /var/log/init.log y /var/log/kern.log";
            it.category_en = "System";
            it.category_es = "Sistema";
            it.keywords = "boot kernel log init.log kern.log dmesg syslog registros inicio";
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
        if (strcmp(setting_id, "system.logs") == 0) return log_exp_;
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
        } else if (strcmp(setting_id, "system.logs") == 0 && log_exp_) {
            log_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "system.config") == 0 && cfg_exp_) {
            cfg_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_about_) return;
        sec_about_->set_title(tr("settings.sys.about_this_device"));
        if (rename_btn_) rename_btn_->set_label(tr("settings.sys.rename"));
        if (copy_btn_) copy_btn_->set_label(tr("settings.core.copy_specs"));
        sec_mem_->set_title(tr("settings.sys.memory_zram_boot"));
        mem_exp_->set_title(tr("settings.sys.memory_compressed_swap"));
        mem_exp_->set_subtitle(tr("settings.sys.live_telemetry_from_proc_meminfo_zra"));
        sec_storage_->set_title(tr("settings.core.storage_drives"));
        storage_exp_->set_title(tr("settings.sys.mounted_filesystems"));
        storage_exp_->set_subtitle(
            tr("settings.sys.disk_capacity_bars_and_safe_usb_ejec"));
        sec_power_->set_title(tr("settings.sys.power_battery"));
        power_card_->set_title(tr("settings.sys.power_actions"));
        power_card_->set_subtitle(
            tr("settings.sys.request_clean_init_shutdown_or_syste"));
        if (reboot_btn_) reboot_btn_->set_label(tr("settings.sys.restart"));
        if (poweroff_btn_) poweroff_btn_->set_label(tr("settings.sys.shut_down"));
        sec_services_->set_title(tr("settings.sys.services_system_logs"));
        svc_exp_->set_title(tr("settings.sys.supervised_services_etc_services_d"));
        svc_exp_->set_subtitle(
            tr("settings.sys.unit_dependencies_restart_policy_and"));
        log_exp_->set_title(tr("settings.sys.persistent_boot_kernel_logs"));
        log_exp_->set_subtitle(tr("settings.sys.tail_of_var_log_init_log_and_var_log"));
        sec_cfg_->set_title(tr("settings.sys.configuration_storage"));
        cfg_exp_->set_title(tr("settings.sys.settings_persistence"));
        cfg_exp_->set_subtitle(tr("settings.sys.atomic_ini_configuration_and_runtime"));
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
                tr("settings.sys.copied_device_specifications"), false, nullptr);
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

        rename_dialog_->set_title(tr("settings.sys.rename_this_device"));
        rename_dialog_->set_buttons(tr("settings.sys.save"), tr("settings.core.cancel"));
        rename_hint_lbl_->set_text(tr("settings.sys.enter_1_63_characters_using_letters"));
        rename_input_->set_text(cur.hostname.c_str());
        rename_err_lbl_->set_visible(false);

        rename_dialog_->on_result = [this](ui::DialogResult res) {
            if (res != ui::DialogResult::Primary) return;
            ui::String err;
            ui::String next = rename_input_->text();
            if (!apply_hostname(next.c_str(), ctx_ ? ctx_->config : nullptr, SysInfoPaths(), &err)) {
                rename_err_lbl_->set_text(err.c_str());
                rename_err_lbl_->set_color(ui::active_theme().danger);
                rename_err_lbl_->set_visible(true);
                if (ctx_ && ctx_->host) {
                    rename_dialog_->show(ctx_->host);
                    ctx_->host->set_focus(rename_input_, true);
                }
                return;
            }
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ui::String msg = ui::String::format("%s: %s",
                                                    tr("settings.sys.hostname_updated"),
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
            power_dialog_->set_title(tr("settings.sys.restart_brisaos"));
            power_dialog_->set_message(tr("settings.sys.sends_sigusr2_to_pid_1_init_for_a_cl"));
            power_dialog_->set_buttons(tr("settings.sys.restart"),
                                       tr("settings.core.cancel"));
        } else {
            power_dialog_->set_title(tr("settings.sys.shut_down_brisaos"));
            power_dialog_->set_message(tr("settings.sys.sends_sigterm_to_pid_1_init_for_a_cl"));
            power_dialog_->set_buttons(tr("settings.sys.shut_down"),
                                       tr("settings.core.cancel"));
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
                tr("settings.sys.no_mounted_filesystems_reported"),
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
                auto *ej = new ui::Button(tr("settings.sys.eject"), ui::ButtonVariant::Standard);
                ej->on_click = [this, ej, mp_copy]() {
                    ui::String err;
                    if (eject_removable_mount(mp_copy.c_str(), ctx_ ? ctx_->config : nullptr,
                                              StoragePaths(), true, &err)) {
                        ej->set_enabled(false);
                        ej->set_label(tr("settings.sys.ejected"));
                        if (ctx_ && ctx_->show_toast) {
                            ctx_->show_toast(tr("settings.sys.safe_to_remove_drive"),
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
        if (st.mounts.size() > shown) {
            ui::String trunc = ui::String::format(
                tr("settings.sys.showing_zu_of_zu_mounted_filesystems"),
                shown, st.mounts.size());
            auto *tlbl = new ui::Label(trunc.c_str(), ui::TextStyle::Caption);
            tlbl->set_secondary(true);
            storage_exp_->body()->add_child(tlbl);
        }
    }

    void populate_services() {
        if (!svc_exp_) return;
        svc_exp_->body()->clear_children();
        ServiceSummary ss = collect_services();

        if (ss.entries.empty()) {
            auto *empty = new ui::Label(
                tr("settings.sys.no_etc_services_d_conf_units_found_o"),
                ui::TextStyle::Caption);
            empty->set_secondary(true);
            svc_exp_->body()->add_child(empty);
            svc_exp_->set_summary_pill(tr("settings.sys.host"), PillTone::Neutral);
            return;
        }

        ui::String sp = ui::String::format("%d / %zu %s", ss.running_count, ss.entries.size(),
                                           tr("settings.sys.active"));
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
                row->add_child(new StatusPill(tr("settings.sys.oneshot"), PillTone::Neutral, true,
                                              false));
            } else {
                row->add_child(new StatusPill(tr("settings.sys.stopped"), PillTone::Warning,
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
                tr("settings.sys.is_not_available_in_host_preview_pop"));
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
                             ? tr("settings.sys.password_protected_sha_256_salted_ha")
                             : tr("settings.sys.unlocked_on_click_set_a_password_to");
        profile_card_->set_title(title.c_str());
        profile_card_->set_subtitle(sub.c_str());

        if (pw_status_pill_) {
            pw_status_pill_->set_text(p.password_required ? tr("settings.core.protected")
                                                          : tr("settings.core.no_password"));
            pw_status_pill_->set_tone(p.password_required ? PillTone::Success : PillTone::Neutral);
        }
        if (auth_exp_) {
            bool sb = ctx_ && ctx_->config && ctx_->config->is_sandboxed();
            auth_exp_->set_summary_pill(
                sb ? tr("settings.sys.sandbox") : tr("settings.sys.active_2"),
                sb ? PillTone::Warning : PillTone::Success);
        }
        if (auth_path_lbl_) {
            ui::String sp = ui::String::format("%s: %s", tr("settings.sys.auth_file"),
                                               p.source_path.c_str());
            auth_path_lbl_->set_text(sp.c_str());
        }
        if (auth_note_lbl_) {
            auth_note_lbl_->set_text(tr("settings.sys.used_directly_by_brisaos_desktop_she"));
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
            return load_auth_profile(cfg).password_required ? tr("settings.core.protected")
                                                            : tr("settings.core.no_password");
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
        sec_profile_->set_title(tr("settings.sys.sign_in_lock_profile"));
        if (edit_btn_) edit_btn_->set_label(tr("settings.sys.configure"));
        sec_details_->set_title(tr("settings.sys.authentication_backend"));
        auth_exp_->set_title(tr("settings.sys.brisaos_lock_storage_etc_brisa_auth"));
        auth_exp_->set_subtitle(
            tr("settings.sys.read_by_desktop_shell_lock_screen_on"));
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
            lock_err_lbl_ = new ui::Label("", ui::TextStyle::Caption);
            lock_err_lbl_->set_color(ui::active_theme().danger);
            lock_err_lbl_->set_visible(false);

            body->add_child(disp_input_);
            body->add_child(cur_pw_input_);
            body->add_child(new_pw_input_);
            body->add_child(conf_pw_input_);
            body->add_child(clear_pw_cb_);
            body->add_child(lock_err_lbl_);
            lock_dialog_->set_content(body);
        }

        lock_dialog_->set_title(tr("settings.sys.lock_profile_password"));
        lock_dialog_->set_buttons(tr("settings.sys.save"), tr("settings.core.cancel"));
        disp_input_->set_text(cur.display_name.c_str());
        disp_input_->set_placeholder(tr("settings.sys.display_name"));
        cur_pw_input_->set_text("");
        cur_pw_input_->set_placeholder(tr("settings.sys.current_password"));
        cur_pw_input_->set_visible(cur.password_required);
        new_pw_input_->set_text("");
        new_pw_input_->set_placeholder(
            tr("settings.sys.new_password_blank_keeps_current"));
        conf_pw_input_->set_text("");
        conf_pw_input_->set_placeholder(tr("settings.sys.confirm_new_password"));
        clear_pw_cb_->set_checked(false);
        clear_pw_cb_->set_label(tr("settings.sys.remove_lock_screen_password"));
        clear_pw_cb_->set_visible(cur.password_required);
        lock_err_lbl_->set_visible(false);

        lock_dialog_->on_result = [this](ui::DialogResult res) {
            auto clear_inputs = [this]() {
                if (cur_pw_input_) cur_pw_input_->set_text("");
                if (new_pw_input_) new_pw_input_->set_text("");
                if (conf_pw_input_) conf_pw_input_->set_text("");
            };
            auto show_inline_err = [this](const char *msg, ui::Widget *focus_w) {
                if (lock_err_lbl_) {
                    lock_err_lbl_->set_text(msg);
                    lock_err_lbl_->set_color(ui::active_theme().danger);
                    lock_err_lbl_->set_visible(true);
                }
                if (ctx_ && ctx_->host) {
                    lock_dialog_->show(ctx_->host);
                    if (focus_w) ctx_->host->set_focus(focus_w, true);
                }
            };
            if (res != ui::DialogResult::Primary) {
                clear_inputs();
                return;
            }
            AuthProfile check = load_auth_profile(ctx_ ? ctx_->config : nullptr);
            if (check.password_required &&
                !verify_lock_password(check, cur_pw_input_->text().c_str())) {
                show_inline_err(tr("settings.sys.current_password_is_incorrect"),
                                cur_pw_input_);
                return;
            }
            bool remove_pw = clear_pw_cb_->checked();
            ui::String np = new_pw_input_->text();
            ui::String cp = conf_pw_input_->text();
            if (!remove_pw && np != cp) {
                show_inline_err(tr("settings.sys.new_passwords_do_not_match"),
                                conf_pw_input_);
                return;
            }
            ui::String err;
            if (!save_lock_profile(disp_input_->text().c_str(),
                                   (!remove_pw && !np.empty()) ? np.c_str() : nullptr,
                                   remove_pw, ctx_ ? ctx_->config : nullptr,
                                   "/etc/brisa-auth.conf", &err)) {
                show_inline_err(err.c_str(), disp_input_);
                return;
            }
            clear_inputs();
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(tr("settings.sys.lock_profile_updated"),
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
    ui::Label *lock_err_lbl_ = nullptr;
};

} // namespace

void register_stage2_pages(PageRegistry &registry) {
    registry.register_page(new SystemPage());
    registry.register_page(new LockScreenPage());
}

} // namespace settings
