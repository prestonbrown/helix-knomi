// SPDX-License-Identifier: GPL-3.0-or-later
#include "json_guard.h"
#include "moonraker/protocol.h"

#include <cstdlib>
#include <cstring>
#include <memory>

#include "cJSON.h"

namespace knomi::mr {

namespace {

constexpr int kThemeVersion = 1;
constexpr const char* kClientName = "helix-knomi";
constexpr const char* kClientVersion = "0.1.0";

struct JsonDeleter {
    void operator()(cJSON* j) const { cJSON_Delete(j); }
};
using Json = std::unique_ptr<cJSON, JsonDeleter>;

const cJSON* member(const void* obj, const char* key) {
    return obj ? cJSON_GetObjectItemCaseSensitive(static_cast<const cJSON*>(obj), key) : nullptr;
}

bool as_number(const cJSON* j, float& out) {
    if (!cJSON_IsNumber(j)) return false;
    out = static_cast<float>(j->valuedouble);
    return true;
}

// A number, or null (Klipper reports "no layer info" as null). False for anything else.
bool as_int_or_null(const cJSON* j, int& out) {
    if (cJSON_IsNull(j)) {
        out = 0;
        return true;
    }
    if (!cJSON_IsNumber(j)) return false;
    out = j->valueint < 0 ? 0 : j->valueint;
    return true;
}

bool as_string(const cJSON* j, std::string& out) {
    if (!cJSON_IsString(j) || !j->valuestring) return false;
    out = j->valuestring;
    return true;
}

cJSON* add_array(cJSON* parent, const char* key, std::initializer_list<const char*> items) {
    cJSON* a = cJSON_AddArrayToObject(parent, key);
    for (const char* it : items) cJSON_AddItemToArray(a, cJSON_CreateString(it));
    return a;
}

std::optional<JobState> job_state(const std::string& s) {
    if (s == "standby") return JobState::Standby;
    if (s == "printing") return JobState::Printing;
    if (s == "paused") return JobState::Paused;
    if (s == "complete") return JobState::Complete;
    if (s == "cancelled") return JobState::Cancelled;
    if (s == "error") return JobState::Error;
    return std::nullopt;
}

std::optional<KlippyState> klippy_state(const std::string& s) {
    if (s == "ready") return KlippyState::Ready;
    if (s == "startup") return KlippyState::Startup;
    if (s == "shutdown") return KlippyState::Shutdown;
    if (s == "error") return KlippyState::Error;
    if (s == "disconnected") return KlippyState::Disconnected;
    return std::nullopt;
}

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

}  // namespace

bool operator==(const Palette& a, const Palette& b) {
    return a.primary == b.primary && a.secondary == b.secondary && a.success == b.success &&
           a.warning == b.warning && a.danger == b.danger && a.info == b.info &&
           a.screen_bg == b.screen_bg && a.text == b.text;
}

bool operator==(const PrinterSnapshot& a, const PrinterSnapshot& b) {
    return a.klippy == b.klippy && a.job == b.job && a.progress == b.progress &&
           a.nozzle == b.nozzle && a.nozzle_target == b.nozzle_target && a.bed == b.bed &&
           a.bed_target == b.bed_target && a.layer == b.layer && a.layer_total == b.layer_total &&
           a.print_duration_s == b.print_duration_s && a.slicer_estimate_s == b.slicer_estimate_s &&
           a.message == b.message && a.printer_name == b.printer_name && a.host == b.host &&
           a.filament_rgb == b.filament_rgb && a.has_filament_color == b.has_filament_color && a.busy == b.busy &&
           a.from_helixscreen == b.from_helixscreen && a.phase == b.phase && a.phase_progress == b.phase_progress &&
           a.phase_message == b.phase_message && a.phase_left_s == b.phase_left_s && a.eta_s == b.eta_s;
}

bool parse_hex_color(const char* text, uint32_t& out) {
    if (!text || text[0] != '#' || std::strlen(text) != 7) return false;
    uint32_t v = 0;
    for (int i = 1; i < 7; ++i) {
        const char c = text[i];
        uint32_t d;
        if (c >= '0' && c <= '9') d = static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') d = static_cast<uint32_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = static_cast<uint32_t>(c - 'A' + 10);
        else return false;
        v = (v << 4) | d;
    }
    out = v;
    return true;
}

Session::Session() { snap_.klippy = KlippyState::Disconnected; }

// Takes ownership of `params_owned` (a cJSON*, or null for no params).
int Session::send(const char* method, void* params_owned, Kind kind, const std::string& arg) {
    const int id = next_id_++;
    Json req(cJSON_CreateObject());
    cJSON_AddStringToObject(req.get(), "jsonrpc", "2.0");
    cJSON_AddStringToObject(req.get(), "method", method);
    if (params_owned) cJSON_AddItemToObject(req.get(), "params", static_cast<cJSON*>(params_owned));
    cJSON_AddNumberToObject(req.get(), "id", id);
    char* text = cJSON_PrintUnformatted(req.get());
    if (text) {
        outgoing_.push_back(Outgoing{id, text});
        cJSON_free(text);
        pending_[id] = Pending{kind, arg};
    }
    return id;
}

void Session::on_connected() {
    pending_.clear();
    outgoing_.clear();
    info_asked_s_ = -1.0f;

    cJSON* ident = cJSON_CreateObject();
    cJSON_AddStringToObject(ident, "client_name", kClientName);
    cJSON_AddStringToObject(ident, "version", kClientVersion);
    cJSON_AddStringToObject(ident, "type", "display");
    cJSON_AddStringToObject(ident, "url", "https://github.com/prestonbrown/helix-knomi");
    send("server.connection.identify", ident, Kind::Identify);
    send("server.info", nullptr, Kind::ServerInfo);
    request_theme();
    queue_names();
    send("server.helix.companion_status", nullptr, Kind::Companion);
}

Changes Session::on_disconnected() {
    pending_.clear();
    outgoing_.clear();
    info_asked_s_ = -1.0f;
    const PrinterSnapshot before = snap_;
    PrinterSnapshot fresh;
    fresh.klippy = KlippyState::Disconnected;
    fresh.host = snap_.host;
    fresh.printer_name = snap_.printer_name;
    fresh.filament_rgb = snap_.filament_rgb;
    fresh.has_filament_color = snap_.has_filament_color;
    snap_ = fresh;
    filename_.clear();
    print_message_.clear();
    webhook_message_.clear();
    display_progress_ = sdcard_progress_ = 0.0f;
    meta_layers_ = info_total_layer_ = info_layer_ = 0;
    companion_ = Companion();
    Changes c;
    c.snapshot = !(before == snap_);
    return c;
}

void Session::request_theme() {
    cJSON* p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "namespace", "helixscreen");
    cJSON_AddStringToObject(p, "key", "theme");
    send("server.database.get_item", p, Kind::Theme);
}

