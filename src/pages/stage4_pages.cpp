#include "pages/stage4_pages.hpp"

#include "backend/apps_notify.hpp"
#include "backend/input.hpp"
#include "backend/network.hpp"
#include "backend/storage.hpp"
#include "backend/sys_info.hpp"
#include "i18n_local.hpp"
#include "layout.hpp"
#include "ui_kit/setting_cards.hpp"
#include "widgets.hpp"

#include <stdio.h>
#include <string.h>

namespace settings {

namespace {

/* ---------------- 1. NetworkPage ---------------- */

class NetworkPage : public SettingsPage {
  public:
    ~NetworkPage() override {
        cancel_network_diagnostic(&diag_task_);
        if (hosts_dialog_ && hosts_dialog_->is_open()) {
            hosts_dialog_->close(ui::DialogResult::Cancel);
        }
        delete hosts_dialog_;
    }

    PageMeta meta() const override {
        PageMeta m;
        m.id = "network";
        m.icon = "network";
        m.title_en = "Network & Firewall";
        m.title_es = "Red y firewall";
        m.subtitle_en = "Interfaces, DHCP leases, DNS, hosts, and nftables";
        m.subtitle_es = "Interfaces, DHCP, DNS, hosts y firewall nftables";
        m.order = 30;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        sec_ifaces_ = new SectionHeader("");
        col->add_child(sec_ifaces_);

        ifaces_exp_ = new ExpanderCard("network", "", "");
        ifaces_exp_->set_expanded(true);
        col->add_child(ifaces_exp_);

        sec_dns_ = new SectionHeader("");
        col->add_child(sec_dns_);

        dns_card_ = new SettingCard("globe", "", "");
        add_host_btn_ = new ui::Button("", ui::ButtonVariant::Standard);
        add_host_btn_->on_click = [this]() { open_hosts_dialog(); };
        dns_card_->set_trailing(add_host_btn_);
        col->add_child(dns_card_);

        sec_fw_ = new SectionHeader("");
        col->add_child(sec_fw_);

        fw_exp_ = new ExpanderCard("lock", "", "");
        auto *fw_btns = new ui::Row();
        fw_btns->set_gap(6);
        fw_apply_btn_ = new ui::Button("", ui::ButtonVariant::Accent);
        fw_apply_btn_->on_click = [this]() { trigger_fw("apply"); };
        fw_flush_btn_ = new ui::Button("", ui::ButtonVariant::Standard);
        fw_flush_btn_->on_click = [this]() { trigger_fw("flush"); };
        fw_btns->add_child(fw_apply_btn_);
        fw_btns->add_child(fw_flush_btn_);
        fw_status_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        fw_status_lbl_->set_secondary(true);
        fw_exp_->body()->add_child(fw_btns);
        fw_exp_->body()->add_child(fw_status_lbl_);
        col->add_child(fw_exp_);

        sec_diag_ = new SectionHeader("");
        col->add_child(sec_diag_);

        diag_card_ = new SettingCard("search", "", "");
        auto *diag_row = new ui::Row();
        diag_row->set_gap(6);
        diag_row->set_cross_align(ui::Align::Center);
        diag_input_ = new ui::TextBox("1.1.1.1");
        diag_input_->set_fixed_width(140);
        ping_btn_ = new ui::Button("Ping", ui::ButtonVariant::Standard);
        ping_btn_->on_click = [this]() { run_diag(DiagnosticKind::Ping); };
        dns_btn_ = new ui::Button("DNS", ui::ButtonVariant::Accent);
        dns_btn_->on_click = [this]() { run_diag(DiagnosticKind::Dns); };
        diag_row->add_child(diag_input_);
        diag_row->add_child(ping_btn_);
        diag_row->add_child(dns_btn_);
        diag_card_->set_trailing(diag_row);
        col->add_child(diag_card_);

        diag_out_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        diag_out_lbl_->set_secondary(true);
        diag_out_lbl_->set_visible(false);
        col->add_child(diag_out_lbl_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_leave() override {
        cancel_network_diagnostic(&diag_task_);
        if (hosts_dialog_ && hosts_dialog_->is_open()) {
            hosts_dialog_->close(ui::DialogResult::Cancel);
        }
    }

    void on_refresh() override {
        if (!ifaces_exp_) return;
        NetworkSnapshot s = collect_network_info(ctx_ ? ctx_->config : nullptr, NetworkPaths(), false);

        ifaces_exp_->body()->clear_children();
        ifaces_exp_->set_summary_pill(
            s.online ? loc_str("Online", "Conectado") : loc_str("Offline", "Sin red"),
            s.online ? PillTone::Success : PillTone::Neutral);

        for (size_t i = 0; i < s.ifaces.size(); i++) {
            const NetIfaceInfo &n = s.ifaces[i];
            auto *row = new ui::Row();
            row->set_main_align(ui::MainAlign::SpaceBetween);
            row->set_cross_align(ui::Align::Center);
            row->set_gap(8);

            auto *info = new ui::Column();
            info->set_flex(1.0f);
            info->set_gap(1);
            ui::String head = ui::String::format("%s · %s", n.name.c_str(),
                                                 n.ip_cidr.empty() ? "-" : n.ip_cidr.c_str());
            info->add_child(new ui::Label(head.c_str(), ui::TextStyle::Body));
            ui::String sub = ui::String::format(
                "%s · MTU %u · MAC %s%s%s", n.state.c_str(), n.mtu,
                n.mac.empty() ? "-" : n.mac.c_str(),
                n.gateway.empty() ? "" : " · gw ", n.gateway.c_str());
            auto *sub_lbl = new ui::Label(sub.c_str(), ui::TextStyle::Caption);
            sub_lbl->set_secondary(true);
            info->add_child(sub_lbl);
            row->add_child(info);

            if (!n.is_loopback) {
                ui::String if_copy = n.name;
                auto *ren = new ui::Button(loc_str("Renew", "Renovar"), ui::ButtonVariant::Standard);
                ren->on_click = [this, if_copy]() {
                    ui::String msg;
                    bool ok = send_net_control("RENEW", if_copy.c_str(),
                                               ctx_ ? ctx_->config : nullptr, NetworkPaths(),
                                               true, &msg);
                    if (ctx_ && ctx_->show_toast) {
                        ctx_->show_toast(msg.empty() ? loc_str("DHCP renew sent", "DHCP renovado")
                                                     : msg.c_str(),
                                         !ok, nullptr);
                    }
                };
                row->add_child(ren);
            }
            ifaces_exp_->body()->add_child(row);
        }

        if (dns_card_) {
            ui::String ns_str;
            for (size_t i = 0; i < s.nameservers.size(); i++) {
                if (i > 0) ns_str.append(", ");
                ns_str.append(s.nameservers[i]);
            }
            ui::String sub = ui::String::format(
                "DNS: %s · %zu %s", ns_str.empty() ? "-" : ns_str.c_str(),
                s.hosts.size(), loc_str("hosts entries", "entradas en hosts"));
            dns_card_->set_subtitle(sub.c_str());
        }

        if (fw_exp_ && fw_status_lbl_) {
            ui::String fw_out;
            bool ok = run_firewall_action("status", ctx_ ? ctx_->config : nullptr, NetworkPaths(),
                                          true, &fw_out);
            bool active = ok && strstr(fw_out.c_str(), "empty") == nullptr;
            fw_exp_->set_summary_pill(
                active ? loc_str("nftables", "nftables")
                       : (ok ? loc_str("Empty", "Vacío") : loc_str("Host", "Host")),
                active ? PillTone::Success : (ok ? PillTone::Warning : PillTone::Neutral));
            fw_status_lbl_->set_text(fw_out.c_str());
        }
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "net.interfaces";
            it.page_id = "network";
            it.icon = "network";
            it.title_en = "Network Interfaces & DHCP";
            it.title_es = "Interfaces de red y DHCP";
            it.desc_en = "View IPv4/MAC state, /run/net/ctl status, and renew DHCP leases";
            it.desc_es = "Ver estado IPv4/MAC, /run/net/ctl y renovar concesiones DHCP";
            it.category_en = "Network";
            it.category_es = "Red";
            it.keywords = "network ethernet ip dhcp netd netctl lease mac red";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "net.dns";
            it.page_id = "network";
            it.icon = "globe";
            it.title_en = "DNS & /etc/hosts";
            it.title_es = "DNS y /etc/hosts";
            it.desc_en = "Inspect nameservers and add static hostname mappings";
            it.desc_es = "Ver servidores DNS y agregar entradas estáticas en hosts";
            it.category_en = "Network";
            it.category_es = "Red";
            it.keywords = "dns resolv.conf hosts ip domain nombre servidor";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "net.firewall";
            it.page_id = "network";
            it.icon = "lock";
            it.title_en = "Firewall Policy (nftables)";
            it.title_es = "Política de firewall (nftables)";
            it.desc_en = "Apply or flush BrisaOS default fwctl packet filter rules";
            it.desc_es = "Aplicar o limpiar reglas por defecto de fwctl";
            it.category_en = "Network";
            it.category_es = "Red";
            it.keywords = "firewall fwctl nftables security drop rules filtro red";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "net.diagnostics";
            it.page_id = "network";
            it.icon = "search";
            it.title_en = "Ping & DNS Diagnostics";
            it.title_es = "Diagnóstico Ping y DNS";
            it.desc_en = "Run 1-click ICMP ping or hostname resolution checks";
            it.desc_es = "Probar conectividad ICMP ping o resolución DNS en un clic";
            it.category_en = "Network";
            it.category_es = "Red";
            it.keywords = "ping dns nslookup diagnostic connectivity diagnostico";
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "net.interfaces") == 0) return ifaces_exp_;
        if (strcmp(setting_id, "net.dns") == 0) return dns_card_;
        if (strcmp(setting_id, "net.firewall") == 0) return fw_exp_;
        if (strcmp(setting_id, "net.diagnostics") == 0) return diag_card_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "net.interfaces") == 0 && ifaces_exp_) {
            ifaces_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "net.dns") == 0 && dns_card_) {
            dns_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "net.firewall") == 0 && fw_exp_) {
            fw_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "net.diagnostics") == 0 && diag_card_) {
            diag_card_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_ifaces_) return;
        sec_ifaces_->set_title(loc_str("Network Interfaces", "Interfaces de red"));
        ifaces_exp_->set_title(loc_str("Adapters & DHCP Leases", "Adaptadores y DHCP"));
        ifaces_exp_->set_subtitle(
            loc_str("Live readout from /run/net and DHCP leases",
                    "Lectura en vivo desde /run/net y concesiones DHCP"));
        sec_dns_->set_title(loc_str("DNS & Hosts", "DNS y archivo hosts"));
        dns_card_->set_title(loc_str("Resolvers & Static Hosts", "Servidores DNS y hosts"));
        if (add_host_btn_) add_host_btn_->set_label(loc_str("Add host", "Agregar host"));
        sec_fw_->set_title(loc_str("Firewall", "Firewall"));
        fw_exp_->set_title(loc_str("Packet Filter (fwctl)", "Filtro de paquetes (fwctl)"));
        fw_exp_->set_subtitle(loc_str("Default policy: drop unsolicited incoming, allow outgoing",
                                      "Política base: bloquear entrantes, permitir salientes"));
        if (fw_apply_btn_) fw_apply_btn_->set_label(loc_str("Apply default", "Aplicar base"));
        if (fw_flush_btn_) fw_flush_btn_->set_label(loc_str("Flush", "Limpiar"));
        sec_diag_->set_title(loc_str("Diagnostics", "Diagnóstico"));
        diag_card_->set_title(loc_str("Connectivity Check", "Comprobar conectividad"));
        diag_card_->set_subtitle(loc_str("Run Ping or DNS resolution against a host",
                                         "Ejecutar Ping o consulta DNS sobre un destino"));
        on_refresh();
    }

  private:
    void trigger_fw(const char *action) {
        ui::String out;
        bool ok = run_firewall_action(action, ctx_ ? ctx_->config : nullptr, NetworkPaths(), true, &out);
        if (fw_status_lbl_ && !out.empty()) fw_status_lbl_->set_text(out.c_str());
        if (ctx_ && ctx_->show_toast) {
            ctx_->show_toast(out.empty() ? "fwctl" : out.c_str(), !ok, nullptr);
        }
    }

    void run_diag(DiagnosticKind kind) {
        if (!diag_input_ || !diag_out_lbl_) return;
        diag_out_lbl_->set_text(loc_str("Running diagnostic...", "Ejecutando diagnóstico..."));
        diag_out_lbl_->set_visible(true);
        diag_out_lbl_->invalidate_layout();
        start_network_diagnostic_async(
            kind, diag_input_->text().c_str(), ctx_ ? ctx_->loop : nullptr, &diag_task_,
            [this](bool ok, const ui::String &res) {
                if (diag_out_lbl_) {
                    diag_out_lbl_->set_text(res.c_str());
                    diag_out_lbl_->set_visible(true);
                    diag_out_lbl_->invalidate_layout();
                }
                if (ctx_ && ctx_->show_toast) {
                    ctx_->show_toast(ok ? loc_str("Diagnostic succeeded", "Diagnóstico exitoso")
                                        : loc_str("Diagnostic failed", "Falló el diagnóstico"),
                                     !ok, nullptr);
                }
            });
    }

    void open_hosts_dialog() {
        if (!ctx_ || !ctx_->host) return;
        if (!hosts_dialog_) {
            hosts_dialog_ = new ui::Dialog();
            auto *body = new ui::Column();
            body->set_gap(8);
            body->set_cross_align(ui::Align::Stretch);
            host_ip_input_ = new ui::TextBox("127.0.0.1");
            host_name_input_ = new ui::TextBox("devbox.local");
            body->add_child(host_ip_input_);
            body->add_child(host_name_input_);
            hosts_dialog_->set_content(body);
        }
        hosts_dialog_->set_title(loc_str("Add /etc/hosts entry", "Agregar entrada en /etc/hosts"));
        hosts_dialog_->set_buttons(loc_str("Add", "Agregar"), loc_str("Cancel", "Cancelar"));
        host_ip_input_->set_text("");
        host_name_input_->set_text("");
        hosts_dialog_->on_result = [this](ui::DialogResult res) {
            if (res != ui::DialogResult::Primary) return;
            ui::String err;
            if (!add_hosts_entry(host_ip_input_->text().c_str(),
                                 host_name_input_->text().c_str(),
                                 ctx_ ? ctx_->config : nullptr, NetworkPaths(), &err)) {
                if (ctx_ && ctx_->show_toast) ctx_->show_toast(err.c_str(), true, nullptr);
                return;
            }
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(loc_str("Added /etc/hosts entry", "Entrada guardada en hosts"),
                                 false, nullptr);
            }
        };
        hosts_dialog_->show(ctx_->host);
        ctx_->host->set_focus(host_ip_input_, true);
    }

    PageContext *ctx_ = nullptr;
    SectionHeader *sec_ifaces_ = nullptr;
    ExpanderCard *ifaces_exp_ = nullptr;
    SectionHeader *sec_dns_ = nullptr;
    SettingCard *dns_card_ = nullptr;
    ui::Button *add_host_btn_ = nullptr;
    SectionHeader *sec_fw_ = nullptr;
    ExpanderCard *fw_exp_ = nullptr;
    ui::Button *fw_apply_btn_ = nullptr;
    ui::Button *fw_flush_btn_ = nullptr;
    ui::Label *fw_status_lbl_ = nullptr;
    SectionHeader *sec_diag_ = nullptr;
    SettingCard *diag_card_ = nullptr;
    ui::TextBox *diag_input_ = nullptr;
    ui::Button *ping_btn_ = nullptr;
    ui::Button *dns_btn_ = nullptr;
    ui::Label *diag_out_lbl_ = nullptr;

    ui::Dialog *hosts_dialog_ = nullptr;
    ui::TextBox *host_ip_input_ = nullptr;
    ui::TextBox *host_name_input_ = nullptr;
    AsyncNetworkDiagTask diag_task_;
};

