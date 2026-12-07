// SPDX-License-Identifier: GPL-3.0-or-later
#include "moonraker_ws.h"

#include <algorithm>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_websocket_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "mr_ws";
constexpr int64_t kMinBackoffMs = 1000;
constexpr int64_t kMaxBackoffMs = 30000;
constexpr int64_t kConnectTimeoutMs = 15000;
constexpr int64_t kThemeRefreshMs = 60000;
constexpr int kPollMs = 100;
constexpr int kTaskStackBytes = 6144;
constexpr int kSendTimeoutMs = 2000;
constexpr size_t kMaxFrameBytes = 128 * 1024;
constexpr uint8_t kOpContinuation = 0x0;
constexpr uint8_t kOpText = 0x1;

int64_t now_ms() { return esp_timer_get_time() / 1000; }

}  // namespace

MoonrakerWs::MoonrakerWs(std::string host, uint16_t port, SnapshotCallback on_snapshot,
                         PaletteCallback on_palette)
    : host_(std::move(host)),
      port_(port),
      on_snapshot_(std::move(on_snapshot)),
      on_palette_(std::move(on_palette)) {
    session_.set_host(host_);
}

MoonrakerWs::~MoonrakerWs() { stop(); }

void MoonrakerWs::start() {
    if (task_) return;
    stop_ = false;
    if (!done_) done_ = xSemaphoreCreateBinary();
    xTaskCreate(&MoonrakerWs::task_main, "mr_ws", kTaskStackBytes, this, 4, reinterpret_cast<TaskHandle_t*>(&task_));
}

void MoonrakerWs::stop() {
    if (!task_) return;
    stop_ = true;
    xSemaphoreTake(static_cast<SemaphoreHandle_t>(done_), portMAX_DELAY);
    task_ = nullptr;
}

void MoonrakerWs::task_main(void* self) {
    auto* ws = static_cast<MoonrakerWs*>(self);
    ws->run();
    xSemaphoreGive(static_cast<SemaphoreHandle_t>(ws->done_));
    vTaskDelete(nullptr);
}

void MoonrakerWs::on_event(void* self, const char*, int32_t id, void* data) {
    auto* ws = static_cast<MoonrakerWs*>(self);
    auto* ev = static_cast<esp_websocket_event_data_t*>(data);
    switch (id) {
        case WEBSOCKET_EVENT_CONNECTED: {
            ESP_LOGI(kTag, "connected to %s:%u", ws->host_.c_str(), ws->port_);
            {
                std::lock_guard<std::mutex> lock(ws->mu_);
                ws->rx_.clear();
                ws->session_.on_connected();
            }
            ws->flush_outgoing();
            ws->connected_ = true;
            break;
        }
        case WEBSOCKET_EVENT_DATA:
            if (ev && (ev->op_code == kOpText || ev->op_code == kOpContinuation) && ev->data_ptr) {
                ws->handle_data(ev->data_ptr, ev->data_len, ev->payload_len, ev->payload_offset);
            }
            break;
        case WEBSOCKET_EVENT_DISCONNECTED:
        case WEBSOCKET_EVENT_ERROR:
        case WEBSOCKET_EVENT_CLOSED:
            ws->dropped_ = true;
            break;
        default:
            break;
    }
}

// Frames can arrive in several pieces; the Session sees a frame once it is whole.
void MoonrakerWs::handle_data(const char* data, int len, int payload_len, int offset) {
    mr::Changes c;
    PrinterSnapshot snap;
    std::optional<Palette> pal;
    std::string tz;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (offset == 0) rx_.clear();
        if (rx_.size() + static_cast<size_t>(len) <= kMaxFrameBytes) rx_.append(data, static_cast<size_t>(len));
        if (offset + len < payload_len) return;
        if (rx_.size() < static_cast<size_t>(payload_len)) {
            ESP_LOGW(kTag, "dropping oversized frame (%d bytes)", payload_len);
            rx_.clear();
            return;
        }
        c = session_.handle_message(rx_.data(), rx_.size());
        rx_.clear();
        snap = session_.snapshot();
        pal = session_.palette();
        tz = session_.host_tz();
    }
    flush_outgoing();
    publish(c, snap, pal, tz);
}

// Runs without mu_: the client task holds the client's own lock while it delivers data and
// then waits for mu_, so a send under mu_ from another task would stall both. The handle
// stays valid here: only run() destroys it, and destroy waits for the client task.
void MoonrakerWs::flush_outgoing() {
    esp_websocket_client_handle_t handle;
    std::vector<mr::Outgoing> reqs;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (!client_) return;
        handle = static_cast<esp_websocket_client_handle_t>(client_);
        reqs = session_.take_outgoing();
    }
    for (const mr::Outgoing& req : reqs) {
        const int sent = esp_websocket_client_send_text(handle, req.text.data(), static_cast<int>(req.text.size()),
                                                        pdMS_TO_TICKS(kSendTimeoutMs));
        if (sent >= 0) continue;
        ESP_LOGW(kTag, "send failed: %.60s", req.text.c_str());
        std::lock_guard<std::mutex> lock(mu_);
        session_.send_failed(req.id);
    }
}