void Session::queue_subscribe() {
    cJSON* params = cJSON_CreateObject();
    cJSON* objects = cJSON_AddObjectToObject(params, "objects");
    add_array(objects, "print_stats", {"state", "filename", "print_duration", "message", "info"});
    add_array(objects, "display_status", {"progress"});
    add_array(objects, "virtual_sdcard", {"progress", "is_active"});
    add_array(objects, "extruder", {"temperature", "target"});
    add_array(objects, "heater_bed", {"temperature", "target"});
    add_array(objects, "webhooks", {"state", "state_message"});
    add_array(objects, "idle_timeout", {"state"});
    send("printer.objects.subscribe", params, Kind::Subscribe);
}

// The name the user gave the printer in Mainsail or Fluidd, which both keep it in
// Moonraker's database. Either may be absent.
void Session::queue_names() {
    struct Source {
        const char* ns;
        const char* key;
    };
    for (const Source& src : {Source{"mainsail", "general.printername"}, Source{"fluidd", "uiSettings.general.instanceName"}}) {
        cJSON* p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "namespace", src.ns);
        cJSON_AddStringToObject(p, "key", src.key);
        send("server.database.get_item", p, Kind::UiName, src.ns);
    }
}

void Session::queue_printer_info() { send("printer.info", nullptr, Kind::PrinterInfo); }

void Session::queue_metadata(const std::string& filename) {
    cJSON* p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "filename", filename.c_str());
    send("server.files.metadata", p, Kind::Metadata, filename);
}

std::vector<Outgoing> Session::take_outgoing() {
    std::vector<Outgoing> out;
    out.swap(outgoing_);
    return out;
}

void Session::send_failed(int id) { pending_.erase(id); }

