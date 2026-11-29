// SPDX-License-Identifier: GPL-3.0-or-later
#include "updater.h"

#include <atomic>
#include <cstdio>
#include <ctime>
#include <memory>
#include <mutex>
#include <vector>

#include "boot_guard.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"
#include "net.h"
#include "settings_store.h"
#include "update_manifest.h"
#include "version_compare.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "update";
constexpr const char* kBaseUrl = "https://releases.helixscreen.org";
constexpr int64_t kCheckPeriodUs = 6LL * 3600 * 1000000;
constexpr int64_t kRetryAfterFailureUs = 15LL * 60 * 1000000;
constexpr int kTimeSyncWaitS = 120;
constexpr time_t kMinValidTime = 1700000000;
constexpr size_t kMaxManifestBytes = 32 * 1024;
constexpr size_t kChunkBytes = 4096;
constexpr int kHttpTimeoutMs = 15000;
constexpr uint32_t kTaskStack = 10240;

enum Request : uint32_t { kReqCheck = 1, kReqInstall = 2 };

std::mutex g_mu;
UpdateStatus g_st;
Manifest g_manifest;
bool g_have_manifest = false;
std::atomic<bool> g_printer_busy{false};
std::atomic<bool> g_available{false};
// Held while one path writes the spare slot; never released once an image is selected,
// because the slot it wrote is then the next boot's.
std::atomic<bool> g_ota_busy{false};
TaskHandle_t g_task = nullptr;

bool running_locked() {
    return g_st.state == "checking" || g_st.state == "downloading" || g_st.state == "verifying" ||
           g_st.state == "installing";
}

void set_state(const char* state, int progress = 0) {
    std::lock_guard<std::mutex> l(g_mu);
    g_st.state = state;
    g_st.progress = progress;
    g_st.error.clear();
}

void set_progress(int progress) {
    std::lock_guard<std::mutex> l(g_mu);
    g_st.progress = progress;
}

void fail(const std::string& why) {
    ESP_LOGW(kTag, "%s", why.c_str());
    std::lock_guard<std::mutex> l(g_mu);
    g_st.state = "error";
    g_st.error = why;
}

bool clock_set() { return time(nullptr) >= kMinValidTime; }

struct HttpDeleter {
    void operator()(esp_http_client* c) const {
        esp_http_client_close(c);
        esp_http_client_cleanup(c);
    }
};
using HttpClient = std::unique_ptr<esp_http_client, HttpDeleter>;

// Opens a GET and reads the response headers. Returns null with *err set unless the server
// answered 200; *length is the Content-Length, or -1 when the server did not send one.
HttpClient http_get(const std::string& url, int64_t* length, std::string* err) {
    esp_http_client_config_t cfg = {};
    cfg.url = url.c_str();
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.timeout_ms = kHttpTimeoutMs;
    cfg.buffer_size = 2048;
    cfg.buffer_size_tx = 1024;
    HttpClient c(esp_http_client_init(&cfg));
    if (!c) {
        *err = "could not start the HTTP client";
        return nullptr;
    }
    const esp_err_t e = esp_http_client_open(c.get(), 0);
    if (e != ESP_OK) {
        *err = std::string("could not reach the update server (") + esp_err_to_name(e) + ")";
        return nullptr;
    }
    const int64_t len = esp_http_client_fetch_headers(c.get());
    const int status = esp_http_client_get_status_code(c.get());
    if (status != 200) {
        *err = "update server answered HTTP " + std::to_string(status);
        return nullptr;
    }
    *length = len > 0 ? len : -1;
    return c;
}

std::string current_version() { return esp_app_get_description()->version; }

void publish_available() {
    std::lock_guard<std::mutex> l(g_mu);
    g_available = g_st.available;
}

void do_check() {
    if (!clock_set()) {
        fail("the clock is not set yet; try again in a minute");
        return;
    }
    set_state("checking");
    const std::string channel = settings_current().channel;
    const std::string url = manifest_url(kBaseUrl, channel);
    ESP_LOGI(kTag, "checking %s", url.c_str());
    int64_t len = 0;
    std::string err;
    HttpClient c = http_get(url, &len, &err);
    if (!c) return fail(err);
    std::string body;
    std::vector<char> buf(1024);
    for (;;) {
        const int n = esp_http_client_read(c.get(), buf.data(), static_cast<int>(buf.size()));
        if (n < 0) return fail("the update server connection dropped");
        if (n == 0) break;
        body.append(buf.data(), static_cast<size_t>(n));
        if (body.size() > kMaxManifestBytes) return fail("the update manifest is too large");
    }
    Manifest m;
    if (!parse_manifest(body.c_str(), kAssetKnomi2, &m, &err)) return fail("bad update manifest: " + err);
    const std::string cur = current_version();
    {
        std::lock_guard<std::mutex> l(g_mu);
        g_manifest = m;
        g_have_manifest = true;
        g_st.current = cur;
        g_st.latest = m.version;
        g_st.notes = m.notes;
        g_st.channel = channel;
        g_st.available = is_newer(m.version, cur);
        g_st.state = "idle";
        g_st.progress = 0;
        g_st.error.clear();
    }
    publish_available();
    ESP_LOGI(kTag, "latest on %s is %s, running %s", channel.c_str(), m.version.c_str(), cur.c_str());
}

std::string hex(const unsigned char* d, size_t n) {
    static const char kDigits[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) {
        s += kDigits[d[i] >> 4];
        s += kDigits[d[i] & 15];
    }
    return s;
}