void MoonrakerWs::publish(const mr::Changes& c, const PrinterSnapshot& snap, const std::optional<Palette>& pal,
                          const std::string& tz) {
    if (c.snapshot && on_snapshot_) on_snapshot_(snap);
    if ((c.palette || c.host_tz) && on_palette_) on_palette_(pal, tz);
}

bool MoonrakerWs::open_client() {
    esp_websocket_client_config_t cfg = {};
    cfg.host = host_.c_str();
    cfg.port = port_;
    cfg.path = "/websocket";
    cfg.transport = WEBSOCKET_TRANSPORT_OVER_TCP;
    cfg.disable_auto_reconnect = true;  // the backoff below is ours
    cfg.network_timeout_ms = 5000;
    cfg.ping_interval_sec = 10;
    cfg.pingpong_timeout_sec = 30;
    cfg.buffer_size = 2048;
    cfg.task_stack = 6144;

    esp_websocket_client_handle_t h = esp_websocket_client_init(&cfg);
    if (!h) return false;
    esp_websocket_register_events(h, WEBSOCKET_EVENT_ANY, &MoonrakerWs::on_event, this);
    {
        std::lock_guard<std::mutex> lock(mu_);
        client_ = h;
    }
    dropped_ = false;
    connected_ = false;
    if (esp_websocket_client_start(h) != ESP_OK) {
        close_client();
        return false;
    }
    return true;
}

// The handler may be blocked on mu_, and destroy waits for the handler, so mu_ is not
// held across the destroy.
void MoonrakerWs::close_client() {
    void* h;
    {
        std::lock_guard<std::mutex> lock(mu_);
        h = client_;
        client_ = nullptr;
    }
    connected_ = false;
    if (!h) return;
    auto handle = static_cast<esp_websocket_client_handle_t>(h);
    esp_websocket_client_destroy(handle);
}

void MoonrakerWs::run() {
    int64_t backoff_ms = kMinBackoffMs;
    int64_t retry_at_ms = 0;  // first attempt at once
    int64_t attempt_ms = 0;
    int64_t theme_ms = 0;
    bool was_connected = false;

    while (!stop_) {
        const int64_t now = now_ms();

        if (!client_) {
            if (now >= retry_at_ms) {
                ESP_LOGI(kTag, "connecting to %s:%u", host_.c_str(), port_);
                attempt_ms = now;
                if (!open_client()) retry_at_ms = now + backoff_ms;
            }
        } else if (connected_) {
            if (!was_connected) {
                was_connected = true;
                backoff_ms = kMinBackoffMs;
                theme_ms = now;
            }
            if (now - theme_ms >= kThemeRefreshMs) {
                theme_ms = now;
                {
                    std::lock_guard<std::mutex> lock(mu_);
                    session_.request_theme();
                }
                flush_outgoing();
            }
            bool asked;
            mr::Changes c;
            PrinterSnapshot snap;
            std::optional<Palette> pal;
            std::string tz;
            {
                std::lock_guard<std::mutex> lock(mu_);
                const float now_s = static_cast<float>(now) / 1000.0f;
                asked = session_.poll(now_s);
                c = session_.expire(now_s);
                if (c.snapshot) {
                    snap = session_.snapshot();
                    pal = session_.palette();
                    tz = session_.host_tz();
                }
            }
            if (asked) flush_outgoing();
            if (c.snapshot) publish(c, snap, pal, tz);
        }

        const bool attempt_stalled = client_ && !connected_ && now - attempt_ms > kConnectTimeoutMs;
        if (client_ && (dropped_ || attempt_stalled)) {
            ESP_LOGW(kTag, "link down (%s); retrying in %lld ms", attempt_stalled ? "timeout" : "dropped",
                     static_cast<long long>(backoff_ms));
            close_client();
            was_connected = false;
            mr::Changes c;
            PrinterSnapshot snap;
            std::optional<Palette> pal;
    std::string tz;
            {
                std::lock_guard<std::mutex> lock(mu_);
                c = session_.on_disconnected();
                snap = session_.snapshot();
                pal = session_.palette();
        tz = session_.host_tz();
            }
            publish(c, snap, pal, tz);
            retry_at_ms = now_ms() + backoff_ms;
            backoff_ms = std::min(backoff_ms * 2, kMaxBackoffMs);
        }

        vTaskDelay(pdMS_TO_TICKS(kPollMs));
    }
    close_client();
}

}  // namespace knomi::hw