bool Session::info_pending() const {
    for (const auto& [id, p] : pending_) {
        if (p.kind == Kind::ServerInfo) return true;
    }
    return false;
}

bool Session::poll(float now_s) {
    const bool waiting = snap_.klippy == KlippyState::Startup || snap_.klippy == KlippyState::Disconnected;
    if (!waiting || info_pending()) return false;
    if (info_asked_s_ < 0.0f) {
        info_asked_s_ = now_s;
        return false;
    }
    if (now_s - info_asked_s_ < kInfoPollS) return false;
    info_asked_s_ = now_s;
    send("server.info", nullptr, Kind::ServerInfo);
    return true;
}

void Session::rebuild() {
    snap_.progress = clamp01(display_progress_ > 0.0f ? display_progress_ : sdcard_progress_);
    snap_.layer = info_layer_;
    const bool klippy_down = snap_.klippy == KlippyState::Shutdown || snap_.klippy == KlippyState::Error;
    snap_.message = (klippy_down && !webhook_message_.empty()) ? webhook_message_ : print_message_;
    snap_.layer_total = info_total_layer_ > 0 ? info_total_layer_ : meta_layers_;
    snap_.printer_name = !mainsail_name_.empty() ? mainsail_name_ : (!fluidd_name_.empty() ? fluidd_name_ : hostname_);

    const Companion& h = companion_;
    snap_.from_helixscreen = h.live;
    snap_.phase = h.live ? h.phase : std::string();
    snap_.phase_progress = h.live ? h.phase_progress : -1;
    snap_.phase_message = h.live ? h.phase_message : std::string();
    snap_.phase_left_s = h.live ? h.phase_left_s : -1.0f;
    snap_.eta_s = h.live ? h.eta_s : -1.0f;
    if (!h.live) return;
    if (h.progress >= 0.0f) snap_.progress = h.progress;
    if (h.layer >= 0) snap_.layer = h.layer;
    if (h.layers > 0) snap_.layer_total = h.layers;
}

namespace {

// A non-negative number, else -1: the companion status sends null for "unknown".
float number_or_unknown(const cJSON* j) {
    float v;
    return as_number(j, v) && v >= 0.0f ? v : -1.0f;
}

}  // namespace

bool Session::apply_companion(const void* status) {
    const cJSON* st = static_cast<const cJSON*>(status);
    if (!cJSON_IsObject(st)) return false;
    float version = 0.0f;
    if (!as_number(member(st, "version"), version) || version != 1.0f) return false;
    const PrinterSnapshot before = snap_;
    Companion h;
    h.live = true;
    as_string(member(st, "phase"), h.phase);
    if (!h.phase.empty()) {
        const float pp = number_or_unknown(member(st, "phase_progress"));
        h.phase_progress = pp < 0.0f ? -1 : static_cast<int>(pp > 100.0f ? 100.0f : pp);
        as_string(member(st, "phase_message"), h.phase_message);
        h.phase_left_s = number_or_unknown(member(st, "preprint_remaining_s"));
    }
    const float pct = number_or_unknown(member(st, "progress"));
    h.progress = pct < 0.0f ? -1.0f : clamp01(pct / 100.0f);
    h.eta_s = number_or_unknown(member(st, "eta_s"));
    h.layer = static_cast<int>(number_or_unknown(member(st, "layer")));
    h.layers = static_cast<int>(number_or_unknown(member(st, "layers")));
    companion_ = h;
    rebuild();
    return !(before == snap_);
}

Changes Session::expire(float now_s) {
    Changes c;
    if (!companion_.live) return c;
    if (companion_.at_s < 0.0f) {
        companion_.at_s = now_s;
        return c;
    }
    if (now_s - companion_.at_s <= kCompanionStaleS) return c;
    const PrinterSnapshot before = snap_;
    companion_ = Companion();
    rebuild();
    c.snapshot = !(before == snap_);
    return c;
}

