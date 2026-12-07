// SPDX-License-Identifier: GPL-3.0-or-later
#include "net.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>

#include "captive_dns.h"
#include "boot_guard.h"
#include "diagnostics.h"
#include "display.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "dhcpserver/dhcpserver.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "nvs.h"
#include "lis2dw12.h"
#include "setup_qr.h"
#include "palette_store.h"
#include "settings_store.h"
#include "web_theme.h"
#include "updater.h"
#include "web_settings.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "net";
constexpr const char* kNvsNs = "knomi";
constexpr int kStaAttempts = 8;
constexpr int kMaxRecvTimeouts = 3;  // each is recv_wait_timeout (30 s)

std::mutex g_mu;
std::string g_status = "connecting";
std::string g_ap_name;
std::string g_report;
int g_sta_failures = 0;
bool g_ap_mode = false;
std::atomic<int> g_ap_clients{0};
bool g_safe_mode = false;
// Setup-flow join attempt made while the access point is up: "idle", "joining", "failed", "ok".
std::string g_join = "idle";
std::string g_join_ssid;  // the network the setup page is joining
std::string g_sta_ip;

void set_status(const std::string& s) {
    std::lock_guard<std::mutex> l(g_mu);
    g_status = s;
}

void start_ap();
void restart_soon(Restart kind);

// The unit had WiFi credentials when it fell back to the setup access point, so it keeps
// trying them: a router that boots slower than the KNOMI must not strand it in AP mode.
constexpr int64_t kFallbackRetryUs = 45 * 1000 * 1000;
bool g_had_creds = false;
esp_timer_handle_t g_retry_timer = nullptr;

void schedule_station_retry() {
    if (!g_had_creds) return;
    if (!g_retry_timer) {
        esp_timer_create_args_t args = {};
        args.callback = [](void*) { esp_wifi_connect(); };
        args.name = "sta_retry";
        if (esp_timer_create(&args, &g_retry_timer) != ESP_OK) return;
    }
    esp_timer_stop(g_retry_timer);
    esp_timer_start_once(g_retry_timer, kFallbackRetryUs);
}

void on_event(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        g_ap_clients++;
        ESP_LOGI(kTag, "a device joined the setup network");
    }
    if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED && g_ap_clients > 0) g_ap_clients--;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (g_ap_mode) {
            // net_join() disconnects an attempt still in flight before starting the next. That
            // leave, and the late failure of an attempt at a different network (the old
            // credentials), are not the new join failing.
            const auto* dis = static_cast<wifi_event_sta_disconnected_t*>(data);
            if (dis && dis->reason == WIFI_REASON_ASSOC_LEAVE) return;
            std::lock_guard<std::mutex> l(g_mu);
            g_sta_ip.clear();
            const std::string ssid = dis ? std::string(reinterpret_cast<const char*>(dis->ssid), dis->ssid_len) : "";
            if (g_join == "joining" && ssid == g_join_ssid) g_join = "failed";
            if (g_join == "idle") schedule_station_retry();
            return;
        }
        if (++g_sta_failures >= kStaAttempts) {
            ESP_LOGW(kTag, "station failed %d times; opening the setup access point", g_sta_failures);
            start_ap();
            return;
        }
        set_status("connecting");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        auto* ev = static_cast<ip_event_got_ip_t*>(data);
        char ip[20];
        snprintf(ip, sizeof ip, IPSTR, IP2STR(&ev->ip_info.ip));
        g_sta_failures = 0;
        bool setup_idle;
        {
            std::lock_guard<std::mutex> l(g_mu);
            g_sta_ip = ip;
            if (g_join == "joining" || g_join == "failed") g_join = "ok";  // an address means it worked
            setup_idle = g_join == "idle";
        }
        if (g_ap_mode && g_had_creds && setup_idle) {
            // The network came back while the setup access point was up: restart into
            // plain station mode rather than tearing the access point down by hand.
            ESP_LOGI(kTag, "station rejoined; leaving the setup access point");
            restart_soon(Restart::Automatic);
        }
        set_status(ip);
        ESP_LOGI(kTag, "got ip %s", ip);
    }
}

