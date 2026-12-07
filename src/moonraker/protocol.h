// SPDX-License-Identifier: GPL-3.0-or-later
//
// Moonraker's JSON-RPC protocol, with no sockets and no UI. A Session turns incoming
// websocket text into an incrementally updated PrinterSnapshot and the theme Palette, and
// queues the requests the transport must send next. The transport owns the connection and
// the timers; it calls on_connected(), on_disconnected(), handle_message() and
// request_theme(), and sends whatever take_outgoing() returns.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "palette.h"
#include "printer_model.h"

namespace knomi::mr {

struct Changes {
    bool snapshot = false;
    bool palette = false;
    bool host_tz = false;  // host_tz() changed
};

// One request for the transport to send. `id` is what send_failed() takes back.
struct Outgoing {
    int id = 0;
    std::string text;
};

bool operator==(const Palette& a, const Palette& b);
bool operator==(const PrinterSnapshot& a, const PrinterSnapshot& b);

// "#RRGGBB" only. Returns false and leaves `out` alone on anything else.
bool parse_hex_color(const char* text, uint32_t& out);

class Session {
public:
    Session();

    // The socket is up: identify, ask for server.info and read the theme. The reply to
    // server.info queues the subscription once Klippy is ready.
    void on_connected();
    // The socket is gone: Klippy reads as Disconnected until the next connect.
    Changes on_disconnected();

    // One websocket text frame.
    Changes handle_message(const char* text, size_t len);

    // Queue a read of the helixscreen/theme database entry.
    void request_theme();

    // Call every few hundred ms while connected, with any steady clock. While Klippy starts
    // up or is away from Moonraker, asks server.info again every kInfoPollS: Moonraker
    // announces Klippy becoming ready but not Klippy failing into an error, so only a
    // fresh server.info finds that. Returns true when it queued a request.
    bool poll(float now_s);
    static constexpr float kInfoPollS = 2.0f;

    // Call every few hundred ms with the same clock as poll(). HelixScreen's companion
    // status lapses kCompanionStaleS after the last one arrived (its app sends one at least
    // every 15 s during a print), and Moonraker's own figures take over.
    Changes expire(float now_s);
    static constexpr float kCompanionStaleS = 45.0f;

    // Requests to send now, oldest first. Empties the queue.
    std::vector<Outgoing> take_outgoing();
    // The transport could not send request `id`; no answer will come, so stop waiting.
    void send_failed(int id);
    // Requests sent and not yet answered.
    size_t pending_count() const { return pending_.size(); }

    const PrinterSnapshot& snapshot() const { return snap_; }
    // Empty when HelixScreen has not published a theme (or never will).
    const std::optional<Palette>& palette() const { return palette_; }
    // The printer host's time zone as a POSIX TZ string, when HelixScreen publishes it with
    // the theme ("tz"). Empty when absent or not a plausible TZ string.
    const std::string& host_tz() const { return host_tz_; }

    // What the app shows on the offline face and for the printer's name.
    void set_host(const std::string& host) { snap_.host = host; }

private:
    enum class Kind { Identify, ServerInfo, Subscribe, Metadata, Theme, PrinterInfo, UiName, Companion };
    struct Pending {
        Kind kind;
        std::string arg;  // Metadata: the file the answer belongs to; UiName: the namespace
    };

    int send(const char* method, void* params_owned, Kind kind, const std::string& arg = {});
    void queue_subscribe();
    void queue_metadata(const std::string& filename);
    void queue_names();
    void queue_printer_info();
    Changes handle_response(int id, const void* root);
    Changes handle_notification(const std::string& method, const void* params);
    bool apply_status(const void* status);
    bool apply_metadata(const void* result, const std::string& file);
    bool apply_theme(const void* root, bool* tz_changed);
    bool apply_companion(const void* status);
    void rebuild();

    bool info_pending() const;

    int next_id_ = 1;
    float info_asked_s_ = -1.0f;  // when poll() last asked server.info; below 0 before it has a time
    std::map<int, Pending> pending_;
    std::vector<Outgoing> outgoing_;

    PrinterSnapshot snap_;
    std::optional<Palette> palette_;
    std::string host_tz_;

    // Fields the snapshot is derived from; Moonraker sends them separately and in part.
    std::string filename_;
    std::string print_message_, webhook_message_;
    // M73 progress when the slicer sends it, else the file position.
    float display_progress_ = 0.0f, sdcard_progress_ = 0.0f;
    int meta_layers_ = 0;
    int info_total_layer_ = 0, info_layer_ = 0;
    // The last companion status from HelixScreen's plugin. Unknown figures are negative.
    struct Companion {
        bool live = false;
        float at_s = -1.0f;  // when expire() first saw it; negative until then
        std::string phase, phase_message;
        int phase_progress = -1;
        float phase_left_s = -1.0f;
        float progress = -1.0f;  // 0..1
        float eta_s = -1.0f;
        int layer = -1, layers = -1;
    };
    Companion companion_;
    // The printer's name: what Mainsail or Fluidd call it, else Klipper's hostname.
    std::string mainsail_name_, fluidd_name_, hostname_;
};

}  // namespace knomi::mr