bool Session::apply_status(const void* status) {
    if (!status || !cJSON_IsObject(static_cast<const cJSON*>(status))) return false;
    const PrinterSnapshot before = snap_;

    if (const cJSON* ps = member(status, "print_stats")) {
        std::string s;
        if (as_string(member(ps, "state"), s)) {
            if (auto js = job_state(s)) snap_.job = *js;
        }
        if (as_string(member(ps, "filename"), s) && s != filename_) {
            filename_ = s;
            snap_.slicer_estimate_s = 0.0f;
            meta_layers_ = 0;
            if (!filename_.empty()) queue_metadata(filename_);
        }
        as_number(member(ps, "print_duration"), snap_.print_duration_s);
        if (as_string(member(ps, "message"), s)) print_message_ = s;
        if (const cJSON* info = member(ps, "info")) {
            int v;
            if (as_int_or_null(member(info, "current_layer"), v)) info_layer_ = v;
            if (as_int_or_null(member(info, "total_layer"), v)) info_total_layer_ = v;
        }
    }
    if (const cJSON* ds = member(status, "display_status")) {
        as_number(member(ds, "progress"), display_progress_);
    }
    if (const cJSON* vs = member(status, "virtual_sdcard")) {
        as_number(member(vs, "progress"), sdcard_progress_);
    }
    if (const cJSON* ex = member(status, "extruder")) {
        as_number(member(ex, "temperature"), snap_.nozzle);
        as_number(member(ex, "target"), snap_.nozzle_target);
    }
    if (const cJSON* hb = member(status, "heater_bed")) {
        as_number(member(hb, "temperature"), snap_.bed);
        as_number(member(hb, "target"), snap_.bed_target);
    }
    if (const cJSON* wh = member(status, "webhooks")) {
        std::string s;
        if (as_string(member(wh, "state"), s)) {
            if (auto ks = klippy_state(s)) snap_.klippy = *ks;
        }
        if (as_string(member(wh, "state_message"), s)) webhook_message_ = s;
    }
    if (const cJSON* it = member(status, "idle_timeout")) {
        std::string s;
        if (as_string(member(it, "state"), s)) snap_.busy = s == "Printing";
    }

    rebuild();
    return !(before == snap_);
}

bool Session::apply_metadata(const void* result, const std::string& file) {
    if (file != filename_) return false;  // the job moved on while the request was in flight
    const PrinterSnapshot before = snap_;
    float est = 0.0f;
    snap_.slicer_estimate_s = as_number(member(result, "estimated_time"), est) && est > 0.0f ? est : 0.0f;
    float layers = 0.0f;
    meta_layers_ = as_number(member(result, "layer_count"), layers) && layers > 0.0f ? static_cast<int>(layers) : 0;
    rebuild();
    return !(before == snap_);
}

namespace {

// A POSIX TZ string is short printable ASCII with no spaces; anything else is not one.
bool plausible_tz(const char* s) {
    const size_t n = std::strlen(s);
    if (n == 0 || n > 63) return false;
    for (size_t i = 0; i < n; i++)
        if (s[i] <= ' ' || s[i] > '~' || s[i] == ';' || s[i] == '"' || s[i] == '\\') return false;
    return true;
}

}  // namespace

bool Session::apply_theme(const void* root, bool* tz_changed) {
    const cJSON* err = member(root, "error");
    std::optional<Palette> next;
    std::string tz;
    if (err) {
        // Not found means HelixScreen never published one; any other error is transient.
        const cJSON* code = member(err, "code");
        if (!cJSON_IsNumber(code) || code->valueint != 404) return false;
    } else {
        const cJSON* value = member(member(root, "result"), "value");
        if (!cJSON_IsObject(value)) return false;
        const cJSON* version = member(value, "version");
        if (!cJSON_IsNumber(version) || version->valueint != kThemeVersion) return false;
        Palette p;
        auto slot = [&](const char* key, uint32_t& dst) {
            const cJSON* c = member(value, key);
            uint32_t v;
            if (cJSON_IsString(c) && parse_hex_color(c->valuestring, v)) dst = v;
        };
        slot("primary", p.primary);
        slot("secondary", p.secondary);
        slot("success", p.success);
        slot("warning", p.warning);
        slot("danger", p.danger);
        slot("info", p.info);
        slot("screen_bg", p.screen_bg);
        slot("text", p.text);
        next = p;
        const cJSON* t = member(value, "tz");
        if (cJSON_IsString(t) && plausible_tz(t->valuestring)) tz = t->valuestring;
    }
    *tz_changed = tz != host_tz_;
    host_tz_ = tz;
    const bool changed = next.has_value() != palette_.has_value() || (next && !(*next == *palette_));
    palette_ = next;
    return changed;
}

