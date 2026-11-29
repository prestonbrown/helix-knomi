// SPDX-License-Identifier: GPL-3.0-or-later
//
// The websocket link to Moonraker (ws://HOST:PORT/websocket). A background task keeps the
// connection up, with a 1 s to 30 s doubling backoff between attempts, and drives the
// protocol Session: identify, subscribe, re-subscribe when Klippy comes back, and re-read
// HelixScreen's theme on connect, on notify_klippy_ready and every 60 s.
//
// The callbacks run on the websocket or housekeeping task, never on the LVGL loop. Keep
// them to copying the value into a LatestSlot and have the loop take() from it.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>

#include "moonraker/protocol.h"

namespace knomi::hw {

class MoonrakerWs {
public:
    using SnapshotCallback = std::function<void(const PrinterSnapshot&)>;
    // Empty when HelixScreen has published no theme.
    // The HelixScreen theme record: its palette, and the host's POSIX time zone if it gives one.
    using PaletteCallback = std::function<void(const std::optional<Palette>&, const std::string& host_tz)>;

    MoonrakerWs(std::string host, uint16_t port, SnapshotCallback on_snapshot, PaletteCallback on_palette);
    ~MoonrakerWs();
    MoonrakerWs(const MoonrakerWs&) = delete;
    MoonrakerWs& operator=(const MoonrakerWs&) = delete;

    void start();
    void stop();  // blocks until the task has exited

    bool connected() const { return connected_; }

private:
    static void task_main(void* self);
    static void on_event(void* self, const char* base, int32_t id, void* data);
    void run();
    bool open_client();
    void close_client();
    void handle_data(const char* data, int len, int payload_len, int offset);
    void flush_outgoing();
    void publish(const mr::Changes& c, const PrinterSnapshot& snap, const std::optional<Palette>& pal,
                 const std::string& tz);

    const std::string host_;
    const uint16_t port_;
    SnapshotCallback on_snapshot_;
    PaletteCallback on_palette_;

    std::mutex mu_;  // guards session_, client_ and rx_
    mr::Session session_;
    void* client_ = nullptr;  // esp_websocket_client_handle_t
    std::string rx_;

    void* task_ = nullptr;
    void* done_ = nullptr;  // SemaphoreHandle_t, given by the task as it exits
    std::atomic<bool> stop_{false};
    std::atomic<bool> connected_{false};
    std::atomic<bool> dropped_{false};  // set by the event handler when the socket goes away
};

}  // namespace knomi::hw