/* ---------------- 2. DevicesInputPage ---------------- */

class DevicesInputPage : public SettingsPage {
  public:
    PageMeta meta() const override {
        PageMeta m;
        m.id = "devices";
        m.icon = "terminal";
        m.title_en = "Devices & Input";
        m.title_es = "Dispositivos y entrada";
        m.subtitle_en = "Keyboard layout, key repeat, input devices, USB, and modules";
        m.subtitle_es = "Distribución de teclado, repetición, entrada, USB y módulos";
        m.order = 35;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        sec_kbd_ = new SectionHeader("");
        col->add_child(sec_kbd_);

        keymap_card_ = new SettingCard("terminal", "", "");
        keymap_combo_ = new ui::ComboBox();
        keymap_combo_->set_fixed_width(140);
        keymap_combo_->on_change = [this](int32_t idx) {
            if (suppress_ || idx < 0 || static_cast<size_t>(idx) >= keymaps_.size()) return;
            state_.active_keymap = keymaps_[static_cast<size_t>(idx)];
            persist_input();
            if (ctx_ && ctx_->show_toast) {
                ui::String msg = ui::String::format("%s: %s",
                                                    loc_str("Keymap applied", "Mapa aplicado"),
                                                    state_.active_keymap.c_str());
                ctx_->show_toast(msg.c_str(), false, nullptr);
            }
        };
        keymap_card_->set_trailing(keymap_combo_);
        col->add_child(keymap_card_);

        repeat_rate_card_ = new SettingCard("terminal", "", "");
        auto *rr_row = new ui::Row();
        rr_row->set_gap(8);
        rr_row->set_cross_align(ui::Align::Center);
        rate_pill_ = new StatusPill("25 cps", PillTone::Accent, true, false);
        rate_slider_ = new ui::Slider(10.0f, 60.0f, 25.0f);
        rate_slider_->set_fixed_width(160);
        rate_slider_->set_step(5.0f);
        rate_slider_->on_change = [this](float v) {
            if (suppress_) return;
            state_.repeat_rate_cps = static_cast<int32_t>(v + 0.5f);
            persist_input();
            ui::String txt = ui::String::format("%d cps", state_.repeat_rate_cps);
            if (rate_pill_) rate_pill_->set_text(txt.c_str());
        };
        rr_row->add_child(rate_pill_);
        rr_row->add_child(rate_slider_);
        repeat_rate_card_->set_trailing(rr_row);
        col->add_child(repeat_rate_card_);

        repeat_delay_card_ = new SettingCard("terminal", "", "");
        auto *rd_row = new ui::Row();
        rd_row->set_gap(8);
        rd_row->set_cross_align(ui::Align::Center);
        delay_pill_ = new StatusPill("400 ms", PillTone::Neutral, true, false);
        delay_slider_ = new ui::Slider(150.0f, 800.0f, 400.0f);
        delay_slider_->set_fixed_width(160);
        delay_slider_->set_step(50.0f);
        delay_slider_->on_change = [this](float v) {
            if (suppress_) return;
            state_.repeat_delay_ms = static_cast<int32_t>(v + 0.5f);
            persist_input();
            ui::String txt = ui::String::format("%d ms", state_.repeat_delay_ms);
            if (delay_pill_) delay_pill_->set_text(txt.c_str());
        };
        rd_row->add_child(delay_pill_);
        rd_row->add_child(delay_slider_);
        repeat_delay_card_->set_trailing(rd_row);
        col->add_child(repeat_delay_card_);

        test_card_ = new SettingCard("edit", "", "");
        typing_box_ = new ui::TextBox("Test ñ, á, symbols, repeat...");
        typing_box_->set_fixed_width(240);
        test_card_->set_trailing(typing_box_);
        col->add_child(test_card_);

        sec_hw_ = new SectionHeader("");
        col->add_child(sec_hw_);

        devices_exp_ = new ExpanderCard("desktop", "", "");
        devices_exp_->set_expanded(true);
        col->add_child(devices_exp_);

        usb_exp_ = new ExpanderCard("folder", "", "");
        col->add_child(usb_exp_);

        modules_exp_ = new ExpanderCard("settings", "", "");
        col->add_child(modules_exp_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!keymap_combo_) return;
        keymaps_ = scan_keymaps();
        state_ = load_input_state(ctx_ ? ctx_->config : nullptr);

        suppress_ = true;
        keymap_combo_->clear_items();
        int32_t sel = 0;
        for (size_t i = 0; i < keymaps_.size(); i++) {
            keymap_combo_->add_item(keymaps_[i].c_str());
            if (keymaps_[i] == state_.active_keymap) sel = static_cast<int32_t>(i);
        }
        keymap_combo_->set_selected_index(sel);

        if (rate_slider_) rate_slider_->set_value(static_cast<float>(state_.repeat_rate_cps));
        if (rate_pill_) {
            rate_pill_->set_text(ui::String::format("%d cps", state_.repeat_rate_cps).c_str());
        }
        if (delay_slider_) delay_slider_->set_value(static_cast<float>(state_.repeat_delay_ms));
        if (delay_pill_) {
            delay_pill_->set_text(ui::String::format("%d ms", state_.repeat_delay_ms).c_str());
        }
        suppress_ = false;

        populate_devices();
        populate_usb();
        populate_modules();
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "input.keymap";
            it.page_id = "devices";
            it.icon = "terminal";
            it.title_en = "Keyboard Layout & Keymap";
            it.title_es = "Distribución y mapa de teclado";
            it.desc_en = "Switch /etc/keymap layout (us, es, latam) and key repeat";
            it.desc_es = "Cambiar mapa de teclado (/etc/keymap) y repetición";
            it.category_en = "Devices & Input";
            it.category_es = "Dispositivos y entrada";
            it.keywords = "keyboard keymap layout us es latam repeat loadkeys teclado";
            it.value_provider = [this]() {
                const ConfigStore *cfg = (ctx_ && ctx_->config) ? ctx_->config : search_config();
                return load_input_state(cfg).active_keymap;
            };
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "input.devices";
            it.page_id = "devices";
            it.icon = "desktop";
            it.title_en = "Input Devices (/dev/input/event*)";
            it.title_es = "Dispositivos de entrada (/dev/input)";
            it.desc_en = "Detected keyboards, mice, touchpads, USB drives, and kernel modules";
            it.desc_es = "Teclados, ratones, touchpads, USB y módulos del kernel";
            it.category_en = "Devices & Input";
            it.category_es = "Dispositivos y entrada";
            it.keywords = "input event mouse touchpad usb modules drivers lsinput lsmod";
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "input.keymap") == 0) return keymap_card_;
        if (strcmp(setting_id, "input.devices") == 0) return devices_exp_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "input.keymap") == 0 && keymap_card_) {
            keymap_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "input.devices") == 0 && devices_exp_) {
            devices_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_kbd_) return;
        sec_kbd_->set_title(loc_str("Keyboard & Typing", "Teclado y escritura"));
        keymap_card_->set_title(loc_str("Keyboard Layout", "Distribución de teclado"));
        keymap_card_->set_subtitle(loc_str("/usr/share/keymaps + /etc/keymap (loadkeys)",
                                           "/usr/share/keymaps + /etc/keymap (loadkeys)"));
        repeat_rate_card_->set_title(loc_str("Repeat Rate", "Velocidad de repetición"));
        repeat_rate_card_->set_subtitle(loc_str("Characters per second while holding a key",
                                                "Caracteres por segundo al mantener una tecla"));
        repeat_delay_card_->set_title(loc_str("Repeat Delay", "Retardo de repetición"));
        repeat_delay_card_->set_subtitle(loc_str("Wait before key repeat begins (ms)",
                                                 "Espera antes de iniciar la repetición (ms)"));
        test_card_->set_title(loc_str("Live Typing Test", "Prueba de escritura"));
        test_card_->set_subtitle(loc_str("Verify characters and repeat responsiveness",
                                         "Comprobá caracteres y respuesta de repetición"));
        if (typing_box_) {
            typing_box_->set_placeholder(loc_str("Type here to test...", "Escribí acá para probar..."));
        }
        sec_hw_->set_title(loc_str("Connected Hardware & Kernel Modules",
                                   "Hardware conectado y módulos del kernel"));
        devices_exp_->set_title(loc_str("Input Devices (evdev)", "Dispositivos de entrada (evdev)"));
        devices_exp_->set_subtitle(loc_str("Classified from /sys/class/input/event*",
                                           "Clasificados desde /sys/class/input/event*"));
        usb_exp_->set_title(loc_str("Removable USB Drives", "Unidades USB extraíbles"));
        usb_exp_->set_subtitle(loc_str("Auto-mounted under /media/*",
                                       "Montadas automáticamente en /media/*"));
        modules_exp_->set_title(loc_str("Loaded Kernel Modules", "Módulos del kernel cargados"));
        modules_exp_->set_subtitle(loc_str("Live list from /proc/modules",
                                           "Lista en vivo de /proc/modules"));
        on_refresh();
    }

  private:
    void persist_input() {
        apply_keymap_and_repeat(state_, ctx_ ? ctx_->config : nullptr, InputPaths(), true, nullptr);
    }

    void populate_devices() {
        if (!devices_exp_) return;
        devices_exp_->body()->clear_children();
        ui::Vec<InputDeviceInfo> devs = collect_input_devices();
        devices_exp_->set_summary_pill(ui::String::format("%zu", devs.size()).c_str(),
                                       devs.empty() ? PillTone::Neutral : PillTone::Success);
        if (devs.empty()) {
            auto *lbl = new ui::Label(loc_str("No sysfs input event nodes readable",
                                              "Sin nodos evdev legibles en sysfs"),
                                      ui::TextStyle::Caption);
            lbl->set_secondary(true);
            devices_exp_->body()->add_child(lbl);
            return;
        }
        size_t limit = devs.size() > 10 ? 10 : devs.size();
        for (size_t i = 0; i < limit; i++) {
            auto *row = new ui::Row();
            row->set_main_align(ui::MainAlign::SpaceBetween);
            row->set_cross_align(ui::Align::Center);
            ui::String txt = ui::String::format("%s (%s)", devs[i].name.c_str(),
                                                devs[i].event_node.c_str());
            row->add_child(new ui::Label(txt.c_str(), ui::TextStyle::Caption));
            row->add_child(new StatusPill(input_device_kind_label(devs[i].kind),
                                          PillTone::Neutral, true, false));
            devices_exp_->body()->add_child(row);
        }
    }

    void populate_usb() {
        if (!usb_exp_) return;
        usb_exp_->body()->clear_children();
        StorageSummary st = collect_storage_info();
        usb_exp_->set_summary_pill(ui::String::format("%d", st.removable_count).c_str(),
                                   st.removable_count > 0 ? PillTone::Accent : PillTone::Neutral);
        if (st.removable_count == 0) {
            auto *lbl = new ui::Label(loc_str("No removable USB drives mounted in /media",
                                              "No hay unidades USB montadas en /media"),
                                      ui::TextStyle::Caption);
            lbl->set_secondary(true);
            usb_exp_->body()->add_child(lbl);
            return;
        }
        for (size_t i = 0; i < st.mounts.size(); i++) {
            if (!st.mounts[i].removable) continue;
            const MountEntry &m = st.mounts[i];
            auto *row = new ui::Row();
            row->set_main_align(ui::MainAlign::SpaceBetween);
            row->set_cross_align(ui::Align::Center);
            ui::String t = ui::String::format("%s (%s · %s)", m.mountpoint.c_str(), m.device.c_str(),
                                              m.fs_type.c_str());
            row->add_child(new ui::Label(t.c_str(), ui::TextStyle::Caption));
            ui::String mp = m.mountpoint;
            auto *ej = new ui::Button(loc_str("Eject", "Expulsar"), ui::ButtonVariant::Standard);
            ej->on_click = [this, ej, mp]() {
                ui::String err;
                if (eject_removable_mount(mp.c_str(), ctx_ ? ctx_->config : nullptr,
                                          StoragePaths(), true, &err)) {
                    ej->set_enabled(false);
                    ej->set_label(loc_str("Ejected", "Expulsado"));
                } else if (ctx_ && ctx_->show_toast) {
                    ctx_->show_toast(err.c_str(), true, nullptr);
                }
            };
            row->add_child(ej);
            usb_exp_->body()->add_child(row);
        }
    }

    void populate_modules() {
        if (!modules_exp_) return;
        modules_exp_->body()->clear_children();
        ui::Vec<KernelModuleInfo> mods = collect_kernel_modules();
        modules_exp_->set_summary_pill(ui::String::format("%zu", mods.size()).c_str(),
                                       PillTone::Neutral);
        if (mods.empty()) {
            auto *lbl = new ui::Label(loc_str("No loadable kernel modules active",
                                              "Sin módulos cargables activos"),
                                      ui::TextStyle::Caption);
            lbl->set_secondary(true);
            modules_exp_->body()->add_child(lbl);
            return;
        }
        size_t limit = mods.size() > 14 ? 14 : mods.size();
        for (size_t i = 0; i < limit; i++) {
            ui::String line = ui::String::format("%s (%s · %s)", mods[i].name.c_str(),
                                                 format_bytes_human(mods[i].size_bytes).c_str(),
                                                 mods[i].state.c_str());
            auto *lbl = new ui::Label(line.c_str(), ui::TextStyle::Caption);
            lbl->set_secondary(true);
            modules_exp_->body()->add_child(lbl);
        }
    }

    PageContext *ctx_ = nullptr;
    bool suppress_ = false;
    ui::Vec<ui::String> keymaps_;
    InputSettingsState state_;

    SectionHeader *sec_kbd_ = nullptr;
    SettingCard *keymap_card_ = nullptr;
    ui::ComboBox *keymap_combo_ = nullptr;
    SettingCard *repeat_rate_card_ = nullptr;
    ui::Slider *rate_slider_ = nullptr;
    StatusPill *rate_pill_ = nullptr;
    SettingCard *repeat_delay_card_ = nullptr;
    ui::Slider *delay_slider_ = nullptr;
    StatusPill *delay_pill_ = nullptr;
    SettingCard *test_card_ = nullptr;
    ui::TextBox *typing_box_ = nullptr;

    SectionHeader *sec_hw_ = nullptr;
    ExpanderCard *devices_exp_ = nullptr;
    ExpanderCard *usb_exp_ = nullptr;
    ExpanderCard *modules_exp_ = nullptr;
};