// Puts the setup access point at kSetupIp (see setup_qr.h for why it is not a private
// address) and hands joining devices that address as both gateway and DNS server, so every
// name they look up lands on the captive DNS and every web request on the redirect to /setup.
// The DHCP server only sends the gateway option while the interface's gateway is set.
void announce_portal() {
    if (g_safe_mode) return;
    esp_netif_t* nif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!nif) return;
    esp_netif_dhcps_stop(nif);
    esp_netif_ip_info_t ip = {};
    ip.ip.addr = htonl(kSetupIpHostOrder);
    ip.gw.addr = htonl(kSetupIpHostOrder);
    ip.netmask.addr = htonl(0xFFFFFF00u);
    esp_netif_set_ip_info(nif, &ip);
    esp_netif_dns_info_t dns = {};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4.addr = htonl(kSetupIpHostOrder);
    esp_netif_set_dns_info(nif, ESP_NETIF_DNS_MAIN, &dns);
    dhcps_offer_t offer = OFFER_DNS;
    esp_netif_dhcps_option(nif, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof offer);
    const esp_err_t dr = esp_netif_dhcps_start(nif);
    if (dr != ESP_OK) ESP_LOGW(kTag, "DHCP server restart failed: %s", esp_err_to_name(dr));
}

void start_ap() {
    g_ap_mode = true;
    wifi_config_t ap = {};
    std::snprintf(reinterpret_cast<char*>(ap.ap.ssid), sizeof ap.ap.ssid, "%s", g_ap_name.c_str());
    ap.ap.ssid_len = static_cast<uint8_t>(g_ap_name.size());
    ap.ap.channel = 1;
    ap.ap.max_connection = 2;
    ap.ap.authmode = WIFI_AUTH_OPEN;
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    announce_portal();
    set_status("AP " + g_ap_name + " (" + kSetupIp + ")");
    if (!g_safe_mode) captive_dns_start();
    schedule_station_retry();
    ESP_LOGI(kTag, "access point %s up", g_ap_name.c_str());
}

bool load_our_creds(wifi_config_t* sta) {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READONLY, &h) != ESP_OK) return false;
    size_t n1 = sizeof sta->sta.ssid, n2 = sizeof sta->sta.password;
    const bool ok = nvs_get_str(h, "ssid", reinterpret_cast<char*>(sta->sta.ssid), &n1) == ESP_OK &&
                    nvs_get_str(h, "pass", reinterpret_cast<char*>(sta->sta.password), &n2) == ESP_OK;
    nvs_close(h);
    return ok && sta->sta.ssid[0];
}

// ---- HTTP ----

