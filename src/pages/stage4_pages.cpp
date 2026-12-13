#include "pages/stage4_pages.hpp"

#include "backend/apps_notify.hpp"
#include "backend/input.hpp"
#include "backend/network.hpp"
#include "backend/storage.hpp"
#include "backend/sys_info.hpp"
#include "i18n_local.hpp"
#include "layout.hpp"
#include "theme.hpp"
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

        dns_exp_ = new ExpanderCard("globe", "", "");
        dns_exp_->set_expanded(true);
        auto *dns_body = dns_exp_->body();
        dns_body->set_gap(8);

        auto *dns_row = new ui::Row();
        dns_row->set_gap(6);
        dns_row->set_cross_align(ui::Align::Center);
        dns_input_ = new ui::TextBox("1.1.1.1, 8.8.8.8", false);
        dns_input_->set_flex(1.0f);
        dns_input_->on_submit = [this](const ui::String &) { save_dns_servers(); };
        save_dns_btn_ = new ui::Button("", ui::ButtonVariant::Accent);
        save_dns_btn_->on_click = [this]() { save_dns_servers(); };
        dhcp_dns_btn_ = new ui::Button("", ui::ButtonVariant::Standard);
        dhcp_dns_btn_->on_click = [this]() { reset_dns_dhcp(); };
        dns_row->add_child(dns_input_);
        dns_row->add_child(save_dns_btn_);
        dns_row->add_child(dhcp_dns_btn_);
        dns_body->add_child(dns_row);

        auto *hosts_hdr = new ui::Row();
        hosts_hdr->set_main_align(ui::MainAlign::SpaceBetween);
        hosts_hdr->set_cross_align(ui::Align::Center);
        hosts_hdr_lbl_ = new ui::Label("", ui::TextStyle::Caption);
        hosts_hdr_lbl_->set_secondary(true);
        add_host_btn_ = new ui::Button("", ui::ButtonVariant::Standard);
        add_host_btn_->on_click = [this]() { open_hosts_dialog(); };
        hosts_hdr->add_child(hosts_hdr_lbl_);
        hosts_hdr->add_child(add_host_btn_);
        dns_body->add_child(hosts_hdr);

        hosts_list_col_ = new ui::Column();
        hosts_list_col_->set_gap(4);
        hosts_list_col_->set_cross_align(ui::Align::Stretch);
        dns_body->add_child(hosts_list_col_);
        col->add_child(dns_exp_);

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
            s.online ? tr("settings.core.online") : tr("settings.net.offline"),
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
                auto *if_btns = new ui::Row();
                if_btns->set_gap(6);
                ui::String if_copy = n.name;
                bool is_up = n.admin_up;
                auto *tog = new ui::Button(
                    is_up ? tr("settings.dev.disable") : tr("settings.dev.enable"),
                    ui::ButtonVariant::Standard);
                tog->on_click = [this, if_copy, is_up]() {
                    ui::String msg;
                    bool ok = send_net_control(is_up ? "DOWN" : "UP", if_copy.c_str(),
                                               ctx_ ? ctx_->config : nullptr, NetworkPaths(),
                                               true, &msg);
                    if (ctx_ && ctx_->show_toast) {
                        ctx_->show_toast(
                            msg.empty()
                                ? (is_up ? tr("settings.dev.interface_disabled")
                                         : tr("settings.dev.interface_enabled"))
                                : msg.c_str(),
                            !ok, nullptr);
                    }
                    on_refresh();
                };
                auto *ren = new ui::Button(tr("settings.dev.renew"), ui::ButtonVariant::Standard);
                ren->on_click = [this, if_copy]() {
                    ui::String msg;
                    bool ok = send_net_control("RENEW", if_copy.c_str(),
                                               ctx_ ? ctx_->config : nullptr, NetworkPaths(),
                                               true, &msg);
                    if (ctx_ && ctx_->show_toast) {
                        ctx_->show_toast(msg.empty() ? tr("settings.dev.dhcp_renew_sent")
                                                     : msg.c_str(),
                                         !ok, nullptr);
                    }
                };
                if_btns->add_child(tog);
                if_btns->add_child(ren);
                row->add_child(if_btns);
            }
            ifaces_exp_->body()->add_child(row);
        }

        if (dns_exp_) {
            ui::String ns_str;
            for (size_t i = 0; i < s.nameservers.size(); i++) {
                if (i > 0) ns_str.append(", ");
                ns_str.append(s.nameservers[i]);
            }
            if (dns_input_) {
                dns_input_->set_text(ns_str.c_str());
            }
            bool manual_dns = is_manual_dns_active(ctx_ ? ctx_->config : nullptr, NetworkPaths());
            dns_exp_->set_summary_pill(
                manual_dns ? tr("settings.dev.manual") : tr("settings.dev.dhcp"),
                manual_dns ? PillTone::Accent : PillTone::Neutral);
            ui::String sub = ui::String::format(
                "DNS: %s · %zu %s", ns_str.empty() ? "-" : ns_str.c_str(),
                s.hosts.size(), tr("settings.dev.hosts_entries"));
            dns_exp_->set_subtitle(sub.c_str());
        }
        if (hosts_list_col_) {
            hosts_list_col_->clear_children();
            for (size_t i = 0; i < s.hosts.size(); i++) {
                const HostEntry &he = s.hosts[i];
                auto *hrow = new ui::Row();
                hrow->set_main_align(ui::MainAlign::SpaceBetween);
                hrow->set_cross_align(ui::Align::Center);
                hrow->set_gap(8);
                ui::String line = ui::String::format("%s  ->  %s", he.ip.c_str(), he.names.c_str());
                hrow->add_child(new ui::Label(line.c_str(), ui::TextStyle::Caption));
                ui::String ip_copy = he.ip;
                ui::String names_copy = he.names;
                auto *rm = new ui::Button(tr("settings.dev.remove"), ui::ButtonVariant::Subtle);
                rm->on_click = [this, ip_copy, names_copy]() {
                    ui::String err;
                    bool ok = remove_hosts_entry(ip_copy.c_str(), names_copy.c_str(),
                                                 ctx_ ? ctx_->config : nullptr, NetworkPaths(),
                                                 &err);
                    if (ctx_ && ctx_->show_toast) {
                        ctx_->show_toast(
                            ok ? tr("settings.dev.removed_etc_hosts_entry")
                               : err.c_str(),
                            !ok, nullptr);
                    }
                    if (ok) on_refresh();
                };
                hrow->add_child(rm);
                hosts_list_col_->add_child(hrow);
            }
        }

        if (fw_exp_ && fw_status_lbl_) {
            ui::String fw_out;
            bool ok = run_firewall_action("status", ctx_ ? ctx_->config : nullptr, NetworkPaths(),
                                          true, &fw_out);
            bool active = ok && strstr(fw_out.c_str(), "empty") == nullptr;
            fw_exp_->set_summary_pill(
                active ? tr("settings.dev.nftables")
                       : (ok ? tr("settings.dev.empty") : tr("settings.sys.host")),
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
        if (strcmp(setting_id, "net.dns") == 0) return dns_exp_;
        if (strcmp(setting_id, "net.firewall") == 0) return fw_exp_;
        if (strcmp(setting_id, "net.diagnostics") == 0) return diag_card_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "net.interfaces") == 0 && ifaces_exp_) {
            ifaces_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "net.dns") == 0 && dns_exp_) {
            dns_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "net.firewall") == 0 && fw_exp_) {
            fw_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "net.diagnostics") == 0 && diag_card_) {
            diag_card_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_ifaces_) return;
        sec_ifaces_->set_title(tr("settings.dev.network_interfaces"));
        ifaces_exp_->set_title(tr("settings.dev.adapters_dhcp_leases"));
        ifaces_exp_->set_subtitle(
            tr("settings.dev.live_readout_from_run_net_and_dhcp_l"));
        sec_dns_->set_title(tr("settings.dev.dns_hosts"));
        dns_exp_->set_title(tr("settings.dev.resolvers_static_hosts"));
        if (save_dns_btn_) save_dns_btn_->set_label(tr("settings.dev.save_dns"));
        if (dhcp_dns_btn_) dhcp_dns_btn_->set_label(tr("settings.dev.use_dhcp"));
        if (hosts_hdr_lbl_) hosts_hdr_lbl_->set_text("/etc/hosts");
        if (add_host_btn_) add_host_btn_->set_label(tr("settings.dev.add_host"));
        sec_fw_->set_title(tr("settings.dev.firewall"));
        fw_exp_->set_title(tr("settings.dev.packet_filter_fwctl"));
        fw_exp_->set_subtitle(tr("settings.dev.default_policy_drop_unsolicited_inco"));
        if (fw_apply_btn_) fw_apply_btn_->set_label(tr("settings.dev.apply_default"));
        if (fw_flush_btn_) fw_flush_btn_->set_label(tr("settings.dev.flush"));
        sec_diag_->set_title(tr("settings.dev.diagnostics"));
        diag_card_->set_title(tr("settings.dev.connectivity_check"));
        diag_card_->set_subtitle(tr("settings.dev.run_ping_or_dns_resolution_against_a"));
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
        diag_out_lbl_->set_text(tr("settings.dev.running_diagnostic"));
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
                    ctx_->show_toast(ok ? tr("settings.dev.diagnostic_succeeded")
                                        : tr("settings.dev.diagnostic_failed"),
                                     !ok, nullptr);
                }
            });
    }

    void save_dns_servers() {
        if (!dns_input_) return;
        ui::Vec<ui::String> servers;
        const char *p = dns_input_->text().c_str();
        while (*p) {
            while (*p == ' ' || *p == '\t' || *p == ',' || *p == ';') p++;
            if (!*p) break;
            const char *st = p;
            while (*p && *p != ' ' && *p != '\t' && *p != ',' && *p != ';') p++;
            if (p > st) {
                servers.push_back(ui::String(st, static_cast<size_t>(p - st)));
            }
        }
        ui::String err;
        bool ok = save_resolv_nameservers(servers, ctx_ ? ctx_->config : nullptr, NetworkPaths(), &err);
        if (ctx_ && ctx_->show_toast) {
            ctx_->show_toast(
                ok ? tr("settings.dev.custom_dns_servers_saved") : err.c_str(),
                !ok, nullptr);
        }
        if (ok) on_refresh();
    }

    void reset_dns_dhcp() {
        ui::String err;
        bool ok = restore_dhcp_dns(ctx_ ? ctx_->config : nullptr, NetworkPaths(), &err);
        if (ctx_ && ctx_->show_toast) {
            ctx_->show_toast(
                ok ? tr("settings.dev.restored_automatic_dhcp_dns")
                   : err.c_str(),
                !ok, nullptr);
        }
        if (ok) on_refresh();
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
            host_err_lbl_ = new ui::Label("", ui::TextStyle::Caption);
            host_err_lbl_->set_color(ui::active_theme().danger);
            host_err_lbl_->set_visible(false);
            body->add_child(host_ip_input_);
            body->add_child(host_name_input_);
            body->add_child(host_err_lbl_);
            hosts_dialog_->set_content(body);
        }
        hosts_dialog_->set_title(tr("settings.dev.add_etc_hosts_entry"));
        hosts_dialog_->set_buttons(tr("settings.dev.add"), tr("settings.core.cancel"));
        host_ip_input_->set_text("");
        host_name_input_->set_text("");
        if (host_err_lbl_) host_err_lbl_->set_visible(false);
        hosts_dialog_->on_result = [this](ui::DialogResult res) {
            if (res != ui::DialogResult::Primary) return;
            ui::String err;
            if (!add_hosts_entry(host_ip_input_->text().c_str(),
                                 host_name_input_->text().c_str(),
                                 ctx_ ? ctx_->config : nullptr, NetworkPaths(), &err)) {
                if (host_err_lbl_) {
                    host_err_lbl_->set_text(err.c_str());
                    host_err_lbl_->set_color(ui::active_theme().danger);
                    host_err_lbl_->set_visible(true);
                }
                if (ctx_ && ctx_->host) {
                    hosts_dialog_->show(ctx_->host);
                    ctx_->host->set_focus(host_ip_input_, true);
                }
                return;
            }
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(tr("settings.dev.added_etc_hosts_entry"),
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
    ExpanderCard *dns_exp_ = nullptr;
    ui::TextBox *dns_input_ = nullptr;
    ui::Button *save_dns_btn_ = nullptr;
    ui::Button *dhcp_dns_btn_ = nullptr;
    ui::Label *hosts_hdr_lbl_ = nullptr;
    ui::Button *add_host_btn_ = nullptr;
    ui::Column *hosts_list_col_ = nullptr;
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
    ui::Label *host_err_lbl_ = nullptr;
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
                                                    tr("settings.dev.keymap_applied"),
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
            it.setting_id = "input.repeat";
            it.page_id = "devices";
            it.icon = "sliders";
            it.title_en = "Keyboard Repeat Rate & Delay";
            it.title_es = "Velocidad y retardo de repetición";
            it.desc_en = "Tune key repeat speed (cps) and initial delay (ms)";
            it.desc_es = "Ajustar velocidad (cps) y espera inicial de repetición (ms)";
            it.category_en = "Devices & Input";
            it.category_es = "Dispositivos y entrada";
            it.keywords = "repeat rate delay keyboard typing speed repeticion retardo teclado";
            it.value_provider = [this]() {
                const ConfigStore *cfg = (ctx_ && ctx_->config) ? ctx_->config : search_config();
                InputSettingsState st = load_input_state(cfg);
                return ui::String::format("%d cps / %d ms", st.repeat_rate_cps, st.repeat_delay_ms);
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
            it.desc_en = "Detected keyboards, mice, and touchpads from sysfs";
            it.desc_es = "Teclados, ratones y paneles táctiles detectados";
            it.category_en = "Devices & Input";
            it.category_es = "Dispositivos y entrada";
            it.keywords = "input event mouse touchpad lsinput";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "input.usb";
            it.page_id = "devices";
            it.icon = "folder";
            it.title_en = "Removable USB Drives";
            it.title_es = "Unidades USB extraíbles";
            it.desc_en = "View and safely eject removable storage mounted under /media";
            it.desc_es = "Ver y expulsar unidades extraíbles montadas en /media";
            it.category_en = "Devices & Input";
            it.category_es = "Dispositivos y entrada";
            it.keywords = "usb drive removable storage media eject expulsar pendrive";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "input.modules";
            it.page_id = "devices";
            it.icon = "info";
            it.title_en = "Loaded Kernel Modules";
            it.title_es = "Módulos del kernel cargados";
            it.desc_en = "Inspect live Linux kernel drivers from /proc/modules";
            it.desc_es = "Ver controladores del kernel cargados en /proc/modules";
            it.category_en = "Devices & Input";
            it.category_es = "Dispositivos y entrada";
            it.keywords = "kernel modules drivers lsmod /proc/modules modulos controladores";
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "input.keymap") == 0) return keymap_card_;
        if (strcmp(setting_id, "input.repeat") == 0) return repeat_rate_card_;
        if (strcmp(setting_id, "input.devices") == 0) return devices_exp_;
        if (strcmp(setting_id, "input.usb") == 0) return usb_exp_;
        if (strcmp(setting_id, "input.modules") == 0) return modules_exp_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "input.keymap") == 0 && keymap_card_) {
            keymap_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "input.repeat") == 0 && repeat_rate_card_) {
            repeat_rate_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "input.devices") == 0 && devices_exp_) {
            devices_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "input.usb") == 0 && usb_exp_) {
            usb_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "input.modules") == 0 && modules_exp_) {
            modules_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_kbd_) return;
        sec_kbd_->set_title(tr("settings.dev.keyboard_typing"));
        keymap_card_->set_title(tr("settings.dev.keyboard_layout"));
        keymap_card_->set_subtitle(tr("settings.dev.usr_share_keymaps_etc_keymap_loadkey"));
        repeat_rate_card_->set_title(tr("settings.dev.repeat_rate"));
        repeat_rate_card_->set_subtitle(tr("settings.dev.characters_per_second_while_holding"));
        repeat_delay_card_->set_title(tr("settings.dev.repeat_delay"));
        repeat_delay_card_->set_subtitle(tr("settings.dev.wait_before_key_repeat_begins_ms"));
        test_card_->set_title(tr("settings.dev.live_typing_test"));
        test_card_->set_subtitle(tr("settings.dev.verify_characters_and_repeat_respons"));
        if (typing_box_) {
            typing_box_->set_placeholder(tr("settings.dev.type_here_to_test"));
        }
        sec_hw_->set_title(tr("settings.dev.connected_hardware_kernel_modules"));
        devices_exp_->set_title(tr("settings.dev.input_devices_evdev"));
        devices_exp_->set_subtitle(tr("settings.dev.classified_from_sys_class_input_even"));
        usb_exp_->set_title(tr("settings.dev.removable_usb_drives"));
        usb_exp_->set_subtitle(tr("settings.dev.auto_mounted_under_media"));
        modules_exp_->set_title(tr("settings.dev.loaded_kernel_modules"));
        modules_exp_->set_subtitle(tr("settings.dev.live_list_from_proc_modules"));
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
            auto *lbl = new ui::Label(tr("settings.dev.no_sysfs_input_event_nodes_readable"),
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
        if (devs.size() > limit) {
            ui::String trunc = ui::String::format(
                tr("settings.dev.showing_zu_of_zu_input_devices"),
                limit, devs.size());
            auto *tlbl = new ui::Label(trunc.c_str(), ui::TextStyle::Caption);
            tlbl->set_secondary(true);
            devices_exp_->body()->add_child(tlbl);
        }
    }

    void populate_usb() {
        if (!usb_exp_) return;
        usb_exp_->body()->clear_children();
        StorageSummary st = collect_storage_info();
        usb_exp_->set_summary_pill(ui::String::format("%d", st.removable_count).c_str(),
                                   st.removable_count > 0 ? PillTone::Accent : PillTone::Neutral);
        if (st.removable_count == 0) {
            auto *lbl = new ui::Label(tr("settings.dev.no_removable_usb_drives_mounted_in_m"),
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
            auto *ej = new ui::Button(tr("settings.sys.eject"), ui::ButtonVariant::Standard);
            ej->on_click = [this, ej, mp]() {
                ui::String err;
                if (eject_removable_mount(mp.c_str(), ctx_ ? ctx_->config : nullptr,
                                          StoragePaths(), true, &err)) {
                    ej->set_enabled(false);
                    ej->set_label(tr("settings.sys.ejected"));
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
            auto *lbl = new ui::Label(tr("settings.dev.no_loadable_kernel_modules_active"),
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
        if (mods.size() > limit) {
            ui::String trunc = ui::String::format(
                tr("settings.dev.showing_zu_of_zu_loaded_modules"),
                limit, mods.size());
            auto *tlbl = new ui::Label(trunc.c_str(), ui::TextStyle::Caption);
            tlbl->set_secondary(true);
            modules_exp_->body()->add_child(tlbl);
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
                ctx_->show_toast(on ? tr("settings.dev.do_not_disturb_enabled")
                                    : tr("settings.dev.do_not_disturb_disabled"),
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
                tr("settings.common.app_title"),
                tr("settings.dev.test_desktop_notification_from_apps"),
                cfg, AppsNotifyPaths(), &resp);
            on_refresh();
            if (ctx_ && ctx_->show_toast) {
                ctx_->show_toast(
                    ok ? tr("settings.dev.notification_sent_to_desktop")
                       : (resp.empty()
                              ? tr("settings.dev.notify_sock_offline_desktop_shell_in")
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
                ctx_->show_toast(ok ? tr("settings.dev.cleared_desktop_notifications")
                                    : (resp.empty()
                                           ? tr("settings.dev.notify_sock_offline")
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
                notify_pill_->set_text(tr("settings.apps.offline"));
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
                a.pinned ? tr("settings.dev.unpin") : tr("settings.dev.pin"),
                a.pinned ? ui::ButtonVariant::Accent : ui::ButtonVariant::Standard);
            pin_btn->on_click = [this, pin_btn, id_copy, row_idx]() {
                if (row_idx >= app_pins_.size()) return;
                bool next_pin = !app_pins_[row_idx];
                if (set_app_taskbar_pinned(id_copy.c_str(), next_pin,
                                           ctx_ ? ctx_->config : nullptr)) {
                    app_pins_[row_idx] = next_pin;
                    pin_btn->set_variant(next_pin ? ui::ButtonVariant::Accent
                                                  : ui::ButtonVariant::Standard);
                    pin_btn->set_label(next_pin ? tr("settings.dev.unpin")
                                                : tr("settings.dev.pin"));
                }
            };

            auto *desk_btn = new ui::Button(
                a.desktop_icon ? tr("settings.dev.desktop_on")
                               : tr("settings.dev.desktop_off"),
                ui::ButtonVariant::Standard);
            desk_btn->on_click = [this, desk_btn, id_copy, row_idx]() {
                if (row_idx >= app_desk_.size()) return;
                bool next_desk = !app_desk_[row_idx];
                if (set_app_desktop_icon(id_copy.c_str(), next_desk,
                                         ctx_ ? ctx_->config : nullptr)) {
                    app_desk_[row_idx] = next_desk;
                    desk_btn->set_label(next_desk ? tr("settings.dev.desktop_on")
                                                  : tr("settings.dev.desktop_off"));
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
            row->set_gap(8);
            row->add_child(new ui::Label(assocs[i].target.c_str(), ui::TextStyle::Caption));

            if (!apps.empty()) {
                auto *combo = new ui::ComboBox();
                combo->set_fixed_width(188);
                int32_t sel_idx = 0;
                for (size_t aidx = 0; aidx < apps.size(); aidx++) {
                    const char *aname = (strcmp(lang, "es") == 0 && !apps[aidx].name_es.empty())
                                            ? apps[aidx].name_es.c_str()
                                            : apps[aidx].name.c_str();
                    combo->add_item(aname);
                    if (apps[aidx].id == assocs[i].app_id) {
                        sel_idx = static_cast<int32_t>(aidx);
                    }
                }
                combo->set_selected_index(sel_idx);
                ui::String target_copy = assocs[i].target;
                ui::Vec<ui::String> app_ids;
                for (size_t aidx = 0; aidx < apps.size(); aidx++) {
                    app_ids.push_back(apps[aidx].id);
                }
                combo->on_change = [this, target_copy, app_ids](int32_t idx) {
                    if (idx < 0 || static_cast<size_t>(idx) >= app_ids.size()) return;
                    const char *chosen_id = app_ids[static_cast<size_t>(idx)].c_str();
                    bool ok = set_mime_default_app(target_copy.c_str(), chosen_id,
                                                   ctx_ ? ctx_->config : nullptr);
                    if (ctx_ && ctx_->show_toast) {
                        ui::String msg = ui::String::format(
                            "%s -> %s", target_copy.c_str(), chosen_id);
                        ctx_->show_toast(
                            ok ? msg.c_str()
                               : tr("settings.dev.failed_to_update_association"),
                            !ok, nullptr);
                    }
                };
                row->add_child(combo);
            } else {
                row->add_child(
                    new StatusPill(assocs[i].app_name.c_str(), PillTone::Accent, false, false));
            }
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
            it.title_en = "Installed Apps & Pins";
            it.title_es = "Apps instaladas y pines";
            it.desc_en = "Pin apps to taskbar and toggle desktop icons";
            it.desc_es = "Fijar apps en la barra e iconos de escritorio";
            it.category_en = "Apps & Notifications";
            it.category_es = "Aplicaciones y notificaciones";
            it.keywords = "apps installed taskbar pin desktop icon aplicaciones";
            index.add(ui::move(it));
        }
        {
            SearchItem it;
            it.setting_id = "apps.associations";
            it.page_id = "apps";
            it.icon = "file";
            it.title_en = "Default File & MIME Handlers";
            it.title_es = "Asociaciones de archivo y MIME";
            it.desc_en = "Choose default applications for MIME types and file extensions";
            it.desc_es = "Elegir aplicaciones predeterminadas para MIME y extensiones";
            it.category_en = "Apps & Notifications";
            it.category_es = "Aplicaciones y notificaciones";
            it.keywords = "mime file associations default app handler extension asociaciones";
            index.add(ui::move(it));
        }
    }

    ui::Widget *find_setting_widget(const char *setting_id) override {
        if (!setting_id) return nullptr;
        if (strcmp(setting_id, "apps.notifications") == 0) return dnd_card_;
        if (strcmp(setting_id, "apps.installed") == 0) return apps_exp_;
        if (strcmp(setting_id, "apps.associations") == 0) return assoc_exp_;
        return nullptr;
    }

    void set_setting_highlight(const char *setting_id, float strength) override {
        if (!setting_id) return;
        if (strcmp(setting_id, "apps.notifications") == 0 && dnd_card_) {
            dnd_card_->set_highlight(strength);
        } else if (strcmp(setting_id, "apps.installed") == 0 && apps_exp_) {
            apps_exp_->set_highlight(strength);
        } else if (strcmp(setting_id, "apps.associations") == 0 && assoc_exp_) {
            assoc_exp_->set_highlight(strength);
        }
    }

    void refresh_locale() override {
        if (!sec_notify_) return;
        sec_notify_->set_title(tr("settings.dev.notifications"));
        dnd_card_->set_title(tr("settings.dev.do_not_disturb"));
        dnd_card_->set_subtitle(
            tr("settings.dev.silence_non_critical_desktop_popups"));
        notify_ctl_card_->set_title(tr("settings.dev.notification_center_notify_sock"));
        notify_ctl_card_->set_subtitle(
            tr("settings.dev.send_a_live_test_notification_or_cle"));
        if (test_toast_btn_) test_toast_btn_->set_label(tr("settings.dev.test_alert"));
        if (clear_notify_btn_) clear_notify_btn_->set_label(tr("settings.dev.clear_all"));

        sec_apps_->set_title(tr("settings.dev.apps_file_associations"));
        apps_exp_->set_title(tr("settings.dev.registered_applications_app"));
        apps_exp_->set_subtitle(
            tr("settings.dev.manage_taskbar_pins_and_desktop_icon"));
        assoc_exp_->set_title(tr("settings.dev.default_file_mime_handlers"));
        assoc_exp_->set_subtitle(
            tr("settings.dev.resolved_from_app_descriptors_and_co"));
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