/* ---------------- 3. AppsNotifyPage ---------------- */

class AppsNotifyPage : public SettingsPage {
  public:
    PageMeta meta() const override {
        PageMeta m;
        m.id = "apps";
        m.icon = "apps";
        m.title_en = "Apps & Notifications";
        m.title_es = "Aplicaciones y notificaciones";
        m.subtitle_en = "Installed .app descriptors, taskbar pins, associations, and alerts";
        m.subtitle_es = "Apps instaladas, pines en barra, asociaciones y notificaciones";
        m.order = 50;
        return m;
    }

    ui::Widget *build_view(PageContext &ctx) override {
        ctx_ = &ctx;
        auto *col = new ui::Column();
        col->set_gap(10);
        col->set_cross_align(ui::Align::Stretch);

        sec_notify_ = new SectionHeader("");
        col->add_child(sec_notify_);

        dnd_card_ = new SettingCard("bell", "", "");
        dnd_sw_ = new ui::ToggleSwitch("", false);
        dnd_sw_->on_change = [this](bool on) {
            if (suppress_) return;
            set_dnd_enabled(on, ctx_ ? ctx_->config : nullptr);
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(on ? loc_str("Do Not Disturb enabled", "No molestar activado")
                                    : loc_str("Do Not Disturb disabled", "No molestar desactivado"),
                                 false, nullptr);
            }
        };
        dnd_card_->set_trailing(dnd_sw_);
        col->add_child(dnd_card_);

