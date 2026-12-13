#ifndef BRISA_SETTINGS_BACKEND_NETWORK_HPP
#define BRISA_SETTINGS_BACKEND_NETWORK_HPP

#include "base.hpp"
#include "config_store.hpp"
#include "loop.hpp"

#include <stdint.h>
#include <sys/types.h>

namespace settings {

enum class DiagnosticKind : uint8_t {
    Ping = 0,
    Dns = 1,
};

struct NetIfaceInfo {
    ui::String name;
    ui::String type;
    ui::String state;
    ui::String mac;
    ui::String ip_cidr;
    ui::String gateway;
    ui::String dns;
    uint32_t mtu = 1500;
    bool is_loopback = false;
    bool admin_up = false;
    bool carrier = false;
    bool online = false;
    bool has_lease = false;
    ui::String lease_server;
    uint32_t lease_secs = 0;
};

struct HostEntry {
    ui::String ip;
    ui::String names;
};

struct NetworkPaths {
    const char *ctl_sock = "/run/net/ctl";
    const char *run_net_dir = "/run/net";
    const char *run_dir = "/run";
    const char *sys_net_dir = "/sys/class/net";
    const char *resolv_path = "/etc/resolv.conf";
    const char *run_resolv_path = "/run/resolv.conf";
    const char *hosts_path = "/etc/hosts";
    const char *fwctl_bin = "/sbin/fwctl";
    const char *ping_bin = "/bin/ping";
    const char *nslookup_bin = "/bin/nslookup";
};

struct NetworkSnapshot {
    bool daemon_reachable = false;
    bool online = false;
    ui::Vec<NetIfaceInfo> ifaces;
    ui::Vec<ui::String> nameservers;
    ui::Vec<HostEntry> hosts;
    ui::String firewall_status;
    bool firewall_active = false;
};

/* Collects interfaces, DHCP leases, DNS resolvers, /etc/hosts, and firewall status. */
NetworkSnapshot collect_network_info(const ConfigStore *cfg = nullptr,
                                     const NetworkPaths &paths = NetworkPaths(),
                                     bool query_fw = true);

/* Sends UP/DOWN/RENEW command to /run/net/ctl (blocked safely when sandboxed). */
bool send_net_control(const char *cmd, const char *iface, const ConfigStore *cfg = nullptr,
                      const NetworkPaths &paths = NetworkPaths(), bool live_exec = true,
                      ui::String *out_msg = nullptr);

/* Appends/removes /etc/hosts entries or updates /etc/resolv.conf nameservers (sandbox-aware). */
bool add_hosts_entry(const char *ip, const char *names, ConfigStore *cfg = nullptr,
                     const NetworkPaths &paths = NetworkPaths(), ui::String *out_err = nullptr);
bool remove_hosts_entry(const char *ip, const char *names, ConfigStore *cfg = nullptr,
                        const NetworkPaths &paths = NetworkPaths(), ui::String *out_err = nullptr);
bool save_resolv_nameservers(const ui::Vec<ui::String> &servers, ConfigStore *cfg = nullptr,
                             const NetworkPaths &paths = NetworkPaths(),
                             ui::String *out_err = nullptr);
bool restore_dhcp_dns(ConfigStore *cfg = nullptr, const NetworkPaths &paths = NetworkPaths(),
                      ui::String *out_err = nullptr);
bool is_manual_dns_active(const ConfigStore *cfg = nullptr,
                          const NetworkPaths &paths = NetworkPaths());

/* Runs fwctl status|apply|flush (apply/flush disabled safely when sandboxed). */
bool run_firewall_action(const char *action, const ConfigStore *cfg = nullptr,
                         const NetworkPaths &paths = NetworkPaths(), bool live_exec = true,
                         ui::String *out_text = nullptr);

/* Runs 1-click Ping or DNS diagnostic and returns captured output. */
bool run_network_diagnostic(DiagnosticKind kind, const char *target,
                            const NetworkPaths &paths = NetworkPaths(),
                            ui::String *out_text = nullptr);

/* Non-blocking EventLoop state for running Ping/DNS diagnostics without freezing the UI. */
struct AsyncNetworkDiagTask {
    pid_t pid = -1;
    int pipe_fd = -1;
    uint64_t fd_watch = 0;
    uint64_t timeout_id = 0;
    DiagnosticKind kind = DiagnosticKind::Ping;
    ui::String target;
    ui::String output;
    ui::EventLoop *loop = nullptr;
    ui::Callback<void(bool ok, const ui::String &output)> on_done;
};

bool start_network_diagnostic_async(DiagnosticKind kind, const char *target, ui::EventLoop *loop,
                                    AsyncNetworkDiagTask *task,
                                    ui::Callback<void(bool ok, const ui::String &output)> on_done,
                                    const NetworkPaths &paths = NetworkPaths());
void cancel_network_diagnostic(AsyncNetworkDiagTask *task);

} // namespace settings

#endif
