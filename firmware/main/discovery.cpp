// SPDX-License-Identifier: GPL-3.0-or-later
#include "discovery.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>

#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "json_guard.h"
#include "lwip/sockets.h"
#include "mdns.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "discover";
constexpr uint16_t kMoonrakerPort = 7125;
constexpr int kMdnsMoonrakerMs = 2500;
constexpr int kMdnsHttpMs = 1500;
constexpr size_t kMaxHttpProbes = 10;
// Probes in flight at once. Each needs a socket (shared with the web server, which a phone on
// the setup page is using at the same time) and an entry in lwIP's 10-entry ARP table, where a
// wider window would evict the printer's and the gateway's entries.
constexpr int kWindow = 4;
// How long a probe waits for a connection. Printers on WiFi doze between packets and can
// take several hundred milliseconds to answer the address lookup.
constexpr int kProbeMs = 900;
constexpr uint32_t kMaxHosts = 254;
constexpr int kInfoTimeoutMs = 2000;
constexpr int64_t kRescanGapUs = 5 * 1000 * 1000;

struct JsonDeleter {
    void operator()(cJSON* j) const { cJSON_Delete(j); }
};
using Json = std::unique_ptr<cJSON, JsonDeleter>;

std::mutex g_mu;
DiscoveryState g_state;
int64_t g_last_end_us = 0;
TaskHandle_t g_task = nullptr;
std::atomic<bool> g_cancel{false};  // discovery_cancel(): end the current scan early

void add_or_update(const Printer& p) {
    std::lock_guard<std::mutex> l(g_mu);
    for (Printer& q : g_state.printers) {
        if (q.host != p.host) continue;
        if (!p.hostname.empty()) {
            q.hostname = p.hostname;
            q.name = p.name;
        }
        return;
    }
    g_state.printers.push_back(p);
}

bool first_ipv4(const mdns_result_t* r, std::string* out) {
    for (const mdns_ip_addr_t* a = r->addr; a; a = a->next) {
        if (a->addr.type != ESP_IPADDR_TYPE_V4) continue;
        char ip[16];
        snprintf(ip, sizeof ip, IPSTR, IP2STR(&a->addr.u_addr.ip4));
        *out = ip;
        return true;
    }
    return false;
}

std::string ip_string(uint32_t host_order) {
    esp_ip4_addr_t a;
    a.addr = htonl(host_order);
    char s[16];
    snprintf(s, sizeof s, IPSTR, IP2STR(&a));
    return s;
}

// Closing with a zero linger sends a reset, so a probe leaves no TIME_WAIT state on either end.
void close_now(int fd) {
    linger l = {1, 0};
    setsockopt(fd, SOL_SOCKET, SO_LINGER, &l, sizeof l);
    close(fd);
}

// Moonraker's name for the host it runs on, from /printer/info; empty if it doesn't answer.
std::string moonraker_hostname(const std::string& ip, uint16_t port) {
    char url[64];
    snprintf(url, sizeof url, "http://%s:%u/printer/info", ip.c_str(), static_cast<unsigned>(port));
    esp_http_client_config_t cfg = {};
    cfg.url = url;
    cfg.timeout_ms = kInfoTimeoutMs;
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return "";
    std::string out;
    if (esp_http_client_open(c, 0) == ESP_OK && esp_http_client_fetch_headers(c) >= 0 &&
        esp_http_client_get_status_code(c) == 200) {
        std::string body;
        char buf[256];
        int n;
        while (body.size() < 4096 && (n = esp_http_client_read(c, buf, sizeof buf)) > 0) body.append(buf, n);
        Json j(json_depth_ok(body.c_str(), body.size()) ? cJSON_Parse(body.c_str()) : nullptr);
        const cJSON* result = j ? cJSON_GetObjectItemCaseSensitive(j.get(), "result") : nullptr;
        const cJSON* host = result ? cJSON_GetObjectItemCaseSensitive(result, "hostname") : nullptr;
        if (cJSON_IsString(host)) out = host->valuestring;
    }
    esp_http_client_cleanup(c);
    return out;
}