        notify_ctl_card_ = new SettingCard("bell", "", "");
        auto *ctl_row = new ui::Row();
        ctl_row->set_gap(6);
        ctl_row->set_cross_align(ui::Align::Center);
        notify_pill_ = new StatusPill("", PillTone::Neutral, true, false);
        test_toast_btn_ = new ui::Button("", ui::ButtonVariant::Accent);
        test_toast_btn_->on_click = [this]() {
            ui::String resp;
            const ConfigStore *cfg = ctx_ ? ctx_->config : nullptr;
            bool ok = send_test_notification(
                loc_str("Brisa Settings", "Configuración de Brisa"),
                loc_str("Test desktop notification from Apps & Notifications",
                        "Notificación de prueba desde Configuración"),
                cfg, AppsNotifyPaths(), &resp);
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(
                    ok ? loc_str("Notification sent to desktop",
                                 "Notificación enviada al escritorio")
                       : (resp.empty()
                              ? loc_str("notify.sock offline (desktop-shell inactive)",
                                        "notify.sock sin conexión (desktop-shell inactivo)")
                              : resp.c_str()),
                    !ok, nullptr);
            }
        };
        clear_notify_btn_ = new ui::Button("", ui::ButtonVariant::Standard);
        clear_notify_btn_->on_click = [this]() {
            ui::String resp;
            const ConfigStore *cfg = ctx_ ? ctx_->config : nullptr;
            bool ok = clear_desktop_notifications(cfg, AppsNotifyPaths(), &resp);
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(ok ? loc_str("Cleared desktop notifications",
                                              "Notificaciones limpiadas")
                                    : (resp.empty()
                                           ? loc_str("notify.sock offline", "notify.sock sin conexión")
                                           : resp.c_str()),
                                 !ok, nullptr);
            }
        };
        ctl_row->add_child(notify_pill_);
        ctl_row->add_child(test_toast_btn_);
        ctl_row->add_child(clear_notify_btn_);
        notify_ctl_card_->set_trailing(ctl_row);
        col->add_child(notify_ctl_card_);

        sec_apps_ = new SectionHeader("");
        col->add_child(sec_apps_);

        apps_exp_ = new ExpanderCard("apps", "", "");
        apps_exp_->set_expanded(true);
        col->add_child(apps_exp_);

        assoc_exp_ = new ExpanderCard("file", "", "");
        col->add_child(assoc_exp_);

        refresh_locale();
        on_refresh();
        return col;
    }

    void on_enter() override { on_refresh(); }

    void on_refresh() override {
        if (!apps_exp_) return;
        NotifyStatus ns = collect_notify_status(ctx_ ? ctx_->config : nullptr);
        suppress_ = true;
        if (dnd_sw_) dnd_sw_->set_on(ns.dnd_enabled);
        suppress_ = false;
        if (notify_pill_) {
            if (ns.reachable) {
                notify_pill_->set_text(
                    ui::String::format("%d / %d", ns.unread_count, ns.total_count).c_str());
                notify_pill_->set_tone(PillTone::Success);
            } else {
                notify_pill_->set_text(loc_str("Offline", "Inactivo"));
                notify_pill_->set_tone(PillTone::Neutral);
            }
        }

        ui::Vec<AppEntryInfo> apps = collect_registered_apps(ctx_ ? ctx_->config : nullptr);
        app_pins_.clear();
        app_desk_.clear();
        apps_exp_->body()->clear_children();
        apps_exp_->set_summary_pill(ui::String::format("%zu", apps.size()).c_str(),
                                    PillTone::Accent);
        const char *lang = settings_locale();
        for (size_t i = 0; i < apps.size(); i++) {
            const AppEntryInfo &a = apps[i];
            app_pins_.push_back(a.pinned);
            app_desk_.push_back(a.desktop_icon);
            auto *row = new ui::Row();
            row->set_main_align(ui::MainAlign::SpaceBetween);
            row->set_cross_align(ui::Align::Center);
            row->set_gap(8);

            auto *info = new ui::Column();
            info->set_flex(1.0f);
            info->set_gap(1);
            const char *disp_name =
                (strcmp(lang, "es") == 0 && !a.name_es.empty()) ? a.name_es.c_str() : a.name.c_str();
            info->add_child(new ui::Label(disp_name, ui::TextStyle::Body));
            ui::String sub = ui::String::format("%s · %s", a.app_id.c_str(), a.exec_cmd.c_str());
            auto *sub_lbl = new ui::Label(sub.c_str(), ui::TextStyle::Caption);
            sub_lbl->set_secondary(true);
            info->add_child(sub_lbl);
            row->add_child(info);

            auto *btns = new ui::Row();
            btns->set_gap(6);
            ui::String id_copy = a.id;
            size_t row_idx = i;
            auto *pin_btn = new ui::Button(
                a.pinned ? loc_str("Unpin", "Desfijar") : loc_str("Pin", "Fijar"),
                a.pinned ? ui::ButtonVariant::Accent : ui::ButtonVariant::Standard);
            pin_btn->on_click = [this, pin_btn, id_copy, row_idx]() {
                if (row_idx >= app_pins_.size()) return;
                bool next_pin = !app_pins_[row_idx];
                if (set_app_taskbar_pinned(id_copy.c_str(), next_pin,
                                           ctx_ ? ctx_->config : nullptr)) {
                    app_pins_[row_idx] = next_pin;
                    pin_btn->set_variant(next_pin ? ui::ButtonVariant::Accent
                                                  : ui::ButtonVariant::Standard);
                    pin_btn->set_label(next_pin ? loc_str("Unpin", "Desfijar")
                                                : loc_str("Pin", "Fijar"));
                }
            };

            auto *desk_btn = new ui::Button(
                a.desktop_icon ? loc_str("Desktop: On", "Escritorio: Sí")
                               : loc_str("Desktop: Off", "Escritorio: No"),
                ui::ButtonVariant::Standard);
            desk_btn->on_click = [this, desk_btn, id_copy, row_idx]() {
                if (row_idx >= app_desk_.size()) return;
                bool next_desk = !app_desk_[row_idx];
                if (set_app_desktop_icon(id_copy.c_str(), next_desk,
                                         ctx_ ? ctx_->config : nullptr)) {
                    app_desk_[row_idx] = next_desk;
                    desk_btn->set_label(next_desk ? loc_str("Desktop: On", "Escritorio: Sí")
                                                  : loc_str("Desktop: Off", "Escritorio: No"));
                }
            };
            btns->add_child(pin_btn);
            btns->add_child(desk_btn);
            row->add_child(btns);
            apps_exp_->body()->add_child(row);
        }

        ui::Vec<FileAssocInfo> assocs = collect_file_associations(apps, ctx_ ? ctx_->config : nullptr);
        assoc_exp_->body()->clear_children();
        assoc_exp_->set_summary_pill(ui::String::format("%zu", assocs.size()).c_str(),
                                     PillTone::Neutral);
        for (size_t i = 0; i < assocs.size(); i++) {
            auto *row = new ui::Row();
            row->set_main_align(ui::MainAlign::SpaceBetween);
            row->set_cross_align(ui::Align::Center);
            row->add_child(new ui::Label(assocs[i].target.c_str(), ui::TextStyle::Caption));
            row->add_child(new StatusPill(assocs[i].app_name.c_str(), PillTone::Accent, false, false));
            assoc_exp_->body()->add_child(row);
        }
    }

    void register_search(SearchIndex &index) const override {
        {
            SearchItem it;
            it.setting_id = "apps.notifications";
            it.page_id = "apps";
            it.icon = "bell";
            it.title_en = "Notifications & Do Not Disturb";
            it.title_es = "Notificaciones y No molestar";
            it.desc_en = "Toggle Do Not Disturb, test notify.sock toast, or clear alerts";
            it.desc_es = "Activar No molestar, probar toast en notify.sock o limpiar alertas";
            it.category_en = "Apps & Notifications";
            it.category_es = "Aplicaciones y notificaciones";
            it.keywords = "notifications dnd do not disturb toast notify.sock alert notificaciones";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "apps.installed";
            it.page_id = "apps";
            it.icon = "apps";
            it.title_en = "Installed Apps, Pins & Associations";
            it.title_es = "Apps instaladas, pines y asociaciones";
            it.desc_en = "Pin apps to taskbar, toggle desktop icons, and inspect MIME handlers";
            it.desc_es = "Fijar apps en la barra, iconos de escritorio y tipos MIME";
            it.category_en = "Apps & Notifications";
            it.category_es = "Aplicaciones y notificaciones";
            it.keywords = "apps installed taskbar pin desktop icon mime associations aplicaciones";
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "apps.notifications") == 0) return dnd_card_;
        if (strcmp(setting_id, "apps.installed") == 0) return apps_exp_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "apps.notifications") == 0 && dnd_card_) {
            dnd_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "apps.installed") == 0 && apps_exp_) {
            apps_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_notify_) return;
        sec_notify_->set_title(loc_str("Notifications", "Notificaciones"));
        dnd_card_->set_title(loc_str("Do Not Disturb", "No molestar"));
        dnd_card_->set_subtitle(
            loc_str("Silence non-critical desktop popups cleanly",
                    "Silenciar ventanas emergentes no críticas"));
        notify_ctl_card_->set_title(loc_str("Notification Center (notify.sock)",
                                            "Centro de notificaciones (notify.sock)"));
        notify_ctl_card_->set_subtitle(
            loc_str("Send a live test notification or clear desktop alerts",
                    "Enviar una notificación de prueba o limpiar alertas"));
        if (test_toast_btn_) test_toast_btn_->set_label(loc_str("Test alert", "Probar alerta"));
        if (clear_notify_btn_) clear_notify_btn_->set_label(loc_str("Clear all", "Limpiar"));

        sec_apps_->set_title(loc_str("Apps & File Associations",
                                     "Aplicaciones y asociaciones de archivo"));
        apps_exp_->set_title(loc_str("Registered Applications (.app)",
                                     "Aplicaciones registradas (.app)"));
        apps_exp_->set_subtitle(
            loc_str("Manage taskbar pins and desktop icon visibility",
                    "Gestionar pines en barra de tareas e iconos del escritorio"));
        assoc_exp_->set_title(loc_str("Default File & MIME Handlers",
                                      "Asociaciones MIME y extensiones"));
        assoc_exp_->set_subtitle(
            loc_str("Resolved from .app descriptors and ConfigStore",
                    "Resuelto desde descriptores .app y ConfigStore"));
        on_refresh();
    }

  private:
    PageContext *ctx_ = nullptr;
    bool suppress_ = false;
    SectionHeader *sec_notify_ = nullptr;
    SettingCard *dnd_card_ = nullptr;
    ui::ToggleSwitch *dnd_sw_ = nullptr;
    SettingCard *notify_ctl_card_ = nullptr;
    StatusPill *notify_pill_ = nullptr;
    ui::Button *test_toast_btn_ = nullptr;
    ui::Button *clear_notify_btn_ = nullptr;
    SectionHeader *sec_apps_ = nullptr;
    ExpanderCard *apps_exp_ = nullptr;
    ExpanderCard *assoc_exp_ = nullptr;
    ui::Vec<bool> app_pins_;
    ui::Vec<bool> app_desk_;
};

} // namespace

void register_stage4_pages(PageRegistry &registry) {
    registry.register_page(new NetworkPage());
    registry.register_page(new DevicesInputPage());
    registry.register_page(new AppsNotifyPage());
}

} // namespace settings