// Self-contained (no shared CSS or scripts): safe mode serves this page and nothing else.
const char kPage[] = R"HTML(<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>helix-knomi status</title><style>
:root{--bg:#19191c;--card:#202023;--line:#36363c;--field:#27272b;--fg:#e8e8ec;--muted:#a3a3ab;
--accent:#3a7cc8;--accent-ink:#ffffff;--err:#d94848;--top:#1d1d20;--alt:#353539;--sel:#1e2c3d;--r:14px}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
a{color:var(--accent)}.top{border-bottom:1px solid var(--line);background:var(--top)}
.top .in{max-width:1040px;margin:0 auto;padding:12px 16px;display:flex;align-items:center;gap:12px;flex-wrap:wrap}
.brand{font-weight:650;font-size:1.05em;margin-right:auto}.tabs{display:flex;gap:4px}
.tabs a{color:var(--muted);text-decoration:none;padding:7px 12px;border-radius:999px;font-size:.92em}.tabs a.on{background:var(--field);color:var(--fg)}
.wrap{max-width:1040px;margin:0 auto;padding:18px 16px 40px}.grid{display:grid;gap:16px}
@media(min-width:780px){.grid{grid-template-columns:1fr 1fr}.span{grid-column:1/-1}}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:18px}
.card h2{margin:0 0 10px;font-size:.78em;letter-spacing:.09em;text-transform:uppercase;color:var(--muted);font-weight:600}
.kv{display:grid;grid-template-columns:auto 1fr;gap:6px 16px}.kv b{color:var(--muted);font-weight:500}
input,button{font:inherit;font-size:16px;width:100%;min-height:44px;padding:10px 12px;border-radius:10px;border:1px solid var(--line);
background:var(--field);color:inherit;margin:6px 0}button{background:var(--accent);color:var(--accent-ink);border:0;font-weight:650;cursor:pointer}
button.alt{background:var(--alt);color:var(--fg)}.msg{color:var(--muted);min-height:1.3em;margin:6px 0}
.chk{display:flex;align-items:center;gap:10px;color:var(--muted)}.chk input{width:20px;min-height:20px;margin:0}
details summary{cursor:pointer;color:var(--muted)}pre{white-space:pre-wrap;font-size:.75em;background:var(--bg);padding:10px;border-radius:10px;overflow:auto}
</style><link rel=stylesheet href=/theme.css></head><body>
<div class=top><div class=in><div class=brand style="display:flex;align-items:center;gap:10px"><svg width=30 height=30 viewBox="0 0 30 30" aria-hidden=true>
<circle cx=15 cy=15 r=11 fill=none style="stroke:var(--alt)" stroke-width=4 /><path d="M15 4a11 11 0 1 1-10.5 14.3" fill=none
style="stroke:var(--accent)" stroke-width=4 stroke-linecap=round /></svg>helix-knomi</div><nav class=tabs><a href=/settings>Settings</a>
<a href=/setup>Setup</a><a href=/?status class=on>Status</a><a href=/log>Log</a></nav></div></div>
<main class=wrap><div class=grid>
<section class=card><h2>This display</h2><div class=kv id=kv>Loading...</div></section>
<section class=card><h2>Install a firmware file</h2><input type=file id=f accept=.bin>
<button onclick=up()>Install this file</button><div id=p class=msg></div>
<button class=alt onclick="fetch('/api/restart',{method:'POST'}).then(()=>p.textContent='Restarting.')">Restart</button></section>
<section class="card span"><details><summary>Change WiFi</summary><form method=post action=/wifi>
<input name=ssid placeholder="Network name" autocapitalize=off><input name=pass id=wp type=password placeholder=Password autocapitalize=off>
<label class=chk><input type=checkbox onclick="wp.type=this.checked?'text':'password'">Show password</label>
<button>Save and restart</button></form></details></section>
<section class="card span"><details><summary>Diagnostics</summary><p><a href=/log>Live log</a> &middot; <a href=/api/coredump>Crash dump</a></p><pre id=s></pre></details></section>
</div></main>
<script>
const names={firmware:'Firmware',partition:'Slot',network:'Network',uptime:'Running for',reset:'Last restart'};
function dur(t){t=parseInt(t);const h=Math.floor(t/3600),m=Math.floor(t%3600/60);return h?h+'h '+m+'m':m+'m '+t%60+'s'}
fetch('/status').then(r=>r.text()).then(t=>{s.textContent=t;let h='';
for(const l of t.split('\n')){const m=l.match(/^(\w+)\s+(.*)$/);if(!m||!names[m[1]])continue;
const v=m[1]=='uptime'?dur(m[2]):m[2].replace(/&/g,'&amp;').replace(/</g,'&lt;');
h+='<b>'+names[m[1]]+'</b><span>'+v+'</span>'}kv.innerHTML=h||'No status'});
function up(){const x=f.files[0];if(!x)return;p.textContent='Uploading '+x.size+' bytes...';
fetch('/update',{method:'POST',body:x}).then(r=>r.text()).then(t=>p.textContent=t)
.catch(e=>p.textContent='Failed: '+e)}
</script></body></html>)HTML";

const char kPortalPage[] = R"HTML(<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>helix-knomi setup</title>
<meta http-equiv=refresh content="0;url=/setup"></head>
<body style="font:16px system-ui;background:#19191c;color:#e8e8ec;padding:1em">
<p>Opening setup... <a href=/setup style="color:#3a7cc8">tap here</a> if it doesn't open.</p></body></html>)HTML";

// The pages' colors: HelixScreen's active theme when the unit follows it, else its default.
esp_err_t get_theme_css(httpd_req_t* r) {
    const std::optional<Palette> pal = settings_current().colors == "helixscreen" ? load_palette() : std::nullopt;
    httpd_resp_set_type(r, "text/css");
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
    return httpd_resp_sendstr(r, web_theme_css(pal).c_str());
}

esp_err_t get_root(httpd_req_t* r) {
    // During setup the front door is the setup page. "/?status" still reaches this one.
    if (g_ap_mode && !g_safe_mode && httpd_req_get_url_query_len(r) == 0) {
        // A page, not a bare redirect: Android checks the gateway's own address and only
        // treats a real page there as a sign-in page.
        httpd_resp_set_type(r, "text/html");
        httpd_resp_set_hdr(r, "Cache-Control", "no-store");
        return httpd_resp_sendstr(r, kPortalPage);
    }
    httpd_resp_set_type(r, "text/html");
    const esp_err_t e = httpd_resp_send(r, kPage, HTTPD_RESP_USE_STRLEN);
    if (e == ESP_OK) boot_guard_note_page_served();
    return e;
}

