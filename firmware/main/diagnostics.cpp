// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "log_ring.h"
#include "sdkconfig.h"

#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
#include "esp_core_dump.h"
#endif

// esp_log_set_vprintf lives in esp_log.h; ESP_LOG itself is never called from the hook.
#include "esp_log.h"

namespace knomi::hw {

namespace {

constexpr size_t kRingBytes = 8192;
constexpr size_t kLineBytes = 192;

LogRing g_ring(kRingBytes);
// A try-lock: the log hook can run on any task, so it drops a line rather than wait.
std::atomic<bool> g_busy{false};
vprintf_like_t g_original = nullptr;

bool try_lock() { return !g_busy.exchange(true, std::memory_order_acquire); }
void unlock() { g_busy.store(false, std::memory_order_release); }

// Formats into a static buffer under the lock: tasks with small stacks log too (the event
// loop task has 2304 bytes), so the hook adds no line buffer to the caller's stack.
char g_line[kLineBytes];

int capture_vprintf(const char* fmt, va_list args) {
    if (try_lock()) {
        va_list copy;
        va_copy(copy, args);
        const int n = vsnprintf(g_line, sizeof g_line, fmt, copy);
        va_end(copy);
        if (n > 0) {
            size_t len = static_cast<size_t>(n) < sizeof g_line ? static_cast<size_t>(n) : sizeof g_line - 1;
            if (static_cast<size_t>(n) >= sizeof g_line) g_line[len - 1] = '\n';
            g_ring.append(g_line, len);
        }
        unlock();
    }
    return g_original ? g_original(fmt, args) : vprintf(fmt, args);
}

// A reader may wait a few ticks for the lock; the writers never do.
bool lock_for_read() {
    for (int i = 0; i < 20; i++) {
        if (try_lock()) return true;
        vTaskDelay(1);
    }
    return false;
}

uint32_t parse_since(httpd_req_t* r) {
    char q[48];
    char v[16];
    if (httpd_req_get_url_query_str(r, q, sizeof q) != ESP_OK) return 0;
    if (httpd_query_key_value(q, "since", v, sizeof v) != ESP_OK) return 0;
    return static_cast<uint32_t>(strtoul(v, nullptr, 10));
}

esp_err_t get_api_log(httpd_req_t* r) {
    std::string text;
    uint32_t seq = 0;
    if (!lock_for_read()) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "log busy");
    seq = g_ring.read_since(parse_since(r), &text);
    unlock();
    std::string body = "{\"seq\":" + std::to_string(seq) + ",\"text\":\"";
    json_escape_append(text.data(), text.size(), &body);
    body += "\"}";
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, body.c_str(), body.size());
}

const char kLogPage[] = R"HTML(<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>helix-knomi log</title>
<style>body{margin:0;background:#161618;color:#e8e8ea;font:14px system-ui,sans-serif}
header{padding:10px 16px;background:#1d1d20;display:flex;gap:16px;align-items:center}
header a{color:#3a7cc8}label{margin-left:auto;color:#9a9aa0}
pre{margin:0;padding:12px 16px;white-space:pre-wrap;word-break:break-all;font:12px/1.4 ui-monospace,monospace}</style></head>
<body><header><b>Log</b><a href=/?status>Status</a><a href=/api/coredump>Crash dump</a>
<label><input type=checkbox id=f checked> Follow</label></header>
<p style="margin:8px 16px;color:#9a9aa0">A line logged at the same moment as another may be missing here. The USB serial log has every line.</p><pre id=o></pre>
<script>
let seq=0;
function tick(){fetch('/api/log?since='+seq).then(r=>r.json()).then(j=>{
if(j.seq<seq)o.textContent='';seq=j.seq;
if(j.text){o.textContent+=j.text.replace(/\x1b\[[0-9;]*m/g,'');
if(o.textContent.length>60000)o.textContent=o.textContent.slice(-40000);
if(f.checked)scrollTo(0,document.body.scrollHeight)}}).catch(()=>{}).then(()=>setTimeout(tick,2000))}
tick();
</script></body></html>)HTML";

esp_err_t get_log_page(httpd_req_t* r) {
    httpd_resp_set_type(r, "text/html");
    return httpd_resp_send(r, kLogPage, HTTPD_RESP_USE_STRLEN);
}

#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
bool find_dump(const esp_partition_t** part, size_t* offset, size_t* size) {
    if (esp_core_dump_image_check() != ESP_OK) return false;
    size_t addr = 0;
    if (esp_core_dump_image_get(&addr, size) != ESP_OK) return false;
    *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
    if (!*part || addr < (*part)->address || addr - (*part)->address + *size > (*part)->size) return false;
    *offset = addr - (*part)->address;
    return true;
}
#endif

esp_err_t get_api_coredump(httpd_req_t* r) {
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    const esp_partition_t* part = nullptr;
    size_t offset = 0, size = 0;
    if (!find_dump(&part, &offset, &size)) return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "No crash dump saved.");
    httpd_resp_set_type(r, "application/octet-stream");
    httpd_resp_set_hdr(r, "Content-Disposition", "attachment; filename=\"helix-knomi-coredump.elf\"");
    std::unique_ptr<char[]> buf(new char[1024]);
    for (size_t done = 0; done < size;) {
        const size_t n = size - done < 1024 ? size - done : 1024;
        if (esp_partition_read(part, offset + done, buf.get(), n) != ESP_OK) return ESP_FAIL;
        if (httpd_resp_send_chunk(r, buf.get(), n) != ESP_OK) return ESP_FAIL;
        done += n;
    }
    return httpd_resp_send_chunk(r, nullptr, 0);
#else
    return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "This build saves no crash dumps.");
#endif
}

esp_err_t erase_api_coredump(httpd_req_t* r) {
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    if (esp_core_dump_image_erase() != ESP_OK) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "Erase failed.");
    httpd_resp_set_type(r, "text/plain");
    return httpd_resp_sendstr(r, "Erased.");
#else
    return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "This build saves no crash dumps.");
#endif
}

}  // namespace

void log_capture_start() { g_original = esp_log_set_vprintf(capture_vprintf); }

void diagnostics_register(httpd_handle_t s) {
    const httpd_uri_t uris[] = {
        {"/log", HTTP_GET, get_log_page, nullptr},
        {"/api/log", HTTP_GET, get_api_log, nullptr},
        {"/api/coredump", HTTP_GET, get_api_coredump, nullptr},
        {"/api/coredump", HTTP_DELETE, erase_api_coredump, nullptr},
        {"/api/coredump/erase", HTTP_POST, erase_api_coredump, nullptr},
    };
    for (const auto& u : uris) httpd_register_uri_handler(s, &u);
}

}  // namespace knomi::hw