Changes Session::handle_response(int id, const void* root) {
    Changes c;
    auto it = pending_.find(id);
    if (it == pending_.end()) return c;
    const Pending p = it->second;
    pending_.erase(it);

    const bool failed = member(root, "error") != nullptr;
    const cJSON* result = member(root, "result");
    switch (p.kind) {
        case Kind::Identify: break;
        case Kind::ServerInfo: {
            if (failed) break;
            std::string s;
            const cJSON* connected = member(result, "klippy_connected");
            if (cJSON_IsFalse(connected)) {
                snap_.klippy = KlippyState::Disconnected;
                c.snapshot = true;
            } else if (as_string(member(result, "klippy_state"), s)) {
                const auto ks = klippy_state(s);
                if (ks) {
                    const bool differs = snap_.klippy != *ks;
                    snap_.klippy = *ks;
                    c.snapshot = differs;
                    // Klipper answers queries while shut down or in error too, and the
                    // subscription is what carries its message for those states.
                    if (*ks == KlippyState::Ready || *ks == KlippyState::Shutdown || *ks == KlippyState::Error) {
                        queue_subscribe();
                        queue_printer_info();
                    }
                }
            }
            break;
        }
        case Kind::Subscribe:
            if (!failed) c.snapshot = apply_status(member(result, "status"));
            break;
        case Kind::Metadata:
            if (!failed) c.snapshot = apply_metadata(result, p.arg);
            break;
        case Kind::Theme:
            c.palette = apply_theme(root, &c.host_tz);
            break;
        case Kind::Companion:
            // Without HelixScreen's plugin the method does not exist; Moonraker's figures stand.
            if (!failed) c.snapshot = apply_companion(member(result, "status"));
            break;
        case Kind::PrinterInfo: {
            std::string host;
            if (failed || !as_string(member(result, "hostname"), host)) break;
            hostname_ = host;
            const std::string before = snap_.printer_name;
            rebuild();
            c.snapshot = snap_.printer_name != before;
            break;
        }
        case Kind::UiName: {
            // Not found means that UI never named the printer; other errors are transient.
            std::string name;
            if (failed) {
                const cJSON* code = member(member(root, "error"), "code");
                if (!cJSON_IsNumber(code) || code->valueint != 404) break;
            } else {
                as_string(member(result, "value"), name);
            }
            (p.arg == "mainsail" ? mainsail_name_ : fluidd_name_) = name;
            const std::string before = snap_.printer_name;
            rebuild();
            c.snapshot = snap_.printer_name != before;
            break;
        }
    }
    return c;
}

Changes Session::handle_notification(const std::string& method, const void* params) {
    Changes c;
    if (method == "notify_status_update") {
        const cJSON* arr = static_cast<const cJSON*>(params);
        if (cJSON_IsArray(arr)) c.snapshot = apply_status(cJSON_GetArrayItem(arr, 0));
    } else if (method == "notify_helix_companion_status") {
        const cJSON* arr = static_cast<const cJSON*>(params);
        if (cJSON_IsArray(arr)) c.snapshot = apply_companion(cJSON_GetArrayItem(arr, 0));
    } else if (method == "notify_klippy_ready") {
        c.snapshot = snap_.klippy != KlippyState::Ready;
        snap_.klippy = KlippyState::Ready;
        // Klipper restarted: its objects were rebuilt, so the subscription is gone.
        queue_subscribe();
        queue_printer_info();
        request_theme();
    } else if (method == "notify_klippy_shutdown") {
        c.snapshot = snap_.klippy != KlippyState::Shutdown;
        snap_.klippy = KlippyState::Shutdown;
        rebuild();
    } else if (method == "notify_klippy_disconnected") {
        c.snapshot = snap_.klippy != KlippyState::Disconnected;
        snap_.klippy = KlippyState::Disconnected;
        rebuild();
    }
    return c;
}

Changes Session::handle_message(const char* text, size_t len) {
    if (!json_depth_ok(text, len)) return {};
    Json root(cJSON_ParseWithLength(text, len));
    if (!root || !cJSON_IsObject(root.get())) return {};

    const cJSON* method = member(root.get(), "method");
    if (cJSON_IsString(method) && method->valuestring) {
        return handle_notification(method->valuestring, member(root.get(), "params"));
    }
    const cJSON* id = member(root.get(), "id");
    if (cJSON_IsNumber(id)) return handle_response(id->valueint, root.get());
    return {};
}

}  // namespace knomi::mr