const char* reset_reason_name(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_POWERON: return "power on";
        case ESP_RST_SW: return "restart (software)";
        case ESP_RST_PANIC: return "crash (panic)";
        case ESP_RST_INT_WDT: return "crash (interrupt watchdog)";
        case ESP_RST_TASK_WDT: return "crash (task watchdog)";
        case ESP_RST_WDT: return "crash (watchdog)";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_DEEPSLEEP: return "deep sleep";
        case ESP_RST_USB: return "USB reset";
        case ESP_RST_JTAG: return "JTAG reset";
        case ESP_RST_EXT: return "reset pin";
        default: return "other";
    }
}

esp_err_t get_status(httpd_req_t* r) {
    const esp_app_desc_t* app = esp_app_get_description();
    const esp_partition_t* run = esp_ota_get_running_partition();
    char body[512];
    std::string net, report;
    {
        std::lock_guard<std::mutex> l(g_mu);
        net = g_status;
        report = g_report;
    }
    snprintf(body, sizeof body,
             "firmware   %s %s\nbuilt      %s %s\npartition  %s (%s)\nnetwork    %s\nuptime     %llds\n"
             "reset      %s\nfps        %.1f\nheap       %u internal, %u psram\n",
             app->project_name, app->version, app->date, app->time, run ? run->label : "?", boot_guard_state().c_str(),
             net.c_str(),
             esp_timer_get_time() / 1000000, reset_reason_name(esp_reset_reason()), display_fps(),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    httpd_resp_set_type(r, "text/plain");
    esp_err_t e = httpd_resp_send_chunk(r, body, HTTPD_RESP_USE_STRLEN);
    if (e == ESP_OK && !report.empty()) e = httpd_resp_send_chunk(r, report.c_str(), report.size());
    if (e == ESP_OK) e = httpd_resp_send_chunk(r, nullptr, 0);
    if (e == ESP_OK) boot_guard_note_page_served();
    return e;
}

constexpr uint32_t kRestartDelayMs = 800;

void restart_soon(Restart kind) {
    const auto task = [](void* arg) {
        boot_guard_restart(kRestartDelayMs, static_cast<Restart>(reinterpret_cast<uintptr_t>(arg)));
    };
    void* arg = reinterpret_cast<void*>(static_cast<uintptr_t>(kind));
    if (xTaskCreate(task, "restart", 3072, arg, 5, nullptr) == pdPASS) return;
    // No memory for the task: restart from here, since nothing else will.
    ESP_LOGW(kTag, "no memory for the restart task; restarting from the caller");
    boot_guard_restart(kRestartDelayMs, kind);
}

esp_err_t post_api_restart(httpd_req_t* r) {
    httpd_resp_set_type(r, "application/json");
    httpd_resp_sendstr(r, "{\"restarting\":true}");
    restart_soon(Restart::Planned);
    return ESP_OK;
}

}  // namespace

void net_restart_soon(Restart kind) { restart_soon(kind); }

int net_recv(httpd_req_t* r, char* buf, size_t len) {
    for (int timeouts = 0;;) {
        const int n = httpd_req_recv(r, buf, len);
        if (n != HTTPD_SOCK_ERR_TIMEOUT) return n;
        if (++timeouts >= kMaxRecvTimeouts) {
            ESP_LOGW(kTag, "client stalled for %d receive timeouts; dropping the request", timeouts);
            return n;
        }
    }
}

namespace {

esp_err_t send_status(httpd_req_t* r, const char* status, const char* text) {
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "text/plain");
    return httpd_resp_sendstr(r, text);
}

