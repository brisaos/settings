#include "pages/stage4_pages.hpp"

#include "backend/network.hpp"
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
            fw_exp_->set_summary_pill(ok ? loc_str("nftables", "nftables")
                                         : loc_str("Host", "Host"),
                                      ok ? PillTone::Success : PillTone::Neutral);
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
        ui::String res;
        bool ok = run_network_diagnostic(kind, diag_input_->text().c_str(), NetworkPaths(), &res);
        diag_out_lbl_->set_text(res.c_str());
        diag_out_lbl_->set_visible(true);
        diag_out_lbl_->invalidate_layout();
        if (ctx_ && ctx_->show_toast) {
            ctx_->show_toast(ok ? loc_str("Diagnostic succeeded", "Diagnóstico exitoso")
                                : loc_str("Diagnostic failed", "Falló el diagnóstico"),
                             !ok, nullptr);
        }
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
};

} // namespace

void register_stage4_pages(PageRegistry &registry) {
    registry.register_page(new NetworkPage());
}

} // namespace settings