// One connection attempt to port 7125 on every other address of the subnet, kWindow in
// flight at a time, each given kProbeMs. A network larger than a /24 (some mesh routers hand
// out a /22 or wider) is swept around the /24 holding this unit, where printers on the same
// router usually are. Returns the addresses that accepted.
std::vector<std::string> sweep(uint32_t ip, uint32_t mask) {
    std::vector<std::string> open;
    if (~mask > kMaxHosts + 1) mask = 0xFFFFFF00u;
    const uint32_t net = ip & mask, span = ~mask;
    if (span < 2) return open;
    {
        std::lock_guard<std::mutex> l(g_mu);
        g_state.total = span - 1;
        g_state.probed = 0;
    }
    struct Probe {
        int fd;
        uint32_t addr;
        int64_t deadline;
    };
    std::vector<Probe> live;
    uint32_t next = 1;
    unsigned probed = 0, connected = 0, refused = 0, expired = 0, starved = 0;
    const int64_t t0 = esp_timer_get_time();
    while ((next < span && !g_cancel) || !live.empty()) {
        // Fill the window. A failed socket() leaves `next` where it is, so the address waits.
        while (next < span && !g_cancel && static_cast<int>(live.size()) < kWindow) {
            const uint32_t a = net | next;
            if (a == ip) {
                next++;
                continue;
            }
            const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
            if (fd < 0) {
                starved++;
                break;
            }
            next++;
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
            sockaddr_in sa = {};
            sa.sin_family = AF_INET;
            sa.sin_port = htons(kMoonrakerPort);
            sa.sin_addr.s_addr = htonl(a);
            if (connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof sa) != 0 && errno != EINPROGRESS) {
                close_now(fd);
                probed++;
                refused++;
                continue;
            }
            live.push_back({fd, a, esp_timer_get_time() + kProbeMs * 1000});
        }
        if (live.empty()) {
            vTaskDelay(pdMS_TO_TICKS(50));  // out of sockets with nothing in flight: wait for some
            continue;
        }
        int64_t soonest = live.front().deadline;
        fd_set w;
        FD_ZERO(&w);
        int maxfd = -1;
        for (const Probe& p : live) {
            FD_SET(p.fd, &w);
            maxfd = std::max(maxfd, p.fd);
            soonest = std::min(soonest, p.deadline);
        }
        const int64_t wait = std::max<int64_t>(0, soonest - esp_timer_get_time());
        timeval tv = {static_cast<time_t>(wait / 1000000), static_cast<suseconds_t>(wait % 1000000)};
        const int ready = select(maxfd + 1, nullptr, &w, nullptr, &tv);
        const int64_t now = esp_timer_get_time();
        for (size_t i = 0; i < live.size();) {
            const Probe& p = live[i];
            const bool writable = ready > 0 && FD_ISSET(p.fd, &w);
            if (!writable && now < p.deadline) {
                i++;
                continue;
            }
            if (writable) {
                int err = 0;
                socklen_t len = sizeof err;
                if (getsockopt(p.fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) {
                    connected++;
                    open.push_back(ip_string(p.addr));
                    Printer found;
                    found.host = open.back();
                    found.name = found.host;
                    found.source = "scan";
                    add_or_update(found);
                } else {
                    refused++;
                }
            } else {
                expired++;
            }
            close_now(p.fd);
            probed++;
            live[i] = live.back();
            live.pop_back();
        }
        {
            std::lock_guard<std::mutex> l(g_mu);
            g_state.probed = probed;
        }
    }
    ESP_LOGI(kTag, "swept %u addresses in %lld ms: %u open, %u refused, %u no answer, %u socket waits", probed,
             static_cast<long long>((esp_timer_get_time() - t0) / 1000), connected, refused, expired, starved);
    return open;
}