// Raw body: the page's fetch() and `curl --data-binary @fw.bin http://ip/update`.
esp_err_t post_update(httpd_req_t* r) {
    const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
    if (!target) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "no OTA slot");
    if (r->content_len == 0) return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "empty upload");
    if (r->content_len > target->size) return send_status(r, "413 Payload Too Large", "the image does not fit the firmware slot");
    OtaLock lock;
    if (!lock) return send_status(r, "409 Conflict", "another update is in progress");
    ESP_LOGI(kTag, "update: %u bytes into %s", static_cast<unsigned>(r->content_len), target->label);
    esp_ota_handle_t ota;
    if (esp_ota_begin(target, r->content_len, &ota) != ESP_OK)
        return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "ota begin failed");
    static char buf[4096];
    size_t left = r->content_len;
    while (left > 0) {
        const int n = net_recv(r, buf, left < sizeof buf ? left : sizeof buf);
        if (n <= 0 || esp_ota_write(ota, buf, n) != ESP_OK) {
            esp_ota_abort(ota);
            return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "upload failed");
        }
        left -= static_cast<size_t>(n);
    }
    if (esp_ota_end(ota) != ESP_OK)
        return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "image failed verification");
    if (const char* why = boot_guard_select(target))
        return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, why);
    lock.keep();
    httpd_resp_sendstr(r, "Installed. Restarting.");
    restart_soon(Restart::Planned);
    return ESP_OK;
}

void url_decode(char* s) {
    char* o = s;
    for (; *s; s++) {
        if (*s == '+') *o++ = ' ';
        else if (*s == '%' && s[1] && s[2]) {
            char h[3] = {s[1], s[2], 0};
            *o++ = static_cast<char>(strtol(h, nullptr, 16));
            s += 2;
        } else *o++ = *s;
    }
    *o = 0;
}

void save_creds(const char* ssid, const char* pass) {
    nvs_handle_t h;
    ESP_ERROR_CHECK(nvs_open(kNvsNs, NVS_READWRITE, &h));
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass);
    nvs_commit(h);
    nvs_close(h);
}

esp_err_t post_wifi(httpd_req_t* r) {
    char body[256] = {};
    const int n = httpd_req_recv(r, body, sizeof body - 1);
    if (n <= 0) return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "empty");
    char ssid[33] = {}, pass[65] = {};
    httpd_query_key_value(body, "ssid", ssid, sizeof ssid);
    httpd_query_key_value(body, "pass", pass, sizeof pass);
    url_decode(ssid);
    url_decode(pass);
    if (!ssid[0]) return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "SSID is empty");
    save_creds(ssid, pass);
    httpd_resp_sendstr(r, "Saved. Restarting.");
    restart_soon(Restart::Planned);
    return ESP_OK;
}

// The current frame as a 24-bit BMP, bottom row first.
esp_err_t get_screenshot(httpd_req_t* r) {
    const int n = display_size();
    const uint32_t row = static_cast<uint32_t>(n * 3), size = 54 + row * n;
    uint8_t h[54] = {'B', 'M'};
    auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) h[at + i] = static_cast<uint8_t>(v >> (8 * i)); };
    put32(2, size);
    put32(10, 54);
    put32(14, 40);
    put32(18, n);
    put32(22, n);
    h[26] = 1;
    h[28] = 24;
    put32(34, row * n);
    std::unique_ptr<uint8_t[]> line(new uint8_t[row]);
    static std::mutex capture_mu;
    std::lock_guard<std::mutex> capture_lock(capture_mu);
    if (!display_capture()) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "no frame");
    httpd_resp_set_type(r, "image/bmp");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    if (httpd_resp_send_chunk(r, reinterpret_cast<char*>(h), sizeof h) != ESP_OK) return ESP_FAIL;
    for (int y = n - 1; y >= 0; y--) {
        display_capture_row(y, line.get());
        for (int x = 0; x < n; x++) std::swap(line[3 * x], line[3 * x + 2]);  // BMP stores B, G, R
        if (httpd_resp_send_chunk(r, reinterpret_cast<char*>(line.get()), row) != ESP_OK) return ESP_FAIL;
    }
    return httpd_resp_send_chunk(r, nullptr, 0);
}