void do_install() {
    Manifest m;
    {
        std::lock_guard<std::mutex> l(g_mu);
        m = g_manifest;
    }
    const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
    if (!target) return fail("no spare firmware slot");
    if (m.asset.size > target->size) return fail("the update does not fit the firmware slot");
    if (g_printer_busy) return fail("the printer is printing; try again when it is done");
    OtaLock lock;
    if (!lock) return fail("an upload from the update page is in progress");

    set_state("downloading");
    ESP_LOGI(kTag, "installing %s (%u bytes) into %s", m.version.c_str(), static_cast<unsigned>(m.asset.size),
             target->label);
    int64_t len = 0;
    std::string err;
    HttpClient c = http_get(m.asset.url, &len, &err);
    if (!c) return fail(err);
    if (len != static_cast<int64_t>(m.asset.size)) return fail("the update file's size does not match the manifest");

    esp_ota_handle_t ota;
    if (esp_ota_begin(target, m.asset.size, &ota) != ESP_OK) return fail("could not prepare the firmware slot");
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    auto abort_ota = [&](const std::string& why) {
        mbedtls_sha256_free(&sha);
        esp_ota_abort(ota);
        fail(why);
    };

    std::vector<char> buf(kChunkBytes);
    uint32_t got = 0;
    int last_pct = -1;
    while (got < m.asset.size) {
        const int n = esp_http_client_read(c.get(), buf.data(), static_cast<int>(buf.size()));
        if (n < 0) return abort_ota("the download was interrupted");
        if (n == 0) break;
        if (got + static_cast<uint32_t>(n) > m.asset.size) return abort_ota("the update file is larger than the manifest says");
        mbedtls_sha256_update(&sha, reinterpret_cast<const unsigned char*>(buf.data()), static_cast<size_t>(n));
        if (esp_ota_write(ota, buf.data(), static_cast<size_t>(n)) != ESP_OK) return abort_ota("writing the firmware failed");
        got += static_cast<uint32_t>(n);
        const int pct = static_cast<int>(static_cast<uint64_t>(got) * 100 / m.asset.size);
        if (pct != last_pct) {
            last_pct = pct;
            set_progress(pct);
        }
    }
    if (got != m.asset.size) return abort_ota("the download ended early");

    set_state("verifying", 100);
    unsigned char digest[32];
    mbedtls_sha256_finish(&sha, digest);
    mbedtls_sha256_free(&sha);
    if (hex(digest, sizeof digest) != m.asset.sha256) {
        esp_ota_abort(ota);
        return fail("the download failed its checksum");
    }
    if (esp_ota_end(ota) != ESP_OK) return fail("the downloaded image failed verification");

    // The printer may have started a job during the download.
    if (g_printer_busy) return fail("the printer started a job; try again when it is done");
    set_state("installing", 100);
    if (!boot_guard_select(target)) return fail("could not select the new image");
    lock.keep();
    ESP_LOGI(kTag, "installed %s; restarting", m.version.c_str());
    net_restart_soon();
}

void wait_for_network_and_clock() {
    for (int i = 0; i < kTimeSyncWaitS; i++) {
        if (!net_sta_ip().empty() && clock_set()) return;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void worker(void*) {
    wait_for_network_and_clock();
    int64_t next_check = 0;
    uint32_t pending = kReqCheck;
    for (;;) {
        if (pending & kReqInstall) {
            do_install();
        } else if (pending & kReqCheck) {
            do_check();
            next_check = esp_timer_get_time() + (updater_status().state == "error" ? kRetryAfterFailureUs : kCheckPeriodUs);
        }
        pending = 0;
        const int64_t wait_us = next_check - esp_timer_get_time();
        // pdMS_TO_TICKS multiplies in 32 bits and wraps for hours; divide instead.
        const TickType_t ticks =
            wait_us <= 0 ? 0 : static_cast<TickType_t>(wait_us / 1000 / portTICK_PERIOD_MS);
        if (xTaskNotifyWait(0, UINT32_MAX, &pending, ticks) != pdTRUE) pending = kReqCheck;
    }
}

// Queues `req` unless a job is running. The state flips under the lock so two requests
// cannot both start.
bool queue(uint32_t req, const char* next_state) {
    {
        std::lock_guard<std::mutex> l(g_mu);
        if (running_locked() || !g_task) return false;
        g_st.state = next_state;
        g_st.error.clear();
    }
    xTaskNotify(g_task, req, eSetBits);
    return true;
}

}  // namespace

void updater_start() {
    {
        std::lock_guard<std::mutex> l(g_mu);
        g_st.current = current_version();
        g_st.state = "idle";
        g_st.channel = settings_current().channel;
    }
    xTaskCreate(worker, "updater", kTaskStack, nullptr, 1, &g_task);
}

UpdateStatus updater_status() {
    UpdateStatus s;
    {
        std::lock_guard<std::mutex> l(g_mu);
        s = g_st;
    }
    s.printer_busy = g_printer_busy;
    return s;
}

bool updater_request_check() { return queue(kReqCheck, "checking"); }

std::string updater_request_install() {
    {
        std::lock_guard<std::mutex> l(g_mu);
        if (running_locked()) return "an update is already in progress";
        if (!g_have_manifest || !g_st.available) return "no newer version is available";
    }
    if (g_printer_busy) return "the printer is printing; try again when it is done";
    return queue(kReqInstall, "downloading") ? "" : "an update is already in progress";
}

void updater_set_printer_busy(bool busy) { g_printer_busy = busy; }

bool updater_printer_busy() { return g_printer_busy; }

bool updater_ota_try_lock() {
    bool expected = false;
    return g_ota_busy.compare_exchange_strong(expected, true);
}

void updater_ota_unlock() { g_ota_busy = false; }

bool updater_update_available() { return g_available; }

}  // namespace knomi::hw