void mdns_pass(const std::string& self) {
    mdns_result_t* res = nullptr;
    if (mdns_query_ptr("_moonraker", "_tcp", kMdnsMoonrakerMs, 16, &res) == ESP_OK) {
        for (const mdns_result_t* r = res; r; r = r->next) {
            Printer p;
            if (!first_ipv4(r, &p.host)) continue;
            p.hostname = r->hostname ? r->hostname : "";
            p.name = r->instance_name ? r->instance_name : (r->hostname ? r->hostname : p.host);
            p.port = r->port ? r->port : kMoonrakerPort;
            p.source = "moonraker";
            add_or_update(p);
        }
        mdns_query_results_free(res);
    }
    res = nullptr;
    if (mdns_query_ptr("_http", "_tcp", kMdnsHttpMs, 32, &res) == ESP_OK) {
        size_t probes = 0;
        for (const mdns_result_t* r = res; r && probes < kMaxHttpProbes; r = r->next) {
            Printer p;
            if (!first_ipv4(r, &p.host) || p.host == self) continue;
            probes++;
            if (moonraker_hostname(p.host, kMoonrakerPort).empty()) continue;
            p.hostname = r->hostname ? r->hostname : "";
            p.name = p.hostname.empty() ? p.host : p.hostname;
            p.source = "http";
            add_or_update(p);
        }
        mdns_query_results_free(res);
    }
}

void scan() {
    esp_netif_t* nif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info = {};
    if (!nif || esp_netif_get_ip_info(nif, &info) != ESP_OK || info.ip.addr == 0) return;
    const std::string self = ip_string(ntohl(info.ip.addr));
    mdns_pass(self);
    for (const std::string& host : sweep(ntohl(info.ip.addr), ntohl(info.netmask.addr))) {
        if (g_cancel) break;
        Printer p;
        p.host = host;
        p.hostname = moonraker_hostname(host, kMoonrakerPort);
        p.name = p.hostname.empty() ? host : p.hostname;
        p.source = "scan";
        add_or_update(p);
    }
}

bool station_has_ip() {
    esp_netif_t* nif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info = {};
    return nif && esp_netif_get_ip_info(nif, &info) == ESP_OK && info.ip.addr != 0;
}

void task(void*) {
    bool first = true;
    for (;;) {
        int passes = 1;
        if (first) {
            while (!station_has_ip()) vTaskDelay(pdMS_TO_TICKS(1000));
            vTaskDelay(pdMS_TO_TICKS(3000));  // let the Moonraker connection and SNTP go first
            first = false;
            // A single sweep misses the odd host that is slow to answer; results accumulate,
            // so a second pass fills the list before anyone opens the settings page.
            passes = 2;
        } else {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            if (!station_has_ip()) {
                std::lock_guard<std::mutex> l(g_mu);
                g_state.scanning = false;  // discovery_request set it
                continue;
            }
        }
        {
            std::lock_guard<std::mutex> l(g_mu);
            g_state.scanning = true;
        }
        g_cancel = false;
        for (int i = 0; i < passes && !g_cancel; i++) scan();
        ulTaskNotifyTake(pdTRUE, 0);  // a request made during these passes is answered by them
        std::lock_guard<std::mutex> l(g_mu);
        g_state.scanning = false;
        g_last_end_us = esp_timer_get_time();
    }
}

}  // namespace

void discovery_start() {
    if (g_task) return;
    if (xTaskCreatePinnedToCore(task, "discover", 8192, nullptr, 3, &g_task, 0) != pdPASS) {
        ESP_LOGE(kTag, "task create failed");
        g_task = nullptr;
    }
}

void discovery_request() {
    if (!g_task) return;
    {
        std::lock_guard<std::mutex> l(g_mu);
        if (g_state.scanning || (g_last_end_us && esp_timer_get_time() - g_last_end_us < kRescanGapUs)) return;
        // Reported at once, so a page that asked does not read "not scanning" before the task wakes.
        g_state.scanning = true;
    }
    xTaskNotifyGive(g_task);
}

void discovery_cancel() { g_cancel = true; }

DiscoveryState discovery_state() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_state;
}

}  // namespace knomi::hw