esp_err_t get_accel(httpd_req_t* r) {
    AccelReading a;
    if (!lis2dw12_running() || !lis2dw12_latest(&a)) return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "no accelerometer");
    const AccelPeaks p = lis2dw12_take_peaks();
    char body[480];
    std::snprintf(body, sizeof body,
                  "{\"raw_g\":[%.3f,%.3f,%.3f],\"horizontal_g\":%.3f,\"vertical_g\":%.3f,\"seq\":%lu,\"t_us\":%lld,"
                  "\"peaks\":{\"samples\":%lu,\"raw_min\":[%.3f,%.3f,%.3f],\"raw_max\":[%.3f,%.3f,%.3f],"
                  "\"h\":[%.3f,%.3f],\"v\":[%.3f,%.3f]}}",
                  a.raw_g[0], a.raw_g[1], a.raw_g[2], a.horizontal_g, a.vertical_g,
                  static_cast<unsigned long>(a.seq), static_cast<long long>(a.t_us),
                  static_cast<unsigned long>(p.samples), p.raw_min[0], p.raw_min[1], p.raw_min[2],
                  p.raw_max[0], p.raw_max[1], p.raw_max[2], p.h_min, p.h_max, p.v_min, p.v_max);
    httpd_resp_set_type(r, "application/json");
    return httpd_resp_sendstr(r, body);
}

void start_http() {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.recv_wait_timeout = 30;
    cfg.stack_size = 8192;
    cfg.max_uri_handlers = 32;
    cfg.lru_purge_enable = true;
    httpd_handle_t s = nullptr;
    ESP_ERROR_CHECK(httpd_start(&s, &cfg));
    const httpd_uri_t uris[] = {
        {"/", HTTP_GET, get_root, nullptr},
        {"/status", HTTP_GET, get_status, nullptr},
        {"/screenshot", HTTP_GET, get_screenshot, nullptr},
        {"/accel", HTTP_GET, get_accel, nullptr},
        {"/theme.css", HTTP_GET, get_theme_css, nullptr},
        {"/update", HTTP_POST, post_update, nullptr},
        {"/wifi", HTTP_POST, post_wifi, nullptr},
        {"/api/restart", HTTP_POST, post_api_restart, nullptr},
    };
    for (const auto& u : uris) httpd_register_uri_handler(s, &u);
    diagnostics_register(s);
    if (!g_safe_mode) web_settings_register(s);
}

}  // namespace

std::string net_status() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_status;
}

void net_set_report(const std::string& text) {
    std::lock_guard<std::mutex> l(g_mu);
    g_report = text;
}

bool net_ap_mode() { return g_ap_mode; }

int net_ap_clients() { return g_ap_clients; }

std::string net_ap_name() { return g_ap_name; }

std::string net_join_state() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_join;
}

std::string net_sta_ip() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_sta_ip;
}

bool net_join(const std::string& ssid, const std::string& pass) {
    save_creds(ssid.c_str(), pass.c_str());
    if (!g_ap_mode) {
        restart_soon(Restart::Planned);
        return true;
    }
    wifi_config_t sta = {};
    std::snprintf(reinterpret_cast<char*>(sta.sta.ssid), sizeof sta.sta.ssid, "%s", ssid.c_str());
    std::snprintf(reinterpret_cast<char*>(sta.sta.password), sizeof sta.sta.password, "%s", pass.c_str());
    {
        std::lock_guard<std::mutex> l(g_mu);
        g_join = "joining";
        g_join_ssid = ssid;
        g_sta_ip.clear();
    }
    esp_wifi_disconnect();
    esp_wifi_set_config(WIFI_IF_STA, &sta);
    esp_wifi_connect();
    return false;
}

void net_start(bool safe_mode) {
    g_safe_mode = safe_mode;
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr));

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char name[32];
    snprintf(name, sizeof name, "helix-knomi-%02x%02x", mac[4], mac[5]);
    g_ap_name = name;

    // Ours first; else whatever the stock firmware left in esp_wifi's own NVS store.
    wifi_config_t sta = {};
    const bool ours = load_our_creds(&sta);
    if (!ours) esp_wifi_get_config(WIFI_IF_STA, &sta);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    g_had_creds = sta.sta.ssid[0] != 0;
    if (sta.sta.ssid[0]) {
        ESP_LOGI(kTag, "joining '%s' (%s credentials)", reinterpret_cast<char*>(sta.sta.ssid), ours ? "our" : "stored");
        esp_wifi_set_config(WIFI_IF_STA, &sta);
        ESP_ERROR_CHECK(esp_wifi_start());
    } else {
        ESP_ERROR_CHECK(esp_wifi_start());
        start_ap();
    }
    esp_wifi_set_ps(WIFI_PS_NONE);

    mdns_init();
    mdns_hostname_set(name);
    mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
    start_http();
}

}  // namespace knomi::hw
